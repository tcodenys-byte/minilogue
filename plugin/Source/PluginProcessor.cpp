#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace mlxd;

static int slotIndex(logue::Module m, int slot) {
    switch (m) {
    case logue::Module::Osc: return slot;
    case logue::Module::ModFx: return 16 + slot;
    case logue::Module::DelFx: return 32 + slot;
    case logue::Module::RevFx: return 40 + slot;
    default: return -1;
    }
}

juce::AudioProcessorValueTreeState::ParameterLayout MlxdProcessor::layout() {
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    for (int f = 0; f < kNumFields; f++) {
        if (!isHostParam(f)) continue;
        const Field& d = fields()[f];
        l.add(std::make_unique<juce::AudioParameterInt>(juce::ParameterID{d.id, 1}, d.name, d.min, d.max, d.def));
    }
    return l;
}

MlxdProcessor::MlxdProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      params(*this, nullptr, "mlxd", layout()) {
    for (int f = 0; f < kNumFields; f++) if (isHostParam(f)) params.addParameterListener(fields()[f].id, this);
    library.push_back(engine.prog);
    darkTheme = settings().getBoolValue("dark", false);
}

MlxdProcessor::~MlxdProcessor() {
    for (int f = 0; f < kNumFields; f++) if (isHostParam(f)) params.removeParameterListener(fields()[f].id, this);
}

void MlxdProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) { engine.prepare(sampleRate, samplesPerBlock); }

bool MlxdProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void MlxdProcessor::parameterChanged(const juce::String& id, float value) {
    for (int f = 0; f < kNumFields; f++)
        if (id == fields()[f].id) {
            engine.pending[(size_t)f].store((int)std::lround(value));
            if (!suppress) touchedField.store(f);
            return;
        }
}

int MlxdProcessor::field(int f) const {
    if (isHostParam(f))
        if (auto* p = params.getParameter(fields()[f].id))
            return (int)std::lround(p->convertFrom0to1(p->getValue()));
    return engine.prog.get(f);
}

void MlxdProcessor::setField(int f, int value) {
    const Field& d = fields()[f];
    value = juce::jlimit<int>(d.min, d.max, value);
    if (isHostParam(f)) {
        if (auto* p = params.getParameter(d.id)) p->setValueNotifyingHost(p->convertTo0to1((float)value));
    } else {
        const std::lock_guard<std::mutex> g(engine.lock);
        engine.prog.set(f, value);
    }
    touchedField.store(f);
}

void MlxdProcessor::programToParams() {
    suppress = true;
    for (int f = 0; f < kNumFields; f++) {
        if (!isHostParam(f)) continue;
        if (auto* p = params.getParameter(fields()[f].id)) p->setValueNotifyingHost(p->convertTo0to1((float)engine.prog.getClamped(f)));
    }
    suppress = false;
}

void MlxdProcessor::applyProgram(const Program& p) {
    {
        const std::lock_guard<std::mutex> g(engine.lock);
        engine.prog = p;
        for (auto& x : engine.pending) x.store(-1);
        engine.programChanged();
    }
    programToParams();
    // parameters echo back as pending changes with the same values; harmless
}

void MlxdProcessor::setCurrentProgram(int index) {
    if (index < 0 || index >= (int)library.size()) return;
    currentProgram = index;
    applyProgram(library[(size_t)index]);
}

juce::PropertiesFile& MlxdProcessor::settings() {
    static juce::PropertiesFile file([] {
        juce::PropertiesFile::Options o;
        o.applicationName = "mlxd";
        o.filenameSuffix = ".settings";
        o.folderName = "byte/mlxd";
        o.osxLibrarySubFolder = "Application Support";
        return o;
    }());
    return file;
}

