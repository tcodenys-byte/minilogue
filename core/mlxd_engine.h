// mlxd — the synth engine: 4 voices (2 VCOs + multi engine -> filter -> amp), EG, LFO, voice modes,
// arpeggiator, 16-step sequencer with motion, and the effect chain (mod -> delay -> reverb).
// Plain C++17; the plugin wrapper feeds it MIDI and parameter changes.
#pragma once
#include "logue/logue_host.h"
#include "mlxd_dsp.h"
#include "mlxd_fx.h"
#include "mlxd_program.h"
#include <array>
#include <atomic>
#include <memory>
#include <mutex>

namespace mlxd {

// knob value (0..1023) to cents for the VCO PITCH knobs (piecewise curve: fine near the centre)
inline float pitchCents(int v) {
    struct Pt { int v; float c; };
    static const Pt pts[] = {{0, -1200}, {4, -1200}, {356, -256}, {476, -16}, {492, 0}, {532, 0}, {548, 16}, {668, 256}, {1020, 1200}, {1023, 1200}};
    for (size_t i = 1; i < sizeof(pts) / sizeof(pts[0]); i++)
        if (v <= pts[i].v) {
            const float t = (float)(v - pts[i - 1].v) / (float)std::max(1, pts[i].v - pts[i - 1].v);
            return pts[i - 1].c + t * (pts[i].c - pts[i - 1].c);
        }
    return 1200;
}
inline float bipolarCurve(int v) {   // 0..1023, centre 512 -> -1..1, finer near the centre
    float e = (float)(v - 512) / 511.f;
    e = clampf(e, -1.f, 1.f);
    return e * std::fabs(e);
}
inline float octaveRatio(int o) { return std::exp2((float)(o - 1)); }   // 16' 8' 4' 2' (8' = written pitch)

// unit slot (logue SDK unit file contents) shared by the voices
struct UnitSlot {
    logue::UnitInfo info;
    std::vector<uint8_t> payload;
    bool used() const { return !payload.empty(); }
};

struct NoteEvent { int note; int vel; };

class Engine {
public:
    static constexpr int kVoices = 4;
    Engine() { for (auto& p : pending) p.store(-1); }
    // field changes from the host or the panel, applied at the start of the next block (lock-free)
    std::array<std::atomic<int>, kNumFields> pending;
    Program prog;                                  // current program (written by the wrapper under `lock`)
    std::mutex lock;                               // guards prog and unit changes against the audio thread

    // unit slots: oscillators 16, mod fx 16, delay 8, reverb 8
    std::array<UnitSlot, 16> oscSlots, modSlots;
    std::array<UnitSlot, 8> delSlots, revSlots;
    std::string unitError;                         // last unit problem, for the display

    // performance controls (set from MIDI / the panel)
    std::atomic<float> bend{0.f};                  // -1..1  (joystick X)
    std::atomic<float> joyY{0.f};                  // -1..1  (joystick Y)
    std::atomic<float> aftertouch{0.f};            // 0..1
    std::atomic<bool> seqPlaying{false};           // panel PLAY
    std::atomic<bool> recording{false};            // panel REC
    std::atomic<int> uiStep{-1};                   // step to light on the panel (playing or recording)
    float hostBpm = 120.f; bool hostPlaying = false; double hostPpq = 0; bool hostPpqValid = false;

    void prepare(double sampleRate, int /*maxBlock*/) {
        sr = (float)sampleRate;
        mod.prepare(sr); del.prepare(sr); rev.prepare(sr);
        for (auto& v : voices) v.prepare(sr);
        rebuildUnits = true;
    }

    // ---------------------------------------------------------------- MIDI
    void noteOn(int note, int vel) {
        held.push_back({note, vel});
        if (recording.load()) recordNote(note, vel);
        if (isArp()) { arpNotes(); if (prog.getClamped(VM_TYPE) == 0) latchAdd(note, vel); return; }
        keyOn(note, vel);
    }
    void noteOff(int note) {
        for (size_t i = 0; i < held.size(); i++) if (held[i].note == note) { held.erase(held.begin() + (long)i); break; }
        if (recording.load() && !seqPlaying.load() && held.empty() && chordCount > 0) commitStepChord();
        if (isArp()) { arpNotes(); return; }
        keyOff(note);
    }
    void allNotesOff() {
        held.clear(); latched.clear();
        for (auto& v : voices) v.release();
    }

    // ---------------------------------------------------------------- recording
    // Step recording (REC while stopped): play a note or chord, release the keys and it is written to the
    // current step, which then advances; rest() leaves a step empty. Stopping REC sets the sequence length to
    // the number of steps entered. Real-time recording (REC while playing): notes go into the playing step.
    void startRec() {
        const std::lock_guard<std::mutex> g(lock);
        recStep = 0; recCount = 0; chordCount = 0;
        recording = true;
        uiStep = seqPlaying.load() ? uiStep.load() : 0;
    }
    void stopRec() {
        const std::lock_guard<std::mutex> g(lock);
        if (!seqPlaying.load() && recCount > 0) prog.set(SEQ_LENGTH, recCount);
        recording = false;
        chordCount = 0;
        if (!seqPlaying.load()) uiStep = -1;
    }
    void rest() {   // REST: an empty step (step recording) / clears the playing step (real-time)
        const std::lock_guard<std::mutex> g(lock);
        if (!recording.load()) return;
        const int step = seqPlaying.load() ? std::max(0, seqStep) : recStep;
        clearStep(step);
        if (!seqPlaying.load()) advanceRec();
    }
    void clearSequence() {
        const std::lock_guard<std::mutex> g(lock);
        for (int st = 0; st < 16; st++) clearStep(st);
        prog.set(SEQ_STEP_ON, 0xFFFF);
        prog.set(SEQ_ACTIVE_STEPS, 0xFFFF);
        prog.set(SEQ_LENGTH, 16);
        recStep = 0; recCount = 0; chordCount = 0;
    }

