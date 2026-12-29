#include "PluginProcessor.h"
#include <map>
#include "PluginEditor.h"

MelodyCodeProcessor::MelodyCodeProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)) {
    current.densityLevel = current.registerLevel = current.leapLevel = current.repeatLevel = 2;
    publish(engine.generate(current));
    startTimer(400);   // LINK: the channel file is read on the message thread
}

namespace {
// The Vibe is the sound's aesthetic: tone, space, saturation and tape. It never touches the notes.
Synth::Fx fxFor(mc::Vibe v) {
    Synth::Fx f;
    switch (v) {
        case mc::Vibe::standard:   // PADRÃO: the plain sound, same as LIMPO
        case mc::Vibe::clean:   // close and clear: a small room, a light echo
            f.lowpass = 8000; f.chorus = 0.15f; f.delayMix = 0.08f; f.delayBeats = 0.75f; f.delayFeedback = 0.25f;
            f.reverbMix = 0.18f; f.reverbTime = 1.1f; f.reverbDamp = 0.35f; f.preDelayMs = 8; break;
        case mc::Vibe::dreamy:  // wide and soft: chorus, shimmer, a long bright hall
            f.lowpass = 6500; f.chorus = 0.55f; f.octaveUp = 0.35f; f.delayMix = 0.18f; f.delayBeats = 0.75f; f.delayFeedback = 0.4f;
            f.reverbMix = 0.45f; f.reverbTime = 4.0f; f.reverbDamp = 0.25f; f.preDelayMs = 30; break;
        case mc::Vibe::dark:    // filtered and heavy: low-pass, warm drive, a dark long space
            f.lowpass = 2600; f.highpass = 40; f.drive = 0.35f; f.chorus = 0.2f; f.delayMix = 0.14f; f.delayBeats = 1.0f; f.delayFeedback = 0.35f;
            f.reverbMix = 0.35f; f.reverbTime = 3.5f; f.reverbDamp = 0.7f; f.preDelayMs = 20; break;
        case mc::Vibe::tape:    // lo-fi: wow and flutter, reduced bits, rolled-off highs and lows, saturation
            f.lowpass = 4800; f.highpass = 160; f.drive = 0.3f; f.tape = 0.7f; f.chorus = 0.1f; f.delayMix = 0.1f; f.delayBeats = 0.5f; f.delayFeedback = 0.3f;
            f.reverbMix = 0.22f; f.reverbTime = 1.8f; f.reverbDamp = 0.6f; f.preDelayMs = 12; break;
        case mc::Vibe::space:   // huge: ping-pong echoes and a very long reverb
            f.lowpass = 7000; f.chorus = 0.35f; f.octaveUp = 0.15f; f.delayMix = 0.34f; f.delayBeats = 0.75f; f.delayFeedback = 0.5f;
            f.reverbMix = 0.5f; f.reverbTime = 6.5f; f.reverbDamp = 0.35f; f.preDelayMs = 45; break;
        default: break;
    }
    return f;
}
// what the sets need from a pattern: the median pitch of each layer (melody, bass, chords)...
std::array<int, 3> layerCenters(const mc::Pattern& p) {
    auto median = [](const std::vector<mc::Note>& v) {
        if (v.empty()) return 0;
        std::vector<int> x; x.reserve(v.size());
        for (const auto& n : v) x.push_back(n.pitch);
        std::nth_element(x.begin(), x.begin() + (long) x.size() / 2, x.end());
        return x[x.size() / 2];
    };
    return { median(p.melody), median(p.bass), median(p.chords) };
}
// ...and, for bowed or airy chord sounds, one held chord per change: the first hit's notes, held to the next change
std::vector<mc::Note> heldChords(const mc::Pattern& p) {
    std::map<int, std::vector<mc::Note>> byChord;
    for (const auto& n : p.chords) byChord[p.chordIndexAt(n.start)].push_back(n);
    std::vector<int> firsts;
    for (auto& [ci, notes] : byChord) {
        int first = notes.front().start;
        for (const auto& n : notes) first = std::min(first, n.start);
        firsts.push_back(first);
    }
    std::vector<mc::Note> out;
    size_t k = 0;
    for (auto& [ci, notes] : byChord) {
        const int first = firsts[k], end = k + 1 < firsts.size() ? firsts[k + 1] : p.lengthTicks();
        for (const auto& n : notes)
            if (n.start == first) out.push_back({ first, std::max(1, end - first), n.pitch, n.velocity });
        ++k;
    }
    return out;
}
// ...and, for stab one-shots tuned to a chord, one note per hit: the chord's root, in the octave nearest the
// chords' median so the line keeps the chords' center (the sets then moves it by octaves like any line)
std::vector<mc::Note> rootChords(const mc::Pattern& p) {
    const int mid = layerCenters(p)[2];
    std::map<int, mc::Note> byStart;
    for (const auto& n : p.chords)
        if (! byStart.count(n.start)) byStart[n.start] = n;
    std::vector<mc::Note> out;
    for (auto [start, n] : byStart) {
        const int root = ((p.chordAt(start).root % 12) + 12) % 12;
        n.pitch = root + 12 * (int) std::lround((mid - root) / 12.0);
        out.push_back(n);
    }
    return out;
}
const char* keyNames[] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
}