void MlxdProcessor::storeToLibrary() {
    Program p;
    { const std::lock_guard<std::mutex> g(engine.lock); p = engine.prog; }
    if (library.empty()) library.push_back(p);
    else library[(size_t)juce::jlimit(0, (int)library.size() - 1, currentProgram)] = p;
    updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

void MlxdProcessor::setLibrary(std::vector<Program> progs, int index) {
    if (progs.empty()) return;
    library = std::move(progs);
    currentProgram = juce::jlimit(0, (int)library.size() - 1, index);
    applyProgram(library[(size_t)currentProgram]);
    updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

void MlxdProcessor::initProgram() {
    applyProgram(Program());   // Program() is the init program: saw VCO 1, filter open, poly, effects off
    touchedField.store(-1);
}

const juce::String MlxdProcessor::getProgramName(int index) {
    if (index < 0 || index >= (int)library.size()) return {};
    return juce::String(index + 1).paddedLeft('0', 3) + " " + juce::String(library[(size_t)index].name());
}

juce::String MlxdProcessor::programName() const { return juce::String(engine.prog.name()); }

void MlxdProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    keyboard.processNextMidiBuffer(midi, 0, n, true);
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition()) {
            if (auto b = pos->getBpm()) engine.hostBpm = (float)*b;
            engine.hostPlaying = pos->getIsPlaying();
            if (auto ppq = pos->getPpqPosition()) { engine.hostPpq = *ppq; engine.hostPpqValid = true; } else engine.hostPpqValid = false;
        }
    float* L = buffer.getWritePointer(0);
    float* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : L;
    int pos = 0;
    for (const auto meta : midi) {
        const auto m = meta.getMessage();
        const int at = juce::jlimit(0, n, meta.samplePosition);
        if (at > pos) { engine.process(L + pos, R + pos, at - pos); pos = at; }
        if (m.isNoteOn()) engine.noteOn(m.getNoteNumber(), m.getVelocity());
        else if (m.isNoteOff()) engine.noteOff(m.getNoteNumber());
        else if (m.isPitchWheel()) engine.bend = (m.getPitchWheelValue() - 8192) / 8192.f;
        else if (m.isController() && m.getControllerNumber() == 1) engine.joyY = m.getControllerValue() / 127.f;
        else if (m.isController() && m.getControllerNumber() == 2) engine.joyY = -m.getControllerValue() / 127.f;
        else if (m.isChannelPressure()) engine.aftertouch = m.getChannelPressureValue() / 127.f;
        else if (m.isAllNotesOff() || m.isAllSoundOff()) engine.allNotesOff();
        else if (m.isProgramChange()) {
            const int pc = m.getProgramChangeNumber();
            juce::MessageManager::callAsync([this, pc] { setCurrentProgram(pc); });
        }
    }
    if (pos < n) engine.process(L + pos, R + pos, n - pos);
    if (R == L && buffer.getNumChannels() > 1) buffer.copyFrom(1, 0, buffer, 0, 0, n);
    midi.clear();
}

// ---------------------------------------------------------------------------------------------- files
static juce::String readEntry(juce::ZipFile& zip, int i, juce::MemoryBlock& out) {
    std::unique_ptr<juce::InputStream> s(zip.createStreamForEntry(i));
    if (!s) return "cannot read " + zip.getEntry(i)->filename;
    s->readIntoMemoryBlock(out);
    return {};
}

