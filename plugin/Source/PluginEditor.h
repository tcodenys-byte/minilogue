#pragma once
#include "PluginProcessor.h"

// The panel: controls in the hardware's arrangement (sections left to right: master, display & voice mode,
// VCO 1/2, multi engine, mixer, filter, EGs & LFO, effects; edit / sequencer buttons and steps 1-16 below),
// drawn in byte's light panel / black knob / orange accent style.
namespace ui {

struct Colours {
    static inline bool dark = false;   // dark theme: charcoal brushed metal, aluminium-cap knobs
    static juce::Colour panel() { return dark ? juce::Colour(0xff17171a) : juce::Colour(0xffdcd7cb); }
    static juce::Colour panelDark() { return dark ? juce::Colour(0xff101012) : juce::Colour(0xffc9c3b5); }
    static juce::Colour frame() { return dark ? juce::Colour(0xff34343a) : juce::Colour(0xffbfb8a9); }
    static juce::Colour text() { return dark ? juce::Colour(0xffd9d6cf) : juce::Colour(0xff2f2d2a); }
    static juce::Colour subtext() { return dark ? juce::Colour(0xff8d8a84) : juce::Colour(0xff5d5a54); }
    // accent: orange on the light panel; on the dark panel purple built around #4B006E (that exact colour for
    // filled highlights, brighter shades of the same hue for thin arcs, LEDs and display text so they read)
    static juce::Colour accent() { return dark ? juce::Colour(0xff8d2cc9) : juce::Colour(0xffe0592a); }
    static juce::Colour accentDeep() { return dark ? juce::Colour(0xff4b006e) : juce::Colour(0xffe0592a); }
    static juce::Colour onAccent() { return dark ? juce::Colours::white : juce::Colours::black; }   // text on a highlight
    static juce::Colour knob() { return juce::Colour(0xff1c1c1e); }
    static juce::Colour button() { return dark ? juce::Colour(0xff2e2e33) : juce::Colour(0xff2b2b2e); }
    static juce::Colour display() { return juce::Colour(0xff0d0d0f); }
    static juce::Colour displayText() { return dark ? juce::Colour(0xffc99af0) : juce::Colour(0xfff09a3e); }
    static juce::Colour well() { return dark ? juce::Colour(0x1effffff) : juce::Colour(0x18000000); }   // switch background
};

class MlxdLook : public juce::LookAndFeel_V4 {
public:
    MlxdLook();
    void drawRotarySlider(juce::Graphics&, int x, int y, int w, int h, float pos, float start, float end, juce::Slider&) override;
    static void drawMetalKnob(juce::Graphics&, juce::Point<float> c, float r, float angle);
    juce::Font labelFont(float h) const;
};

// a knob bound to a program field (or a function choosing the field, for the routed controls)
class Knob : public juce::Component {
public:
    Knob(MlxdProcessor& p, juce::String label, std::function<int()> fieldFn, bool big = false, bool bipolar = false);
    void resized() override;
    void paint(juce::Graphics&) override;
    void refresh();
    juce::Slider slider;
private:
    MlxdProcessor& proc;
    juce::String label;
    std::function<int()> fieldFn;
    bool big, bipolar;
    int boundField = -1;
};

// a multi-position switch: labels stacked with an LED for the selected position; click a label to select
class Switch : public juce::Component {
public:
    Switch(MlxdProcessor& p, juce::String title, juce::StringArray positions, std::function<int()> get, std::function<void(int)> set, bool horizontal = false);
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void refresh() { const int v = get(); if (v != value) { value = v; repaint(); } }
private:
    MlxdProcessor& proc;
    juce::String title;
    juce::StringArray positions;
    std::function<int()> get;
    std::function<void(int)> set;
    bool horizontal;
    int value = -1;
    juce::Rectangle<float> itemArea(int i) const;
};

// EDIT MODE pages: the parameters on each page (selected with buttons 1-16), and value text for the display
std::vector<int> editFields(const MlxdProcessor& p, int page);
juce::String editPageTitle(int page);
juce::String fieldValueText(const MlxdProcessor& p, int field, int value);
juce::String fieldLabel(const MlxdProcessor& p, int field);

// a panel push button with an orange LED bar
class PanelButton : public juce::Component {
public:
    PanelButton(juce::String text, std::function<void()> click, std::function<bool()> lit = nullptr, juce::String sub = {});
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override { down = true; repaint(); }
    void mouseUp(const juce::MouseEvent& e) override { down = false; repaint(); if (contains(e.getPosition()) && click) click(); }
    void refresh() {
        const bool l = lit ? lit() : false;
        const juce::String sb = subFn ? subFn() : sub;
        if (l != on || sb != sub) { on = l; sub = sb; repaint(); }
    }
    std::function<void()> click;
    std::function<bool()> lit;
    std::function<juce::String()> subFn;   // live text under the button
private:
    juce::String text, sub;
    bool down = false, on = false;
};

class Display : public juce::Component {
public:
    explicit Display(MlxdProcessor& p) : proc(p) {}
    void paint(juce::Graphics&) override;
    int page = 0;   // 0 = normal, 1..4 = EDIT MODE pages
    int sel = 0;    // selected parameter on the page
private:
    MlxdProcessor& proc;
};

class Joystick : public juce::Component {
public:
    explicit Joystick(MlxdProcessor& p) : proc(p) {}
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent& e) override { mouseDrag(e); }
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
private:
    MlxdProcessor& proc;
    juce::Point<float> pos;
};

