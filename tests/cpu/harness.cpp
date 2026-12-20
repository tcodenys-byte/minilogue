#include "cm4.h"
#include <cstdio>
#include <fstream>
#include <map>
#include <random>
#include <string>
#include <vector>
extern "C" {
#define DECLU(n) uint32_t n(uint32_t, uint32_t);
#define DECLF(n) float n(float, float);
#include "tbl.h"
FN_U(DECLU) FN_F(DECLF)
}
int main() {
    std::ifstream f("fns.bin", std::ios::binary);
    std::vector<uint8_t> img((std::istreambuf_iterator<char>(f)), {});
    img.resize(65536);
    std::vector<uint8_t> stack(16384);
    std::map<std::string, uint32_t> sym;
    std::ifstream s("syms.txt"); std::string a, t, n;
    while (s >> a >> t >> n) sym[n] = std::stoul(a, nullptr, 16);
    cm4::Cpu cpu;
    cpu.addRegion(0x20000000, (uint32_t)img.size(), img.data(), true);
    cpu.addRegion(0x10000000, (uint32_t)stack.size(), stack.data(), true);
    std::mt19937 rng(1);
    int bad = 0, total = 0;
    auto rnd = [&]() { uint32_t v = rng(); switch (rng() % 4) { case 0: return v & 0xFF; case 1: return (uint32_t)(int32_t)(int16_t)v; default: return v; } };
#define TU(name) for (int k = 0; k < 2000; k++) { uint32_t x = rnd(), y = rnd(); cpu.r[0] = x; cpu.r[1] = y; \
    auto st = cpu.call(sym[#name], 0x10000000 + 16384, 1000000); uint32_t e = name(x, y); total++; \
    if (st != cm4::Cpu::Status::Ok || cpu.r[0] != e) { if (bad++ < 10) printf("%s(%08x,%08x): got %08x want %08x st=%d %s pc=%08x\n", #name, x, y, cpu.r[0], e, (int)st, cpu.faultWhy, cpu.faultPc); } }
#define TF(name) for (int k = 0; k < 2000; k++) { float x = (float)((int32_t)rng() % 20000) / 97.f, y = (float)((int32_t)rng() % 20000) / 61.f; cpu.setsf(0, x); cpu.setsf(1, y); \
    auto st = cpu.call(sym[#name], 0x10000000 + 16384, 1000000); float e = name(x, y), g = cpu.sf(0); total++; \
    if (st != cm4::Cpu::Status::Ok || !(std::fabs(g - e) <= 1e-4f * (1 + std::fabs(e)))) { if (bad++ < 10) printf("%s(%g,%g): got %g want %g st=%d %s pc=%08x\n", #name, x, y, g, e, (int)st, cpu.faultWhy, cpu.faultPc); } }
    FN_U(TU) FN_F(TF)
    printf("%d/%d mismatches, %llu instructions\n", bad, total, (unsigned long long)cpu.executed);
    return bad != 0;
}
