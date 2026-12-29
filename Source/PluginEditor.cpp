#include "PluginEditor.h"
#include "EmbeddedFonts.h"
#include "Sets.h"
#include <MelodyCodeManual.h>

namespace {
const char* noteNames[] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
const char* roman[] { "I", "II", "III", "IV", "V", "VI", "VII" };
juce::String utf8(const char* s) { return juce::String::fromUTF8(s); }

// ---- files for SALVAR / ARRASTAR (same fixes as Chord Code on Windows) ----------------------
// Everything goes through juce::File (wide Win32 API), so an accented user folder (C:\Users\João)
// works. A write is checked on disk afterwards, because antivirus or "Controlled folder access"
// can drop it silently.
bool isPlainAscii(const juce::String& text) {
    for (auto c : text) if (c > 127) return false;
    return true;
}

bool writeBytes(const juce::File& file, const void* data, size_t size, juce::String& error) {
    if (const auto made = file.getParentDirectory().createDirectory(); made.failed()) { error = made.getErrorMessage(); return false; }
    if (!file.replaceWithData(data, size)) {
        // replaceWithData writes a temp file and renames it; some antivirus / OneDrive setups block the rename
        juce::FileOutputStream out(file);
        if (!out.openedOk()) { error = out.getStatus().failed() ? out.getStatus().getErrorMessage() : juce::String::fromUTF8("sem permiss\xc3\xa3o de escrita"); return false; }
        out.setPosition(0); out.truncate(); out.write(data, size); out.flush();
        if (out.getStatus().failed()) { error = out.getStatus().getErrorMessage(); return false; }
    }
    if (!file.existsAsFile() || file.getSize() != (juce::int64) size) {
        error = juce::String::fromUTF8("o arquivo n\xc3\xa3o ficou no disco (antiv\xc3\xadrus ou Acesso Controlado a Pastas?)");
        return false;
    }
    return true;
}

// Where drag files are written, best first: plain-ASCII folders first (a few hosts mishandle dropped paths
// with accents), protected folders (Documents, Music) last (Windows "Controlled folder access" blocks DAWs).
juce::Array<juce::File> dragFolders() {
    const auto sub = [](const juce::File& base) { return base.getChildFile("Audio Makers").getChildFile("Melody Code"); };
    juce::Array<juce::File> candidates;
    candidates.add(sub(juce::File::getSpecialLocation(juce::File::tempDirectory)));
   #if JUCE_WINDOWS
    if (const auto local = juce::SystemStats::getEnvironmentVariable("LOCALAPPDATA", {}); local.isNotEmpty()) candidates.add(sub(juce::File(local)).getChildFile("Arrastar"));
    if (const auto pub = juce::SystemStats::getEnvironmentVariable("PUBLIC", {}); pub.isNotEmpty()) candidates.add(sub(juce::File(pub)).getChildFile("Arrastar"));
    candidates.add(sub(juce::File::getSpecialLocation(juce::File::commonApplicationDataDirectory)).getChildFile("Arrastar"));
   #endif
    candidates.add(sub(juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)).getChildFile("Arrastar"));
    candidates.add(sub(juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)));
    candidates.add(sub(juce::File::getSpecialLocation(juce::File::userMusicDirectory)));
    juce::Array<juce::File> ascii, other;
    for (const auto& dir : candidates) {
        if (dir.getFullPathName().length() < 4 || ascii.contains(dir) || other.contains(dir)) continue;
        (isPlainAscii(dir.getFullPathName()) ? ascii : other).add(dir);
    }
    ascii.addArray(other);
    return ascii;
}
bool isBlack(int m) { const int pc = m % 12; return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10; }
}

// ---------------------------------------------------------------- look and feel
MelodyLook::MelodyLook() {
    using namespace Theme;
    setColour(juce::ComboBox::textColourId, fg);
    setColour(juce::ComboBox::backgroundColourId, panel2);
    setColour(juce::ComboBox::outlineColourId, line);
    setColour(juce::ComboBox::arrowColourId, mute);
    setColour(juce::PopupMenu::backgroundColourId, panel2);
    setColour(juce::PopupMenu::textColourId, fg);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, acc.withAlpha(0.18f));
    setColour(juce::PopupMenu::highlightedTextColourId, acc);
    setColour(juce::PopupMenu::headerTextColourId, mute);
    setColour(juce::Slider::textBoxTextColourId, fg);
    setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
}

void MelodyLook::drawComboBox(juce::Graphics& g, int w, int h, bool down, int, int, int, int, juce::ComboBox& box) {
    using namespace Theme;
    auto r = juce::Rectangle<float>(0, 0, (float) w, (float) h).reduced(0.5f);
    const bool small = h < 34, over = box.isMouseOver(true), open = box.isPopupActive() || down;
    const float radius = small ? 8.0f : AMUI::Size::radiusControl;
    g.setColour(small ? bg : (over ? hover : panel2));
    g.fillRoundedRectangle(r, radius);
    g.setColour(open ? acc : over || box.hasKeyboardFocus(false) ? acc.withAlpha(0.6f) : line);
    g.drawRoundedRectangle(r, radius, 1.0f);
    const float s = small ? 14.0f : 16.0f;
    drawIcon(g, Icon::chevron, { (float) w - (small ? 8.0f : 14.0f) - s, ((float) h - s) * 0.5f, s, s }, open || over ? acc : mute);
}

void MelodyLook::positionComboBoxText(juce::ComboBox& box, juce::Label& label) {
    const bool small = box.getHeight() < 34;
    label.setBounds(small ? 4 : 8, 1, box.getWidth() - (small ? 24 : 40), box.getHeight() - 2);
    label.setFont(small ? Theme::semi(13.0f) : Theme::semi(15.0f));
}

void MelodyLook::drawPopupMenuBackground(juce::Graphics& g, int w, int h) {
    g.fillAll(Theme::panel2);
    g.setColour(Theme::line2);
    g.drawRect(0, 0, w, h);
}

void MelodyLook::drawLinearSlider(juce::Graphics& g, int x, int y, int w, int h, float pos, float, float,
                                  juce::Slider::SliderStyle, juce::Slider&) {
    const float cy = (float) y + (float) h * 0.5f;
    auto track = juce::Rectangle<float>((float) x, cy - 2, (float) w, 4);
    g.setColour(Theme::line2);
    g.fillRoundedRectangle(track, 2);
    g.setGradientFill(Theme::accent(track));
    g.fillRoundedRectangle(track.withRight(pos), 2);
    g.setColour(Theme::acc.withAlpha(0.35f));
    g.fillEllipse(pos - 11, cy - 11, 22, 22);
    g.setColour(Theme::fg);
    g.fillEllipse(pos - 8, cy - 8, 16, 16);
}

// ---------------------------------------------------------------- small widgets

// Hover explanations: a small dark card with the accent border, wrapped to a readable width.
namespace { juce::TextLayout tooltipLayout(const juce::String& text) {
    juce::AttributedString a; a.setJustification(juce::Justification::centredLeft);
    a.append(text, Theme::font(13.0f), Theme::fg);
    juce::TextLayout l; l.createLayoutWithBalancedLineLengths(a, 300.0f);
    return l;
} }

juce::Rectangle<int> MelodyLook::getTooltipBounds(const juce::String& text, juce::Point<int> pos, juce::Rectangle<int> parent) {
    const auto l = tooltipLayout(text);
    const int w = (int) l.getWidth() + 28, h = (int) l.getHeight() + 20;
    return juce::Rectangle<int>(pos.x > parent.getCentreX() ? pos.x - (w + 12) : pos.x + 12, pos.y > parent.getCentreY() ? pos.y - (h + 8) : pos.y + 18, w, h)
        .constrainedWithin(parent);
}

void MelodyLook::drawTooltip(juce::Graphics& g, const juce::String& text, int w, int h) {
    const auto r = juce::Rectangle<float>(0, 0, (float) w, (float) h);
    g.setColour(Theme::panel2); g.fillRoundedRectangle(r, 8);
    g.setColour(Theme::line2); g.drawRoundedRectangle(r.reduced(0.5f), 8, 1);
    tooltipLayout(text).draw(g, r.reduced(14, 10));
}


// Audio Makers UI buttons: same corner (10) and the same 13 px SemiBold label for every size; only GERAR is the hero.
void ActionButton::paintButton(juce::Graphics& g, bool over, bool down) {
    using namespace Theme;
    auto r = getLocalBounds().toFloat().reduced(0.5f);
    const float radius = AMUI::Size::radiusControl;
    const bool enabled = isEnabled();
    juce::Colour textColour, iconColour;
    if (isAccent) {
        juce::Path p; p.addRoundedRectangle(r, radius);
        if (enabled) juce::DropShadow(acc.withAlpha(over ? 0.38f : 0.24f), hero ? 22 : 14, { 0, 4 }).drawForPath(g, p);
        g.setGradientFill(accent(r));
        g.fillPath(p);
        if (over) { g.setColour(juce::Colours::white.withAlpha(0.08f)); g.fillPath(p); }
        if (down || !enabled) { g.setColour(juce::Colours::black.withAlpha(0.18f)); g.fillPath(p); }
        textColour = iconColour = ink;
    } else {
        g.setColour(down ? panel : over ? hover : panel2);
        g.fillRoundedRectangle(r, radius);
        g.setColour(lit ? acc : over ? acc.withAlpha(0.6f) : line);
        g.drawRoundedRectangle(r, radius, lit ? 1.5f : 1.0f);
        textColour = lit ? acc : fg;
        iconColour = lit || over ? acc : mute;
    }
    juce::Font f = hero ? semi(15.0f).withExtraKerningFactor(AMUI::kerningHero) : button(13.0f);
    const float iconSize = (float) AMUI::Size::icon, gap = 8.0f;
    const auto text = getButtonText();
    float tw = juce::GlyphArrangement::getStringWidth(f, text);
    const float room = r.getWidth() - 24.0f - (icon == Icon::none ? 0.0f : iconSize + gap);
    if (tw > room) { f = button(12.0f); tw = juce::GlyphArrangement::getStringWidth(f, text); }
    g.setFont(f);
    if (icon == Icon::none || tw > room) {
        g.setColour(textColour);
        g.drawFittedText(text, getLocalBounds().reduced(8, 0), juce::Justification::centred, 1, 0.9f);
        return;
    }
    const float total = iconSize + gap + tw;
    const float x0 = std::round(r.getCentreX() - total / 2);
    drawIcon(g, icon, { x0, r.getCentreY() - iconSize / 2, iconSize, iconSize }, iconColour);
    g.setColour(textColour);
    g.drawText(text, juce::Rectangle<float>(x0 + iconSize + gap, r.getY(), tw + 4, r.getHeight()), juce::Justification::centredLeft);
}

