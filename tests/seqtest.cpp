// Sequencer test: step-record a 4-step pattern (with a chord and a rest), play it back, check the steps.
#include "mlxd_engine.h"
#include <algorithm>
#include <cstdio>
int main() {
    mlxd::Engine e; e.prepare(48000, 256);
    std::vector<float> L(256), R(256);
    auto run = [&](int blocks) { for (int i = 0; i < blocks; i++) e.process(L.data(), R.data(), 256); };
    run(4);
    e.clearSequence();
    e.startRec();
    e.noteOn(48, 100); run(2); e.noteOff(48); run(2);                                  // step 1: C3
    e.noteOn(60, 90); e.noteOn(64, 90); e.noteOn(67, 90); run(2);                      // step 2: chord
    e.noteOff(60); e.noteOff(64); e.noteOff(67); run(2);
    e.rest(); run(2);                                                                  // step 3: rest
    e.noteOn(55, 110); run(2); e.noteOff(55); run(2);                                  // step 4: G3
    e.stopRec();
    int fails = 0;
    auto expect = [&](bool c, const char* what) { if (!c) { printf("FAIL: %s\n", what); fails++; } };
    expect(e.prog.get(mlxd::SEQ_LENGTH) == 4, "length 4");
    expect(e.prog.stepNote(0, 0) == 48, "step1 note");
    expect(e.prog.stepNote(1, 0) == 60 && e.prog.stepNote(1, 1) == 64 && e.prog.stepNote(1, 2) == 67, "step2 chord");
    expect(e.prog.stepVelocity(2, 0) == 0, "step3 rest");
    expect(e.prog.stepNote(3, 0) == 55 && e.prog.stepVelocity(3, 0) == 110, "step4 note+velocity");
    // play back: at 120 BPM a 1/16 step is 6000 samples; 4 steps = 24000 samples
    e.seqPlaying = true;
    int stepsSeen[16] = {}; double energy[4] = {};
    for (int b = 0; b < 2 * 24000 / 256; b++) {
        e.process(L.data(), R.data(), 256);
        const int st = e.uiStep.load();
        if (st >= 0 && st < 16) { stepsSeen[st]++; for (float v : L) energy[st % 4] += v * v; }
    }
    e.seqPlaying = false; run(2);
    printf("blocks per step: %d %d %d %d (others %d)   energy: %.1f %.1f %.2f %.1f\n", stepsSeen[0], stepsSeen[1], stepsSeen[2], stepsSeen[3], stepsSeen[4], energy[0], energy[1], energy[2], energy[3]);
    expect(stepsSeen[0] > 0 && stepsSeen[3] > 0 && stepsSeen[4] == 0, "loops over 4 steps");
    expect(energy[1] > energy[2] * 5, "chord louder than the rest step");
    // real-time recording: add a note while playing
    e.seqPlaying = true; e.startRec(); run(3);
    const int st = e.uiStep.load(); e.noteOn(72, 80); run(1); e.noteOff(72); e.stopRec(); e.seqPlaying = false;
    bool found = false; for (int k = 0; k < 8; k++) if (e.prog.stepNote(st, k) == 72) found = true;
    expect(found, "real-time note recorded into the playing step");
    run(4);
    // put the pattern back to one note on step 1 for the voice mode checks
    for (int k = 1; k < 8; k++) e.prog.raw[mlxd::kStepBase + 0 * mlxd::kStepSize + 8 + k] = 0;
    // voice modes follow the sequencer: step 1 holds one note (C3)
    auto voicesAtStep1 = [&](int vmType, int depth) {
        e.prog.set(mlxd::VM_TYPE, vmType); e.prog.set(mlxd::VM_DEPTH, depth);
        e.seqPlaying = true;
        std::vector<int> notes; int gated = 0;
        for (int b = 0; b < 200 && notes.empty(); b++) {
            const int before = e.uiStep.load();
            e.process(L.data(), R.data(), 256);
            if (before != 0 && e.uiStep.load() == 0) { gated = e.gatedVoices(); notes = e.gatedNotes(); }
        }
        e.seqPlaying = false; run(4);
        std::sort(notes.begin(), notes.end());
        printf("  mode %d depth %4d: %d voices, notes", vmType, depth, gated); for (int n : notes) printf(" %d", n); printf("\n");
        return notes;
    };
    auto uni = voicesAtStep1(3, 600);
    expect(uni.size() == 4, "UNISON uses all 4 voices on a sequence step");
    auto chord = voicesAtStep1(2, 300);   // depth 220..292 = Maj, 293..365 = sus4
    expect(chord.size() == 4 && chord[0] == 48 && chord[1] != 48, "CHORD builds a chord on a sequence step");
    auto poly = voicesAtStep1(4, 0);
    expect(poly.size() == 1, "POLY plays the step's single note on one voice");
    auto duo = voicesAtStep1(4, 700);
    expect(duo.size() == 2, "POLY duo (depth > 255) doubles the step's note");
    {   // ARP: the step's chord (step 2: C E G) feeds the arpeggiator
        e.prog.set(mlxd::VM_TYPE, 1); e.prog.set(mlxd::VM_DEPTH, 200); e.prog.set(mlxd::ARP_RATE, 9);   // RISE 1, 1/64
        e.seqPlaying = true;
        std::vector<int> heard;
        for (int b = 0; b < 400; b++) {
            e.process(L.data(), R.data(), 256);
            if (e.uiStep.load() == 1) for (int n : e.gatedNotes()) if (std::find(heard.begin(), heard.end(), n) == heard.end()) heard.push_back(n);
        }
        e.seqPlaying = false; run(4);
        std::sort(heard.begin(), heard.end());
        printf("  arp on step 2 played:"); for (int n : heard) printf(" %d", n); printf("\n");
        expect(heard.size() >= 2, "ARP arpeggiates a sequence step's chord");
    }
    printf(fails ? "%d failures\n" : "sequencer OK\n", fails);
    return fails != 0;
}
