#include "Sets.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <BinaryData.h>
#include <cmath>
#include <cstring>
#include <algorithm>

namespace {
constexpr double twoPi = 6.283185307179586;
constexpr float pi = 3.14159265f;

enum class Osc { none, sine, tri, saw, square, supersaw, fm, additive, pluck, piano, pulse };
enum class Filter { none, lp12, lp24, bp, hp };
struct Partial { float ratio, level, decay; };   // decay: seconds to -60 dB, 0 = holds

// The sampled piano: one zone per recorded note (every minor third, two velocity layers), decoded once and
// shared by every instance.
struct PianoZone { int layer, root; const char* resource; std::vector<float> l, r; };
std::vector<PianoZone>& pianoZones() {
    static std::vector<PianoZone> zones = [] {
        std::vector<PianoZone> z {
#include "PianoTable.inc"
        };
        juce::OggVorbisAudioFormat ogg;
        for (auto& zone : z) {
            int size = 0;
            const char* data = BinaryData::getNamedResource(zone.resource, size);
            if (data == nullptr) continue;
            std::unique_ptr<juce::AudioFormatReader> reader(ogg.createReaderFor(new juce::MemoryInputStream(data, (size_t) size, false), true));
            if (reader == nullptr) continue;
            juce::AudioBuffer<float> buf((int) reader->numChannels, (int) reader->lengthInSamples);
            reader->read(&buf, 0, buf.getNumSamples(), 0, true, true);
            zone.l.assign(buf.getReadPointer(0), buf.getReadPointer(0) + buf.getNumSamples());
            const int rc = buf.getNumChannels() > 1 ? 1 : 0;
            zone.r.assign(buf.getReadPointer(rc), buf.getReadPointer(rc) + buf.getNumSamples());
        }
        return z;
    }();
    return zones;
}
constexpr double pianoRate = 44100.0;
}

/* One patch = one playable instrument. Fields left out keep their defaults.
   center / lo / hi   where a line should sit (the whole line moves by octaves toward center), and the range
                      single notes fold into
   osc1 / osc2        sources; unison + detune (cents, spread across the unison voices) thicken saw, square
                      and supersaw; osc2 has its own interval and detune; sub = sine an octave down
   noise              a burst (or breath, with a long noiseDecay) through the filter
   fm                 phase modulation: carrier sine with two modulators (ratio r1 / r2, index i1 / i2) whose
                      depth decays to iSus over iDecay seconds, harder with velocity
   additive           a table of partials (ratio, level, own decay): organs, music box, bells
   pluck              a plucked string (Karplus-Strong), ksBright = pick brightness, ksDecay = ring time
   filter             cutoff (Hz at C4), keyTrack (1 = follows the note), fEnv octaves above cutoff that fall
                      to fSus over fDecay, velCut octaves for a hard hit
   envelope           attack, decay (to -60 dB toward sustain), sustain level, release (to -60 dB)
   pitchEnv           semitones that fall to 0 over pitchDecay (808 thump, chip blip)
   glideMs / mono     a held bass or acid line slides into the next note instead of retriggering */
struct Sets::Patch {
    const char* name;
    int center, lo, hi;
    Osc osc1 = Osc::saw; float level1 = 1.0f;
    Osc osc2 = Osc::none; float semi2 = 0.0f, detune2 = 0.0f, level2 = 0.0f;
    int unison = 1; float detune = 0.0f;
    float sub = 0.0f;
    float noise = 0.0f, noiseDecay = 0.03f, noiseTone = 6000.0f;
    float r1 = 1.0f, i1 = 0.0f, r2 = 0.0f, i2 = 0.0f, iDecay = 0.5f, iSus = 0.0f;
    const Partial* partials = nullptr; int partialCount = 0;
    float ksBright = 0.5f, ksDecay = 1.5f;
    Filter filter = Filter::none; float cutoff = 18000.0f, res = 0.1f, fEnv = 0.0f, fDecay = 0.2f, fSus = 0.0f, keyTrack = 0.6f, velCut = 0.5f;
    float attack = 0.002f, decay = 1.0f, sustain = 1.0f, release = 0.1f;
    float pitchEnv = 0.0f, pitchDecay = 0.03f;
    float drive = 0.0f;
    float glideMs = 0.0f; bool mono = false;
    float vibrato = 0.0f, vibRate = 5.0f, vibDelay = 0.3f;
    float tremolo = 0.0f, tremRate = 4.5f;
    float width = 0.3f;
    float level = 1.0f;
    // chip sounds (same as Chord Code): pulse = square with its own duty (0.5 square, 0.25 and 0.125 the thin
    // NES / Game Boy waves); bits quantizes the voice (4 = 16 steps); holdHz holds each sample (an old console's
    // low rate); arpRate cycles the notes of a chord one at a time (steps per second)
    float duty = 0.5f;
    int bits = 0; float holdHz = 0.0f;
    float arpRate = 0.0f;
    // talk box: the voice goes through three vowel formants (a mouth), talk = how much, talkRate = how fast the
    // mouth moves (vowels per second, 0 = one "uó" per note), talkVowel = where it opens (0 u .. 1 a .. 2 o)
    float talk = 0.0f, talkRate = 0.0f, talkOpen = 1.0f;
};