juce::String MlxdProcessor::loadFile(const juce::File& f) {
    const auto ext = f.getFileExtension().toLowerCase();
    if (ext == ".mnlgxdunit" || ext == ".prlgunit" || ext == ".ntkdigunit") return loadUnit(f);
    juce::ZipFile zip(f);
    if (zip.getNumEntries() == 0) return f.getFileName() + " is not a program file (not a zip archive)";
    std::vector<std::pair<juce::String, int>> progs;
    for (int i = 0; i < zip.getNumEntries(); i++) {
        const auto name = zip.getEntry(i)->filename;
        if (name.endsWithIgnoreCase(".prog_bin")) progs.push_back({name, i});
    }
    if (progs.empty()) {
        for (int i = 0; i < zip.getNumEntries(); i++) if (zip.getEntry(i)->filename.endsWithIgnoreCase("manifest.json")) return loadUnit(f);
        return f.getFileName() + " has no programs in it";
    }
    std::sort(progs.begin(), progs.end(), [](auto& a, auto& b) { return a.first.compareNatural(b.first) < 0; });
    std::vector<Program> loaded;
    juce::String firstErr;
    for (auto& pr : progs) {
        juce::MemoryBlock mb;
        if (auto e = readEntry(zip, pr.second, mb); e.isNotEmpty()) { if (firstErr.isEmpty()) firstErr = e; continue; }
        Program p; std::string err;
        if (!p.fromBytes((const uint8_t*)mb.getData(), mb.getSize(), err)) { if (firstErr.isEmpty()) firstErr = pr.first + ": " + err; continue; }
        loaded.push_back(p);
    }
    if (loaded.empty()) return firstErr.isNotEmpty() ? firstErr : "no usable programs";
    library = loaded;
    currentProgram = 0;
    applyProgram(library[0]);
    updateHostDisplay(ChangeDetails().withProgramChanged(true));
    return {};
}

juce::String MlxdProcessor::saveProgram(const juce::File& f) {
    Program p;
    { const std::lock_guard<std::mutex> g(engine.lock); p = engine.prog; }
    juce::ZipFile::Builder b;
    auto add = [&](const juce::String& name, const void* data, size_t size) {
        b.addEntry(new juce::MemoryInputStream(data, size, true), 9, name, juce::Time::getCurrentTime());
    };
    add("Prog_000.prog_bin", p.raw.data(), p.raw.size());
    const juce::String info = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n\n<xd_ProgramInformation>\n  <Programmer></Programmer>\n  <Comment>mlxd by byte</Comment>\n</xd_ProgramInformation>\n";
    const juce::String fileInfo = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n\n<KorgMSLibrarian_Data>\n  <Product>minilogue xd</Product>\n  <Contents NumFavoriteData=\"0\" NumProgramData=\"1\" NumPresetInformation=\"0\"\n            NumTuneScaleData=\"0\" NumTuneOctData=\"0\">\n    <ProgramData>\n      <Information>Prog_000.prog_info</Information>\n      <ProgramBinary>Prog_000.prog_bin</ProgramBinary>\n    </ProgramData>\n  </Contents>\n</KorgMSLibrarian_Data>\n";
    add("Prog_000.prog_info", info.toRawUTF8(), info.getNumBytesAsUTF8());
    add("FileInformation.xml", fileInfo.toRawUTF8(), fileInfo.getNumBytesAsUTF8());
    f.deleteFile();
    juce::FileOutputStream out(f);
    if (!out.openedOk()) return "cannot write " + f.getFullPathName();
    double progress = 0;
    if (!b.writeToStream(out, &progress)) return "could not write the program file";
    return {};
}

juce::String MlxdProcessor::loadUnit(const juce::File& f, int slot) {
    juce::ZipFile zip(f);
    if (zip.getNumEntries() == 0) return f.getFileName() + " is not a unit file";
    return loadUnitZip(zip, slot);
}

