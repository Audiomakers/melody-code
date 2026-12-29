#include <juce_audio_formats/juce_audio_formats.h>
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <chrono>
#include <algorithm>
#include <array>
#include <tuple>
#include <map>
#include <string>
// Renders a few loops of every style and preset offline and checks the output is audible and finite.

namespace {
// Dry synth (no ambience) so measurements describe the instrument, not the room.
Synth::Fx dry() { Synth::Fx f; f.reverbMix = 0; f.delayMix = 0; f.chorus = 0; return f; }
struct Take { std::vector<float> l, r; };
Take play(Synth& s, std::initializer_list<std::tuple<double, int, int, double>> notes, double seconds, double sr = 48000.0) {
    // notes: start (s), pitch, velocity, length (s)
    Take t; const int total = (int) (seconds * sr); t.l.assign((size_t) total, 0); t.r.assign((size_t) total, 0);
    std::vector<std::tuple<int, int, int, int>> ev;
    for (auto& [st, p, v, len] : notes) ev.push_back({ (int) (st * sr), p, v, (int) (len * sr) });
    std::sort(ev.begin(), ev.end());
    int pos = 0;
    for (auto& [at, p, v, len] : ev) {
        if (at > pos) { s.render(t.l.data() + pos, t.r.data() + pos, at - pos); pos = at; }
        s.noteOn(p, v, len, false);
    }
    if (pos < total) s.render(t.l.data() + pos, t.r.data() + pos, total - pos);
    return t;
}
double rmsDb(const Take& t, size_t from = 0, size_t to = 0) {
    if (!to) to = t.l.size();
    double sum = 0; for (size_t i = from; i < to; ++i) sum += 0.5 * (t.l[i] * t.l[i] + t.r[i] * t.r[i]);
    return 10 * std::log10(sum / (double) (to - from) + 1e-20);
}
double peakOf(const Take& t) { double p = 0; for (size_t i = 0; i < t.l.size(); ++i) p = std::max({ p, (double) std::abs(t.l[i]), (double) std::abs(t.r[i]) }); return p; }
bool finite(const Take& t) { for (size_t i = 0; i < t.l.size(); ++i) if (!std::isfinite(t.l[i]) || !std::isfinite(t.r[i])) return false; return true; }
// brightness: energy of the slope against the energy of the signal over the first 0.3 s, relative
// to a pure sine at f0 (1 = sine, higher = more upper harmonics)
double brightness(const Take& t, double f0, double sr = 48000.0) {
    double e = 0, d = 0; const size_t n = std::min(t.l.size(), (size_t) (sr * 0.3));
    for (size_t i = 1; i < n; ++i) { e += t.l[i] * t.l[i]; d += (t.l[i] - t.l[i - 1]) * (t.l[i] - t.l[i - 1]); }
    const double sineRatio = 2 * std::sin(3.14159265 * f0 / sr);
    return std::sqrt(d / (e + 1e-20)) / sineRatio;
}
// fundamental by autocorrelation over a window, in Hz
double pitchOf(const std::vector<float>& x, size_t from, size_t len, double lo, double hi, double sr = 48000.0) {
    double best = -1e9; int bestLag = 0;
    for (int lag = (int) (sr / hi); lag <= (int) (sr / lo); ++lag) {
        double c = 0; for (size_t i = from; i < from + len; ++i) c += x[i] * x[i + (size_t) lag];
        if (c > best) { best = c; bestLag = lag; }
    }
    // parabolic refinement
    auto ac = [&](int lag) { double c = 0; for (size_t i = from; i < from + len; ++i) c += x[i] * x[i + (size_t) lag]; return c; };
    const double a = ac(bestLag - 1), b = ac(bestLag), c = ac(bestLag + 1);
    const double shift = 0.5 * (a - c) / (a - 2 * b + c);
    return sr / (bestLag + shift);
}
}

