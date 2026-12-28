#include "FxPage.h"
#include <cmath>
#include <cstring>

using namespace Theme;

namespace {
juce::String utf(const char* t) { return juce::String::fromUTF8(t); }
constexpr juce::uint32 visFill = 0xff0b0d12, visLine = 0xff191d25, gridLine = 0xff151920;
juce::String hz(double v) { return v >= 1000.0 ? juce::String(v / 1000.0, v >= 10000.0 ? 1 : 2).replaceCharacter('.', ',') + " kHz" : juce::String((int) std::lround(v)) + " Hz"; }
juce::String pct(double v) { return juce::String((int) std::lround(v * 100.0)) + "%"; }
juce::String db(double v) { return (v > 0.05 ? "+" : "") + juce::String(v, 1).replaceCharacter('.', ',') + " dB"; }
juce::String ms(double v) { return juce::String((int) std::lround(v)) + " ms"; }
juce::String level3(double v) { return v < 0.34 ? utf("Escuro") : v < 0.67 ? utf("Médio") : utf("Brilhante"); }

struct KnobSpec { const char* id; const char* title; int module; juce::String (*format)(double); const char* help; };
const KnobSpec knobSpecs[] {
    { "fxHighPass", "HIGH PASS", FxPage::filter, [](double v) { return hz(v); }, "HIGH PASS: corta o grave abaixo dessa frequência. Limpa o embolado e abre espaço pro baixo e pro kick." },
    { "fxLowPass", "LOW PASS", FxPage::filter, [](double v) { return hz(v); }, "LOW PASS: corta o agudo acima dessa frequência. Mais baixo = som abafado, lo-fi, distante." },
    { "fxResonance", "RESSONÂNCIA", FxPage::filter, [](double v) { return pct(v); }, "RESSONÂNCIA: realça a frequência de corte dos dois filtros. Pouco dá cor; muito dá aquele assobio de synth." },
    { "fxDrive", "DRIVE", FxPage::saturation, [](double v) { return pct(v); }, "DRIVE: quanto o som é empurrado na saturação. Pouco esquenta, muito distorce." },
    { "fxSatTone", "TOM", FxPage::saturation, [](double v) { return level3(v); }, "TOM: o brilho depois da saturação. Escuro tira o chiado, brilhante deixa mais presente." },
    { "fxSatMix", "MIX", FxPage::saturation, [](double v) { return pct(v); }, "MIX: quanto do som saturado entra junto do original (paralelo)." },
    { "fxThreshold", "THRESHOLD", FxPage::compressor, [](double v) { return db(v); }, "THRESHOLD: a partir de qual volume o compressor começa a segurar. Mais baixo = comprime mais." },
    { "fxRatio", "RATIO", FxPage::compressor, [](double v) { return juce::String(v, 1).replaceCharacter('.', ',') + ":1"; }, "RATIO: a força da compressão. 2:1 é suave, 4:1 cola bem, 8:1 já esmaga." },
    { "fxAttack", "ATTACK", FxPage::compressor, [](double v) { return ms(v); }, "ATTACK: quanto o compressor espera antes de segurar. Lento deixa o ataque das notas passar." },
    { "fxMakeup", "GANHO", FxPage::compressor, [](double v) { return db(v); }, "GANHO: devolve o volume que a compressão tirou." },
    { "fxWidth", "LARGURA", FxPage::stereo, [](double v) { return pct(v); }, "LARGURA: 0% é mono, 100% é o original, acima disso abre o estéreo pros lados." },
    { "fxChorus", "CHORUS", FxPage::stereo, [](double v) { return pct(v); }, "CHORUS: dobra o som com uma cópia que oscila. Engrossa e espalha pads e keys." },
    { "fxMonoBass", "GRAVE MONO", FxPage::stereo, [](double v) { return hz(v); }, "GRAVE MONO: abaixo dessa frequência o som fica no centro. Grave firme e sem fase no club." },
    { "fxFeedback", "FEEDBACK", FxPage::delay, [](double v) { return pct(v); }, "FEEDBACK: quantas repetições o eco faz. Alto = repete por muito tempo." },
    { "fxDelayTone", "TOM", FxPage::delay, [](double v) { return hz(v); }, "TOM: o agudo das repetições. Mais baixo deixa o eco escuro e atrás do som." },
    { "fxDelayMix", "MIX", FxPage::delay, [](double v) { return pct(v); }, "MIX: o volume do eco. De 10 a 25% já se sente sem sujar." },
    { "fxSize", "TAMANHO", FxPage::reverb, [](double v) { return pct(v); }, "TAMANHO: o tamanho da sala e o tempo da cauda." },
    { "fxPreDelay", "PRÉ-DELAY", FxPage::reverb, [](double v) { return ms(v); }, "PRÉ-DELAY: um respiro antes da sala entrar. Deixa o acorde nítido mesmo com bastante reverb." },
    { "fxBright", "BRILHO", FxPage::reverb, [](double v) { return level3(v); }, "BRILHO: o agudo da cauda. Escuro fica atrás, brilhante fica aberto." },
    { "fxReverbMix", "MIX", FxPage::reverb, [](double v) { return pct(v); }, "MIX: quanto da sala entra no som. Em pads e keys, de 20 a 35% já soa grande sem embolar." },
};
}

