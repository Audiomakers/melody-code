#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"
#include "UpdateChecker.h"
#include "License.h"
#include "AMUI.h"
#include "MelodyUi.h"
#include "LoopView.h"
#include "FxPage.h"

class MelodyLook : public juce::LookAndFeel_V4 {
public:
    MelodyLook();
    void drawComboBox(juce::Graphics&, int, int, bool, int, int, int, int, juce::ComboBox&) override;
    juce::Font getComboBoxFont(juce::ComboBox&) override { return Theme::font(15.0f, true); }
    void positionComboBoxText(juce::ComboBox&, juce::Label&) override;
    juce::Font getPopupMenuFont() override { return Theme::font(15.0f, true); }
    juce::Rectangle<int> getTooltipBounds(const juce::String&, juce::Point<int>, juce::Rectangle<int>) override;
    void drawTooltip(juce::Graphics&, const juce::String&, int, int) override;
    void drawPopupMenuBackground(juce::Graphics&, int, int) override;
    void drawLinearSlider(juce::Graphics&, int, int, int, int, float, float, float, juce::Slider::SliderStyle, juce::Slider&) override;
};

using Icon = AMUI::Icon;
using AMUI::drawIcon;

class ActionButton : public juce::Button {
public:
    ActionButton(juce::String text, Icon i = Icon::none, bool accent = false, bool heroButton = false) : Button(text), icon(i), isAccent(accent), hero(heroButton) {}
    void paintButton(juce::Graphics&, bool over, bool down) override;
    Icon icon;
    bool isAccent, hero;
    bool lit {};
};

// Round header button (the settings gear).
class IconButton : public juce::Button {
public:
    explicit IconButton(Icon i) : Button("icon"), icon(i) { setMouseCursor(juce::MouseCursor::PointingHandCursor); }
    void paintButton(juce::Graphics&, bool over, bool down) override;
    Icon icon;
    bool dot {};     // yellow dot: an update is available
    bool ghost {};   // no box, small icon (the timbre arrows inside their field)
};

// What the update check found; owned by the editor, shown in the settings panel.
struct UpdateStatus {
    enum State { idle, checking, upToDate, available, failed } state { idle };
    juce::String latest, url;
};

// Full-window layer that blurs the editor behind a centred panel (same behaviour as Chord Code's pop-ups).
class ModalOverlay : public juce::Component, private juce::Timer {
public:
    ModalOverlay() { setWantsKeyboardFocus(true); setVisible(false); }
    // A locked panel (license) cannot be closed by clicking outside it or pressing Esc.
    void present(juce::Component& owner, std::unique_ptr<juce::Component> panel, float scale, bool locked = false);
    void dismiss();
    void rescale(juce::Rectangle<int> bounds, float scale);
    bool isPresenting() const { return content != nullptr; }
    juce::Component* getPanel() const { return content.get(); }
    void layoutPanel();
    void paint(juce::Graphics&) override;
    void resized() override { layoutPanel(); }
    void mouseUp(const juce::MouseEvent&) override;
    bool keyPressed(const juce::KeyPress&) override;
private:
    void timerCallback() override;
    juce::Image backdrop;
    std::unique_ptr<juce::Component> content;
    float uiScale { 1.0f }, reveal {};
    bool locked {};
};