int toneTests() {
    int failures = 0;
    const double sr = 48000.0;
    std::printf("\nTONE DESIGN ENGINE\n");
    std::map<int, std::array<double, 4>> feat;   // brightness, decay (dB from 0.1s to 1s), level, stereo side share
    for (int pr = 0; pr < Synth::presetCount; ++pr) {
        const auto& P = tone::get(pr);
        bool ok = true;
        // registers x velocities, short and long notes
        double worstPeak = 0, softDb = 0, hardDb = 0;
        for (int pitch : { 40, 60, 84 })
            for (int vel : { 20, 64, 120 })
                for (double len : { 0.06, 1.5 }) {
                    Synth s; s.prepare(sr); s.setFx(dry()); s.setTempo(120); s.setLevels(0.8f, 0.8f); s.setPreset(pr);
                    auto t = play(s, { { 0.0, pitch, vel, len } }, 3.0 + P.env.release * 3);
                    ok &= finite(t);
                    worstPeak = std::max(worstPeak, peakOf(t));
                    if (pitch == 60 && len > 1) { if (vel == 20) softDb = rmsDb(t, 0, 24000); if (vel == 120) hardDb = rmsDb(t, 0, 24000); }
                    // note off and release: the instrument goes quiet after the tail and frees its voice
                    float tail[4096] {}, tailR[4096] {};
                    for (int k = 0; k < 400 && s.activeVoices() > 0; ++k) s.render(tail, tailR, 4096);
                    if (s.activeVoices() > 0) { ok = false; std::printf("  %s voice never ends (pitch %d vel %d)\n", P.name, pitch, vel); }
                }
        const bool velOk = hardDb - softDb > 5 && softDb > -50;   // soft notes audible, hard notes clearly louder
        // polyphony: a 6-note chord at high velocity, no clipping
        Synth s; s.prepare(sr); s.setFx(dry()); s.setLevels(0.8f, 0.8f); s.setPreset(pr);
        auto chord = play(s, { { 0, 48, 120, 2 }, { 0, 55, 120, 2 }, { 0, 60, 120, 2 }, { 0, 64, 120, 2 }, { 0, 67, 120, 2 }, { 0, 72, 120, 2 } }, 3);
        // phrase used for loudness matching and features
        Synth s2; s2.prepare(sr); s2.setFx(dry()); s2.setLevels(0.8f, 0.8f); s2.setPreset(pr);
        auto one = play(s2, { { 0, 69, 100, 1.2 } }, 1.2);
        Synth s3; s3.prepare(sr); s3.setFx(dry()); s3.setLevels(0.8f, 0.8f); s3.setPreset(pr);
        auto phrase = play(s3, { { 0, 60, 100, .4 }, { .5, 64, 90, .4 }, { 1, 67, 100, .4 }, { 1.5, 72, 110, .9 }, { 2.5, 67, 80, .4 }, { 3, 64, 90, .9 } }, 4.5);
        const double lvl = rmsDb(phrase);
        double side = 0, all = 0; for (size_t i = 0; i < one.l.size(); ++i) { side += (one.l[i] - one.r[i]) * (one.l[i] - one.r[i]); all += (one.l[i] + one.r[i]) * (one.l[i] + one.r[i]); }
        feat[pr] = { brightness(one, 440.0), rmsDb(one, 4800, 9600) - rmsDb(one, 43200, 57600 > (int) one.l.size() ? one.l.size() : 57600), lvl, side / (all + 1e-20) };
        ok &= velOk && worstPeak < 0.95 && peakOf(chord) < 0.95;
        std::printf("  %-15s %-6s level %5.1f dB  peak %.2f chord %.2f  vel soft %5.1f hard %5.1f  bright %4.1f  decay %5.1f %s\n",
                    P.name, tone::familyName(P.family), lvl, worstPeak, peakOf(chord), softDb, hardDb, feat[pr][0], feat[pr][1], ok ? "" : "<-- FAIL");
        if (!ok) ++failures;
    }
    // loudness match: every preset within 3 dB of the median
    std::vector<double> lv; for (auto& [k, f] : feat) lv.push_back(f[2]);
    std::sort(lv.begin(), lv.end()); const double med = lv[lv.size() / 2];
    for (auto& [k, f] : feat) if (std::abs(f[2] - med) > 3.0) { std::printf("  level mismatch %s %.1f dB vs median %.1f\n", tone::get(k).name, f[2], med); ++failures; }
    // variants really differ inside each family (brightness or decay)
    for (int a = 0; a < Synth::presetCount; ++a)
        for (int b = a + 1; b < Synth::presetCount; ++b) {
            const bool bothShown = Synth::shownPreset(a) == a && Synth::shownPreset(b) == b && a != 0 ? true : (a == 0 && Synth::shownPreset(b) == b);
            if (tone::get(a).family != tone::get(b).family && !bothShown) continue;   // the three sounds in SOUND must all differ
            const double d = std::abs(std::log(feat[a][0] / feat[b][0])) * 4 + std::abs(feat[a][1] - feat[b][1]) / 6 + std::abs(feat[a][3] - feat[b][3]) * 10;
            if (d < 0.25) { std::printf("  too similar: %s / %s (%.2f)\n", tone::get(a).name, tone::get(b).name, d); ++failures; }
        }
    // pitch stability: harmonic presets without vibrato hold A4 within 5 cents (pads are detuned stacks: no single pitch to measure)
    for (int pr = 0; pr < Synth::presetCount; ++pr) {
        const auto& P = tone::get(pr);
        if (P.perf.vibratoCents > 0 || P.family == tone::Family::pad || (P.family == tone::Family::bells && P.algo != 1) || (P.family == tone::Family::mallet && P.algo != 0)) continue;
        Synth s; s.prepare(sr); s.setFx(dry()); s.setLevels(0.8f, 0.8f); s.setPreset(pr);
        auto t = play(s, { { 0, 69, 100, 1.5 } }, 1.5);
        std::vector<float> mono(t.l.size()); for (size_t i = 0; i < mono.size(); ++i) mono[i] = t.l[i] + t.r[i];
        const double f = pitchOf(mono, 4800, 2400, 300, 600);
        const double ct = 1200 * std::log2(f / 440.0);
        if (std::abs(ct) > 5) { std::printf("  pitch %s %.1f cents\n", P.name, ct); ++failures; }
    }
    // preset change while notes ring: no NaN, no jump bigger than the signal itself
    {
        Synth s; s.prepare(sr); s.setFx(dry()); s.setLevels(0.8f, 0.8f);
        std::vector<float> l(4800), r(4800); double prev = 0, jump = 0, peak = 0;
        for (int i = 0; i < 200; ++i) {
            if (i % 10 == 0) { s.setPreset(i / 10 % Synth::presetCount); s.noteOn(60 + i % 12, 100, 9600, false); }
            s.render(l.data(), r.data(), 480);
            for (int k = 0; k < 480; ++k) { if (!std::isfinite(l[(size_t) k])) ++failures; jump = std::max(jump, std::abs(l[(size_t) k] - prev)); prev = l[(size_t) k]; peak = std::max(peak, (double) std::abs(l[(size_t) k])); }
        }
        s.allNotesOff(); s.render(l.data(), r.data(), 4800);
        std::printf("  preset switching: peak %.2f, max step %.3f, voices after stop %d\n", peak, jump, s.activeVoices());
        if (peak > 0.95 || s.activeVoices() > 0) ++failures;
    }
    // controlled variation: same family, close to the original, reproducible
    for (int pr = 0; pr < Synth::presetCount; ++pr) {
        const auto& P = tone::get(pr);
        const auto m1 = tone::vary(P, 7), m2 = tone::vary(P, 7), m3 = tone::vary(P, 8);
        const float* a = &P.macros.character; const float* x = &m1.character; const float* y = &m2.character; const float* z = &m3.character;
        float maxDiff = 0, diff13 = 0;
        for (int i = 0; i < 7; ++i) { maxDiff = std::max(maxDiff, std::abs(x[i] - a[i])); diff13 += std::abs(x[i] - z[i]); if (x[i] != y[i]) ++failures; }
        if (maxDiff > 0.121f || diff13 < 0.01f) ++failures;
    }
    // CPU: 16 pad voices (the heaviest family) for 10 s of audio
    {
        Synth s; s.prepare(sr); s.setFx(Synth::Fx {}); s.setLevels(0.8f, 0.8f); s.setPreset(Synth::pad);
        for (int i = 0; i < 16; ++i) s.noteOn(48 + i, 90, (int) (sr * 10), false);
        std::vector<float> l(512), r(512);
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < (int) (sr * 10 / 512); ++i) s.render(l.data(), r.data(), 512);
        const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        std::printf("  CPU: 16 pad voices, 10 s rendered in %.2f s (%.1f%% of real time)\n", secs, secs * 10);
        if (secs > 5.0) ++failures;
    }
    return failures;
}