void IconButton::paintButton(juce::Graphics& g, bool over, bool down) {
    using namespace Theme;
    auto r = getLocalBounds().toFloat().reduced(0.5f);
    if (ghost) {
        if (over || down) { g.setColour(down ? line : line.withAlpha(0.7f)); g.fillRoundedRectangle(r, 8.0f); }
        drawIcon(g, icon, juce::Rectangle<float>(16, 16).withCentre(r.getCentre()), over ? acc : mute);
        return;
    }
    g.setColour(down ? panel : over ? hover : panel2);
    g.fillRoundedRectangle(r, AMUI::Size::radiusControl);
    g.setColour(over ? acc.withAlpha(0.6f) : line);
    g.drawRoundedRectangle(r, AMUI::Size::radiusControl, 1.0f);
    drawIcon(g, icon, juce::Rectangle<float>(20, 20).withCentre(r.getCentre()), over ? acc : mute);
    if (dot) {
        const auto c = juce::Point<float>(r.getRight() - 2, r.getY() + 2);
        g.setColour(bg); g.fillEllipse(juce::Rectangle<float>(14, 14).withCentre(c));
        g.setColour(warn); g.fillEllipse(juce::Rectangle<float>(9, 9).withCentre(c));
    }
}

// ---------------------------------------------------------------------------

void ModalOverlay::present(juce::Component& owner, std::unique_ptr<juce::Component> panel, float scale, bool lock) {
    const bool was = isPresenting();
    locked = lock;
    if (content) removeChildComponent(content.get());
    content = std::move(panel);
    uiScale = scale;
    if (!was) {
        setVisible(false);
        // blur: shrink the snapshot, soften it, stretch it back when drawn
        const auto snap = owner.createComponentSnapshot(owner.getLocalBounds(), true, 1.0f);
        const int w = juce::jmax(1, snap.getWidth() / 6), h = juce::jmax(1, snap.getHeight() / 6);
        juce::Image small(juce::Image::ARGB, w, h, true);
        {
            juce::Graphics g(small);
            g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
            g.drawImage(snap, 0, 0, w, h, 0, 0, snap.getWidth(), snap.getHeight());
        }
        juce::ImageConvolutionKernel kernel(7);
        kernel.createGaussianBlur(2.2f);
        kernel.applyToImage(small, small, small.getBounds());
        backdrop = small;
        reveal = 0;
    }
    setBounds(owner.getLocalBounds());
    addAndMakeVisible(*content);
    layoutPanel();
    setVisible(true);
    toFront(true);
    if (!was) startTimerHz(60);
}

void ModalOverlay::dismiss() {
    if (!content) return;
    stopTimer();
    removeChildComponent(content.get());
    juce::MessageManager::callAsync([old = std::shared_ptr<juce::Component>(content.release())] {});
    backdrop = {};
    locked = false;
    setVisible(false);
}

void ModalOverlay::rescale(juce::Rectangle<int> bounds, float scale) {
    if (!content) return;
    uiScale = scale;
    setBounds(bounds);
    layoutPanel();
    repaint();
}

void ModalOverlay::layoutPanel() {
    if (!content) return;
    const float ease = 1.0f - std::pow(1.0f - reveal, 3.0f);
    // a tall panel (settings) shrinks to fit the window
    const float fit = juce::jmin(uiScale, ((float) getHeight() - 24.0f) / (float) juce::jmax(1, content->getHeight()));
    const float w = (float) content->getWidth() * fit, h = (float) content->getHeight() * fit;
    const float x = ((float) getWidth() - w) * 0.5f, y = ((float) getHeight() - h) * 0.5f + (1.0f - ease) * 14.0f;
    content->setTopLeftPosition(0, 0);
    content->setTransform(juce::AffineTransform::scale(fit).translated(x, y));
    content->setAlpha(ease);
}

void ModalOverlay::timerCallback() {
    reveal = juce::jmin(1.0f, reveal + 1.0f / 9.0f);
    layoutPanel();
    repaint();
    if (reveal >= 1.0f) stopTimer();
}

void ModalOverlay::paint(juce::Graphics& g) {
    const float ease = 1.0f - std::pow(1.0f - reveal, 3.0f);
    if (backdrop.isValid()) {
        g.setOpacity(ease);
        g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        g.drawImage(backdrop, getLocalBounds().toFloat());
        g.setOpacity(1.0f);
    }
    g.setColour(juce::Colour(0xff040506).withAlpha(0.58f * ease));
    g.fillAll();
    if (content) {
        juce::Path shape;
        shape.addRoundedRectangle(content->getBounds().toFloat().transformedBy(content->getTransform()), 16.0f * uiScale);
        juce::DropShadow(juce::Colours::black.withAlpha(0.6f * ease), juce::roundToInt(40.0f * uiScale), { 0, juce::roundToInt(14.0f * uiScale) }).drawForPath(g, shape);
    }
}

void ModalOverlay::mouseUp(const juce::MouseEvent& e) {
    if (content && !locked && !content->getBounds().toFloat().transformedBy(content->getTransform()).contains(e.position)) dismiss();
}

bool ModalOverlay::keyPressed(const juce::KeyPress& k) {
    if (k == juce::KeyPress::escapeKey) { if (!locked) dismiss(); return true; }
    return false;
}

// ---------------------------------------------------------------------------

SettingsPanel::SettingsPanel(MelodyCodeProcessor& p, UpdateStatus& u, std::function<void()> c, std::function<void()> ch, std::function<void()> cu)
    : proc(p), update(u), close(std::move(c)), changed(std::move(ch)), checkUpdate(std::move(cu)) {
    setSize(panelWidth, 868);
    startTimerHz(4);   // keeps the DAW tempo readout fresh
}

void SettingsPanel::paint(juce::Graphics& g) {
    using namespace Theme;
    auto all = getLocalBounds().toFloat();
    g.setColour(panel);
    g.fillRoundedRectangle(all, AMUI::Size::radiusWindow);
    g.setGradientFill(juce::ColourGradient(acc.withAlpha(0.10f), 0, 0, acc.withAlpha(0.0f), 0, 90, false));
    g.fillRoundedRectangle(all, AMUI::Size::radiusWindow);
    g.setColour(line);
    g.drawRoundedRectangle(all.reduced(0.5f), AMUI::Size::radiusWindow, 1);

    auto section = [&](const juce::String& t, float y) {
        g.setColour(mute); g.setFont(label());
        g.drawText(t, juce::Rectangle<float>(18, y, 260, 16), juce::Justification::centredLeft);
    };
    auto divider = [&](float y) { g.setColour(line); g.fillRect(18.0f, y, panelWidth - 36.0f, 1.0f); };
    auto toggle = [&](juce::Rectangle<float> row, const juce::String& title, bool on, const juce::String& note) {
        g.setColour(isOver(row) ? hover : panel2);
        g.fillRoundedRectangle(row, 10);
        g.setColour(fg); g.setFont(semi(14.0f));
        g.drawText(title, row.withTrimmedLeft(12), juce::Justification::centredLeft);
        auto track = juce::Rectangle<float>(40, 22).withCentre({ row.getRight() - 32, row.getCentreY() });
        if (on) g.setGradientFill(accent(track)); else g.setColour(line2);
        g.fillRoundedRectangle(track, 11);
        g.setColour(fg);
        g.fillEllipse(juce::Rectangle<float>(16, 16).withCentre({ on ? track.getRight() - 11 : track.getX() + 11, track.getCentreY() }));
        if (note.isNotEmpty()) { g.setColour(mute); g.setFont(font(12.5f)); g.drawText(note, row.withTrimmedRight(62), juce::Justification::centredRight); }
    };

    auto mark = juce::Rectangle<float>(18, 18, 34, 34);
    g.setColour(acc.withAlpha(0.12f)); g.fillRoundedRectangle(mark, 9);
    g.setColour(acc.withAlpha(0.35f)); g.drawRoundedRectangle(mark.reduced(0.5f), 9, 1);
    drawIcon(g, Icon::gear, juce::Rectangle<float>(18, 18).withCentre(mark.getCentre()), acc);
    g.setColour(mute); g.setFont(label());
    g.drawText(juce::String::fromUTF8("CONFIGURAÇÕES"), 62, 17, 200, 16, juce::Justification::centredLeft);
    g.setColour(fg); g.setFont(font(18.0f, true));
    g.drawText("Melody Code", 62, 32, 140, 24, juce::Justification::centredLeft);
    auto ver = juce::Rectangle<float>(190, 34, 62, 22);
    g.setColour(acc.withAlpha(0.12f)); g.fillRoundedRectangle(ver, 11);
    g.setColour(acc.withAlpha(0.4f)); g.drawRoundedRectangle(ver.reduced(0.5f), 11, 1);
    g.setColour(acc); g.setFont(semi(12.5f));
    g.drawText("v" JucePlugin_VersionString, ver, juce::Justification::centred);
    {
        const auto c = closeArea();
        if (isOver(c)) { g.setColour(line); g.fillRoundedRectangle(c, 8); }
        drawIcon(g, Icon::close, juce::Rectangle<float>(16, 16).withCentre(c.getCentre()), isOver(c) ? fg : mute);
    }
    divider(70);

    section("TEMPO", 80);
    const bool synced = proc.syncToHost.load();
    toggle(syncRow(), "Sincronizar com a DAW", synced, synced && proc.hostIsPlaying() ? juce::String::fromUTF8("tocando junto") : juce::String());
    for (size_t i = 0; i < bpmValues.size(); ++i) {
        const auto r = chip(i);
        const bool active = proc.bpm == bpmValues[i];
        if (active) { g.setGradientFill(accent(r)); g.fillRoundedRectangle(r, 8); }
        else {
            g.setColour(isOver(r) ? hover : panel2); g.fillRoundedRectangle(r, 8);
            g.setColour(isOver(r) ? acc.withAlpha(0.7f) : line); g.drawRoundedRectangle(r.reduced(0.5f), 8, 1);
        }
        g.setColour(active ? ink : fg); g.setFont(semi(14.0f));
        g.drawText(juce::String(bpmValues[i]), r, juce::Justification::centred);
    }
    g.setColour(quiet.brighter(0.4f)); g.setFont(font(12.0f));
    g.drawFittedText(juce::String::fromUTF8("Com a DAW tocando, o loop segue o tempo e o compasso dela. Parada, usa o BPM acima."),
                     juce::Rectangle<int>(18, 224, panelWidth - 36, 32), juce::Justification::centredLeft, 2, 1.0f);
    divider(258);

    section("MIDI", 266);
    toggle(midiRow(), "Enviar MIDI para a DAW", proc.midiOut.load(), {});
    g.setColour(quiet.brighter(0.4f)); g.setFont(font(12.0f));
    g.drawFittedText(juce::String::fromUTF8("Melodia no canal 1, grave no 2 e acordes no 3, pra gravar ou tocar com outro instrumento."),
                     juce::Rectangle<int>(18, 334, panelWidth - 36, 32), juce::Justification::centredLeft, 2, 1.0f);
    divider(372);

    section("ARRASTAR", 380);
    toggle(dragRow(), "Incluir acordes e grave", proc.dragAllLayers.load(), {});
    g.setColour(quiet.brighter(0.4f)); g.setFont(font(12.0f));
    g.drawFittedText(juce::String::fromUTF8("Desligado, os botões MIDI e WAV levam só a melodia. Ligado, levam melodia, acordes e grave."),
                     juce::Rectangle<int>(18, 448, panelWidth - 36, 32), juce::Justification::centredLeft, 2, 1.0f);
    divider(486);

    section("JANELA", 494);
    {
        const float current = windowScale ? windowScale() : 1.0f;
        for (size_t i = 0; i < scaleValues.size(); ++i) {
            const auto r = scaleChip(i);
            const bool active = std::abs(current - scaleValues[i]) < 0.01f;
            if (active) { g.setGradientFill(accent(r)); g.fillRoundedRectangle(r, 8); }
            else {
                g.setColour(isOver(r) ? hover : panel2); g.fillRoundedRectangle(r, 8);
                g.setColour(isOver(r) ? acc.withAlpha(0.7f) : line); g.drawRoundedRectangle(r.reduced(0.5f), 8, 1);
            }
            g.setColour(active ? ink : fg); g.setFont(semi(14.0f));
            g.drawText(juce::String(juce::roundToInt(scaleValues[i] * 100)) + "%", r, juce::Justification::centred);
        }
        g.setColour(mute); g.setFont(font(12.0f));
        g.drawText(juce::String::fromUTF8("Tamanho padrão ao abrir o plugin"), juce::Rectangle<float>(18, 554, panelWidth - 36.0f, 16), juce::Justification::centredLeft);
    }
    divider(576);

    section(juce::String::fromUTF8("LICENÇA"), 582);
    {
        const auto row = licenseRow();
        g.setColour(isOver(row) ? hover : panel2);
        g.fillRoundedRectangle(row, 10);
        g.setColour(fg); g.setFont(semi(13.5f));
        const auto mail = licenseEmail ? licenseEmail() : juce::String();
        g.drawFittedText(mail.isNotEmpty() ? mail : juce::String::fromUTF8("Não ativada"), row.withTrimmedLeft(12).withTrimmedRight(80).toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);
        g.setColour(isOver(row) ? acc : mute); g.setFont(semi(12.5f));
        g.drawText("Trocar", row.withTrimmedRight(14), juce::Justification::centredRight);
    }
    divider(656);

    section(juce::String::fromUTF8("ATUALIZAÇÃO"), 664);
    {
        const auto row = updateRow();
        g.setColour(isOver(row) ? hover : panel2);
        g.fillRoundedRectangle(row, 10);
        const bool avail = update.state == UpdateStatus::available;
        g.setColour(fg); g.setFont(semi(14.0f));
        g.drawText(avail ? juce::String::fromUTF8("Baixar atualização") : juce::String::fromUTF8("Verificar atualização"), row.withTrimmedLeft(12), juce::Justification::centredLeft);
        juce::String note;
        switch (update.state) {
            case UpdateStatus::checking:  note = "verificando..."; break;
            case UpdateStatus::upToDate:  note = juce::String::fromUTF8("você está em dia"); break;
            case UpdateStatus::available: note = "v" + update.latest + juce::String::fromUTF8(" disponível"); break;
            case UpdateStatus::failed:    note = juce::String::fromUTF8("sem conexão"); break;
            case UpdateStatus::idle:      break;
        }
        g.setColour(avail ? warn : mute);
        g.setFont(font(12.5f));
        g.drawText(note, row.withTrimmedRight(14), juce::Justification::centredRight);
    }
    divider(740);

    section("TUTORIAL", 748);
    for (int i = 0; i < 2; ++i) {
        const auto row = i == 0 ? manualRow() : welcomeRow();
        g.setColour(isOver(row) ? hover : panel2);
        g.fillRoundedRectangle(row, 10);
        drawIcon(g, i == 0 ? Icon::note : Icon::sparkle, juce::Rectangle<float>(16, 16).withCentre({ row.getX() + 20, row.getCentreY() }), isOver(row) ? acc : mute);
        g.setColour(fg); g.setFont(semi(13.5f));
        g.drawText(i == 0 ? juce::String("Manual (PDF)") : juce::String("Boas-vindas"), row.withTrimmedLeft(36), juce::Justification::centredLeft);
    }
    divider(824);
    g.setColour(mute); g.setFont(font(12.0f));
    g.drawText("Audio Makers", juce::Rectangle<float>(18, 836, 200, 20), juce::Justification::centredLeft);
}

