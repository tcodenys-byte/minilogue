// mlxd — ARM Cortex-M4 interpreter (Thumb / Thumb-2 + FPv4-SP single-precision FPU).
// Runs logue SDK user units (oscillators and effects), which are position-dependent Cortex-M4 code.
// Written from the ARMv7-M Architecture Reference Manual; plain C++17, no compiler extensions.
//
// Model: a flat bus of regions (unit RAM, stack, host scratch, API tables). Calls into the unit run until
// the function returns to a sentinel address. Addresses inside the "native" range are high-level-emulated:
// when the PC lands there the host callback runs a C++ implementation and returns to LR.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <limits>
#include <vector>

namespace cm4 {

struct Region {
    uint32_t base = 0, size = 0;
    uint8_t* data = nullptr;
    bool writable = true;
};

class Cpu {
public:
    enum class Status { Ok, Fault, Timeout };

    uint32_t r[16] = {};
    bool N = false, Z = false, C = false, V = false, Q = false;
    uint32_t GE = 0;
    uint32_t s[32] = {};          // FPU single registers (raw bits)
    uint32_t fpscr = 0;
    uint32_t it = 0;              // ITSTATE

    std::vector<Region> regions;
    uint32_t nativeBase = 0, nativeSize = 0;            // HLE range
    std::function<void(Cpu&, uint32_t addr)> native;    // run one native function (result in r0/s0)

    uint32_t faultAddr = 0, faultPc = 0;
    const char* faultWhy = "";
    uint64_t executed = 0;

    static constexpr uint32_t kReturn = 0xFFFFFFF0u;    // LR sentinel (as an even address)

    void addRegion(uint32_t base, uint32_t size, uint8_t* data, bool writable) {
        regions.push_back({base, size, data, writable});
    }

    float sf(int i) const { float f; std::memcpy(&f, &s[i], 4); return f; }
    void setsf(int i, float f) { std::memcpy(&s[i], &f, 4); }

    // ---- call a unit function. Arguments in r0..r3 (ints) and s0..s3 (floats) are set by the caller beforehand
    Status call(uint32_t fn, uint32_t sp, uint64_t maxInstr) {
        r[13] = sp & ~7u;
        r[14] = kReturn | 1u;
        r[15] = fn & ~1u;
        it = 0;
        faultWhy = "";
        const uint64_t stop = executed + maxInstr;
        ok = true;
        while (ok) {
            const uint32_t pc = r[15];
            if (pc == kReturn) return Status::Ok;
            if (pc - nativeBase < nativeSize) {
                if (native) native(*this, pc);
                branchWritePC(r[14]);
                continue;
            }
            if (executed >= stop) { faultPc = pc; faultWhy = "too many instructions"; return Status::Timeout; }
            step();
            executed++;
        }
        return Status::Fault;
    }

    // ---- memory
    uint8_t* map(uint32_t a, uint32_t n, bool write) {
        if (last && a - last->base <= last->size - n && (!write || last->writable)) return last->data + (a - last->base);
        for (auto& g : regions)
            if (a - g.base <= g.size - n && g.size >= n) {
                if (write && !g.writable) break;
                last = &g;
                return g.data + (a - g.base);
            }
        fault(a, write ? "write outside unit memory" : "read outside unit memory");
        return scratch;
    }
    uint32_t rd32(uint32_t a) { uint32_t v; std::memcpy(&v, map(a, 4, false), 4); return v; }
    uint32_t rd16(uint32_t a) { uint16_t v; std::memcpy(&v, map(a, 2, false), 2); return v; }
    uint32_t rd8(uint32_t a) { return *map(a, 1, false); }
    void wr32(uint32_t a, uint32_t v) { std::memcpy(map(a, 4, true), &v, 4); }
    void wr16(uint32_t a, uint32_t v) { uint16_t h = (uint16_t)v; std::memcpy(map(a, 2, true), &h, 2); }
    void wr8(uint32_t a, uint32_t v) { *map(a, 1, true) = (uint8_t)v; }

private:
    bool ok = true;
    Region* last = nullptr;
    uint8_t scratch[16] = {};
    uint32_t curPc = 0;

    void fault(uint32_t a, const char* why) {
        if (ok) { faultAddr = a; faultPc = curPc; faultWhy = why; }
        ok = false;
    }

    // ---------------------------------------------------------------- helpers
    static uint32_t ror(uint32_t x, uint32_t n) { n &= 31; return n ? (x >> n) | (x << (32 - n)) : x; }
    static int32_t sx(uint32_t v, int bits) { return (int32_t)(v << (32 - bits)) >> (32 - bits); }

    uint32_t addc(uint32_t a, uint32_t b, uint32_t cin, bool setflags) {
        const uint64_t u = (uint64_t)a + b + cin;
        const int64_t s64 = (int64_t)(int32_t)a + (int32_t)b + cin;
        const uint32_t res = (uint32_t)u;
        if (setflags) { N = res >> 31; Z = res == 0; C = (u >> 32) != 0; V = (int64_t)(int32_t)res != s64; }
        return res;
    }
    void nz(uint32_t v) { N = v >> 31; Z = v == 0; }

    bool cond(uint32_t c) const {
        bool rr;
        switch (c >> 1) {
        case 0: rr = Z; break;
        case 1: rr = C; break;
        case 2: rr = N; break;
        case 3: rr = V; break;
        case 4: rr = C && !Z; break;
        case 5: rr = N == V; break;
        case 6: rr = (N == V) && !Z; break;
        default: return true;
        }
        return (c & 1) ? !rr : rr;
    }
    bool inIT() const { return (it & 0xF) != 0; }
    void itAdvance() {
        if ((it & 7) == 0) it = 0;
        else it = (it & 0xE0) | ((it << 1) & 0x1F);
    }

    // shift with carry. type: 0 LSL 1 LSR 2 ASR 3 ROR (amount 0 with type 3 handled by caller as RRX)
    uint32_t shiftC(uint32_t v, uint32_t type, uint32_t n, bool& carry) {
        if (n == 0) return v;
        switch (type) {
        case 0: if (n > 32) { carry = false; return 0; } carry = n == 32 ? (v & 1) : ((v >> (32 - n)) & 1); return n == 32 ? 0 : v << n;
        case 1: if (n > 32) { carry = false; return 0; } carry = (v >> (n - 1)) & 1; return n == 32 ? 0 : v >> n;
        case 2: if (n >= 32) { carry = v >> 31; return (uint32_t)((int32_t)v >> 31); } carry = (v >> (n - 1)) & 1; return (uint32_t)((int32_t)v >> n);
        default: { n &= 31; uint32_t res = n ? ror(v, n) : v; carry = res >> 31; return res; }
        }
    }
    // immediate shift (DecodeImmShift)
    uint32_t immShiftC(uint32_t v, uint32_t type, uint32_t imm5, bool& carry) {
        switch (type) {
        case 0: return shiftC(v, 0, imm5, carry);
        case 1: return shiftC(v, 1, imm5 ? imm5 : 32, carry);
        case 2: return shiftC(v, 2, imm5 ? imm5 : 32, carry);
        default:
            if (imm5 == 0) { const uint32_t res = (v >> 1) | ((uint32_t)carry << 31); carry = v & 1; return res; }
            return shiftC(v, 3, imm5, carry);
        }
    }
    uint32_t thumbExpandImmC(uint32_t imm12, bool& carry) {
        if ((imm12 >> 10) == 0) {
            const uint32_t b = imm12 & 0xFF;
            switch ((imm12 >> 8) & 3) {
            case 0: return b;
            case 1: return (b << 16) | b;
            case 2: return (b << 24) | (b << 8);
            default: return (b << 24) | (b << 16) | (b << 8) | b;
            }
        }
        const uint32_t val = 0x80 | (imm12 & 0x7F);
        const uint32_t res = ror(val, imm12 >> 7);
        carry = res >> 31;
        return res;
    }