bool MelodyCodeProcessor::isBusesLayoutSupported(const BusesLayout& l) const {
    return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void MelodyCodeProcessor::prepareToPlay(double rate, int) {
    sr = rate;
    synth.prepare(rate);
    midiOffs.clear();
    midiOffs.reserve(256);
    events.reserve(1024);
}

mc::Pattern MelodyCodeProcessor::pattern() const { return shown; }


void MelodyCodeProcessor::publish(mc::Pattern p, bool addHistory, bool restart) {
    current = p.settings;
    soundVibe = (int) p.settings.vibe;
    shown = p;
    {
        p = playable(p);
        auto held = heldChords(p);
        auto roots = rootChords(p);
        const auto centers = layerCenters(p);
        const juce::SpinLock::ScopedLockType sl(patternLock);
        audioPattern = std::move(p);
        audioHeldChords = std::move(held);
        audioRootChords = std::move(roots);
        audioCenters = centers;
    }
    edited = false;
    // a new pattern starts from the top when the preview is running (Ed, 22/11); manual note edits keep the position
    if (restart && playing.load()) resetPosition = true;
    if (addHistory) {
        history.insert(history.begin(), shown);
        if (history.size() > 30) history.pop_back();
    }
    sendChangeMessage();
}

void MelodyCodeProcessor::generateAll() {
    mc::Pattern p;
    if (linkDrives()) p = engine.newMelody(fromLink(current), current);
    else if (anyPhraseLocked() && shown.bars() == current.bars) p = engine.newMelody(shown, current);   // locked phrases need their chords
    else p = engine.generate(current);
    resetPhrases();
    publish(withLocks(std::move(p)));
}
void MelodyCodeProcessor::applySettings() { generateAll(); }
void MelodyCodeProcessor::newMelody() { resetPhrases(); publish(withLocks(engine.newMelody(shown, current))); }
void MelodyCodeProcessor::setVibe(mc::Vibe v) {
    current.vibe = v;
    shown.settings.vibe = v;
    soundVibe = (int) v;
    sendChangeMessage();
}
void MelodyCodeProcessor::variation() { publish(withLocks(engine.variation(shown))); }
void MelodyCodeProcessor::setMelody(std::vector<mc::Note> notes) {
    std::sort(notes.begin(), notes.end(), [](const mc::Note& a, const mc::Note& b) { return a.start < b.start; });
    auto p = shown;
    p.melody = std::move(notes);
    publish(std::move(p), false, false);
    edited = true;
}

juce::String MelodyCodeProcessor::historyLabel(int i) const {
    const auto& p = history[(size_t) i];
    juce::StringArray names;
    for (int c = 0; c < p.bars(); ++c) names.add(p.progression.chords[(size_t) c].name);
    return "#" + juce::String((int) history.size() - i) + "  " + juce::String::fromUTF8(mc::styleName(p.style)) + "  " + keyNames[p.key] + " "
         + juce::String::fromUTF8(ccp::scaleName(p.scale)) + "  " + names.joinIntoString(" - ");
}
void MelodyCodeProcessor::restoreHistory(int i) {
    if (i >= 0 && i < (int) history.size()) { auto p = history[(size_t) i]; p.settings.vibe = current.vibe; publish(std::move(p), false); }
}

void MelodyCodeProcessor::setPlaying(bool on) {
    resetPosition = true;
    playing = on;
    if (!on) playhead = -1.0;
    sendChangeMessage();
}

void MelodyCodeProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals noDenormals;
    midi.clear();
    buffer.clear();
    const int n = buffer.getNumSamples();
    const bool sendMidi = midiOut.load();
    if (resetPosition.exchange(false)) { position = 0.0; synth.allNotesOff(); }
    if (const double to = seekTo.exchange(-1.0); to >= 0.0) { position = to; synth.allNotesOff(); }
    if (fxDirty.load()) {
        const juce::SpinLock::ScopedTryLockType fl(fxLock);
        if (fl.isLocked()) { audioFx = fx; fxDirty = false; }
    }

    // transport: with sync on and the DAW playing, the loop follows the DAW's bar position and tempo
    double tempo = bpm;
    std::optional<double> hostPpq;
    bool host = false;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition(); pos && pos->getIsPlaying()) {
            if (auto b = pos->getBpm()) tempo = *b;
            if (syncToHost.load()) { host = true; if (auto q = pos->getPpqPosition()) hostPpq = *q; }
        }
    hostPlaying = host;
    const bool running = host || playing.load();
    const double samplesPerTick = sr * 60.0 / tempo / mc::ppq;

    auto flushOffs = [&](int at) {
        for (auto& o : midiOffs) midi.addEvent(juce::MidiMessage::noteOff(o.channel, o.pitch), at);
        midiOffs.clear();
    };
    if (wasRunning && !running) {
        synth.allNotesOff();
        flushOffs(0);
        for (int ch = 1; ch <= 3; ++ch) midi.addEvent(juce::MidiMessage::allNotesOff(ch), 0);
        playhead = -1.0;
    }
    wasRunning = running;

    synth.setKit(kit);
    synth.setFx(fxFor((mc::Vibe) soundVibe.load()));
    {
        const bool anySolo = solo[0] || solo[1] || solo[2];
        auto level = [&](int k, float v) { return (anySolo ? solo[(size_t) k] : !mute[(size_t) k]) ? v : 0.0f; };
        synth.setLevels(bassToBassCode.load() ? 0.0f : level(1, bassLevel), level(0, melodyLevel), level(2, chordLevel));
    }
    synth.setChains(audioFx, masterDb.load());
    synth.setTempo(tempo);

    events.clear();   // reserved in prepareToPlay: no allocation on the audio thread
    if (const int a = pendingAudition.exchange(-1); a >= 0)
        events.push_back(BlockEvent {0, {0, (int) (mc::step * 2), a, 100}, false, 0});

    if (running) {
        const juce::SpinLock::ScopedTryLockType sl(patternLock);
        if (sl.isLocked() && audioPattern.lengthTicks() > 0) {
            const double len = audioPattern.lengthTicks();
            if (host && hostPpq) {
                const double t = std::fmod(*hostPpq * mc::ppq, len);
                position = t < 0 ? t + len : t;
            }
            const double from = position, to = position + n / samplesPerTick;
            synth.setCenters(audioCenters[0], audioCenters[1], audioCenters[2]);
            auto collect = [&](const std::vector<mc::Note>& notes, int layer) {
                const bool sub = layer == 1;
                for (const auto& note : notes)
                    for (double base : { 0.0, len }) {
                        const double t = note.start + base;
                        if (t >= from && t < to)
                            events.push_back(BlockEvent { (int) ((t - from) * samplesPerTick), note, sub, layer });
                    }
            };
            collect(audioPattern.bass, 1);
            const auto& k = Sets::kit(kit);
            collect(k.sustainChords ? audioHeldChords : k.rootChords ? audioRootChords : audioPattern.chords, 2);
            collect(audioPattern.melody, 0);
            position = to;
            if (position >= len) {
                position -= len;
                if (!loop.load() && !host) {   // LOOP off: the preview ends with the loop
                    events.erase(std::remove_if(events.begin(), events.end(), [&](const BlockEvent& e) { return e.offset >= (int) ((len - from) * samplesPerTick); }), events.end());
                    playing = false;
                    position = 0.0;
                }
            }
            playhead = playing.load() || host ? position : -1.0;
        }
    }
    std::sort(events.begin(), events.end(), [](const BlockEvent& a, const BlockEvent& b) { return a.offset < b.offset; });

    // MIDI out: note-offs that fall in this block first, then the new notes
    if (sendMidi) {
        for (auto it = midiOffs.begin(); it != midiOffs.end();) {
            if (it->samplesLeft < n) { midi.addEvent(juce::MidiMessage::noteOff(it->channel, it->pitch), juce::jmax(0, (int) it->samplesLeft)); it = midiOffs.erase(it); }
            else { it->samplesLeft -= n; ++it; }
        }
    } else if (!midiOffs.empty()) flushOffs(0);

    auto* l = buffer.getWritePointer(0);
    auto* r = buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : l;
    int done = 0;
    for (const auto& e : events) {
        const int at = juce::jlimit(0, n - 1, e.offset);
        if (at > done) { synth.render(l + done, r + done, at - done); done = at; }
        const int lenSamples = (int) (e.note.length * samplesPerTick);
        // chords sit under the melody: same instrument, softer
        synth.noteOn(e.note.pitch, e.layer == 2 ? e.note.velocity * 3 / 5 : e.note.velocity, lenSamples, e.sub, e.layer);
        if (sendMidi && running) {
            const int ch = e.sub ? 2 : e.layer == 2 ? 3 : 1;
            for (auto it = midiOffs.begin(); it != midiOffs.end(); ++it)   // retrigger: close the old note first
                if (it->pitch == e.note.pitch && it->channel == ch) { midi.addEvent(juce::MidiMessage::noteOff(ch, it->pitch), at); midiOffs.erase(it); break; }
            midi.addEvent(juce::MidiMessage::noteOn(ch, e.note.pitch, (juce::uint8) juce::jlimit(1, 127, e.note.velocity)), at);
            const double end = at + juce::jmax(1, lenSamples);
            if (end < n) midi.addEvent(juce::MidiMessage::noteOff(ch, e.note.pitch), (int) end);
            else midiOffs.push_back({ e.note.pitch, ch, end - n });
        }
    }
    if (done < n) synth.render(l + done, r + done, n - done);
}

