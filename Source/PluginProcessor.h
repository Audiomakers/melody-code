#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "Core/MelodyEngine.h"
#include "Synth.h"
#include "Link.h"
#include "FxChain.h"

class MelodyCodeProcessor : public juce::AudioProcessor, public juce::ChangeBroadcaster, private juce::Timer {
public:
    MelodyCodeProcessor();

    void prepareToPlay(double, int) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 2.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    // message-thread API
    mc::Pattern pattern() const;
    mc::Settings& settings() { return current; }
    void generateAll();
    void newMelody();
    void variation();
    void setMelody(std::vector<mc::Note>);
    void applySettings();       // key/scale/style/bars changed: generate again
    void setVibe(mc::Vibe);     // preview sound now, phrase character from the next generation
    bool melodyEdited() const { return edited; }
    int historySize() const { return (int) history.size(); }
    juce::String historyLabel(int) const;
    void restoreHistory(int);

    // ---- phrases (Melody Code 2.0): the loop in two-bar phrases (one-bar in a two-bar loop)
    struct Phrase { int role {}; int ending { -1 }; int octave {}; bool locked {}; };   // role 0 PERGUNTA 1 RESPOSTA 2 GANCHO 3 FINAL; ending -1 as written, 0 tônica 1 3ª 2 5ª 3 aberto
    int phraseCount() const;
    std::pair<int, int> phraseRange(int) const;          // ticks [start, end)
    int phraseAt(int tick) const;
    const Phrase& phrase(int i) const { return phrases[(size_t) juce::jlimit(0, 7, i)]; }
    std::vector<int> phraseNotes(int i) const;           // indexes into pattern().melody, in time order
    void regeneratePhrase(int);
    void setPhraseRole(int, int role);
    void setPhraseEnding(int, int ending);
    void setPhraseOctave(int, int octave);
    void phraseSameRhythm(int);                          // TROCAR POR: same rhythm, other notes
    void phraseSimpler(int);                             // TROCAR POR: fewer notes
    void phraseEcho(int);                                // TROCAR POR: the first phrase again, fitted to these chords
    void setPhraseShape(int, int shape);                 // ROTA: 0 sobe 1 desce 2 arco 3 vale 4 reta
    void setPhraseRoute(int, const std::vector<int>& pitches);   // ROTA: one pitch per note (dragged points)
    int fitPitch(int pitch, int tick) const;             // nearest note of the scale; on a strong beat, of the chord
    void togglePhraseLock(int);
    bool anyPhraseLocked() const;
    void setHumanize(int level);                         // HUMANIZAR: live, the notes on screen stay on the grid
    void randomize();                                    // ALEATÓRIO: style, vibe, sound and knob levels drawn, then GERAR

    // ---- LINK (Chord Code -> Melody Code)
    int linkChannel() const { return channel.load(); }
    void setLinkChannel(int);
    enum class LinkStatus { off, waiting, live, stale };
    LinkStatus linkStatus() const;
    const AudioMakersLink::LinkState& linkState() const { return link; }
    bool linkHasNews() const;                            // Chord Code changed its loop since the last GERAR
    struct LinkFollow { bool keyScale { true }, chords { true }, bars { true }, style { false }; } follow;
    bool linkDrives() const { return channel.load() > 0 && linkStatus() != LinkStatus::off && haveLink; }   // GERAR uses Chord Code's loop
    LinkStatus linkStatusFor(int channel) const;
    void pollLink() { timerCallback(); }                 // read the LINK file now (tests)
    juce::String linkSummary(int channel) const;         // "Chord Code · Cm9 · 92 BPM" or "sem sinal"

    // ---- FX page and mixer
    std::array<FxSettings, 4> fx {};                    // 0 melody, 1 bass, 2 chords, 3 everything (TUDO)
    std::atomic<float> masterDb { 0.0f };
    std::array<bool, 3> mute {}, solo {};               // melody, bass, chords
    std::atomic<bool> bassToBassCode { false };          // the bass only goes out as MIDI (channel 2), for Bass Code
    void fxChanged();                                    // after editing fx: hands it to the audio thread
    float outputPeak(int ch) const { return synth.peak(ch); }
    float gainReductionDb(int target) const { return synth.gainReductionDb(target); }