    void branchWritePC(uint32_t a) { r[15] = a & ~1u; }
    void bxWritePC(uint32_t a) {
        if ((a & ~1u) == kReturn) { r[15] = kReturn; return; }
        if (!(a & 1)) { fault(a, "switch to ARM state"); return; }
        r[15] = a & ~1u;
    }
    void loadWritePC(uint32_t a) { bxWritePC(a); }
    void writeReg(uint32_t d, uint32_t v) { if (d == 15) branchWritePC(v); else r[d] = v; }

    static int32_t ssat(int64_t v, int bits, bool& sat) {
        const int64_t hi = (1LL << (bits - 1)) - 1, lo = -(1LL << (bits - 1));
        if (v > hi) { sat = true; return (int32_t)hi; }
        if (v < lo) { sat = true; return (int32_t)lo; }
        return (int32_t)v;
    }
    static uint32_t usat(int64_t v, int bits, bool& sat) {
        const int64_t hi = (1LL << bits) - 1;
        if (v > hi) { sat = true; return (uint32_t)hi; }
        if (v < 0) { sat = true; return 0; }
        return (uint32_t)v;
    }

    // ---------------------------------------------------------------- main step
    void step() {
        curPc = r[15];
        const uint32_t hw1 = rd16(curPc);
        const bool wide = (hw1 >> 11) >= 0x1D;
        uint32_t hw2 = 0;
        if (wide) hw2 = rd16(curPc + 2);
        if (!ok) return;
        r[15] = curPc + (wide ? 4 : 2);   // next instruction; PC operand reads use curPc + 4

        if (inIT()) {
            const uint32_t c = it >> 4;
            itAdvance();
            // IT instruction itself never appears inside an IT block
            if (!cond(c)) return;
            if (wide) exec32(hw1, hw2, true); else exec16(hw1, true);
            return;
        }
        if (wide) exec32(hw1, hw2, false); else exec16(hw1, false);
    }

    uint32_t pcv() const { return curPc + 4; }

    // ================================================================ 16-bit
    void exec16(uint32_t h, bool initb) {
        const bool setf = !initb;
        switch (h >> 12) {
        case 0x0: case 0x1: {
            const uint32_t op = (h >> 11) & 3;
            const uint32_t rd = h & 7, rm = (h >> 3) & 7;
            if (op < 3) {   // LSL/LSR/ASR imm
                const uint32_t imm5 = (h >> 6) & 31;
                bool c = C;
                const uint32_t res = immShiftC(r[rm], op, imm5, c);
                r[rd] = res;
                if (setf) { nz(res); C = c; }
            } else {
                const uint32_t rn = (h >> 3) & 7;
                const uint32_t v = (h & 0x400) ? ((h >> 6) & 7) : r[(h >> 6) & 7];
                if (h & 0x200) r[rd] = addc(r[rn], ~v, 1, setf);
                else r[rd] = addc(r[rn], v, 0, setf);
            }
            return;
        }
        case 0x2: case 0x3: {
            const uint32_t rd = (h >> 8) & 7, imm = h & 0xFF;
            switch ((h >> 11) & 3) {
            case 0: r[rd] = imm; if (setf) nz(imm); break;              // MOVS
            case 1: addc(r[rd], ~imm, 1, true); break;                  // CMP
            case 2: r[rd] = addc(r[rd], imm, 0, setf); break;           // ADDS
            default: r[rd] = addc(r[rd], ~imm, 1, setf); break;         // SUBS
            }
            return;
        }
        case 0x4: {
            if ((h & 0xFC00) == 0x4000) {   // data processing
                const uint32_t rd = h & 7, rm = (h >> 3) & 7;
                const uint32_t a = r[rd], b = r[rm];
                uint32_t res = 0; bool c = C;
                switch ((h >> 6) & 15) {
                case 0x0: res = a & b; r[rd] = res; if (setf) { nz(res); } return;
                case 0x1: res = a ^ b; r[rd] = res; if (setf) { nz(res); } return;
                case 0x2: res = shiftC(a, 0, b & 0xFF, c); r[rd] = res; if (setf) { nz(res); C = c; } return;
                case 0x3: res = shiftC(a, 1, b & 0xFF, c); r[rd] = res; if (setf) { nz(res); C = c; } return;
                case 0x4: res = shiftC(a, 2, b & 0xFF, c); r[rd] = res; if (setf) { nz(res); C = c; } return;
                case 0x5: r[rd] = addc(a, b, C, setf); return;
                case 0x6: r[rd] = addc(a, ~b, C, setf); return;
                case 0x7: res = shiftC(a, 3, b & 0xFF, c); r[rd] = res; if (setf) { nz(res); C = c; } return;
                case 0x8: nz(a & b); return;                               // TST
                case 0x9: r[rd] = addc(~b, 0, 1, setf); return;            // RSBS #0
                case 0xA: addc(a, ~b, 1, true); return;                    // CMP
                case 0xB: addc(a, b, 0, true); return;                     // CMN
                case 0xC: res = a | b; r[rd] = res; if (setf) nz(res); return;
                case 0xD: res = a * b; r[rd] = res; if (setf) nz(res); return;
                case 0xE: res = a & ~b; r[rd] = res; if (setf) nz(res); return;
                default: res = ~b; r[rd] = res; if (setf) nz(res); return;
                }
            }
            if ((h & 0xFC00) == 0x4400) {   // special data / branch exchange
                const uint32_t rm = (h >> 3) & 15;
                const uint32_t rd = (h & 7) | ((h >> 4) & 8);
                const uint32_t vm = rm == 15 ? pcv() : r[rm];
                switch ((h >> 8) & 3) {
                case 0: { const uint32_t vd = rd == 15 ? pcv() : r[rd]; writeReg(rd, vd + vm); return; }
                case 1: { const uint32_t vd = rd == 15 ? pcv() : r[rd]; addc(vd, ~vm, 1, true); return; }
                case 2: writeReg(rd, vm); return;
                default:
                    if (h & 0x80) { const uint32_t t = vm; r[14] = (r[15]) | 1u; bxWritePC(t); }   // BLX
                    else bxWritePC(vm);
                    return;
                }
            }
            // LDR literal
            const uint32_t rt = (h >> 8) & 7;
            r[rt] = rd32((pcv() & ~3u) + ((h & 0xFF) << 2));
            return;
        }
        case 0x5: {
            const uint32_t rt = h & 7, rn = (h >> 3) & 7, rm = (h >> 6) & 7;
            const uint32_t a = r[rn] + r[rm];
            switch ((h >> 9) & 7) {
            case 0: wr32(a, r[rt]); return;
            case 1: wr16(a, r[rt]); return;
            case 2: wr8(a, r[rt]); return;
            case 3: r[rt] = (uint32_t)sx(rd8(a), 8); return;
            case 4: r[rt] = rd32(a); return;
            case 5: r[rt] = rd16(a); return;
            case 6: r[rt] = rd8(a); return;
            default: r[rt] = (uint32_t)sx(rd16(a), 16); return;
            }
        }
        case 0x6: {
            const uint32_t rt = h & 7, rn = (h >> 3) & 7, imm = ((h >> 6) & 31) << 2;
            if (h & 0x800) r[rt] = rd32(r[rn] + imm); else wr32(r[rn] + imm, r[rt]);
            return;
        }
        case 0x7: {
            const uint32_t rt = h & 7, rn = (h >> 3) & 7, imm = (h >> 6) & 31;
            if (h & 0x800) r[rt] = rd8(r[rn] + imm); else wr8(r[rn] + imm, r[rt]);
            return;
        }
        case 0x8: {
            const uint32_t rt = h & 7, rn = (h >> 3) & 7, imm = ((h >> 6) & 31) << 1;
            if (h & 0x800) r[rt] = rd16(r[rn] + imm); else wr16(r[rn] + imm, r[rt]);
            return;
        }
        case 0x9: {
            const uint32_t rt = (h >> 8) & 7, imm = (h & 0xFF) << 2;
            if (h & 0x800) r[rt] = rd32(r[13] + imm); else wr32(r[13] + imm, r[rt]);
            return;
        }
        case 0xA: {
            const uint32_t rd = (h >> 8) & 7, imm = (h & 0xFF) << 2;
            r[rd] = (h & 0x800) ? r[13] + imm : (pcv() & ~3u) + imm;
            return;
        }
        case 0xB: misc16(h); return;
        case 0xC: {
            const uint32_t rn = (h >> 8) & 7, list = h & 0xFF;
            uint32_t a = r[rn];
            if (h & 0x800) {   // LDMIA
                for (int i = 0; i < 8; i++) if (list & (1u << i)) { r[i] = rd32(a); a += 4; }
                if (!(list & (1u << rn))) r[rn] = a;
            } else {
                for (int i = 0; i < 8; i++) if (list & (1u << i)) { wr32(a, r[i]); a += 4; }
                r[rn] = a;
            }
            return;
        }
        case 0xD: {
            const uint32_t c = (h >> 8) & 15;
            if (c == 0xE) { fault(curPc, "UDF"); return; }
            if (c == 0xF) { fault(curPc, "SVC"); return; }
            if (cond(c)) branchWritePC(pcv() + (uint32_t)(sx(h & 0xFF, 8) << 1));
            return;
        }
        case 0xE:
            if (!(h & 0x800)) { branchWritePC(pcv() + (uint32_t)(sx(h & 0x7FF, 11) << 1)); return; }
            break;
        default: break;
        }
        fault(curPc, "undefined 16-bit instruction");
    }