bool MelodyCodeProcessor::renderWav(const juce::File& file, bool allLayers, int onlyLayer) {
    const auto p = playable(shown);
    const double rate = 44100.0, tempo = bpm;
    const double samplesPerTick = rate * 60.0 / tempo / mc::ppq;
    const int loopLen = (int) std::round(p.lengthTicks() * samplesPerTick);
    if (loopLen <= 0) return false;
    Synth s;
    s.prepare(rate);
    s.setKit(kit);
    s.setFx(fxFor(p.settings.vibe));
    s.setLevels(bassLevel, melodyLevel, chordLevel);
    {
        const juce::SpinLock::ScopedLockType fl(fxLock);
        s.setChains(fx, masterDb.load());
    }
    s.setTempo(tempo);
    const auto centers = layerCenters(p);
    s.setCenters(centers[0], centers[1], centers[2]);
    const auto held = heldChords(p), roots = rootChords(p);
    const auto& k = Sets::kit(kit);
    struct Ev { int at; mc::Note note; int layer; };
    std::vector<Ev> evs;
    for (int pass = 0; pass < 2; ++pass) {   // play the loop twice and keep the second: its start carries the first pass's tail
        auto add = [&](const std::vector<mc::Note>& notes, int layer) {
            if (onlyLayer >= 0 && layer != onlyLayer) return;
            for (const auto& n : notes) evs.push_back({ pass * loopLen + (int) (n.start * samplesPerTick), n, layer });
        };
        add(p.melody, 0);
        if (allLayers || onlyLayer >= 0) { add(p.bass, 1); add(k.sustainChords ? held : k.rootChords ? roots : p.chords, 2); }
    }
    std::sort(evs.begin(), evs.end(), [](const Ev& a, const Ev& b) { return a.at < b.at; });
    juce::AudioBuffer<float> buf(2, loopLen * 2);
    buf.clear();
    int done = 0;
    auto run = [&](int to) { if (to > done) { s.render(buf.getWritePointer(0, done), buf.getWritePointer(1, done), to - done); done = to; } };
    for (const auto& e : evs) {
        run(juce::jmin(e.at, loopLen * 2));
        s.noteOn(e.note.pitch, e.layer == 2 ? e.note.velocity * 3 / 5 : e.note.velocity, (int) (e.note.length * samplesPerTick), e.layer == 1, e.layer);
    }
    run(loopLen * 2);
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> out(file.createOutputStream().release());
    if (!out) return false;
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> w(wav.createWriterFor(out.get(), rate, 2, 24, {}, 0));
    if (!w) return false;
    out.release();
    return w->writeFromAudioSampleBuffer(buf, loopLen, loopLen);
}


// ---------------------------------------------------------------- Melody Code 2.0: phrases
namespace {
bool isStrong(int tick) { return tick % mc::ppq == 0; }
int wrap12i(int x) { return ((x % 12) + 12) % 12; }
}

mc::Pattern MelodyCodeProcessor::playable(const mc::Pattern& p) const {
    const int h = p.settings.humanize;
    if (h <= 0) return p;
    auto out = p;
    out.melody = mc::humanized(p.melody, h, p.seed + 1);
    out.bass = mc::humanized(p.bass, h, p.seed + 2);
    out.chords = mc::humanized(p.chords, h, p.seed + 3);
    return out;
}

int MelodyCodeProcessor::phraseCount() const { const int b = shown.bars(); return b <= 2 ? 2 : b / 2; }

