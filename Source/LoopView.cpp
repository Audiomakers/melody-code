#include "LoopView.h"
#include <cmath>

using namespace Theme;

namespace {
juce::String utf(const char* t) { return juce::String::fromUTF8(t); }
const char* const noteNames[] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
bool isBlack(int m) { const int pc = ((m % 12) + 12) % 12; return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10; }
const char* const roleNames[] { "PERGUNTA", "RESPOSTA", "GANCHO", "FINAL" };
}

namespace mui {

std::vector<ChordSpan> chordSpans(const mc::Pattern& p) {
    std::vector<ChordSpan> out;
    if (!p.linked.empty()) {
        for (const auto& c : p.linked) out.push_back({ c.start, c.length, c.chord });
        return out;
    }
    const int n = p.bars();
    for (int b = 0; b < n; ++b) {
        const int start = b * mc::barTicks + (b > 0 ? p.chordShift[(size_t) b] * mc::step : 0);
        const auto& c = p.progression.chords[(size_t) b];
        if (!out.empty() && out.back().chord.name == c.name && (b == 0 || p.chordShift[(size_t) b] == 0)) continue;
        if (!out.empty()) out.back().length = start - out.back().start;
        out.push_back({ start, p.lengthTicks() - start, c });
    }
    if (!out.empty()) out.back().length = p.lengthTicks() - out.back().start;
    return out;
}

static int degreeOf(const ccp::Chord& c, int key) {
    if (c.quality < 0) return juce::jlimit(0, 6, c.degree);
    static const int byInterval[] { 0, 1, 1, 2, 2, 3, 3, 4, 5, 5, 6, 6 };
    return byInterval[((c.root - key) % 12 + 12) % 12];
}

juce::Colour functionColour(const ccp::Chord& c, int key) {
    const int d = degreeOf(c, key);
    if (d == 0 || d == 2 || d == 5) return acc;
    if (d == 1 || d == 3) return subPurple;
    return pink;
}

juce::String romanFor(const ccp::Chord& chord, int key) {
    static const char* numerals[] { "I", "II", "III", "IV", "V", "VI", "VII" };
    static const char* chromatic[] { "I", "bII", "II", "bIII", "III", "IV", "#IV", "V", "bVI", "VI", "bVII", "VII" };
    auto numeral = chord.quality >= 0 ? juce::String(chromatic[(size_t) (((chord.root - key) % 12 + 12) % 12)])
                                      : juce::String(numerals[(size_t) juce::jlimit(0, 6, chord.degree)]);
    auto suffix = utf(chord.name.c_str()).substring(1);
    if (suffix.startsWithChar('#') || suffix.startsWithChar('b')) suffix = suffix.substring(1);
    if (suffix.startsWith("dim") || suffix.startsWith("m7b5")) return numeral.toLowerCase() + utf("°");
    if (suffix.startsWithChar('m') && !suffix.startsWith("maj")) return numeral.toLowerCase();
    return numeral;
}

bool isChordTone(const mc::Pattern& p, const mc::Note& n) {
    const auto pcs = mc::Engine::chordPitchClasses(p.chordAt(n.start));
    return std::find(pcs.begin(), pcs.end(), ((n.pitch % 12) + 12) % 12) != pcs.end();
}

// ---- LoopView -------------------------------------------------------------------------------
LoopView::LoopView(MelodyCodeProcessor& p) : proc(p) {
    setWantsKeyboardFocus(true);
    refresh();
}

juce::Rectangle<float> LoopView::rollArea() const {
    return { (float) keysW, (float) rollY, (float) getWidth() - keysW, (float) getHeight() - rollY - bassH - 8.0f };
}
juce::Rectangle<float> LoopView::bassArea() const {
    return { (float) keysW, (float) getHeight() - bassH, (float) getWidth() - keysW, (float) bassH };
}
float LoopView::xOf(double tick) const {
    const auto a = rollArea();
    return a.getX() + (float) (tick / juce::jmax(1, pat.lengthTicks())) * a.getWidth();
}
double LoopView::tickAt(float x) const {
    const auto a = rollArea();
    return (double) (x - a.getX()) / a.getWidth() * pat.lengthTicks();
}
float LoopView::rowH() const { return rollArea().getHeight() / (float) (hi - lo + 1); }
int LoopView::pitchAt(float y) const { return hi - (int) std::floor((y - rollArea().getY()) / rowH()); }

juce::Rectangle<float> LoopView::noteRect(const mc::Note& n) const {
    const auto a = rollArea();
    const float x = xOf(n.start), w = juce::jmax(6.0f, xOf(n.start + n.length) - x);
    const float rh = rowH();
    const float h = juce::jmin(rh - 2.0f, 16.0f);
    return { x + 1.0f, a.getY() + (float) (hi - n.pitch) * rh + (rh - h) * 0.5f, w - 2.0f, h };
}

const std::vector<mc::Note>& LoopView::shownNotes() const {
    return view == View::chords ? pat.chords : view == View::bass ? pat.bass : notes;
}

LoopView::Hit LoopView::hit(juce::Point<float> p) const {
    if (view != View::melody && view != View::all) return {};
    for (int i = (int) notes.size() - 1; i >= 0; --i) {
        auto r = noteRect(notes[(size_t) i]).expanded(1.0f, 2.0f);
        if (r.contains(p)) return { i, p.x > r.getRight() - juce::jmin(8.0f, r.getWidth() * 0.35f) };
    }
    return {};
}

void LoopView::fitRange() {
    int mn = 127, mx = 0;
    auto take = [&](const std::vector<mc::Note>& v) { for (auto& n : v) { mn = std::min(mn, n.pitch); mx = std::max(mx, n.pitch); } };
    take(shownNotes());
    if (view == View::all) { take(pat.chords); }
    if (mn > mx) { mn = 60; mx = 76; }
    lo = mn - 2; hi = mx + 2;
    if (hi - lo < 22) { const int extra = 22 - (hi - lo); lo -= extra / 2; hi += extra - extra / 2; }
}

void LoopView::refresh() {
    pat = proc.pattern();
    spans = chordSpans(pat);
    if (drag.index < 0) { notes = pat.melody; fitRange(); }
    if (selected >= (int) notes.size()) selected = -1;
    selectedPhrase = juce::jlimit(0, proc.phraseCount() - 1, selectedPhrase);
    repaint();
}

void LoopView::paint(juce::Graphics& g) {
    const auto all = getLocalBounds().toFloat();
    const auto a = rollArea();
    const float rh = rowH();
    const int len = juce::jmax(1, pat.lengthTicks());
    const auto scale = ccp::HarmonyEngine::scaleNotes(pat.key, pat.scale);
    auto inScale = [&](int m) { return std::find(scale.begin(), scale.end(), ((m % 12) + 12) % 12) != scale.end(); };

    // ruler: bar numbers and beats
    for (int b = 0; b < pat.bars(); ++b) {
        const float x = xOf(b * mc::barTicks);
        g.setColour(line2);
        g.fillRect(x, 4.0f, 1.0f, (float) rulerH - 4.0f);
        g.setColour(mute);
        g.setFont(semi(12.5f));
        g.drawText(juce::String(b + 1), juce::Rectangle<float>(x + 8.0f, 0.0f, 40.0f, (float) rulerH), juce::Justification::centredLeft, false);
        for (int q = 1; q < 4; ++q) {
            g.setColour(juce::Colour(0xff262b36));
            g.fillRect(xOf(b * mc::barTicks + q * mc::ppq), (float) rulerH - 8.0f, 1.0f, 8.0f);
        }
    }

    // chord lane
    if (linkedChords) drawLinkIcon(g, juce::Rectangle<float>(18.0f, 18.0f).withCentre({ keysW * 0.5f - 2.0f, laneY + laneH * 0.5f }), acc);
    for (const auto& s : spans) {
        auto r = juce::Rectangle<float>(xOf(s.start) + 2.0f, (float) laneY, juce::jmax(8.0f, xOf(s.start + s.length) - xOf(s.start) - 4.0f), (float) laneH);
        const auto c = functionColour(s.chord, pat.key);
        g.setColour(juce::Colour(0xff141820));
        g.fillRoundedRectangle(r, 8.0f);
        g.setColour(juce::Colour(0xff232834));
        g.drawRoundedRectangle(r.reduced(0.5f), 8.0f, 1.0f);
        g.setColour(c);
        g.fillRoundedRectangle(r.withWidth(3.0f).reduced(0.0f, 4.0f), 1.5f);
        juce::Graphics::ScopedSaveState clip(g);
        g.reduceClipRegion(r.toNearestInt());
        g.setColour(fg);
        g.setFont(semi(15.0f));
        const auto name = utf(s.chord.name.c_str());
        g.drawText(name, r.withTrimmedLeft(12.0f), juce::Justification::centredLeft, false);
        const float nw = juce::GlyphArrangement::getStringWidth(semi(15.0f), name);
        g.setColour(c);
        g.setFont(semi(12.5f));
        g.drawText(romanFor(s.chord, pat.key), r.withTrimmedLeft(12.0f + nw + 8.0f), juce::Justification::centredLeft, false);
    }

    // roll rows
    for (int m = hi; m >= lo; --m) {
        const float y = a.getY() + (float) (hi - m) * rh;
        g.setColour(inScale(m) ? juce::Colour(0xff131720) : juce::Colour(0xff0d1015));
        g.fillRect(a.getX(), y, a.getWidth(), rh);
    }
    // piano keys
    {
        const float kw = (float) keysW - 8.0f, bw = std::round(kw * 0.62f);
        juce::Graphics::ScopedSaveState st(g);
        juce::Path clip; clip.addRoundedRectangle(0.0f, a.getY(), kw, a.getHeight(), 4.0f);
        g.reduceClipRegion(clip);
        g.setColour(juce::Colour(0xffe6e9ef));
        g.fillRect(0.0f, a.getY(), kw, a.getHeight());
        for (int m = hi; m >= lo; --m) {
            const float y = a.getY() + (float) (hi - m) * rh;
            const int pc = ((m % 12) + 12) % 12;
            g.setColour(juce::Colour(0xffb4bac6));
            if (pc == 0 || pc == 5) g.fillRect(0.0f, y + rh - 0.5f, kw, 1.0f);
            if (isBlack(m)) g.fillRect(bw, y + rh * 0.5f - 0.5f, kw - bw, 1.0f);
            if (pc == 0) {
                g.setColour(juce::Colour(0xff6b7280));
                g.setFont(semi(9.5f));
                g.drawText("C" + juce::String(m / 12 - 1), juce::Rectangle<float>(0, y, kw - 3, rh), juce::Justification::centredRight);
            }
        }
        for (int m = hi; m >= lo; --m) {
            if (!isBlack(m)) continue;
            const float y = a.getY() + (float) (hi - m) * rh;
            g.setColour(juce::Colour(0xff111318));
            g.fillRoundedRectangle(juce::Rectangle<float>(-3.0f, y + 0.5f, bw + 3.0f, rh - 1.0f), 2.0f);
        }
    }
    // grid
    const int steps = len / mc::step;
    for (int s = 0; s <= steps; ++s) {
        if (s % 4 != 0) continue;
        g.setColour(s % 16 == 0 ? line2 : juce::Colour(0xff1c2029));
        g.fillRect(xOf(s * mc::step), a.getY(), 1.0f, a.getHeight());
    }

    // phrases
    const bool showPhrases = view == View::melody || view == View::all;
    if (showPhrases) {
        for (int i = 0; i < proc.phraseCount(); ++i) {
            const auto [p0, p1] = proc.phraseRange(i);
            const auto r = juce::Rectangle<float>(xOf(p0) + 1.0f, a.getY(), xOf(p1) - xOf(p0) - 2.0f, a.getHeight());
            const bool sel = i == selectedPhrase;
            if (sel) {
                g.setColour(acc.withAlpha(0.045f));
                g.fillRoundedRectangle(r, 6.0f);
                g.setColour(acc.withAlpha(0.35f));
                g.drawRoundedRectangle(r.reduced(0.5f), 6.0f, 1.0f);
            }
            const auto& ph = proc.phrase(i);
            juce::String text = utf(roleNames[juce::jlimit(0, 3, ph.role)]);
            overline(g, text, { r.getX() + 12.0f, r.getY() + 6.0f, 200.0f, 14.0f }, sel ? acc : quiet, 10.5f);
            if (ph.locked) {
                const float tw = juce::GlyphArrangement::getStringWidth(label(10.5f), text);
                AMUI::drawIcon(g, AMUI::Icon::lock, { r.getX() + 18.0f + tw, r.getY() + 5.0f, 14.0f, 14.0f }, sel ? acc : quiet);
            }
        }
    }

    // ghost layers in TUDO
    if (view == View::all) {
        for (const auto& n : pat.chords) {
            if (n.pitch < lo || n.pitch > hi) continue;
            g.setColour(subPurple.withAlpha(0.22f));
            g.fillRoundedRectangle(noteRect(n), 4.0f);
        }
    }
    // notes
    const auto& list = shownNotes();
    const bool editable = view == View::melody || view == View::all;
    for (int i = 0; i < (int) list.size(); ++i) {
        const auto& n = list[(size_t) i];
        if (n.pitch < lo || n.pitch > hi) continue;
        const auto r = noteRect(n);
        juce::Path p; p.addRoundedRectangle(r, r.getHeight() * 0.5f);
        const bool tone = isChordTone(pat, n);
        const auto c0 = view == View::chords ? subPurple : view == View::bass ? mute : acc;
        const auto c1 = view == View::chords ? acc2 : view == View::bass ? mute.darker(0.3f) : acc2;
        if (!editable || tone) {
            if (editable) juce::DropShadow(acc.withAlpha(i == selected ? 0.7f : 0.3f), i == selected ? 14 : 8, {}).drawForPath(g, p);
            g.setGradientFill(juce::ColourGradient(c0, r.getX(), 0, c1, r.getRight() + 60.0f, 0, false));
            g.setOpacity(0.6f + 0.4f * (float) n.velocity / 127.0f);
            g.fillPath(p);
            g.setOpacity(1.0f);
        } else {
            g.setColour(c0.withAlpha(0.10f));
            g.fillPath(p);
            g.setColour(c0.withAlpha(0.9f));
            g.strokePath(p, juce::PathStrokeType(1.5f));
        }
        if (editable && i == selected) { g.setColour(juce::Colours::white); g.strokePath(p, juce::PathStrokeType(2.0f)); }
    }

    // bass lane
    {
        const auto b = bassArea();
        g.setColour(juce::Colour(0xff0d1015));
        g.fillRoundedRectangle(b, 6.0f);
        overline(g, "GRAVE", { 0.0f, b.getY() + 12.0f, (float) keysW + 8.0f, 14.0f }, mute, 10.0f);
        if (proc.bassToBassCode.load()) overline(g, utf("→ BASS"), { 0.0f, b.getY() + 30.0f, (float) keysW + 8.0f, 14.0f }, acc, 9.5f);
        int bl = 127, bh = 0;
        for (auto& n : pat.bass) { bl = std::min(bl, n.pitch); bh = std::max(bh, n.pitch); }
        for (auto& n : pat.bass) {
            const float rel = bh > bl ? (float) (n.pitch - bl) / (float) (bh - bl) : 0.5f;
            const float x = xOf(n.start), w = juce::jmax(4.0f, xOf(n.start + n.length) - x - 2.0f);
            const auto r = juce::Rectangle<float>(x + 1.0f, b.getY() + 8.0f + (1.0f - rel) * (b.getHeight() - 26.0f), w, 9.0f);
            g.setColour(mute.withAlpha(proc.mute[1] ? 0.15f : 0.45f));
            g.fillRoundedRectangle(r, 4.0f);
        }
    }

    // playhead
    if (const double t = proc.playheadTicks(); t >= 0.0) {
        const float x = xOf(std::fmod(t, (double) len));
        g.setColour(juce::Colours::white);
        g.fillRect(x - 1.0f, 2.0f, 2.0f, all.getHeight() - 2.0f);
        juce::Path tri; tri.addTriangle(x - 6.0f, 0.0f, x + 6.0f, 0.0f, x, 8.0f);
        g.fillPath(tri);
    }
}

void LoopView::hoverHelp(int zone) {
    if (zone == hoverZone) return;
    hoverZone = zone;
    switch (zone) {
        case 0: help = utf("Régua: clique pra mover o play pra esse ponto."); break;
        case 1: help = linkedChords ? utf("Acordes que vieram do Chord Code pelo LINK. Cor = função: tônica turquesa, subdominante roxo, dominante rosa.")
                                    : utf("Acordes do loop. Cor = função: tônica turquesa, subdominante roxo, dominante rosa."); break;
        case 2: help = utf("Nota da melodia: arraste pra mover, puxe a ponta pra alongar, duplo clique ou Delete apaga, setas mudam a nota. Cheia = nota do acorde, vazada = passagem."); break;
        case 3: help = utf("Melodia: clique pra escolher a frase, duplo clique num espaço vazio cria uma nota."); break;
        case 4: help = proc.bassToBassCode.load() ? utf("Grave: vai só como MIDI no canal 2, pro Bass Code tocar.") : utf("Grave: a linha de baixo que acompanha os acordes."); break;
        default: help = {}; break;
    }
}

void LoopView::mouseMove(const juce::MouseEvent& e) {
    const auto p = e.position;
    int zone = -1;
    if (p.y < rulerH) zone = 0;
    else if (p.y < laneY + laneH) zone = 1;
    else if (rollArea().contains(p)) zone = hit(p).index >= 0 ? 2 : 3;
    else if (bassArea().contains(p)) zone = 4;
    hoverHelp(zone);
    if (zone == 2) setMouseCursor(hit(p).edge ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::DraggingHandCursor);
    else setMouseCursor(zone == 0 || zone == 3 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
}

void LoopView::mouseDown(const juce::MouseEvent& e) {
    grabKeyboardFocus();
    const auto p = e.position;
    if (p.y < rulerH) { proc.seek(juce::jlimit(0.0, (double) pat.lengthTicks() - 1.0, tickAt(p.x))); repaint(); return; }
    if (!rollArea().contains(p)) return;
    const int phraseHere = proc.phraseAt((int) tickAt(p.x));
    if (phraseHere != selectedPhrase && onSelectPhrase) onSelectPhrase(phraseHere);
    const auto h = hit(p);
    if (e.mods.isPopupMenu()) {
        if (h.index >= 0) { notes.erase(notes.begin() + h.index); selected = -1; commit(); }
        return;
    }
    if (h.index < 0) { selected = -1; repaint(); return; }
    auto& n = notes[(size_t) h.index];
    selected = h.index;
    drag = { h.index, h.edge, tickAt(p.x) / mc::step - (double) n.start / mc::step, pitchAt(p.y), n.pitch, false };
    repaint();
}

void LoopView::mouseDrag(const juce::MouseEvent& e) {
    if (drag.index < 0 || drag.index >= (int) notes.size()) return;
    auto& n = notes[(size_t) drag.index];
    const int total = pat.bars() * mc::stepsPerBar;
    const double stepHere = tickAt(e.position.x) / mc::step;
    if (drag.resize) {
        const int startStep = n.start / mc::step;
        n.length = juce::jlimit(1, total - startStep, (int) std::round(stepHere - startStep)) * mc::step;
    } else {
        n.start = juce::jlimit(0, total - 1, (int) std::round(stepHere - drag.offset)) * mc::step;
        n.pitch = juce::jlimit(lo, hi, drag.startPitch + (pitchAt(e.position.y) - drag.pitch0));
    }
    drag.moved = true;
    repaint();
}

void LoopView::mouseUp(const juce::MouseEvent&) {
    if (drag.index < 0) return;
    const auto keep = notes[(size_t) drag.index];
    const bool moved = drag.moved;
    drag.index = -1;
    if (!moved) return;
    commit();
    for (int i = 0; i < (int) notes.size(); ++i)
        if (notes[(size_t) i].start == keep.start && notes[(size_t) i].pitch == keep.pitch) selected = i;
    repaint();
}

void LoopView::mouseDoubleClick(const juce::MouseEvent& e) {
    if (view != View::melody && view != View::all) return;
    const auto p = e.position;
    if (!rollArea().contains(p)) return;
    const auto h = hit(p);
    if (h.index >= 0) { notes.erase(notes.begin() + h.index); selected = -1; commit(); return; }
    const int st = (int) std::floor(tickAt(p.x) / mc::step);
    if (st < 0 || st >= pat.bars() * mc::stepsPerBar) return;
    notes.push_back({ st * mc::step, 2 * mc::step, pitchAt(p.y), 100 });
    const auto keep = notes.back();
    commit();
    for (int i = 0; i < (int) notes.size(); ++i)
        if (notes[(size_t) i].start == keep.start && notes[(size_t) i].pitch == keep.pitch) selected = i;
}

bool LoopView::keyPressed(const juce::KeyPress& k) {
    if (selected < 0 || selected >= (int) notes.size()) return false;
    if (k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey) {
        notes.erase(notes.begin() + selected); selected = -1; commit(); return true;
    }
    if (k.getKeyCode() == juce::KeyPress::upKey || k.getKeyCode() == juce::KeyPress::downKey) {
        const int d = (k.getKeyCode() == juce::KeyPress::upKey ? 1 : -1) * (k.getModifiers().isShiftDown() ? 12 : 1);
        auto& n = notes[(size_t) selected];
        n.pitch = juce::jlimit(24, 108, n.pitch + d);
        const auto keep = n;
        commit();
        for (int i = 0; i < (int) notes.size(); ++i)
            if (notes[(size_t) i].start == keep.start && notes[(size_t) i].pitch == keep.pitch) selected = i;
        return true;
    }
    return false;
}

void LoopView::commit() { proc.setMelody(notes); }

// ---- OverviewTrack --------------------------------------------------------------------------
void OverviewTrack::paint(juce::Graphics& g) {
    const auto r = getLocalBounds().toFloat();
    g.setColour(juce::Colour(0xff0b0d12));
    g.fillRoundedRectangle(r, 10.0f);
    g.setColour(juce::Colour(0xff1f242e));
    g.drawRoundedRectangle(r.reduced(0.5f), 10.0f, 1.0f);
    const float L = (float) juce::jmax(1, pat.lengthTicks()), w = r.getWidth() - 8.0f;
    const double ph = proc.playheadTicks();
    int mn = 127, mx = 0;
    for (auto& n : pat.melody) { mn = std::min(mn, n.pitch); mx = std::max(mx, n.pitch); }
    for (int i = 1; i < proc.phraseCount(); ++i) {
        g.setColour(juce::Colour(0xff2a2f3a));
        g.fillRect(4.0f + (float) proc.phraseRange(i).first / L * w, 0.0f, 1.0f, r.getHeight());
    }
    for (auto& n : pat.melody) {
        const float x0 = 4.0f + (float) n.start / L * w, x1 = 4.0f + (float) (n.start + n.length) / L * w;
        const float rel = mx > mn ? (float) (n.pitch - mn) / (float) (mx - mn) : 0.5f;
        const bool past = ph >= 0.0 && n.start + n.length <= std::fmod(ph, (double) L);
        g.setColour((past ? acc : acc.withAlpha(0.45f)));
        g.fillRoundedRectangle(x0, 8.0f + (1.0f - rel) * (r.getHeight() - 20.0f), juce::jmax(2.0f, x1 - x0 - 1.5f), 3.0f, 1.5f);
    }
    if (ph >= 0.0) {
        const float x = 4.0f + (float) (std::fmod(ph, (double) L) / L) * w;
        g.setColour(juce::Colours::white);
        g.fillRect(x - 1.0f, 0.0f, 2.0f, r.getHeight());
    }
}

void OverviewTrack::mouseUp(const juce::MouseEvent& e) {
    const double t = (double) ((e.position.x - 4.0f) / ((float) getWidth() - 8.0f)) * pat.lengthTicks();
    proc.seek(juce::jlimit(0.0, (double) pat.lengthTicks() - 1.0, t));
}

// ---- RouteView ------------------------------------------------------------------------------
void RouteView::setPhrase(int p, bool newOriginal) {
    const bool changed = p != phrase;
    phrase = p;
    const auto pat = proc.pattern();
    const auto idx = proc.phraseNotes(p);
    ticks.clear(); pitches.clear();
    for (int i : idx) { ticks.push_back(pat.melody[(size_t) i].start); pitches.push_back(pat.melody[(size_t) i].pitch); }
    const auto [a, b] = proc.phraseRange(p);
    range0 = a; range1 = juce::jmax(a + 1, b);
    if (newOriginal || changed || original.size() != pitches.size()) original = pitches;
    int mn = 127, mx = 0;
    for (int v : pitches) { mn = std::min(mn, v); mx = std::max(mx, v); }
    for (int v : original) { mn = std::min(mn, v); mx = std::max(mx, v); }
    if (mn > mx) { mn = 60; mx = 72; }
    lo = mn - 4; hi = mx + 4;
    if (hi - lo < 16) { const int e = 16 - (hi - lo); lo -= e / 2; hi += e - e / 2; }
    repaint();
}

float RouteView::yOf(float pitch) const { return 12.0f + (float) (hi - pitch) / (float) (hi - lo) * ((float) getHeight() - 24.0f); }

juce::Point<float> RouteView::pointOf(int k) const {
    const float x = 14.0f + (float) (ticks[(size_t) k] - range0) / (float) (range1 - range0) * ((float) getWidth() - 28.0f);
    return { x, yOf((float) pitches[(size_t) k]) };
}

void RouteView::paint(juce::Graphics& g) {
    const auto r = getLocalBounds().toFloat();
    g.setColour(juce::Colour(0xff0b0d12));
    g.fillRoundedRectangle(r, 10.0f);
    g.setColour(juce::Colour(0xff1f242e));
    g.drawRoundedRectangle(r.reduced(0.5f), 10.0f, 1.0f);
    if (pitches.empty()) {
        g.setColour(quiet); g.setFont(font(13.0f));
        g.drawText(utf("Frase sem notas"), r, juce::Justification::centred, false);
        return;
    }
    // original route, dashed
    if (original != pitches && original.size() == pitches.size()) {
        juce::Path o;
        for (size_t k = 0; k < original.size(); ++k) {
            const float x = 14.0f + (float) (ticks[k] - range0) / (float) (range1 - range0) * (r.getWidth() - 28.0f);
            const float y = yOf((float) original[k]);
            if (k == 0) o.startNewSubPath(x, y); else o.lineTo(x, y);
        }
        juce::Path dashed; const float d[] { 4.0f, 4.0f };
        juce::PathStrokeType(1.2f).createDashedStroke(dashed, o, d, 2);
        g.setColour(mute.withAlpha(0.5f)); g.fillPath(dashed);
    }
    juce::Path line, fill;
    for (int k = 0; k < (int) pitches.size(); ++k) {
        const auto p = pointOf(k);
        if (k == 0) { line.startNewSubPath(p); fill.startNewSubPath(p.x, r.getBottom()); fill.lineTo(p); }
        else { line.lineTo(p); fill.lineTo(p); }
    }
    fill.lineTo(pointOf((int) pitches.size() - 1).x, r.getBottom());
    fill.closeSubPath();
    g.setGradientFill(juce::ColourGradient(acc.withAlpha(0.22f), 0, r.getY(), acc.withAlpha(0.0f), 0, r.getBottom(), false));
    g.fillPath(fill);
    g.setGradientFill(juce::ColourGradient(acc, r.getX(), 0, acc2, r.getRight(), 0, false));
    g.strokePath(line, juce::PathStrokeType(2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    for (int k = 0; k < (int) pitches.size(); ++k) {
        const auto p = pointOf(k);
        const bool hot = k == hover || k == dragging;
        if (hot) { g.setColour(acc.withAlpha(0.25f)); g.fillEllipse(juce::Rectangle<float>(18.0f, 18.0f).withCentre(p)); }
        g.setColour(juce::Colours::white);
        g.fillEllipse(juce::Rectangle<float>(hot ? 10.0f : 7.0f, hot ? 10.0f : 7.0f).withCentre(p));
        if (hot) {
            const int m = pitches[(size_t) k];
            const auto name = juce::String(noteNames[((m % 12) + 12) % 12]) + juce::String(m / 12 - 1);
            auto tag = juce::Rectangle<float>(42.0f, 20.0f).withCentre({ juce::jlimit(24.0f, r.getRight() - 24.0f, p.x + 30.0f), juce::jmax(14.0f, p.y - 2.0f) });
            g.setColour(juce::Colour(0xff181c24)); g.fillRoundedRectangle(tag, 6.0f);
            g.setColour(fg); g.setFont(semi(12.0f)); g.drawText(name, tag, juce::Justification::centred, false);
        }
    }
}

void RouteView::mouseMove(const juce::MouseEvent& e) {
    int best = -1; float bd = 14.0f;
    for (int k = 0; k < (int) pitches.size(); ++k) { const float d = pointOf(k).getDistanceFrom(e.position); if (d < bd) { bd = d; best = k; } }
    if (best != hover) { hover = best; repaint(); }
    setMouseCursor(best >= 0 ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::NormalCursor);
}

void RouteView::mouseDown(const juce::MouseEvent& e) {
    mouseMove(e);
    dragging = hover;
    dragStartY = e.position.y;
    dragBase = pitches;
}

void RouteView::mouseDrag(const juce::MouseEvent& e) {
    if (dragging < 0) return;
    const float perSemi = ((float) getHeight() - 24.0f) / (float) (hi - lo);
    const float delta = (dragStartY - e.position.y) / perSemi;   // semitones, + = up
    for (int k = 0; k < (int) pitches.size(); ++k) {
        const int dist = std::abs(k - dragging);
        const float weight = dist == 0 ? 1.0f : dist == 1 ? 0.6f : dist == 2 ? 0.3f : 0.0f;
        const int target = juce::jlimit(lo, hi, dragBase[(size_t) k] + (int) std::lround(delta * weight));
        pitches[(size_t) k] = weight > 0.0f ? proc.fitPitch(target, ticks[(size_t) k]) : dragBase[(size_t) k];
    }
    repaint();
}

void RouteView::mouseUp(const juce::MouseEvent&) {
    if (dragging < 0) return;
    dragging = -1;
    if (pitches != dragBase) proc.setPhraseRoute(phrase, pitches);
    repaint();
}
}