    void misc16(uint32_t h) {
        if ((h & 0xFF00) == 0xB000) {   // ADD/SUB SP, #imm7
            const uint32_t imm = (h & 0x7F) << 2;
            r[13] = (h & 0x80) ? r[13] - imm : r[13] + imm;
            return;
        }
        if ((h & 0xF500) == 0xB100) {   // CBZ/CBNZ
            const uint32_t rn = h & 7;
            const uint32_t imm = (((h >> 9) & 1) << 6) | (((h >> 3) & 31) << 1);
            const bool nonzero = h & 0x800;
            if ((r[rn] != 0) == nonzero) branchWritePC(pcv() + imm);
            return;
        }
        if ((h & 0xFF00) == 0xB200) {
            const uint32_t rd = h & 7, rm = (h >> 3) & 7, v = r[rm];
            switch ((h >> 6) & 3) {
            case 0: r[rd] = (uint32_t)sx(v & 0xFFFF, 16); return;
            case 1: r[rd] = (uint32_t)sx(v & 0xFF, 8); return;
            case 2: r[rd] = v & 0xFFFF; return;
            default: r[rd] = v & 0xFF; return;
            }
        }
        if ((h & 0xFE00) == 0xB400) {   // PUSH
            uint32_t list = h & 0xFF;
            if (h & 0x100) list |= 1u << 14;
            uint32_t n = 0;
            for (int i = 0; i < 15; i++) if (list & (1u << i)) n++;
            uint32_t a = r[13] - 4 * n;
            r[13] = a;
            for (int i = 0; i < 15; i++) if (list & (1u << i)) { wr32(a, r[i]); a += 4; }
            return;
        }
        if ((h & 0xFFE0) == 0xB660) return;   // CPS
        if ((h & 0xFF00) == 0xBA00) {
            const uint32_t rd = h & 7, v = r[(h >> 3) & 7];
            switch ((h >> 6) & 3) {
            case 0: r[rd] = (v >> 24) | ((v >> 8) & 0xFF00) | ((v << 8) & 0xFF0000) | (v << 24); return;
            case 1: r[rd] = ((v >> 8) & 0x00FF00FF) | ((v << 8) & 0xFF00FF00); return;
            case 3: r[rd] = (uint32_t)sx(((v >> 8) & 0xFF) | ((v & 0xFF) << 8), 16); return;
            default: break;
            }
        }
        if ((h & 0xFE00) == 0xBC00) {   // POP
            const uint32_t list = h & 0xFF;
            uint32_t a = r[13];
            for (int i = 0; i < 8; i++) if (list & (1u << i)) { r[i] = rd32(a); a += 4; }
            if (h & 0x100) { const uint32_t v = rd32(a); a += 4; r[13] = a; loadWritePC(v); return; }
            r[13] = a;
            return;
        }
        if ((h & 0xFF00) == 0xBE00) { fault(curPc, "BKPT"); return; }
        if ((h & 0xFF00) == 0xBF00) {
            if (h & 0xF) { it = h & 0xFF; return; }   // IT
            return;                                   // NOP/YIELD/WFE/WFI/SEV
        }
        fault(curPc, "undefined misc instruction");
    }

    // ================================================================ 32-bit
    void exec32(uint32_t h1, uint32_t h2, bool initb) {
        (void)initb;
        const uint32_t op1 = (h1 >> 11) & 3;
        const uint32_t op2 = (h1 >> 4) & 0x7F;
        if (op1 == 1) {
            if ((op2 & 0x64) == 0x00) { ldmstm(h1, h2); return; }
            if ((op2 & 0x64) == 0x04) { dualExcl(h1, h2); return; }
            if ((op2 & 0x60) == 0x20) { dpShiftedReg(h1, h2); return; }
            if (op2 & 0x40) { coproc(h1, h2); return; }
        } else if (op1 == 2) {
            if (!(h2 & 0x8000)) {
                if (!(h1 & 0x200)) dpModImm(h1, h2); else dpPlainImm(h1, h2);
                return;
            }
            branchMisc(h1, h2);
            return;
        } else if (op1 == 3) {
            if ((op2 & 0x71) == 0x00) { storeSingle(h1, h2); return; }
            if ((op2 & 0x67) == 0x01) { loadSingle(h1, h2, 1); return; }
            if ((op2 & 0x67) == 0x03) { loadSingle(h1, h2, 2); return; }
            if ((op2 & 0x67) == 0x05) { loadSingle(h1, h2, 4); return; }
            if ((op2 & 0x70) == 0x20) { dpReg(h1, h2); return; }
            if ((op2 & 0x78) == 0x30) { mulAcc(h1, h2); return; }
            if ((op2 & 0x78) == 0x38) { longMul(h1, h2); return; }
            if (op2 & 0x40) { coproc(h1, h2); return; }
        }
        fault(curPc, "undefined 32-bit instruction");
    }

    void ldmstm(uint32_t h1, uint32_t h2) {
        const uint32_t op = (h1 >> 7) & 3, L = (h1 >> 4) & 1, W = (h1 >> 5) & 1, rn = h1 & 15;
        const uint32_t list = h2 & 0xFFFF;
        uint32_t n = 0;
        for (int i = 0; i < 16; i++) if (list & (1u << i)) n++;
        if (op == 1) {   // IA
            uint32_t a = r[rn];
            if (L) {
                uint32_t pcval = 0; bool loadpc = false;
                for (int i = 0; i < 16; i++) if (list & (1u << i)) { const uint32_t v = rd32(a); a += 4; if (i == 15) { loadpc = true; pcval = v; } else r[i] = v; }
                if (W && !(list & (1u << rn))) r[rn] = a;
                if (loadpc) loadWritePC(pcval);
            } else {
                for (int i = 0; i < 16; i++) if (list & (1u << i)) { wr32(a, r[i]); a += 4; }
                if (W) r[rn] = a;
            }
            return;
        }
        if (op == 2) {   // DB
            uint32_t a = r[rn] - 4 * n;
            const uint32_t start = a;
            if (L) {
                uint32_t pcval = 0; bool loadpc = false;
                for (int i = 0; i < 16; i++) if (list & (1u << i)) { const uint32_t v = rd32(a); a += 4; if (i == 15) { loadpc = true; pcval = v; } else r[i] = v; }
                if (W && !(list & (1u << rn))) r[rn] = start;
                if (loadpc) loadWritePC(pcval);
            } else {
                for (int i = 0; i < 16; i++) if (list & (1u << i)) { wr32(a, r[i]); a += 4; }
                if (W) r[rn] = start;
            }
            return;
        }
        fault(curPc, "SRS/RFE");
    }