void SettingsPanel::mouseUp(const juce::MouseEvent& e) {
    const auto p = e.position;
    if (closeArea().contains(p)) { if (close) close(); return; }
    if (syncRow().contains(p)) proc.syncToHost = !proc.syncToHost.load();
    else if (midiRow().contains(p)) proc.midiOut = !proc.midiOut.load();
    else if (dragRow().contains(p)) proc.dragAllLayers = !proc.dragAllLayers.load();
    else if (licenseRow().contains(p)) { if (changeLicense) changeLicense(); return; }
    else if (manualRow().contains(p)) { if (openManual) openManual(); return; }
    else if (welcomeRow().contains(p)) { if (showWelcome) showWelcome(); return; }
    else if (updateRow().contains(p)) {
        if (update.state == UpdateStatus::available && update.url.isNotEmpty()) juce::URL(update.url).launchInDefaultBrowser();
        else if (update.state != UpdateStatus::checking && checkUpdate) checkUpdate();
    }
    else {
        for (size_t i = 0; i < bpmValues.size(); ++i) if (chip(i).contains(p)) proc.bpm = bpmValues[i];
        for (size_t i = 0; i < scaleValues.size(); ++i)
            if (scaleChip(i).contains(p) && setWindowScale) { setWindowScale(scaleValues[i]); return; }
    }
    if (changed) changed();
    repaint();
}

// ---------------------------------------------------------------------------