// ---- page --------------------------------------------------------------------------------------
namespace {
const char* const moduleNames[] { "FILTRO", "SATURAÇÃO", "COMPRESSOR", "ESTÉREO", "DELAY", "REVERB" };
const char* const powerHelp[] {
    "FILTRO: liga o high pass e o low pass.", "SATURAÇÃO: liga a saturação (fita, válvula ou bit).", "COMPRESSOR: liga o compressor, que cola e segura o volume.",
    "ESTÉREO: liga largura, chorus e grave mono.", "DELAY: liga o eco no tempo da música.", "REVERB: liga a sala." };
float FxSettings::* const powerFields[] { &FxSettings::filterOn, &FxSettings::satOn, &FxSettings::compOn, &FxSettings::stereoOn, &FxSettings::delayOn, &FxSettings::reverbOn };
const FxParam* paramFor(const char* id) {
    for (const auto& p : fxParams()) if (juce::String(p.id) == id) return &p;
    return nullptr;
}
// mixer: display order melody, chords, bass -> processor layer index
constexpr int layerOf[] { 0, 2, 1 };
const char* const channelNames[] { "Melodia", "Acordes", "Grave" };
const juce::Colour channelColours[] { Theme::acc, Theme::subPurple, juce::Colour(0xffb6e35a) };
constexpr int targetOrder[] { 3, 0, 2, 1 };   // TUDO, MELODIA, ACORDES, GRAVE -> processor fx index
}

FxPage::FxPage(MelodyCodeProcessor& p) : proc(p) {
    setOpaque(true);
    for (const auto& spec : knobSpecs) {
        Knob k;
        k.knob = std::make_unique<mui::FxKnob>();
        k.knob->title = utf(spec.title);
        k.knob->format = spec.format;
        k.knob->help = utf(spec.help);
        k.module = spec.module;
        const auto* prm = paramFor(spec.id);
        jassert(prm != nullptr && prm->field != nullptr);
        k.field = prm->field;
        k.knob->setRange(prm->min, prm->max);
        if (prm->centre > prm->min && prm->centre < prm->max) k.knob->setSkewFactorFromMidPoint(prm->centre);
        k.knob->setDoubleClickReturnValue(true, (double) (FxSettings {}.*(prm->field)));
        auto field = prm->field;
        auto* knob = k.knob.get();
        k.knob->onValueChange = [this, field, knob] { settings().*field = (float) knob->getValue(); changed(); };
        addAndMakeVisible(*k.knob);
        knobs.push_back(std::move(k));
    }
    for (int m = 0; m < moduleCount; ++m) {
        auto& sw = power[(size_t) m];
        sw.help = utf(powerHelp[m]);
        sw.onClick = [this, m] { settings().*(powerFields[m]) = power[(size_t) m].getToggleState() ? 1.0f : 0.0f; changed(); sync(); };
        addAndMakeVisible(sw);
    }
    satType.items = { "FITA", utf("VÁLVULA"), "BIT" };
    satType.help = utf("Tipo de saturação: FITA é redonda e quente, VÁLVULA é mais suja nos médios, BIT reduz a resolução (lo-fi digital).");
    satType.onSelect = [this](int i) { setField(&FxSettings::satType, (float) i); };
    delayTime.items = { "1/4", "1/8.", "1/8", "1/16" };
    delayTime.help = utf("Tempo do eco, preso no BPM: 1/4 (semínima), 1/8. (colcheia pontuada, o clássico), 1/8 e 1/16.");
    delayTime.onSelect = [this](int i) { setField(&FxSettings::delayTime, (float) i); };
    pingPong.items = { "PING-PONG" };
    pingPong.help = utf("PING-PONG: as repetições pulam de um lado pro outro.");
    pingPong.onSelect = [this](int) { setField(&FxSettings::pingPong, settings().pingPong > 0.5f ? 0.0f : 1.0f); };
    reverbType.items = { "SALA", "HALL", "PLATE", utf("ESPAÇO") };
    reverbType.help = utf("Tipo de reverb: SALA curta, HALL grande e suave, PLATE brilhante (estúdio), ESPAÇO enorme e longo.");
    reverbType.onSelect = [this](int i) { setField(&FxSettings::reverbType, (float) i); };
    for (auto* c : { &satType, &delayTime, &pingPong, &reverbType }) { c->setMouseCursor(juce::MouseCursor::PointingHandCursor); addAndMakeVisible(*c); }
    targetControl.items = { "Tudo", "Melodia", "Acordes", "Grave" };
    targetControl.help = utf("Aplicar em: TUDO põe o FX na mistura inteira; MELODIA, ACORDES ou GRAVE editam o FX só daquela parte. Cada um guarda o seu.");
    targetControl.onSelect = [this](int i) { target = targetOrder[juce::jlimit(0, 3, i)]; sync(); repaint(); };
    addAndMakeVisible(targetControl);
    sync();
}