    // ---------------------------------------------------------------- audio
    void process(float* outL, float* outR, int n) {
        std::unique_lock<std::mutex> g(lock, std::try_to_lock);
        if (!g.owns_lock()) { std::fill(outL, outL + n, 0.f); std::fill(outR, outR + n, 0.f); return; }
        for (int f = 0; f < kNumFields; f++) { const int v = pending[(size_t)f].exchange(-1); if (v >= 0) prog.set(f, v); }
        checkUnitSelection();
        if (rebuildUnits) buildUnitInstances();
        readProgram();
        syncUserOsc();
        int done = 0;
        while (done < n) {
            const int m = std::min(32, n - done);
            clocks(m);
            float bufL[32], bufR[32];
            std::fill(bufL, bufL + m, 0.f);
            for (auto& v : voices) if (v.active()) v.render(*this, bufL, m);
            for (int i = 0; i < m; i++) { bufL[i] = std::isfinite(bufL[i]) ? bufL[i] * level : 0.f; bufR[i] = bufL[i]; }
            effects(bufL, bufR, m);
            for (int i = 0; i < m; i++) { outL[done + i] = softClip(bufL[i]); outR[done + i] = softClip(bufR[i]); }
            done += m;
        }
    }

    // call after replacing prog wholesale (program load) or a unit slot
    void programChanged() { rebuildUnits = true; seqStep = -1; seqPos = 0; latched.clear(); for (auto& v : voices) v.release(); }
    void unitsChanged() { rebuildUnits = true; }

    // gentle output saturation: transparent below about -3 dBFS, rounds off peaks above full scale
    static float softClip(float x) {
        const float a = std::fabs(x);
        if (a < 0.7f) return x;
        const float over = (a - 0.7f) / 0.3f;
        return std::copysign(0.7f + 0.3f * fastTanh(over), x);
    }

    int gatedVoices() const { int n = 0; for (auto& v : voices) if (v.gate) n++; return n; }
    std::vector<int> gatedNotes() const { std::vector<int> r; for (auto& v : voices) if (v.gate) r.push_back(v.note); return r; }

    // the display shows this
    std::string status() const { return unitError; }
    float scope[128] = {};   // last output samples for the display oscilloscope
    int scopePos = 0;

private:
    // ---------------------------------------------------------------- cached program values
    struct Cache {
        int vco1Wave, vco1Oct, vco2Wave, vco2Oct, sync, ring, multiType, selNoise, selVpm, selUser, multiOct;
        float vco1Cents, vco2Cents, vco1Shape, vco2Shape, crossMod;
        float multiShape, multiShift, vco1Lvl, vco2Lvl, multiLvl;
        float cutoff, res, drive, keytrack, cutVel, ampVel;
        int egTarget, lfoWave, lfoMode, lfoTarget, lfoTargetOsc, lfoKeySync, lfoVoiceSync;
        float egInt, lfoRate, lfoInt;
        int vmType, vmDepth, keyTrig, egLegato, portaMode;
        float porta;
        float transpose, tuning;
        int bendUp, bendDown;
        int joyPlus, joyMinus, atAssign; float joyPlusRange, joyMinusRange;
        float vpm[6];
    } c{};
    float level = 1.f;
    bool rebuildUnits = true;

    float sr = 48000.f;
    std::vector<NoteEvent> held, latched;
    ModFx mod; Delay del; Reverb rev;
    std::unique_ptr<logue::Instance> modUnit, delUnit, revUnit;
    int modUnitIdx = -1, delUnitIdx = -1, revUnitIdx = -1, oscUnitIdx = -1;
    Lfo sharedLfo;
    Rng rng;
    float drywet[2] = {0.5f, 0.5f};

    // modulation targets for joystick / aftertouch (index = program assign value)
    float modOffset[29] = {};

    // ---------------------------------------------------------------- voices
    struct Voice {
        Vco v1, v2; Vcf vcf; Adsr aeg; AdEnv eg; Lfo lfo; Rng noise;
        Biquad nf; float hold = 0, holdCnt = 0;
        float vpmPh = 0, vpmMPh = 0, vpmFb = 0; AdEnv vpmEnv;
        std::unique_ptr<logue::Instance> user;
        float ubuf[64] = {}; float upos = 64; int ufill = 0; float uprev = 0;
        int note = -1; float vel = 1.f; bool gate = false; uint32_t age = 0;
        float pitch = 60.f, pitchTarget = 60.f, detune = 0.f;
        float dcBlock = 0, dcPrev = 0;

        void prepare(float) { aeg = {}; eg = {}; vcf.reset(); }
        bool active() const { return aeg.active(); }
        void release() { gate = false; aeg.gate(false); if (user) user->oscNoteOff((uint16_t)(std::max(0, note) << 8)); }

        void start(Engine& e, int n, int velocity, bool legato, float det) {
            const bool wasActive = active() && gate;
            note = n; vel = velocity / 127.f; gate = true; detune = det;
            pitchTarget = (float)n;
            if (!wasActive || e.c.porta <= 0.f) pitch = pitchTarget;
            const bool leg = legato && wasActive && e.c.egLegato;
            aeg.gate(true, leg);
            eg.trigger(leg);
            vpmEnv.trigger(leg);
            if (e.c.lfoKeySync && !leg) lfo.reset();
            if (!leg && e.c.multiType != 2) { v1.phase = 0; v2.phase = 0; }
            if (user) user->oscNoteOn((uint16_t)(n << 8));
        }