// preset browser: every program in the preset folder (and its sub-folders), searchable; click to load
class PresetBrowser : public juce::Component, private juce::ListBoxModel {
public:
    explicit PresetBrowser(MlxdProcessor& p);
    ~PresetBrowser() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void open();                      // show and (re)scan
    std::function<void()> onClose;
    std::function<void(const juce::String&)> onError;

    struct Entry { juce::File file; int index = 0; int count = 1; juce::String name, where, folder; mlxd::Program prog; };
    void setFolder(const juce::String& rel);   // "" = all folders

private:
    int getNumRows() override { return (int)shown.size(); }
    void paintListBoxItem(int row, juce::Graphics&, int w, int h, bool selected) override;
    void listBoxItemClicked(int row, const juce::MouseEvent&) override;
    void listBoxItemDoubleClicked(int row, const juce::MouseEvent&) override;
    void returnKeyPressed(int row) override;
    void selectedRowsChanged(int row) override;
public:
    void applyTheme();
private:
    void scan();
    void filter();
    void buildTree(const juce::StringArray& dirs);
    void load(int row);
    juce::File folder() const;

    MlxdProcessor& proc;
    juce::TextEditor search;
    PanelButton folderBtn, rescanBtn, closeBtn;
    juce::ListBox list;
    juce::TreeView tree;
    std::unique_ptr<juce::TreeViewItem> treeRoot;
    juce::String folderSel;                  // selected folder, relative to the preset folder
    juce::String libraryKey;                 // which list is currently the host's program list
    std::vector<Entry> all, shown;
    juce::String status;
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>>(true);
    std::unique_ptr<juce::FileChooser> chooser;
    int loadedRow = -1;
    bool scanning = false;
};

// the panel surface: section frames, titles and the bottom bar
class PanelSurface : public juce::Component {
public:
    void paint(juce::Graphics&) override;
    juce::Rectangle<int>* sections = nullptr;
    juce::String* titles = nullptr;
    int count = 0;
    std::function<juce::String()> programText;
    juce::Image metal;   // cached dark-theme texture
};

} // namespace ui

class MlxdEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit MlxdEditor(MlxdProcessor&);
    ~MlxdEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;

    static constexpr int kW = 1700, kH = 614;

private:
    void timerCallback() override;
    void layoutPanel();
    void loadDialog();
    void saveDialog();
    void unitsMenu();
    void showError(const juce::String& e);
    int multiShapeField() const;
    int multiTypeField() const;
    void setTheme(bool dark);
    void editButton(bool backwards);
    int fxSel() const { return fxSelect; }

    MlxdProcessor& proc;
    ui::MlxdLook look;
    ui::PanelSurface content;   // everything, laid out in kW x kH design units and scaled
    std::vector<std::unique_ptr<ui::Knob>> knobs;
    std::vector<std::unique_ptr<ui::Switch>> switches;
    std::vector<std::unique_ptr<ui::PanelButton>> buttons;
    std::vector<std::unique_ptr<ui::PanelButton>> steps;
    std::unique_ptr<ui::Display> display;
    std::unique_ptr<ui::Joystick> joystick;
    ui::Knob* valueKnob = nullptr;   // PROGRAM / VALUE
    std::unique_ptr<juce::FileChooser> chooser;
    std::unique_ptr<ui::PresetBrowser> browser;
    juce::Rectangle<int> sections[16];
    juce::String sectionTitles[16];
    int si = 0;
    bool shift = false;
    int fxSelect = 0;              // 0 DEL 1 REV 2 MOD (EFFECTS selector)
    juce::String error; int errorTicks = 0;
    juce::String lastName;
    juce::String flash; int flashTicks = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MlxdEditor)
};