namespace {
using P = Sets::Patch;
// partial tables (ratio, level, decay)
const Partial musicBox[] { { 1.0f, 1.0f, 2.2f }, { 3.0f, 0.22f, 0.7f }, { 5.4f, 0.16f, 0.35f }, { 8.9f, 0.07f, 0.15f }, { 2.0f, 0.12f, 1.0f } };
const Partial drawbars[] { { 1.0f, 0.8f, 0 }, { 2.0f, 0.65f, 0 }, { 3.0f, 0.45f, 0 }, { 4.0f, 0.4f, 0 }, { 6.0f, 0.22f, 0 },
                           { 8.0f, 0.18f, 0 }, { 0.5f, 0.35f, 0 }, { 3.0f, 0.6f, 0.18f } };   // last: percussion click
const Partial marimbaBar[] { { 1.0f, 1.0f, 0.9f }, { 3.93f, 0.35f, 0.12f }, { 9.2f, 0.08f, 0.04f } };

const Partial kalimbaTines[] { { 1.0f, 1.0f, 1.4f }, { 5.9f, 0.18f, 0.12f }, { 3.0f, 0.06f, 0.3f } };
const Partial vibesBar[] { { 1.0f, 1.0f, 2.5f }, { 4.0f, 0.25f, 0.6f }, { 10.0f, 0.05f, 0.15f } };
const Partial celestaBar[] { { 1.0f, 1.0f, 1.6f }, { 2.0f, 0.3f, 0.8f }, { 4.0f, 0.2f, 0.4f }, { 7.0f, 0.06f, 0.15f } };
const Partial churchStops[] { { 1.0f, 0.8f, 0 }, { 2.0f, 0.7f, 0 }, { 3.0f, 0.35f, 0 }, { 4.0f, 0.5f, 0 }, { 0.5f, 0.6f, 0 }, { 6.0f, 0.2f, 0 }, { 8.0f, 0.25f, 0 } };
const Partial m1Organ[] { { 1.0f, 0.9f, 0.5f }, { 2.0f, 0.6f, 0.35f }, { 3.0f, 0.5f, 0.25f }, { 4.0f, 0.35f, 0.2f }, { 6.0f, 0.2f, 0.1f }, { 0.5f, 0.3f, 0.5f } };

// ------------------------------------------------------------------ the patches
const P patches[] {
    // melody
    { .name = "flute_soft", .center = 74, .lo = 60, .hi = 88, .osc1 = Osc::tri, .osc2 = Osc::sine, .semi2 = 12.0f, .level2 = 0.12f, .noise = 0.05f, .noiseDecay = 4.0f, .noiseTone = 3500.0f, .filter = Filter::lp12, .cutoff = 2600.0f, .keyTrack = 1.0f, .attack = 0.035f, .decay = 0.6f, .sustain = 0.9f, .release = 0.14f, .vibrato = 14.0f, .vibRate = 5.2f, .vibDelay = 0.25f, .width = 0.1f, .level = 1.0f },
    { .name = "music_box", .center = 79, .lo = 67, .hi = 96, .osc1 = Osc::additive, .noise = 0.08f, .noiseDecay = 0.004f, .noiseTone = 9000.0f, .partials = musicBox, .partialCount = 5, .attack = 0.001f, .decay = 4.0f, .sustain = 0.0f, .release = 0.6f, .width = 0.15f, .level = 0.9f },
    { .name = "bleep", .center = 74, .lo = 60, .hi = 90, .osc1 = Osc::square, .filter = Filter::lp12, .cutoff = 3800.0f, .keyTrack = 0.5f, .attack = 0.001f, .decay = 0.45f, .sustain = 0.25f, .release = 0.07f, .pitchEnv = 12.0f, .pitchDecay = 0.008f, .width = 0.1f, .level = 0.55f },
    { .name = "marimba", .center = 74, .lo = 58, .hi = 92, .osc1 = Osc::additive, .noise = 0.12f, .noiseDecay = 0.003f, .noiseTone = 2500.0f, .partials = marimbaBar, .partialCount = 3, .attack = 0.001f, .decay = 1.2f, .sustain = 0.0f, .release = 0.08f, .width = 0.1f, .level = 1.0f },
    { .name = "saw_lead", .center = 72, .lo = 58, .hi = 86, .osc1 = Osc::supersaw, .unison = 7, .detune = 22.0f, .filter = Filter::lp12, .cutoff = 3200.0f, .fEnv = 1.4f, .fDecay = 0.3f, .fSus = 0.5f, .attack = 0.005f, .decay = 0.8f, .sustain = 0.85f, .release = 0.22f, .vibrato = 8.0f, .vibDelay = 0.35f, .width = 0.9f, .level = 0.6f },
    { .name = "dark_lead", .center = 67, .lo = 55, .hi = 82, .osc1 = Osc::saw, .osc2 = Osc::square, .semi2 = -12.0f, .detune2 = 5.0f, .level2 = 0.4f, .filter = Filter::lp24, .cutoff = 900.0f, .res = 0.45f, .fEnv = 2.6f, .fDecay = 0.24f, .fSus = 0.2f, .attack = 0.002f, .decay = 0.45f, .sustain = 0.45f, .release = 0.18f, .width = 0.4f, .level = 0.75f },
    { .name = "synth_brass", .center = 67, .lo = 53, .hi = 80, .osc1 = Osc::supersaw, .unison = 3, .detune = 9.0f, .filter = Filter::lp12, .cutoff = 700.0f, .fEnv = 2.4f, .fDecay = 0.35f, .fSus = 0.45f, .velCut = 0.8f, .attack = 0.03f, .decay = 0.8f, .sustain = 0.85f, .release = 0.16f, .vibrato = 6.0f, .vibDelay = 0.4f, .width = 0.5f, .level = 0.75f },
    { .name = "piano", .center = 72, .lo = 55, .hi = 92, .osc1 = Osc::piano, .attack = 0.001f, .decay = 1.0f, .sustain = 1.0f, .release = 0.35f, .width = 0.5f, .level = 1.0f },
    { .name = "rhodes_lead", .center = 72, .lo = 58, .hi = 88, .osc1 = Osc::fm, .osc2 = Osc::sine, .semi2 = 0.0f, .detune2 = 3.0f, .level2 = 0.3f, .r1 = 1.0f, .i1 = 1.1f, .r2 = 14.0f, .i2 = 0.3f, .iDecay = 0.7f, .iSus = 0.1f, .attack = 0.002f, .decay = 3.0f, .sustain = 0.0f, .release = 0.35f, .tremolo = 0.35f, .tremRate = 4.8f, .width = 0.4f, .level = 1.0f },
    { .name = "fm_ep_lead", .center = 74, .lo = 60, .hi = 90, .osc1 = Osc::fm, .r1 = 1.0f, .i1 = 1.6f, .r2 = 14.0f, .i2 = 0.5f, .iDecay = 0.5f, .iSus = 0.15f, .attack = 0.002f, .decay = 2.2f, .sustain = 0.0f, .release = 0.3f, .tremolo = 0.15f, .width = 0.3f, .level = 1.0f },
    // chords
    { .name = "fm_ep", .center = 60, .lo = 46, .hi = 76, .osc1 = Osc::fm, .r1 = 1.0f, .i1 = 1.6f, .r2 = 14.0f, .i2 = 0.5f, .iDecay = 0.5f, .iSus = 0.15f, .attack = 0.002f, .decay = 2.6f, .sustain = 0.0f, .release = 0.3f, .tremolo = 0.15f, .width = 0.3f, .level = 1.0f },
    { .name = "piano_chords", .center = 60, .lo = 46, .hi = 76, .osc1 = Osc::piano, .attack = 0.001f, .decay = 1.0f, .sustain = 1.0f, .release = 0.4f, .width = 0.6f, .level = 1.0f },
    { .name = "rhodes", .center = 60, .lo = 46, .hi = 76, .osc1 = Osc::fm, .osc2 = Osc::sine, .semi2 = 0.0f, .detune2 = 3.0f, .level2 = 0.3f, .r1 = 1.0f, .i1 = 1.1f, .r2 = 14.0f, .i2 = 0.3f, .iDecay = 0.7f, .iSus = 0.1f, .attack = 0.002f, .decay = 3.0f, .sustain = 0.0f, .release = 0.35f, .tremolo = 0.35f, .tremRate = 4.8f, .width = 0.4f, .level = 1.0f },
    { .name = "soft_pluck", .center = 62, .lo = 48, .hi = 78, .osc1 = Osc::pluck, .ksBright = 0.35f, .ksDecay = 1.8f, .filter = Filter::lp12, .cutoff = 2600.0f, .keyTrack = 0.5f, .velCut = 0.0f, .attack = 0.001f, .decay = 6.0f, .sustain = 1.0f, .release = 0.18f, .width = 0.3f, .level = 1.1f },
    { .name = "warm_pad", .center = 58, .lo = 46, .hi = 74, .osc1 = Osc::supersaw, .unison = 5, .detune = 14.0f, .filter = Filter::lp12, .cutoff = 1500.0f, .res = 0.15f, .keyTrack = 0.3f, .velCut = 0.0f, .attack = 0.35f, .decay = 1.0f, .sustain = 0.85f, .release = 0.8f, .width = 0.9f, .level = 0.7f },
    { .name = "saw_stab", .center = 62, .lo = 48, .hi = 76, .osc1 = Osc::supersaw, .unison = 3, .detune = 14.0f, .filter = Filter::lp24, .cutoff = 850.0f, .res = 0.2f, .fEnv = 2.6f, .fDecay = 0.12f, .fSus = 0.05f, .attack = 0.001f, .decay = 0.28f, .sustain = 0.05f, .release = 0.06f, .width = 0.6f, .level = 0.9f },
    { .name = "organ", .center = 60, .lo = 48, .hi = 76, .osc1 = Osc::additive, .noise = 0.05f, .noiseDecay = 0.004f, .noiseTone = 4000.0f, .partials = drawbars, .partialCount = 8, .filter = Filter::lp12, .cutoff = 5000.0f, .keyTrack = 0.3f, .velCut = 0.0f, .attack = 0.004f, .decay = 0.6f, .sustain = 0.8f, .release = 0.07f, .width = 0.3f, .level = 0.55f },
    { .name = "dark_pad", .center = 56, .lo = 44, .hi = 70, .osc1 = Osc::square, .osc2 = Osc::saw, .semi2 = 12.0f, .detune2 = 7.0f, .level2 = 0.3f, .unison = 3, .detune = 8.0f, .filter = Filter::lp12, .cutoff = 750.0f, .res = 0.2f, .keyTrack = 0.3f, .velCut = 0.0f, .attack = 0.5f, .decay = 1.0f, .sustain = 0.9f, .release = 1.0f, .width = 0.9f, .level = 0.6f },
    { .name = "string_pad", .center = 60, .lo = 46, .hi = 76, .osc1 = Osc::supersaw, .unison = 7, .detune = 12.0f, .filter = Filter::lp12, .cutoff = 2300.0f, .keyTrack = 0.4f, .velCut = 0.0f, .attack = 0.28f, .decay = 1.0f, .sustain = 0.9f, .release = 0.6f, .vibrato = 4.0f, .vibRate = 4.6f, .vibDelay = 0.5f, .width = 1.0f, .level = 0.6f },
    { .name = "glass_pad", .center = 60, .lo = 46, .hi = 76, .osc1 = Osc::fm, .osc2 = Osc::sine, .semi2 = 0.0f, .detune2 = 8.0f, .level2 = 0.7f, .r1 = 2.0f, .i1 = 1.0f, .iDecay = 1.5f, .iSus = 0.55f, .attack = 0.4f, .decay = 1.0f, .sustain = 0.9f, .release = 1.1f, .tremolo = 0.12f, .tremRate = 0.4f, .width = 0.8f, .level = 0.75f },
    { .name = "trance_chords", .center = 62, .lo = 48, .hi = 78, .osc1 = Osc::supersaw, .unison = 7, .detune = 25.0f, .filter = Filter::lp12, .cutoff = 4200.0f, .fEnv = 1.0f, .fDecay = 0.25f, .fSus = 0.5f, .attack = 0.004f, .decay = 0.5f, .sustain = 0.6f, .release = 0.25f, .width = 1.0f, .level = 0.6f },
    // bass
    { .name = "sub_round", .center = 36, .lo = 26, .hi = 48, .osc1 = Osc::sine, .osc2 = Osc::sine, .semi2 = 12.0f, .level2 = 0.18f, .attack = 0.004f, .decay = 1.0f, .sustain = 1.0f, .release = 0.05f, .drive = 0.15f, .mono = true, .width = 0.0f, .level = 1.0f },
    { .name = "sub_warm", .center = 38, .lo = 26, .hi = 50, .osc1 = Osc::sine, .osc2 = Osc::tri, .semi2 = 12.0f, .level2 = 0.3f, .attack = 0.004f, .decay = 0.9f, .sustain = 0.6f, .release = 0.06f, .drive = 0.3f, .mono = true, .width = 0.0f, .level = 1.0f },
    { .name = "bass808", .center = 33, .lo = 24, .hi = 45, .osc1 = Osc::sine, .osc2 = Osc::sine, .semi2 = 12.0f, .level2 = 0.08f, .attack = 0.001f, .decay = 2.2f, .sustain = 0.0f, .release = 0.08f, .pitchEnv = 7.0f, .pitchDecay = 0.025f, .drive = 0.35f, .glideMs = 70.0f, .mono = true, .width = 0.0f, .level = 1.0f },
    { .name = "bass808_heavy", .center = 33, .lo = 24, .hi = 45, .osc1 = Osc::sine, .osc2 = Osc::tri, .semi2 = 12.0f, .level2 = 0.12f, .attack = 0.001f, .decay = 2.4f, .sustain = 0.0f, .release = 0.08f, .pitchEnv = 10.0f, .pitchDecay = 0.03f, .drive = 0.85f, .glideMs = 80.0f, .mono = true, .width = 0.0f, .level = 0.85f },
    { .name = "deep_bass", .center = 36, .lo = 26, .hi = 48, .osc1 = Osc::sine, .osc2 = Osc::saw, .level2 = 0.35f, .filter = Filter::lp12, .cutoff = 260.0f, .fEnv = 1.3f, .fDecay = 0.08f, .keyTrack = 0.8f, .velCut = 0.0f, .attack = 0.003f, .decay = 0.4f, .sustain = 0.55f, .release = 0.06f, .drive = 0.2f, .mono = true, .width = 0.0f, .level = 1.0f },
    { .name = "reese", .center = 36, .lo = 28, .hi = 48, .osc1 = Osc::supersaw, .unison = 3, .detune = 18.0f, .sub = 0.7f, .filter = Filter::lp24, .cutoff = 260.0f, .res = 0.2f, .fEnv = 0.6f, .fDecay = 0.3f, .fSus = 0.4f, .keyTrack = 0.5f, .velCut = 0.0f, .attack = 0.004f, .decay = 1.0f, .sustain = 1.0f, .release = 0.06f, .drive = 0.3f, .glideMs = 40.0f, .mono = true, .width = 0.0f, .level = 0.8f },
    { .name = "pluck_bass", .center = 36, .lo = 28, .hi = 48, .osc1 = Osc::square, .sub = 0.6f, .filter = Filter::lp24, .cutoff = 240.0f, .res = 0.2f, .fEnv = 2.4f, .fDecay = 0.1f, .fSus = 0.1f, .keyTrack = 0.6f, .attack = 0.002f, .decay = 0.35f, .sustain = 0.3f, .release = 0.05f, .drive = 0.2f, .mono = true, .width = 0.0f, .level = 0.9f },
    // ---- audition: more melody sounds
    { .name = "bell_glass", .center = 76, .lo = 62, .hi = 92, .osc1 = Osc::fm, .r1 = 3.5f, .i1 = 2.4f, .r2 = 1.0f, .i2 = 0.6f, .iDecay = 1.2f, .iSus = 0.1f, .attack = 0.001f, .decay = 3.2f, .sustain = 0.0f, .release = 0.9f, .width = 0.2f, .level = 0.9f },
    { .name = "kalimba", .center = 74, .lo = 60, .hi = 90, .osc1 = Osc::additive, .noise = 0.1f, .noiseDecay = 0.003f, .noiseTone = 3000.0f, .partials = kalimbaTines, .partialCount = 3, .attack = 0.001f, .decay = 2.0f, .sustain = 0.0f, .release = 0.25f, .width = 0.2f, .level = 1.0f },
    { .name = "vibraphone", .center = 72, .lo = 58, .hi = 89, .osc1 = Osc::additive, .partials = vibesBar, .partialCount = 3, .attack = 0.001f, .decay = 3.0f, .sustain = 0.0f, .release = 0.5f, .tremolo = 0.35f, .tremRate = 5.5f, .width = 0.4f, .level = 1.0f },
    { .name = "celesta", .center = 79, .lo = 65, .hi = 96, .osc1 = Osc::additive, .noise = 0.05f, .noiseDecay = 0.002f, .noiseTone = 8000.0f, .partials = celestaBar, .partialCount = 4, .attack = 0.001f, .decay = 2.0f, .sustain = 0.0f, .release = 0.4f, .width = 0.2f, .level = 0.9f },
    { .name = "trap_bell", .center = 76, .lo = 62, .hi = 92, .osc1 = Osc::fm, .osc2 = Osc::sine, .semi2 = 12.0f, .level2 = 0.2f, .r1 = 2.0f, .i1 = 1.8f, .r2 = 5.0f, .i2 = 0.4f, .iDecay = 0.25f, .iSus = 0.05f, .attack = 0.001f, .decay = 1.1f, .sustain = 0.0f, .release = 0.3f, .width = 0.3f, .level = 0.9f },
    { .name = "acid", .center = 60, .lo = 48, .hi = 72, .osc1 = Osc::saw, .filter = Filter::lp24, .cutoff = 280.0f, .res = 0.8f, .fEnv = 4.2f, .fDecay = 0.17f, .fSus = 0.05f, .keyTrack = 0.4f, .velCut = 1.2f, .attack = 0.002f, .decay = 0.5f, .sustain = 0.85f, .release = 0.05f, .drive = 0.5f, .glideMs = 55.0f, .mono = true, .width = 0.0f, .level = 0.75f },
    { .name = "square_lead", .center = 72, .lo = 58, .hi = 88, .osc1 = Osc::square, .filter = Filter::lp12, .cutoff = 5000.0f, .attack = 0.002f, .decay = 0.5f, .sustain = 0.8f, .release = 0.08f, .vibrato = 10.0f, .vibDelay = 0.3f, .width = 0.0f, .level = 0.5f },
    { .name = "whistle", .center = 79, .lo = 67, .hi = 93, .osc1 = Osc::sine, .noise = 0.04f, .noiseDecay = 5.0f, .noiseTone = 5000.0f, .attack = 0.03f, .decay = 0.5f, .sustain = 0.9f, .release = 0.1f, .glideMs = 40.0f, .mono = true, .vibrato = 20.0f, .vibRate = 5.8f, .vibDelay = 0.15f, .width = 0.0f, .level = 0.9f },
    { .name = "pan_flute", .center = 74, .lo = 60, .hi = 88, .osc1 = Osc::tri, .noise = 0.18f, .noiseDecay = 0.08f, .noiseTone = 2500.0f, .filter = Filter::lp12, .cutoff = 2200.0f, .keyTrack = 1.0f, .velCut = 0.0f, .attack = 0.02f, .decay = 0.6f, .sustain = 0.8f, .release = 0.18f, .vibrato = 8.0f, .vibDelay = 0.35f, .width = 0.1f, .level = 1.0f },
    { .name = "ocarina", .center = 74, .lo = 60, .hi = 88, .osc1 = Osc::sine, .osc2 = Osc::tri, .level2 = 0.15f, .noise = 0.03f, .noiseDecay = 4.0f, .noiseTone = 2000.0f, .attack = 0.04f, .decay = 0.6f, .sustain = 0.9f, .release = 0.12f, .vibrato = 12.0f, .vibRate = 5.0f, .vibDelay = 0.3f, .width = 0.0f, .level = 0.9f },
    { .name = "vocal_ah", .center = 69, .lo = 57, .hi = 81, .osc1 = Osc::supersaw, .unison = 3, .detune = 8.0f, .filter = Filter::bp, .cutoff = 850.0f, .res = 0.55f, .keyTrack = 0.2f, .velCut = 0.0f, .attack = 0.06f, .decay = 0.6f, .sustain = 0.85f, .release = 0.2f, .vibrato = 14.0f, .vibRate = 5.2f, .vibDelay = 0.2f, .width = 0.5f, .level = 1.4f },
    { .name = "fb_lead", .center = 74, .lo = 60, .hi = 88, .osc1 = Osc::supersaw, .unison = 5, .detune = 18.0f, .filter = Filter::lp12, .cutoff = 4500.0f, .attack = 0.004f, .decay = 0.6f, .sustain = 0.8f, .release = 0.15f, .glideMs = 35.0f, .mono = true, .width = 0.9f, .level = 0.6f },
    { .name = "sine_lead", .center = 74, .lo = 60, .hi = 90, .osc1 = Osc::sine, .osc2 = Osc::sine, .semi2 = 12.0f, .level2 = 0.12f, .attack = 0.005f, .decay = 0.6f, .sustain = 0.85f, .release = 0.12f, .drive = 0.15f, .glideMs = 45.0f, .mono = true, .vibrato = 18.0f, .vibRate = 6.0f, .vibDelay = 0.2f, .width = 0.0f, .level = 0.9f },
    { .name = "steel_drum", .center = 72, .lo = 58, .hi = 88, .osc1 = Osc::fm, .r1 = 2.0f, .i1 = 1.3f, .r2 = 3.0f, .i2 = 0.5f, .iDecay = 0.3f, .iSus = 0.1f, .attack = 0.001f, .decay = 1.0f, .sustain = 0.0f, .release = 0.2f, .pitchEnv = 0.6f, .pitchDecay = 0.02f, .width = 0.2f, .level = 0.9f },
    { .name = "koto", .center = 72, .lo = 58, .hi = 88, .osc1 = Osc::pluck, .ksBright = 0.8f, .ksDecay = 1.2f, .attack = 0.001f, .decay = 6.0f, .sustain = 1.0f, .release = 0.2f, .width = 0.2f, .level = 1.1f },
    { .name = "guitar_pluck", .center = 67, .lo = 52, .hi = 84, .osc1 = Osc::pluck, .ksBright = 0.5f, .ksDecay = 2.0f, .filter = Filter::lp12, .cutoff = 3500.0f, .keyTrack = 0.4f, .velCut = 0.4f, .attack = 0.001f, .decay = 6.0f, .sustain = 1.0f, .release = 0.15f, .width = 0.3f, .level = 1.1f },
    { .name = "brass_stab", .center = 67, .lo = 53, .hi = 80, .osc1 = Osc::supersaw, .unison = 3, .detune = 10.0f, .filter = Filter::lp12, .cutoff = 900.0f, .fEnv = 2.6f, .fDecay = 0.15f, .fSus = 0.2f, .velCut = 0.8f, .attack = 0.008f, .decay = 0.3f, .sustain = 0.2f, .release = 0.1f, .width = 0.5f, .level = 0.8f },
    { .name = "house_pluck", .center = 72, .lo = 58, .hi = 86, .osc1 = Osc::supersaw, .unison = 5, .detune = 15.0f, .filter = Filter::lp24, .cutoff = 700.0f, .res = 0.2f, .fEnv = 4.0f, .fDecay = 0.12f, .fSus = 0.05f, .attack = 0.002f, .decay = 0.35f, .sustain = 0.05f, .release = 0.15f, .width = 0.8f, .level = 0.9f },
    { .name = "piano_lofi", .center = 70, .lo = 55, .hi = 88, .osc1 = Osc::piano, .filter = Filter::lp12, .cutoff = 1500.0f, .keyTrack = 0.5f, .velCut = 0.0f, .attack = 0.001f, .decay = 1.0f, .sustain = 1.0f, .release = 0.3f, .vibrato = 7.0f, .vibRate = 0.9f, .vibDelay = 0.0f, .width = 0.3f, .level = 1.15f },
    { .name = "chip_arp", .center = 76, .lo = 62, .hi = 92, .osc1 = Osc::square, .attack = 0.001f, .decay = 0.25f, .sustain = 0.5f, .release = 0.03f, .pitchEnv = 12.0f, .pitchDecay = 0.015f, .width = 0.0f, .level = 0.45f },
    // ---- audition: more chord sounds
    { .name = "deep_stab", .center = 60, .lo = 48, .hi = 74, .osc1 = Osc::supersaw, .osc2 = Osc::square, .detune2 = -6.0f, .level2 = 0.35f, .unison = 2, .detune = 10.0f, .filter = Filter::lp24, .cutoff = 650.0f, .res = 0.3f, .fEnv = 2.2f, .fDecay = 0.2f, .fSus = 0.12f, .attack = 0.002f, .decay = 0.5f, .sustain = 0.12f, .release = 0.22f, .width = 0.6f, .level = 0.9f },
    { .name = "wurli", .center = 60, .lo = 46, .hi = 76, .osc1 = Osc::fm, .r1 = 1.0f, .i1 = 0.9f, .r2 = 3.0f, .i2 = 0.6f, .iDecay = 0.4f, .iSus = 0.2f, .attack = 0.002f, .decay = 2.2f, .sustain = 0.0f, .release = 0.25f, .drive = 0.25f, .tremolo = 0.25f, .tremRate = 5.5f, .width = 0.3f, .level = 1.0f },
    { .name = "clav", .center = 60, .lo = 48, .hi = 76, .osc1 = Osc::pluck, .ksBright = 1.0f, .ksDecay = 0.6f, .filter = Filter::bp, .cutoff = 1400.0f, .res = 0.3f, .keyTrack = 0.8f, .velCut = 0.6f, .attack = 0.001f, .decay = 0.6f, .sustain = 0.4f, .release = 0.05f, .width = 0.2f, .level = 1.6f },
    { .name = "church_organ", .center = 60, .lo = 46, .hi = 76, .osc1 = Osc::additive, .partials = churchStops, .partialCount = 7, .attack = 0.08f, .decay = 1.0f, .sustain = 1.0f, .release = 0.4f, .width = 0.5f, .level = 0.5f },
    { .name = "shimmer_pad", .center = 64, .lo = 50, .hi = 80, .osc1 = Osc::fm, .osc2 = Osc::sine, .semi2 = 12.0f, .detune2 = 9.0f, .level2 = 0.5f, .r1 = 3.0f, .i1 = 0.6f, .iDecay = 2.0f, .iSus = 0.4f, .attack = 0.6f, .decay = 1.0f, .sustain = 0.9f, .release = 1.4f, .tremolo = 0.15f, .tremRate = 0.3f, .width = 1.0f, .level = 0.75f },
    { .name = "wide_pad", .center = 60, .lo = 46, .hi = 76, .osc1 = Osc::supersaw, .unison = 7, .detune = 30.0f, .filter = Filter::lp12, .cutoff = 2800.0f, .velCut = 0.0f, .attack = 0.25f, .decay = 1.0f, .sustain = 0.9f, .release = 0.7f, .width = 1.0f, .level = 0.55f },
    { .name = "fb_chords", .center = 62, .lo = 48, .hi = 78, .osc1 = Osc::supersaw, .unison = 7, .detune = 22.0f, .filter = Filter::lp12, .cutoff = 3500.0f, .attack = 0.004f, .decay = 0.8f, .sustain = 0.8f, .release = 0.2f, .tremolo = 0.7f, .tremRate = 3.3f, .width = 1.0f, .level = 0.65f },
    { .name = "house_pluck_chords", .center = 62, .lo = 48, .hi = 76, .osc1 = Osc::supersaw, .unison = 5, .detune = 15.0f, .filter = Filter::lp24, .cutoff = 600.0f, .res = 0.2f, .fEnv = 3.6f, .fDecay = 0.12f, .fSus = 0.05f, .attack = 0.002f, .decay = 0.35f, .sustain = 0.05f, .release = 0.15f, .width = 0.8f, .level = 0.9f },
    { .name = "piano_lofi_chords", .center = 58, .lo = 45, .hi = 74, .osc1 = Osc::piano, .filter = Filter::lp12, .cutoff = 1300.0f, .keyTrack = 0.5f, .velCut = 0.0f, .attack = 0.001f, .decay = 1.0f, .sustain = 1.0f, .release = 0.35f, .vibrato = 7.0f, .vibRate = 0.9f, .vibDelay = 0.0f, .width = 0.4f, .level = 1.15f },
    { .name = "clean_guitar", .center = 57, .lo = 45, .hi = 72, .osc1 = Osc::pluck, .ksBright = 0.4f, .ksDecay = 2.5f, .filter = Filter::lp12, .cutoff = 3000.0f, .keyTrack = 0.4f, .velCut = 0.3f, .attack = 0.001f, .decay = 6.0f, .sustain = 1.0f, .release = 0.2f, .width = 0.5f, .level = 1.1f },
    { .name = "nylon", .center = 57, .lo = 45, .hi = 72, .osc1 = Osc::pluck, .ksBright = 0.25f, .ksDecay = 2.0f, .filter = Filter::lp12, .cutoff = 2000.0f, .keyTrack = 0.4f, .velCut = 0.3f, .attack = 0.002f, .decay = 6.0f, .sustain = 1.0f, .release = 0.25f, .width = 0.4f, .level = 1.2f },
    { .name = "choir_ooh", .center = 60, .lo = 48, .hi = 74, .osc1 = Osc::supersaw, .unison = 5, .detune = 10.0f, .filter = Filter::bp, .cutoff = 550.0f, .res = 0.5f, .keyTrack = 0.3f, .velCut = 0.0f, .attack = 0.3f, .decay = 1.0f, .sustain = 0.9f, .release = 0.6f, .vibrato = 6.0f, .vibRate = 4.5f, .vibDelay = 0.4f, .width = 0.9f, .level = 1.4f },
    { .name = "juno_pad", .center = 60, .lo = 46, .hi = 76, .osc1 = Osc::saw, .osc2 = Osc::square, .detune2 = 7.0f, .level2 = 0.5f, .unison = 2, .detune = 12.0f, .filter = Filter::lp12, .cutoff = 1300.0f, .res = 0.15f, .fEnv = 0.8f, .fDecay = 0.6f, .fSus = 0.3f, .velCut = 0.0f, .attack = 0.15f, .decay = 1.0f, .sustain = 0.85f, .release = 0.6f, .width = 0.9f, .level = 0.7f },
    { .name = "m1_organ", .center = 62, .lo = 48, .hi = 76, .osc1 = Osc::additive, .noise = 0.06f, .noiseDecay = 0.004f, .noiseTone = 4000.0f, .partials = m1Organ, .partialCount = 6, .attack = 0.002f, .decay = 0.6f, .sustain = 0.2f, .release = 0.1f, .width = 0.3f, .level = 0.7f },
    { .name = "pizzicato", .center = 60, .lo = 46, .hi = 76, .osc1 = Osc::pluck, .ksBright = 0.35f, .ksDecay = 0.5f, .filter = Filter::lp12, .cutoff = 2500.0f, .velCut = 0.3f, .attack = 0.001f, .decay = 0.5f, .sustain = 0.0f, .release = 0.1f, .width = 0.6f, .level = 1.3f },
    { .name = "harp", .center = 62, .lo = 48, .hi = 80, .osc1 = Osc::pluck, .ksBright = 0.45f, .ksDecay = 3.5f, .filter = Filter::lp12, .cutoff = 3200.0f, .keyTrack = 0.5f, .attack = 0.001f, .decay = 6.0f, .sustain = 1.0f, .release = 0.6f, .width = 0.6f, .level = 1.1f },
    { .name = "dark_choir", .center = 55, .lo = 43, .hi = 70, .osc1 = Osc::supersaw, .unison = 5, .detune = 12.0f, .filter = Filter::bp, .cutoff = 420.0f, .res = 0.5f, .keyTrack = 0.3f, .velCut = 0.0f, .attack = 0.5f, .decay = 1.0f, .sustain = 0.9f, .release = 0.9f, .vibrato = 5.0f, .vibRate = 4.0f, .vibDelay = 0.5f, .width = 0.9f, .level = 1.5f },
    { .name = "brass_pad", .center = 60, .lo = 46, .hi = 74, .osc1 = Osc::supersaw, .unison = 3, .detune = 9.0f, .filter = Filter::lp12, .cutoff = 800.0f, .fEnv = 1.8f, .fDecay = 0.4f, .fSus = 0.5f, .velCut = 0.6f, .attack = 0.06f, .decay = 0.8f, .sustain = 0.9f, .release = 0.3f, .vibrato = 4.0f, .vibDelay = 0.5f, .width = 0.6f, .level = 0.7f },
    { .name = "rave_stab", .center = 62, .lo = 48, .hi = 76, .osc1 = Osc::supersaw, .osc2 = Osc::saw, .semi2 = -12.0f, .level2 = 0.5f, .unison = 7, .detune = 40.0f, .filter = Filter::lp12, .cutoff = 3000.0f, .fEnv = 1.2f, .fDecay = 0.15f, .attack = 0.002f, .decay = 0.4f, .sustain = 0.15f, .release = 0.15f, .pitchEnv = -2.0f, .pitchDecay = 0.08f, .width = 1.0f, .level = 0.6f },
    // ---- audition: more bass sounds
    { .name = "rolling", .center = 36, .lo = 28, .hi = 48, .osc1 = Osc::saw, .sub = 0.8f, .filter = Filter::lp24, .cutoff = 200.0f, .res = 0.25f, .fEnv = 2.2f, .fDecay = 0.09f, .keyTrack = 0.6f, .velCut = 0.5f, .attack = 0.002f, .decay = 0.25f, .sustain = 0.2f, .release = 0.05f, .drive = 0.2f, .mono = true, .width = 0.0f, .level = 1.0f },
    { .name = "bass808_glide", .center = 33, .lo = 24, .hi = 45, .osc1 = Osc::sine, .osc2 = Osc::tri, .semi2 = 12.0f, .level2 = 0.1f, .attack = 0.001f, .decay = 2.6f, .sustain = 0.0f, .release = 0.08f, .pitchEnv = 8.0f, .pitchDecay = 0.03f, .drive = 0.5f, .glideMs = 160.0f, .mono = true, .width = 0.0f, .level = 0.95f },
    { .name = "bass808_short", .center = 33, .lo = 24, .hi = 45, .osc1 = Osc::sine, .osc2 = Osc::sine, .semi2 = 12.0f, .level2 = 0.1f, .attack = 0.001f, .decay = 0.5f, .sustain = 0.0f, .release = 0.05f, .pitchEnv = 12.0f, .pitchDecay = 0.02f, .drive = 0.4f, .mono = true, .width = 0.0f, .level = 1.0f },
    { .name = "reese_dirty", .center = 36, .lo = 28, .hi = 48, .osc1 = Osc::supersaw, .unison = 3, .detune = 28.0f, .sub = 0.6f, .filter = Filter::lp24, .cutoff = 450.0f, .res = 0.35f, .fEnv = 0.6f, .fDecay = 0.3f, .fSus = 0.5f, .keyTrack = 0.5f, .velCut = 0.0f, .attack = 0.004f, .decay = 1.0f, .sustain = 1.0f, .release = 0.06f, .drive = 0.8f, .glideMs = 40.0f, .mono = true, .width = 0.0f, .level = 0.7f },
    { .name = "reese_soft", .center = 36, .lo = 28, .hi = 48, .osc1 = Osc::supersaw, .unison = 3, .detune = 12.0f, .sub = 0.8f, .filter = Filter::lp24, .cutoff = 170.0f, .res = 0.1f, .keyTrack = 0.5f, .velCut = 0.0f, .attack = 0.008f, .decay = 1.0f, .sustain = 1.0f, .release = 0.08f, .drive = 0.1f, .glideMs = 50.0f, .mono = true, .width = 0.0f, .level = 0.9f },
    { .name = "moog_bass", .center = 36, .lo = 28, .hi = 48, .osc1 = Osc::saw, .osc2 = Osc::square, .semi2 = -12.0f, .level2 = 0.5f, .filter = Filter::lp24, .cutoff = 300.0f, .res = 0.45f, .fEnv = 2.0f, .fDecay = 0.18f, .fSus = 0.25f, .keyTrack = 0.5f, .attack = 0.002f, .decay = 0.5f, .sustain = 0.7f, .release = 0.06f, .drive = 0.35f, .mono = true, .width = 0.0f, .level = 0.9f },
    { .name = "acid_bass", .center = 36, .lo = 28, .hi = 48, .osc1 = Osc::saw, .filter = Filter::lp24, .cutoff = 200.0f, .res = 0.82f, .fEnv = 3.8f, .fDecay = 0.16f, .fSus = 0.05f, .keyTrack = 0.4f, .velCut = 1.2f, .attack = 0.002f, .decay = 0.5f, .sustain = 0.85f, .release = 0.05f, .drive = 0.5f, .glideMs = 55.0f, .mono = true, .width = 0.0f, .level = 0.8f },
    { .name = "fm_bass", .center = 36, .lo = 28, .hi = 48, .osc1 = Osc::fm, .r1 = 1.0f, .i1 = 2.6f, .r2 = 2.0f, .i2 = 0.8f, .iDecay = 0.15f, .iSus = 0.2f, .attack = 0.001f, .decay = 0.6f, .sustain = 0.5f, .release = 0.06f, .mono = true, .width = 0.0f, .level = 0.9f },
    { .name = "wobble", .center = 36, .lo = 28, .hi = 48, .osc1 = Osc::saw, .osc2 = Osc::square, .detune2 = 8.0f, .level2 = 0.6f, .sub = 0.6f, .filter = Filter::lp24, .cutoff = 500.0f, .res = 0.4f, .keyTrack = 0.4f, .velCut = 0.0f, .attack = 0.004f, .decay = 1.0f, .sustain = 1.0f, .release = 0.06f, .drive = 0.6f, .mono = true, .tremolo = 0.75f, .tremRate = 3.3f, .width = 0.0f, .level = 0.75f },
    { .name = "tech_bass", .center = 36, .lo = 28, .hi = 48, .osc1 = Osc::square, .sub = 0.5f, .filter = Filter::lp24, .cutoff = 300.0f, .res = 0.3f, .fEnv = 2.0f, .fDecay = 0.06f, .keyTrack = 0.5f, .attack = 0.001f, .decay = 0.18f, .sustain = 0.1f, .release = 0.03f, .drive = 0.3f, .mono = true, .width = 0.0f, .level = 1.0f },
    { .name = "garage_bass", .center = 36, .lo = 28, .hi = 48, .osc1 = Osc::sine, .osc2 = Osc::saw, .level2 = 0.15f, .filter = Filter::lp12, .cutoff = 500.0f, .keyTrack = 0.6f, .velCut = 0.0f, .attack = 0.002f, .decay = 0.6f, .sustain = 0.4f, .release = 0.06f, .pitchEnv = 5.0f, .pitchDecay = 0.05f, .drive = 0.4f, .glideMs = 30.0f, .mono = true, .width = 0.0f, .level = 1.0f },
    { .name = "finger_bass", .center = 38, .lo = 28, .hi = 50, .osc1 = Osc::pluck, .sub = 0.4f, .ksBright = 0.3f, .ksDecay = 2.5f, .filter = Filter::lp12, .cutoff = 800.0f, .keyTrack = 0.5f, .velCut = 0.4f, .attack = 0.002f, .decay = 6.0f, .sustain = 1.0f, .release = 0.06f, .mono = true, .width = 0.0f, .level = 1.2f },
    { .name = "slap_bass", .center = 38, .lo = 28, .hi = 50, .osc1 = Osc::pluck, .sub = 0.3f, .ksBright = 0.9f, .ksDecay = 1.2f, .filter = Filter::lp12, .cutoff = 2200.0f, .keyTrack = 0.5f, .velCut = 0.8f, .attack = 0.001f, .decay = 6.0f, .sustain = 1.0f, .release = 0.05f, .drive = 0.2f, .mono = true, .width = 0.0f, .level = 1.1f },
    { .name = "upright_bass", .center = 38, .lo = 28, .hi = 50, .osc1 = Osc::pluck, .noise = 0.05f, .noiseDecay = 0.01f, .noiseTone = 1200.0f, .ksBright = 0.2f, .ksDecay = 1.8f, .filter = Filter::lp12, .cutoff = 700.0f, .keyTrack = 0.5f, .velCut = 0.3f, .attack = 0.004f, .decay = 6.0f, .sustain = 1.0f, .release = 0.1f, .mono = true, .width = 0.0f, .level = 1.3f },
    { .name = "synth80_bass", .center = 36, .lo = 28, .hi = 48, .osc1 = Osc::saw, .osc2 = Osc::saw, .detune2 = 10.0f, .level2 = 0.7f, .filter = Filter::lp24, .cutoff = 400.0f, .res = 0.3f, .fEnv = 2.5f, .fDecay = 0.1f, .fSus = 0.1f, .keyTrack = 0.5f, .attack = 0.001f, .decay = 0.3f, .sustain = 0.3f, .release = 0.05f, .mono = true, .width = 0.0f, .level = 0.8f },
    { .name = "square_bass", .center = 36, .lo = 28, .hi = 48, .osc1 = Osc::square, .filter = Filter::lp12, .cutoff = 900.0f, .keyTrack = 0.5f, .velCut = 0.0f, .attack = 0.002f, .decay = 0.6f, .sustain = 0.8f, .release = 0.05f, .mono = true, .width = 0.0f, .level = 0.7f },
    { .name = "saw_sub_bass", .center = 36, .lo = 28, .hi = 48, .osc1 = Osc::saw, .sub = 0.9f, .filter = Filter::lp24, .cutoff = 600.0f, .res = 0.15f, .keyTrack = 0.5f, .velCut = 0.3f, .attack = 0.003f, .decay = 0.8f, .sustain = 0.8f, .release = 0.06f, .drive = 0.2f, .mono = true, .width = 0.0f, .level = 0.8f },
    { .name = "funk_tum", .center = 33, .lo = 24, .hi = 45, .osc1 = Osc::sine, .attack = 0.001f, .decay = 0.35f, .sustain = 0.0f, .release = 0.04f, .pitchEnv = 15.0f, .pitchDecay = 0.025f, .drive = 0.55f, .mono = true, .width = 0.0f, .level = 1.0f },
    { .name = "hoover_bass", .center = 36, .lo = 28, .hi = 48, .osc1 = Osc::supersaw, .osc2 = Osc::square, .semi2 = -12.0f, .level2 = 0.5f, .unison = 7, .detune = 40.0f, .filter = Filter::lp12, .cutoff = 1200.0f, .velCut = 0.0f, .attack = 0.01f, .decay = 1.0f, .sustain = 1.0f, .release = 0.1f, .pitchEnv = -3.0f, .pitchDecay = 0.1f, .drive = 0.3f, .glideMs = 80.0f, .mono = true, .width = 0.6f, .level = 0.5f },
    { .name = "fb_bass", .center = 36, .lo = 28, .hi = 48, .osc1 = Osc::supersaw, .unison = 3, .detune = 15.0f, .sub = 0.9f, .filter = Filter::lp24, .cutoff = 500.0f, .keyTrack = 0.5f, .velCut = 0.0f, .attack = 0.004f, .decay = 1.0f, .sustain = 1.0f, .release = 0.08f, .drive = 0.3f, .mono = true, .tremolo = 0.6f, .tremRate = 3.3f, .width = 0.0f, .level = 0.8f },
    { .name = "lofi_sub", .center = 36, .lo = 26, .hi = 48, .osc1 = Osc::sine, .osc2 = Osc::tri, .semi2 = 12.0f, .level2 = 0.2f, .filter = Filter::lp12, .cutoff = 400.0f, .velCut = 0.0f, .attack = 0.005f, .decay = 0.9f, .sustain = 0.6f, .release = 0.08f, .drive = 0.6f, .mono = true, .width = 0.0f, .level = 0.9f },
    { .name = "trance_bass", .center = 36, .lo = 28, .hi = 48, .osc1 = Osc::saw, .sub = 0.5f, .filter = Filter::lp24, .cutoff = 350.0f, .res = 0.25f, .fEnv = 2.5f, .fDecay = 0.07f, .keyTrack = 0.5f, .attack = 0.001f, .decay = 0.15f, .sustain = 0.05f, .release = 0.04f, .drive = 0.25f, .mono = true, .width = 0.0f, .level = 1.0f },
    { .name = "donk", .center = 40, .lo = 30, .hi = 52, .osc1 = Osc::fm, .r1 = 1.5f, .i1 = 3.0f, .iDecay = 0.08f, .iSus = 0.0f, .attack = 0.001f, .decay = 0.25f, .sustain = 0.0f, .release = 0.04f, .pitchEnv = 7.0f, .pitchDecay = 0.015f, .mono = true, .width = 0.0f, .level = 1.0f },
    // chiptune (CHIPTUNE)
    { .name = "chip_lead", .center = 76, .lo = 62, .hi = 92, .osc1 = Osc::pulse, .attack = 0.001f, .decay = 0.6f, .sustain = 0.7f, .release = 0.05f, .vibrato = 18.0f, .vibRate = 6.0f, .vibDelay = 0.22f, .width = 0.0f, .level = 0.45f, .duty = 0.25f, .bits = 5 },
    { .name = "chip_chords", .center = 64, .lo = 50, .hi = 80, .osc1 = Osc::pulse, .attack = 0.001f, .decay = 1.0f, .sustain = 0.8f, .release = 0.04f, .width = 0.0f, .level = 0.4f, .duty = 0.125f, .bits = 4, .arpRate = 22.0f },
    { .name = "chip_bass", .center = 36, .lo = 28, .hi = 50, .osc1 = Osc::tri, .attack = 0.001f, .decay = 1.0f, .sustain = 1.0f, .release = 0.03f, .mono = true, .width = 0.0f, .level = 1.0f, .bits = 4 },
    // talk box (TALKBOX): a saw through a moving mouth, with glide
    { .name = "talkbox", .center = 67, .lo = 55, .hi = 82, .osc1 = Osc::saw, .unison = 3, .detune = 8.0f, .sub = 0.15f, .filter = Filter::lp12, .cutoff = 3800.0f, .keyTrack = 0.3f, .velCut = 0.2f, .attack = 0.01f, .decay = 1.0f, .sustain = 1.0f, .release = 0.12f, .glideMs = 45.0f, .mono = true, .vibrato = 12.0f, .vibRate = 5.2f, .vibDelay = 0.3f, .width = 0.2f, .level = 0.9f, .talk = 1.0f, .talkOpen = 1.0f },
};
constexpr int patchCount = (int) (sizeof(patches) / sizeof(patches[0]));

const P& patch(const char* name) {
    for (const auto& p : patches) if (std::strcmp(p.name, name) == 0) return p;
    jassertfalse;   // a set names a patch that does not exist
    return patches[0];
}

// Names and descriptions are UTF-8 (shown in Portuguese).
const Sets::Kit kits[Sets::kitCount] {
    { "PIANO", "Piano ac\xc3\xba" "stico de verdade na melodia e nos acordes, sub redondo", "piano", "piano_chords", "sub_round", false, false, -1 },
    { "RHODES", "Rhodes na melodia e nos acordes, baixo deep", "rhodes_lead", "rhodes", "deep_bass", false, false, -1 },
    { "LO-FI", "Piano lo-fi abafado na melodia e nos acordes, sub lo-fi", "piano_lofi", "piano_lofi_chords", "lofi_sub", false, false, -1 },
    { "EL\xc3\x89" "TRICO", "Rhodes na melodia, Wurlitzer nos acordes, baixo Moog", "rhodes_lead", "wurli", "moog_bass", false, false, -1 },
    { "GROOVE", "Flauta na melodia, Wurlitzer nos acordes, baixo Moog", "flute_soft", "wurli", "moog_bass", false, false, -1 },
    { "DARK TRAP", "Piano na melodia, pad escuro nos acordes, 808 com glide", "piano", "dark_pad", "bass808_glide", false, false, 4 },
    { "DRILL", "Sine lead com glide na melodia, cordas nos acordes, reese sujo", "sine_lead", "string_pad", "reese_dirty", false, false, -1 },
    { "HOUSE", "Sine lead na melodia, pad Juno nos acordes, baixo saw + sub", "sine_lead", "juno_pad", "saw_sub_bass", false, false, 4 },
    { "DEEP", "Piano lo-fi na melodia, stab de deep house nos acordes, sub redondo", "piano_lofi", "deep_stab", "sub_round", false, false, 1 },
    { "CRISTAL", "Piano na melodia, pad quente nos acordes, sub lo-fi", "piano", "warm_pad", "lofi_sub", false, false, 4 },
    { "ACID", "Square lead na melodia, \xc3\xb3" "rg\xc3\xa3" "o M1 nos acordes, baixo acid 303", "square_lead", "m1_organ", "acid_bass", false, false, -1 },
    { "8-BIT", "Arpejo 8-bit na melodia, saw stab nos acordes, baixo future bass", "chip_arp", "saw_stab", "fb_bass", false, false, -1 },
    { "VELUDO", "Flauta suave na melodia, pad quente nos acordes, sub redondo", "flute_soft", "warm_pad", "sub_round", false, false, -1 },
    { "SYNTHWAVE", "Assobio na melodia, pad Juno nos acordes, baixo synth anos 80", "whistle", "juno_pad", "synth80_bass", false, false, -1 },
    { "CHIPTUNE", "Pulse de videogame na melodia, acordes em arpejo 8-bit, baixo triangular de console", "chip_lead", "chip_chords", "chip_bass", false, false, 0 },
    { "TALKBOX", "Talk box na melodia (a voz do synth), Rhodes nos acordes, baixo Moog", "talkbox", "rhodes", "moog_bass", false, false, -1 },
};

// per set and layer (melody, bass, chords): dB, measured so every set exports at a similar loudness with
// chords a few dB under the melody and the bass level with it
const float kitGainsDb[Sets::kitCount][3] {
    { 3.1f, 2.0f, -1.6f },
    { 4.7f, 8.6f, 0.9f },
    { 2.8f, 4.8f, -1.1f },
    { 4.7f, 6.6f, 1.6f },
    { 2.1f, 6.6f, 1.6f },
    { 3.1f, 6.0f, -2.0f },
    { 0.4f, 4.6f, 0.5f },
    { 0.4f, 6.6f, -1.4f },
    { 2.8f, 2.0f, 10.4f },
    { 3.1f, 4.8f, 0.6f },
    { 4.0f, 2.0f, 9.6f },
    { 8.4f, 9.4f, 16.7f },
    { 2.1f, 2.0f, 0.6f },
    { 1.4f, 11.9f, -1.4f },
    { 7.5f, 4.0f, 7.0f },
    { 9.5f, 6.6f, 0.9f },
};

const P* auditionPatch[3] {}; float auditionDb[3] {};   // test-only: forces a patch on a layer
struct KitPatches { const P* melody; const P* chords; const P* bass; };
const KitPatches& kitPatches(int k) {
    static const auto all = [] {
        std::array<KitPatches, Sets::kitCount> a {};
        for (int i = 0; i < Sets::kitCount; ++i) a[(size_t) i] = { &patch(kits[i].melody), &patch(kits[i].chords), &patch(kits[i].bass) };
        return a;
    }();
    return all[(size_t) k];
}

double hz(double midi) { return 440.0 * std::pow(2.0, (midi - 69.0) / 12.0); }
float blep(double t, double dt) {
    if (t < dt) { t /= dt; return (float) (t + t - t * t - 1.0); }
    if (t > 1.0 - dt) { t = (t - 1.0) / dt; return (float) (t * t + t + t + 1.0); }
    return 0.0f;
}
float saw(double ph, double dt) { return (float) (2.0 * ph - 1.0) - blep(ph, dt); }
float square(double ph, double dt) {
    double ph2 = ph + 0.5; if (ph2 >= 1.0) ph2 -= 1.0;
    return (ph < 0.5 ? 1.0f : -1.0f) + blep(ph, dt) - blep(ph2, dt);
}
float tri(double ph) { return (float) (ph < 0.5 ? 4.0 * ph - 1.0 : 3.0 - 4.0 * ph); }
void advance(double& ph, double inc) { ph += inc; ph -= std::floor(ph); }
float coef(float seconds, double sr) { return std::exp(-6.9f / (juce::jmax(0.0005f, seconds) * (float) sr)); }   // -60 dB in `seconds`
float white(uint32_t& s) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (float) (int32_t) s * (1.0f / 2147483648.0f); }