        void render(Engine& e, float* out, int m) {
            const Cache& c = e.c;
            const float sr = e.sr;
            aeg.set(sr, e.prog.get(AEG_A), e.prog.get(AEG_D), e.prog.get(AEG_S), e.prog.get(AEG_R));
            eg.set(sr, e.prog.get(EG_A), e.prog.get(EG_D));
            vpmEnv.set(sr, (int)clampf(c.vpm[3] * 1023.f, 0, 1023), (int)clampf(300.f + c.vpm[4] * 700.f, 0, 1023));
            // portamento (per block)
            if (c.porta > 0.f) {
                const float rate = 1.f - std::exp(-(float)m / (sr * (0.002f + 2.5f * c.porta * c.porta)));
                pitch += (pitchTarget - pitch) * rate;
            } else pitch = pitchTarget;

            // LFO (per block)
            Lfo& L = c.lfoVoiceSync ? e.sharedLfo : lfo;
            const float lfoHz = e.lfoHz();
            if (!c.lfoVoiceSync) L.advance(lfoHz * (float)m / sr, c.lfoMode == 0);
            const float lfoV = L.value(c.lfoWave) * c.lfoInt;

            const float bendSemis = e.bend.load() >= 0 ? e.bend.load() * c.bendUp : e.bend.load() * c.bendDown;
            const float base = pitch + c.transpose + c.tuning + bendSemis + detune;
            for (int i = 0; i < m; i++) {
                const float env = aeg.tick();
                const float egv = eg.tick();
                // pitch modulation in semitones
                float pAll = 0, p2 = 0;
                const float egCents = egv * c.egInt * 48.f;                  // EG INT: up to 4 octaves
                if (c.egTarget == 2) pAll += egCents; else if (c.egTarget == 1) p2 += egCents;
                float lfoPitch = 0, lfoShape = 0, lfoCut = 0;
                if (c.lfoTarget == 2) lfoPitch = lfoV * 12.f;
                else if (c.lfoTarget == 1) lfoShape = lfoV;
                else lfoCut = lfoV * 4.f;
                const bool lfoVco = c.lfoTargetOsc != 3, lfoVco1 = c.lfoTargetOsc <= 1, lfoMulti = c.lfoTargetOsc == 0 || c.lfoTargetOsc == 3;
                const float n1 = base + c.vco1Cents / 100.f + pAll + e.modOffset[3] * 12.f + (lfoVco && lfoVco1 ? lfoPitch : 0);
                const float n2 = base + c.vco2Cents / 100.f + pAll + p2 + e.modOffset[5] * 12.f + (lfoVco ? lfoPitch : 0);
                const float f1 = noteToHz(n1) * octaveRatio(c.vco1Oct);
                const float f2 = noteToHz(n2) * octaveRatio(c.vco2Oct);
                const float sh1 = clampf(c.vco1Shape + e.modOffset[4] + (lfoVco && lfoVco1 ? lfoShape : 0), 0.f, 1.f);
                const float sh2 = clampf(c.vco2Shape + e.modOffset[6] + (lfoVco ? lfoShape : 0), 0.f, 1.f);
                const float o1 = v1.tick(c.vco1Wave, sh1, f1 / sr);
                // cross modulation: VCO1 frequency-modulates VCO2
                const float xm = clampf(c.crossMod + e.modOffset[7], 0.f, 1.f);
                const float fm = 1.f + xm * xm * 6.f * o1;
                const float o2raw = v2.tick(c.vco2Wave, sh2, (f2 * fm) / sr, c.sync && v1.wrapped ? v1.wrapFrac : -1.f);
                const float o2 = c.ring ? o1 * o2raw * 1.4f : o2raw;
                // multi engine
                const float nm = base + pAll + (lfoMulti ? lfoPitch : 0);
                const float mshape = clampf(c.multiShape + e.modOffset[8] + (lfoMulti ? lfoShape : 0), 0.f, 1.f);
                const float om = multi(e, nm, mshape, env);
                const float lv1 = clampf(c.vco1Lvl + e.modOffset[9], 0, 1), lv2 = clampf(c.vco2Lvl + e.modOffset[10], 0, 1), lvm = clampf(c.multiLvl + e.modOffset[11], 0, 1);
                float mix = (o1 * lv1 + o2 * lv2) * 0.42f;
                float post = 0;
                if (e.multiRoutingPost) post = om * lvm * 0.42f; else mix += om * lvm * 0.42f;
                // filter
                const float velCut = (vel - 0.6f) * c.cutVel * 3.f;
                const float keyOct = (pitch - 60.f) / 12.f * c.keytrack;
                float cutOct = c.cutoff + e.modOffset[12] * 10.f + keyOct + velCut + lfoCut + (c.egTarget == 0 ? egv * c.egInt * 8.f : 0.f);
                const float fc = 20.f * std::exp2(clampf(cutOct, -1.f, 11.f));
                const float res = clampf(c.res + e.modOffset[13], 0.f, 1.f);
                float y = vcf.process(mix, fc, res, c.drive, sr) + post;
                // amp
                const float ampVel = 1.f - c.ampVel * (1.f - vel);
                y *= env * ampVel;
                // DC blocker
                const float dc = y - dcPrev + 0.995f * dcBlock; dcPrev = y; dcBlock = dc;
                out[i] += dc;
            }
            age++;
        }

        // the multi engine: noise / VPM / user oscillator
        float multi(Engine& e, float note, float shape, float env) {
            const Cache& c = e.c;
            const float sr = e.sr;
            const float oct = octaveRatio(c.multiOct);
            if (c.multiType == 0) {   // NOISE
                float w = noise.bipolar();
                switch (c.selNoise) {
                case 0: nf.highpass(40.f * std::exp2(shape * 9.f), 0.7f + c.multiShift * 3.f, sr); return nf(w);
                case 1: nf.lowpass(60.f * std::exp2(shape * 8.5f), 0.7f + c.multiShift * 3.f, sr); return nf(w) * 1.3f;
                case 2: {   // PEAK: resonant band at a key-tracked frequency
                    const float f = noteToHz(note) * oct * std::exp2((shape - 0.5f) * 4.f);
                    nf.bandpass(f, 1.f + c.multiShift * 40.f, sr);
                    return nf(w) * (2.f + c.multiShift * 6.f);
                }
                default: {  // DECIM: sample-rate reduction keyed to the note
                    const float f = noteToHz(note) * oct * std::exp2((shape - 0.3f) * 6.f);
                    holdCnt += f / sr;
                    if (holdCnt >= 1.f) { holdCnt -= std::floor(holdCnt); hold = w; }
                    const float bits = 2.f + (1.f - c.multiShift) * 12.f;
                    const float q = std::exp2(bits);
                    return std::round(hold * q) / q;
                }
                }
            }
            if (c.multiType == 1) return vpm(e, note + 12.f * (c.multiOct - 1), shape, env);
            // USER oscillator, run at 48 kHz and resampled
            if (!user || !user->ok) return 0.f;
            const float step = 48000.f / sr;
            upos += step;
            while (upos >= (float)ufill) {
                if (ufill > 0) { uprev = ubuf[ufill - 1]; upos -= (float)ufill; }
                const float nn = clampf(note + 12.f * (c.multiOct - 1), 0.f, 151.f);
                const uint16_t p = (uint16_t)((int)nn << 8 | (int)((nn - std::floor(nn)) * 255.f));
                if (!user->oscCycle(p, 0.f, ubuf, 64)) { e.unitError = user->error; return 0.f; }
                ufill = 64;
                if (upos < 0) upos = 0;
            }
            const int i0 = (int)upos; const float fr = upos - (float)i0;
            const float a = i0 == 0 ? uprev : ubuf[i0 - 1], b = ubuf[std::min(i0, 63)];
            return lerpf(a, b, fr);
        }

