#pragma once
#include "Music.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <deque>
#include <random>
#include <vector>

// Melody Code engine: a chord progression (Chord Code's HarmonyEngine) drives a low bass line and a melody.
// Both are played by the same instrument; the bass is just the low notes.
namespace mc {
constexpr int ppq = 960;
constexpr int step = ppq / 4;          // one 16th note in ticks
constexpr int stepsPerBar = 16;
constexpr int barTicks = stepsPerBar * step;
constexpr int maxBars = 8;
constexpr int autoKey = -1, autoScale = -1;   // "PADRÃO": the engine picks

// "automatic" lets the engine pick the style; the choice is stored in the Pattern.
// Each style has its own composition engine (Genres.h).
// New styles go at the end: the style is saved as its number.
enum class Style { automatic, funkBR, pop, trap, rnb, reggaeton, house, afrobeats, orchestral, drill, mpb, lofi,
                   deepHouse, techHouse, melodicTechno, trance, futureBass, ukGarage, count };
// The vibe is the sound's aesthetic (effects); it never changes the notes.
enum class Vibe { clean, dreamy, dark, tape, space, standard, count };   // standard (PADRÃO) last: saved ids stay
enum class Feel { straight, swing, triplet, count };
enum class Role { lead, hook, counter, count };
enum class Density { low, mid, high, count };
enum class Range { low, mid, high, count };

struct Note {
    int start {};      // ticks from pattern start
    int length {};     // ticks
    int pitch {};      // MIDI note
    int velocity { 100 };
};

struct Settings {
    int key { autoKey };            // 0..11 or autoKey
    int scale { autoScale };        // ccp::ScaleType index or autoScale
    Style style { Style::automatic };
    Vibe vibe { Vibe::standard };
    Feel feel { Feel::straight };
    Role role { Role::lead };
    Density density { Density::mid };
    Range range { Range::mid };
    int bars { 4 };
    // Melody Code 2.0 knobs, five fixed levels each (-1 = not set: the three-step Density / Range above decide).
    int densityLevel { -1 };    // VAZIA, LEVE, MÉDIA, CHEIA, MÁXIMA
    int registerLevel { -1 };   // GRAVE, MÉDIO-GRAVE, MÉDIO, AGUDO, ALTO
    int leapLevel { -1 };       // LISO, PEQUENOS, NORMAL, GRANDES, PULOS (interval sizes)
    int repeatLevel { -1 };     // SEMPRE NOVA, POUCA, NORMAL, GANCHO, MANTRA (how much the motif comes back)
    int humanize { 0 };         // OFF, LEVE, MÉDIO, SOLTO, AO VIVO: applied when playing and exporting, never to the notes on screen
};

struct Pattern {
    Settings settings;
    Style style { Style::pop };                         // automatic = the neutral PADRÃO engine
    int key { 9 };                                      // resolved
    ccp::ScaleType scale { ccp::ScaleType::naturalMinor };   // resolved
    ccp::Progression progression;      // one chord per bar (a held chord repeats in the next bar)
    // Harmonic rhythm: where each bar's chord really starts, in 16ths from its bar line.
    // Negative = arrives early (anticipation), positive = the previous chord rings longer.
    std::array<int, maxBars> chordShift {};
    std::vector<Note> bass, melody;
    std::vector<Note> chords;          // the progression played in the genre's comping rhythm, under the melody
    uint32_t seed {};                  // composition seed: same context + seed = same melody
    // LINK: chords that came from Chord Code, at their own times (several per bar are fine). When set, chordAt
    // follows them, so the melody's strong notes land on the chord that really sounds there.
    struct LinkedChord { int start {}, length {}; ccp::Chord chord; };
    std::vector<LinkedChord> linked;
    int64_t linkSerial { -1 };         // the LINK serial these chords came from (-1 = Melody's own chords)
    int bars() const { return progression.chordCount; }
    int lengthTicks() const { return bars() * barTicks; }
    int chordIndexAt(int tick) const {
        const int n = bars();
        if (n <= 0) return 0;
        int b = std::clamp(tick / barTicks, 0, n - 1);
        if (b + 1 < n && tick >= (b + 1) * barTicks + chordShift[(size_t) (b + 1)] * step) return b + 1;
        if (b > 0 && tick < b * barTicks + chordShift[(size_t) b] * step) return b - 1;
        return b;
    }
    const ccp::Chord& chordAt(int tick) const {
        if (!linked.empty()) {
            for (const auto& c : linked) if (tick >= c.start && tick < c.start + c.length) return c.chord;
            return tick < linked.front().start ? linked.front().chord : linked.back().chord;
        }
        return progression.chords[(size_t) chordIndexAt(tick)];
    }
};

ccp::GenerationSettings harmonySettings(Style resolvedStyle, int key, ccp::ScaleType);

class Engine {
public:
    explicit Engine(uint32_t seed = std::random_device {}());

    // New key/scale (when PADRÃO), chords, bass and melody.
    Pattern generate(const Settings&);
    // Keeps chords and bass, writes a new melody (settings may change role / density / range / feel).
    Pattern newMelody(const Pattern&, const Settings&);
    // A relative of the current melody: its top line is varied, then re-layered.
    Pattern variation(const Pattern&);
    // The melody's top voice (highest note per onset), without the added layer notes.
    static std::vector<Note> topLine(const std::vector<Note>&);

    static std::vector<int> chordPitchClasses(const ccp::Chord&);
    static int bassRoot(const ccp::Chord&);

private:
    Style resolveStyle(Style);
    std::vector<Note> bassFor(const Pattern&);
    void shapeHarmony(Pattern&);
    std::vector<Note> melodyFor(Pattern&);
    void buildProgression(Pattern&);
    void fitChords(Pattern&);
    std::vector<Note> compFor(const Pattern&);
    std::vector<Note> layered(const Pattern&, std::vector<Note> line, uint32_t seed) const;
    uint64_t signature(const std::vector<Note>&) const;
    std::mt19937 rng;
    ccp::ProgressionGenerator harmony;
    std::deque<uint64_t> recent;
};

// Humanized copy of a line (HUMANIZAR): small timing and velocity changes, the same for the same seed.
std::vector<Note> humanized(const std::vector<Note>&, int level, uint32_t seed);

std::vector<uint8_t> midiBytes(const std::vector<Note>&, int bpm, int channel, int lengthTicks = 0);
const char* styleName(Style);
const char* vibeName(Vibe);
const char* feelName(Feel);
}