LicensePanel::LicensePanel(Mode m, juce::String currentEmail) : mode(m), email(std::move(currentEmail)) {
    using namespace Theme;
    field.setFont(font(15.0f));
    field.setTextToShowWhenEmpty("seuemail@gmail.com", quiet.brighter(0.3f));
    field.setIndents(40, 12);
    field.setJustification(juce::Justification::centredLeft);
    field.setColour(juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);   // the rounded box is painted by the panel
    field.setColour(juce::TextEditor::textColourId, fg);
    field.setColour(juce::TextEditor::highlightColourId, acc.withAlpha(0.35f));
    field.setColour(juce::TextEditor::highlightedTextColourId, fg);
    field.setColour(juce::CaretComponent::caretColourId, acc);
    field.setColour(juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
    field.setColour(juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
    field.setInputRestrictions(254);
    if (mode == Mode::revoked) field.setText(email, false);
    field.onReturnKey = [this] { submit(); };
    field.onTextChange = [this] { if (failed) { failed = false; message.clear(); } repaint(); };
    addAndMakeVisible(field);
    addAndMakeVisible(activate);
    addChildComponent(cancel);
    cancel.setVisible(mode == Mode::change);
    closeBtn.ghost = true;
    addChildComponent(closeBtn);
    closeBtn.setVisible(mode == Mode::change);
    closeBtn.onClick = [this] { if (onCancel) onCancel(); };
    for (auto* b : { &activate, &cancel }) b->setMouseCursor(juce::MouseCursor::PointingHandCursor);
    activate.onClick = [this] { submit(); };
    cancel.onClick = [this] { if (onCancel) onCancel(); };
    setSize(400, 316);
}

void LicensePanel::visibilityChanged() {
    if (isShowing()) juce::MessageManager::callAsync([safe = juce::Component::SafePointer<juce::TextEditor>(&field)] {
        if (safe != nullptr && safe->isShowing()) safe->grabKeyboardFocus();
    });
}

void LicensePanel::submit() {
    if (busy) return;
    busy = true;
    failed = false;
    message = juce::String::fromUTF8("Verificando sua compra...");
    activate.setEnabled(false);
    activate.setButtonText("VERIFICANDO...");
    field.setReadOnly(true);
    repaint();
    if (onSubmit) onSubmit(field.getText());
}

void LicensePanel::finish(bool ok, const juce::String& text) {
    busy = false;
    failed = !ok;
    message = text;
    activate.setEnabled(true);
    activate.setButtonText("ATIVAR");
    field.setReadOnly(false);
    repaint();
}

// Audio Makers UI dialog: 24 px padding, key badge, one field, the two buttons the same size with ATIVAR on the right.
void LicensePanel::resized() {
    field.setBounds(24, 164, getWidth() - 48, AMUI::Size::field);
    closeBtn.setBounds(getWidth() - 44, 16, 28, 28);
    auto row = juce::Rectangle<int>(24, getHeight() - 24 - AMUI::Size::button, getWidth() - 48, AMUI::Size::button);
    activate.setBounds(row.removeFromRight(cancel.isVisible() ? 128 : 160));
    if (cancel.isVisible()) { row.removeFromRight(10); cancel.setBounds(row.removeFromRight(128)); }
}

void LicensePanel::paint(juce::Graphics& g) {
    using namespace Theme;
    auto all = getLocalBounds().toFloat();
    g.setColour(panel);
    g.fillRoundedRectangle(all, AMUI::Size::radiusWindow);
    g.setGradientFill(juce::ColourGradient(acc.withAlpha(0.10f), 0, 0, acc.withAlpha(0.0f), 0, 96, false));
    g.fillRoundedRectangle(all, AMUI::Size::radiusWindow);
    g.setColour(line);
    g.drawRoundedRectangle(all.reduced(0.5f), AMUI::Size::radiusWindow, 1);

    auto badge = juce::Rectangle<float>(24, 24, 40, 40);
    g.setColour(acc.withAlpha(0.12f)); g.fillRoundedRectangle(badge, 10);
    g.setColour(acc.withAlpha(0.35f)); g.drawRoundedRectangle(badge.reduced(0.5f), 10, 1);
    drawIcon(g, Icon::key, juce::Rectangle<float>(20, 20).withCentre(badge.getCentre()), acc);
    g.setColour(mode == Mode::revoked ? danger : mute); g.setFont(label());
    g.drawText(juce::String::fromUTF8(mode == Mode::revoked ? "LICENÇA DESATIVADA" : "LICENÇA"), 78, 25, 240, 16, juce::Justification::centredLeft);
    g.setColour(fg); g.setFont(font(18.0f, true));
    g.drawText(juce::String::fromUTF8(mode == Mode::activate ? "Ative o Melody Code" : mode == Mode::revoked ? "Seu acesso foi desativado"
                                                                                                        : "Trocar e-mail da licença"),
               78, 41, getWidth() - 126, 24, juce::Justification::centredLeft);

    juce::String text;
    if (mode == Mode::activate)
        text = juce::String::fromUTF8("Digite o e-mail usado na compra do Melody Code.");
    else if (mode == Mode::revoked)
        text = juce::String::fromUTF8("O acesso de ") + email + juce::String::fromUTF8(" não está mais ativo. Informe um e-mail com acesso ativo.");
    else
        text = juce::String::fromUTF8("Informe outro e-mail com acesso ativo ao Melody Code.");
    g.setColour(mute); g.setFont(font(14.0f));
    g.drawFittedText(text, 24, 82, getWidth() - 48, 42, juce::Justification::topLeft, 2, 1.0f);

    g.setColour(mute); g.setFont(label());
    g.drawText(juce::String::fromUTF8("E-MAIL DA COMPRA"), 24, 142, 240, 16, juce::Justification::centredLeft);
    {   // the field's box: focused from the moment the panel opens
        const auto box = field.getBounds().toFloat();
        g.setColour(acc.withAlpha(0.12f)); g.drawRoundedRectangle(box.expanded(2.0f), AMUI::Size::radiusControl + 2, 3.0f);
        g.setColour(bg); g.fillRoundedRectangle(box, AMUI::Size::radiusControl);
        g.setColour(acc.withAlpha(0.8f)); g.drawRoundedRectangle(box.reduced(0.5f), AMUI::Size::radiusControl, 1.0f);
        drawIcon(g, Icon::mail, { box.getX() + 14, box.getCentreY() - 8, 16.0f, 16.0f }, acc);
    }
    g.setColour(message.isNotEmpty() ? (failed ? danger : mute) : quiet.brighter(0.2f));
    g.setFont(font(12.5f));
    g.drawFittedText(message.isNotEmpty() ? message : juce::String::fromUTF8("Verificação só na primeira vez; depois funciona offline."),
                     24, 214, getWidth() - 48, 30, juce::Justification::topLeft, 2, 1.0f);
}


// ---------------------------------------------------------------- welcome
WelcomePanel::WelcomePanel() {
    setSize(640, 540);
    start.onClick = [this] { if (onClose) onClose(); };
    manual.onClick = [this] { if (onManual) onManual(); };
    for (auto* b : { &start, &manual }) { b->setMouseCursor(juce::MouseCursor::PointingHandCursor); addAndMakeVisible(b); }
}

void WelcomePanel::resized() {
    manual.setBounds(28, getHeight() - 76, 260, AMUI::Size::buttonLarge);
    start.setBounds(getWidth() - 28 - 200, getHeight() - 76, 200, AMUI::Size::buttonLarge);
}

void WelcomePanel::paint(juce::Graphics& g) {
    using namespace Theme;
    auto all = getLocalBounds().toFloat();
    g.setColour(panel);
    g.fillRoundedRectangle(all, AMUI::Size::radiusWindow);
    g.setGradientFill(juce::ColourGradient(acc.withAlpha(0.14f), 0, 0, acc2.withAlpha(0.0f), all.getWidth(), 220, false));
    g.fillRoundedRectangle(all, AMUI::Size::radiusWindow);
    g.setColour(line);
    g.drawRoundedRectangle(all.reduced(0.5f), AMUI::Size::radiusWindow, 1);
    auto logo = juce::Rectangle<float>(28, 28, 44, 44);
    g.setGradientFill(accent(logo));
    g.fillRoundedRectangle(logo, 12);
    drawIcon(g, Icon::note, juce::Rectangle<float>(26, 26).withCentre(logo.getCentre()), ink);
    overline(g, "BEM-VINDO AO", { 88, 30, 300, 16 }, mute, 11.5f);
    g.setColour(fg); g.setFont(font(24.0f, true));
    g.drawText("Melody Code " JucePlugin_VersionString, juce::Rectangle<float>(88, 46, 400, 30), juce::Justification::centredLeft);
    g.setColour(mute); g.setFont(font(14.0f));
    g.drawFittedText(utf8("Melodias prontas pra produção, em cima dos seus acordes. Em quatro passos:"), juce::Rectangle<int>(28, 92, getWidth() - 56, 22), juce::Justification::centredLeft, 1, 0.9f);
    const char* titles[] { "Escolha o contexto", "Aperte GERAR", "Molde a frase", "Leve pra DAW" };
    const char* texts[] {
        "Tom, escala, estilo e clima no topo. Com o Chord Code aberto, ligue o LINK no mesmo canal e a melodia vem em cima dos acordes dele.",
        "A melodia, os acordes e o grave nascem juntos. Os knobs (densidade, registro, saltos, repetição) valem pra próxima geração.",
        "Clique numa frase: arraste a rota pra cima ou pra baixo, troque o papel (pergunta, resposta, gancho), o fim e a oitava. O cadeado guarda a frase.",
        "Arraste MIDI ou WAV pra sua DAW, ou ligue o MIDI OUT. ESPAÇO toca e para. A aba FX tem os efeitos e o mixer das 3 partes." };
    for (int i = 0; i < 4; ++i) {
        const float y = 132.0f + (float) i * 78.0f;
        auto badge = juce::Rectangle<float>(28, y + 2, 30, 30);
        g.setColour(acc.withAlpha(0.12f)); g.fillEllipse(badge);
        g.setColour(acc.withAlpha(0.5f)); g.drawEllipse(badge.reduced(0.5f), 1.0f);
        g.setColour(acc); g.setFont(semi(14.0f));
        g.drawText(juce::String(i + 1), badge, juce::Justification::centred);
        g.setColour(fg); g.setFont(semi(16.0f));
        g.drawText(utf8(titles[i]), juce::Rectangle<float>(74, y, 520, 22), juce::Justification::centredLeft);
        g.setColour(mute); g.setFont(font(13.5f));
        g.drawFittedText(utf8(texts[i]), juce::Rectangle<int>(74, (int) y + 24, getWidth() - 74 - 28, 40), juce::Justification::topLeft, 2, 0.95f);
    }
    g.setColour(quiet.brighter(0.3f)); g.setFont(font(12.5f));
    g.drawText(utf8("O tutorial completo fica na configuração (engrenagem), quando precisar."), juce::Rectangle<float>(28, (float) getHeight() - 106, 560, 18), juce::Justification::centredLeft);
}

// ---------------------------------------------------------------- editor
namespace {
const char* const roleLabels[] { "Pergunta", "Resposta", "Gancho", "Final" };
const juce::Rectangle<int> editorPanel { 24, 84, 1176, 612 }, inspectorPanel { 1216, 84, 360, 612 },
                           knobPanel { 24, 712, 1176, 220 }, actionPanel { 1216, 712, 360, 220 };

void setupKnob(mui::SteppedKnob& k, const char* title, const char* lo, const char* hi, std::initializer_list<const char*> levels,
               std::initializer_list<const char*> levelHelp, const char* help) {
    k.title = utf8(title); k.minLabel = utf8(lo); k.maxLabel = utf8(hi);
    for (auto* l : levels) k.levels.add(utf8(l));
    for (auto* l : levelHelp) k.levelHelp.push_back(utf8(l));
    k.help = utf8(help);
    k.setMouseCursor(juce::MouseCursor::PointingHandCursor);
}
}

MelodyCodeEditor::MelodyCodeEditor(MelodyCodeProcessor& p) : AudioProcessorEditor(p), proc(p) {
    setLookAndFeel(&look);
    setOpaque(true);
    setWantsKeyboardFocus(true);
    addAndMakeVisible(content);

    // ---- header
    pageTabs.items = { "MELODIA", "FX" };
    pageTabs.textSize = 13.5f;
    pageTabs.selected = 0;
    pageTabs.itemHelp = { utf8("MELODIA: o editor do loop, as frases e os knobs."), utf8("FX: os efeitos (filtro, saturação, compressor, estéreo, delay, reverb) e o mixer das 3 partes.") };
    pageTabs.onSelect = [this](int i) { showFxPage(i == 1); };
    content.addAndMakeVisible(pageTabs);
    keyChip.label = "TOM"; scaleChip.label = "ESCALA"; styleChip.label = "ESTILO"; vibeChip.label = "CLIMA";
    keyChip.help = utf8("TOM: a nota que soa como casa. Padrão sorteia um tom a cada GERAR. Com o LINK seguindo o Chord Code, vem dele (ícone de corrente).");
    scaleChip.help = utf8("ESCALA: Maior aberta e alegre, Menor natural mais triste, Dórica jazzy, Frígia sombria. Vale no próximo GERAR.");
    styleChip.help = utf8("ESTILO: o gênero decide o ritmo da melodia, a levada dos acordes e o grave. PADRÃO é neutro, sem jeito de gênero. Vale no próximo GERAR.");
    vibeChip.help = utf8("CLIMA: a estética do som (padrão, limpo, sonhador, sombrio, fita lo-fi, espacial). Muda o som na hora e o caráter das frases no próximo GERAR.");
    const std::array<mui::ChoiceChip*, 4> chips { &keyChip, &scaleChip, &styleChip, &vibeChip };
    for (int i = 0; i < 4; ++i) {
        auto* chip = chips[(size_t) i];
        chip->setMouseCursor(juce::MouseCursor::PointingHandCursor);
        chip->onOpen = [this, chip, i] { showMenu(i, *chip); };
        content.addAndMakeVisible(*chip);
    }
    historyButton.help = utf8("Histórico: volta para uma das últimas melodias geradas.");
    historyButton.onClick = [this] { showHistory(); };
    settingsButton.help = utf8("Configurações: sincronia com a DAW, MIDI, arrastar, tamanho da janela, licença, atualização e o tutorial.");
    settingsButton.onClick = [this] { openSettings(); };
    for (auto* b : { &historyButton, &settingsButton }) content.addAndMakeVisible(*b);
    linkPill.dot = true;
    linkPill.help = utf8("LINK: liga o Melody Code ao Chord Code no mesmo canal. A melodia segue o tom, a escala e os acordes dele. Acordes novos do Chord só entram quando você aperta GERAR.");
    linkPill.onClick = [this] { showLinkMenu(); };
    syncPill.dot = true;
    syncPill.help = utf8("SYNC: segue o play e o tempo da DAW. Desligado, o plugin toca sozinho no BPM da configuração.");
    syncPill.onClick = [this] { proc.syncToHost = !proc.syncToHost.load(); syncControls(); };
    midiPill.help = utf8("MIDI OUT: manda as notas pra DAW (melodia no canal 1, grave no 2, acordes no 3) pra gravar ou tocar com outro instrumento.");
    midiPill.onClick = [this] { proc.midiOut = !proc.midiOut.load(); syncControls(); };
    for (auto* pl : { &linkPill, &syncPill, &midiPill }) { pl->setMouseCursor(juce::MouseCursor::PointingHandCursor); content.addAndMakeVisible(*pl); }

    // ---- editor panel
    barsControl.items = { "2", "4", "8" };
    barsControl.help = utf8("Compassos do loop: 2, 4 ou 8. Vale no próximo GERAR.");
    barsControl.onSelect = [this](int i) {
        proc.settings().bars = i == 0 ? 2 : i == 1 ? 4 : 8;
        note(utf8("Compassos: ") + juce::String(proc.settings().bars) + utf8(". Vale no próximo GERAR."));
        syncControls();
    };
    viewControl.items = { "Melodia", "Acordes", "Grave", "Tudo" };
    viewControl.selected = 0;
    viewControl.itemHelp = { utf8("Melodia: edite as notas da melodia e as frases."), utf8("Acordes: mostra as notas dos acordes no piano roll."),
                             utf8("Grave: mostra a linha de baixo no piano roll."), utf8("Tudo: melodia por cima e os acordes apagados atrás.") };
    viewControl.onSelect = [this](int i) { viewControl.selected = i; viewControl.repaint(); loopView.view = (mui::LoopView::View) i; loopView.refresh(); };
    for (auto* s : { &barsControl, &viewControl }) { s->setMouseCursor(juce::MouseCursor::PointingHandCursor); content.addAndMakeVisible(*s); }
    loopView.onSelectPhrase = [this](int i) { selectPhrase(i); };
    content.addAndMakeVisible(loopView);
    playButton.help = utf8("PLAY / STOP (ou ESPAÇO): toca o loop com o timbre e os efeitos.");
    playButton.onClick = [this] { proc.setPlaying(!proc.isPlaying()); syncControls(); };
    stopButton.help = utf8("STOP: para e volta pro começo.");
    stopButton.onClick = [this] { proc.setPlaying(false); proc.seek(0.0); syncControls(); };
    loopButton.help = utf8("LOOP: ligado, repete o loop até parar. Desligado, toca uma vez e para no fim.");
    loopButton.onClick = [this] { proc.loop = !proc.loop.load(); syncControls(); };
    overview.help = utf8("O loop inteiro: clique pra mover o play pra esse ponto.");
    masterKnob.help = utf8("MASTER: volume final do som do plugin (não muda o MIDI). Duplo clique volta pra 0 dB.");
    masterKnob.setRange(-36.0, 6.0);
    masterKnob.setSkewFactorFromMidPoint(-6.0);
    masterKnob.setDoubleClickReturnValue(true, 0.0);
    masterKnob.setValue(proc.masterDb.load(), juce::dontSendNotification);
    masterKnob.onValueChange = [this] { proc.masterDb = (float) masterKnob.getValue(); };
    masterKnob.level = [this](int ch) { return proc.outputPeak(ch); };
    for (auto* c : std::initializer_list<juce::Component*> { &playButton, &stopButton, &loopButton, &overview, &masterKnob }) content.addAndMakeVisible(*c);
    fxPage.onMixChanged = [this] { loopView.repaint(); };
    content.addChildComponent(fxPage);

    // ---- inspector
    regenButton.help = utf8("Regerar a frase: escreve outra frase no lugar desta, com o mesmo papel. O resto do loop fica.");
    regenButton.onClick = [this] { proc.regeneratePhrase(phrase); };
    lockButton.help = utf8("Cadeado: a frase fica como está no GERAR, na VARIAÇÃO e no ALEATÓRIO.");
    lockButton.onClick = [this] { proc.togglePhraseLock(phrase); };
    route.help = utf8("Rota da frase: arraste um ponto e as notas sobem ou descem junto, sempre na escala e caindo no acorde. A linha tracejada é a rota antes de editar.");
    shapeControl.items = { "Sobe", "Desce", "Arco", "Vale", "Reta" };
    shapeControl.accentSelected = true;
    shapeControl.textSize = 13.5f;
    shapeControl.itemHelp = { utf8("Sobe: a frase vai subindo até o fim."), utf8("Desce: começa em cima e desce."), utf8("Arco: sobe até o meio e desce."),
                              utf8("Vale: desce até o meio e volta a subir."), utf8("Reta: fica numa região só, quase sem subir ou descer.") };
    shapeControl.onSelect = [this](int i) { shapeControl.selected = i; proc.setPhraseShape(phrase, i); };
    roleControl.items = { "Pergunta", "Resposta", "Gancho", "Final" };
    roleControl.textSize = 13.5f;
    roleControl.itemHelp = { utf8("Pergunta: a frase fica em aberto, termina longe da tônica, pedindo resposta."), utf8("Resposta: responde a anterior e resolve."),
                             utf8("Gancho: curto e repetido, fácil de lembrar."), utf8("Final: fecha o loop na tônica.") };
    roleControl.onSelect = [this](int i) { proc.setPhraseRole(phrase, i); };
    endingControl.items = { utf8("Tônica"), utf8("3ª"), utf8("5ª"), "Aberto" };
    endingControl.textSize = 13.5f;
    endingControl.itemHelp = { utf8("Termina na tônica: sensação de ponto final."), utf8("Termina na 3ª do acorde: resolve com cor."),
                               utf8("Termina na 5ª: firme, mas ainda segue."), utf8("Aberto: termina fora do acorde, pedindo continuação.") };
    endingControl.onSelect = [this](int i) { proc.setPhraseEnding(phrase, i); };
    octaveControl.items = { utf8("−1"), "0", "+1" };
    octaveControl.itemHelp = { utf8("Oitava: a frase uma oitava abaixo."), utf8("Oitava original."), utf8("Oitava: a frase uma oitava acima.") };
    octaveControl.onSelect = [this](int i) { proc.setPhraseOctave(phrase, i - 1); };
    for (auto* s : { &shapeControl, &roleControl, &endingControl, &octaveControl }) { s->setMouseCursor(juce::MouseCursor::PointingHandCursor); content.addAndMakeVisible(*s); }
    alternatives[0].name = "Mesmo ritmo"; alternatives[0].reason = "outras notas";
    alternatives[0].help = utf8("Trocar por: o mesmo ritmo com outras notas.");
    alternatives[0].onPick = [this] { proc.phraseSameRhythm(phrase); };
    alternatives[1].name = "Mais simples"; alternatives[1].reason = "menos notas";
    alternatives[1].help = utf8("Trocar por: uma versão com menos notas, mais fácil de cantar.");
    alternatives[1].onPick = [this] { proc.phraseSimpler(phrase); };
    alternatives[2].name = "Eco da frase 1"; alternatives[2].reason = "repete o motivo";
    alternatives[2].help = utf8("Trocar por: a primeira frase de novo, ajustada aos acordes daqui. Dá unidade ao loop.");
    alternatives[2].onPick = [this] { if (phrase > 0) proc.phraseEcho(phrase); };
    feelField.label = "LEVADA";
    feelField.help = utf8("Levada: RETO no tempo, SWING com o contratempo atrasado, TERCINA em grupos de três. Vale no próximo GERAR.");
    feelField.onStep = [this](int d) {
        auto& s = proc.settings();
        s.feel = (mc::Feel) (((int) s.feel + d + (int) mc::Feel::count) % (int) mc::Feel::count);
        note(utf8("Levada: vale no próximo GERAR."));
        syncControls();
    };
    feelField.onOpen = [this] { feelField.onStep(1); };
    kitField.label = "TIMBRE";
    kitField.help = utf8("Timbre: o conjunto de sons (melodia, acordes e grave). Muda só o som, as notas ficam.");
    kitField.onStep = [this](int d) {
        proc.kit = (proc.kit + d + Sets::kitCount) % Sets::kitCount;
        if (const int v = Sets::kit(proc.kit).vibe; v >= 0) proc.setVibe((mc::Vibe) v);
        syncControls();
    };
    kitField.onOpen = [this] { showKitMenu(); };
    for (auto& a : alternatives) { a.setMouseCursor(juce::MouseCursor::PointingHandCursor); content.addAndMakeVisible(a); }
    for (auto* c : std::initializer_list<juce::Component*> { &regenButton, &lockButton, &route, &feelField, &kitField }) content.addAndMakeVisible(*c);
    feelField.setMouseCursor(juce::MouseCursor::PointingHandCursor);
    kitField.setMouseCursor(juce::MouseCursor::PointingHandCursor);

    // ---- knobs
    setupKnob(densityKnob, "DENSIDADE", "VAZIA", "MÁXIMA", { "Vazia", "Leve", "Média", "Cheia", "Máxima" },
              { "poucas notas, bastante espaço", "notas espaçadas", "o equilíbrio do estilo", "bem movimentada", "o máximo de notas" },
              "DENSIDADE: quantas notas a melodia tem. Vale no próximo GERAR.");
    setupKnob(registerKnob, "REGISTRO", "GRAVE", "ALTO", { "Grave", "Médio-grave", "Médio", "Agudo", "Alto" },
              { "embaixo, perto do grave", "um pouco abaixo do meio", "a região do canto", "acima do meio", "lá em cima" },
              "REGISTRO: a altura da melodia. Vale no próximo GERAR.");
    setupKnob(leapKnob, "SALTOS", "LISO", "PULOS", { "Liso", "Pequenos", "Normal", "Grandes", "Pulos" },
              { "anda nota a nota", "intervalos curtos", "como o estilo pede", "intervalos largos", "pulos de oitava" },
              "SALTOS: o tamanho dos intervalos entre as notas. Vale no próximo GERAR.");
    setupKnob(repeatKnob, "REPETIÇÃO", "SEMPRE NOVA", "MANTRA", { "Sempre nova", "Pouca", "Normal", "Gancho", "Mantra" },
              { "cada frase diferente", "o motivo volta pouco", "como o estilo pede", "o motivo volta como refrão", "o mesmo motivo o tempo todo" },
              "REPETIÇÃO: quanto o motivo volta ao longo do loop. Vale no próximo GERAR.");
    setupKnob(humanizeKnob, "HUMANIZAR", "OFF", "AO VIVO", { "Off", "Leve", "Médio", "Solto", "Ao vivo" },
              { "tudo na grade", "um respiro no tempo", "tempo e força variando", "bem solto", "como tocado ao vivo" },
              "HUMANIZAR: pequenas variações de tempo e força ao tocar e exportar. As notas na tela ficam na grade.");
    auto knobChanged = [this](int which, int v) {
        auto& s = proc.settings();
        if (which == 0) s.densityLevel = v; else if (which == 1) s.registerLevel = v; else if (which == 2) s.leapLevel = v; else if (which == 3) s.repeatLevel = v;
        else { proc.setHumanize(v); return; }
        note(utf8("Vale no próximo GERAR: a melodia de agora fica."));
    };
    const std::array<mui::SteppedKnob*, 5> knobs { &densityKnob, &registerKnob, &leapKnob, &repeatKnob, &humanizeKnob };
    for (int i = 0; i < 5; ++i) { knobs[(size_t) i]->onChange = [knobChanged, i](int v) { knobChanged(i, v); }; content.addAndMakeVisible(*knobs[(size_t) i]); }

    // ---- actions
    variationButton.help = utf8("VARIAÇÃO: uma parente da melodia de agora, com a mesma cara. Frases com cadeado ficam.");
    variationButton.onClick = [this] { proc.variation(); };
    randomButton.help = utf8("ALEATÓRIO: sorteia estilo, clima, timbre e os knobs, e gera tudo de novo.");
    randomButton.onClick = [this] { proc.randomize(); };
    generateButton.help = utf8("GERAR: acordes, grave e melodia novos com tudo que está escolhido. Com o LINK, usa os acordes do Chord Code. Frases com cadeado ficam.");
    generateButton.onClick = [this] { proc.generateAll(); };
    midiTile.text = "MIDI";
    midiTile.help = utf8("MIDI: arraste pra DAW (ou clique pra abrir a pasta). Na configuração dá pra levar acordes e grave junto.");
    midiTile.dragAction = [this] { dragOut(false); };
    midiTile.clickAction = [this] { revealForDrag(false); };
    wavTile.text = "WAV";
    wavTile.help = utf8("WAV: o loop gravado com o timbre e os efeitos. Arraste pra DAW ou clique pra abrir a pasta.");
    wavTile.dragAction = [this] { dragOut(true); };
    wavTile.clickAction = [this] { revealForDrag(true); };
    for (auto* c : std::initializer_list<juce::Component*> { &variationButton, &randomButton, &generateButton, &midiTile, &wavTile }) {
        c->setMouseCursor(juce::MouseCursor::PointingHandCursor);
        content.addAndMakeVisible(*c);
    }
    content.addAndMakeVisible(help);
    addChildComponent(overlay);

    checkForUpdates(true);
    proc.addChangeListener(this);
    constrainer.setFixedAspectRatio((double) Theme::width / Theme::height);
    const int w100 = Theme::windowWidth, h100 = juce::roundToInt((float) Theme::windowWidth * Theme::height / Theme::width);
    constrainer.setSizeLimits(w100 / 2, h100 / 2, w100 * 2, h100 * 2);
    setConstrainer(&constrainer);
    setResizable(true, true);
    const float scale = license->getWindowScale();
    setSize(juce::roundToInt((float) w100 * scale), juce::roundToInt((float) h100 * scale));
    license->addChangeListener(this);
    syncControls();
    updateHelp();
    startTimerHz(30);
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MelodyCodeEditor>(this)] {
        if (safe != nullptr) safe->checkLicense();
    });
}