    void dualExcl(uint32_t h1, uint32_t h2) {
        const uint32_t op1 = (h1 >> 7) & 3, op2 = (h1 >> 4) & 3, rn = h1 & 15;
        const uint32_t rt = h2 >> 12, rt2 = (h2 >> 8) & 15;
        if (op1 == 0 && op2 == 0) { wr32(r[rn] + ((h2 & 0xFF) << 2), r[rt]); r[rt2] = 0; return; }   // STREX (always succeeds)
        if (op1 == 0 && op2 == 1) { r[rt] = rd32(r[rn] + ((h2 & 0xFF) << 2)); return; }                                          // LDREX
        if (op1 == 1 && op2 == 1 && ((h2 >> 4) & 15) <= 1) {   // TBB/TBH
            const uint32_t base = rn == 15 ? pcv() : r[rn], idx = r[h2 & 15];
            const uint32_t off = ((h2 >> 4) & 1) ? rd16(base + (idx << 1)) : rd8(base + idx);
            branchWritePC(pcv() + 2 * off);
            return;
        }
        if (op1 == 1 && (op2 == 0 || op2 == 1)) {   // STREXB/H, LDREXB/H
            const uint32_t sub = (h2 >> 4) & 15;
            if (op2 == 1) { r[rt] = sub == 4 ? rd8(r[rn]) : rd16(r[rn]); }
            else { if (sub == 4) wr8(r[rn], r[rt]); else wr16(r[rn], r[rt]); r[h2 & 15] = 0; }
            return;
        }
        // LDRD / STRD (immediate / literal)
        const uint32_t P = (h1 >> 8) & 1, U = (h1 >> 7) & 1, W = (h1 >> 5) & 1, L = (h1 >> 4) & 1;
        const uint32_t imm = (h2 & 0xFF) << 2;
        const uint32_t base = rn == 15 ? (pcv() & ~3u) : r[rn];
        const uint32_t off = U ? base + imm : base - imm;
        const uint32_t a = P ? off : base;
        if (L) { const uint32_t lo = rd32(a), hi = rd32(a + 4); r[rt] = lo; r[rt2] = hi; }
        else { wr32(a, r[rt]); wr32(a + 4, r[rt2]); }
        if (W) r[rn] = off;
    }

    void dpShiftedReg(uint32_t h1, uint32_t h2) {
        const uint32_t op = (h1 >> 5) & 15, S = (h1 >> 4) & 1, rn = h1 & 15;
        const uint32_t rd = (h2 >> 8) & 15, rm = h2 & 15;
        const uint32_t type = (h2 >> 4) & 3, imm5 = ((h2 >> 12) & 7) << 2 | ((h2 >> 6) & 3);
        bool c = C;
        const uint32_t b = immShiftC(r[rm], type, imm5, c);
        const uint32_t a = r[rn];
        uint32_t res;
        switch (op) {
        case 0x0: res = a & b; if (rd != 15) r[rd] = res; if (S) { nz(res); C = c; } return;   // AND / TST
        case 0x1: res = a & ~b; r[rd] = res; if (S) { nz(res); C = c; } return;
        case 0x2: res = rn == 15 ? b : (a | b); r[rd] = res; if (S) { nz(res); C = c; } return;   // ORR / MOV / shifts
        case 0x3: res = rn == 15 ? ~b : (a | ~b); r[rd] = res; if (S) { nz(res); C = c; } return;
        case 0x4: res = a ^ b; if (rd != 15) r[rd] = res; if (S) { nz(res); C = c; } return;   // EOR / TEQ
        case 0x6: {   // PKHBT / PKHTB
            if (type & 2) res = (a & 0xFFFF0000u) | (b & 0xFFFF); else res = (b & 0xFFFF0000u) | (a & 0xFFFF);
            r[rd] = res; return;
        }
        case 0x8: res = addc(a, b, 0, S); if (rd != 15) r[rd] = res; return;   // ADD / CMN
        case 0xA: r[rd] = addc(a, b, C, S); return;
        case 0xB: r[rd] = addc(a, ~b, C, S); return;
        case 0xD: res = addc(a, ~b, 1, S); if (rd != 15) r[rd] = res; return;   // SUB / CMP
        case 0xE: r[rd] = addc(b, ~a, 1, S); return;                           // RSB
        default: break;
        }
        fault(curPc, "undefined shifted-register op");
    }

    void dpModImm(uint32_t h1, uint32_t h2) {
        const uint32_t op = (h1 >> 5) & 15, S = (h1 >> 4) & 1, rn = h1 & 15, rd = (h2 >> 8) & 15;
        const uint32_t imm12 = ((h1 >> 10) & 1) << 11 | ((h2 >> 12) & 7) << 8 | (h2 & 0xFF);
        bool c = C;
        const uint32_t b = thumbExpandImmC(imm12, c);
        const uint32_t a = r[rn];
        uint32_t res;
        switch (op) {
        case 0x0: res = a & b; if (rd != 15) r[rd] = res; if (S) { nz(res); C = c; } return;
        case 0x1: res = a & ~b; r[rd] = res; if (S) { nz(res); C = c; } return;
        case 0x2: res = rn == 15 ? b : (a | b); r[rd] = res; if (S) { nz(res); C = c; } return;
        case 0x3: res = rn == 15 ? ~b : (a | ~b); r[rd] = res; if (S) { nz(res); C = c; } return;
        case 0x4: res = a ^ b; if (rd != 15) r[rd] = res; if (S) { nz(res); C = c; } return;
        case 0x8: res = addc(a, b, 0, S); if (rd != 15) r[rd] = res; return;
        case 0xA: r[rd] = addc(a, b, C, S); return;
        case 0xB: r[rd] = addc(a, ~b, C, S); return;
        case 0xD: res = addc(a, ~b, 1, S); if (rd != 15) r[rd] = res; return;
        case 0xE: r[rd] = addc(b, ~a, 1, S); return;
        default: break;
        }
        fault(curPc, "undefined modified-immediate op");
    }

    void dpPlainImm(uint32_t h1, uint32_t h2) {
        const uint32_t op = (h1 >> 4) & 31, rn = h1 & 15, rd = (h2 >> 8) & 15;
        const uint32_t imm12 = ((h1 >> 10) & 1) << 11 | ((h2 >> 12) & 7) << 8 | (h2 & 0xFF);
        switch (op) {
        case 0x00: r[rd] = (rn == 15 ? (pcv() & ~3u) : r[rn]) + imm12; return;                     // ADDW / ADR
        case 0x04: r[rd] = (imm12) | ((h1 & 15) << 12); return;                                     // MOVW
        case 0x0A: r[rd] = (rn == 15 ? (pcv() & ~3u) : r[rn]) - imm12; return;                     // SUBW / ADR
        case 0x0C: r[rd] = (r[rd] & 0xFFFF) | (((imm12) | ((h1 & 15) << 12)) << 16); return;        // MOVT
        case 0x10: case 0x12: {   // SSAT
            const uint32_t sh = (op >> 1) & 1, imm5 = ((h2 >> 12) & 7) << 2 | ((h2 >> 6) & 3);
            bool c = C; const uint32_t v = immShiftC(r[rn], sh ? 2 : 0, imm5, c);
            bool sat = false; r[rd] = (uint32_t)ssat((int32_t)v, (h2 & 31) + 1, sat); if (sat) Q = true; return;
        }
        case 0x14: {   // SBFX
            const uint32_t lsb = ((h2 >> 12) & 7) << 2 | ((h2 >> 6) & 3), w = (h2 & 31) + 1;
            r[rd] = (uint32_t)sx(r[rn] >> lsb, (int)w); return;
        }
        case 0x16: {   // BFI / BFC
            const uint32_t lsb = ((h2 >> 12) & 7) << 2 | ((h2 >> 6) & 3), msb = h2 & 31;
            if (msb < lsb) { fault(curPc, "BFI msb<lsb"); return; }
            const uint32_t w = msb - lsb + 1, mask = (w == 32 ? 0xFFFFFFFFu : ((1u << w) - 1)) << lsb;
            const uint32_t src = rn == 15 ? 0 : r[rn] << lsb;
            r[rd] = (r[rd] & ~mask) | (src & mask); return;
        }
        case 0x18: case 0x1A: {   // USAT
            const uint32_t sh = (op >> 1) & 1, imm5 = ((h2 >> 12) & 7) << 2 | ((h2 >> 6) & 3);
            bool c = C; const uint32_t v = immShiftC(r[rn], sh ? 2 : 0, imm5, c);
            bool sat = false; r[rd] = usat((int32_t)v, h2 & 31, sat); if (sat) Q = true; return;
        }
        case 0x1C: {   // UBFX
            const uint32_t lsb = ((h2 >> 12) & 7) << 2 | ((h2 >> 6) & 3), w = (h2 & 31) + 1;
            r[rd] = (r[rn] >> lsb) & (w == 32 ? 0xFFFFFFFFu : ((1u << w) - 1)); return;
        }
        default: break;
        }
        fault(curPc, "undefined plain-immediate op");
    }

