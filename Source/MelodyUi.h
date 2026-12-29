#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include "AMUI.h"

// Melody Code 2.0 widgets: the same pieces as Chord Code 2.0 (ccui), drawn in Melody's colours
// (teal -> purple). Sizes are in design units of the 1600 x 1000 layout.

namespace Theme {
constexpr int width = 1600, height = 1000;     // design canvas
constexpr int windowWidth = 1240;              // the window at 100%
// Audio Makers UI: the same neutrals as Chord Code; only the accent is Melody's own.
const juce::Colour bg { 0xff0b0d11 }, panel { 0xff12151b }, panel2 { 0xff181c24 }, hover { 0xff1f242e }, line { 0xff262b36 }, line2 { 0xff343a47 },
    fg { 0xfff2f4f8 }, mute { 0xff9aa3b2 }, quiet { 0xff5f6878 }, acc { 0xff2ee6c5 }, acc2 { 0xff7c5cff }, ink { 0xff04201b },
    danger { 0xffff6b6b }, warn { 0xffffc83d }, pink { 0xffff6aa8 }, subPurple { 0xff9d8cff },
    panelFill { 0xff0f1217 }, panelLine { 0xff1c2029 }, fieldFill { 0xff141820 }, fieldLine { 0xff232834 }, inkText { 0xffd6dbe4 };
juce::Font font(float h, bool bold = false);
juce::Font semi(float h);                  // SemiBold: control values and buttons
juce::Font label(float h = 11.0f);         // upper-case overline label
juce::Font button(float h = 13.0f);        // upper-case button text
juce::ColourGradient accent(juce::Rectangle<float>);
void overline(juce::Graphics&, const juce::String&, juce::Rectangle<float>, juce::Colour = mute, float size = 12.0f,
              juce::Justification = juce::Justification::centredLeft);
void fillField(juce::Graphics&, juce::Rectangle<float>, bool hover, float radius = 10.0f);
void drawPanel(juce::Graphics&, juce::Rectangle<float>, float radius = 16.0f);
void drawLinkIcon(juce::Graphics&, juce::Rectangle<float>, juce::Colour);
}