        // VPM: phase modulation pair with feedback, noise, modulator envelope and key tracking
        float vpm(Engine& e, float note, float shape, float env) {
            const Cache& c = e.c;
            const int t = c.selVpm;
            static const float ratio[16] = {1, 2, 3, 0.5f, 1, 2, 1, 3, 1.002f, 2.003f, 1, 3.5f, 1, 2, 7.1f, 1.41f};
            static const int carrier[16] = {0, 0, 0, 0, 1, 1, 2, 2, 0, 1, 0, 0, 0, 0, 0, 2};
            const float shift = c.multiShift;
            const float r = ratio[t] * (shift < 0.02f ? 1.f : std::round(1.f + shift * 7.f) * 0.5f + (shift >= 0.02f ? 0.5f : 0.f));
            const float f = noteToHz(note);
            const float dt = f / e.sr;
            vpmPh += dt; if (vpmPh >= 1.f) vpmPh -= 1.f;
            vpmMPh += dt * r; if (vpmMPh >= 1.f) vpmMPh -= std::floor(vpmMPh);
            const float fbAmt = (t == 8 || t == 9 ? 0.6f : 0.15f) + c.vpm[0] * 0.8f;
            float modulator = std::sin(kTwoPi * vpmMPh + vpmFb * fbAmt);
            vpmFb = modulator;
            const float menv = (t == 12 || t == 13) ? vpmEnv.tick() : 1.f;
            (void)vpmEnv;
            const float kt = std::exp2(-(note - 60.f) / 24.f * c.vpm[5]);
            float index = shape * 4.f * kt * (1.f + c.vpm[2] * (env - 0.5f)) * menv;
            float air = (t == 10 || t == 11 ? 0.35f : 0.f) + c.vpm[1] * 0.4f;
            if (air > 0) modulator += noise.bipolar() * air;
            const float ph = vpmPh + index * modulator * 0.159f;
            float y;
            switch (carrier[t]) {
            case 1: { float p = ph - std::floor(ph); y = 1.f - 2.f * p; break; }
            case 2: { float p = ph - std::floor(ph); y = p < 0.5f ? 0.8f : -0.8f; break; }
            default: y = std::sin(kTwoPi * ph); break;
            }
            if (t == 14) y = fastTanh(y * (1.f + shape * 3.f));                 // CREEP
            if (t == 15) { nf.bandpass(700.f + 1800.f * shape, 4.f, e.sr); y = 0.6f * y + nf(y) * 1.5f; }   // THROAT
            return y * 0.9f;
        }
    };
    std::array<Voice, kVoices> voices;
    uint32_t voiceClock = 0;

    // ---------------------------------------------------------------- program -> cache
    void readProgram() {
        const Program& p = prog;
        auto u = [&](int f) { return p.getClamped(f) / 1023.f; };
        c.vco1Wave = p.getClamped(VCO1_WAVE); c.vco1Oct = p.getClamped(VCO1_OCT);
        c.vco2Wave = p.getClamped(VCO2_WAVE); c.vco2Oct = p.getClamped(VCO2_OCT);
        c.vco1Cents = pitchCents(p.getClamped(VCO1_PITCH)); c.vco2Cents = pitchCents(p.getClamped(VCO2_PITCH));
        c.vco1Shape = u(VCO1_SHAPE); c.vco2Shape = u(VCO2_SHAPE);
        c.sync = p.getClamped(SYNC); c.ring = p.getClamped(RING); c.crossMod = u(CROSS_MOD);
        c.multiType = p.getClamped(MULTI_TYPE);
        c.selNoise = p.getClamped(SEL_NOISE); c.selVpm = p.getClamped(SEL_VPM); c.selUser = p.getClamped(SEL_USER);
        c.multiOct = p.getClamped(MULTI_OCT);
        const int shapeF = c.multiType == 0 ? SHAPE_NOISE : c.multiType == 1 ? SHAPE_VPM : SHAPE_USER;
        const int shiftF = c.multiType == 0 ? SSHAPE_NOISE : c.multiType == 1 ? SSHAPE_VPM : SSHAPE_USER;
        c.multiShape = u(shapeF); c.multiShift = u(shiftF);
        auto lvl = [&](int f) { const float x = u(f); return x * x * 0.6f + x * 0.4f; };
        c.vco1Lvl = lvl(VCO1_LEVEL); c.vco2Lvl = lvl(VCO2_LEVEL); c.multiLvl = lvl(MULTI_LEVEL);
        c.cutoff = u(CUTOFF) * 10.f;   // octaves above 20 Hz
        c.res = u(RESONANCE);
        static const float drv[3] = {1.f, 2.2f, 4.5f};
        c.drive = drv[p.getClamped(DRIVE)];
        c.keytrack = p.getClamped(KEYTRACK) * 0.5f;
        c.cutVel = p.getClamped(CUTOFF_VEL) / 127.f;
        c.ampVel = p.getClamped(AMP_VEL) / 127.f;
        c.egTarget = p.getClamped(EG_TARGET); c.egInt = bipolarCurve(p.getClamped(EG_INT));
        c.lfoWave = p.getClamped(LFO_WAVE); c.lfoMode = p.getClamped(LFO_MODE); c.lfoTarget = p.getClamped(LFO_TARGET);
        c.lfoRate = (float)p.getClamped(LFO_RATE); c.lfoInt = bipolarCurve(p.getClamped(LFO_INT));
        c.lfoTargetOsc = p.getClamped(LFO_TARGET_OSC);
        c.lfoKeySync = p.getClamped(LFO_KEY_SYNC); c.lfoVoiceSync = p.getClamped(LFO_VOICE_SYNC);
        c.vmType = p.get(VM_TYPE); c.vmDepth = p.getClamped(VM_DEPTH);
        c.keyTrig = p.getClamped(KEY_TRIG); c.egLegato = p.getClamped(EG_LEGATO);
        c.porta = p.getClamped(PORTAMENTO) / 127.f;
        c.portaMode = p.getClamped(PORTA_MODE);
        c.transpose = (float)(p.getClamped(PROG_TRANSPOSE) - 13);
        c.tuning = (p.getClamped(PROG_TUNING) - 50) / 100.f;
        c.bendUp = p.getClamped(BEND_UP); c.bendDown = p.getClamped(BEND_DOWN);
        c.joyPlus = p.getClamped(JOY_PLUS_ASSIGN); c.joyMinus = p.getClamped(JOY_MINUS_ASSIGN);
        c.joyPlusRange = (p.getClamped(JOY_PLUS_RANGE) - 100) / 100.f; c.joyMinusRange = (p.getClamped(JOY_MINUS_RANGE) - 100) / 100.f;
        c.atAssign = p.getClamped(AT_ASSIGN);
        for (int i = 0; i < 6; i++) c.vpm[i] = (p.getClamped(VPM_P1 + i) - 100) / 100.f;
        multiRoutingPost = p.getClamped(MULTI_ROUTING) != 0;
        level = 0.9f * (float)p.getClamped(PROG_LEVEL) / 102.f;
        drywet[0] = p.getClamped(DLY_DRYWET) / 1024.f;
        drywet[1] = p.getClamped(REV_DRYWET) / 1024.f;
        // joystick / aftertouch to targets (offsets in knob units 0..1)
        std::fill(std::begin(modOffset), std::end(modOffset), 0.f);
        const float jy = joyY.load(), at = aftertouch.load();
        if (jy > 0) modOffset[c.joyPlus] += jy * c.joyPlusRange;
        if (jy < 0) modOffset[c.joyMinus] += -jy * c.joyMinusRange;
        if (c.atAssign) modOffset[c.atAssign] += at;
        // motion sequence values are applied in clocks()
        for (int s = 0; s < 4; s++) motionApply(s);
    }
    bool multiRoutingPost = false;