    void setPlaying(bool);
    std::atomic<bool> loop { true };                     // off: the preview stops at the end of the loop
    void seek(double ticks);
    bool isPlaying() const { return playing.load(); }
    double playheadTicks() const { return playhead.load(); }
    void audition(int pitch) { pendingAudition.store(pitch); }

    bool hostIsPlaying() const { return hostPlaying.load(); }

    int bpm { 120 };
    std::atomic<bool> syncToHost { true };   // follow the DAW transport and tempo
    std::atomic<bool> midiOut { true };      // also send the notes out as MIDI (melody ch 1, bass ch 2)
    int kit { 0 };                           // the sound set (Sets.h) that plays the preview
    std::atomic<bool> dragAllLayers { false };  // ARRASTAR: melody only, or melody + chords + bass
    // Renders one loop of the pattern with the current kit and vibe to a 24-bit WAV (seamless: the tail wraps to the start).
    // onlyLayer >= 0 renders just that layer (0 melody, 1 bass, 2 chords): stems for tests and demos
    bool renderWav(const juce::File&, bool allLayers, int onlyLayer = -1);
    mc::Pattern exportPattern() const { return playable(shown); }   // what MIDI / WAV export: humanized
    // BASS and MELODY are the preview mix levels of the two layers (low line, main line). They never change notes:
    // the composition is controlled by Role / Feel / Density / Range, so these stay a balance control.
    float bassLevel { 0.7f }, melodyLevel { 0.8f }, chordLevel { 0.8f };

private:
    void publish(mc::Pattern, bool addHistory = true, bool restart = true);
    void timerCallback() override;
    mc::Pattern withLocks(mc::Pattern) const;            // locked phrases keep their notes
    mc::Pattern fromLink(const mc::Settings&);     // chords, bass and context from Chord Code
    void replacePhrase(int, std::vector<mc::Note>);
    mc::Pattern playable(const mc::Pattern&) const;      // humanized copy for playing and exporting
    std::array<Phrase, 8> phrases {};
    void resetPhrases();
    AudioMakersLink::LinkState link;
    bool haveLink {};
    std::atomic<int> channel { 0 };
    juce::int64 lastLinkUpdated {};
    std::array<FxSettings, 4> audioFx {};
    juce::SpinLock fxLock;
    std::atomic<bool> fxDirty { true };
    std::atomic<double> seekTo { -1.0 };

    mc::Engine engine;
    mc::Settings current;
    mc::Pattern shown;                      // message thread copy
    mc::Pattern audioPattern;               // audio thread copy
    std::vector<mc::Note> audioHeldChords;  // its chords held, for sets with sustained chord sounds
    std::vector<mc::Note> audioRootChords;  // only its chord roots, for sets with stabs tuned to a chord
    std::array<int, 3> audioCenters {};     // median pitch of melody, bass, chords
    juce::SpinLock patternLock;
    std::atomic<bool> resetPosition { false };
    std::vector<mc::Pattern> history;
    bool edited {};                         // notes changed by hand since the last generation

    Synth synth;
    struct BlockEvent { int offset; mc::Note note; bool sub; int layer; };   // layer: 0 melody, 1 bass, 2 chords
    std::vector<BlockEvent> events;
    double sr { 44100.0 };
    std::atomic<bool> playing { false };
    std::atomic<double> playhead { -1.0 };
    double position {};
    std::atomic<int> pendingAudition { -1 };
    std::atomic<bool> hostPlaying { false };
    std::atomic<int> soundVibe { (int) mc::Vibe::standard };
    bool wasRunning {};
    struct Off { int pitch, channel; double samplesLeft; };
    std::vector<Off> midiOffs;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MelodyCodeProcessor)
};
