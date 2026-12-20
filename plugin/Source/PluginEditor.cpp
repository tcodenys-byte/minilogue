#include "PluginEditor.h"

using namespace mlxd;
using namespace ui;

// ============================================================================================== look
MlxdLook::MlxdLook() {
    setColour(juce::Slider::textBoxTextColourId, Colours::text());
    setColour(juce::PopupMenu::backgroundColourId, juce::Colour(0xff222225));
    setColour(juce::PopupMenu::textColourId, juce::Colours::white);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, Colours::accent());
}

juce::Font MlxdLook::labelFont(float h) const { return juce::Font(juce::FontOptions(h, juce::Font::bold)); }

void MlxdLook::drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end, juce::Slider& s) {
    const auto area = juce::Rectangle<float>((float)x, (float)y, (float)w, (float)h).reduced(2.f);
    const float r = juce::jmin(area.getWidth(), area.getHeight()) * 0.5f;
    const auto c = area.getCentre();
    const bool bipolar = s.getProperties()["bipolar"];
    // scale dots
    const int dots = 11;
    for (int i = 0; i < dots; i++) {
        const float a = start + (end - start) * i / (dots - 1);
        const float rr = r * 0.98f;
        g.setColour(Colours::text().withAlpha(0.75f));
        g.fillEllipse(c.x + rr * std::sin(a) - 1.3f, c.y - rr * std::cos(a) - 1.3f, 2.6f, 2.6f);
    }
    // value arc
    const float ang = start + pos * (end - start);
    juce::Path arc;
    const float from = bipolar ? (start + end) * 0.5f : start;
    arc.addCentredArc(c.x, c.y, r * 0.84f, r * 0.84f, 0.f, juce::jmin(from, ang), juce::jmax(from, ang), true);
    g.setColour(Colours::accent());
    g.strokePath(arc, juce::PathStrokeType(2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    // knob body
    const float kr = r * 0.68f;
    g.setColour(juce::Colours::black.withAlpha(0.28f));
    g.fillEllipse(c.x - kr + 1.5f, c.y - kr + 3.f, kr * 2.f, kr * 2.f);
    juce::ColourGradient grad(juce::Colour(0xff3a3a3e), c.x - kr * 0.4f, c.y - kr * 0.6f, Colours::knob(), c.x + kr * 0.5f, c.y + kr * 0.8f, true);
    g.setGradientFill(grad);
    g.fillEllipse(c.x - kr, c.y - kr, kr * 2.f, kr * 2.f);
    g.setColour(juce::Colour(0xff0c0c0d));
    g.drawEllipse(c.x - kr, c.y - kr, kr * 2.f, kr * 2.f, 1.f);
    // pointer
    juce::Path ptr;
    ptr.addRoundedRectangle(-1.6f, -kr * 0.95f, 3.2f, kr * 0.5f, 1.2f);
    g.setColour(Colours::accent());
    g.fillPath(ptr, juce::AffineTransform::rotation(ang).translated(c.x, c.y));
}

// ============================================================================================== knob
Knob::Knob(MlxdProcessor& p, juce::String l, std::function<int()> fn, bool b, bool bip)
    : proc(p), label(std::move(l)), fieldFn(std::move(fn)), big(b), bipolar(bip) {
    slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    slider.setRotaryParameters(juce::MathConstants<float>::pi * 1.2f, juce::MathConstants<float>::pi * 2.8f, true);
    slider.getProperties().set("bipolar", bipolar);
    slider.setVelocityBasedMode(false);
    slider.setMouseDragSensitivity(big ? 360 : 260);
    slider.onValueChange = [this] {
        const int f = fieldFn();
        if (f >= 0) proc.setField(f, (int)slider.getValue());
    };
    slider.onDragStart = [this] { const int f = fieldFn(); if (f >= 0) if (auto* prm = proc.params.getParameter(fields()[f].id)) prm->beginChangeGesture(); };
    slider.onDragEnd = [this] { const int f = fieldFn(); if (f >= 0) if (auto* prm = proc.params.getParameter(fields()[f].id)) prm->endChangeGesture(); };
    addAndMakeVisible(slider);
    refresh();
}

void Knob::resized() {
    auto b = getLocalBounds();
    b.removeFromBottom(18);
    slider.setBounds(b);
}

void Knob::paint(juce::Graphics& g) {
    g.setColour(Colours::text());
    g.setFont(juce::Font(juce::FontOptions(11.5f, juce::Font::bold)));
    g.drawFittedText(label, getLocalBounds().removeFromBottom(18), juce::Justification::centred, 1);
}

void Knob::refresh() {
    const int f = fieldFn();
    if (f < 0) return;
    if (f != boundField) {
        boundField = f;
        slider.setRange(fields()[f].min, fields()[f].max, 1.0);
    }
    if (!slider.isMouseButtonDown()) slider.setValue(proc.field(f), juce::dontSendNotification);
}

// ============================================================================================== switch
Switch::Switch(MlxdProcessor& p, juce::String t, juce::StringArray pos, std::function<int()> g, std::function<void(int)> s, bool h)
    : proc(p), title(std::move(t)), positions(std::move(pos)), get(std::move(g)), set(std::move(s)), horizontal(h) {}

juce::Rectangle<float> Switch::itemArea(int i) const {
    auto b = getLocalBounds().toFloat();
    if (title.isNotEmpty()) b.removeFromBottom(18.f);
    const int n = positions.size();
    if (horizontal) { const float w = b.getWidth() / n; return {b.getX() + w * i, b.getY(), w, b.getHeight()}; }
    const float h = b.getHeight() / n;
    return {b.getX(), b.getY() + h * (n - 1 - i), b.getWidth(), h};   // first position at the bottom, like a lever
}

void Switch::paint(juce::Graphics& g) {
    const int n = positions.size();
    auto body = getLocalBounds().toFloat();
    if (title.isNotEmpty()) body.removeFromBottom(18.f);
    g.setColour(juce::Colour(0x18000000));
    g.fillRoundedRectangle(body.reduced(1.f), 5.f);
    for (int i = 0; i < n; i++) {
        auto r = itemArea(i).reduced(2.f, 1.f);
        const bool sel = i == value;
        auto led = horizontal ? juce::Rectangle<float>(r.getCentreX() - 4.f, r.getY() + 3.f, 8.f, 4.f)
                              : juce::Rectangle<float>(r.getX() + 4.f, r.getCentreY() - 3.f, 6.f, 6.f);
        g.setColour(sel ? Colours::accent() : juce::Colour(0xff8f897d));
        if (horizontal) g.fillRoundedRectangle(led, 2.f); else g.fillEllipse(led);
        if (sel) { g.setColour(Colours::accent().withAlpha(0.35f)); g.fillEllipse(led.expanded(3.f)); }
        g.setColour(sel ? Colours::text() : Colours::subtext());
        g.setFont(juce::Font(juce::FontOptions(10.5f, sel ? juce::Font::bold : juce::Font::plain)));
        auto tr = horizontal ? r.withTrimmedTop(9.f) : r.withTrimmedLeft(14.f);
        g.drawFittedText(positions[i], tr.toNearestInt(), horizontal ? juce::Justification::centred : juce::Justification::centredLeft, 1);
    }
    if (title.isNotEmpty()) {
        g.setColour(Colours::text());
        g.setFont(juce::Font(juce::FontOptions(11.5f, juce::Font::bold)));
        g.drawFittedText(title, getLocalBounds().removeFromBottom(18), juce::Justification::centred, 1);
    }
}

void Switch::mouseDown(const juce::MouseEvent& e) {
    for (int i = 0; i < positions.size(); i++)
        if (itemArea(i).contains(e.position)) { set(i); value = i; repaint(); return; }
}

// ============================================================================================== button
PanelButton::PanelButton(juce::String t, std::function<void()> c, std::function<bool()> l, juce::String s)
    : click(std::move(c)), lit(std::move(l)), text(std::move(t)), sub(std::move(s)) {}

void PanelButton::paint(juce::Graphics& g) {
    auto b = getLocalBounds().toFloat();
    juce::Rectangle<float> subArea;
    if (sub.isNotEmpty()) subArea = b.removeFromBottom(14.f);
    b = b.reduced(2.f);
    g.setColour(juce::Colours::black.withAlpha(0.3f));
    g.fillRoundedRectangle(b.translated(0.f, 2.f), 4.f);
    juce::ColourGradient grad(juce::Colour(0xff3b3b3f), b.getX(), b.getY(), Colours::button(), b.getX(), b.getBottom(), false);
    g.setGradientFill(grad);
    g.fillRoundedRectangle(down ? b.translated(0.f, 1.f) : b, 4.f);
    g.setColour(juce::Colours::white.withAlpha(0.92f));
    g.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
    g.drawFittedText(text, b.withTrimmedBottom(6.f).toNearestInt(), juce::Justification::centred, 2);
    auto bar = juce::Rectangle<float>(b.getX() + b.getWidth() * 0.2f, b.getBottom() - 6.f, b.getWidth() * 0.6f, 3.f);
    g.setColour(on ? Colours::accent() : juce::Colour(0xff5a4a42));
    g.fillRoundedRectangle(bar, 1.5f);
    if (on) { g.setColour(Colours::accent().withAlpha(0.3f)); g.fillRoundedRectangle(bar.expanded(2.f), 3.f); }
    if (sub.isNotEmpty()) {
        g.setColour(Colours::accent());
        g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
        g.drawFittedText(sub, subArea.toNearestInt(), juce::Justification::centred, 1);
    }
}

// ============================================================================================== display
void Display::paint(juce::Graphics& g) {
    auto b = getLocalBounds().toFloat();
    g.setColour(juce::Colour(0xff2a2a2c));
    g.fillRoundedRectangle(b, 6.f);
    auto s = b.reduced(5.f);
    g.setColour(Colours::display());
    g.fillRoundedRectangle(s, 4.f);
    s = s.reduced(8.f, 6.f);
    const auto mono = juce::Font(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 13.f, juce::Font::bold));
    g.setFont(mono);
    g.setColour(Colours::displayText());
    auto line = [&](const juce::String& t, float alpha = 1.f) {
        g.setColour(Colours::displayText().withAlpha(alpha));
        g.drawFittedText(t, s.removeFromTop(17.f).toNearestInt(), juce::Justification::centredLeft, 1);
    };
    const int prg = proc.getCurrentProgram();
    line(juce::String(prg + 1).paddedLeft('0', 3) + "  " + proc.programName());
    const int f = proc.touchedField.load();
    if (f >= 0) {
        const int v = proc.field(f);
        juce::String vs(v);
        if (f == SEL_VPM) vs = vpmName(v);
        else if (f == SEL_NOISE) vs = noiseName(v);
        else if (f == SEL_USER) { const auto n = proc.unitName(logue::Module::Osc, v); vs = juce::String(v + 1) + " " + (n.isEmpty() ? juce::String("(empty)") : n); }
        else if (f == DLY_TYPE) vs = v >= 12 ? "USER " + juce::String(v - 11) + " " + proc.unitName(logue::Module::DelFx, v - 12) : delayName(v);
        else if (f == REV_TYPE) vs = v >= 10 ? "USER " + juce::String(v - 9) + " " + proc.unitName(logue::Module::RevFx, v - 10) : reverbName(v);
        else if (f == MOD_TYPE) vs = modTypeName(v);
        else if (f == MOD_USER) vs = juce::String(v + 1) + " " + proc.unitName(logue::Module::ModFx, v);
        line(juce::String(fields()[f].name).toUpperCase() + "  " + vs, 0.9f);
    } else line("mlxd  ready", 0.6f);
    const auto st = proc.engine.status();
    const int step = proc.sequencerStep();
    if (proc.engine.recording.load() || proc.engine.seqPlaying.load()) {
        juce::String t = proc.engine.recording.load() ? (proc.engine.seqPlaying.load() ? "REC (REAL TIME)" : "STEP REC") : "PLAY";
        if (step >= 0) t << "  STEP " << (step + 1) << "/" << proc.field(SEQ_LENGTH);
        line(t, 0.9f);
    } else if (!st.empty()) line(juce::String(st), 0.75f);
    else {
        const int mt = proc.field(MULTI_TYPE);
        juce::String m = mt == 0 ? "NOISE " + juce::String(noiseName(proc.field(SEL_NOISE)))
                                 : mt == 1 ? "VPM " + juce::String(vpmName(proc.field(SEL_VPM)))
                                           : "USR " + juce::String(proc.field(SEL_USER) + 1) + " " + proc.unitName(logue::Module::Osc, proc.field(SEL_USER));
        line(m, 0.6f);
    }
    // oscilloscope
    auto sc = s.reduced(0.f, 2.f);
    juce::Path p;
    float peak = 0.05f;
    for (float v : proc.engine.scope) peak = juce::jmax(peak, std::fabs(v));
    for (int i = 0; i < 128; i++) {
        const float v = proc.engine.scope[(proc.engine.scopePos + i) & 127] / peak;
        const float x = sc.getX() + sc.getWidth() * i / 127.f, y = sc.getCentreY() - v * sc.getHeight() * 0.45f;
        if (i == 0) p.startNewSubPath(x, y); else p.lineTo(x, y);
    }
    g.setColour(Colours::displayText().withAlpha(0.85f));
    g.strokePath(p, juce::PathStrokeType(1.2f));
}

// ============================================================================================== joystick
void Joystick::paint(juce::Graphics& g) {
    auto b = getLocalBounds().toFloat().reduced(4.f);
    g.setColour(juce::Colour(0xff2a2a2c));
    g.fillRoundedRectangle(b, 10.f);
    const auto c = b.getCentre();
    const float r = juce::jmin(b.getWidth(), b.getHeight()) * 0.42f;
    g.setColour(juce::Colour(0xff111113));
    g.fillEllipse(c.x - r, c.y - r, 2 * r, 2 * r);
    const auto k = c + pos * r * 0.75f;
    g.setColour(juce::Colours::black.withAlpha(0.4f));
    g.fillEllipse(k.x - 13.f, k.y - 11.f, 26.f, 26.f);
    juce::ColourGradient grad(juce::Colour(0xff4a4a4f), k.x - 6.f, k.y - 8.f, Colours::knob(), k.x + 8.f, k.y + 10.f, true);
    g.setGradientFill(grad);
    g.fillEllipse(k.x - 13.f, k.y - 13.f, 26.f, 26.f);
    g.setColour(Colours::accent());
    g.fillEllipse(k.x - 3.f, k.y - 3.f, 6.f, 6.f);
}

void Joystick::mouseDrag(const juce::MouseEvent& e) {
    const auto b = getLocalBounds().toFloat().reduced(4.f);
    const float r = juce::jmin(b.getWidth(), b.getHeight()) * 0.42f * 0.75f;
    pos = (e.position - b.getCentre()) / r;
    pos.x = juce::jlimit(-1.f, 1.f, pos.x); pos.y = juce::jlimit(-1.f, 1.f, pos.y);
    proc.engine.bend = pos.x;
    proc.engine.joyY = -pos.y;
    repaint();
}

void Joystick::mouseUp(const juce::MouseEvent&) {
    pos = {};
    proc.engine.bend = 0.f;
    proc.engine.joyY = 0.f;
    repaint();
}

// ============================================================================================== preset browser
static bool isProgramFile(const juce::File& f) {
    return f.hasFileExtension(".mnlgxdprog") || f.hasFileExtension(".mnlgxdlib") || f.hasFileExtension(".mnlgxdpreset");
}

PresetBrowser::PresetBrowser(MlxdProcessor& p)
    : proc(p),
      folderBtn("FOLDER", nullptr), rescanBtn("RESCAN", nullptr), closeBtn("CLOSE", nullptr) {
    search.setTextToShowWhenEmpty("search name, folder or file", Colours::subtext());
    search.setFont(juce::Font(juce::FontOptions(15.f)));
    search.setColour(juce::TextEditor::backgroundColourId, Colours::display());
    search.setColour(juce::TextEditor::textColourId, Colours::displayText());
    search.setColour(juce::TextEditor::outlineColourId, Colours::frame());
    search.setColour(juce::TextEditor::focusedOutlineColourId, Colours::accent());
    search.setColour(juce::CaretComponent::caretColourId, Colours::displayText());
    search.onTextChange = [this] { filter(); };
    search.onReturnKey = [this] { if (!shown.empty()) load(juce::jmax(0, list.getSelectedRow())); };
    addAndMakeVisible(search);
    folderBtn.click = [this] {
        chooser = std::make_unique<juce::FileChooser>("Choose the preset folder", folder());
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [this](const juce::FileChooser& fc) {
            const auto d = fc.getResult();
            if (d == juce::File()) return;
            proc.presetFolder = d.getFullPathName();
            scan();
        });
    };
    rescanBtn.click = [this] { scan(); };
    closeBtn.click = [this] { setVisible(false); if (onClose) onClose(); };
    addAndMakeVisible(folderBtn);
    addAndMakeVisible(rescanBtn);
    addAndMakeVisible(closeBtn);
    list.setModel(this);
    list.setRowHeight(26);
    list.setColour(juce::ListBox::backgroundColourId, juce::Colour(0xff1a1a1c));
    list.setColour(juce::ListBox::outlineColourId, Colours::frame());
    list.setOutlineThickness(1);
    addAndMakeVisible(list);
}