    void branchMisc(uint32_t h1, uint32_t h2) {
        const uint32_t op1 = (h2 >> 12) & 7;
        const uint32_t S = (h1 >> 10) & 1, J1 = (h2 >> 13) & 1, J2 = (h2 >> 11) & 1;
        if ((op1 & 5) == 0) {   // conditional B or misc
            const uint32_t cnd = (h1 >> 6) & 15;
            if ((cnd & 0xE) != 0xE) {
                const uint32_t imm = (S << 20) | (J2 << 19) | (J1 << 18) | ((h1 & 0x3F) << 12) | ((h2 & 0x7FF) << 1);
                if (cond(cnd)) branchWritePC(pcv() + (uint32_t)sx(imm, 21));
                return;
            }
            const uint32_t op = (h1 >> 4) & 0x7F;
            if (op == 0x38 || op == 0x39) {   // MSR
                const uint32_t mask = (h2 >> 10) & 3, v = r[h1 & 15];
                if ((h2 & 0xFF) <= 3 && (mask & 2)) { N = v >> 31; Z = (v >> 30) & 1; C = (v >> 29) & 1; V = (v >> 28) & 1; Q = (v >> 27) & 1; }
                if ((h2 & 0xFF) <= 3 && (mask & 1)) GE = (v >> 16) & 15;
                return;
            }
            if (op == 0x3A) return;   // hints (NOP.W etc.)
            if (op == 0x3B) return;   // DSB/DMB/ISB
            if (op == 0x3E || op == 0x3F) {   // MRS
                const uint32_t rd = (h2 >> 8) & 15;
                r[rd] = ((uint32_t)N << 31) | ((uint32_t)Z << 30) | ((uint32_t)C << 29) | ((uint32_t)V << 28) | ((uint32_t)Q << 27) | (GE << 16);
                return;
            }
            fault(curPc, "undefined branch/misc");
            return;
        }
        const uint32_t I1 = !(J1 ^ S), I2 = !(J2 ^ S);
        const uint32_t imm = (S << 24) | (I1 << 23) | (I2 << 22) | ((h1 & 0x3FF) << 12) | ((h2 & 0x7FF) << 1);
        const uint32_t target = pcv() + (uint32_t)sx(imm, 25);
        if (op1 & 4) {   // BL / BLX(imm)
            r[14] = r[15] | 1u;
            if (op1 & 1) branchWritePC(target);
            else fault(curPc, "BLX to ARM code");
            return;
        }
        branchWritePC(target);   // B.W
    }

    void storeSingle(uint32_t h1, uint32_t h2) {
        const uint32_t sz = (h1 >> 5) & 3, rn = h1 & 15, rt = h2 >> 12;
        uint32_t a; bool wb = false; uint32_t wbv = 0;
        if (h1 & 0x80) a = r[rn] + (h2 & 0xFFF);
        else if (h2 & 0x800) {
            const uint32_t imm = h2 & 0xFF, P = (h2 >> 10) & 1, U = (h2 >> 9) & 1, W = (h2 >> 8) & 1;
            const uint32_t off = U ? r[rn] + imm : r[rn] - imm;
            a = P ? off : r[rn]; wb = W; wbv = off;
        } else a = r[rn] + (r[h2 & 15] << ((h2 >> 4) & 3));
        const uint32_t v = r[rt];
        if (sz == 0) wr8(a, v); else if (sz == 1) wr16(a, v); else wr32(a, v);
        if (wb) r[rn] = wbv;
    }

    void loadSingle(uint32_t h1, uint32_t h2, int size) {
        const uint32_t S = (h1 >> 8) & 1, rn = h1 & 15, rt = h2 >> 12;
        uint32_t a; bool wb = false; uint32_t wbv = 0;
        if (rn == 15) {
            const uint32_t imm = h2 & 0xFFF, base = pcv() & ~3u;
            a = (h1 & 0x80) ? base + imm : base - imm;
        } else if (h1 & 0x80) a = r[rn] + (h2 & 0xFFF);
        else if (h2 & 0x800) {
            const uint32_t imm = h2 & 0xFF, P = (h2 >> 10) & 1, U = (h2 >> 9) & 1, W = (h2 >> 8) & 1;
            const uint32_t off = U ? r[rn] + imm : r[rn] - imm;
            a = P ? off : r[rn]; wb = W; wbv = off;
        } else a = r[rn] + (r[h2 & 15] << ((h2 >> 4) & 3));
        if (rt == 15 && size != 4) { if (wb) r[rn] = wbv; return; }   // PLD / PLI hints
        uint32_t v;
        if (size == 1) v = S ? (uint32_t)sx(rd8(a), 8) : rd8(a);
        else if (size == 2) v = S ? (uint32_t)sx(rd16(a), 16) : rd16(a);
        else v = rd32(a);
        if (wb) r[rn] = wbv;
        if (rt == 15) loadWritePC(v); else r[rt] = v;
    }

    void dpReg(uint32_t h1, uint32_t h2) {
        const uint32_t op1 = (h1 >> 4) & 15, rn = h1 & 15, rd = (h2 >> 8) & 15, rm = h2 & 15;
        const uint32_t op2 = (h2 >> 4) & 15;
        if ((op1 & 8) == 0 && op2 == 0) {   // LSL/LSR/ASR/ROR (register)
            const uint32_t S = op1 & 1;
            bool c = C;
            const uint32_t res = shiftC(r[rn], (op1 >> 1) & 3, r[rm] & 0xFF, c);
            r[rd] = res;
            if (S) { nz(res); C = c; }
            return;
        }
        if ((op1 & 8) == 0 && (op2 & 8)) {   // extend (+add)
            const uint32_t rot = ((h2 >> 4) & 3) * 8;
            const uint32_t v = ror(r[rm], rot);
            const uint32_t add = rn == 15 ? 0 : r[rn];
            switch (op1 & 7) {
            case 0: r[rd] = add + (uint32_t)sx(v & 0xFFFF, 16); return;   // SXTAH / SXTH
            case 1: r[rd] = add + (v & 0xFFFF); return;                   // UXTAH / UXTH
            case 2: { const uint32_t lo = (uint32_t)sx(v & 0xFF, 8) & 0xFFFF, hi = (uint32_t)sx((v >> 16) & 0xFF, 8) & 0xFFFF;   // SXTB16
                      r[rd] = rn == 15 ? (lo | (hi << 16)) : (((add & 0xFFFF) + lo) & 0xFFFF) | ((((add >> 16) + hi) & 0xFFFF) << 16); return; }
            case 3: { const uint32_t lo = v & 0xFF, hi = (v >> 16) & 0xFF;   // UXTB16
                      r[rd] = rn == 15 ? (lo | (hi << 16)) : (((add & 0xFFFF) + lo) & 0xFFFF) | ((((add >> 16) + hi) & 0xFFFF) << 16); return; }
            case 4: r[rd] = add + (uint32_t)sx(v & 0xFF, 8); return;     // SXTAB / SXTB
            case 5: r[rd] = add + (v & 0xFF); return;                    // UXTAB / UXTB
            default: break;
            }
        }
        if ((op1 & 0xC) == 8 && (op2 & 0xC) == 8) {   // misc: REV, CLZ, QADD...
            const uint32_t v = r[rm];
            switch (((op1 & 3) << 2) | (op2 & 3)) {
            case 0x0: { bool s = false; r[rd] = (uint32_t)ssat((int64_t)(int32_t)r[rm] + (int32_t)r[rn], 32, s); if (s) Q = true; return; }   // QADD
            case 0x1: { bool s = false; int64_t d = 2LL * (int32_t)r[rn]; int32_t dd = ssat(d, 32, s); r[rd] = (uint32_t)ssat((int64_t)(int32_t)r[rm] + dd, 32, s); if (s) Q = true; return; }
            case 0x2: { bool s = false; r[rd] = (uint32_t)ssat((int64_t)(int32_t)r[rm] - (int32_t)r[rn], 32, s); if (s) Q = true; return; }   // QSUB
            case 0x3: { bool s = false; int64_t d = 2LL * (int32_t)r[rn]; int32_t dd = ssat(d, 32, s); r[rd] = (uint32_t)ssat((int64_t)(int32_t)r[rm] - dd, 32, s); if (s) Q = true; return; }
            case 0x4: r[rd] = (v >> 24) | ((v >> 8) & 0xFF00) | ((v << 8) & 0xFF0000) | (v << 24); return;   // REV
            case 0x5: r[rd] = ((v >> 8) & 0x00FF00FF) | ((v << 8) & 0xFF00FF00); return;                         // REV16
            case 0x6: { uint32_t x = v, o = 0; for (int i = 0; i < 32; i++) { o = (o << 1) | (x & 1); x >>= 1; } r[rd] = o; return; }   // RBIT
            case 0x7: r[rd] = (uint32_t)sx(((v >> 8) & 0xFF) | ((v & 0xFF) << 8), 16); return;                  // REVSH
            case 0x8: {   // SEL
                const uint32_t a = r[rn], b = r[rm]; uint32_t o = 0;
                for (int i = 0; i < 4; i++) o |= (((GE >> i) & 1) ? a : b) & (0xFFu << (8 * i));
                r[rd] = o; return;
            }
            case 0xC: { uint32_t n = 0; if (!v) n = 32; else { uint32_t x = v; while (!(x & 0x80000000u)) { x <<= 1; n++; } } r[rd] = n; return; }   // CLZ
            default: break;
            }
        }
        if ((op1 & 8) && (op2 & 0xC) == 0) { parallel(op1, op2, rn, rd, rm); return; }
        fault(curPc, "undefined data-processing (register)");
    }