MelodyCodeEditor::~MelodyCodeEditor() {
    updateChecker.cancelAndWait();
    license->removeChangeListener(this);
    proc.removeChangeListener(this);
    setLookAndFeel(nullptr);
}

void MelodyCodeEditor::note(const juce::String& text) {
    noteText = text;
    noteUntil = juce::Time::getMillisecondCounter() + 3500;
    help.setText(text);
}

void MelodyCodeEditor::selectPhrase(int i) {
    phrase = juce::jlimit(0, juce::jmax(0, proc.phraseCount() - 1), i);
    shapeControl.selected = -1;
    loopView.selectedPhrase = phrase;
    route.setPhrase(phrase, true);
    syncControls();
}

void MelodyCodeEditor::syncControls() {
    const auto& s = proc.settings();
    const auto pat = proc.pattern();
    const bool linked = proc.linkDrives();
    const auto& lk = proc.linkState();
    const bool followKey = linked && proc.follow.keyScale;

    keyChip.linked = scaleChip.linked = followKey;
    if (followKey) { keyChip.value = lk.keyName; scaleChip.value = AMUI::displayCase(lk.scaleName); }
    else {
        keyChip.value = noteNames[s.key < 0 ? pat.key : juce::jlimit(0, 11, s.key)];
        scaleChip.value = AMUI::displayCase(utf8(ccp::scaleName(s.scale < 0 ? pat.scale : (ccp::ScaleType) s.scale)));
    }
    styleChip.value = AMUI::displayCase(utf8(mc::styleName(s.style)));
    keyChip.label = !followKey && s.key < 0 ? utf8("TOM · PADRÃO") : juce::String("TOM");
    scaleChip.label = !followKey && s.scale < 0 ? utf8("ESCALA · PADRÃO") : juce::String("ESCALA");
    styleChip.label = juce::String("ESTILO");
    vibeChip.value = AMUI::displayCase(utf8(mc::vibeName(s.vibe)));
    for (auto* c : { &keyChip, &scaleChip, &styleChip, &vibeChip }) c->repaint();

    const int ch = proc.linkChannel();
    const auto status = proc.linkStatus();
    linkPill.on = ch > 0;
    linkPill.live = ch > 0 && status == MelodyCodeProcessor::LinkStatus::live;
    linkPill.text = ch > 0 ? utf8("LINK · CANAL ") + juce::String(ch) : juce::String("LINK");
    syncPill.on = syncPill.live = proc.syncToHost.load();
    syncPill.live = proc.syncToHost.load() && proc.hostIsPlaying();
    syncPill.text = utf8("SYNC · ") + juce::String(proc.bpm) + " BPM";
    if (!proc.syncToHost.load()) syncPill.text = juce::String(proc.bpm) + " BPM";
    midiPill.on = proc.midiOut.load();
    midiPill.text = "MIDI OUT";
    for (auto* pl : { &linkPill, &syncPill, &midiPill }) pl->repaint();
    settingsButton.dot = update.state == UpdateStatus::available;

    barsControl.selected = s.bars == 2 ? 0 : s.bars == 4 ? 1 : 2;
    barsControl.repaint();
    playButton.setOn(proc.isPlaying());
    loopButton.setOn(proc.loop.load());

    phrase = juce::jlimit(0, juce::jmax(0, proc.phraseCount() - 1), phrase);
    loopView.selectedPhrase = phrase;
    loopView.linkedChords = !pat.linked.empty();
    loopView.refresh();
    overview.pat = pat;
    overview.repaint();
    const bool fresh = (juce::uint64) pat.seed != shownSeed;
    shownSeed = pat.seed;
    route.setPhrase(phrase, fresh);
    const auto& ph = proc.phrase(phrase);
    roleControl.selected = ph.role;
    endingControl.selected = ph.ending;
    octaveControl.selected = ph.octave + 1;
    lockButton.setIcon(ph.locked ? Icon::lock : Icon::unlock);
    lockButton.setOn(ph.locked);
    alternatives[2].setEnabled(phrase > 0);
    alternatives[2].setAlpha(phrase > 0 ? 1.0f : 0.4f);
    for (auto* c : { &roleControl, &endingControl, &octaveControl, &shapeControl }) c->repaint();

    feelField.value = AMUI::displayCase(utf8(mc::feelName(s.feel)));
    kitField.value = AMUI::displayCase(utf8(Sets::kit(proc.kit).name));
    feelField.repaint(); kitField.repaint();
    auto level = [](int v) { return v < 0 ? 2 : v; };
    densityKnob.setQuiet(level(s.densityLevel)); registerKnob.setQuiet(level(s.registerLevel)); leapKnob.setQuiet(level(s.leapLevel));
    repeatKnob.setQuiet(level(s.repeatLevel)); humanizeKnob.setQuiet(juce::jmax(0, s.humanize));
    masterKnob.setValue(proc.masterDb.load(), juce::dontSendNotification);
    if (fxShown) fxPage.sync();
    content.repaint();
}