PresetBrowser::~PresetBrowser() { alive->store(false); }

juce::File PresetBrowser::folder() const {
    if (proc.presetFolder.isNotEmpty()) return juce::File(proc.presetFolder);
#if JUCE_WINDOWS
    const juce::File fixed("C:\\Users\\hg\\Documents\\mlxd");
    if (fixed.isDirectory() || juce::File("C:\\Users\\hg").isDirectory()) return fixed;
#endif
    return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("mlxd");
}

void PresetBrowser::open() {
    setVisible(true);
    toFront(false);
    search.grabKeyboardFocus();
    scan();
}

void PresetBrowser::scan() {
    if (scanning) return;
    const auto dir = folder();
    if (!dir.isDirectory()) dir.createDirectory();
    scanning = true;
    status = "searching " + dir.getFullPathName() + " ...";
    repaint();
    auto flag = alive;
    juce::Component::SafePointer<PresetBrowser> safe(this);
    std::thread([dir, flag, safe] {
        std::vector<Entry> found;
        for (const auto& it : juce::RangedDirectoryIterator(dir, true, "*", juce::File::findFiles)) {
            if (!flag->load()) return;
            const auto f = it.getFile();
            if (!isProgramFile(f)) continue;
            juce::ZipFile zip(f);
            std::vector<std::pair<juce::String, int>> progs;
            for (int i = 0; i < zip.getNumEntries(); i++)
                if (zip.getEntry(i)->filename.endsWithIgnoreCase(".prog_bin")) progs.push_back({zip.getEntry(i)->filename, i});
            std::sort(progs.begin(), progs.end(), [](auto& a, auto& b) { return a.first.compareNatural(b.first) < 0; });
            const auto where = f.getParentDirectory().getRelativePathFrom(dir);
            for (int k = 0; k < (int)progs.size(); k++) {
                std::unique_ptr<juce::InputStream> s(zip.createStreamForEntry(progs[(size_t)k].second));
                if (!s) continue;
                char hdr[16] = {};
                if (s->read(hdr, 16) < 16 || std::memcmp(hdr, "PROG", 4) != 0) continue;
                juce::String name = juce::String::fromUTF8(hdr + 4, (int)strnlen(hdr + 4, 12)).trim();
                if (name.isEmpty()) name = f.getFileNameWithoutExtension();
                Entry e;
                e.file = f; e.index = k; e.count = (int)progs.size(); e.name = name;
                e.where = (where == "." ? juce::String() : where + "/") + f.getFileName();
                found.push_back(e);
            }
        }
        std::sort(found.begin(), found.end(), [](const Entry& a, const Entry& b) {
            const int c = a.where.compareNatural(b.where);
            return c != 0 ? c < 0 : a.index < b.index;
        });
        juce::MessageManager::callAsync([safe, found = std::move(found), dir]() mutable {
            if (!safe) return;
            safe->all = std::move(found);
            safe->scanning = false;
            safe->status = juce::String((int)safe->all.size()) + " programs in " + dir.getFullPathName();
            safe->filter();
            safe->repaint();
        });
    }).detach();
}