std::pair<int, int> MelodyCodeProcessor::phraseRange(int i) const {
    const int n = phraseCount(), len = shown.lengthTicks() / juce::jmax(1, n);
    i = juce::jlimit(0, n - 1, i);
    return { i * len, (i + 1) * len };
}

int MelodyCodeProcessor::phraseAt(int tick) const {
    for (int i = 0; i < phraseCount(); ++i) if (tick < phraseRange(i).second) return i;
    return phraseCount() - 1;
}

std::vector<int> MelodyCodeProcessor::phraseNotes(int i) const {
    const auto [a, b] = phraseRange(i);
    std::vector<int> out;
    for (int k = 0; k < (int) shown.melody.size(); ++k)
        if (shown.melody[(size_t) k].start >= a && shown.melody[(size_t) k].start < b) out.push_back(k);
    std::sort(out.begin(), out.end(), [&](int x, int y) { return shown.melody[(size_t) x].start < shown.melody[(size_t) y].start; });
    return out;
}

void MelodyCodeProcessor::resetPhrases() {
    for (int i = 0; i < 8; ++i)
        if (!phrases[(size_t) i].locked) phrases[(size_t) i] = Phrase { i % 2, -1, 0, false };
}

bool MelodyCodeProcessor::anyPhraseLocked() const {
    for (int i = 0; i < phraseCount(); ++i) if (phrases[(size_t) i].locked) return true;
    return false;
}

mc::Pattern MelodyCodeProcessor::withLocks(mc::Pattern p) const {
    if (!anyPhraseLocked() || p.bars() != shown.bars()) return p;
    for (int i = 0; i < phraseCount(); ++i) {
        if (!phrases[(size_t) i].locked) continue;
        const auto [a, b] = phraseRange(i);
        p.melody.erase(std::remove_if(p.melody.begin(), p.melody.end(), [&](const mc::Note& n) { return n.start >= a && n.start < b; }), p.melody.end());
        for (const auto& n : shown.melody) if (n.start >= a && n.start < b) p.melody.push_back(n);
    }
    std::sort(p.melody.begin(), p.melody.end(), [](const mc::Note& x, const mc::Note& y) { return x.start < y.start; });
    return p;
}

void MelodyCodeProcessor::replacePhrase(int i, std::vector<mc::Note> notes) {
    const auto [a, b] = phraseRange(i);
    auto p = shown;
    p.melody.erase(std::remove_if(p.melody.begin(), p.melody.end(), [&](const mc::Note& n) { return n.start >= a && n.start < b; }), p.melody.end());
    for (auto n : notes) {
        if (n.start < a || n.start >= b) continue;
        n.length = juce::jlimit(mc::step / 2, b - n.start, n.length);
        n.pitch = juce::jlimit(24, 108, n.pitch);
        p.melody.push_back(n);
    }
    std::sort(p.melody.begin(), p.melody.end(), [](const mc::Note& x, const mc::Note& y) { return x.start < y.start; });
    publish(std::move(p), true, false);
    edited = true;
}

int MelodyCodeProcessor::fitPitch(int pitch, int tick) const {
    const auto sn = ccp::HarmonyEngine::scaleNotes(shown.key, shown.scale);
    std::vector<int> pcs;
    if (isStrong(tick)) pcs = mc::Engine::chordPitchClasses(shown.chordAt(tick));
    if (pcs.empty()) for (int x : sn) pcs.push_back(wrap12i(x));
    for (int d = 0; d < 12; ++d)
        for (int sgn : { 1, -1 }) {
            const int c = pitch + d * sgn;
            if (std::find(pcs.begin(), pcs.end(), wrap12i(c)) != pcs.end()) return c;
        }
    return pitch;
}

void MelodyCodeProcessor::regeneratePhrase(int i) {
    auto q = engine.newMelody(shown, current);
    replacePhrase(i, q.melody);
}

void MelodyCodeProcessor::setPhraseEnding(int i, int ending) {
    auto idx = phraseNotes(i);
    phrases[(size_t) juce::jlimit(0, 7, i)].ending = ending;
    if (idx.empty()) { sendChangeMessage(); return; }
    const auto sn = ccp::HarmonyEngine::scaleNotes(shown.key, shown.scale);
    const int degree = ending == 0 ? 0 : ending == 1 ? 2 : ending == 2 ? 4 : 1;
    const int pc = wrap12i(sn[(size_t) degree]);
    std::vector<mc::Note> notes;
    for (int k : idx) notes.push_back(shown.melody[(size_t) k]);
    auto& last = notes.back();
    int best = last.pitch;
    for (int d = 0; d < 12; ++d) {
        if (wrap12i(last.pitch - d) == pc) { best = last.pitch - d; break; }
        if (wrap12i(last.pitch + d) == pc) { best = last.pitch + d; break; }
    }
    last.pitch = best;
    replacePhrase(i, notes);
}

void MelodyCodeProcessor::setPhraseOctave(int i, int octave) {
    auto& ph = phrases[(size_t) juce::jlimit(0, 7, i)];
    const int delta = (juce::jlimit(-1, 1, octave) - ph.octave) * 12;
    ph.octave = juce::jlimit(-1, 1, octave);
    std::vector<mc::Note> notes;
    for (int k : phraseNotes(i)) { auto n = shown.melody[(size_t) k]; n.pitch += delta; notes.push_back(n); }
    replacePhrase(i, notes);
}

void MelodyCodeProcessor::setPhraseRole(int i, int role) {
    i = juce::jlimit(0, 7, i);
    phrases[(size_t) i].role = role;
    if (role == 2) { phraseEcho(i); phrases[(size_t) i].role = 2; return; }
    if (role == 3) {   // FINAL: lands on the tonic and holds it to the end of the phrase
        setPhraseEnding(i, 0);
        auto idx = phraseNotes(i);
        if (idx.empty()) return;
        std::vector<mc::Note> notes;
        for (int k : idx) notes.push_back(shown.melody[(size_t) k]);
        notes.back().length = phraseRange(i).second - notes.back().start;
        replacePhrase(i, notes);
        phrases[(size_t) i].role = 3; phrases[(size_t) i].ending = 0;
        return;
    }
    setPhraseEnding(i, role == 0 ? 3 : 0);   // PERGUNTA stays open, RESPOSTA resolves
    phrases[(size_t) i].role = role;
}

