// mlxd — DSP building blocks: oscillators, filter, envelopes, LFO, noise, delay lines.
// Original implementations; behaviour modelled on the published description of the minilogue xd voice.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace mlxd {

constexpr float kPi = 3.14159265358979f;
constexpr float kTwoPi = 6.28318530717959f;

inline float clampf(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi : x; }
inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
inline float fastTanh(float x) {   // Pade approximation, accurate to ~1e-3 in [-3,3], clamps outside
    if (x > 3.f) return 1.f;
    if (x < -3.f) return -1.f;
    const float x2 = x * x;
    return x * (27.f + x2) / (27.f + 9.f * x2);
}
inline float noteToHz(float note) { return 440.f * std::exp2((note - 69.f) / 12.f); }

struct Rng {
    uint32_t s = 0x1234567u;
    uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    float bipolar() { return (float)(int32_t)next() * (1.0f / 2147483648.0f); }
    float unit() { return (float)(next() >> 8) * (1.0f / 16777216.0f); }
};

// one-pole smoother
struct Smooth {
    float y = 0, a = 0.995f;
    void setTime(float sr, float ms) { a = std::exp(-1.0f / (0.001f * ms * sr)); }
    float operator()(float x) { y = x + a * (y - x); return y; }
};

// ---------------------------------------------------------------------------------------------- PolyBLEP
inline float blep(float t, float dt) {
    if (t < dt) { t /= dt; return t + t - t * t - 1.f; }
    if (t > 1.f - dt) { t = (t - 1.f) / dt; return t * t + t + t + 1.f; }
    return 0.f;
}
inline float blamp(float t, float dt) {
    if (t < dt) { t = t / dt - 1.f; return -(1.f / 3.f) * t * t * t; }
    if (t > 1.f - dt) { t = (t - 1.f) / dt + 1.f; return (1.f / 3.f) * t * t * t; }
    return 0.f;
}

// analogue-style VCO: SQR / TRI / SAW with a SHAPE control, hard sync input, band-limited with PolyBLEP
struct Vco {
    enum Wave { Sqr = 0, Tri = 1, Saw = 2 };
    float phase = 0, drift = 0, driftTarget = 0;
    float lastOut = 0;
    bool wrapped = false;     // set on the sample the phase wrapped (sync source)
    float wrapFrac = 0;       // fraction of the sample after the wrap

    // dt = freq / sr. syncFrac >= 0: reset at that fraction of this sample
    float tick(int wave, float shape, float dt, float syncFrac = -1.f) {
        dt = clampf(dt, 1e-7f, 0.45f);
        phase += dt;
        wrapped = false;
        if (phase >= 1.f) { phase -= 1.f; wrapped = true; wrapFrac = phase / dt; }
        if (syncFrac >= 0.f) { phase = syncFrac * dt; wrapped = true; wrapFrac = syncFrac; }
        const float p = phase;
        float y;
        switch (wave) {
        case Saw: {
            // shape: blends in a second saw offset by up to half a period (towards a brighter, double-saw tone)
            const float off = 0.5f * shape;
            float p2 = p + off; if (p2 >= 1.f) p2 -= 1.f;
            float s1 = 2.f * p - 1.f - blep(p, dt);
            float s2 = 2.f * p2 - 1.f - blep(p2, dt);
            y = (s1 + shape * s2) / (1.f + shape * 0.8f);
            break;
        }
        case Sqr: {
            const float pw = 0.5f - 0.46f * shape;
            float sq = p < pw ? 1.f : -1.f;
            sq += blep(p, dt);
            float p2 = p - pw; if (p2 < 0.f) p2 += 1.f;
            sq -= blep(p2, dt);
            y = sq * 0.85f;
            break;
        }
        default: {
            float tri = p < 0.5f ? 4.f * p - 1.f : 3.f - 4.f * p;
            tri += 4.f * dt * (blamp(p, dt) - blamp(p < 0.5f ? p + 0.5f : p - 0.5f, dt));
            // shape: wavefolding
            const float g = 1.f + 3.2f * shape;
            float x = tri * g;
            for (int i = 0; i < 4 && (x > 1.f || x < -1.f); i++) x = x > 1.f ? 2.f - x : -2.f - x;
            y = x;
            break;
        }
        }
        lastOut = y;
        return y;
    }
};