void PresetBrowser::filter() {
    const auto words = juce::StringArray::fromTokens(search.getText().toLowerCase(), " ", "");
    shown.clear();
    for (const auto& e : all) {
        const auto hay = (e.name + " " + e.where).toLowerCase();
        bool ok = true;
        for (const auto& w : words) if (w.isNotEmpty() && !hay.contains(w)) { ok = false; break; }
        if (ok) shown.push_back(e);
    }
    loadedRow = -1;
    list.updateContent();
    list.repaint();
}

void PresetBrowser::load(int row) {
    if (row < 0 || row >= (int)shown.size()) return;
    const auto& e = shown[(size_t)row];
    const auto err = proc.loadFile(e.file);
    if (err.isNotEmpty()) { if (onError) onError(e.file.getFileName() + ": " + err); return; }
    if (e.index > 0) proc.setCurrentProgram(e.index);
    loadedRow = row;
    list.repaint();
}

void PresetBrowser::paintListBoxItem(int row, juce::Graphics& g, int w, int h, bool selected) {
    if (row < 0 || row >= (int)shown.size()) return;
    const auto& e = shown[(size_t)row];
    if (selected) { g.setColour(Colours::accent().withAlpha(0.85f)); g.fillRect(0, 0, w, h); }
    else if (row % 2) { g.setColour(juce::Colours::white.withAlpha(0.03f)); g.fillRect(0, 0, w, h); }
    g.setColour(selected ? juce::Colours::black : (row == loadedRow ? Colours::accent() : Colours::displayText()));
    g.setFont(juce::Font(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 15.f, juce::Font::bold)));
    g.drawText(e.name, 14, 0, 300, h, juce::Justification::centredLeft);
    g.setColour(selected ? juce::Colours::black.withAlpha(0.75f) : juce::Colours::white.withAlpha(0.5f));
    g.setFont(juce::Font(juce::FontOptions(13.f)));
    const juce::String where = e.where + (e.count > 1 ? "  #" + juce::String(e.index + 1) : juce::String());
    g.drawText(where, 330, 0, w - 344, h, juce::Justification::centredLeft);
}