namespace mui {

// Anything that explains itself in the help strip at the bottom.
struct Helpful { juce::String help; };

class FlatButton final : public juce::Button, public Helpful {
public:
    enum class Style { ghost, hero, round, icon };
    FlatButton(Style s, AMUI::Icon i, juce::String text = {}) : juce::Button(text), style(s), icon(i) { setMouseCursor(juce::MouseCursor::PointingHandCursor); }
    void setIcon(AMUI::Icon i) { if (icon != i) { icon = i; repaint(); } }
    void setOn(bool v) { if (on != v) { on = v; repaint(); } }
    bool isOn() const { return on; }
    bool dot {};   // yellow dot (update available)
    void paintButton(juce::Graphics&, bool over, bool down) override;
private:
    Style style;
    AMUI::Icon icon;
    bool on {};
};

// Header chip: overline label, value, chevron; a link mark when LINK drives the value.
class ChoiceChip final : public juce::Component, public Helpful {
public:
    juce::String label, value;
    bool linked {};
    std::function<void()> onOpen;
    void paint(juce::Graphics&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseEnter(const juce::MouseEvent&) override { repaint(); }
    void mouseExit(const juce::MouseEvent&) override { repaint(); }
};

// Header pill (LINK, SYNC, MIDI OUT).
class Pill final : public juce::Component, public Helpful {
public:
    juce::String text;
    bool on {}, dot {}, live {};
    std::function<void()> onClick;
    void paint(juce::Graphics&) override;
    void mouseUp(const juce::MouseEvent& e) override { if (onClick && getLocalBounds().contains(e.getPosition())) onClick(); }
    void mouseEnter(const juce::MouseEvent&) override { repaint(); }
    void mouseExit(const juce::MouseEvent&) override { repaint(); }
};

class Segmented final : public juce::Component, public Helpful {
public:
    juce::StringArray items;
    int selected { -1 };
    bool accentSelected {};   // selected cell outlined in teal (shape buttons)
    float textSize { 14.0f };
    std::function<void(int)> onSelect;
    std::vector<juce::String> itemHelp;
    void paint(juce::Graphics&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override { hovered = -1; repaint(); }
    juce::String currentHelp() const { return hovered >= 0 && hovered < (int) itemHelp.size() ? itemHelp[(size_t) hovered] : help; }
    int hovered { -1 };
private:
    int cellAt(float x) const;
};

// Knob with five fixed levels.
class SteppedKnob final : public juce::Component, public Helpful {
public:
    juce::String title, minLabel, maxLabel;
    juce::StringArray levels;
    std::vector<juce::String> levelHelp;
    int value {};
    std::function<void(int)> onChange;
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseEnter(const juce::MouseEvent&) override { repaint(); }
    void mouseExit(const juce::MouseEvent&) override { repaint(); }
    juce::String helpText() const;
    void setQuiet(int v) { value = v; repaint(); }
private:
    juce::Point<float> centre() const { return { getWidth() * 0.5f, 78.0f }; }
    void set(int v);
    int dragStartValue {};
    bool dragged {};
};

// MIDI / WAV tile: drag it into the DAW, or click to save the file.
class DragTile final : public juce::Component, public Helpful {
public:
    juce::String text;
    std::function<void()> dragAction, clickAction;
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override { started = false; }
    void mouseDrag(const juce::MouseEvent& e) override { if (!started && e.getDistanceFromDragStart() > 5 && dragAction) { started = true; dragAction(); } }
    void mouseUp(const juce::MouseEvent& e) override { if (!started && clickAction && getLocalBounds().contains(e.getPosition())) clickAction(); started = false; }
    void mouseEnter(const juce::MouseEvent&) override { repaint(); }
    void mouseExit(const juce::MouseEvent&) override { repaint(); }
private:
    bool started {};
};

class HelpStrip final : public juce::Component {
public:
    void setText(const juce::String& t) { if (t != text) { text = t; repaint(); } }
    void paint(juce::Graphics&) override;
private:
    juce::String text;
};

// TROCAR POR row.
class AlternativeRow final : public juce::Component, public Helpful {
public:
    juce::String name, reason;
    std::function<void()> onPick;
    void paint(juce::Graphics&) override;
    void mouseUp(const juce::MouseEvent& e) override { if (onPick && getLocalBounds().contains(e.getPosition())) onPick(); }
    void mouseEnter(const juce::MouseEvent&) override { repaint(); }
    void mouseExit(const juce::MouseEvent&) override { repaint(); }
};

// Footer field of the inspector: label, value, arrows (LEVADA, TIMBRE).
class StepField final : public juce::Component, public Helpful {
public:
    juce::String label, value;
    std::function<void(int)> onStep;
    std::function<void()> onOpen;
    void paint(juce::Graphics&) override;
    void mouseUp(const juce::MouseEvent&) override;
};

// Continuous knob (FX), value under it, name at the bottom.
class FxKnob : public juce::Slider, public Helpful {
public:
    FxKnob();
    juce::String title;
    std::function<juce::String(double)> format;
    void paint(juce::Graphics&) override;
};

// MASTER: compact knob plus a stereo peak meter.
class MasterKnob final : public FxKnob {
public:
    MasterKnob();
    std::function<float(int)> level;
    void paint(juce::Graphics&) override;
};

class PowerSwitch final : public juce::Button, public Helpful {
public:
    PowerSwitch() : juce::Button({}) { setClickingTogglesState(true); setMouseCursor(juce::MouseCursor::PointingHandCursor); }
    void paintButton(juce::Graphics&, bool over, bool down) override;
};

class Choice final : public juce::Component, public Helpful {
public:
    juce::StringArray items;
    int selected {};
    std::function<void(int)> onSelect;
    void paint(juce::Graphics&) override;
    void mouseUp(const juce::MouseEvent&) override;
};

void drawArcKnob(juce::Graphics&, juce::Point<float> c, float radius, float proportion, bool hot);
}