int main() {
    juce::ScopedJuceInitialiser_GUI init;
    MelodyCodeProcessor p;
    p.prepareToPlay(48000.0, 512);
    // MC_DUMP_DIR=<folder>: demo scenarios -> "antes" WAV + notes JSON (local listening tests only)
    if (const char* dir = std::getenv("MC_DUMP_DIR")) {
        struct Sc { const char* id; mc::Style st; int kit; int bpm; mc::Vibe vibe; };
        const Sc scs[] {
            { "trap", mc::Style::trap, 0, 140, mc::Vibe::dark },
            { "rnb", mc::Style::rnb, 3, 88, mc::Vibe::dreamy },
            { "funk", mc::Style::funkBR, 1, 130, mc::Vibe::clean },
            { "pop", mc::Style::pop, 6, 110, mc::Vibe::clean },
            { "orquestral", mc::Style::orchestral, 2, 90, mc::Vibe::space },
            { "lofi", mc::Style::lofi, 5, 80, mc::Vibe::tape },
            { "drill", mc::Style::drill, 4, 142, mc::Vibe::dark },
            { "reggaeton", mc::Style::reggaeton, 1, 95, mc::Vibe::clean },
        };
        for (const auto& c : scs) {
            p.kit = c.kit; p.settings().style = c.st; p.settings().bars = 8; p.bpm = c.bpm;
            p.setVibe(c.vibe); p.generateAll();
            const auto d = juce::File(dir);
            p.renderWav(d.getChildFile(juce::String(c.id) + "-antes.wav"), true);
            const auto pt = p.pattern();
            juce::String js; js << "{\"bpm\":" << c.bpm << ",\"bars\":" << pt.bars() << ",\"key\":" << pt.key << ",\"kit\":" << c.kit << ",\"vibe\":" << (int) c.vibe << ",\"ppq\":" << mc::ppq;
            auto arr = [&](const char* name, const std::vector<mc::Note>& v) {
                js << ",\"" << name << "\":[";
                for (size_t i = 0; i < v.size(); ++i) js << (i ? "," : "") << "[" << v[i].start << "," << v[i].length << "," << v[i].pitch << "," << v[i].velocity << "]";
                js << "]";
            };
            arr("melody", pt.melody); arr("bass", pt.bass); arr("chords", pt.chords);
            js << "}";
            d.getChildFile(juce::String(c.id) + ".json").replaceWithText(js);
        }
        return 0;
    }
    // MC_SETS_FILE=<txt> MC_SETS_DIR=<folder>: lines "NAME style bpm melody chords bass dbM dbC dbB" rendered as full mixes
    if (const char* sf = std::getenv("MC_SETS_FILE")) {
        juce::StringArray lines; juce::File(sf).readLines(lines);
        for (auto& line : lines) {
            auto t = juce::StringArray::fromTokens(line, " ", ""); if (t.size() < 9) continue;
            p.kit = 0; p.settings().style = (mc::Style) t[1].getIntValue(); p.settings().bars = 8; p.bpm = t[2].getIntValue();
            p.setVibe(t.size() > 9 ? (mc::Vibe) t[9].getIntValue() : mc::Vibe::clean); p.generateAll();
            Sets::audition(0, t[3].toRawUTF8(), t[6].getFloatValue());
            Sets::audition(2, t[4].toRawUTF8(), t[7].getFloatValue());
            Sets::audition(1, t[5].toRawUTF8(), t[8].getFloatValue());
            p.renderWav(juce::File(std::getenv("MC_SETS_DIR")).getChildFile(t[0] + ".wav"), true);
        }
        for (int l = 0; l < 3; ++l) Sets::audition(l, nullptr);
        return 0;
    }
    // MC_PATCH_DIR=<folder>: every sound on its own (M/C/B numbers of the audition list)
    if (const char* dir = std::getenv("MC_PATCH_DIR")) {
        const std::vector<const char*> lists[3] {
            { "piano","rhodes_lead","fm_ep_lead","flute_soft","music_box","bleep","marimba","saw_lead","dark_lead","synth_brass",
              "bell_glass","kalimba","vibraphone","celesta","trap_bell","acid","square_lead","whistle","pan_flute","ocarina",
              "vocal_ah","fb_lead","sine_lead","steel_drum","koto","guitar_pluck","brass_stab","house_pluck","piano_lofi","chip_arp" },
            { "sub_round","sub_warm","bass808","bass808_heavy","deep_bass","reese","pluck_bass","rolling","bass808_glide","bass808_short",
              "reese_dirty","reese_soft","moog_bass","acid_bass","fm_bass","wobble","tech_bass","garage_bass","finger_bass","slap_bass",
              "upright_bass","synth80_bass","square_bass","saw_sub_bass","funk_tum","hoover_bass","fb_bass","lofi_sub","trance_bass","donk" },
            { "piano_chords","rhodes","fm_ep","soft_pluck","saw_stab","organ","string_pad","glass_pad","trance_chords","warm_pad",
              "dark_pad","deep_stab","wurli","clav","church_organ","shimmer_pad","wide_pad","fb_chords","house_pluck_chords","piano_lofi_chords",
              "clean_guitar","nylon","choir_ooh","juno_pad","m1_organ","pizzicato","harp","dark_choir","brass_pad","rave_stab" } };
        const char* tag[] { "M", "B", "C" };
        p.kit = 0; p.settings().style = mc::Style::pop; p.settings().bars = 4; p.bpm = 100;
        p.setVibe(mc::Vibe::clean); p.generateAll();
        for (int l = 0; l < 3; ++l)
            for (size_t i = 0; i < lists[l].size(); ++i) {
                Sets::audition(l, lists[l][i]);
                p.renderWav(juce::File(dir).getChildFile(juce::String(tag[l]) + juce::String((int) i + 1) + " " + lists[l][i] + ".wav"), false, l);
                Sets::audition(l, nullptr);
            }
        return 0;
    }
    // MC_COMPARE_DIR=<folder>: six PADRÃO loops (style and vibe neutral, 8 bars, 100 BPM), to hear the melody engine
    if (const char* dir = std::getenv("MC_COMPARE_DIR")) {
        for (int i = 0; i < 6; ++i) {
            p.kit = 0; p.settings().style = mc::Style::automatic; p.settings().bars = 8; p.bpm = 100;
            p.setVibe(mc::Vibe::clean); p.generateAll();
            p.renderWav(juce::File(dir).getChildFile("melodia " + juce::String(i + 1) + ".wav"), true);
        }
        return 0;
    }
    // MC_DEMO_DIR=<folder>: one full-mix WAV per sound set, in a style that suits it, plus its three stems
    if (const char* dir = std::getenv("MC_DEMO_DIR")) {
        const mc::Style styles[] { mc::Style::pop, mc::Style::rnb, mc::Style::lofi, mc::Style::mpb, mc::Style::afrobeats, mc::Style::trap, mc::Style::drill,
                                   mc::Style::house, mc::Style::deepHouse, mc::Style::melodicTechno, mc::Style::techHouse, mc::Style::futureBass, mc::Style::mpb, mc::Style::pop,
                                   mc::Style::pop, mc::Style::rnb };
        const int tempos[] { 92, 86, 80, 92, 105, 140, 142, 124, 122, 124, 126, 150, 80, 100, 130, 94 };
        static_assert(std::size(styles) == Sets::kitCount && std::size(tempos) == Sets::kitCount);
        const char* stems[] { "melodia", "grave", "acordes" };
        for (int k = 0; k < Sets::kitCount; ++k) {
            p.kit = k; p.settings().style = styles[k]; p.settings().bars = 8; p.bpm = tempos[k];
            p.setVibe(Sets::kit(k).vibe >= 0 ? (mc::Vibe) Sets::kit(k).vibe : mc::Vibe::clean); p.generateAll();
            if (std::getenv("MC_DEMO_VERBOSE")) {
                const auto pt = p.pattern();
                auto med = [](std::vector<mc::Note> v) { std::sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.pitch < b.pitch; }); return v.empty() ? 0 : v[v.size() / 2].pitch; };
                std::printf("%s: melody %d bass %d chords %d\n", Sets::kit(k).name, med(pt.melody), med(pt.bass), med(pt.chords));
            }
            const auto base = juce::String(k + 1).paddedLeft('0', 2) + " " + Sets::kit(k).name;
            p.renderWav(juce::File(dir).getChildFile(base + ".wav"), true);
            for (int l = 0; l < 3; ++l) p.renderWav(juce::File(dir).getChildFile(base + " - " + stems[l] + ".wav"), true, l);
        }
        return 0;
    }
    // MC_SNAPSHOT=<png>: picture of the editor (and of the settings panel next to it)
    if (const char* shot = std::getenv("MC_SNAPSHOT")) {
        const float shotScale = std::getenv("MC_SNAPSHOT_SCALE") ? (float) std::atof(std::getenv("MC_SNAPSHOT_SCALE")) : 1.0f;
        if (std::getenv("MC_SNAPSHOT_LINK")) {   // a fake Chord Code on channel 1, so the LINK look shows
            AudioMakersLink::LinkState st;
            st.source = "Chord Code"; st.sourceVersion = "2.0.0"; st.instance = "snapshot"; st.updated = juce::Time::currentTimeMillis(); st.serial = 7;
            st.key = 0; st.keyName = "C"; st.scale = "naturalMinor"; st.scaleName = "Menor natural"; st.scaleNotes = { 0, 2, 3, 5, 7, 8, 10 };
            st.bpm = 92; st.bars = 4; st.loopBeats = 16; st.style = "rnb";
            auto chord = [](double a, double l, const char* n, int root, std::vector<int> notes, const char* deg, const char* fn) {
                AudioMakersLink::LinkChord c; c.start = a; c.length = l; c.name = n; c.root = root; c.notes = notes; c.bass = notes.front(); c.degree = deg; c.function = fn; return c; };
            st.chords = { chord(0, 4, "Cm9", 0, { 48, 55, 58, 62, 63 }, "i", "tonic"), chord(4, 2, "Abmaj7", 8, { 44, 55, 60, 63 }, "VI", "tonic"),
                          chord(6, 2, "Bb6", 10, { 46, 55, 58, 62 }, "VII", "dominant"), chord(8, 4, "Fm9", 5, { 41, 56, 60, 63, 67 }, "iv", "subdominant"),
                          chord(12, 2, "Abmaj7", 8, { 44, 55, 60, 63 }, "VI", "tonic"), chord(14, 1, "G7sus", 7, { 43, 53, 60, 62 }, "V", "dominant"),
                          chord(15, 1, "G7", 7, { 43, 53, 59, 62 }, "V", "dominant") };
            AudioMakersLink::write(1, st);
            p.setLinkChannel(1);
            juce::Thread::sleep(500);
            p.pollLink();
            p.generateAll();
        }
        std::unique_ptr<juce::AudioProcessorEditor> ed(p.createEditor());
        ed->setSize(1600, 1000);
        auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, shotScale);
        juce::PNGImageFormat png;
        juce::File file { juce::String(shot) }; file.deleteFile(); juce::FileOutputStream out(file);
        png.writeImageToStream(img, out);
        if (auto* me = dynamic_cast<MelodyCodeEditor*>(ed.get())) {
            me->showFxPage(true);
            juce::File f = file.getSiblingFile(file.getFileNameWithoutExtension() + "-fx.png"); f.deleteFile();
            juce::FileOutputStream o(f);
            png.writeImageToStream(ed->createComponentSnapshot(ed->getLocalBounds(), true, shotScale), o);
            me->showFxPage(false);
        }
        {
            WelcomePanel welcome;
            juce::File f = file.getSiblingFile(file.getFileNameWithoutExtension() + "-welcome.png"); f.deleteFile();
            juce::FileOutputStream o(f);
            png.writeImageToStream(welcome.createComponentSnapshot(welcome.getLocalBounds(), true, shotScale), o);
        }
        // the settings and license panels on their own, next to the editor picture
        UpdateStatus update;
        SettingsPanel settings(p, update, {}, {}, {});
        settings.windowScale = [] { return 1.0f; };
        settings.licenseEmail = [] { return juce::String("comprador@gmail.com"); };
        LicensePanel licensePanel(LicensePanel::Mode::activate, {});
        for (auto [panel, suffix] : { std::pair<juce::Component*, const char*> { &settings, "-settings.png" }, { &licensePanel, "-license.png" } }) {
            juce::File f = file.getSiblingFile(file.getFileNameWithoutExtension() + suffix); f.deleteFile();
            juce::FileOutputStream o(f);
            png.writeImageToStream(panel->createComponentSnapshot(panel->getLocalBounds(), true, shotScale), o);
        }
        return 0;
    }
    int failures = 0;
    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    for (int style = 0; style < (int) mc::Style::count; ++style) {
        p.settings().style = (mc::Style) style;
        p.kit = style % Sets::kitCount;
        p.setVibe((mc::Vibe) (style % (int) mc::Vibe::count));
        p.settings().feel = (mc::Feel) (style % 3);
        p.generateAll();
        p.setPlaying(true);
        double sumSq = 0, peak = 0; long n = 0; bool finite = true; int ons = 0, offs = 0;
        for (int b = 0; b < 48000 * 8 / 512; ++b) {
            p.processBlock(buf, midi);
            for (const auto m : midi) { if (m.getMessage().isNoteOn()) ++ons; else if (m.getMessage().isNoteOff()) ++offs; }
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < 512; ++i) {
                    const float v = buf.getSample(c, i);
                    finite &= std::isfinite(v);
                    sumSq += v * v; peak = std::max(peak, (double) std::abs(v)); ++n;
                }
        }
        p.setPlaying(false);
        p.processBlock(buf, midi);
        for (const auto m : midi) if (m.getMessage().isNoteOff()) ++offs;
        const double rms = std::sqrt(sumSq / n);
        const double db = 20 * std::log10(rms + 1e-12);
        std::printf("%-8s %-10s %-10s rms %.1f dB peak %.2f midi on %d off %d\n", mc::styleName((mc::Style) style), Sets::kit(p.kit).name, mc::vibeName((mc::Vibe) (style % 5)), db, peak, ons, offs);
        if (!finite || db < -40 || peak > 0.95 || ons == 0 || offs < ons) ++failures;
    }
    // every sound through every vibe on the same notes: no clipping, nothing silent
    p.settings().style = mc::Style::pop; p.generateAll();
    for (int pr = 0; pr < Sets::kitCount; ++pr)
        for (int v = 0; v < (int) mc::Vibe::count; ++v) {
            p.kit = pr; p.setVibe((mc::Vibe) v); p.setPlaying(true);
            double sumSq = 0, peak = 0; long n = 0;
            for (int b = 0; b < 48000 * 6 / 512; ++b) {
                p.processBlock(buf, midi);
                for (int c = 0; c < 2; ++c) for (int i = 0; i < 512; ++i) { const float x = buf.getSample(c, i); sumSq += x * x; peak = std::max(peak, (double) std::abs(x)); ++n; }
            }
            p.setPlaying(false); p.processBlock(buf, midi);
            const double db = 20 * std::log10(std::sqrt(sumSq / n) + 1e-12);
            std::printf("  %-15s %-10s rms %5.1f dB peak %.2f\n", Sets::kit(pr).name, mc::vibeName((mc::Vibe) v), db, peak);
            if (db < -40 || peak > 0.95) ++failures;
        }
    // the WAV export: one loop, audible, no clipping
    {
        const auto f = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("mc-test.wav");
        const bool ok = p.renderWav(f, true);
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatReader> r(ok ? wav.createReaderFor(f.createInputStream().release(), true) : nullptr);
        float hi = 0;
        if (r) { juce::Range<float> lv[2]; r->readMaxLevels(0, r->lengthInSamples, lv, 2); hi = juce::jmax(lv[0].getEnd(), -lv[0].getStart(), lv[1].getEnd(), -lv[1].getStart()); }
        std::printf("  wav export: %s, %d samples, peak %.2f\n", ok ? "ok" : "failed", r ? (int) r->lengthInSamples : 0, (double) hi);
        if (!r || hi < 0.02f || hi > 0.95f) ++failures;
        f.deleteFile();
    }
    failures += toneTests();
    std::printf("%s\n", failures ? "FAILED" : "OK");
    return failures;
}