float pulse(double ph, double dt, float duty) {
    double ph2 = ph + 1.0 - duty; if (ph2 >= 1.0) ph2 -= 1.0;
    return (ph < duty ? 1.0f : -1.0f) + blep(ph, dt) - blep(ph2, dt) - (2.0f * duty - 1.0f);   // no DC
}

float basic(Osc o, double ph, double dt, float duty = 0.5f) {
    switch (o) {
        case Osc::pulse: return pulse(ph, dt, duty);
        case Osc::sine: return (float) std::sin(twoPi * ph);
        case Osc::tri: return tri(ph);
        case Osc::saw: case Osc::supersaw: return saw(ph, dt);
        case Osc::square: return square(ph, dt);
        default: return 0.0f;
    }
}
}

void Sets::audition(int layer, const char* name, float db) { if (layer >= 0 && layer < 3) auditionDb[layer] = db; if (layer >= 0 && layer < 3) auditionPatch[layer] = name ? &patch(name) : nullptr; }

const Sets::Kit& Sets::kit(int k) { return kits[k < 0 || k >= kitCount ? 0 : k]; }

void Sets::prepare(double rate) {
    sr = rate;
    pianoZones();   // decode the piano now, not on the first note
    for (auto& v : voices) { v.active = false; v.ks.assign((size_t) (sr / 20.0) + 4, 0.0f); }
}