void MelodyCodeProcessor::phraseEcho(int i) {
    const auto [a, b] = phraseRange(i);
    std::vector<mc::Note> notes;
    if (i == 0) {   // the first phrase as a hook: its first half twice
        const int half = (b - a) / 2;
        for (int k : phraseNotes(0)) {
            const auto& n = shown.melody[(size_t) k];
            if (n.start - a < half) { notes.push_back(n); auto m = n; m.start += half; notes.push_back(m); }
        }
    } else {
        const auto [a0, b0] = phraseRange(0);
        for (int k : phraseNotes(0)) { auto n = shown.melody[(size_t) k]; n.start += a - a0; notes.push_back(n); }
    }
    for (auto& n : notes) if (isStrong(n.start)) n.pitch = fitPitch(n.pitch, n.start);   // the same idea, fitted to these chords
    replacePhrase(i, notes);
}

void MelodyCodeProcessor::phraseSameRhythm(int i) {
    const auto q = engine.newMelody(shown, current).melody;
    std::vector<mc::Note> notes;
    const auto [a, b] = phraseRange(i);
    for (int k : phraseNotes(i)) {
        auto n = shown.melody[(size_t) k];
        int best = -1, dist = 1 << 30;
        for (int j = 0; j < (int) q.size(); ++j)
            if (q[(size_t) j].start >= a && q[(size_t) j].start < b && std::abs(q[(size_t) j].start - n.start) < dist) { dist = std::abs(q[(size_t) j].start - n.start); best = j; }
        if (best >= 0) n.pitch = fitPitch(q[(size_t) best].pitch, n.start);
        notes.push_back(n);
    }
    replacePhrase(i, notes);
}

void MelodyCodeProcessor::phraseSimpler(int i) {
    std::vector<mc::Note> notes;
    for (int k : phraseNotes(i)) notes.push_back(shown.melody[(size_t) k]);
    if (notes.size() <= 2) return;
    // drop the weakest notes (off the eighth grid, short) until about a third is gone; the note before holds longer
    const size_t target = std::max<size_t>(2, notes.size() * 2 / 3);
    while (notes.size() > target) {
        int worst = -1, worstScore = 1 << 30;
        for (int k = 1; k + 1 < (int) notes.size(); ++k) {
            const auto& n = notes[(size_t) k];
            const int score = (n.start % mc::ppq == 0 ? 4000 : n.start % (mc::ppq / 2) == 0 ? 2000 : 0) + n.length;
            if (score < worstScore) { worstScore = score; worst = k; }
        }
        if (worst < 0) break;
        notes[(size_t) worst - 1].length = notes[(size_t) worst].start + notes[(size_t) worst].length - notes[(size_t) worst - 1].start;
        notes.erase(notes.begin() + worst);
    }
    replacePhrase(i, notes);
}

void MelodyCodeProcessor::setPhraseShape(int i, int shape) {
    std::vector<mc::Note> notes;
    for (int k : phraseNotes(i)) notes.push_back(shown.melody[(size_t) k]);
    if (notes.empty()) return;
    int lo = 127, hi = 0;
    for (auto& n : notes) { lo = std::min(lo, n.pitch); hi = std::max(hi, n.pitch); }
    if (hi - lo < 7) { const int c = (lo + hi) / 2; lo = c - 4; hi = c + 4; }
    const auto [a, b] = phraseRange(i);
    for (auto& n : notes) {
        const double t = (double) (n.start - a) / (double) juce::jmax(1, b - a);
        const double pi = 3.14159265358979;
        const double f = shape == 0 ? t : shape == 1 ? 1.0 - t : shape == 2 ? std::sin(pi * t) : shape == 3 ? 1.0 - std::sin(pi * t) : 0.5;
        n.pitch = fitPitch((int) std::lround(lo + f * (hi - lo)), n.start);
    }
    replacePhrase(i, notes);
}

void MelodyCodeProcessor::setPhraseRoute(int i, const std::vector<int>& pitches) {
    std::vector<mc::Note> notes;
    const auto idx = phraseNotes(i);
    for (size_t k = 0; k < idx.size(); ++k) {
        auto n = shown.melody[(size_t) idx[k]];
        if (k < pitches.size()) n.pitch = pitches[k];
        notes.push_back(n);
    }
    replacePhrase(i, notes);
}

void MelodyCodeProcessor::togglePhraseLock(int i) {
    auto& ph = phrases[(size_t) juce::jlimit(0, 7, i)];
    ph.locked = !ph.locked;
    sendChangeMessage();
}

void MelodyCodeProcessor::setHumanize(int level) {
    current.humanize = juce::jlimit(0, 4, level);
    auto p = shown;
    p.settings.humanize = current.humanize;
    publish(std::move(p), false, false);
}

void MelodyCodeProcessor::randomize() {
    juce::Random r;
    current.style = (mc::Style) (1 + r.nextInt((int) mc::Style::count - 1));
    current.vibe = (mc::Vibe) r.nextInt((int) mc::Vibe::count);
    current.feel = (mc::Feel) r.nextInt(3);
    current.densityLevel = 1 + r.nextInt(3); current.registerLevel = 1 + r.nextInt(3);
    current.leapLevel = 1 + r.nextInt(3); current.repeatLevel = 1 + r.nextInt(3);
    current.density = current.densityLevel <= 1 ? mc::Density::low : current.densityLevel == 2 ? mc::Density::mid : mc::Density::high;
    kit = r.nextInt(Sets::kitCount);
    if (!linkDrives()) { current.key = mc::autoKey; current.scale = mc::autoScale; }
    for (auto& ph : phrases) ph.locked = false;
    generateAll();
}

void MelodyCodeProcessor::seek(double ticks) { seekTo = juce::jmax(0.0, ticks); playhead = ticks; }

void MelodyCodeProcessor::fxChanged() {
    { const juce::SpinLock::ScopedLockType fl(fxLock); fxDirty = true; }
    sendChangeMessage();
}

