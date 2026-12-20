// Renders programs to WAV without the plugin: render <prog_bin> <out.wav> [unit dir ...]
// Plays a C minor chord (or the program's sequence with --seq) through the engine at 48 kHz.
#include "mlxd_engine.h"
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iterator>
static std::string slurp(const std::string& p) { std::ifstream f(p, std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }
static void wav(const std::string& fn, const std::vector<float>& L, const std::vector<float>& R, int sr) {
    FILE* f = fopen(fn.c_str(), "wb"); int n = (int)L.size(); int br = sr * 4, ds = n * 4, cs = 36 + ds; short ba = 4, bits = 16, ch = 2, fmt = 1; int s16 = 16;
    fwrite("RIFF", 1, 4, f); fwrite(&cs, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&s16, 4, 1, f); fwrite(&fmt, 2, 1, f); fwrite(&ch, 2, 1, f); fwrite(&sr, 4, 1, f); fwrite(&br, 4, 1, f); fwrite(&ba, 2, 1, f); fwrite(&bits, 2, 1, f); fwrite("data", 1, 4, f); fwrite(&ds, 4, 1, f);
    for (int i = 0; i < n; i++) { short a = (short)(std::max(-1.f, std::min(1.f, L[i])) * 32000), b = (short)(std::max(-1.f, std::min(1.f, R[i])) * 32000); fwrite(&a, 2, 1, f); fwrite(&b, 2, 1, f); }
    fclose(f);
}
int main(int argc, char** argv) {
    if (argc < 3) { printf("usage: render <prog_bin|init> <out.wav> [--seq] [--sr N] [--osc unitdir] [--set field=value]\n"); return 2; }
    mlxd::Engine e;
    std::string err;
    if (std::string(argv[1]) != "init") {
        std::string d = slurp(argv[1]);
        if (!e.prog.fromBytes((const uint8_t*)d.data(), d.size(), err)) { printf("%s\n", err.c_str()); return 1; }
    }
    bool seq = false; int sr = 48000;
    for (int i = 3; i < argc; i++) {
        std::string a = argv[i];
        if (a == "--seq") seq = true;
        else if (a == "--sr") sr = atoi(argv[++i]);
        else if (a == "--osc") {
            std::string dir = argv[++i];
            mlxd::UnitSlot s;
            if (!logue::parseManifest(slurp(dir + "/manifest.json"), s.info, err)) { printf("%s\n", err.c_str()); return 1; }
            std::string pl = slurp(dir + "/payload.bin"); s.payload.assign(pl.begin(), pl.end());
            e.oscSlots[0] = s;
        } else if (a == "--set") {
            std::string kv = argv[++i]; auto eq = kv.find('=');
            for (int f = 0; f < mlxd::kNumFields; f++) if (kv.substr(0, eq) == mlxd::fields()[f].id) e.prog.set(f, atoi(kv.c_str() + eq + 1));
        }
    }
    e.prepare(sr, 512);
    printf("program: %s\n", e.prog.name().c_str());
    const int total = sr * 6;
    std::vector<float> L(total), R(total);
    const int blk = 256;
    auto t0 = std::chrono::steady_clock::now();
    if (seq) e.seqPlaying = true;
    for (int pos = 0; pos < total; pos += blk) {
        if (!seq) {
            if (pos == 0) { e.noteOn(48, 100); e.noteOn(51, 90); e.noteOn(55, 95); }
            if (pos <= sr * 3 && pos + blk > sr * 3) { e.noteOff(48); e.noteOff(51); e.noteOff(55); }
        }
        e.process(&L[pos], &R[pos], std::min(blk, total - pos));
    }
    double dt = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    float peak = 0; double rms = 0; int nans = 0;
    for (int i = 0; i < total; i++) { if (!std::isfinite(L[i])) nans++; peak = std::max(peak, std::fabs(L[i])); rms += L[i] * L[i]; }
    printf("peak %.3f  rms %.4f  nan %d  | 6 s rendered in %.2f s (%.0fx real time) %s\n", peak, std::sqrt(rms / total), nans, dt, 6.0 / dt, e.status().c_str());
    wav(argv[2], L, R, sr);
}