FxPage::~FxPage() { stopTimer(); }

void FxPage::visibilityChanged() { if (isVisible()) { sync(); startTimerHz(30); } else stopTimer(); }

void FxPage::changed() { proc.fxChanged(); repaint(); }

void FxPage::setField(float FxSettings::* field, float value) { settings().*field = value; changed(); sync(); }

void FxPage::sync() {
    const auto& s = proc.fx[(size_t) target];
    for (int i = 0; i < 4; ++i) if (targetOrder[i] == target) targetControl.selected = i;
    targetControl.repaint();
    satType.selected = (int) s.satType; delayTime.selected = (int) s.delayTime; reverbType.selected = (int) s.reverbType;
    pingPong.selected = s.pingPong > 0.5f ? 0 : -1;
    for (auto* c : { &satType, &delayTime, &pingPong, &reverbType }) c->repaint();
    for (int m = 0; m < moduleCount; ++m) power[(size_t) m].setToggleState(s.*(powerFields[m]) > 0.5f, juce::dontSendNotification);
    for (auto& k : knobs) {
        k.knob->setValue((double) (s.*(k.field)), juce::dontSendNotification);
        k.knob->setEnabled(power[(size_t) k.module].getToggleState());
    }
}

int FxPage::presetIndex() const {
    const auto& s = proc.fx[(size_t) target];
    const auto& list = FxChain::presets();
    for (int i = 0; i < (int) list.size(); ++i) if (std::memcmp(&list[(size_t) i].settings, &s, sizeof(FxSettings)) == 0) return i;
    return -1;
}

void FxPage::timerCallback() {
    const float gr = proc.gainReductionDb(target);
    if (std::abs(gr - shownGr) > 0.05f && proc.fx[(size_t) target].compOn > 0.5f) { shownGr = gr; repaint(moduleBounds(compressor)); }
    const double ph = proc.playheadTicks();
    if (ph != shownPlayhead) { shownPlayhead = ph; repaint(transportBounds()); }
}

juce::Rectangle<int> FxPage::moduleBounds(int m) const {
    const int w = (1552 - 32) / 3, h = 290;
    return { 24 + (m % 3) * (w + 16), 122 + (m / 3) * (h + 12), w, h };
}

juce::Rectangle<float> FxPage::visBounds(int m) const { return moduleBounds(m).toFloat().reduced(20.0f, 0.0f).withTrimmedTop(54.0f).withHeight(100.0f); }

juce::Rectangle<float> FxPage::presetChip(int i) const {
    float x = 420.0f;
    const auto& list = FxChain::presets();
    auto w = [&](int k) { return juce::GlyphArrangement::getStringWidth(semi(13.5f), utf(list[(size_t) k].name)) + 26.0f; };
    for (int k = 0; k < i; ++k) x += w(k) + 8.0f;
    return { x, 14.0f + 30.0f, w(i), 36.0f };
}
juce::Rectangle<float> FxPage::arrow(int side) const { return { side < 0 ? 48.0f : 352.0f, 14.0f + 31.0f, 34.0f, 34.0f }; }
juce::Rectangle<float> FxPage::resetArea() const { return { 1576.0f - 24.0f - 96.0f, 14.0f + 29.0f, 96.0f, 38.0f }; }

juce::Rectangle<float> FxPage::channelBounds(int ch) const {
    const auto t = transportBounds().toFloat();
    const float x0 = t.getX() + 300.0f, w = (t.getWidth() - 300.0f - 280.0f - 24.0f) / 3.0f;
    return { x0 + (w + 12.0f) * (float) ch, t.getY() + 26.0f, w, t.getHeight() - 52.0f };
}
juce::Rectangle<float> FxPage::channelButton(int ch, int which) const {
    const auto b = channelBounds(ch);
    if (which == 2) return { b.getRight() - 84.0f - 110.0f, b.getY() + 12.0f, 104.0f, 28.0f };
    return { b.getRight() - 14.0f - 30.0f * (float) (2 - which) - 4.0f * (float) (1 - which), b.getY() + 12.0f, 28.0f, 28.0f };
}
juce::Rectangle<float> FxPage::channelSlider(int ch) const {
    const auto b = channelBounds(ch);
    return { b.getX() + 16.0f, b.getBottom() - 30.0f, b.getWidth() - 32.0f, 20.0f };
}