void MelodyCodeEditor::changeListenerCallback(juce::ChangeBroadcaster* source) {
    if (source == static_cast<juce::ChangeBroadcaster*>(&license.getObject())) {
        if (license->getStatus() != LicenseManager::Status::active) checkLicense();
        overlay.repaint();
        return;
    }
    syncControls();
}

void MelodyCodeEditor::updateHelp() {
    if (noteUntil != 0) {
        if (juce::Time::getMillisecondCounter() < noteUntil) return;
        noteUntil = 0;
    }
    juce::String text;
    auto* under = juce::Desktop::getInstance().getMainMouseSource().getComponentUnderMouse();
    for (auto* c = under; c != nullptr && c != this; c = c->getParentComponent()) {
        if (auto* k = dynamic_cast<mui::SteppedKnob*>(c)) { text = k->helpText(); break; }
        if (auto* s = dynamic_cast<mui::Segmented*>(c)) { text = s->currentHelp(); break; }
        if (auto* h = dynamic_cast<mui::Helpful*>(c); h != nullptr && h->help.isNotEmpty()) { text = h->help; break; }
    }
    if (text.isEmpty())
        text = proc.linkHasNews() ? utf8("O Chord Code mudou os acordes. Aperte GERAR pra melodia seguir os acordes novos (a de agora fica até lá).")
                                  : utf8("Passe o mouse em qualquer controle pra ver o que ele faz. ESPAÇO toca e para.");
    help.setText(text);
}

void MelodyCodeEditor::timerCallback() {
    if (proc.isPlaying() || proc.playheadTicks() >= 0.0) {
        loopView.repaint();
        overview.repaint();
        content.repaint(editorPanel.getX(), editorPanel.getBottom() - 80, 400, 80);
    }
    if (playButton.isOn() != proc.isPlaying()) playButton.setOn(proc.isPlaying());
    masterKnob.repaint();
    if (settingsButton.dot) settingsButton.repaint();
    updateHelp();
    if (++licenseTicks >= 30 * 60) { licenseTicks = 0; license->revalidate(); }
    static int slow = 0;
    if (++slow >= 15) { slow = 0; content.repaint(editorPanel.getX(), editorPanel.getY(), 760, 56); }   // LINK news line
}

bool MelodyCodeEditor::keyPressed(const juce::KeyPress& key) {
    if (key == juce::KeyPress::spaceKey && !key.getModifiers().isAnyModifierKeyDown()) {
        proc.setPlaying(!proc.isPlaying());
        syncControls();
        return true;
    }
    return false;
}

void MelodyCodeEditor::showFxPage(bool show) {
    fxShown = show;
    pageTabs.selected = show ? 1 : 0;
    pageTabs.repaint();
    fxPage.setVisible(show);
    for (auto* c : std::initializer_list<juce::Component*> { &barsControl, &viewControl, &loopView, &overview, &loopButton, &regenButton, &lockButton, &route,
                                                             &shapeControl, &roleControl, &endingControl, &octaveControl, &feelField, &kitField,
                                                             &densityKnob, &registerKnob, &leapKnob, &repeatKnob, &humanizeKnob,
                                                             &variationButton, &randomButton, &generateButton, &midiTile, &wavTile })
        c->setVisible(!show);
    for (auto& a : alternatives) a.setVisible(!show);
    if (show) fxPage.sync();
    layoutTransport();
    content.repaint();
}

void MelodyCodeEditor::showMenu(int which, juce::Component& target) {
    juce::PopupMenu m;
    const auto& s = proc.settings();
    if (which == 0) {
        m.addItem(1, utf8("Padrão (sorteia)"), true, s.key < 0);
        for (int i = 0; i < 12; ++i) m.addItem(i + 2, noteNames[i], true, s.key == i);
    } else if (which == 1) {
        m.addItem(1, utf8("Padrão (do estilo)"), true, s.scale < 0);
        for (int i = 0; i < (int) ccp::ScaleType::count; ++i) m.addItem(i + 2, AMUI::displayCase(utf8(ccp::scaleName((ccp::ScaleType) i))), true, s.scale == i);
    } else if (which == 2) {
        for (int i = 0; i < (int) mc::Style::count; ++i) m.addItem(i + 1, i == 0 ? utf8("Padrão (neutro, sem gênero)") : AMUI::displayCase(utf8(mc::styleName((mc::Style) i))), true, (int) s.style == i);
    } else {
        m.addItem((int) mc::Vibe::standard + 1, utf8("Padrão (neutro)"), true, s.vibe == mc::Vibe::standard);
        m.addSeparator();
        for (int i = 0; i < (int) mc::Vibe::standard; ++i) m.addItem(i + 1, AMUI::displayCase(utf8(mc::vibeName((mc::Vibe) i))), true, (int) s.vibe == i);
    }
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(target).withMinimumWidth(target.getWidth() * getWidth() / Theme::width),
                    [safe = juce::Component::SafePointer<MelodyCodeEditor>(this), which](int r) {
        if (safe == nullptr || r <= 0) return;
        auto& st = safe->proc.settings();
        if (which == 0) st.key = r - 2;
        else if (which == 1) st.scale = r - 2;
        else if (which == 2) st.style = (mc::Style) (r - 1);
        else { safe->proc.setVibe((mc::Vibe) (r - 1)); safe->syncControls(); return; }
        if (which <= 1 && safe->proc.linkDrives() && safe->proc.follow.keyScale)
            safe->note(utf8("O LINK está seguindo o tom e a escala do Chord Code. Desligue isso no menu do LINK pra usar o seu."));
        else safe->note(utf8("Vale no próximo GERAR: a melodia de agora fica."));
        safe->syncControls();
    });
}

