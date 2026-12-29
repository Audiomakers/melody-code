#pragma once

#include <juce_core/juce_core.h>
#include <vector>

// AUDIO MAKERS LINK: how Chord Code hands its loop to Melody Code (and other Audio Makers plugins).
//
// Chord Code writes the loop it has now (key, scale, chords with their time in the loop, BPM) to a small JSON
// file per channel; a plugin that listens on the same channel reads it when it changes. A file works in every
// DAW and also when the DAW runs each plugin in its own process (FL Studio bridging, Bitwig sandboxing), where
// shared memory would not. Format and rules: docs/audio-makers-link.md. Keep this header free of plugin code:
// Melody Code copies it as is.
namespace AudioMakersLink {

constexpr int formatVersion = 1;
constexpr int channelCount = 4;

struct LinkChord {
    double start {}, length {};     // beats from the loop start (4 per bar)
    juce::String name;              // as shown, e.g. "Fm7"
    int root {};                    // pitch class 0..11 (C = 0)
    std::vector<int> notes;         // MIDI notes as Chord Code plays them, low to high
    int bass {};                    // lowest note
    juce::String degree;            // roman numeral, e.g. "iv"
    juce::String function;          // "tonic", "subdominant" or "dominant"
};

struct LinkNote {
    double start {}, length {};     // beats from the loop start
    int note {}, velocity {};       // MIDI
};

struct LinkState {
    int version { formatVersion };
    juce::String source, sourceVersion, instance;
    juce::int64 updated {};         // ms since 1970, refreshed at least every few seconds while the sender is open
    juce::int64 serial {};          // grows with every change of the loop
    int key {};                     // 0..11
    juce::String keyName, scale, scaleName;
    std::vector<int> scaleNotes;    // pitch classes of the scale, from the key
    double bpm { 120.0 };
    int bars { 4 }, beatsPerBar { 4 };
    double loopBeats { 16.0 };
    juce::String style, mood;
    std::vector<LinkChord> chords;
    std::vector<LinkNote> bassLine;    // the bass as Chord Code plays it (groove applied), for Bass Code
};

// %APPDATA%\Audio Makers\Link (Windows), ~/Library/Application Support/Audio Makers/Link (macOS)
juce::File folder();
juce::File channelFile(int channel);     // channel 1..4
juce::String toJson(const LinkState&);
bool fromJson(const juce::String&, LinkState&);
// Writes next to the file and moves it over, so a reader never sees half a file.
bool write(int channel, const LinkState&);
bool read(int channel, LinkState&);
// A channel whose sender has not refreshed it for this long is shown as "sem sinal".
constexpr juce::int64 staleAfterMs = 15000;

}
