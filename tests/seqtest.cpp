// Sequencer test: step-record a 4-step pattern (with a chord and a rest), play it back, check the steps.
#include "mlxd_engine.h"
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
    printf(fails ? "%d failures\n" : "sequencer OK\n", fails);
    return fails != 0;
}
