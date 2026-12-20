// mlxd — effects: modulation (chorus / ensemble / phaser / flanger), delay and reverb, each with the
// sub-types of the program format. Original designs.
#pragma once
#include "mlxd_dsp.h"
#include <array>

namespace mlxd {

// ---------------------------------------------------------------------------------------------- MOD FX
class ModFx {
public:
    void prepare(float sampleRate) {
        sr = sampleRate;
        for (auto& d : dl) d.init((int)(0.05f * sr));
        for (auto& a : ap) a = {};
        fbL = fbR = 0;
    }
    void clear() { for (auto& d : dl) d.clear(); for (auto& a : ap) a = {}; fbL = fbR = 0; }

    // type 1..4, sub = sub-type, time/depth 0..1
    void process(float* L, float* R, int n, int type, int sub, float time, float depth) {
        switch (type) {
        case 1: chorus(L, R, n, sub, time, depth); break;
        case 2: ensemble(L, R, n, sub, time, depth); break;
        case 3: phaser(L, R, n, sub, time, depth); break;
        case 4: flanger(L, R, n, sub, time, depth); break;
        default: break;
        }
    }

private:
    float sr = 48000;
    DelayLine dl[3];
    float ph[3] = {0, 0.333f, 0.667f}, ph2 = 0;
    float fbL = 0, fbR = 0;
    struct Ap { float z = 0; };
    std::array<Ap, 24> ap;
    OnePole hpL, hpR;

    static float tri(float p) { return p < 0.5f ? 4.f * p - 1.f : 3.f - 4.f * p; }
    void adv(float& p, float hz) { p += hz / sr; if (p >= 1.f) p -= 1.f; }
    static float rateHz(float t, float lo, float hi) { return lo * std::pow(hi / lo, t); }

    void chorus(float* L, float* R, int n, int sub, float time, float depth) {
        // sub: Stereo Light Deep Triphase Harmonic Mono Feedback Vibrato
        const float baseMs[8] = {9.f, 7.f, 12.f, 10.f, 8.f, 9.f, 6.f, 4.f};
        const float modMs[8] = {4.f, 2.5f, 7.f, 4.5f, 3.5f, 4.f, 3.f, 2.5f};
        const float hz = rateHz(time, 0.06f, 9.f);
        const float base = baseMs[sub & 7] * 0.001f * sr, mod = modMs[sub & 7] * 0.001f * sr * (0.15f + 0.85f * depth);
        const float fb = sub == 6 ? 0.55f : 0.f;
        const float wet = sub == 7 ? 1.f : (sub == 1 ? 0.35f : 0.5f);
        if (sub == 4) { hpL.set(800.f, sr); hpR.set(800.f, sr); }
        for (int i = 0; i < n; i++) {
            adv(ph[0], hz);
            const float in = 0.5f * (L[i] + R[i]);
            const bool stereo = sub != 5 && sub != 7;
            float yl, yr;
            if (sub == 3) {   // triphase: three taps 120 degrees apart
                dl[0].push(in + fb * fbL);
                float s[3];
                for (int k = 0; k < 3; k++) { float p = ph[0] + k / 3.f; if (p >= 1.f) p -= 1.f; s[k] = dl[0].tap(base + mod * 0.5f * (1.f + tri(p))); }
                yl = (s[0] + 0.5f * s[1]) * 0.75f; yr = (s[2] + 0.5f * s[1]) * 0.75f;
            } else {
                dl[0].push(L[i] + fb * fbL);
                dl[1].push(R[i] + fb * fbR);
                float p2 = ph[0] + 0.25f; if (p2 >= 1.f) p2 -= 1.f;
                yl = dl[0].tap(base + mod * 0.5f * (1.f + tri(ph[0])));
                yr = stereo ? dl[1].tap(base + mod * 0.5f * (1.f + tri(p2))) : yl;
            }
            if (sub == 4) { yl = hpL.hp(yl) * 1.4f; yr = hpR.hp(yr) * 1.4f; }
            fbL = yl; fbR = yr;
            L[i] = L[i] * (1.f - wet) + yl * wet * 1.1f;
            R[i] = R[i] * (1.f - wet) + yr * wet * 1.1f;
        }
    }