    // ---------------------------------------------------------------- clocks: LFO (shared), arp, sequencer
    float lfoHz() const {
        if (c.lfoMode == 2) {   // BPM sync: 16 divisions, 4 bars .. 1/16
            static const float beats[16] = {16, 8, 4, 3, 2, 1.5f, 4.f / 3, 1, 0.75f, 2.f / 3, 0.5f, 1.f / 3, 0.25f, 1.f / 6, 0.125f, 1.f / 12};
            const int idx = std::min(15, (int)(c.lfoRate * 16.f / 1024.f));
            return bpm() / 60.f / beats[idx];
        }
        return 0.05f * std::exp2(c.lfoRate / 1023.f * 10.2f);
    }
    float bpm() const { return hostPlaying || hostBpm > 0 ? (hostPlaying ? hostBpm : prog.getClamped(SEQ_BPM) / 10.f) : 120.f; }

    bool arpWasEmpty = true;
    double arpPhase = 0; int arpIndex = 0; int arpNote = -1; int arpOct = 0; bool arpUp = true;
    double seqPos = 0; int seqStep = -1; std::array<int, 8> seqNotesOn{}; int seqNotesCount = 0; double seqGateEnd = 0;
    std::array<int, 4> motionVal{{-1, -1, -1, -1}};

    void clocks(int m) {
        if (c.lfoVoiceSync) sharedLfo.advance(lfoHz() * (float)m / sr, c.lfoMode == 0);
        const double beatsPerSample = bpm() / 60.0 / sr;
        if (isArp()) runArp(m, beatsPerSample);
        runSeq(m, beatsPerSample);
    }

    bool isArp() const { const int t = prog.get(VM_TYPE); return t == 1 || t == 0; }

    // ---- voice allocation
    Voice* freeVoice() {
        Voice* best = nullptr; uint32_t oldest = UINT32_MAX;
        for (auto& v : voices) if (!v.active()) return &v;
        for (auto& v : voices) if (!v.gate && v.age < oldest) { oldest = v.age; best = &v; }
        if (best) return best;
        for (auto& v : voices) if (v.age < oldest || !best) { oldest = v.age; best = &v; }
        return best;
    }
    void keyOn(int note, int vel) {
        const int t = prog.get(VM_TYPE);
        const int depth = prog.getClamped(VM_DEPTH);
        voiceClock++;
        if (t == 3) {   // UNISON: all voices, detuned
            const float det = depth / 1023.f * 0.5f;   // up to 50 cents
            static const float spread[4] = {-1.f, -0.33f, 0.33f, 1.f};
            for (int i = 0; i < kVoices; i++) { voices[i].age = voiceClock; voices[i].start(*this, note, vel, true, spread[i] * det); }
            return;
        }
        if (t == 2) {   // CHORD
            static const int chords[15][4] = {{0, 0, 0, 0}, {0, 7, 12, 19}, {0, 2, 7, 12}, {0, 3, 7, 12}, {0, 4, 7, 12}, {0, 5, 7, 12},
                                              {0, 3, 7, 10}, {0, 4, 7, 10}, {0, 5, 7, 10}, {0, 4, 7, 11}, {0, 4, 8, 12},
                                              {0, 3, 6, 12}, {0, 3, 6, 10}, {0, 3, 7, 11}, {0, 4, 6, 11}};
            const int idx = depth <= 1 ? 0 : std::min(14, 1 + (depth - 2) / 73);
            for (int i = 0; i < kVoices; i++) {
                if (idx == 0 && i > 0) { voices[i].release(); continue; }
                voices[i].age = voiceClock;
                voices[i].start(*this, note + chords[idx][i], vel, true, 0.f);
            }
            return;
        }
        // POLY (depth > 255: duo, two voices per note detuned)
        if (depth > 255) {
            const float det = (depth - 256) / 767.f * 0.4f;
            for (int k = 0; k < 2; k++) { Voice* v = freeVoice(); v->age = voiceClock; v->start(*this, note, vel, false, k ? det : -det); }
            return;
        }
        // retrigger a voice already playing this note
        for (auto& v : voices) if (v.gate && v.note == note) { v.age = voiceClock; v.start(*this, note, vel, false, 0.f); return; }
        Voice* v = freeVoice();
        v->age = voiceClock;
        v->start(*this, note, vel, false, 0.f);
    }
    void keyOff(int note) {
        const int t = prog.get(VM_TYPE);
        if (t == 3 || t == 2) {
            if (!held.empty() && !isArp()) { keyOn(held.back().note, held.back().vel); return; }   // legato to the last held note
            for (auto& v : voices) v.release();
            return;
        }
        for (auto& v : voices) if (v.gate && v.note == note) v.release();
    }