    // parallel add/subtract (signed/unsigned/saturating/halving) — rarely used by units; common ones only
    void parallel(uint32_t op1, uint32_t op2, uint32_t rn, uint32_t rd, uint32_t rm) {
        const uint32_t a = r[rn], b = r[rm];
        const bool U = op2 & 4;   // 0=signed 1=unsigned in op2 bit 2
        const uint32_t kind = op2 & 3;   // 0 basic, 1 saturating, 2 halving
        const uint32_t o = op1 & 7;
        auto h16 = [](uint32_t x, int i) { return (x >> (16 * i)) & 0xFFFF; };
        auto b8 = [](uint32_t x, int i) { return (x >> (8 * i)) & 0xFF; };
        uint32_t res = 0;
        if (o == 1 || o == 2 || o == 5 || o == 6 || o == 0 || o == 4) {
            const bool byte = o == 0 || o == 4;
            const int lanes = byte ? 4 : 2, bits = byte ? 8 : 16;
            for (int i = 0; i < lanes; i++) {
                int64_t x = byte ? b8(a, i) : h16(a, i), y = byte ? b8(b, i) : h16(b, i);
                if (!U) { x = sx((uint32_t)x, bits); y = sx((uint32_t)y, bits); }
                int64_t s;
                const bool sub = (o == 4 || o == 6) || (o == 2 && i == 1) || (o == 5 && i == 0);   // SUB8/SUB16, ASX hi? (approx)
                if (o == 2) s = i == 0 ? x - (byte ? 0 : (U ? h16(b, 1) : sx(h16(b, 1), 16))) : x + (U ? h16(b, 0) : sx(h16(b, 0), 16));
                else if (o == 5) s = i == 0 ? x + (U ? h16(b, 1) : sx(h16(b, 1), 16)) : x - (U ? h16(b, 0) : sx(h16(b, 0), 16));
                else s = sub ? x - y : x + y;
                if (kind == 2) s >>= 1;
                else if (kind == 1) { bool q; s = U ? (int64_t)usat(s, bits, q) : (int64_t)ssat(s, bits, q); }
                res |= ((uint32_t)s & ((1u << bits) - 1)) << (bits * i);
            }
            r[rd] = res;
            return;
        }
        fault(curPc, "unsupported parallel op");
    }

    void mulAcc(uint32_t h1, uint32_t h2) {
        const uint32_t op1 = (h1 >> 4) & 7, rn = h1 & 15, ra = h2 >> 12, rd = (h2 >> 8) & 15, op2 = (h2 >> 4) & 3, rm = h2 & 15;
        const uint32_t a = r[rn], b = r[rm];
        switch (op1) {
        case 0:
            if (op2 == 0) { r[rd] = ra == 15 ? a * b : a * b + r[ra]; return; }   // MUL / MLA
            if (op2 == 1) { r[rd] = r[ra] - a * b; return; }                      // MLS
            break;
        case 1: {   // SMULxy / SMLAxy
            const int32_t x = (h2 & 0x20) ? (int32_t)a >> 16 : sx(a & 0xFFFF, 16);
            const int32_t y = (h2 & 0x10) ? (int32_t)b >> 16 : sx(b & 0xFFFF, 16);
            const int64_t p = (int64_t)x * y;
            if (ra == 15) { r[rd] = (uint32_t)p; return; }
            const int64_t s = p + (int32_t)r[ra];
            if (s != (int32_t)s) Q = true;
            r[rd] = (uint32_t)s; return;
        }
        case 2: {   // SMUAD/SMLAD(X)
            const uint32_t bb = (h2 & 0x10) ? ror(b, 16) : b;
            const int64_t p1 = (int64_t)sx(a & 0xFFFF, 16) * sx(bb & 0xFFFF, 16), p2 = (int64_t)((int32_t)a >> 16) * ((int32_t)bb >> 16);
            int64_t s = p1 + p2 + (ra == 15 ? 0 : (int32_t)r[ra]);
            if (s != (int32_t)s) Q = true;
            r[rd] = (uint32_t)s; return;
        }
        case 3: {   // SMULWy / SMLAWy
            const int32_t y = (h2 & 0x10) ? (int32_t)b >> 16 : sx(b & 0xFFFF, 16);
            const int64_t p = ((int64_t)(int32_t)a * y) >> 16;
            if (ra == 15) { r[rd] = (uint32_t)p; return; }
            const int64_t s = p + (int32_t)r[ra];
            if (s != (int32_t)s) Q = true;
            r[rd] = (uint32_t)s; return;
        }
        case 4: {   // SMUSD/SMLSD(X)
            const uint32_t bb = (h2 & 0x10) ? ror(b, 16) : b;
            const int64_t p1 = (int64_t)sx(a & 0xFFFF, 16) * sx(bb & 0xFFFF, 16), p2 = (int64_t)((int32_t)a >> 16) * ((int32_t)bb >> 16);
            r[rd] = (uint32_t)(p1 - p2 + (ra == 15 ? 0 : (int32_t)r[ra])); return;
        }
        case 5: {   // SMMUL(R) / SMMLA(R)
            int64_t p = (int64_t)(int32_t)a * (int32_t)b;
            if (ra != 15) p += (int64_t)(int32_t)r[ra] << 32;
            if (h2 & 0x10) p += 0x80000000LL;
            r[rd] = (uint32_t)(p >> 32); return;
        }
        case 6: {   // SMMLS(R)
            int64_t p = ((int64_t)(int32_t)r[ra] << 32) - (int64_t)(int32_t)a * (int32_t)b;
            if (h2 & 0x10) p += 0x80000000LL;
            r[rd] = (uint32_t)(p >> 32); return;
        }
        case 7: {   // USAD8 / USADA8
            uint32_t s = 0;
            for (int i = 0; i < 4; i++) { const int d = (int)((a >> (8 * i)) & 0xFF) - (int)((b >> (8 * i)) & 0xFF); s += (uint32_t)(d < 0 ? -d : d); }
            r[rd] = ra == 15 ? s : s + r[ra]; return;
        }
        default: break;
        }
        fault(curPc, "undefined multiply");
    }