// ---------------------------------------------------------------------------------------------- filter
// 2-pole resonant low-pass (state-variable, trapezoidal) with input drive and a soft-saturating loop,
// tuned to self-oscillate at the top of the resonance range.
struct Vcf {
    float ic1 = 0, ic2 = 0;
    float process(float x, float fc, float res, float drive, float sr) {
        fc = clampf(fc, 8.f, sr * 0.45f);
        const float g = std::tan(kPi * fc / sr);
        const float k = 2.f - 1.99f * res;               // damping: 2 (no peak) .. 0.01 (rings)
        const float a1 = 1.f / (1.f + g * (g + k));
        x = fastTanh(x * drive) / (drive > 1.f ? std::sqrt(drive) * 0.9f : 1.f);
        const float v3 = x - ic2;
        const float v1 = a1 * ic1 + g * a1 * v3;
        const float v2 = ic2 + g * v1;
        ic1 = 2.f * v1 - ic1;
        ic2 = 2.f * v2 - ic2;
        // soft limit the integrators so high resonance stays musical
        ic1 = fastTanh(ic1 * 0.5f) * 2.f;
        return v2 * (1.f + 0.35f * res);                 // some loudness compensation
    }
    void reset() { ic1 = ic2 = 0; }
};

// generic biquad (RBJ)
struct Biquad {
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void lowpass(float fc, float q, float sr) { set(fc, q, sr, 0); }
    void highpass(float fc, float q, float sr) { set(fc, q, sr, 1); }
    void bandpass(float fc, float q, float sr) { set(fc, q, sr, 2); }
    void set(float fc, float q, float sr, int type) {
        fc = clampf(fc, 10.f, sr * 0.45f);
        const float w = kTwoPi * fc / sr, cw = std::cos(w), sw = std::sin(w), al = sw / (2.f * q);
        float B0, B1, B2;
        if (type == 0) { B0 = (1 - cw) * 0.5f; B1 = 1 - cw; B2 = B0; }
        else if (type == 1) { B0 = (1 + cw) * 0.5f; B1 = -(1 + cw); B2 = B0; }
        else { B0 = al; B1 = 0; B2 = -al; }
        const float A0 = 1 + al;
        b0 = B0 / A0; b1 = B1 / A0; b2 = B2 / A0; a1 = -2 * cw / A0; a2 = (1 - al) / A0;
    }
    float operator()(float x) {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
};

struct OnePole {
    float y = 0, a = 0;
    void set(float fc, float sr) { a = std::exp(-kTwoPi * clampf(fc, 1.f, sr * 0.49f) / sr); }
    float lp(float x) { y = x + a * (y - x); return y; }
    float hp(float x) { return x - lp(x); }
};

// ---------------------------------------------------------------------------------------------- envelopes
// times for the 10-bit envelope knobs
inline float attackSeconds(int v) { return 0.0006f * std::pow(9000.f, v / 1023.f); }      // 0.6 ms .. ~5.4 s
inline float decaySeconds(int v) { return 0.003f * std::pow(5000.f, v / 1023.f); }        // 3 ms .. ~15 s

struct Adsr {
    enum Stage { Idle, Attack, Decay, Sustain, Release } stage = Idle;
    float y = 0;
    float aRate = 0, dCoef = 0, rCoef = 0, sus = 1;
    void set(float sr, int a, int d, int s, int r) {
        aRate = 1.f / (attackSeconds(a) * sr);
        dCoef = std::exp(-4.6f / (decaySeconds(d) * sr));
        rCoef = std::exp(-4.6f / (decaySeconds(r) * sr));
        sus = s / 1023.f;
    }
    void gate(bool on, bool legato = false) {
        if (on) { if (!legato || stage == Idle || stage == Release) stage = Attack; }
        else if (stage != Idle) stage = Release;
    }
    float tick() {
        switch (stage) {
        case Attack:
            // slightly convex attack (charging curve)
            y += aRate * (1.25f - y * 0.25f);
            if (y >= 1.f) { y = 1.f; stage = Decay; }
            break;
        case Decay:
            y = sus + (y - sus) * dCoef;
            if (std::fabs(y - sus) < 1e-4f) { y = sus; stage = Sustain; }
            break;
        case Sustain: y = sus; break;
        case Release:
            y *= rCoef;
            if (y < 1e-5f) { y = 0; stage = Idle; }
            break;
        default: break;
        }
        return y;
    }
    bool active() const { return stage != Idle; }
};

// AD envelope (the xd's EG: attack and decay, the decay returning to zero)
struct AdEnv {
    enum Stage { Idle, Attack, Decay } stage = Idle;
    float y = 0, aRate = 0, dCoef = 0;
    void set(float sr, int a, int d) {
        aRate = 1.f / (attackSeconds(a) * sr);
        dCoef = std::exp(-4.6f / (decaySeconds(d) * sr));
    }
    void trigger(bool legato = false) { if (!legato || stage == Idle) stage = Attack; }
    float tick() {
        if (stage == Attack) { y += aRate * (1.25f - y * 0.25f); if (y >= 1.f) { y = 1.f; stage = Decay; } }
        else if (stage == Decay) { y *= dCoef; if (y < 1e-5f) { y = 0; stage = Idle; } }
        return y;
    }
};

// ---------------------------------------------------------------------------------------------- LFO
struct Lfo {
    float phase = 0;
    bool done = false;
    float value(int wave) const {
        const float p = phase;
        switch (wave) {
        case 0: return p < 0.5f ? 1.f : -1.f;                    // square
        case 1: return p < 0.5f ? 4.f * p - 1.f : 3.f - 4.f * p;  // triangle
        default: return 1.f - 2.f * p;                            // saw (falling, like a ramp-down LFO)
        }
    }
    void reset() { phase = 0; done = false; }
    void advance(float dt, bool oneShot) {
        if (done) return;
        phase += dt;
        if (phase >= 1.f) {
            if (oneShot) { phase = 0.999f; done = true; }
            else phase -= std::floor(phase);
        }
    }
};

// ---------------------------------------------------------------------------------------------- delay line
struct DelayLine {
    std::vector<float> buf;
    int w = 0, mask = 0;
    void init(int maxSamples) {
        int n = 1; while (n < maxSamples + 4) n <<= 1;
        buf.assign((size_t)n, 0.f); mask = n - 1; w = 0;
    }
    void clear() { std::fill(buf.begin(), buf.end(), 0.f); }
    void push(float x) { buf[(size_t)w] = x; w = (w + 1) & mask; }
    float tap(float d) const {   // d samples behind the newest (>= 1)
        d = clampf(d, 1.f, (float)mask - 2.f);
        const float rp = (float)w - d;
        int i = (int)std::floor(rp);
        const float f = rp - (float)i;
        const float a = buf[(size_t)((i - 1) & mask)], b = buf[(size_t)(i & mask)], c = buf[(size_t)((i + 1) & mask)], e = buf[(size_t)((i + 2) & mask)];
        // cubic (Hermite) interpolation
        const float c0 = b, c1 = 0.5f * (c - a), c2 = a - 2.5f * b + 2.f * c - 0.5f * e, c3 = 0.5f * (e - a) + 1.5f * (b - c);
        return ((c3 * f + c2) * f + c1) * f + c0;
    }
};

} // namespace mlxd