// ---------------------------------------------------------------- LINK
void MelodyCodeProcessor::setLinkChannel(int c) {
    channel = juce::jlimit(0, AudioMakersLink::channelCount, c);
    haveLink = false; lastLinkUpdated = 0;
    timerCallback();
    sendChangeMessage();
}

MelodyCodeProcessor::LinkStatus MelodyCodeProcessor::linkStatusFor(int c) const {
    if (c <= 0) return LinkStatus::off;
    AudioMakersLink::LinkState st;
    if (c == channel.load() && haveLink) st = link;
    else if (!AudioMakersLink::read(c, st)) return LinkStatus::waiting;
    return juce::Time::currentTimeMillis() - st.updated > AudioMakersLink::staleAfterMs ? LinkStatus::stale : LinkStatus::live;
}

MelodyCodeProcessor::LinkStatus MelodyCodeProcessor::linkStatus() const {
    const int c = channel.load();
    if (c <= 0) return LinkStatus::off;
    if (!haveLink) return LinkStatus::waiting;
    return juce::Time::currentTimeMillis() - link.updated > AudioMakersLink::staleAfterMs ? LinkStatus::stale : LinkStatus::live;
}

juce::String MelodyCodeProcessor::linkSummary(int c) const {
    AudioMakersLink::LinkState st;
    if (c == channel.load() && haveLink) st = link;
    else if (!AudioMakersLink::read(c, st)) return juce::String::fromUTF8("sem sinal");
    if (juce::Time::currentTimeMillis() - st.updated > AudioMakersLink::staleAfterMs) return juce::String::fromUTF8("sem sinal");
    return st.source + juce::String::fromUTF8(" \xc2\xb7 ") + (st.chords.empty() ? juce::String() : st.chords.front().name + juce::String::fromUTF8(" \xc2\xb7 "))
         + juce::String(juce::roundToInt(st.bpm)) + " BPM";
}

bool MelodyCodeProcessor::linkHasNews() const {
    return channel.load() > 0 && haveLink && linkStatus() == LinkStatus::live && shown.linkSerial != link.serial;
}

void MelodyCodeProcessor::timerCallback() {
    const int c = channel.load();
    if (c <= 0) return;
    AudioMakersLink::LinkState st;
    if (!AudioMakersLink::read(c, st)) return;
    const bool news = !haveLink || st.serial != link.serial || st.instance != link.instance;
    const bool alive = st.updated != lastLinkUpdated;
    link = std::move(st);
    haveLink = true;
    lastLinkUpdated = link.updated;
    if (news || alive) sendChangeMessage();
}

mc::Pattern MelodyCodeProcessor::fromLink(const mc::Settings& s) {
    const auto& L = link;
    mc::Pattern p;
    p.settings = s;
    static const char* scaleIds[] { "major", "naturalMinor", "harmonicMinor", "melodicMinor", "dorian", "phrygian", "lydian", "mixolydian", "phrygianDominant" };
    p.key = shown.key; p.scale = shown.scale;
    if (follow.keyScale) {
        p.key = wrap12i(L.key);
        for (int i = 0; i < (int) std::size(scaleIds); ++i) if (L.scale == scaleIds[i]) p.scale = (ccp::ScaleType) i;
    }
    int bars = s.bars;
    if (follow.bars) bars = L.bars <= 2 ? 2 : L.bars <= 4 ? 4 : 8;
    p.settings.bars = bars;
    p.style = s.style == mc::Style::automatic ? shown.style : s.style;
    if (follow.style) {
        auto norm = [](juce::String x) { return x.toUpperCase().removeCharacters(" -&").replace(juce::String::fromUTF8("Ã"), "A"); };
        for (int i = 1; i < (int) mc::Style::count; ++i)
            if (norm(juce::String::fromUTF8(mc::styleName((mc::Style) i))) == norm(L.style)) p.style = (mc::Style) i;
    }
    p.progression.settings = mc::harmonySettings(p.style, p.key, p.scale);
    p.progression.chordCount = bars;
    const int total = bars * mc::barTicks;
    const double linkBeats = L.loopBeats > 0 ? L.loopBeats : L.bars * 4.0;
    const auto sn = ccp::HarmonyEngine::scaleNotes(p.key, p.scale);
    std::vector<mc::Pattern::LinkedChord> spans;
    if (follow.chords)
        for (double base = 0; base * mc::ppq < total && !L.chords.empty(); base += linkBeats)
            for (const auto& c : L.chords) {
                const int start = (int) std::lround((base + c.start) * mc::ppq);
                if (start >= total) break;
                mc::Pattern::LinkedChord lc;
                lc.start = start;
                lc.length = juce::jmin(total - start, juce::jmax(mc::step, (int) std::lround(c.length * mc::ppq)));
                lc.chord.root = wrap12i(c.root);
                lc.chord.name = c.name.toStdString();
                lc.chord.noteCount = 0;
                for (int n : c.notes) if (lc.chord.noteCount < 5) lc.chord.notes[(size_t) lc.chord.noteCount++] = n;
                if (lc.chord.noteCount == 0) { lc.chord.notes[0] = 48 + lc.chord.root; lc.chord.noteCount = 1; }
                lc.chord.degree = 0;
                for (int d = 0; d < 7; ++d) if (wrap12i(sn[(size_t) d]) == lc.chord.root) lc.chord.degree = d;
                lc.chord.quality = -1;
                spans.push_back(lc);
            }
    if (spans.empty()) {   // only the key: Melody writes its own chords in Chord Code's key
        auto own = s; own.key = p.key; own.scale = (int) p.scale; own.bars = bars; own.style = p.style;
        auto q = engine.generate(own);
        q.linkSerial = L.serial;
        return q;
    }
    for (int b = 0; b < bars; ++b) {   // per bar, the chord sounding on its first beat (what the bass and comp code expect)
        p.progression.chords[(size_t) b] = spans.front().chord;
        for (const auto& c : spans) if (b * mc::barTicks >= c.start && b * mc::barTicks < c.start + c.length) p.progression.chords[(size_t) b] = c.chord;
    }
    p.linked = spans;
    for (const auto& c : spans)
        for (int i = 0; i < c.chord.noteCount; ++i) p.chords.push_back({ c.start, c.length, c.chord.notes[(size_t) i], 78 });
    if (!L.bassLine.empty())
        for (double base = 0; base * mc::ppq < total; base += linkBeats)
            for (const auto& n : L.bassLine) {
                const int start = (int) std::lround((base + n.start) * mc::ppq);
                if (start >= total) break;
                p.bass.push_back({ start, juce::jmin(total - start, juce::jmax(mc::step / 2, (int) std::lround(n.length * mc::ppq))), n.note, juce::jlimit(1, 127, n.velocity) });
            }
    else
        for (const auto& c : spans) p.bass.push_back({ c.start, c.length, mc::Engine::bassRoot(c.chord), 96 });
    p.linkSerial = L.serial;
    return p;
}