class LicensePanel : public juce::Component {
public:
    enum class Mode { activate, revoked, change };
    LicensePanel(Mode, juce::String currentEmail);
    std::function<void(juce::String)> onSubmit;   // typed email; the panel stays busy until finish()
    std::function<void()> onCancel;
    void finish(bool success, const juce::String& message);
    bool isLocked() const { return mode != Mode::change; }
    void paint(juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;
private:
    void submit();
    Mode mode;
    juce::String email, message;
    bool busy {}, failed {};
    juce::TextEditor field;
    ActionButton activate { "ATIVAR", Icon::none, true }, cancel { "CANCELAR" };
    IconButton closeBtn { Icon::close };
};

class SettingsPanel : public juce::Component, private juce::Timer {
public:
    SettingsPanel(MelodyCodeProcessor&, UpdateStatus&, std::function<void()> close, std::function<void()> changed, std::function<void()> checkUpdate);
    void paint(juce::Graphics&) override;
    void mouseMove(const juce::MouseEvent& e) override { mouse = e.position; repaint(); }
    void mouseExit(const juce::MouseEvent&) override { mouse = { -1, -1 }; repaint(); }
    void mouseUp(const juce::MouseEvent&) override;
    static constexpr int panelWidth = 340;
    // Window size chips and the license row, wired by the editor.
    std::function<float()> windowScale;
    std::function<void(float)> setWindowScale;
    std::function<juce::String()> licenseEmail;
    std::function<void()> changeLicense;
    std::function<void()> openManual, showWelcome;
    static constexpr std::array<float, 5> scaleValues { 0.75f, 0.9f, 1.0f, 1.25f, 1.5f };
private:
    void timerCallback() override { repaint(); }
    static constexpr std::array<int, 8> bpmValues { 80, 90, 100, 110, 120, 128, 140, 160 };
    juce::Rectangle<float> syncRow() const { return { 18, 100, panelWidth - 36.0f, 40 }; }
    juce::Rectangle<float> midiRow() const { return { 18, 288, panelWidth - 36.0f, 40 }; }
    juce::Rectangle<float> dragRow() const { return { 18, 402, panelWidth - 36.0f, 40 }; }
    juce::Rectangle<float> scaleChip(size_t i) const { return { 18.0f + (float) i * 61.6f, 516, 56, 32 }; }
    juce::Rectangle<float> licenseRow() const { return { 18, 602, panelWidth - 36.0f, 40 }; }
    juce::Rectangle<float> updateRow() const { return { 18, 686, panelWidth - 36.0f, 40 }; }
    juce::Rectangle<float> manualRow() const { return { 18, 770, 176, 40 }; }
    juce::Rectangle<float> welcomeRow() const { return { 202, 770, panelWidth - 220.0f, 40 }; }
    juce::Rectangle<float> closeArea() const { return { panelWidth - 46.0f, 14, 30, 30 }; }
    juce::Rectangle<float> chip(size_t i) const { return { 18.0f + (float) (i % 4) * 77.0f, 152.0f + (float) (i / 4) * 38.0f, 70, 32 }; }
    bool isOver(juce::Rectangle<float> r) const { return r.contains(mouse); }
    MelodyCodeProcessor& proc;
    UpdateStatus& update;
    std::function<void()> close, changed, checkUpdate;
    juce::Point<float> mouse { -1, -1 };
};

// First-open screen: what Melody Code 2.0 does in four steps, with the way to the PDF tutorial.
class WelcomePanel : public juce::Component {
public:
    WelcomePanel();
    std::function<void()> onClose, onManual;
    void paint(juce::Graphics&) override;
    void resized() override;
private:
    ActionButton start { juce::String::fromUTF8("COMEÇAR"), Icon::sparkle, true }, manual { "ABRIR TUTORIAL (PDF)", Icon::note };
};

class MelodyCodeEditor : public juce::AudioProcessorEditor, public juce::DragAndDropContainer,
                         private juce::ChangeListener, private juce::Timer {
public:
    explicit MelodyCodeEditor(MelodyCodeProcessor&);
    ~MelodyCodeEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress&) override;   // ESPAÇO: play / stop
    void showFxPage(bool);
    void openManual();

private:
    struct Content : juce::Component {
        MelodyCodeEditor& owner;
        explicit Content(MelodyCodeEditor& o) : owner(o) {}
        void paint(juce::Graphics& g) override { owner.paintContent(g); }
    };
    void paintContent(juce::Graphics&);
    void layout();
    void layoutTransport();
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void syncControls();
    void selectPhrase(int);
    void updateHelp();
    void note(const juce::String&);    // a short message in the help strip (setting waits for GERAR, ...)
    juce::StringArray writeMidiFiles(const juce::File& folder, const juce::String& base, juce::String& error);
    juce::StringArray dragMidiFiles(juce::String& error);
    juce::File dragWavFile(juce::String& error);
    void revealForDrag(bool wav);
    void dragOut(bool wav);
    void showProblem(const juce::String& title, const juce::String& message);
    void showMenu(int which, juce::Component& target);    // 0 key, 1 scale, 2 style, 3 vibe
    void showLinkMenu();
    void showHistory();
    void showKitMenu();
    float panelScale() const { return (float) getWidth() / (float) Theme::windowWidth; }

    MelodyCodeProcessor& proc;
    MelodyLook look;
    Content content { *this };

    // header
    mui::Segmented pageTabs;
    mui::ChoiceChip keyChip, scaleChip, styleChip, vibeChip;
    mui::FlatButton historyButton { mui::FlatButton::Style::icon, Icon::history }, settingsButton { mui::FlatButton::Style::icon, Icon::gear };
    mui::Pill linkPill, syncPill, midiPill;

    // editor
    mui::Segmented barsControl, viewControl;
    mui::LoopView loopView { proc };
    mui::FlatButton playButton { mui::FlatButton::Style::round, Icon::play }, stopButton { mui::FlatButton::Style::icon, Icon::stop },
                    loopButton { mui::FlatButton::Style::icon, Icon::variation };
    mui::OverviewTrack overview { proc };
    mui::MasterKnob masterKnob;
    FxPage fxPage { proc };
    bool fxShown {};

    // inspector
    mui::FlatButton regenButton { mui::FlatButton::Style::icon, Icon::variation }, lockButton { mui::FlatButton::Style::icon, Icon::unlock };
    mui::RouteView route { proc };
    mui::Segmented shapeControl, roleControl, endingControl, octaveControl;
    std::array<mui::AlternativeRow, 3> alternatives;
    mui::StepField feelField, kitField;

    // knobs and actions
    mui::SteppedKnob densityKnob, registerKnob, leapKnob, repeatKnob, humanizeKnob;
    mui::FlatButton variationButton { mui::FlatButton::Style::ghost, Icon::variation, juce::String::fromUTF8("VARIAÇÃO") },
                    randomButton { mui::FlatButton::Style::ghost, Icon::dice, juce::String::fromUTF8("ALEATÓRIO") },
                    generateButton { mui::FlatButton::Style::hero, Icon::sparkle, "GERAR" };
    mui::DragTile midiTile, wavTile;
    mui::HelpStrip help;
    juce::String noteText;
    juce::uint32 noteUntil {};

    int phrase {};
    juce::uint64 shownSeed { ~0ull };
    ModalOverlay overlay;
    void openSettings();
    void checkLicense();
    void showLicense(LicensePanel::Mode);
    void showWelcome();
    void applyWindowScale(float);
    juce::SharedResourcePointer<LicenseManager> license;
    int licenseTicks {};
    void checkForUpdates(bool silent);
    UpdateStatus update;
    UpdateChecker updateChecker;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::ComponentBoundsConstrainer constrainer;
};