    // ---- arpeggiator
    void latchAdd(int note, int vel) {
        if (held.size() == 1) latched.clear();
        latched.push_back({note, vel});
    }
    std::vector<NoteEvent> arpSource() const { return prog.get(VM_TYPE) == 0 && held.empty() ? latched : (prog.get(VM_TYPE) == 0 ? latched : held); }
    void arpNotes() {}
    void runArp(int m, double bps) {
        static const double rateBeats[11] = {4, 2, 1, 0.5, 1.0 / 3, 0.25, 1.0 / 6, 0.125, 1.0 / 12, 1.0 / 16, 1.0 / 24};
        const double len = rateBeats[std::min(10, prog.getClamped(ARP_RATE))];
        const double gate = prog.getClamped(ARP_GATE) / 72.0 * 0.98;
        std::vector<NoteEvent> src = arpSource();
        // start on the first note immediately (keys pressed or a sequence step), not at the next arp tick
        if (!src.empty() && arpWasEmpty) { arpPhase = 1.0; arpIndex = 0; }
        arpWasEmpty = src.empty();
        for (int i = 0; i < m; i++) {
            arpPhase += bps / len;
            if (arpNote >= 0 && arpPhase >= gate) { stopArpNote(); }
            if (arpPhase >= 1.0) {
                arpPhase -= 1.0;
                if (src.empty()) { arpIndex = 0; continue; }
                stopArpNote();
                const int n = pickArp(src);
                arpNote = n;
                keyOnArp(n, 100);
            }
        }
        if (src.empty() && arpNote >= 0) stopArpNote();
    }
    void keyOnArp(int n, int vel) { voiceClock++; Voice* v = freeVoice(); v->age = voiceClock; v->start(*this, n, vel, false, 0.f); }
    void stopArpNote() { if (arpNote >= 0) { for (auto& v : voices) if (v.gate && v.note == arpNote) v.release(); arpNote = -1; } }
    int pickArp(std::vector<NoteEvent> src) {
        std::sort(src.begin(), src.end(), [](const NoteEvent& a, const NoteEvent& b) { return a.note < b.note; });
        // 13 types over the VOICE MODE DEPTH range: MANUAL1/2 RISE1/2 FALL1/2 RISEFALL1/2 POLY1/2 RANDOM1/2/3
        const int type = std::min(12, prog.getClamped(VM_DEPTH) * 13 / 1024);
        const int octs = (type == 12) ? 3 : (type % 2 == 1) ? 2 : 1;
        const int n = (int)src.size();
        std::vector<int> seq;
        if (type <= 1) { for (int o = 0; o < octs; o++) for (auto& e : held.empty() ? src : held) seq.push_back(e.note + 12 * o); }
        else if (type <= 3) { for (int o = 0; o < octs; o++) for (int k = 0; k < n; k++) seq.push_back(src[(size_t)k].note + 12 * o); }
        else if (type <= 5) { for (int o = octs - 1; o >= 0; o--) for (int k = n - 1; k >= 0; k--) seq.push_back(src[(size_t)k].note + 12 * o); }
        else if (type <= 7) {
            for (int o = 0; o < octs; o++) for (int k = 0; k < n; k++) seq.push_back(src[(size_t)k].note + 12 * o);
            for (int i = (int)seq.size() - 2; i > 0; i--) seq.push_back(seq[(size_t)i]);
        } else if (type <= 9) {   // POLY: all held notes at once (one octave step per cycle on POLY2)
            const int o = type == 9 ? (arpIndex++ % 2) : 0;
            for (int k = 1; k < n; k++) keyOnArp(src[(size_t)k].note + 12 * o, 100);
            return src[0].note + 12 * o;
        } else {
            const int k = (int)(rng.next() % (uint32_t)(n * octs));
            return src[(size_t)(k % n)].note + 12 * (k / n);
        }
        if (seq.empty()) return src[0].note;
        const int r = seq[(size_t)(arpIndex % (int)seq.size())];
        arpIndex++;
        return r;
    }

    // ---- sequencer (plays the program's 16 steps when PLAY is on)
    int recStep = 0, recCount = 0, chordCount = 0;
    int chordNotes[8] = {}, chordVels[8] = {};
    void writeStepNote(int step, int slot, int note, int vel) {
        uint8_t* p = &prog.raw[(size_t)(kStepBase + step * kStepSize)];
        const int gate = prog.getClamped(SEQ_GATE);
        p[slot] = (uint8_t)note;
        p[8 + slot] = (uint8_t)std::max(1, vel);
        p[16 + slot] = (uint8_t)(0x80 | (gate & 0x7F));
        prog.set(SEQ_STEP_ON, prog.get(SEQ_STEP_ON) | (1 << step));
        prog.set(SEQ_ACTIVE_STEPS, prog.get(SEQ_ACTIVE_STEPS) | (1 << step));
    }
    void clearStep(int step) {
        uint8_t* p = &prog.raw[(size_t)(kStepBase + step * kStepSize)];
        std::memset(p, 0, 24);   // notes, velocities, gates (motion data kept)
    }
    void advanceRec() {
        recStep++;
        recCount = std::max(recCount, recStep);
        if (recStep >= 16) { prog.set(SEQ_LENGTH, 16); recording = false; uiStep = -1; return; }
        uiStep = recStep;
    }
    void recordNote(int note, int vel) {
        const std::lock_guard<std::mutex> g(lock);
        if (seqPlaying.load()) {   // real-time: add to the step that is playing
            const int step = std::max(0, seqStep);
            int slot = -1;
            for (int k = 0; k < 8; k++) if (prog.stepNote(step, k) == note && prog.stepVelocity(step, k)) { slot = k; break; }
            if (slot < 0) for (int k = 0; k < 8; k++) if (!prog.stepVelocity(step, k) || !prog.stepNote(step, k)) { slot = k; break; }
            if (slot >= 0) writeStepNote(step, slot, note, vel);
            return;
        }
        if (chordCount < 8) { chordNotes[chordCount] = note; chordVels[chordCount] = vel; chordCount++; }
    }
    void commitStepChord() {
        const std::lock_guard<std::mutex> g(lock);
        clearStep(recStep);
        for (int k = 0; k < chordCount; k++) writeStepNote(recStep, k, chordNotes[k], chordVels[k]);
        chordCount = 0;
        advanceRec();
    }

