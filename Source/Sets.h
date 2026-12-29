#pragma once
#include <array>
#include <cstdint>
#include <vector>

// Synthesized instruments, grouped in sound sets ("conjuntos"). A set gives each layer (melody, chords, bass)
// its own patch. A patch is plain data (Sets.cpp): oscillators (analog shapes, supersaw, FM, additive partials,
// plucked string, or the sampled piano), a filter with its own envelope, amp and pitch envelopes, drive, glide
// and vibrato. The piano is the only recording: Upright Piano KW (CC0), see tools/build_piano.py.
class Sets {
public:
    struct Kit {
        const char* name; const char* description;
        const char* melody; const char* chords; const char* bass;   // patch names (Sets.cpp)
        bool sustainChords { false };   // pad-like chord sounds: one held chord per change instead of the style's rhythm
        bool rootChords { false };      // stabs that already sound like a chord: play only each chord's root
        int vibe { -1 };                // effect the set switches to when picked (-1 = keep the user's)
    };
    static constexpr int kitCount = 15;
    static const Kit& kit(int);
    static void audition(int layer, const char* patchName, float gainDb = 0.0f);   // tests only: play this patch on a layer (nullptr = the set's)

    void prepare(double sampleRate);
    void setKit(int k) { kitIndex = k < 0 || k >= kitCount ? 0 : k; }
    void setLevels(float bass, float melody, float chords) { bassLevel = bass; melodyLevel = melody; chordLevel = chords; }
    // Median pitch of each layer of the playing pattern (melody, bass, chords): every line is moved by whole
    // octaves so it sits where its patch sounds best. 0 = unknown, no move.
    void setCenters(int melody, int bass, int chords) { centers = { melody, bass, chords }; }
    // layer: 0 melody, 1 bass, 2 chords
    void noteOn(int pitch, int velocity, int lengthSamples, int layer);
    void allNotesOff();
    // adds one sample of each layer (0 melody, 1 bass, 2 chords) to layerL / layerR
    void render(float* layerL, float* layerR);
    int activeVoices() const;

    struct Patch;

private:
    static constexpr int maxUnison = 7;
    struct Voice {
        bool active {}, releasing {};
        const Patch* p {};
        int layer {}, pitch {}, left {}, age {};
        float vel {}, gain {}, panL {}, panR {};
        double freq {}, freqTarget {}, glideK { 1.0 };
        double ph[2][maxUnison] {}, mod[2] {}, part[8] {}, sub {};
        float env {}, atkK {}, decK {}, relK {}, kill {};
        float svf[2][2][2] {};          // side, stage, state
        float g {}, k {};               // filter coefficients, refreshed every few samples
        float noiseLp {}, fenv {}, fK {};
        uint32_t rng { 0x9e3779b9 };
        std::vector<float> ks; int ksPos {}; double ksDelay {}; float ksLoss {}, ksLast {};
        int zone { -1 }; double spos {}, sinc {};   // piano sample being played
        float holdPh {}, holdL {}, holdR {};          // chip: sample and hold
        int arpSlot {}, arpCount { 1 }; int64_t arpT0 {}; float arpGate { 1.0f };   // chip: chord arpeggio
        float talk[2][3][2] {}, tg[3] {};            // talk box formants
    };
    void start(Voice&, const Patch&, int pitch, float vel, int length, int layer, const Voice* legatoFrom);
    void renderVoice(Voice&, float& l, float& r);
    std::array<Voice, 64> voices {};
    double sr { 44100.0 };
    int kitIndex {};
    float bassLevel { 0.8f }, melodyLevel { 0.8f }, chordLevel { 0.8f };
    std::array<int, 3> centers {};
    int panFlip {};
    int64_t clock {};   // samples rendered (arpeggio timing)
};