juce::String MlxdProcessor::loadUnitZip(juce::ZipFile& zip, int slot) {
    int mi = -1, pi = -1;
    for (int i = 0; i < zip.getNumEntries(); i++) {
        const auto n = zip.getEntry(i)->filename;
        if (n.endsWithIgnoreCase("manifest.json")) mi = i;
        if (n.endsWithIgnoreCase("payload.bin")) pi = i;
    }
    if (mi < 0 || pi < 0) return "the unit file has no manifest.json / payload.bin";
    juce::MemoryBlock man, pay;
    if (auto e = readEntry(zip, mi, man); e.isNotEmpty()) return e;
    if (auto e = readEntry(zip, pi, pay); e.isNotEmpty()) return e;
    UnitSlot s;
    std::string err;
    const juce::String manText = man.toString();
    if (!logue::parseManifest(manText.toStdString(), s.info, err)) return err;
    s.payload.assign((const uint8_t*)pay.getData(), (const uint8_t*)pay.getData() + pay.getSize());
    // test-load it once so a broken unit is reported now, not when it is selected
    logue::Instance test;
    if (!test.load(s.info, s.payload)) return juce::String(s.info.name) + ": " + test.error;
    const std::lock_guard<std::mutex> g(engine.lock);
    auto place = [&](auto& slots) -> int {
        if (slot < 0) { slot = 0; for (int i = 0; i < (int)slots.size(); i++) if (!slots[(size_t)i].used()) { slot = i; break; } }
        if (slot >= (int)slots.size()) return -1;
        slots[(size_t)slot] = s;
        return slot;
    };
    int placed = -1;
    switch (s.info.module) {
    case logue::Module::Osc: placed = place(engine.oscSlots); break;
    case logue::Module::ModFx: placed = place(engine.modSlots); break;
    case logue::Module::DelFx: placed = place(engine.delSlots); break;
    case logue::Module::RevFx: placed = place(engine.revSlots); break;
    default: return "unknown unit type";
    }
    if (placed < 0) return "no free slot";
    manifests[(size_t)slotIndex(s.info.module, placed)] = manText;
    engine.unitsChanged();
    return {};
}

void MlxdProcessor::clearUnit(logue::Module m, int slot) {
    const std::lock_guard<std::mutex> g(engine.lock);
    switch (m) {
    case logue::Module::Osc: engine.oscSlots[(size_t)slot] = {}; break;
    case logue::Module::ModFx: engine.modSlots[(size_t)slot] = {}; break;
    case logue::Module::DelFx: engine.delSlots[(size_t)slot] = {}; break;
    case logue::Module::RevFx: engine.revSlots[(size_t)slot] = {}; break;
    default: return;
    }
    manifests[(size_t)slotIndex(m, slot)] = {};
    engine.unitsChanged();
}

juce::String MlxdProcessor::unitName(logue::Module m, int slot) const {
    const UnitSlot* s = nullptr;
    switch (m) {
    case logue::Module::Osc: s = &engine.oscSlots[(size_t)slot]; break;
    case logue::Module::ModFx: s = &engine.modSlots[(size_t)slot]; break;
    case logue::Module::DelFx: s = &engine.delSlots[(size_t)slot]; break;
    case logue::Module::RevFx: s = &engine.revSlots[(size_t)slot]; break;
    default: return {};
    }
    return s->used() ? juce::String(s->info.name) : juce::String();
}

// ---------------------------------------------------------------------------------------------- sequence
bool MlxdProcessor::stepOn(int step) const { return (engine.prog.get(SEQ_STEP_ON) >> step) & 1; }
bool MlxdProcessor::stepHasNotes(int step) const {
    for (int k = 0; k < 8; k++) if (engine.prog.stepVelocity(step, k) && engine.prog.stepNote(step, k)) return true;
    return false;
}
void MlxdProcessor::toggleStep(int step) {
    const std::lock_guard<std::mutex> g(engine.lock);
    engine.prog.set(SEQ_STEP_ON, engine.prog.get(SEQ_STEP_ON) ^ (1 << step));
}