    void longMul(uint32_t h1, uint32_t h2) {
        const uint32_t op1 = (h1 >> 4) & 7, rn = h1 & 15, rlo = h2 >> 12, rhi = (h2 >> 8) & 15, op2 = (h2 >> 4) & 15, rm = h2 & 15;
        const uint32_t a = r[rn], b = r[rm];
        switch (op1) {
        case 0: { const int64_t p = (int64_t)(int32_t)a * (int32_t)b; r[rlo] = (uint32_t)p; r[rhi] = (uint32_t)((uint64_t)p >> 32); return; }   // SMULL
        case 1: {   // SDIV
            const int32_t x = (int32_t)a, y = (int32_t)b;
            r[rhi] = y == 0 ? 0 : (x == std::numeric_limits<int32_t>::min() && y == -1) ? (uint32_t)x : (uint32_t)(x / y);
            return;
        }
        case 2: { const uint64_t p = (uint64_t)a * b; r[rlo] = (uint32_t)p; r[rhi] = (uint32_t)(p >> 32); return; }   // UMULL
        case 3: r[rhi] = b == 0 ? 0 : a / b; return;   // UDIV
        case 4: {
            if (op2 == 0) { const int64_t acc = (int64_t)(((uint64_t)r[rhi] << 32) | r[rlo]); const int64_t p = acc + (int64_t)(int32_t)a * (int32_t)b; r[rlo] = (uint32_t)p; r[rhi] = (uint32_t)((uint64_t)p >> 32); return; }   // SMLAL
            if ((op2 & 0xC) == 8) {   // SMLALxy
                const int32_t x = (op2 & 2) ? (int32_t)a >> 16 : sx(a & 0xFFFF, 16), y = (op2 & 1) ? (int32_t)b >> 16 : sx(b & 0xFFFF, 16);
                const int64_t acc = (int64_t)(((uint64_t)r[rhi] << 32) | r[rlo]) + (int64_t)x * y;
                r[rlo] = (uint32_t)acc; r[rhi] = (uint32_t)((uint64_t)acc >> 32); return;
            }
            if ((op2 & 0xE) == 0xC) {   // SMLALD(X)
                const uint32_t bb = (op2 & 1) ? ror(b, 16) : b;
                const int64_t acc = (int64_t)(((uint64_t)r[rhi] << 32) | r[rlo]) + (int64_t)sx(a & 0xFFFF, 16) * sx(bb & 0xFFFF, 16) + (int64_t)((int32_t)a >> 16) * ((int32_t)bb >> 16);
                r[rlo] = (uint32_t)acc; r[rhi] = (uint32_t)((uint64_t)acc >> 32); return;
            }
            break;
        }
        case 5: {   // SMLSLD(X)
            const uint32_t bb = (op2 & 1) ? ror(b, 16) : b;
            const int64_t acc = (int64_t)(((uint64_t)r[rhi] << 32) | r[rlo]) + (int64_t)sx(a & 0xFFFF, 16) * sx(bb & 0xFFFF, 16) - (int64_t)((int32_t)a >> 16) * ((int32_t)bb >> 16);
            r[rlo] = (uint32_t)acc; r[rhi] = (uint32_t)((uint64_t)acc >> 32); return;
        }
        case 6: {
            if (op2 == 0) { const uint64_t acc = (((uint64_t)r[rhi] << 32) | r[rlo]) + (uint64_t)a * b; r[rlo] = (uint32_t)acc; r[rhi] = (uint32_t)(acc >> 32); return; }   // UMLAL
            if (op2 == 6) { const uint64_t acc = (uint64_t)a * b + r[rlo] + r[rhi]; r[rlo] = (uint32_t)acc; r[rhi] = (uint32_t)(acc >> 32); return; }   // UMAAL
            break;
        }
        default: break;
        }
        fault(curPc, "undefined long multiply/divide");
    }

    // ================================================================ FPU (cp10/cp11, single precision)
    static float fromBits(uint32_t u) { float f; std::memcpy(&f, &u, 4); return f; }
    static uint32_t toBits(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }
    float S(uint32_t i) const { return fromBits(s[i]); }
    void setS(uint32_t i, float f) {
        // flush-to-zero / default-NaN like the M4 with FZ/DN commonly enabled is not assumed; keep IEEE
        s[i] = toBits(f);
    }
    uint32_t sreg(uint32_t v4, uint32_t bit) const { return (v4 << 1) | bit; }   // Vd:D for single

    void coproc(uint32_t h1, uint32_t h2) {
        const uint32_t coprocN = (h2 >> 8) & 15;
        if ((coprocN & 0xE) != 0xA) { fault(curPc, "non-FPU coprocessor"); return; }
        const uint32_t op1 = (h1 >> 4) & 0x3F;
        const bool dbl = coprocN == 0xB;
        if ((op1 & 0x3E) == 0x04) {   // 64-bit transfers: VMOV two core <-> two S / one D
            const uint32_t rt = h2 >> 12, rt2 = h1 & 15, toCore = (h1 >> 4) & 1;
            const uint32_t vm = h2 & 15, M = (h2 >> 5) & 1;
            uint32_t i0, i1;
            if (dbl) { if (M) { fault(curPc, "D16+"); return; } i0 = vm * 2; i1 = i0 + 1; }
            else { i0 = sreg(vm, M); i1 = i0 + 1; }
            if (toCore) { r[rt] = s[i0]; r[rt2] = s[i1 & 31]; } else { s[i0] = r[rt]; s[i1 & 31] = r[rt2]; }
            return;
        }
        if ((op1 & 0x20) == 0) {   // extension register load/store
            vldst(h1, h2, dbl);
            return;
        }
        if ((op1 & 0x30) == 0x20) {
            if (!(h2 & 0x10)) { vdp(h1, h2, dbl); return; }
            // 8/16/32-bit transfer between core and extension registers
            const uint32_t L = (h1 >> 4) & 1, A = (h1 >> 5) & 7, C2 = (h2 >> 8) & 1;
            if (!C2 && A == 0) {   // VMOV core <-> single
                const uint32_t n = sreg(h1 & 15, (h2 >> 7) & 1), rt = h2 >> 12;
                if (L) r[rt] = s[n]; else s[n] = r[rt];
                return;
            }
            if (!C2 && A == 7) {   // VMSR / VMRS
                const uint32_t rt = h2 >> 12, reg = h1 & 15;
                if (L) {
                    if (reg != 1) { r[rt == 15 ? 0 : rt] = 0; return; }
                    if (rt == 15) { N = fpscr >> 31; Z = (fpscr >> 30) & 1; C = (fpscr >> 29) & 1; V = (fpscr >> 28) & 1; }
                    else r[rt] = fpscr;
                } else if (reg == 1) fpscr = r[rt];
                return;
            }
            if (C2 && A == 0 && dbl) {   // VMOV.32 Dn[x] <-> core
                const uint32_t si = (((h1 & 15) * 2) + ((h1 >> 5) & 1)) & 31;
                if (L) r[h2 >> 12] = s[si]; else s[si] = r[h2 >> 12];
                return;
            }
        }
        fault(curPc, "undefined FPU instruction");
    }