juce::AudioProcessorEditor* MelodyCodeProcessor::createEditor() { return new MelodyCodeEditor(*this); }

void MelodyCodeProcessor::getStateInformation(juce::MemoryBlock& dest) {
    juce::XmlElement root("MelodyCode");
    const auto& s = current;
    root.setAttribute("version", 5);
    root.setAttribute("key", s.key); root.setAttribute("scale", s.scale); root.setAttribute("style", (int) s.style);
    root.setAttribute("vibe", (int) s.vibe); root.setAttribute("feel", (int) s.feel); root.setAttribute("role", (int) s.role);
    root.setAttribute("density", (int) s.density); root.setAttribute("range", (int) s.range); root.setAttribute("bars", s.bars);
    root.setAttribute("bpm", bpm); root.setAttribute("sync", syncToHost.load()); root.setAttribute("midiOut", midiOut.load());
    root.setAttribute("resolvedStyle", (int) shown.style); root.setAttribute("resolvedKey", shown.key); root.setAttribute("resolvedScale", (int) shown.scale);
    root.setAttribute("kit", kit); root.setAttribute("dragAll", dragAllLayers.load()); root.setAttribute("bassLevel", bassLevel); root.setAttribute("melodyLevel", melodyLevel); root.setAttribute("chordLevel", chordLevel);
    // 2.0
    root.setAttribute("densityLevel", s.densityLevel); root.setAttribute("registerLevel", s.registerLevel); root.setAttribute("leapLevel", s.leapLevel);
    root.setAttribute("repeatLevel", s.repeatLevel); root.setAttribute("humanize", s.humanize);
    root.setAttribute("link", channel.load()); root.setAttribute("followKey", follow.keyScale); root.setAttribute("followChords", follow.chords);
    root.setAttribute("followBars", follow.bars); root.setAttribute("followStyle", follow.style); root.setAttribute("linkSerial", juce::String(shown.linkSerial));
    root.setAttribute("master", (double) masterDb.load()); root.setAttribute("loop", loop.load()); root.setAttribute("bassToBassCode", bassToBassCode.load());
    for (int k = 0; k < 3; ++k) { root.setAttribute("mute" + juce::String(k), mute[(size_t) k]); root.setAttribute("solo" + juce::String(k), solo[(size_t) k]); }
    for (int t = 0; t < 4; ++t) {
        auto* x = root.createNewChildElement("fx");
        x->setAttribute("target", t);
        for (const auto& prm : fxParams()) if (prm.field) x->setAttribute(prm.id, (double) (fx[(size_t) t].*(prm.field)));
    }
    for (int i = 0; i < 8; ++i) {
        auto* x = root.createNewChildElement("phrase");
        x->setAttribute("role", phrases[(size_t) i].role); x->setAttribute("ending", phrases[(size_t) i].ending);
        x->setAttribute("octave", phrases[(size_t) i].octave); x->setAttribute("locked", phrases[(size_t) i].locked);
    }
    for (const auto& c : shown.linked) {
        auto* x = root.createNewChildElement("linked");
        x->setAttribute("start", c.start); x->setAttribute("length", c.length); x->setAttribute("root", c.chord.root); x->setAttribute("degree", c.chord.degree);
        x->setAttribute("name", juce::String(c.chord.name));
        juce::StringArray notes; for (int i = 0; i < c.chord.noteCount; ++i) notes.add(juce::String(c.chord.notes[(size_t) i]));
        x->setAttribute("notes", notes.joinIntoString(","));
    }
    for (int i = 0; i < shown.bars(); ++i) {
        const auto& c = shown.progression.chords[(size_t) i];
        auto* x = root.createNewChildElement("chord");
        x->setAttribute("shift", shown.chordShift[(size_t) i]); x->setAttribute("degree", c.degree); x->setAttribute("kind", (int) c.kind); x->setAttribute("root", c.root); x->setAttribute("quality", c.quality);
    }
    for (int t = 0; t < 3; ++t)
        for (const auto& n : t == 2 ? shown.chords : t ? shown.bass : shown.melody) {
            auto* x = root.createNewChildElement(t == 2 ? "comp" : t ? "bass" : "note");
            x->setAttribute("start", n.start); x->setAttribute("length", n.length); x->setAttribute("pitch", n.pitch); x->setAttribute("velocity", n.velocity);
        }
    copyXmlToBinary(root, dest);
}