void PresetBrowser::listBoxItemClicked(int row, const juce::MouseEvent&) { load(row); }
void PresetBrowser::listBoxItemDoubleClicked(int row, const juce::MouseEvent&) { load(row); setVisible(false); }
void PresetBrowser::returnKeyPressed(int row) { load(row); }
void PresetBrowser::selectedRowsChanged(int row) { if (row >= 0 && row != loadedRow && list.hasKeyboardFocus(true)) load(row); }

void PresetBrowser::resized() {
    auto b = getLocalBounds().reduced(14);
    b.removeFromTop(30);
    auto top = b.removeFromTop(40);
    closeBtn.setBounds(top.removeFromRight(90));
    top.removeFromRight(8);
    rescanBtn.setBounds(top.removeFromRight(90));
    top.removeFromRight(8);
    folderBtn.setBounds(top.removeFromRight(90));
    top.removeFromRight(12);
    search.setBounds(top.reduced(0, 4));
    b.removeFromTop(8);
    b.removeFromBottom(24);
    list.setBounds(b);
}

void PresetBrowser::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat();
    g.setColour(juce::Colours::black.withAlpha(0.15f));
    g.fillRoundedRectangle(r.translated(0.f, 3.f), 10.f);
    g.setColour(Colours::panel().brighter(0.03f));
    g.fillRoundedRectangle(r, 10.f);
    g.setColour(Colours::frame());
    g.drawRoundedRectangle(r.reduced(0.5f), 10.f, 1.4f);
    g.setColour(Colours::text());
    g.setFont(juce::Font(juce::FontOptions(15.f, juce::Font::bold)));
    g.drawText("PRESET BROWSER", 14, 12, 400, 24, juce::Justification::centredLeft);
    g.setColour(Colours::subtext());
    g.setFont(juce::Font(juce::FontOptions(12.5f)));
    juce::String s = status;
    if (!scanning && all.empty()) s = "no .mnlgxdprog / .mnlgxdlib files in " + folder().getFullPathName() + " (FOLDER picks another)";
    else if (!scanning && shown.size() != all.size()) s += "   (" + juce::String((int)shown.size()) + " match)";
    g.drawText(s, 14, getHeight() - 32, getWidth() - 28, 20, juce::Justification::centredLeft);
}