void FxPage::resized() {
    for (int m = 0; m < moduleCount; ++m) {
        const auto b = moduleBounds(m);
        power[(size_t) m].setBounds(b.getX() + 16, b.getY() + 14, 40, 28);
        std::vector<mui::FxKnob*> mine;
        for (auto& k : knobs) if (k.module == m) mine.push_back(k.knob.get());
        const int kw = (b.getWidth() - 20) / juce::jmax(1, (int) mine.size());
        for (size_t i = 0; i < mine.size(); ++i) mine[i]->setBounds(b.getX() + 10 + kw * (int) i, b.getY() + 172, kw, 106);
    }
    auto right = [this](int m, int w) { const auto b = moduleBounds(m); return juce::Rectangle<int>(b.getRight() - 20 - w, b.getY() + 15, w, 28); };
    satType.setBounds(right(saturation, 200));
    const auto d = right(delay, 250);
    delayTime.setBounds(d.withWidth(160)); pingPong.setBounds(d.withTrimmedLeft(168));
    reverbType.setBounds(right(reverb, 250));
    targetControl.setBounds(1576 - 24 - 96 - 16 - 380, 14 + 42, 380, 40);
}

void FxPage::mouseMove(const juce::MouseEvent& e) {
    int hit = -2;
    for (int i = 0; i < (int) FxChain::presets().size(); ++i) if (presetChip(i).contains(e.position)) hit = i;
    if (arrow(-1).contains(e.position)) hit = -10;
    if (arrow(1).contains(e.position)) hit = -11;
    if (resetArea().contains(e.position)) hit = -12;
    juce::String h;
    for (int ch = 0; ch < 3; ++ch) {
        if (!channelBounds(ch).contains(e.position)) continue;
        if (channelButton(ch, 0).contains(e.position)) { h = utf("M: cala essa parte no som do plugin (o MIDI continua saindo)."); hit = -20; }
        else if (channelButton(ch, 1).contains(e.position)) { h = utf("S: ouve só essa parte."); hit = -20; }
        else if (ch == 2 && channelButton(ch, 2).contains(e.position)) { h = utf("→ Bass Code: o grave sai só como MIDI no canal 2, pro Bass Code tocar. O som do grave aqui fica mudo."); hit = -20; }
        else { h = utf(channelNames[ch]) + utf(": volume dessa parte no som do plugin e no WAV. Não muda as notas."); if (channelSlider(ch).expanded(0, 6).contains(e.position)) hit = -20; }
    }
    if (hit >= 0) h = utf(FxChain::presets()[(size_t) hit].name) + ": " + utf(FxChain::presets()[(size_t) hit].description);
    else if (hit == -10 || hit == -11) h = utf("Preset anterior / próximo.");
    else if (hit == -12) h = utf("ZERAR: desliga todos os efeitos dessa parte (preset Limpo).");
    else if (h.isEmpty() && e.position.y < 120) h = utf("Escolha um preset pronto ou ajuste cada efeito. \"Aplicar em\" diz se o FX vale pra tudo ou só pra uma parte.");
    help = h;
    setMouseCursor(hit != -2 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    if (hit != hoveredChip) { hoveredChip = hit; repaint(0, 14, getWidth(), 110); }
}

void FxPage::mouseDown(const juce::MouseEvent& e) {
    draggingChannel = -1;
    for (int ch = 0; ch < 3; ++ch) if (channelSlider(ch).expanded(0, 6).contains(e.position)) { draggingChannel = ch; mouseDrag(e); }
}

void FxPage::mouseDrag(const juce::MouseEvent& e) {
    if (draggingChannel < 0) return;
    const auto s = channelSlider(draggingChannel);
    const float v = juce::jlimit(0.0f, 1.0f, (e.position.x - s.getX()) / s.getWidth());
    float& level = draggingChannel == 0 ? proc.melodyLevel : draggingChannel == 1 ? proc.chordLevel : proc.bassLevel;
    level = v;
    if (onMixChanged) onMixChanged();
    repaint(transportBounds());
}

void FxPage::mouseUp(const juce::MouseEvent& e) {
    if (draggingChannel >= 0) { draggingChannel = -1; return; }
    const auto& list = FxChain::presets();
    const int count = (int) list.size();
    auto apply = [this, &list](int i) { settings() = list[(size_t) i].settings; changed(); sync(); };
    for (int i = 0; i < count; ++i) if (presetChip(i).contains(e.position)) { apply(i); return; }
    const int current = juce::jmax(0, presetIndex());
    if (arrow(-1).contains(e.position)) { apply((current + count - 1) % count); return; }
    if (arrow(1).contains(e.position)) { apply((current + 1) % count); return; }
    if (resetArea().contains(e.position)) { apply(0); return; }
    for (int ch = 0; ch < 3; ++ch) {
        const int layer = layerOf[ch];
        if (channelButton(ch, 0).contains(e.position)) proc.mute[(size_t) layer] = !proc.mute[(size_t) layer];
        else if (channelButton(ch, 1).contains(e.position)) proc.solo[(size_t) layer] = !proc.solo[(size_t) layer];
        else if (ch == 2 && channelButton(ch, 2).contains(e.position)) proc.bassToBassCode = !proc.bassToBassCode.load();
        else continue;
        if (onMixChanged) onMixChanged();
        repaint(transportBounds());
        return;
    }
}

void FxPage::paint(juce::Graphics& g) {
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff0c1513), (float) getWidth() * 0.5f, -180.0f, bg, (float) getWidth() * 0.5f, 400.0f, true));
    g.fillAll();
    const auto& s = proc.fx[(size_t) target];
    const auto& list = FxChain::presets();
    const int current = presetIndex();

    // presets
    drawPanel(g, { 24.0f, 14.0f, 1552.0f, 96.0f });
    for (int side : { -1, 1 }) {
        const auto a = arrow(side);
        g.setColour(juce::Colour(hoveredChip == (side < 0 ? -10 : -11) ? 0xff3a4150 : 0xff262b36));
        g.drawRoundedRectangle(a.reduced(0.5f), 9.0f, 1.0f);
        AMUI::drawIcon(g, side < 0 ? AMUI::Icon::left : AMUI::Icon::right, a.withSizeKeepingCentre(16.0f, 16.0f), mute);
    }
    overline(g, "PRESET DE FX", { 96.0f, 14.0f + 24.0f, 240.0f, 14.0f }, quiet, 11.0f);
    g.setColour(fg);
    g.setFont(font(23.0f, true));
    g.drawText(current >= 0 ? utf(list[(size_t) current].name) : utf("Personalizado"), juce::Rectangle<float>(96.0f, 14.0f + 40.0f, 250.0f, 30.0f), juce::Justification::centredLeft, false);
    for (int i = 0; i < (int) list.size(); ++i) {
        const auto c = presetChip(i);
        if (c.getRight() > (float) targetControl.getX() - 12.0f) break;
        const bool on = i == current, over = hoveredChip == i;
        g.setColour(on ? acc.withAlpha(0.10f) : juce::Colour(over ? 0xff161a22 : 0xff11141a));
        g.fillRoundedRectangle(c, c.getHeight() * 0.5f);
        g.setColour(on ? acc : juce::Colour(over ? 0xff343a47 : 0xff232833));
        g.drawRoundedRectangle(c.reduced(0.5f), c.getHeight() * 0.5f, 1.0f);
        g.setColour(on ? juce::Colours::white : juce::Colour(0xffaab2c0));
        g.setFont(semi(13.5f));
        g.drawText(utf(list[(size_t) i].name), c, juce::Justification::centred, false);
    }
    overline(g, "APLICAR EM", { (float) targetControl.getX(), 14.0f + 22.0f, 200.0f, 14.0f }, quiet, 11.0f);
    {
        const auto r = resetArea();
        g.setColour(juce::Colour(hoveredChip == -12 ? 0xff3a4150 : 0xff2a303c));
        g.drawRoundedRectangle(r.reduced(0.5f), 10.0f, 1.0f);
        g.setColour(juce::Colour(0xffcfd5df));
        g.setFont(button(12.5f));
        g.drawText("ZERAR", r, juce::Justification::centred, false);
    }

    // modules
    const bool on[] { s.filterOn > 0.5f, s.satOn > 0.5f, s.compOn > 0.5f, s.stereoOn > 0.5f, s.delayOn > 0.5f, s.reverbOn > 0.5f };
    for (int m = 0; m < moduleCount; ++m) {
        const auto b = moduleBounds(m).toFloat();
        drawPanel(g, b);
        g.setColour(on[m] ? fg : mute);
        g.setFont(label(13.5f));
        g.drawText(utf(moduleNames[m]), juce::Rectangle<float>(b.getX() + 64.0f, b.getY() + 14.0f, 200.0f, 28.0f), juce::Justification::centredLeft, false);
        juce::String sub;
        if (m == filter) sub = "HP " + hz(s.highPass) + utf("  ·  LP ") + hz(s.lowPass);
        else if (m == compressor) sub = on[m] ? "GR " + db(proc.gainReductionDb(target)) : utf("desligado");
        else if (m == stereo) sub = utf("grave mono abaixo de ") + hz(s.monoBass);
        if (sub.isNotEmpty()) {
            g.setColour(quiet);
            g.setFont(semi(12.0f));
            g.drawText(sub, juce::Rectangle<float>(b.getRight() - 300.0f, b.getY() + 14.0f, 280.0f, 28.0f), juce::Justification::centredRight, false);
        }
        const auto v = visBounds(m);
        g.setColour(juce::Colour(visFill));
        g.fillRoundedRectangle(v, 12.0f);
        g.setColour(juce::Colour(visLine));
        g.drawRoundedRectangle(v.reduced(0.5f), 12.0f, 1.0f);
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(v.reduced(1.0f).toNearestInt());
        if (!on[m]) g.setOpacity(0.35f);
        drawVisual(g, m, v, s);
    }

    // transport + mixer
    const auto t = transportBounds().toFloat();
    drawPanel(g, t);
    const double pos = juce::jmax(0.0, proc.playheadTicks()) / mc::ppq;
    const int bar = (int) (pos / 4.0) + 1, beat = (int) std::fmod(pos, 4.0) + 1, sixteenth = (int) (std::fmod(pos, 1.0) * 4.0) + 1;
    overline(g, utf("POSIÇÃO"), { t.getX() + 180.0f, t.getCentreY() - 22.0f, 100.0f, 14.0f }, quiet, 11.0f);
    g.setColour(fg);
    g.setFont(semi(22.0f));
    g.drawText(juce::String(bar) + "." + juce::String(beat) + "." + juce::String(sixteenth), juce::Rectangle<float>(t.getX() + 180.0f, t.getCentreY() - 6.0f, 100.0f, 30.0f), juce::Justification::centredLeft, false);
    const bool anySolo = proc.solo[0] || proc.solo[1] || proc.solo[2];
    for (int ch = 0; ch < 3; ++ch) {
        const int layer = layerOf[ch];
        const auto b = channelBounds(ch);
        const bool here = target == layer;
        g.setColour(juce::Colour(0xff11141a));
        g.fillRoundedRectangle(b, 12.0f);
        g.setColour(here ? acc.withAlpha(0.6f) : juce::Colour(0xff232833));
        g.drawRoundedRectangle(b.reduced(0.5f), 12.0f, 1.0f);
        const auto col = channelColours[ch];
        g.setColour(col);
        g.fillRoundedRectangle(b.getX() + 16.0f, b.getY() + 21.0f, 9.0f, 9.0f, 2.5f);
        g.setColour(fg);
        g.setFont(semi(15.0f));
        g.drawText(utf(channelNames[ch]), juce::Rectangle<float>(b.getX() + 34.0f, b.getY() + 12.0f, 90.0f, 28.0f), juce::Justification::centredLeft, false);
        if (here) {
            auto tag = juce::Rectangle<float>(b.getX() + 112.0f, b.getY() + 16.0f, 64.0f, 20.0f);
            g.setColour(acc.withAlpha(0.12f)); g.fillRoundedRectangle(tag, 5.0f);
            overline(g, "FX AQUI", tag, acc, 10.0f, juce::Justification::centred);
        }
        const float level = ch == 0 ? proc.melodyLevel : ch == 1 ? proc.chordLevel : proc.bassLevel;
        const bool silent = proc.mute[(size_t) layer] || (anySolo && !proc.solo[(size_t) layer]) || (ch == 2 && proc.bassToBassCode.load());
        if (ch == 2) {
            const auto bb = channelButton(ch, 2);
            const bool bc = proc.bassToBassCode.load();
            g.setColour(bc ? acc : mute);
            g.setFont(semi(13.0f));
            g.drawText(utf("→ Bass Code"), bb, juce::Justification::centredRight, false);
        } else {
            g.setColour(mute);
            g.setFont(semi(13.0f));
            g.drawText(juce::String(juce::roundToInt(level * 100.0f)) + "%", juce::Rectangle<float>(b.getRight() - 176.0f, b.getY() + 12.0f, 80.0f, 28.0f), juce::Justification::centredRight, false);
        }
        for (int w = 0; w < 2; ++w) {
            const auto r = channelButton(ch, w);
            const bool lit = w == 0 ? proc.mute[(size_t) layer] : proc.solo[(size_t) layer];
            g.setColour(lit ? (w == 0 ? juce::Colour(0xff5a1f24) : acc.withAlpha(0.25f)) : juce::Colour(0xff181c24));
            g.fillRoundedRectangle(r, 6.0f);
            g.setColour(lit ? (w == 0 ? danger : acc) : juce::Colour(0xff2a303c));
            g.drawRoundedRectangle(r.reduced(0.5f), 6.0f, 1.0f);
            g.setColour(lit ? fg : mute);
            g.setFont(semi(12.5f));
            g.drawText(w == 0 ? "M" : "S", r, juce::Justification::centred, false);
        }
        const auto sl = channelSlider(ch);
        const float cy = sl.getCentreY();
        g.setColour(juce::Colour(0xff232833));
        g.fillRoundedRectangle(sl.getX(), cy - 2.0f, sl.getWidth(), 4.0f, 2.0f);
        g.setGradientFill(juce::ColourGradient(col.withAlpha(silent ? 0.3f : 1.0f), sl.getX(), 0, (ch == 0 ? acc2 : col).withAlpha(silent ? 0.3f : 1.0f), sl.getRight(), 0, false));
        g.fillRoundedRectangle(sl.getX(), cy - 2.0f, sl.getWidth() * level, 4.0f, 2.0f);
        g.setColour(juce::Colours::white);
        g.fillEllipse(juce::Rectangle<float>(16.0f, 16.0f).withCentre({ sl.getX() + sl.getWidth() * level, cy }));
    }
}