void MelodyCodeProcessor::setStateInformation(const void* data, int size) {
    auto xml = getXmlFromBinary(data, size);
    if (!xml || !xml->hasTagName("MelodyCode") || xml->getIntAttribute("version") < 4) return;   // older sessions: start fresh
    auto clampEnum = [&](const char* name, int count, int fallback) { const int v = xml->getIntAttribute(name, fallback); return v >= 0 && v < count ? v : fallback; };
    mc::Settings s;
    s.key = juce::jlimit(-1, 11, xml->getIntAttribute("key", -1));
    s.scale = juce::jlimit(-1, (int) ccp::ScaleType::count - 1, xml->getIntAttribute("scale", -1));
    s.style = (mc::Style) clampEnum("style", (int) mc::Style::count, 0);
    s.vibe = (mc::Vibe) clampEnum("vibe", (int) mc::Vibe::count, (int) mc::Vibe::standard);
    s.feel = (mc::Feel) clampEnum("feel", (int) mc::Feel::count, 0);
    s.role = (mc::Role) clampEnum("role", (int) mc::Role::count, 0);
    s.density = (mc::Density) clampEnum("density", (int) mc::Density::count, 1);
    s.range = (mc::Range) clampEnum("range", (int) mc::Range::count, 1);
    s.bars = xml->getIntAttribute("bars", 4);
    if (s.bars != 2 && s.bars != 4 && s.bars != 8) s.bars = 4;
    bpm = juce::jlimit(60, 180, xml->getIntAttribute("bpm", 120)); kit = clampEnum("kit", Sets::kitCount, 0); dragAllLayers = xml->getBoolAttribute("dragAll", false);
    bassLevel = (float) xml->getDoubleAttribute("bassLevel", 0.7); melodyLevel = (float) xml->getDoubleAttribute("melodyLevel", 0.8); chordLevel = (float) xml->getDoubleAttribute("chordLevel", 0.8);
    syncToHost = xml->getBoolAttribute("sync", true); midiOut = xml->getBoolAttribute("midiOut", true);
    auto level = [&](const char* name) { return juce::jlimit(0, 4, xml->getIntAttribute(name, 2)); };
    s.densityLevel = xml->hasAttribute("densityLevel") ? level("densityLevel") : (int) s.density * 2;
    s.registerLevel = xml->hasAttribute("registerLevel") ? level("registerLevel") : (int) s.range * 2;
    s.leapLevel = level("leapLevel"); s.repeatLevel = level("repeatLevel"); s.humanize = juce::jlimit(0, 4, xml->getIntAttribute("humanize", 0));
    channel = juce::jlimit(0, AudioMakersLink::channelCount, xml->getIntAttribute("link", 0)); haveLink = false;
    follow.keyScale = xml->getBoolAttribute("followKey", true); follow.chords = xml->getBoolAttribute("followChords", true);
    follow.bars = xml->getBoolAttribute("followBars", true); follow.style = xml->getBoolAttribute("followStyle", false);
    masterDb = (float) juce::jlimit(-36.0, 6.0, xml->getDoubleAttribute("master", 0.0)); loop = xml->getBoolAttribute("loop", true);
    bassToBassCode = xml->getBoolAttribute("bassToBassCode", false);
    for (int k = 0; k < 3; ++k) { mute[(size_t) k] = xml->getBoolAttribute("mute" + juce::String(k)); solo[(size_t) k] = xml->getBoolAttribute("solo" + juce::String(k)); }
    for (auto* x : xml->getChildWithTagNameIterator("fx")) {
        const int t = x->getIntAttribute("target", -1);
        if (t < 0 || t > 3) continue;
        FxSettings f;
        for (const auto& prm : fxParams()) if (prm.field) f.*(prm.field) = (float) juce::jlimit((double) prm.min, (double) prm.max, x->getDoubleAttribute(prm.id, (double) (f.*(prm.field))));
        fx[(size_t) t] = f;
    }
    fxChanged();
    {
        int i = 0;
        for (auto* x : xml->getChildWithTagNameIterator("phrase")) {
            if (i >= 8) break;
            phrases[(size_t) i++] = Phrase { juce::jlimit(0, 3, x->getIntAttribute("role")), juce::jlimit(-1, 3, x->getIntAttribute("ending", -1)),
                                            juce::jlimit(-1, 1, x->getIntAttribute("octave")), x->getBoolAttribute("locked") };
        }
    }
    mc::Pattern p;
    p.settings = s;
    p.style = (mc::Style) juce::jlimit(1, (int) mc::Style::count - 1, xml->getIntAttribute("resolvedStyle", 2));
    p.key = juce::jlimit(0, 11, xml->getIntAttribute("resolvedKey", 9));
    p.scale = (ccp::ScaleType) clampEnum("resolvedScale", (int) ccp::ScaleType::count, 1);
    p.progression.settings = mc::harmonySettings(p.style, p.key, p.scale);
    int count = 0;
    const ccp::Chord* prev = nullptr;
    for (auto* x : xml->getChildWithTagNameIterator("chord")) {
        if (count >= ccp::maxChords) break;
        ccp::Chord c; c.degree = x->getIntAttribute("degree"); c.kind = (ccp::ChordKind) x->getIntAttribute("kind");
        c.root = x->getIntAttribute("root"); c.quality = x->getIntAttribute("quality", -1);
        p.progression.chords[(size_t) count] = ccp::HarmonyEngine::rebuild(p.progression.settings, c, prev, count);
        prev = &p.progression.chords[(size_t) count];
        p.chordShift[(size_t) count] = juce::jlimit(-8, 8, x->getIntAttribute("shift"));
        ++count;
    }
    if (count != s.bars) return;
    p.progression.chordCount = count;
    for (int t = 0; t < 3; ++t)
        for (auto* x : xml->getChildWithTagNameIterator(t == 2 ? "comp" : t ? "bass" : "note"))
            (t == 2 ? p.chords : t ? p.bass : p.melody).push_back({ x->getIntAttribute("start"), x->getIntAttribute("length"), x->getIntAttribute("pitch"), x->getIntAttribute("velocity", 100) });
    for (auto* x : xml->getChildWithTagNameIterator("linked")) {
        mc::Pattern::LinkedChord c;
        c.start = x->getIntAttribute("start"); c.length = juce::jmax(1, x->getIntAttribute("length"));
        c.chord.root = x->getIntAttribute("root"); c.chord.degree = x->getIntAttribute("degree"); c.chord.name = x->getStringAttribute("name").toStdString();
        c.chord.noteCount = 0;
        for (const auto& n : juce::StringArray::fromTokens(x->getStringAttribute("notes"), ",", ""))
            if (c.chord.noteCount < 5) c.chord.notes[(size_t) c.chord.noteCount++] = n.getIntValue();
        p.linked.push_back(c);
    }
    p.linkSerial = xml->getStringAttribute("linkSerial", "-1").getLargeIntValue();
    publish(std::move(p));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new MelodyCodeProcessor(); }
