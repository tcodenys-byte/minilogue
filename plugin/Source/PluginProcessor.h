#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "mlxd_engine.h"

// mlxd by byte: the synth engine as an instrument plugin. Programs are the 1024-byte program format used
// by .mnlgxdprog / .mnlgxdlib files; logue SDK units (.mnlgxdunit) are loaded into user slots.
class MlxdProcessor : public juce::AudioProcessor, private juce::AudioProcessorValueTreeState::Listener {
public:
    MlxdProcessor();
    ~MlxdProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 8.0; }

    // programs: the loaded library (from a .mnlgxdlib or single programs); the host sees them as programs
    int getNumPrograms() override { return juce::jmax(1, (int)library.size()); }
    int getCurrentProgram() override { return currentProgram; }
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    // ---- for the editor (message thread)
    juce::AudioProcessorValueTreeState params;
    mlxd::Engine engine;
    juce::MidiKeyboardState keyboard;

    int field(int f) const;                         // current value of a program field
    void setField(int f, int value);                // from the panel (notifies the host)
    juce::String loadFile(const juce::File& f);     // .mnlgxdprog/.mnlgxdlib/.mnlgxdpreset/.mnlgxdunit; returns an error or ""
    juce::String saveProgram(const juce::File& f);  // writes a .mnlgxdprog
    void initProgram();
    void setLibrary(std::vector<mlxd::Program> progs, int index);   // e.g. the preset browser's list
    void storeToLibrary();                          // SHIFT+WRITE: put the current sound into the current library slot
    bool darkTheme = false;                         // panel theme (saved with the state and as the default)
    static juce::PropertiesFile& settings();
    juce::String presetFolder;                      // browser folder (saved with the state); empty = default                             // replace the current sound with the init program
    juce::String loadUnit(const juce::File& f, int slot = -1);
    void clearUnit(logue::Module m, int slot);
    juce::String unitName(logue::Module m, int slot) const;
    juce::String programName() const;
    std::vector<mlxd::Program> library;            // programs of the loaded library
    int currentProgram = 0;
    juce::String lastTouched;
    juce::String flash;                            // short message for the display (e.g. STORED)                      // "CUTOFF 512" for the display
    std::atomic<int> touchedField{-1};
    int sequencerStep() const { return engine.uiStep.load(); }
    void toggleStep(int step);                      // step on/off in the program's sequence
    bool stepOn(int step) const;
    bool stepHasNotes(int step) const;

private:
    void parameterChanged(const juce::String& id, float value) override;
    static juce::AudioProcessorValueTreeState::ParameterLayout layout();
    void programToParams();
    void applyProgram(const mlxd::Program& p);
    juce::String loadUnitZip(juce::ZipFile& zip, int slot);
    std::array<juce::String, 16 * 2 + 8 * 2> manifests;   // per slot, for the saved state
    std::atomic<int> displayStep{-1};
    bool suppress = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MlxdProcessor)
};

// the fields exposed as host parameters (all panel and program parameters except raw sequence data)
inline bool isHostParam(int f) { return f < mlxd::SEQ_ACTIVE_STEPS || f == mlxd::ARP_GATE || f == mlxd::ARP_RATE || f == mlxd::SEQ_BPM; }