void Sets::allNotesOff() {
    for (auto& v : voices) if (v.active) { v.releasing = true; v.kill = coef(0.03f, sr); }
}

int Sets::activeVoices() const {
    int n = 0;
    for (const auto& v : voices) n += v.active ? 1 : 0;
    return n;
}

void Sets::noteOn(int pitch, int velocity, int lengthSamples, int layer) {
    layer = juce::jlimit(0, 2, layer);
    const auto& K = kitPatches(kitIndex);
    const P& p = auditionPatch[layer] ? *auditionPatch[layer] : *(layer == 1 ? K.bass : layer == 2 ? K.chords : K.melody);
    // the whole line moves by octaves toward the patch's centre, then single notes fold into its range
    const int c = centers[(size_t) layer];
    if (c > 0) pitch += 12 * (int) std::lround((p.center - c) / 12.0);
    while (pitch < p.lo) pitch += 12;
    while (pitch > p.hi) pitch -= 12;
    const float vel = juce::jlimit(0.0f, 1.0f, (float) velocity / 127.0f);
    const int length = juce::jmax(1, lengthSamples);

    const Voice* legato = nullptr;
    if (p.mono) {   // one note at a time: a held note slides into the next one, anything else is cut short
        for (auto& x : voices) {
            if (!x.active || x.layer != layer || x.p != &p) continue;
            if (!x.releasing && p.glideMs > 0) {
                x.freqTarget = hz(pitch); x.pitch = pitch; x.left = length;
                x.glideK = 1.0 - std::exp(-1.0 / (p.glideMs * 0.001 * sr));
                x.vel = vel;
                return;
            }
            x.releasing = true; x.kill = coef(0.012f, sr);
        }
    } else {   // a repeated note lets the old one go quickly (a real player re-strikes)
        for (auto& x : voices)
            if (x.active && !x.releasing && x.layer == layer && x.pitch == pitch) { x.releasing = true; x.kill = coef(0.06f, sr); }
    }

    Voice* v = nullptr;
    for (auto& x : voices) if (!x.active) { v = &x; break; }
    if (!v) { v = &voices[0]; for (auto& x : voices) if (x.env < v->env) v = &x; }
    start(*v, p, pitch, vel, length, layer, legato);
}