    void vldst(uint32_t h1, uint32_t h2, bool dbl) {
        const uint32_t P = (h1 >> 8) & 1, U = (h1 >> 7) & 1, D = (h1 >> 6) & 1, W = (h1 >> 5) & 1, L = (h1 >> 4) & 1, rn = h1 & 15;
        const uint32_t vd = h2 >> 12, imm8 = h2 & 0xFF;
        const uint32_t first = dbl ? (vd | (D << 4)) * 2 : sreg(vd, D);
        if (P && !W) {   // VLDR / VSTR
            const uint32_t base = rn == 15 ? (pcv() & ~3u) : r[rn];
            const uint32_t a = U ? base + imm8 * 4 : base - imm8 * 4;
            if (L) { s[first & 31] = rd32(a); if (dbl) s[(first + 1) & 31] = rd32(a + 4); }
            else { wr32(a, s[first & 31]); if (dbl) wr32(a + 4, s[(first + 1) & 31]); }
            return;
        }
        // VLDM / VSTM / VPUSH / VPOP
        const uint32_t words = imm8;   // for doubles imm8 = 2*count (FLDMX odd variant treated the same)
        const uint32_t nregs = dbl ? (imm8 / 2) * 2 : imm8;
        uint32_t a = U ? r[rn] : r[rn] - words * 4;
        const uint32_t wbv = U ? r[rn] + words * 4 : r[rn] - words * 4;
        for (uint32_t i = 0; i < nregs; i++) {
            const uint32_t reg = (first + i) & 31;
            if (L) s[reg] = rd32(a); else wr32(a, s[reg]);
            a += 4;
        }
        if (W) r[rn] = wbv;
    }

    float roundInt(float x, uint32_t mode) {
        switch (mode) {
        case 0: return std::nearbyint(x);   // assumes round-to-nearest-even host mode
        case 1: return std::ceil(x);
        case 2: return std::floor(x);
        default: return std::trunc(x);
        }
    }
    void vcmp(float a, float b, bool) {
        if (std::isnan(a) || std::isnan(b)) { fpscr = (fpscr & 0x0FFFFFFFu) | 0x30000000u; return; }   // C V
        uint32_t f;
        if (a == b) f = 0x60000000u;        // Z C
        else if (a < b) f = 0x80000000u;    // N
        else f = 0x20000000u;               // C
        fpscr = (fpscr & 0x0FFFFFFFu) | f;
    }

    void vdp(uint32_t h1, uint32_t h2, bool dbl) {
        if (dbl) { fault(curPc, "double-precision FPU op (not on Cortex-M4)"); return; }
        const uint32_t opc1 = ((h1 >> 4) & 0xB) , opc2 = h1 & 15, opc3 = (h2 >> 6) & 3;
        const uint32_t D = (h1 >> 6) & 1, N = (h2 >> 7) & 1, M = (h2 >> 5) & 1;
        const uint32_t d = sreg(h2 >> 12, D), n = sreg(h1 & 15, N), m = sreg(h2 & 15, M);
        const float a = S(n), b = S(m), dd = S(d);
        const bool op6 = (h2 >> 6) & 1;
        switch (opc1) {
        case 0x0: setS(d, op6 ? dd - a * b : dd + a * b); return;            // VMLA / VMLS
        case 0x1: setS(d, op6 ? -dd - a * b : -dd + a * b); return;          // VNMLA / VNMLS
        case 0x2: setS(d, op6 ? -(a * b) : a * b); return;                    // VNMUL / VMUL
        case 0x3: setS(d, op6 ? a - b : a + b); return;                       // VSUB / VADD
        case 0x8: setS(d, a / b); return;                                      // VDIV
        case 0x9: setS(d, op6 ? -std::fma(a, b, dd) : std::fma(a, b, -dd)); return;   // VFNMA / VFNMS
        case 0xA: setS(d, op6 ? std::fma(-a, b, dd) : std::fma(a, b, dd)); return;   // VFMS / VFMA
        case 0xB: break;
        default: fault(curPc, "undefined VFP data op"); return;
        }
        // opc1 = 1x11: other ops
        if (!(opc3 & 1)) {   // VMOV immediate
            const uint32_t imm8 = ((h1 & 15) << 4) | (h2 & 15);
            const uint32_t sign = imm8 >> 7, b6 = (imm8 >> 6) & 1;
            const uint32_t exp = ((b6 ^ 1) << 7) | (b6 ? 0x7C : 0) | ((imm8 >> 4) & 3);
            const uint32_t bits = (sign << 31) | (exp << 23) | ((imm8 & 15) << 19);
            s[d] = bits;
            return;
        }
        switch (opc2) {
        case 0x0: if (opc3 == 1) s[d] = s[m]; else s[d] = s[m] & 0x7FFFFFFFu; return;   // VMOV reg / VABS
        case 0x1: if (opc3 == 1) s[d] = s[m] ^ 0x80000000u; else setS(d, std::sqrt(b)); return;   // VNEG / VSQRT
        case 0x2: case 0x3: {   // VCVTB/VCVTT half <-> single
            const bool top = opc3 & 2;
            if (opc2 == 2) {   // half -> single
                const uint32_t hbits = top ? (s[m] >> 16) : (s[m] & 0xFFFF);
                setS(d, halfToFloat(hbits));
            } else {
                const uint32_t hb = floatToHalf(b);
                s[d] = top ? ((s[d] & 0xFFFF) | (hb << 16)) : ((s[d] & 0xFFFF0000u) | hb);
            }
            return;
        }
        case 0x4: vcmp(dd, b, opc3 & 2); return;      // VCMP(E) reg
        case 0x5: vcmp(dd, 0.0f, opc3 & 2); return;   // VCMP(E) #0
        case 0x8: {   // VCVT int -> float
            if (opc3 & 2) setS(d, (float)(int32_t)s[m]); else setS(d, (float)s[m]);
            return;
        }
        case 0xA: case 0xB: case 0xE: case 0xF: {   // VCVT fixed-point <-> float
            const bool toFixed = opc2 & 4, unsignedFx = opc2 & 1, sx32 = (h2 >> 7) & 1;
            const uint32_t imm4 = h2 & 15, i = (h2 >> 5) & 1;
            const int size = sx32 ? 32 : 16;
            const int frac = size - (int)((imm4 << 1) | i);
            if (toFixed) {
                const double v = std::trunc((double)dd * std::ldexp(1.0, frac));
                if (unsignedFx) { const double hi = std::ldexp(1.0, size) - 1; s[d] = (uint32_t)(v < 0 ? 0 : v > hi ? hi : v); }
                else { const double hi = std::ldexp(1.0, size - 1) - 1, lo = -std::ldexp(1.0, size - 1); s[d] = (uint32_t)(int32_t)(v < lo ? lo : v > hi ? hi : v); }
                if (size == 16) s[d] &= 0xFFFF;
            } else {
                double v = unsignedFx ? (double)(size == 16 ? (s[d] & 0xFFFF) : s[d]) : (double)(size == 16 ? sx(s[d] & 0xFFFF, 16) : (int32_t)s[d]);
                setS(d, (float)(v * std::ldexp(1.0, -frac)));
            }
            return;
        }
        case 0xC: case 0xD: {   // VCVT(R) float -> int
            const bool sgn = opc2 & 1;
            const bool roundZero = opc3 & 2;
            const uint32_t mode = roundZero ? 3 : ((fpscr >> 22) & 3);
            const double v = roundInt(b, mode);
            if (std::isnan(b)) { s[d] = 0; return; }
            if (sgn) s[d] = (uint32_t)(int32_t)(v > 2147483647.0 ? 2147483647.0 : v < -2147483648.0 ? -2147483648.0 : v);
            else s[d] = (uint32_t)(v > 4294967295.0 ? 4294967295.0 : v < 0 ? 0 : v);
            return;
        }
        default: break;
        }
        fault(curPc, "undefined VFP other op");
    }

    static float halfToFloat(uint32_t h) {
        const uint32_t sgn = (h >> 15) & 1, e = (h >> 10) & 31, m = h & 1023;
        float v;
        if (e == 0) v = std::ldexp((float)m, -24);
        else if (e == 31) v = m ? std::numeric_limits<float>::quiet_NaN() : std::numeric_limits<float>::infinity();
        else v = std::ldexp((float)(m | 1024), (int)e - 25);
        return sgn ? -v : v;
    }
    static uint32_t floatToHalf(float f) {
        uint32_t x = toBits(f);
        const uint32_t sgn = (x >> 16) & 0x8000;
        int e = (int)((x >> 23) & 0xFF) - 127 + 15;
        uint32_t m = x & 0x7FFFFF;
        if (e >= 31) return sgn | 0x7C00;
        if (e <= 0) return sgn;
        return sgn | ((uint32_t)e << 10) | (m >> 13);
    }
};

} // namespace cm4
