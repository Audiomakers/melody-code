#pragma once
#include "MelodyUi.h"
#include "PluginProcessor.h"

// The loop editor of Melody Code 2.0: ruler, chord lane (colour = harmonic function), piano roll with the
// phrase brackets (filled notes = chord tones, outlined = passing notes) and the bass lane at the bottom.
// Plus the overview bar of the transport and the editable route of a phrase (inspector).

namespace mui {

// One chord as it sounds in the loop (from the bars or from Chord Code's LINK).
struct ChordSpan { int start {}, length {}; ccp::Chord chord; };
std::vector<ChordSpan> chordSpans(const mc::Pattern&);
juce::Colour functionColour(const ccp::Chord&, int key);
juce::String romanFor(const ccp::Chord&, int key);
bool isChordTone(const mc::Pattern&, const mc::Note&);

class LoopView final : public juce::Component, public Helpful {
public:
    explicit LoopView(MelodyCodeProcessor&);
    enum class View { melody, chords, bass, all };
    View view { View::melody };
    int selectedPhrase {};
    bool linkedChords {};
    std::function<void(int)> onSelectPhrase;
    void refresh();              // new pattern from the processor
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override { hoverHelp(-1); }
    void mouseDoubleClick(const juce::MouseEvent&) override;
    bool keyPressed(const juce::KeyPress&) override;
    static constexpr int keysW = 48, rulerH = 24, laneY = 30, laneH = 36, rollY = 74, bassH = 62;
private:
    juce::Rectangle<float> rollArea() const;
    juce::Rectangle<float> bassArea() const;
    float xOf(double tick) const;
    double tickAt(float x) const;
    float rowH() const;
    int pitchAt(float y) const;
    juce::Rectangle<float> noteRect(const mc::Note&) const;
    struct Hit { int index { -1 }; bool edge {}; };
    Hit hit(juce::Point<float>) const;
    void commit();
    void fitRange();
    void hoverHelp(int zone);
    const std::vector<mc::Note>& shownNotes() const;

    MelodyCodeProcessor& proc;
    mc::Pattern pat;
    std::vector<mc::Note> notes;     // melody, edited locally while dragging
    std::vector<ChordSpan> spans;
    int lo { 55 }, hi { 79 };
    int selected { -1 };
    struct Drag { int index { -1 }; bool resize {}; double offset {}; int pitch0 {}, startPitch {}; bool moved {}; } drag;
    int hoverZone { -2 };
};

// Transport overview: the whole melody small, phrase marks and the play position; click to jump there.
class OverviewTrack final : public juce::Component, public Helpful {
public:
    explicit OverviewTrack(MelodyCodeProcessor& p) : proc(p) {}
    mc::Pattern pat;
    void paint(juce::Graphics&) override;
    void mouseUp(const juce::MouseEvent&) override;
private:
    MelodyCodeProcessor& proc;
};

// ROTA DA FRASE: one point per note of the phrase; drag a point and the line follows (neighbours move a little too),
// always landing on the scale (and on the chord on strong beats).
class RouteView final : public juce::Component, public Helpful {
public:
    explicit RouteView(MelodyCodeProcessor& p) : proc(p) {}
    void setPhrase(int phrase, bool newOriginal);
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override { hover = -1; repaint(); }
private:
    juce::Point<float> pointOf(int k) const;
    float yOf(float pitch) const;
    MelodyCodeProcessor& proc;
    int phrase {};
    std::vector<int> ticks, pitches, original;
    int range0 {}, range1 { 1 };
    int lo { 48 }, hi { 84 };
    int hover { -1 }, dragging { -1 };
    float dragStartY {};
    std::vector<int> dragBase;
};
}
