#pragma once
#include "MelodyUi.h"
#include "PluginProcessor.h"

// The FX page (tab FX): presets, "Aplicar em" (everything or one part), six modules (filter, saturation,
// compressor, stereo, delay, reverb) and, at the bottom, the mixer of the three parts with MASTER.
// The play / stop buttons and the MASTER knob belong to the editor and are moved here while the page shows.

class FxPage final : public juce::Component, public mui::Helpful, private juce::Timer {
public:
    explicit FxPage(MelodyCodeProcessor&);
    ~FxPage() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void visibilityChanged() override;
    void sync();                        // controls from proc.fx[target]

    enum Module { filter, saturation, compressor, stereo, delay, reverb, moduleCount };
    int target { 3 };                   // processor fx index: 0 melody, 1 bass, 2 chords, 3 everything
    juce::Rectangle<int> transportBounds() const { return { 24, 728, 1552, 136 }; }
    std::function<void()> onMixChanged;

private:
    void timerCallback() override;
    juce::Rectangle<int> moduleBounds(int) const;
    juce::Rectangle<float> visBounds(int) const;
    void drawVisual(juce::Graphics&, int module, juce::Rectangle<float>, const FxSettings&) const;
    juce::Rectangle<float> presetChip(int) const;
    juce::Rectangle<float> arrow(int side) const;
    juce::Rectangle<float> resetArea() const;
    juce::Rectangle<float> channelBounds(int ch) const;     // 0 melody, 1 chords, 2 bass (display order)
    juce::Rectangle<float> channelButton(int ch, int which) const;   // 0 M, 1 S, 2 Bass Code
    juce::Rectangle<float> channelSlider(int ch) const;
    int presetIndex() const;
    void changed();                     // proc.fx edited
    void setField(float FxSettings::* field, float value);
    FxSettings& settings() { return proc.fx[(size_t) target]; }

    MelodyCodeProcessor& proc;
    struct Knob { std::unique_ptr<mui::FxKnob> knob; int module; float FxSettings::* field; };
    std::vector<Knob> knobs;
    std::array<mui::PowerSwitch, moduleCount> power;
    mui::Choice satType, delayTime, reverbType, pingPong;
    mui::Segmented targetControl;
    int hoveredChip { -2 };
    int draggingChannel { -1 };
    float shownGr {};
    double shownPlayhead { -2.0 };
};