    void ensemble(float* L, float* R, int n, int sub, float time, float depth) {
        const float hzSlow = rateHz(time, 0.25f, 3.f), hzFast = hzSlow * 6.3f;
        const float base = 0.010f * sr, mod = (0.0015f + 0.004f * depth) * sr;
        const float wet = sub == 1 ? 0.4f : 0.55f;
        for (int i = 0; i < n; i++) {
            adv(ph[0], hzSlow); adv(ph2, hzFast);
            const float in = 0.5f * (L[i] + R[i]);
            dl[0].push(in);
            float s[3];
            for (int k = 0; k < 3; k++) {
                float p = ph[0] + k / 3.f; if (p >= 1.f) p -= 1.f;
                float q = ph2 + k / 3.f; if (q >= 1.f) q -= 1.f;
                s[k] = dl[0].tap(base + mod * (0.5f * (1.f + tri(p))) + 0.12f * mod * std::sin(kTwoPi * q));
            }
            float yl = (s[0] + 0.6f * s[1] + 0.3f * s[2]) * 0.6f, yr = (s[2] + 0.6f * s[1] + 0.3f * s[0]) * 0.6f;
            if (sub == 2) { const float m = 0.5f * (yl + yr); yl = yr = m; }
            L[i] = L[i] * (1.f - wet) + yl * wet * 1.2f;
            R[i] = R[i] * (1.f - wet) + yr * wet * 1.2f;
        }
    }

    float apStage(Ap& a, float x, float c) { const float y = -c * x + a.z; a.z = x + c * y; return y; }

    void phaser(float* L, float* R, int n, int sub, float time, float depth) {
        // sub: Stereo Fast Orange Small SmallReso Black Formant Twinkle
        const int stages[8] = {6, 6, 4, 4, 4, 8, 6, 10};
        const float fbs[8] = {0.45f, 0.4f, 0.15f, 0.1f, 0.7f, 0.55f, 0.6f, 0.5f};
        const float rateMul[8] = {1.f, 3.f, 1.f, 1.f, 1.f, 0.8f, 0.6f, 2.f};
        const float hz = rateHz(time, 0.04f, 7.f) * rateMul[sub & 7];
        const int ns = stages[sub & 7];
        const float fb = fbs[sub & 7];
        const bool stereo = sub == 0 || sub == 7;
        for (int i = 0; i < n; i++) {
            adv(ph[0], hz);
            const float lfoL = tri(ph[0]);
            float p2 = ph[0] + 0.25f; if (p2 >= 1.f) p2 -= 1.f;
            const float lfoR = stereo ? tri(p2) : lfoL;
            auto coefAt = [&](float l) {
                const float fc = 200.f * std::pow(18.f, 0.5f + 0.5f * l * (0.2f + 0.8f * depth));
                const float t = std::tan(kPi * clampf(fc, 20.f, sr * 0.45f) / sr);
                return (t - 1.f) / (t + 1.f);
            };
            const float cl = coefAt(lfoL), cr = coefAt(lfoR);
            float xl = L[i] + fb * fbL, xr = R[i] + fb * fbR;
            for (int k = 0; k < ns; k++) { xl = apStage(ap[(size_t)k], xl, cl); xr = apStage(ap[(size_t)(12 + k)], xr, cr); }
            fbL = fastTanh(xl); fbR = fastTanh(xr);
            L[i] = 0.5f * (L[i] + xl) * 1.2f;
            R[i] = 0.5f * (R[i] + xr) * 1.2f;
        }
    }

    void flanger(float* L, float* R, int n, int sub, float time, float depth) {
        // sub: Stereo Light Mono HighSweep MidSweep PanSweep MonoSweep Triphase
        const float fbs[8] = {0.6f, 0.35f, 0.6f, 0.75f, 0.7f, 0.6f, 0.7f, 0.55f};
        const float lo[8] = {0.6f, 0.8f, 0.6f, 0.3f, 1.2f, 0.6f, 0.5f, 0.8f};
        const float hz = rateHz(time, 0.03f, 6.f);
        const float fb = fbs[sub & 7];
        const bool stereo = !(sub == 2 || sub == 6);
        for (int i = 0; i < n; i++) {
            adv(ph[0], hz);
            const float span = (0.5f + 4.5f * depth) * 0.001f * sr;
            const float base = lo[sub & 7] * 0.001f * sr;
            float p2 = ph[0] + (sub == 7 ? 0.333f : 0.5f); if (p2 >= 1.f) p2 -= 1.f;
            dl[0].push(L[i] + fb * fbL);
            dl[1].push(R[i] + fb * fbR);
            const float yl = dl[0].tap(base + span * 0.5f * (1.f + tri(ph[0])));
            const float yr = stereo ? dl[1].tap(base + span * 0.5f * (1.f + tri(p2))) : yl;
            fbL = yl; fbR = yr;
            float gl = 0.5f, gr = 0.5f;
            if (sub == 5) { const float pan = 0.5f + 0.5f * tri(ph[0]); gl = 1.f - pan; gr = pan; }
            L[i] = L[i] * 0.5f + yl * gl * 1.1f;
            R[i] = R[i] * 0.5f + yr * gr * 1.1f;
        }
    }
};

// ---------------------------------------------------------------------------------------------- DELAY
class Delay {
public:
    void prepare(float sampleRate) {
        sr = sampleRate;
        l.init((int)(2.2f * sr)); r.init((int)(2.2f * sr));
        tL.y = tR.y = 0;
    }
    void clear() { l.clear(); r.clear(); }