// ============================================================================================== editor
MlxdEditor::MlxdEditor(MlxdProcessor& p) : AudioProcessorEditor(&p), proc(p) {
    setLookAndFeel(&look);
    addAndMakeVisible(content);
    content.setLookAndFeel(&look);
    layoutPanel();
    content.sections = sections;
    content.titles = sectionTitles;
    content.count = si;
    content.programText = [this] { return proc.programName(); };
    setResizable(true, true);
    setResizeLimits(kW / 2, kH / 2, kW * 2, kH * 2);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio((double)kW / kH);
    setSize((int)(kW * 0.82), (int)(kH * 0.82));
    startTimerHz(30);
}

MlxdEditor::~MlxdEditor() {
    content.setLookAndFeel(nullptr);
    setLookAndFeel(nullptr);
}

int MlxdEditor::multiShapeField() const {
    const int t = proc.field(MULTI_TYPE);
    if (shift) return t == 0 ? SSHAPE_NOISE : t == 1 ? SSHAPE_VPM : SSHAPE_USER;
    return t == 0 ? SHAPE_NOISE : t == 1 ? SHAPE_VPM : SHAPE_USER;
}
int MlxdEditor::multiTypeField() const {
    const int t = proc.field(MULTI_TYPE);
    return t == 0 ? SEL_NOISE : t == 1 ? SEL_VPM : SEL_USER;
}

