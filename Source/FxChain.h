#pragma once
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>

// The FX page: filter (high/low pass), saturation, compressor, stereo, delay and reverb, in that order,
// on the chords (the reference beat is not processed). Every module can be switched off; all off = the dry sound.
struct FxSettings {
    // every field is a float so the parameters can be walked as a list (on/off and choices are whole numbers)
    float filterOn {}, highPass { 20.0f }, lowPass { 20000.0f }, resonance {};
    float satOn {}, satType {}, drive {}, satTone { 0.5f }, satMix { 1.0f };                       // type 0 FITA, 1 VÁLVULA, 2 BIT
    float compOn {}, threshold { -18.0f }, ratio { 3.0f }, attackMs { 10.0f }, makeup {};
    float stereoOn {}, width { 1.0f }, chorus {}, monoBass { 120.0f };
    float delayOn {}, delayTime { 1.0f }, pingPong {}, feedback { 0.35f }, delayTone { 5000.0f }, delayMix { 0.2f };   // time 0 1/4, 1 1/8., 2 1/8, 3 1/16
    float reverbOn {}, reverbType { 1.0f }, size { 0.5f }, preDelayMs { 20.0f }, bright { 0.5f }, reverbMix { 0.25f };  // type 0 SALA, 1 HALL, 2 PLATE, 3 ESPAÇO
};

// The FX parameters, in FxSettings order: id, name, range, and the choices for the ones that are lists.
struct FxParam { const char* id; const char* name; float min, max, centre; const char* choices; float FxSettings::* field; };
const std::array<FxParam, 32>& fxParams();

class FxChain {
public:
    void prepare(double sampleRate, int maximumBlockSize);
    void reset();   // every tail silent (STOP)
    void process(juce::AudioBuffer<float>&, int start, int numSamples, const FxSettings&, double bpm);
    float gainReductionDb() const { return grDb.load(); }

    // Presets of the FX page: names in Portuguese, UTF-8.
    struct Preset { const char* name; const char* description; FxSettings settings; };
    static const std::array<Preset, 9>& presets();

private:
    double sr { 44100.0 };
    juce::dsp::StateVariableTPTFilter<float> hp, lp;
    juce::dsp::Compressor<float> comp;
    juce::Reverb reverb;
    std::vector<float> chorusBuf[2], delayBuf[2], preBuf[2];
    int chorusPos {}, delayPos {}, prePos {};
    double chorusPhase {};
    float delayLp[2] {}, monoHp[2] {}, monoX[2] {}, toneLp[2] {}, hold[2] {}; int holdCount {};
    float delaySamplesNow { 1000.0f };
    std::atomic<float> grDb { 0.0f };
    juce::HeapBlock<float> scratch;
    int scratchSize {};
};