void FxPage::drawVisual(juce::Graphics& g, int m, juce::Rectangle<float> v, const FxSettings& s) const {
    const auto accent = acc;
    g.setColour(juce::Colour(gridLine));
    for (int i = 1; i < 9; ++i) g.fillRect(v.getX() + v.getWidth() * (float) i / 9.0f, v.getY(), 1.0f, v.getHeight());
    juce::Path path;
    const float x0 = v.getX(), w = v.getWidth(), y0 = v.getY(), h = v.getHeight();
    if (m == filter) {
        auto xOf = [&](float f) { return x0 + w * (std::log10(f / 20.0f) / 3.0f); };   // 20 Hz .. 20 kHz
        const float q = 0.707f + s.resonance * 5.0f;
        for (int i = 0; i <= 200; ++i) {
            const float f = 20.0f * std::pow(1000.0f, (float) i / 200.0f);
            auto mag = [&](float fc, bool high) {
                const float r = high ? fc / f : f / fc;
                const float d = std::sqrt((1.0f - r * r) * (1.0f - r * r) + (r / q) * (r / q));
                return 1.0f / juce::jmax(1.0e-4f, d);
            };
            const float gain = mag(s.highPass, true) * mag(s.lowPass, false);
            const float dbv = juce::jlimit(-30.0f, 12.0f, juce::Decibels::gainToDecibels(gain));
            const float y = y0 + h * 0.42f - dbv / 30.0f * h * 0.5f;
            if (i == 0) path.startNewSubPath(x0 + w * (float) i / 200.0f, y); else path.lineTo(x0 + w * (float) i / 200.0f, y);
        }
        juce::Path fill(path); fill.lineTo(x0 + w, y0 + h); fill.lineTo(x0, y0 + h); fill.closeSubPath();
        g.setGradientFill(juce::ColourGradient(accent.withAlpha(0.32f), 0, y0, accent.withAlpha(0.0f), 0, y0 + h, false));
        g.fillPath(fill);
        g.setColour(accent); g.strokePath(path, juce::PathStrokeType(2.5f));
        g.setColour(juce::Colours::white);
        for (float f : { s.highPass, s.lowPass }) {
            const float x = xOf(f);
            const float y = path.getPointAlongPath(0.0f).y;   // fallback
            float best = y, bestDx = 1.0e9f;
            for (float t = 0.0f; t <= 1.0f; t += 0.005f) { const auto pt = path.getPointAlongPath(path.getLength() * t); if (std::abs(pt.x - x) < bestDx) { bestDx = std::abs(pt.x - x); best = pt.y; } }
            g.fillEllipse(juce::Rectangle<float>(10.0f, 10.0f).withCentre({ x, best }));
        }
    } else if (m == saturation) {
        const float gn = 1.0f + s.drive * 14.0f;
        juce::Path wave;
        for (int i = 0; i <= 200; ++i) {
            const float t = (float) i / 200.0f;
            const float x = std::sin(t * juce::MathConstants<float>::twoPi * 2.0f) * 0.9f;
            float y = (int) s.satType == 2 ? std::round(x * (2.0f + (1.0f - s.drive) * 14.0f)) / (2.0f + (1.0f - s.drive) * 14.0f)
                                           : std::tanh(x * gn * 0.5f + ((int) s.satType == 1 ? 0.12f * x * x * gn : 0.0f)) / std::tanh(gn * 0.5f + 0.4f);
            y = y * s.satMix + x * (1.0f - s.satMix);
            const float px = x0 + w * t, py = y0 + h * 0.5f - y * h * 0.4f;
            if (i == 0) { wave.startNewSubPath(px, y0 + h * 0.5f - x * h * 0.4f); path.startNewSubPath(px, py); }
            else { wave.lineTo(px, y0 + h * 0.5f - x * h * 0.4f); path.lineTo(px, py); }
        }
        g.setColour(juce::Colour(0xff2a303c)); g.strokePath(wave, juce::PathStrokeType(1.5f));
        g.setColour(accent); g.strokePath(path, juce::PathStrokeType(2.5f));
    } else if (m == compressor) {
        const float thrY = y0 + h * (-s.threshold / 40.0f) * 0.85f + 6.0f;
        for (int i = 0; i < 56; ++i) {
            const float lvl = 0.3f + 0.6f * std::abs(std::sin((float) i * 0.7f) * 0.6f + std::sin((float) i * 0.23f) * 0.4f);
            const float top = y0 + h - lvl * h;
            const auto bar = juce::Rectangle<float>(x0 + 8.0f + (float) i * (w - 16.0f) / 56.0f, top, 4.0f, y0 + h - top);
            g.setColour(juce::Colour(0xff262b36)); g.fillRoundedRectangle(bar, 2.0f);
            if (top < thrY) { g.setColour(acc); g.fillRoundedRectangle(bar.withBottom(thrY), 2.0f); }
        }
        g.setColour(warn);
        const float dash[] { 4.0f, 4.0f };
        g.drawDashedLine({ x0, thrY, x0 + w, thrY }, dash, 2, 1.0f);
        g.setFont(semi(11.0f));
        g.drawText(db(s.threshold), juce::Rectangle<float>(x0 + w - 90.0f, thrY - 16.0f, 84.0f, 14.0f), juce::Justification::centredRight, false);
    } else if (m == stereo) {
        juce::Random r(7);
        const juce::Point<float> base { x0 + w * 0.5f, y0 + h - 8.0f };
        g.setColour(juce::Colour(0xff20252f));
        g.drawLine(base.x, base.y, base.x - h, y0 + 6.0f); g.drawLine(base.x, base.y, base.x + h, y0 + 6.0f);
        const float spread = juce::jlimit(0.05f, 1.6f, s.width * 0.8f + s.chorus * 0.3f);
        for (int i = 0; i < 360; ++i) {
            const float a = (r.nextFloat() - 0.5f) * spread * 1.4f, rad = std::pow(r.nextFloat(), 0.6f) * (h - 18.0f);
            g.setColour(accent.withAlpha(0.25f + 0.6f * r.nextFloat()));
            g.fillEllipse(base.x + std::sin(a) * rad * 1.9f - 1.2f, base.y - std::cos(a) * rad - 1.2f, 2.4f, 2.4f);
        }
        g.setColour(quiet); g.setFont(semi(11.0f));
        g.drawText("L", juce::Rectangle<float>(x0 + 10.0f, y0 + h - 22.0f, 20.0f, 14.0f), juce::Justification::centredLeft, false);
        g.drawText("R", juce::Rectangle<float>(x0 + w - 30.0f, y0 + h - 22.0f, 20.0f, 14.0f), juce::Justification::centredRight, false);
    } else if (m == delay) {
        static constexpr float beats[] { 1.0f, 0.75f, 0.5f, 0.25f };
        const float step = beats[juce::jlimit(0, 3, (int) s.delayTime)] * w / 4.5f;
        float level = 1.0f;
        for (int i = 0; i < 12 && x0 + 18.0f + step * (float) i < x0 + w - 10.0f; ++i) {
            const float bh = (h - 22.0f) * level;
            const bool right = s.pingPong > 0.5f && i % 2 == 1;
            g.setColour((right ? acc2 : acc).withAlpha(i == 0 ? 1.0f : 0.85f));
            g.fillRoundedRectangle(juce::Rectangle<float>(x0 + 18.0f + step * (float) i, y0 + h - 10.0f - bh, 11.0f, bh), 4.0f);
            level *= i == 0 ? s.delayMix * 2.5f + 0.15f : s.feedback;
            level = juce::jmin(level, 1.0f);
        }
    } else if (m == reverb) {
        const float decay = 1.5f + (1.0f - s.size) * 6.0f;
        const float pre = s.preDelayMs / 100.0f * 0.08f;
        juce::Path top, bottom;
        for (int i = 0; i <= 240; ++i) {
            const float t = (float) i / 240.0f;
            const float env = t < pre ? 0.0f : (t < pre + 0.04f ? (t - pre) / 0.04f : std::exp(-(t - pre - 0.04f) * decay));
            const float jitter = 0.7f + 0.3f * std::sin((float) i * 1.7f) * std::sin((float) i * 0.31f);
            const float a = env * jitter * (0.4f + s.reverbMix) * h * 0.42f;
            const float px = x0 + w * t;
            if (i == 0) { top.startNewSubPath(px, y0 + h * 0.5f - a); bottom.startNewSubPath(px, y0 + h * 0.5f + a); }
            else { top.lineTo(px, y0 + h * 0.5f - a); bottom.lineTo(px, y0 + h * 0.5f + a); }
        }
        juce::Path fill(top);
        for (int i = 240; i >= 0; --i) { const auto p = bottom.getPointAlongPath(bottom.getLength() * (float) i / 240.0f); fill.lineTo(p); }
        fill.closeSubPath();
        g.setGradientFill(juce::ColourGradient(accent.withAlpha(0.6f), x0, 0, accent.withAlpha(0.05f), x0 + w, 0, false));
        g.fillPath(fill);
        g.setColour(accent.withAlpha(0.9f)); g.strokePath(top, juce::PathStrokeType(1.4f));
    }
}