// ---------------------------------------------------------------------------------------------- state
void MlxdProcessor::getStateInformation(juce::MemoryBlock& destData) {
    juce::ValueTree t("mlxd");
    t.setProperty("version", 1, nullptr);
    {
        const std::lock_guard<std::mutex> g(engine.lock);
        t.setProperty("program", juce::Base64::toBase64(engine.prog.raw.data(), engine.prog.raw.size()), nullptr);
        auto addSlots = [&](const auto& slots, logue::Module m) {
            for (int i = 0; i < (int)slots.size(); i++) {
                if (!slots[(size_t)i].used()) continue;
                juce::ValueTree u("unit");
                u.setProperty("module", (int)m, nullptr);
                u.setProperty("slot", i, nullptr);
                u.setProperty("manifest", manifests[(size_t)slotIndex(m, i)], nullptr);
                u.setProperty("payload", juce::Base64::toBase64(slots[(size_t)i].payload.data(), slots[(size_t)i].payload.size()), nullptr);
                t.appendChild(u, nullptr);
            }
        };
        addSlots(engine.oscSlots, logue::Module::Osc);
        addSlots(engine.modSlots, logue::Module::ModFx);
        addSlots(engine.delSlots, logue::Module::DelFx);
        addSlots(engine.revSlots, logue::Module::RevFx);
    }
    juce::MemoryOutputStream libs;
    for (auto& p : library) libs.write(p.raw.data(), p.raw.size());
    t.setProperty("library", juce::Base64::toBase64(libs.getData(), libs.getDataSize()), nullptr);
    t.setProperty("current", currentProgram, nullptr);
    t.setProperty("presetFolder", presetFolder, nullptr);
    t.setProperty("dark", darkTheme, nullptr);
    juce::MemoryOutputStream s(destData, false);
    t.writeToStream(s);
}

void MlxdProcessor::setStateInformation(const void* data, int sizeInBytes) {
    const auto t = juce::ValueTree::readFromData(data, (size_t)sizeInBytes);
    if (!t.hasType("mlxd")) return;
    juce::MemoryOutputStream lib;
    if (juce::Base64::convertFromBase64(lib, t["library"].toString()) && lib.getDataSize() >= 1024) {
        library.clear();
        for (size_t o = 0; o + 1024 <= lib.getDataSize(); o += 1024) {
            Program p; std::string err;
            if (p.fromBytes((const uint8_t*)lib.getData() + o, 1024, err)) library.push_back(p);
        }
        if (library.empty()) library.push_back(Program());
    }
    currentProgram = juce::jlimit(0, (int)library.size() - 1, (int)t["current"]);
    presetFolder = t["presetFolder"].toString();
    if (t.hasProperty("dark")) darkTheme = (bool)t["dark"];
    {
        const std::lock_guard<std::mutex> g(engine.lock);
        for (auto& s : engine.oscSlots) s = {};
        for (auto& s : engine.modSlots) s = {};
        for (auto& s : engine.delSlots) s = {};
        for (auto& s : engine.revSlots) s = {};
        for (auto& m : manifests) m = {};
        for (const auto& u : t) {
            if (!u.hasType("unit")) continue;
            UnitSlot s; std::string err;
            const juce::String man = u["manifest"].toString();
            if (!logue::parseManifest(man.toStdString(), s.info, err)) continue;
            juce::MemoryOutputStream pay;
            if (!juce::Base64::convertFromBase64(pay, u["payload"].toString())) continue;
            s.payload.assign((const uint8_t*)pay.getData(), (const uint8_t*)pay.getData() + pay.getDataSize());
            const int slot = (int)u["slot"];
            const auto m = (logue::Module)(int)u["module"];
            switch (m) {
            case logue::Module::Osc: if (slot < 16) engine.oscSlots[(size_t)slot] = s; break;
            case logue::Module::ModFx: if (slot < 16) engine.modSlots[(size_t)slot] = s; break;
            case logue::Module::DelFx: if (slot < 8) engine.delSlots[(size_t)slot] = s; break;
            case logue::Module::RevFx: if (slot < 8) engine.revSlots[(size_t)slot] = s; break;
            default: continue;
            }
            manifests[(size_t)slotIndex(m, slot)] = man;
        }
    }
    juce::MemoryOutputStream prog;
    Program p;
    std::string err;
    if (juce::Base64::convertFromBase64(prog, t["program"].toString()) && p.fromBytes((const uint8_t*)prog.getData(), prog.getDataSize(), err))
        applyProgram(p);
    else
        applyProgram(library[(size_t)currentProgram]);
}

juce::AudioProcessorEditor* MlxdProcessor::createEditor() { return new MlxdEditor(*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new MlxdProcessor(); }