    // type 0..11, time/depth 0..1, mix 0..1 (dry..wet), bpm for the BPM types
    void process(float* L, float* R, int n, int type, float time, float depth, float mix, float bpm) {
        const bool bpmType = type >= 6 && type <= 10;
        float dsec;
        if (type == 11) dsec = 0.012f + 0.06f * time;                       // doubling
        else if (bpmType) {
            static const float beats[16] = {1.f / 16, 1.f / 12, 1.f / 8, 1.f / 6, 3.f / 16, 1.f / 4, 1.f / 3, 3.f / 8, 1.f / 2, 2.f / 3, 3.f / 4, 1.f, 4.f / 3, 3.f / 2, 2.f, 4.f};
            const int idx = std::min(15, (int)(time * 16.f));
            dsec = 60.f / std::max(bpm, 20.f) * beats[idx] * 4.f / 4.f;
        } else dsec = 0.010f * std::pow(150.f, time);                      // 10 ms .. 1.5 s
        dsec = clampf(dsec, 0.001f, 2.0f);
        const float target = dsec * sr;
        float fb = type == 5 ? 0.f : clampf(depth * 1.02f, 0.f, 0.98f);
        if (type == 11) fb *= 0.3f;
        const int base = type >= 6 && type <= 10 ? type - 6 : type;   // BPM types reuse the base character
        const bool hip = base == 3, tape = base == 4, ping = base == 2, mono = base == 1;
        if (hip) { hL.highpass(500.f, 0.7f, sr); hR.highpass(500.f, 0.7f, sr); }
        tL.set(tape ? 2500.f : 9000.f, sr); tR.set(tape ? 2500.f : 9000.f, sr);
        const float wetG = std::sin(mix * kPi * 0.5f) * 1.2f, dryG = std::cos(mix * kPi * 0.5f) * 1.1f;
        for (int i = 0; i < n; i++) {
            cur += (target - cur) * 0.0005f;                 // glide when the time changes (tape-like)
            if (tape) { wow += 0.8f / sr; if (wow >= 1.f) wow -= 1.f; }
            const float d = cur * (tape ? 1.f + 0.004f * std::sin(kTwoPi * wow) : 1.f);
            float yl = l.tap(d), yr = r.tap(type == 11 ? d * 1.37f : d);
            float il = L[i], ir = R[i];
            if (mono) { const float m = 0.5f * (il + ir); il = ir = m; }
            float fl = tL.lp(yl), fr = tR.lp(yr);
            if (hip) { fl = hL(fl); fr = hR(fr); }
            if (tape) { fl = fastTanh(fl * 1.3f) * 0.8f; fr = fastTanh(fr * 1.3f) * 0.8f; }
            if (ping) { l.push(0.5f * (il + ir) + fb * fr); r.push(fb * fl); }
            else if (mono) { const float m = il + fb * 0.5f * (fl + fr); l.push(m); r.push(m); }
            else { l.push(il + fb * fl); r.push(ir + fb * fr); }
            L[i] = L[i] * dryG + yl * wetG;
            R[i] = R[i] * dryG + yr * wetG;
        }
    }

private:
    float sr = 48000, cur = 4800, wow = 0;
    DelayLine l, r;
    OnePole tL, tR;
    Biquad hL, hR;
};

// ---------------------------------------------------------------------------------------------- REVERB
// 8-line feedback delay network with input diffusion, damping, modulation and (for some types) a pitch
// shifter in the loop.
class Reverb {
public:
    void prepare(float sampleRate) {
        sr = sampleRate;
        for (int i = 0; i < 8; i++) lines[i].init((int)(0.25f * sr * 2.2f));
        for (int i = 0; i < 4; i++) diff[i].init((int)(0.03f * sr));
        pre.init((int)(0.25f * sr));
        shift.init((int)(0.2f * sr));
        for (auto& d : damp) d.y = 0;
    }
    void clear() { for (auto& l : lines) l.clear(); for (auto& d : diff) d.clear(); pre.clear(); shift.clear(); }