void MlxdEditor::layoutPanel() {
    auto K = [&](const juce::String& label, std::function<int()> fn, int cx, int cy, int size = 64, bool bip = false) {
        auto k = std::make_unique<Knob>(proc, label, std::move(fn), size > 70, bip);
        k->setBounds(cx - size / 2 - 10, cy - size / 2, size + 20, size + 18);
        content.addAndMakeVisible(*k);
        knobs.push_back(std::move(k));
    };
    auto KF = [&](const juce::String& label, int f, int cx, int cy, int size = 64, bool bip = false) { K(label, [f] { return f; }, cx, cy, size, bip); };
    auto S = [&](const juce::String& title, juce::StringArray pos, std::function<int()> get, std::function<void(int)> set, juce::Rectangle<int> r, bool horiz = false) {
        auto s = std::make_unique<Switch>(proc, title, pos, std::move(get), std::move(set), horiz);
        s->setBounds(r);
        content.addAndMakeVisible(*s);
        switches.push_back(std::move(s));
    };
    auto SF = [&](const juce::String& title, juce::StringArray pos, int f, juce::Rectangle<int> r, int offset = 0, bool horiz = false) {
        S(title, pos, [this, f, offset] { return proc.field(f) - offset; }, [this, f, offset](int v) { proc.setField(f, v + offset); }, r, horiz);
    };
    auto B = [&](const juce::String& text, std::function<void()> click, std::function<bool()> lit, juce::Rectangle<int> r, juce::String sub = {}) {
        auto b = std::make_unique<PanelButton>(text, std::move(click), std::move(lit), sub);
        b->setBounds(r);
        content.addAndMakeVisible(*b);
        buttons.push_back(std::move(b));
    };
    si = 0;
    auto Section = [&](const juce::String& title, juce::Rectangle<int> r) { sections[si] = r; sectionTitles[si] = title; si++; };

    const int top = 18, bot = 470;   // upper panel rows
    const int r1 = 98, r2 = 238, r3 = 378;

    // 1. MASTER
    Section("", {16, top, 144, bot - top});
    KF("MASTER", PROG_LEVEL, 88, 82, 64);
    KF("TEMPO", SEQ_BPM, 88, 192, 56);
    KF("PORTAMENTO", PORTAMENTO, 88, 296, 56);
    SF("OCTAVE", {"-2", "-1", "0", "+1", "+2"}, OCTAVE, {28, 372, 120, 76}, 0, true);

    // display + PROGRAM/VALUE, VOICE MODE
    Section("", {172, top, 252, 268});
    display = std::make_unique<Display>(proc);
    display->setBounds(184, 30, 228, 150);
    content.addAndMakeVisible(*display);
    K("PROGRAM / VALUE", [] { return -1; }, 298, 230, 62);
    {   // the PROGRAM/VALUE knob steps through the loaded library
        auto& k = *knobs.back();
        k.slider.setRange(0, 1, 1);
        k.slider.onValueChange = nullptr;
        k.slider.onDragStart = nullptr; k.slider.onDragEnd = nullptr;
        k.slider.setRange(1, 500, 1);
        k.slider.onValueChange = [this, &k] {
            const int n = proc.getNumPrograms();
            const int idx = juce::jlimit(0, n - 1, (int)k.slider.getValue() - 1);
            if (idx != proc.getCurrentProgram()) proc.setCurrentProgram(idx);
        };
    }
    Section("VOICE MODE", {172, 298, 252, bot - 298});
    KF("DEPTH", VM_DEPTH, 232, 392, 56);
    S("", {"ARP / LATCH", "CHORD", "UNISON", "POLY"},
      [this] { const int t = proc.field(VM_TYPE); return t == 0 ? 0 : t - 1; },
      [this](int v) {
          const int cur = proc.field(VM_TYPE);
          if (v == 0) proc.setField(VM_TYPE, cur == 1 ? 0 : 1);   // ARP, press again for LATCH
          else proc.setField(VM_TYPE, v + 1);
      }, {296, 330, 118, 120});

    // 2. VCO 1 / VCO 2
    Section("VCO 1  /  VCO 2", {436, top, 344, bot - top});
    const juce::StringArray waves{"SQR", "TRI", "SAW"}, octs{"16'", "8'", "4'", "2'"};
    SF("WAVE", waves, VCO1_WAVE, {452, r1 - 44, 64, 84});
    SF("OCTAVE", octs, VCO1_OCT, {524, r1 - 52, 64, 100});
    KF("PITCH", VCO1_PITCH, 638, r1, 60, true);
    KF("SHAPE", VCO1_SHAPE, 724, r1, 60);
    SF("WAVE", waves, VCO2_WAVE, {452, r2 - 44, 64, 84});
    SF("OCTAVE", octs, VCO2_OCT, {524, r2 - 52, 64, 100});
    KF("PITCH", VCO2_PITCH, 638, r2, 60, true);
    KF("SHAPE", VCO2_SHAPE, 724, r2, 60);
    SF("SYNC", {"OFF", "ON"}, SYNC, {452, r3 - 30, 64, 64});
    SF("RING", {"OFF", "ON"}, RING, {524, r3 - 30, 64, 64});
    KF("CROSS MOD DEPTH", CROSS_MOD, 638, r3, 60);

    // 3. MULTI ENGINE
    Section("MULTI ENGINE", {792, top, 128, bot - top});
    SF("", {"NOISE", "VPM", "USR"}, MULTI_TYPE, {812, r1 - 46, 88, 86});
    K("TYPE", [this] { return multiTypeField(); }, 856, r2, 60);
    K("SHAPE", [this] { return multiShapeField(); }, 856, r3, 60);

    // 4. MIXER
    Section("MIXER", {932, top, 100, bot - top});
    KF("VCO 1", VCO1_LEVEL, 982, r1, 58);
    KF("VCO 2", VCO2_LEVEL, 982, r2, 58);
    KF("MULTI", MULTI_LEVEL, 982, r3, 58);

    // 5. FILTER
    Section("FILTER", {1044, top, 148, bot - top});
    KF("CUTOFF", CUTOFF, 1118, 104, 84);
    KF("RESONANCE", RESONANCE, 1118, 250, 62);
    SF("DRIVE", {"0%", "50%", "100%"}, DRIVE, {1056, r3 - 46, 62, 90});
    SF("KEYTRACK", {"0%", "50%", "100%"}, KEYTRACK, {1122, r3 - 46, 62, 90});

    // 6. AMP EG / EG / LFO
    Section("AMP EG  /  EG  /  LFO", {1204, top, 316, bot - top});
    KF("ATTACK", AEG_A, 1246, r1 - 6, 52);
    KF("DECAY", AEG_D, 1318, r1 - 6, 52);
    KF("SUSTAIN", AEG_S, 1390, r1 - 6, 52);
    KF("RELEASE", AEG_R, 1462, r1 - 6, 52);
    KF("ATTACK", EG_A, 1246, r2 - 4, 52);
    KF("DECAY", EG_D, 1318, r2 - 4, 52);
    KF("EG INT", EG_INT, 1390, r2 - 4, 52, true);
    SF("TARGET", {"CUTOFF", "PITCH 2", "PITCH"}, EG_TARGET, {1428, r2 - 46, 84, 88});
    SF("WAVE", waves, LFO_WAVE, {1214, r3 - 40, 58, 84});
    SF("MODE", {"1-SHOT", "NORMAL", "BPM"}, LFO_MODE, {1272, r3 - 40, 66, 84});
    KF("RATE", LFO_RATE, 1370, r3 + 2, 50);
    KF("INT", LFO_INT, 1430, r3 + 2, 50, true);
    SF("TARGET", {"CUTOFF", "SHAPE", "PITCH"}, LFO_TARGET, {1460, r3 - 40, 60, 84});

    // 7. EFFECTS
    Section("EFFECTS", {1532, top, 152, bot - top});
    S("", {"DEL", "REV", "MOD"}, [this] { return fxSelect; }, [this](int v) { fxSelect = v; }, {1548, r1 - 46, 58, 86});
    S("", {"OFF", "ON"},
      [this] { const int f = fxSelect == 0 ? DLY_ON : fxSelect == 1 ? REV_ON : MOD_ON; return proc.field(f); },
      [this](int v) { const int f = fxSelect == 0 ? DLY_ON : fxSelect == 1 ? REV_ON : MOD_ON; proc.setField(f, v); }, {1612, r1 - 30, 60, 60});
    B("SELECT", [this] {
        if (fxSelect == 0) proc.setField(DLY_TYPE, (proc.field(DLY_TYPE) + 1) % 20);
        else if (fxSelect == 1) proc.setField(REV_TYPE, (proc.field(REV_TYPE) + 1) % 18);
        else {   // MOD: step sub-types, then the next type
            const int t = proc.field(MOD_TYPE);
            const int subF = t == 1 ? MOD_CHORUS : t == 2 ? MOD_ENSEMBLE : t == 3 ? MOD_PHASER : t == 4 ? MOD_FLANGER : MOD_USER;
            const int count = t == 1 ? 8 : t == 2 ? 3 : t == 5 ? 16 : 8;
            const int s = proc.field(subF) + 1;
            if (s >= count) { proc.setField(subF, 0); proc.setField(MOD_TYPE, t % 5 + 1); }
            else proc.setField(subF, s);
        }
    }, nullptr, {1612, r1 + 34, 60, 30});
    K("TIME", [this] { return fxSelect == 0 ? DLY_TIME : fxSelect == 1 ? REV_TIME : MOD_TIME; }, 1608, r2, 60);
    K("DEPTH", [this] { return fxSelect == 0 ? DLY_DEPTH : fxSelect == 1 ? REV_DEPTH : MOD_DEPTH; }, 1608, r3, 60);

    // lower strip: joystick, edit, sequencer, steps
    const int by = 488, bh = 46;
    Section("", {16, 482, 144, 126});
    joystick = std::make_unique<Joystick>(proc);
    joystick->setBounds(28, 488, 120, 114);
    content.addAndMakeVisible(*joystick);
    Section("", {172, 482, 252, 126});
    B("EDIT MODE", [this] { display->page = (display->page + 1) % 4; }, [this] { return display->page != 0; }, {182, by, 56, bh});
    B("WRITE", [this] { saveDialog(); }, nullptr, {242, by, 56, bh});
    B("EXIT", [this] { display->page = 0; proc.touchedField = -1; }, nullptr, {302, by, 56, bh});
    B("SHIFT", [this] { shift = !shift; }, [this] { return shift; }, {362, by, 56, bh});
    Section("", {436, 482, 344, 126});
    B("MOTION MODE", [] {}, nullptr, {448, by, 76, bh});
    B("PLAY", [this] { proc.engine.seqPlaying = !proc.engine.seqPlaying.load(); }, [this] { return proc.engine.seqPlaying.load(); }, {530, by, 76, bh});
    B("REC", [this] { if (proc.engine.recording.load()) proc.engine.stopRec(); else proc.engine.startRec(); },
      [this] { return proc.engine.recording.load(); }, {612, by, 76, bh});
    B("REST", [this] {
        if (shift) { proc.engine.clearSequence(); shift = false; proc.lastTouched = "SEQUENCE CLEARED"; }   // SHIFT + REST: clear
        else proc.engine.rest();
    }, nullptr, {694, by, 76, bh});
    Section("", {792, 482, 892, 126});
    for (int i = 0; i < 16; i++) {
        auto b = std::make_unique<PanelButton>(juce::String(i + 1), [this, i] { proc.toggleStep(i); },
                                               [this, i] {
                                                   // the playing / recording step blinks; steps with notes stay lit
                                                   if (proc.sequencerStep() == i) return (juce::Time::getMillisecondCounter() / 120) % 2 == 0;
                                                   return proc.stepOn(i) && proc.stepHasNotes(i);
                                               });
        b->setBounds(802 + i * 55, by, 50, bh);
        content.addAndMakeVisible(*b);
        steps.push_back(std::move(b));
    }

    // bottom bar (program selector and file buttons)
    auto bar = [&](const juce::String& t, std::function<void()> c, juce::Rectangle<int> r) {
        auto b = std::make_unique<PanelButton>(t, std::move(c), nullptr);
        b->setBounds(r);
        content.addAndMakeVisible(*b);
        buttons.push_back(std::move(b));
    };
    bar("<", [this] { proc.setCurrentProgram(juce::jmax(0, proc.getCurrentProgram() - 1)); }, {1012, 620, 44, 44});
    bar(">", [this] { proc.setCurrentProgram(juce::jmin(proc.getNumPrograms() - 1, proc.getCurrentProgram() + 1)); }, {1306, 620, 44, 44});
    bar("BROWSE", [this] { if (browser->isVisible()) browser->setVisible(false); else browser->open(); }, {1360, 620, 72, 44});
    bar("LOAD", [this] { loadDialog(); }, {1436, 620, 60, 44});
    bar("SAVE", [this] { saveDialog(); }, {1500, 620, 60, 44});
    bar("INIT", [this] { proc.initProgram(); }, {1564, 620, 54, 44});
    bar("UNITS", [this] { unitsMenu(); }, {1622, 620, 62, 44});

    keys = std::make_unique<juce::MidiKeyboardComponent>(proc.keyboard, juce::MidiKeyboardComponent::horizontalKeyboard);
    keys->setAvailableRange(41, 77);   // 37 keys
    keys->setOctaveForMiddleC(4);
    keys->setColour(juce::MidiKeyboardComponent::keyDownOverlayColourId, Colours::accent().withAlpha(0.6f));
    keys->setColour(juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, Colours::accent().withAlpha(0.25f));
    keys->setBounds(16, 680, kW - 32, 186);
    keys->setKeyWidth((float)(kW - 32) / 22.0f);
    content.addAndMakeVisible(*keys);

    browser = std::make_unique<PresetBrowser>(proc);
    browser->setBounds(16, 18, kW - 32, 590);
    browser->onError = [this](const juce::String& e) { showError(e); };
    content.addChildComponent(*browser);
}