    void runSeq(int m, double bps) {
        const bool play = seqPlaying.load();
        if (!play) {
            if (seqStep >= 0) { seqNotesOff(); seqStep = -1; seqPos = 0; for (auto& mv : motionVal) mv = -1; uiStep = recording.load() ? recStep : -1; }
            return;
        }
        static const double resBeats[5] = {0.25, 0.5, 1.0, 2.0, 4.0};
        const double stepBeats = resBeats[prog.getClamped(SEQ_RESOLUTION)];
        const int length = std::max(1, prog.getClamped(SEQ_LENGTH));
        if (hostPlaying && hostPpqValid) {
            // follow the host position
            const double sw = (prog.getClamped(SEQ_SWING) - 75) / 150.0;
            const double pos = hostPpq / stepBeats;
            const double pair = std::floor(pos / 2.0), inPair = pos - pair * 2.0;   // 0..2 within a pair of steps
            int step; double frac;
            if (inPair < 1.0 + sw) { step = (int)(pair * 2) % length; frac = inPair / (1.0 + sw); }
            else { step = (int)(pair * 2 + 1) % length; frac = (inPair - 1.0 - sw) / (1.0 - sw); }
            if (step != seqStep) { seqStart(step); }
            if (frac >= seqGateEnd) seqNotesOff();
            hostPpq += bps * m;
            return;
        }
        // swing: in each pair of steps the first is longer and the second shorter (or the reverse)
        const double sw = (prog.getClamped(SEQ_SWING) - 75) / 150.0;   // -0.5 .. +0.5 of a step
        for (int i = 0; i < m; i++) {
            if (seqStep < 0) { seqPos = 0; seqStart(0); continue; }
            const double len = (seqStep % 2 == 0) ? 1.0 + sw : 1.0 - sw;
            seqPos += bps / stepBeats / len;
            if (seqNotesCount && seqPos >= seqGateEnd) seqNotesOff();
            if (seqPos >= 1.0) { seqPos -= 1.0; seqStart((seqStep + 1) % length); }
        }
    }
    // sequencer notes go through the voice modes like played notes (unison, chord, poly/duo; in ARP modes
    // they feed the arpeggiator as held notes)
    void seqNoteOn(int note, int vel) {
        if (isArp()) { held.push_back({note, vel}); return; }
        keyOn(note, vel);
    }
    void seqNoteOff(int note) {
        if (isArp()) {
            for (size_t i = 0; i < held.size(); i++) if (held[i].note == note) { held.erase(held.begin() + (long)i); break; }
            return;
        }
        const int t = prog.get(VM_TYPE);
        if (t == 3 || t == 2) {   // mono modes: release only if no other sequence note started since
            for (auto& v : voices) if (v.gate && (v.note == note || t == 2)) v.release();
            return;
        }
        for (auto& v : voices) if (v.gate && v.note == note) v.release();
    }
    void seqNotesOff() {
        for (int k = 0; k < seqNotesCount; k++) seqNoteOff(seqNotesOn[(size_t)k]);
        seqNotesCount = 0;
    }
    void seqStart(int step) {
        seqNotesOff();
        seqStep = step;
        uiStep = step;
        const int stepOn = prog.get(SEQ_STEP_ON), active = prog.get(SEQ_ACTIVE_STEPS), motionOn = prog.get(SEQ_MOTION_ON);
        // motion
        for (int s = 0; s < 4; s++) {
            if (!prog.motionOn(s) || !(motionOn & (1 << step)) || !(prog.motionStepMask(s) & (1 << step)) || !prog.motionParam(s)) { motionVal[(size_t)s] = -1; continue; }
            motionVal[(size_t)s] = prog.motionValue(step, s);
        }
        if (!(active & (1 << step)) || !(stepOn & (1 << step))) return;
        double gateMax = 0;
        for (int k = 0; k < 8; k++) {
            const int note = prog.stepNote(step, k), vel = prog.stepVelocity(step, k), gate = prog.stepGate(step, k);
            if (vel == 0 || note == 0 || (!(gate & 0x80) && (gate & 0x7F) == 0)) continue;
            const int g = gate & 0x7F;
            gateMax = std::max(gateMax, g >= 72 ? 1.02 : g / 72.0);
            seqNoteOn(note, vel);
            seqNotesOn[(size_t)seqNotesCount++] = note;
            if (seqNotesCount >= 8) break;
        }
        seqGateEnd = gateMax;
    }
    // motion parameter ids (program format) -> fields, for the continuous controls
    void motionApply(int slot) {
        const int v = motionVal[(size_t)slot];
        if (v < 0) return;
        const int id = prog.motionParam(slot);
        int f = -1;
        switch (id) {
        case 20: f = VCO1_PITCH; break; case 21: f = VCO1_SHAPE; break;
        case 24: f = VCO2_PITCH; break; case 25: f = VCO2_SHAPE; break;
        case 28: f = CROSS_MOD; break;
        case 39: f = VCO1_LEVEL; break; case 40: f = VCO2_LEVEL; break; case 41: f = MULTI_LEVEL; break;
        case 42: f = CUTOFF; break; case 43: f = RESONANCE; break;
        case 46: f = AEG_A; break; case 47: f = AEG_D; break; case 48: f = AEG_S; break; case 49: f = AEG_R; break;
        case 50: f = EG_A; break; case 51: f = EG_D; break; case 52: f = EG_INT; break;
        case 56: f = LFO_RATE; break; case 57: f = LFO_INT; break;
        default: return;
        }
        const float x = clampf(v / 1023.f, 0.f, 1.f);
        switch (f) {
        case VCO1_PITCH: c.vco1Cents = pitchCents(v); break;
        case VCO2_PITCH: c.vco2Cents = pitchCents(v); break;
        case VCO1_SHAPE: c.vco1Shape = x; break;
        case VCO2_SHAPE: c.vco2Shape = x; break;
        case CROSS_MOD: c.crossMod = x; break;
        case VCO1_LEVEL: c.vco1Lvl = x; break;
        case VCO2_LEVEL: c.vco2Lvl = x; break;
        case MULTI_LEVEL: c.multiLvl = x; break;
        case CUTOFF: c.cutoff = x * 10.f; break;
        case RESONANCE: c.res = x; break;
        case EG_INT: c.egInt = bipolarCurve(v); break;
        case LFO_RATE: c.lfoRate = (float)v; break;
        case LFO_INT: c.lfoInt = bipolarCurve(v); break;
        default: break;   // envelope times are read per block from the program
        }
    }