void Sets::start(Voice& v, const Patch& p, int pitch, float vel, int length, int layer, const Voice*) {
    v.active = true; v.releasing = false; v.p = &p; v.layer = layer; v.pitch = pitch; v.left = length; v.age = 0; v.vel = vel;
    v.freq = v.freqTarget = hz(pitch); v.glideK = 1.0;
    const float layerLevel = layer == 1 ? bassLevel : layer == 2 ? chordLevel : melodyLevel;
    v.gain = p.level * (0.3f + 0.7f * std::pow(vel, 1.3f)) * layerLevel * 0.3f
           * (auditionPatch[layer] ? juce::Decibels::decibelsToGain(auditionDb[layer]) : juce::Decibels::decibelsToGain(kitGainsDb[kitIndex][layer]));
    v.env = 0.0f; v.kill = 0.0f;
    v.atkK = 1.0f / juce::jmax(1.0f, p.attack * (float) sr);
    v.decK = coef(p.decay, sr);
    v.relK = coef(p.release, sr);
    v.fenv = 1.0f; v.fK = coef(p.fDecay, sr);
    v.noiseLp = 0.0f;
    v.rng = 0x9e3779b9u ^ (uint32_t) (pitch * 7919 + layer * 104729 + panFlip * 31);
    for (auto& side : v.svf) for (auto& st : side) st[0] = st[1] = 0.0f;
    // unison voices start spread so the stack does not click; single oscillators start at zero (same loudness every note)
    for (int i = 0; i < maxUnison; ++i) { v.ph[0][i] = p.unison > 1 ? std::fmod(i * 0.618, 1.0) : 0.0; v.ph[1][i] = 0.0; }
    v.mod[0] = v.mod[1] = 0.0; v.sub = 0.0;
    for (auto& x : v.part) x = 0.0;
    float pan = 0.0f;
    if (layer == 2) { panFlip ^= 1; pan = panFlip ? 0.2f : -0.2f; }
    v.panL = std::sqrt(0.5f * (1.0f - pan)); v.panR = std::sqrt(0.5f * (1.0f + pan));

    v.holdPh = 1.0f; v.holdL = v.holdR = 0.0f;
    for (auto& side : v.talk) for (auto& band : side) band[0] = band[1] = 0.0f;
    v.arpSlot = 0; v.arpCount = 1; v.arpT0 = clock; v.arpGate = 1.0f;
    if (p.arpRate > 0.0f) {   // the notes of one chord (started together) share one arpeggio, lowest note first
        Voice* group[16] {}; int n = 0;
        for (auto& o : voices)
            if (&o != &v && o.active && !o.releasing && o.p == &p && o.layer == layer && clock - o.arpT0 < (int64_t) (0.08 * sr) && n < 15) group[n++] = &o;
        if (n > 0) {
            group[n++] = &v;
            std::sort(group, group + n, [](const Voice* a, const Voice* b) { return a->pitch < b->pitch; });
            const int64_t t0 = std::min_element(group, group + n, [](const Voice* a, const Voice* b) { return a->arpT0 < b->arpT0; })[0]->arpT0;
            for (int i = 0; i < n; ++i) { group[i]->arpSlot = i; group[i]->arpCount = n; group[i]->arpT0 = t0; }
        }
    }
    v.zone = -1;
    if (p.osc1 == Osc::piano) {   // nearest recorded note in the velocity layer
        const int wanted = vel > 0.63f ? 1 : 0;
        const auto& zones = pianoZones();
        int best = -1;
        for (int i = 0; i < (int) zones.size(); ++i)
            if (zones[(size_t) i].layer == wanted && !zones[(size_t) i].l.empty()
                && (best < 0 || std::abs(zones[(size_t) i].root - pitch) < std::abs(zones[(size_t) best].root - pitch))) best = i;
        v.zone = best; v.spos = 0.0;
        if (best >= 0) v.sinc = std::pow(2.0, (pitch - zones[(size_t) best].root) / 12.0) * pianoRate / sr;
    }
    if (p.osc1 == Osc::pluck) {   // a burst of filtered noise in a tuned delay line
        std::fill(v.ks.begin(), v.ks.end(), 0.0f);
        v.ksDelay = juce::jlimit(2.0, (double) v.ks.size() - 3.0, sr / v.freq - 0.5);
        const int n = (int) std::ceil(v.ksDelay) + 2;
        float lp = 0.0f;
        const float b = juce::jlimit(0.05f, 1.0f, p.ksBright * (0.6f + 0.6f * vel));
        for (int i = 0; i < n; ++i) { lp += b * (white(v.rng) - lp); v.ks[(size_t) i] = lp; }
        v.ksPos = n; v.ksLast = 0.0f;
        const float t60 = juce::jlimit(0.3f, 6.0f, p.ksDecay * std::pow(2.0f, -(float) (pitch - 60) / 24.0f));
        v.ksLoss = std::pow(0.001f, 1.0f / (t60 * (float) v.freq));
    }
}