void MlxdEditor::paint(juce::Graphics& g) {
    g.fillAll(Colours::panel());
}

void MlxdEditor::resized() {
    const float s = (float)getWidth() / (float)kW;
    content.setBounds(0, 0, kW, kH);
    content.setTransform(juce::AffineTransform::scale(s));
    content.repaint();
}

void PanelSurface::paint(juce::Graphics& g) {
    const auto all = getLocalBounds().toFloat();
    // light panel with a fine horizontal grain
    g.setColour(Colours::panel());
    g.fillRect(all);
    juce::Random rnd(7);
    for (int y = 0; y < getHeight(); y += 2) {
        g.setColour(juce::Colours::white.withAlpha(0.025f + 0.03f * rnd.nextFloat()));
        g.drawHorizontalLine(y, 0.f, (float)getWidth());
    }
    for (int i = 0; i < count; i++) {
        const auto r = sections[i].toFloat();
        g.setColour(juce::Colours::black.withAlpha(0.06f));
        g.fillRoundedRectangle(r.translated(0.f, 2.f), 8.f);
        g.setColour(Colours::panel().brighter(0.04f));
        g.fillRoundedRectangle(r, 8.f);
        g.setColour(Colours::frame());
        g.drawRoundedRectangle(r.reduced(0.5f), 8.f, 1.2f);
        if (titles[i].isNotEmpty()) {
            g.setColour(Colours::text());
            g.setFont(juce::Font(juce::FontOptions(13.f, juce::Font::bold)));
            g.drawText(titles[i], r.withHeight(26.f).toNearestInt(), juce::Justification::centred);
        }
    }
    // bottom bar
    const float by = 614.f;
    g.setColour(Colours::frame());
    g.drawHorizontalLine((int)by - 4, 16.f, (float)getWidth() - 16.f);
    g.setColour(Colours::text());
    g.setFont(juce::Font(juce::FontOptions(44.f, juce::Font::bold)));
    g.drawText("mlxd", juce::Rectangle<float>(30.f, by, 160.f, 56.f), juce::Justification::centredLeft);
    g.fillRect(200.f, by + 6.f, 2.f, 44.f);
    g.setFont(juce::Font(juce::FontOptions(12.f, juce::Font::bold)));
    g.drawText("POLYPHONIC", juce::Rectangle<float>(216.f, by + 8.f, 220.f, 18.f), juce::Justification::centredLeft);
    g.drawText("SYNTHESIZER", juce::Rectangle<float>(216.f, by + 30.f, 220.f, 18.f), juce::Justification::centredLeft);
    g.fillRect(440.f, by + 6.f, 2.f, 44.f);
    g.drawText("LOADS .MNLGXDPROG PROGRAMS", juce::Rectangle<float>(456.f, by + 8.f, 300.f, 18.f), juce::Justification::centredLeft);
    g.drawText("RUNS .MNLGXDUNIT ADD-ONS", juce::Rectangle<float>(456.f, by + 30.f, 300.f, 18.f), juce::Justification::centredLeft);
    // [byte] badge
    const juce::Rectangle<float> badge(850.f, by + 4.f, 150.f, 50.f);
    g.setColour(Colours::button());
    g.fillRoundedRectangle(badge, 6.f);
    g.setColour(juce::Colours::white.withAlpha(0.9f));
    g.setFont(juce::Font(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 26.f, juce::Font::plain)));
    g.drawText("[byte]", badge, juce::Justification::centred);
    // program name window
    const juce::Rectangle<float> pw(1062.f, by + 6.f, 238.f, 44.f);
    g.setColour(Colours::display());
    g.fillRoundedRectangle(pw, 5.f);
    g.setColour(Colours::displayText());
    g.setFont(juce::Font(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 20.f, juce::Font::plain)));
    g.drawText(programText ? programText() : juce::String(), pw, juce::Justification::centred);
}