void MelodyCodeEditor::showLinkMenu() {
    juce::PopupMenu m;
    const int ch = proc.linkChannel();
    m.addSectionHeader(utf8("LINK com o Chord Code"));
    m.addItem(1, "Desligado", true, ch == 0);
    for (int c = 1; c <= AudioMakersLink::channelCount; ++c)
        m.addItem(c + 1, utf8("Canal ") + juce::String(c) + utf8("  ·  ") + proc.linkSummary(c), true, ch == c);
    m.addSeparator();
    m.addSectionHeader("Seguir do Chord Code");
    m.addItem(10, utf8("Tom e escala"), ch > 0, proc.follow.keyScale);
    m.addItem(11, "Acordes", ch > 0, proc.follow.chords);
    m.addItem(12, "Compassos", ch > 0, proc.follow.bars);
    m.addItem(13, "Estilo", ch > 0, proc.follow.style);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(linkPill).withMinimumWidth(300 * getWidth() / Theme::width),
                    [safe = juce::Component::SafePointer<MelodyCodeEditor>(this)](int r) {
        if (safe == nullptr || r <= 0) return;
        auto& p = safe->proc;
        if (r >= 1 && r <= 1 + AudioMakersLink::channelCount) {
            p.setLinkChannel(r - 1);
            safe->note(r == 1 ? utf8("LINK desligado: o Melody usa os próprios acordes.")
                              : utf8("LINK no canal ") + juce::String(r - 1) + utf8(". Aperte GERAR pra melodia seguir o Chord Code."));
        }
        else if (r == 10) p.follow.keyScale = !p.follow.keyScale;
        else if (r == 11) p.follow.chords = !p.follow.chords;
        else if (r == 12) p.follow.bars = !p.follow.bars;
        else if (r == 13) p.follow.style = !p.follow.style;
        safe->syncControls();
    });
}

void MelodyCodeEditor::showHistory() {
    juce::PopupMenu m;
    for (int i = 0; i < proc.historySize(); ++i) m.addItem(i + 1, proc.historyLabel(i));
    if (proc.historySize() == 0) m.addItem(-1, utf8("Nada ainda: aperte GERAR"), false);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(historyButton), [safe = juce::Component::SafePointer<MelodyCodeEditor>(this)](int r) {
        if (safe != nullptr && r > 0) safe->proc.restoreHistory(r - 1);
    });
}

void MelodyCodeEditor::showKitMenu() {
    juce::PopupMenu m;
    for (int k = 0; k < Sets::kitCount; ++k) m.addItem(k + 1, AMUI::displayCase(utf8(Sets::kit(k).name)), true, proc.kit == k);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(kitField), [safe = juce::Component::SafePointer<MelodyCodeEditor>(this)](int r) {
        if (safe == nullptr || r <= 0) return;
        safe->proc.kit = r - 1;
        if (const int v = Sets::kit(r - 1).vibe; v >= 0) safe->proc.setVibe((mc::Vibe) v);
        safe->syncControls();
    });
}

juce::StringArray MelodyCodeEditor::writeMidiFiles(const juce::File& folder, const juce::String& base, juce::String& error) {
    const auto p = proc.exportPattern();
    juce::StringArray out;
    auto write = [&](const std::vector<mc::Note>& notes, const juce::String& suffix, int channel) {
        auto bytes = mc::midiBytes(notes, proc.bpm, channel, p.lengthTicks());
        auto f = folder.getChildFile(base + " - " + suffix + ".mid");
        juce::String why;
        if (writeBytes(f, bytes.data(), bytes.size(), why)) out.add(f.getFullPathName());
        else error << f.getFullPathName() << "  ->  " << why << "\n";
    };
    write(p.melody, "Melody", 0);
    write(p.bass, "Bass", 1);
    write(p.chords, "Chords", 2);
    return out;
}

juce::StringArray MelodyCodeEditor::dragMidiFiles(juce::String& error) {
    for (const auto& dir : dragFolders()) {
        auto list = writeMidiFiles(dir, "Melody Code", error);
        if (list.size() == 3) {
            if (!proc.dragAllLayers.load()) list.removeRange(1, list.size() - 1);
            return list;
        }
    }
    return {};
}

juce::File MelodyCodeEditor::dragWavFile(juce::String& error) {
    const bool all = proc.dragAllLayers.load();
    for (const auto& dir : dragFolders()) {
        const auto f = dir.getChildFile(all ? "Melody Code - Full.wav" : "Melody Code - Melody.wav");
        if (const auto made = dir.createDirectory(); made.failed()) { error << dir.getFullPathName() << "  ->  " << made.getErrorMessage() << "\n"; continue; }
        if (proc.renderWav(f, all) && f.existsAsFile() && f.getSize() > 44) return f;
        error << f.getFullPathName() << "  ->  " << utf8("não foi possível gravar") << "\n";
    }
    return {};
}

void MelodyCodeEditor::dragOut(bool wav) {
    juce::String error;
    juce::StringArray files;
    if (wav) { if (const auto f = dragWavFile(error); f.existsAsFile()) files.add(f.getFullPathName()); }
    else files = dragMidiFiles(error);
    if (files.isEmpty()) { showProblem(wav ? utf8("Não deu pra criar o WAV") : utf8("Não deu pra criar o MIDI"), error.trim()); return; }
    if (!juce::DragAndDropContainer::performExternalDragDropOfFiles(files, false, this))
        revealForDrag(wav);
}

void MelodyCodeEditor::revealForDrag(bool wav) {
    juce::String error;
    juce::File file;
    if (wav) file = dragWavFile(error);
    else if (const auto list = dragMidiFiles(error); !list.isEmpty()) file = juce::File(list[0]);
    if (!file.existsAsFile()) {
        showProblem(wav ? utf8("Não deu pra criar o WAV") : utf8("Não deu pra criar o MIDI"),
                    utf8("O Windows bloqueou a gravação em todas as pastas que o Melody Code tentou.\n\n") + error.trim()
                    + utf8("\n\nSe o \"Acesso controlado a pastas\" do Windows Defender estiver ligado, libere a sua DAW e o Melody Code nele."));
        return;
    }
    file.revealToUser();
    note(utf8("Pasta aberta com ") + file.getFileName() + utf8(": arraste o arquivo de lá pra DAW."));
}

void MelodyCodeEditor::showProblem(const juce::String& title, const juce::String& message) {
    juce::AlertWindow::showAsync(juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::NoIcon)
                                     .withTitle(title).withMessage(message).withButton("OK").withAssociatedComponent(this), nullptr);
}

void MelodyCodeEditor::openSettings() {
    auto panel = std::make_unique<SettingsPanel>(proc, update, [this] { overlay.dismiss(); }, [this] { syncControls(); },
                                                 [this] { checkForUpdates(false); });
    juce::Component::SafePointer<MelodyCodeEditor> safe(this);
    panel->windowScale = [safe] { return safe != nullptr ? safe->panelScale() : 1.0f; };
    panel->setWindowScale = [safe](float s) { if (safe != nullptr) safe->applyWindowScale(s); };
    panel->licenseEmail = [safe] { return safe != nullptr ? safe->license->getEmail() : juce::String(); };
    panel->changeLicense = [safe] { if (safe != nullptr) safe->showLicense(LicensePanel::Mode::change); };
    panel->openManual = [safe] { if (safe != nullptr) safe->openManual(); };
    panel->showWelcome = [safe] { if (safe != nullptr) safe->showWelcome(); };
    overlay.present(*this, std::move(panel), panelScale());
    overlay.grabKeyboardFocus();
}

void MelodyCodeEditor::showWelcome() {
    license->setPreference("welcomeShown", 2.0);
    auto panel = std::make_unique<WelcomePanel>();
    juce::Component::SafePointer<MelodyCodeEditor> safe(this);
    panel->onClose = [safe] { if (safe != nullptr) { safe->overlay.dismiss(); safe->grabKeyboardFocus(); } };
    panel->onManual = [safe] { if (safe != nullptr) safe->openManual(); };
    overlay.present(*this, std::move(panel), panelScale());
    overlay.grabKeyboardFocus();
}

// The PDF tutorial ships inside the plugin; it is written next to the user's files and opened in the PDF reader.
void MelodyCodeEditor::openManual() {
    int size = 0;
    const char* data = MelodyCodeManual::getNamedResource("Melody_Code_Manual_pdf", size);
    if (data == nullptr || size <= 0) return;
    const juce::String name = "Melody Code " JucePlugin_VersionString " - Manual.pdf";
    for (auto folder : { juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("Audio Makers"),
                         juce::File::getSpecialLocation(juce::File::tempDirectory) }) {
        const auto file = folder.getChildFile(name);
        if (file.getSize() != (juce::int64) size) {
            folder.createDirectory();
            file.replaceWithData(data, (size_t) size);
        }
        if (file.getSize() == (juce::int64) size && file.startAsProcess()) return;
    }
}

void MelodyCodeEditor::applyWindowScale(float scale) {
    license->setWindowScale(scale);
    setSize(juce::roundToInt((float) Theme::windowWidth * scale), juce::roundToInt((float) Theme::windowWidth * Theme::height / Theme::width * scale));
    overlay.repaint();
}

void MelodyCodeEditor::checkLicense() {
    const auto status = license->getStatus();
    if (status == LicenseManager::Status::active) {
        if (dynamic_cast<LicensePanel*>(overlay.getPanel()) != nullptr) overlay.dismiss();
        license->revalidate(true);
        if (license->getPreference("welcomeShown", 0.0) < 2.0 && !overlay.isPresenting()) showWelcome();
        return;
    }
    if (auto* current = dynamic_cast<LicensePanel*>(overlay.getPanel()); current != nullptr && current->isLocked()) return;
    showLicense(status == LicenseManager::Status::revoked ? LicensePanel::Mode::revoked : LicensePanel::Mode::activate);
}

void MelodyCodeEditor::showLicense(LicensePanel::Mode mode) {
    auto panel = std::make_unique<LicensePanel>(mode, license->getEmail());
    juce::Component::SafePointer<MelodyCodeEditor> safe(this);
    juce::Component::SafePointer<LicensePanel> safePanel(panel.get());
    panel->onSubmit = [safe, safePanel](juce::String email) {
        if (safe == nullptr) return;
        safe->license->activate(email, [safe, safePanel](LicenseManager::Outcome outcome) {
            const bool ok = outcome.kind == LicenseManager::Outcome::Kind::authorized;
            if (safePanel != nullptr) safePanel->finish(ok, outcome.message);
            if (ok && safe != nullptr && safe->overlay.getPanel() == safePanel.getComponent()) {
                safe->overlay.dismiss();
                if (safe->license->getPreference("welcomeShown", 0.0) < 2.0) safe->showWelcome();
            }
        });
    };
    panel->onCancel = [safe] { if (safe != nullptr) safe->openSettings(); };
    const bool locked = mode != LicensePanel::Mode::change;
    overlay.present(*this, std::move(panel), panelScale(), locked);
    overlay.grabKeyboardFocus();
}