    // ---------------------------------------------------------------- effects chain
    void effects(float* L, float* R, int m) {
        const Program& p = prog;
        if (p.getClamped(MOD_ON)) {
            const int type = p.getClamped(MOD_TYPE);
            const float t = p.getClamped(MOD_TIME) / 1023.f + modOffset[23], d = p.getClamped(MOD_DEPTH) / 1023.f + modOffset[24];
            if (type == 5) userFx(modUnit.get(), L, R, m, t, d, -1.f);
            else {
                int sub = 0;
                switch (type) { case 1: sub = p.getClamped(MOD_CHORUS); break; case 2: sub = p.getClamped(MOD_ENSEMBLE); break; case 3: sub = p.getClamped(MOD_PHASER); break; default: sub = p.getClamped(MOD_FLANGER); break; }
                mod.process(L, R, m, type, sub, clampf(t, 0, 1), clampf(d, 0, 1));
            }
        }
        if (p.getClamped(DLY_ON)) {
            const int type = p.getClamped(DLY_TYPE);
            const float t = clampf(p.getClamped(DLY_TIME) / 1023.f + modOffset[27], 0, 1), d = clampf(p.getClamped(DLY_DEPTH) / 1023.f + modOffset[28], 0, 1);
            if (type >= 12) userFx(delUnit.get(), L, R, m, t, d, drywet[0]);
            else del.process(L, R, m, type, t, d, drywet[0], bpm());
        }
        if (p.getClamped(REV_ON)) {
            const int type = p.getClamped(REV_TYPE);
            const float t = clampf(p.getClamped(REV_TIME) / 1023.f + modOffset[25], 0, 1), d = clampf(p.getClamped(REV_DEPTH) / 1023.f + modOffset[26], 0, 1);
            if (type >= 10) userFx(revUnit.get(), L, R, m, t, d, drywet[1]);
            else rev.process(L, R, m, type, t, d, drywet[1]);
        }
        for (int i = 0; i < m; i++) { scope[scopePos] = L[i]; scopePos = (scopePos + 1) & 127; }
    }
    void userFx(logue::Instance* u, float* L, float* R, int m, float t, float d, float mix) {
        if (!u || !u->ok) return;
        u->bpm = bpm();
        u->fxParam(0, t); u->fxParam(1, d);
        if (mix >= 0.f) u->fxParam(3, mix);   // shift-depth carries dry/wet on delay / reverb units
        float lr[64];
        for (int i = 0; i < m; i++) { lr[2 * i] = L[i]; lr[2 * i + 1] = R[i]; }
        if (!u->fxProcess(lr, m)) { unitError = u->error; return; }
        for (int i = 0; i < m; i++) { L[i] = lr[2 * i]; R[i] = lr[2 * i + 1]; }
    }

    // ---------------------------------------------------------------- unit instances for the program
    std::unique_ptr<logue::Instance> makeUnit(const UnitSlot& s) {
        if (!s.used()) return nullptr;
        auto u = std::make_unique<logue::Instance>();
        if (!u->load(s.info, s.payload)) { unitError = s.info.name + ": " + u->error; return nullptr; }
        return u;
    }
    void buildUnitInstances() {
        rebuildUnits = false;
        unitError.clear();
        const int userOsc = prog.getClamped(SEL_USER);
        const bool wantOsc = prog.getClamped(MULTI_TYPE) == 2;
        for (auto& v : voices) {
            v.user = wantOsc ? makeUnit(oscSlots[(size_t)userOsc]) : nullptr;
            v.ufill = 0; v.upos = 0;
            if (v.user) setUserOscParams(*v.user);
        }
        oscUnitIdx = wantOsc ? userOsc : -1;
        modUnit = prog.getClamped(MOD_TYPE) == 5 ? makeUnit(modSlots[(size_t)prog.getClamped(MOD_USER)]) : nullptr;
        delUnit = prog.getClamped(DLY_TYPE) >= 12 ? makeUnit(delSlots[(size_t)(prog.getClamped(DLY_TYPE) - 12)]) : nullptr;
        revUnit = prog.getClamped(REV_TYPE) >= 10 ? makeUnit(revSlots[(size_t)(prog.getClamped(REV_TYPE) - 10)]) : nullptr;
        modUnitIdx = prog.getClamped(MOD_USER); delUnitIdx = prog.getClamped(DLY_TYPE); revUnitIdx = prog.getClamped(REV_TYPE);
        if (wantOsc && !oscSlots[(size_t)userOsc].used()) unitError = "USER OSC " + std::to_string(userOsc + 1) + ": empty slot";
        lastShape = lastShift = -1;
        for (int i = 0; i < 6; i++) lastUserParam[i] = -1;
    }
public:
    // user oscillator parameters: shape / shift-shape / 6 params (called by the wrapper and on rebuild)
    void setUserOscParams(logue::Instance& u) {
        u.oscValue(6, (uint16_t)prog.getClamped(SHAPE_USER));
        u.oscValue(7, (uint16_t)prog.getClamped(SSHAPE_USER));
        for (int i = 0; i < 6; i++) u.oscValue((uint16_t)i, (uint16_t)userParamValue(i));
    }
    // program stores user params as 0..200 (bipolar centre 100) or 0..100 / select values
    int userParamValue(int i) const {
        const int raw = prog.getClamped(USER_P1 + i);
        const auto& slot = oscSlots[(size_t)prog.getClamped(SEL_USER)];
        if (i < (int)slot.info.params.size() && slot.info.params[(size_t)i].type == 1) return raw - 100;
        return raw;
    }
    // keep the running user oscillators in step with the program (call from the audio thread each block)
    void syncUserOsc() {
        if (prog.getClamped(MULTI_TYPE) != 2) return;
        if (oscUnitIdx != prog.getClamped(SEL_USER)) { rebuildUnits = true; return; }
        const int sh = prog.getClamped(SHAPE_USER), ss = prog.getClamped(SSHAPE_USER);
        for (auto& v : voices) if (v.user) {
            if (sh != lastShape) v.user->oscValue(6, (uint16_t)sh);
            if (ss != lastShift) v.user->oscValue(7, (uint16_t)ss);
            for (int i = 0; i < 6; i++) { const int pv = userParamValue(i); if (pv != lastUserParam[i]) v.user->oscValue((uint16_t)i, (uint16_t)pv); }
        }
        lastShape = sh; lastShift = ss;
        for (int i = 0; i < 6; i++) lastUserParam[i] = userParamValue(i);
    }
    void checkUnitSelection() {
        const bool wantOsc = prog.getClamped(MULTI_TYPE) == 2;
        if ((wantOsc ? prog.getClamped(SEL_USER) : -1) != oscUnitIdx) rebuildUnits = true;
        if ((prog.getClamped(MOD_TYPE) == 5) != (modUnit != nullptr) || (modUnit && modUnitIdx != prog.getClamped(MOD_USER))) rebuildUnits = true;
        if ((prog.getClamped(DLY_TYPE) >= 12) != (delUnit != nullptr) || (delUnit && delUnitIdx != prog.getClamped(DLY_TYPE))) rebuildUnits = true;
        if ((prog.getClamped(REV_TYPE) >= 10) != (revUnit != nullptr) || (revUnit && revUnitIdx != prog.getClamped(REV_TYPE))) rebuildUnits = true;
    }
private:
    int lastShape = -1, lastShift = -1, lastUserParam[6] = {-1, -1, -1, -1, -1, -1};
};

} // namespace mlxd