    void process(float* L, float* R, int n, int type, float time, float depth, float mix) {
        // type: Hall Smooth Arena Plate Room EarlyRef Space Riser Submarine Horror
        static const float size[10] = {0.75f, 0.8f, 1.0f, 0.45f, 0.35f, 0.3f, 1.0f, 0.8f, 0.7f, 0.85f};
        static const float preMs[10] = {20, 30, 45, 5, 8, 2, 60, 25, 15, 40};
        static const float bright[10] = {0.6f, 0.4f, 0.55f, 0.85f, 0.5f, 0.7f, 0.65f, 0.75f, 0.2f, 0.4f};
        static const float ratios[8] = {1.0f, 0.816f, 0.707f, 0.647f, 0.574f, 0.531f, 0.459f, 0.412f};
        const int t = std::min(type, 9);
        const float sz = size[t];
        const float rt60 = type == 5 ? 0.25f + 0.6f * time : 0.3f * std::pow(40.f, time);   // seconds
        const float lfoHz = type == 6 ? 0.5f : 0.9f;
        const float modAmt = (type == 6 ? 0.004f : 0.0012f) * sr * (0.3f + depth);
        const float dampHz = 1200.f + 14000.f * bright[t] * (0.4f + 0.6f * depth);
        for (auto& d : damp) d.set(dampHz, sr);
        float gains[8], lens[8];
        for (int i = 0; i < 8; i++) {
            lens[i] = 0.18f * sr * sz * ratios[i] + 10.f;
            gains[i] = std::pow(10.f, -3.f * (lens[i] / sr) / std::max(rt60, 0.05f));
        }
        const float pitch = type == 7 ? 2.f : type == 8 ? 0.5f : type == 9 ? 0.749f : 1.f;   // octave up / down / fourth down
        const bool shimmer = type >= 7 && type <= 9;
        const float wetG = std::sin(mix * kPi * 0.5f) * 1.25f, dryG = std::cos(mix * kPi * 0.5f) * 1.1f;
        const float early = type == 5 ? 1.f : 0.f;
        for (int i = 0; i < n; i++) {
            lfo += lfoHz / sr; if (lfo >= 1.f) lfo -= 1.f;
            pre.push(0.5f * (L[i] + R[i]));
            float x = pre.tap(preMs[t] * 0.001f * sr + 1.f);
            // input diffusion (4 allpasses)
            static const float dlen[4] = {0.0047f, 0.0036f, 0.0127f, 0.0093f};
            for (int k = 0; k < 4; k++) {
                const float d = dlen[k] * sr * (0.7f + 0.3f * sz);
                const float v = diff[k].tap(d);
                const float w = x + 0.62f * v;
                diff[k].push(w);
                x = v - 0.62f * w;
            }
            // read lines
            float o[8];
            for (int k = 0; k < 8; k++) {
                const float m = (k & 1 ? 1.f : -1.f) * modAmt * std::sin(kTwoPi * (lfo + k * 0.125f));
                o[k] = lines[k].tap(lens[k] + m + modAmt + 2.f);
            }
            // Householder mix
            float sum = 0; for (int k = 0; k < 8; k++) sum += o[k];
            sum *= 0.25f;
            float fbIn = x;
            if (shimmer) {
                shift.push(0.5f * (o[0] + o[1]));
                spos += (1.f - pitch); const float win = 0.08f * sr;
                if (spos >= win) spos -= win;
                if (spos < 0) spos += win;
                const float a = spos, b = std::fmod(spos + win * 0.5f, win);
                const float wa = std::sin(kPi * a / win), wb = std::sin(kPi * b / win);
                const float sh = shift.tap(a + 2.f) * wa * wa + shift.tap(b + 2.f) * wb * wb;
                fbIn += sh * (type == 9 ? 0.5f : 0.4f) * (0.3f + 0.7f * depth);
            }
            for (int k = 0; k < 8; k++) {
                float v = (o[k] - sum) * gains[k];
                v = damp[k].lp(v);
                lines[k].push(v + (k < 4 ? fbIn : -fbIn) * 0.35f * (1.f - early * 0.9f));
            }
            float yl = (o[0] + o[2] + o[4] + o[6]) * 0.35f, yr = (o[1] + o[3] + o[5] + o[7]) * 0.35f;
            if (early > 0) { yl += x * 0.6f; yr += pre.tap(0.011f * sr) * 0.6f; }
            if (type == 8) { sub += 0.25f / sr; if (sub >= 1.f) sub -= 1.f; const float g = 0.8f + 0.2f * std::sin(kTwoPi * sub); yl *= g; yr *= g; }
            L[i] = L[i] * dryG + yl * wetG;
            R[i] = R[i] * dryG + yr * wetG;
        }
    }

private:
    float sr = 48000, lfo = 0, spos = 0, sub = 0;
    DelayLine lines[8], diff[4], pre, shift;
    OnePole damp[8];
};

} // namespace mlxd