void MelodyCodeEditor::checkForUpdates(bool silent) {
    if (updateChecker.isChecking()) return;
    if (!silent) update.state = UpdateStatus::checking;
    updateChecker.start(JucePlugin_VersionString, [safe = juce::Component::SafePointer<MelodyCodeEditor>(this), silent](UpdateChecker::Result r) {
        if (safe == nullptr) return;
        auto& u = safe->update;
        if (r.succeeded) { u.state = r.updateAvailable ? UpdateStatus::available : UpdateStatus::upToDate; u.latest = r.latestVersion; u.url = r.downloadUrl; }
        else if (!silent) u.state = UpdateStatus::failed;
        safe->settingsButton.dot = u.state == UpdateStatus::available;
        safe->settingsButton.repaint();
        safe->overlay.repaint();
    });
}

void MelodyCodeEditor::paint(juce::Graphics& g) { g.fillAll(Theme::bg); }

void MelodyCodeEditor::resized() {
    content.setBounds(0, 0, Theme::width, Theme::height);
    content.setTransform(juce::AffineTransform::scale((float) getWidth() / (float) Theme::width));
    layout();
    overlay.rescale(getLocalBounds(), panelScale());
}

void MelodyCodeEditor::layout() {
    // header
    pageTabs.setBounds(218, 14, 170, 40);
    {
        int x = 470;
        for (auto* c : { &keyChip, &scaleChip, &styleChip, &vibeChip }) { c->setBounds(x, 15, 142, 38); x += 150; }
    }
    historyButton.setBounds(1074, 15, 38, 38);
    linkPill.setBounds(1124, 15, 150, 38);
    syncPill.setBounds(1282, 15, 142, 38);
    midiPill.setBounds(1432, 15, 98, 38);
    settingsButton.setBounds(1538, 15, 38, 38);

    // editor panel
    barsControl.setBounds(740, 102, 128, 36);
    viewControl.setBounds(880, 102, 300, 36);
    loopView.setBounds(44, 146, 1136, 460);
    fxPage.setBounds(0, 70, Theme::width, 870);
    layoutTransport();

    // inspector
    const int ix = inspectorPanel.getX() + 20, iw = inspectorPanel.getWidth() - 40;
    regenButton.setBounds(ix + iw - 80, 124, 36, 36);
    lockButton.setBounds(ix + iw - 36, 124, 36, 36);
    route.setBounds(ix, 198, iw, 100);
    shapeControl.setBounds(ix, 306, iw, 34);
    roleControl.setBounds(ix, 372, iw, 38);
    endingControl.setBounds(ix, 440, 200, 38);
    octaveControl.setBounds(ix + 212, 440, iw - 212, 38);
    for (int i = 0; i < 3; ++i) alternatives[(size_t) i].setBounds(ix, 508 + i * 40, iw, 34);
    feelField.setBounds(ix, 640, 146, 46);
    kitField.setBounds(ix + 166, 640, iw - 166, 46);

    // knobs
    const std::array<mui::SteppedKnob*, 5> knobs { &densityKnob, &registerKnob, &leapKnob, &repeatKnob, &humanizeKnob };
    const float kw = (float) knobPanel.getWidth() / 5.0f;
    for (int i = 0; i < 5; ++i) knobs[(size_t) i]->setBounds(knobPanel.getX() + juce::roundToInt(kw * (float) i + kw * 0.5f) - 110, knobPanel.getY() + 14, 220, 200);

    // actions
    const int ax = actionPanel.getX() + 20, aw = actionPanel.getWidth() - 40, half = (aw - 12) / 2;
    variationButton.setBounds(ax, 730, half, 46);
    randomButton.setBounds(ax + half + 12, 730, half, 46);
    generateButton.setBounds(ax, 788, aw, 64);
    midiTile.setBounds(ax, 864, half, 50);
    wavTile.setBounds(ax + half + 12, 864, half, 50);
    help.setBounds(24, 948, 1552, 34);
}

void MelodyCodeEditor::layoutTransport() {
    if (fxShown) {
        const auto t = fxPage.transportBounds().translated(0, 70);
        playButton.setBounds(t.getX() + 22, t.getCentreY() - 32, 64, 64);
        stopButton.setBounds(t.getX() + 104, t.getCentreY() - 20, 40, 40);
        masterKnob.setBounds(t.getRight() - 24 - 230, t.getCentreY() - 28, 230, 56);
        for (auto* c : std::initializer_list<juce::Component*> { &playButton, &stopButton, &masterKnob }) c->toFront(false);
        return;
    }
    const int y = editorPanel.getBottom() - 74;
    playButton.setBounds(40, y + 4, 62, 62);
    stopButton.setBounds(114, y + 15, 40, 40);
    loopButton.setBounds(164, y + 15, 40, 40);
    overview.setBounds(336, y + 15, 560, 40);
    masterKnob.setBounds(1030, y + 7, 150, 56);
}

void MelodyCodeEditor::paintContent(juce::Graphics& g) {
    using namespace Theme;
    g.fillAll(bg);
    g.setGradientFill(juce::ColourGradient(acc.withAlpha(0.08f), 80, -80, acc.withAlpha(0.0f), 700, 360, true));
    g.fillRect(0, 0, width, height);

    // header: logo
    auto logo = juce::Rectangle<float>(24, 16, 36, 36);
    g.setGradientFill(accent(logo));
    g.fillRoundedRectangle(logo, 10);
    drawIcon(g, Icon::note, juce::Rectangle<float>(22, 22).withCentre(logo.getCentre()), ink);
    const auto word = font(22.0f, true);
    g.setFont(word);
    g.setColour(fg);
    const float tx = logo.getRight() + 14;
    g.drawText("MELODY", juce::Rectangle<float>(tx, 16, 140, 36), juce::Justification::centredLeft);
    const float mw = juce::GlyphArrangement::getStringWidth(word, "MELODY ");
    auto codeR = juce::Rectangle<float>(tx + mw, 16, 100, 36);
    g.setGradientFill(juce::ColourGradient(acc, codeR.getX(), 0, acc2, codeR.getX() + 70, 0, false));
    g.drawText("CODE", codeR, juce::Justification::centredLeft);
    g.setColour(juce::Colour(0xff1a1e26));
    g.fillRect(0, 68, width, 1);

    if (fxShown) return;

    // panels
    for (auto r : { editorPanel, inspectorPanel, knobPanel, actionPanel }) drawPanel(g, r.toFloat(), 18.0f);

    const auto pat = proc.pattern();
    // editor title
    overline(g, "MELODIA", { 44, 108, 120, 24 }, inkText, 12.5f);
    juce::String info;
    if (proc.linkHasNews()) {
        auto pill = juce::Rectangle<float>(152, 105, 400, 30);
        g.setColour(acc.withAlpha(0.10f)); g.fillRoundedRectangle(pill, 15);
        g.setColour(acc.withAlpha(0.6f)); g.drawRoundedRectangle(pill.reduced(0.5f), 15, 1);
        drawLinkIcon(g, juce::Rectangle<float>(16, 16).withCentre({ pill.getX() + 20, pill.getCentreY() }), acc);
        g.setColour(acc); g.setFont(semi(13.5f));
        g.drawText(utf8("Acordes novos do Chord Code, aperte GERAR"), pill.withTrimmedLeft(36), juce::Justification::centredLeft);
    } else {
        info = juce::String((int) pat.melody.size()) + utf8(" NOTAS  ·  ") + juce::String(pat.bars()) + utf8(" COMPASSOS  ·  ")
             + (pat.linked.empty() ? AMUI::displayCase(utf8(mc::styleName(pat.style))).toUpperCase() + utf8("  ·  ") + noteNames[pat.key] + " "
                                       + utf8(ccp::scaleName(pat.scale)).toUpperCase()
                                   : utf8("ACORDES DO CHORD CODE"));
        overline(g, info, { 152, 108, 580, 24 }, quiet, 11.5f);
    }

    // transport text
    const int ty = editorPanel.getBottom() - 74;
    const double pos = juce::jmax(0.0, proc.playheadTicks()) / mc::ppq;
    const int bar = (int) (pos / 4.0) + 1, beat = (int) std::fmod(pos, 4.0) + 1, sixteenth = (int) (std::fmod(pos, 1.0) * 4.0) + 1;
    overline(g, utf8("POSIÇÃO"), { 222, (float) ty + 14, 100, 14 }, quiet, 11.0f);
    g.setColour(fg); g.setFont(semi(22.0f));
    g.drawText(juce::String(bar) + "." + juce::String(beat) + "." + juce::String(sixteenth), juce::Rectangle<float>(222, (float) ty + 28, 100, 30), juce::Justification::centredLeft);
    overline(g, utf8("DURAÇÃO"), { 916, (float) ty + 14, 100, 14 }, quiet, 11.0f, juce::Justification::centredRight);
    g.setColour(fg); g.setFont(semi(22.0f));
    g.drawText(juce::String(pat.bars()) + " comp.", juce::Rectangle<float>(896, (float) ty + 28, 120, 30), juce::Justification::centredRight);

    // inspector
    const float ix = (float) inspectorPanel.getX() + 20, iw = (float) inspectorPanel.getWidth() - 40;
    const auto [p0, p1] = proc.phraseRange(phrase);
    const int b0 = p0 / mc::barTicks + 1, b1 = (p1 - 1) / mc::barTicks + 1;
    overline(g, utf8("FRASE ") + juce::String(phrase + 1) + " DE " + juce::String(proc.phraseCount()) + utf8("  ·  ")
                + (b0 == b1 ? utf8("COMPASSO ") + juce::String(b0) : utf8("COMPASSOS ") + juce::String(b0) + utf8("–") + juce::String(b1)),
             { ix, 102, iw, 16 }, quiet, 11.5f);
    g.setColour(fg); g.setFont(font(38.0f, true));
    g.drawText(utf8(roleLabels[juce::jlimit(0, 3, proc.phrase(phrase).role)]), juce::Rectangle<float>(ix, 120, iw - 90, 46), juce::Justification::centredLeft);
    overline(g, "ROTA DA FRASE", { ix, 176, 200, 16 }, quiet, 11.5f);
    overline(g, "ARRASTE OS PONTOS", { ix, 176, iw, 16 }, acc, 10.5f, juce::Justification::centredRight);
    overline(g, "PAPEL DA FRASE", { ix, 350, 200, 16 }, quiet, 11.5f);
    overline(g, "TERMINA EM", { ix, 418, 200, 16 }, quiet, 11.5f);
    overline(g, "OITAVA", { ix + 212, 418, 100, 16 }, quiet, 11.5f);
    overline(g, "TROCAR POR", { ix, 486, 200, 16 }, quiet, 11.5f);
    g.setColour(juce::Colour(0xff1c2029));
    g.fillRect(ix, 628.0f, iw, 1.0f);
    g.fillRect(ix + 156, 640.0f, 1.0f, 46.0f);
}