void Sets::renderVoice(Voice& v, float& outL, float& outR) {
    const P& p = *v.p;
    const float t = (float) v.age / (float) sr;
    ++v.age;
    if (v.glideK < 1.0) v.freq += (v.freqTarget - v.freq) * v.glideK;
    double semis = 0.0;
    if (p.pitchEnv != 0.0f) semis += p.pitchEnv * std::exp(-t / p.pitchDecay);
    if (p.vibrato > 0.0f) semis += p.vibrato * 0.01 * std::sin(twoPi * p.vibRate * t) * juce::jlimit(0.0f, 1.0f, (t - p.vibDelay) * 3.0f);
    const double f = semis != 0.0 ? v.freq * std::pow(2.0, semis / 12.0) : v.freq;
    const double dt = f / sr;

    // envelopes
    if (!v.releasing) {
        if (--v.left <= 0) v.releasing = true;
        if (v.env < 1.0f && v.age <= (int) (p.attack * (float) sr) + 1) v.env = juce::jmin(1.0f, v.env + v.atkK);
        else v.env = p.sustain + (v.env - p.sustain) * v.decK;
    } else {
        v.env *= v.kill > 0.0f ? v.kill : v.relK;
    }
    if (v.releasing && v.env < 0.0003f) { v.active = false; return; }
    v.fenv *= v.fK;

    float l = 0.0f, r = 0.0f;
    // source 1
    switch (p.osc1) {
        case Osc::fm: {
            const float depth = (p.iSus + (1.0f - p.iSus) * std::exp(-t / p.iDecay)) * (0.45f + 0.55f * v.vel);
            const float m = p.i1 * depth * (float) std::sin(twoPi * v.mod[0]) + p.i2 * depth * (float) std::sin(twoPi * v.mod[1]);
            const float s = (float) std::sin(twoPi * v.ph[0][0] + m);
            advance(v.ph[0][0], dt); advance(v.mod[0], dt * p.r1); advance(v.mod[1], dt * p.r2);
            l += s * p.level1; r += s * p.level1;
            break;
        }
        case Osc::additive: {
            float s = 0.0f;
            for (int i = 0; i < p.partialCount && i < 8; ++i) {
                const auto& q = p.partials[i];
                const double inc = dt * q.ratio;
                if (inc >= 0.45) continue;   // above Nyquist: skip
                float a = q.level;
                if (q.decay > 0) a *= std::exp(-6.9f * t / (q.decay * std::pow(2.0f, -(float) (v.pitch - 60) / 36.0f)));
                s += a * (float) std::sin(twoPi * v.part[i]);
                advance(v.part[i], inc);
            }
            l += s * p.level1; r += s * p.level1;
            break;
        }
        case Osc::pluck: {
            double rp = v.ksPos - v.ksDelay;
            const int size = (int) v.ks.size();
            while (rp < 0) rp += size;
            const int i0 = (int) rp % size, i1 = (i0 + 1) % size;
            const float fr = (float) (rp - std::floor(rp));
            const float y = v.ks[(size_t) i0] + fr * (v.ks[(size_t) i1] - v.ks[(size_t) i0]);
            const float fb = (0.5f * y + 0.5f * v.ksLast) * v.ksLoss;
            v.ksLast = y;
            v.ks[(size_t) (v.ksPos % size)] = fb;
            v.ksPos = (v.ksPos + 1) % size;
            l += y * 1.6f * p.level1; r += y * 1.6f * p.level1;
            break;
        }
        case Osc::piano: {
            if (v.zone < 0) break;
            const auto& z = pianoZones()[(size_t) v.zone];
            const int i0 = (int) v.spos;
            if (i0 + 1 >= (int) z.l.size()) { v.releasing = true; v.kill = coef(0.005f, sr); break; }
            const float fr = (float) (v.spos - i0);
            const float a = z.l[(size_t) i0] + fr * (z.l[(size_t) i0 + 1] - z.l[(size_t) i0]);
            const float b = z.r[(size_t) i0] + fr * (z.r[(size_t) i0 + 1] - z.r[(size_t) i0]);
            v.spos += v.sinc * (f / v.freq);
            const float m = 0.5f * (a + b), side = 0.5f * (a - b) * p.width * 2.0f;   // width scales the stereo image
            l += (m + side) * 2.0f * p.level1; r += (m - side) * 2.0f * p.level1;
            break;
        }
        case Osc::none: break;
        default: {
            const int n = juce::jlimit(1, maxUnison, p.unison);
            float sl = 0.0f, sr2 = 0.0f;
            for (int i = 0; i < n; ++i) {
                const float pos = n > 1 ? 2.0f * (float) i / (float) (n - 1) - 1.0f : 0.0f;   // -1 .. 1
                const double inc = dt * std::pow(2.0, p.detune * pos / 1200.0);
                const float s = basic(p.osc1, v.ph[0][i], inc, p.duty);
                advance(v.ph[0][i], inc);
                const float pr = 0.5f + 0.5f * pos * p.width;
                sl += s * (1.0f - pr); sr2 += s * pr;
            }
            const float norm = 2.0f / std::sqrt((float) n);
            l += sl * norm * p.level1; r += sr2 * norm * p.level1;
        }
    }
    // source 2
    if (p.osc2 != Osc::none) {
        const double inc = dt * std::pow(2.0, (p.semi2 * 100.0 + p.detune2) / 1200.0);
        if (inc < 0.45) {
            const float s = basic(p.osc2, v.ph[1][0], inc, p.osc2 == Osc::pulse ? juce::jmax(0.0625f, p.duty * 0.5f) : 0.5f) * p.level2;
            advance(v.ph[1][0], inc);
            l += s; r += s;
        }
    }
    if (p.sub > 0.0f) { const float s = p.sub * (float) std::sin(twoPi * v.sub); advance(v.sub, dt * 0.5); l += s; r += s; }
    if (p.noise > 0.0f) {
        const float nk = 1.0f - std::exp(-2.0f * pi * p.noiseTone / (float) sr);
        v.noiseLp += nk * (white(v.rng) - v.noiseLp);
        const float s = p.noise * 3.0f * v.noiseLp * std::exp(-t / p.noiseDecay);
        l += s; r += s;
    }

    // filter (coefficients refreshed every 8 samples)
    if (p.filter != Filter::none) {
        if ((v.age & 7) == 1) {
            const float cutoff = p.cutoff * std::pow(2.0f, p.keyTrack * (float) (v.pitch - 60) / 12.0f + p.fEnv * (p.fSus + (1.0f - p.fSus) * v.fenv)
                                                     + p.velCut * (v.vel - 0.75f));
            v.g = std::tan(pi * juce::jlimit(20.0f, (float) sr * 0.45f, cutoff) / (float) sr);
            v.k = 2.0f - 1.95f * p.res;
        }
        const int stages = p.filter == Filter::lp24 ? 2 : 1;
        auto run = [&](float x, int side) {
            for (int s = 0; s < stages; ++s) {
                auto& st = v.svf[side][s];
                const float hp = (x - (v.k + v.g) * st[0] - st[1]) / (1.0f + v.g * (v.g + v.k));
                const float bp = v.g * hp + st[0];
                const float lp = v.g * bp + st[1];
                st[0] = v.g * hp + bp; st[1] = v.g * bp + lp;
                x = p.filter == Filter::bp ? bp : p.filter == Filter::hp ? hp : lp;
            }
            return x;
        };
        l = run(l, 0); r = run(r, 1);
    }
    if (p.drive > 0.0f) {
        const float d = 1.0f + p.drive * 5.0f, n = 1.0f / std::tanh(d);
        l = std::tanh(l * d) * n; r = std::tanh(r * d) * n;
    }
    if (p.tremolo > 0.0f) {
        const float lfo = (float) std::sin(twoPi * p.tremRate * t);
        l *= 1.0f - p.tremolo * (0.5f + 0.5f * lfo); r *= 1.0f - p.tremolo * (0.5f - 0.5f * lfo);
    }
    if (p.talk > 0.0f) {   // talk box: three band-pass formants that move between vowels, like a mouth
        if ((v.age & 15) == 1) {
            // vowel position: opens from "u" to the open vowel over the attack, then (talkRate > 0) keeps talking
            float pos = juce::jmin(1.0f, t / 0.09f) * p.talkOpen;
            if (p.talkRate > 0.0f) pos = p.talkOpen * (0.55f + 0.45f * (float) std::sin(twoPi * p.talkRate * t - 1.2));
            else if (t > 0.25f) pos = p.talkOpen + juce::jmin(1.0f, (t - 0.25f) / 0.5f) * (2.0f - p.talkOpen) * 0.6f;   // "uá-ó"
            static constexpr float f[3][3] { { 325, 700, 2530 }, { 800, 1150, 2900 }, { 450, 800, 2830 } };   // u, a, o
            const int i0 = juce::jlimit(0, 1, (int) pos);
            const float fr = juce::jlimit(0.0f, 1.0f, pos - (float) i0);
            for (int b = 0; b < 3; ++b) {
                const float hzF = f[i0][b] + (f[i0 + 1][b] - f[i0][b]) * fr;
                v.tg[b] = std::tan(pi * juce::jmin(hzF, (float) sr * 0.45f) / (float) sr);
            }
        }
        static constexpr float gains[3] { 1.0f, 0.55f, 0.22f }, kq[3] { 0.16f, 0.12f, 0.1f };
        auto mouth = [&](float x, int side) {
            float y = 0.0f;
            for (int b = 0; b < 3; ++b) {
                auto& st = v.talk[side][b];
                const float g = v.tg[b], k = kq[b];
                const float hp = (x - (k + g) * st[0] - st[1]) / (1.0f + g * (g + k));
                const float bp = g * hp + st[0];
                const float lp = g * bp + st[1];
                st[0] = g * hp + bp; st[1] = g * bp + lp;
                y += bp * gains[b] * k * 1.6f;
            }
            return y;
        };
        const float ml = mouth(l, 0), mr = mouth(r, 1);
        l += (ml - l) * p.talk; r += (mr - r) * p.talk;
    }
    if (p.holdHz > 0.0f) {   // sample and hold at the console's rate
        v.holdPh += p.holdHz / (float) sr;
        if (v.holdPh >= 1.0f) { v.holdPh -= 1.0f; v.holdL = l; v.holdR = r; }
        l = v.holdL; r = v.holdR;
    }
    if (p.bits > 0) {
        const float q = (float) (1 << (p.bits - 1));
        l = std::round(l * q) / q; r = std::round(r * q) / q;
    }
    if (p.arpRate > 0.0f && v.arpCount > 1) {   // only this voice's step of the arpeggio sounds
        const auto stepNow = (int64_t) ((double) (clock - v.arpT0) * p.arpRate / sr);
        const float on = (int) (stepNow % v.arpCount) == v.arpSlot ? 1.0f : 0.0f;
        v.arpGate += (on - v.arpGate) * 0.35f;
        l *= v.arpGate; r *= v.arpGate;
    }
    const float a = v.env * v.gain;
    outL += l * a * v.panL; outR += r * a * v.panR;
}

void Sets::render(float* layerL, float* layerR) {
    ++clock;
    for (auto& v : voices) {
        if (!v.active) continue;
        const int layer = juce::jlimit(0, 2, v.layer);
        renderVoice(v, layerL[layer], layerR[layer]);
    }
}