void MlxdEditor::timerCallback() {
    for (auto& k : knobs) k->refresh();
    for (auto& s : switches) s->refresh();
    for (auto& b : buttons) b->refresh();
    for (auto& b : steps) b->refresh();
    if (display) display->repaint();
    if (errorTicks > 0 && --errorTicks == 0) { error.clear(); repaint(); }
    // the PROGRAM/VALUE knob follows the current program
    for (auto& k : knobs) if (k->slider.getMaximum() == 500 && !k->slider.isMouseButtonDown()) k->slider.setValue(proc.getCurrentProgram() + 1, juce::dontSendNotification);
    const auto name = proc.programName();
    if (name != lastName) { lastName = name; content.repaint(1062, 614, 240, 60); }
}

void MlxdEditor::showError(const juce::String& e) {
    if (e.isEmpty()) return;
    juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "mlxd", e);
}

void MlxdEditor::loadDialog() {
    chooser = std::make_unique<juce::FileChooser>("Load a program, library or logue unit", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory),
                                                  "*.mnlgxdprog;*.mnlgxdlib;*.mnlgxdpreset;*.mnlgxdunit");
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems,
                         [this](const juce::FileChooser& fc) {
                             juce::StringArray errs;
                             for (auto& f : fc.getResults()) { const auto e = proc.loadFile(f); if (e.isNotEmpty()) errs.add(f.getFileName() + ": " + e); }
                             if (!errs.isEmpty()) showError(errs.joinIntoString("\n"));
                         });
}

void MlxdEditor::saveDialog() {
    const auto name = proc.programName().isEmpty() ? juce::String("program") : proc.programName();
    chooser = std::make_unique<juce::FileChooser>("Save the program", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile(name + ".mnlgxdprog"), "*.mnlgxdprog");
    chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting, [this](const juce::FileChooser& fc) {
        auto f = fc.getResult();
        if (f == juce::File()) return;
        if (!f.hasFileExtension(".mnlgxdprog")) f = f.withFileExtension(".mnlgxdprog");
        showError(proc.saveProgram(f));
    });
}

void MlxdEditor::unitsMenu() {
    juce::PopupMenu m;
    struct Kind { logue::Module mod; const char* title; int count; };
    const Kind kinds[] = {{logue::Module::Osc, "Oscillators (USR)", 16}, {logue::Module::ModFx, "Mod FX (USER)", 16},
                          {logue::Module::DelFx, "Delay (USER)", 8}, {logue::Module::RevFx, "Reverb (USER)", 8}};
    m.addItem(1, "Load unit file(s)...");
    m.addSeparator();
    int id = 100;
    for (const auto& k : kinds) {
        juce::PopupMenu sub;
        for (int i = 0; i < k.count; i++) {
            const auto n = proc.unitName(k.mod, i);
            juce::PopupMenu slot;
            slot.addItem(id + i * 2, "Load into this slot...");
            slot.addItem(id + i * 2 + 1, "Clear slot", n.isNotEmpty());
            sub.addSubMenu(juce::String(i + 1) + ": " + (n.isEmpty() ? juce::String("(empty)") : n), slot);
        }
        m.addSubMenu(k.title, sub);
        id += 100;
    }
    m.showMenuAsync(juce::PopupMenu::Options(), [this, kinds](int r) {
        if (r == 0) return;
        if (r == 1) {
            chooser = std::make_unique<juce::FileChooser>("Load logue units", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), "*.mnlgxdunit");
            chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems,
                                 [this](const juce::FileChooser& fc) {
                                     juce::StringArray errs;
                                     for (auto& f : fc.getResults()) { const auto e = proc.loadUnit(f); if (e.isNotEmpty()) errs.add(f.getFileName() + ": " + e); }
                                     if (!errs.isEmpty()) showError(errs.joinIntoString("\n"));
                                 });
            return;
        }
        const int kind = r / 100 - 1, rest = r % 100, slot = rest / 2;
        if (kind < 0 || kind > 3) return;
        const auto mod = kinds[kind].mod;
        if (rest % 2) { proc.clearUnit(mod, slot); return; }
        chooser = std::make_unique<juce::FileChooser>("Load a logue unit into slot " + juce::String(slot + 1), juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), "*.mnlgxdunit");
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this, slot](const juce::FileChooser& fc) {
            const auto f = fc.getResult();
            if (f != juce::File()) showError(proc.loadUnit(f, slot));
        });
    });
}
