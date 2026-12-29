#include "MelodyUi.h"
#include "EmbeddedFonts.h"
#include <cmath>

namespace Theme {
juce::Font font(float h, bool bold) {
    static auto regular = juce::Typeface::createSystemTypefaceFor(EmbeddedFonts::interRegular, EmbeddedFonts::interRegularSize);
    static auto heavy = juce::Typeface::createSystemTypefaceFor(EmbeddedFonts::interBold, EmbeddedFonts::interBoldSize);
    return juce::Font(juce::FontOptions(bold ? heavy : regular).withHeight(h));
}
juce::Font semi(float h) {
    static auto face = juce::Typeface::createSystemTypefaceFor(EmbeddedFonts::interSemiBold, EmbeddedFonts::interSemiBoldSize);
    return juce::Font(juce::FontOptions(face).withHeight(h));
}
juce::Font label(float h) { return semi(h).withExtraKerningFactor(AMUI::kerningLabel); }
juce::Font button(float h) { return semi(h).withExtraKerningFactor(AMUI::kerningButton); }
juce::ColourGradient accent(juce::Rectangle<float> r) {
    return juce::ColourGradient(acc, r.getX(), r.getY(), acc2, r.getRight(), r.getBottom(), false);
}
void overline(juce::Graphics& g, const juce::String& text, juce::Rectangle<float> r, juce::Colour c, float size, juce::Justification j) {
    g.setColour(c);
    g.setFont(label(size));
    g.drawText(text, r, j, false);
}
void fillField(juce::Graphics& g, juce::Rectangle<float> r, bool over, float radius) {
    g.setColour(juce::Colour(over ? 0xff181d26 : 0xff141820));
    g.fillRoundedRectangle(r, radius);
    g.setColour(juce::Colour(over ? 0xff2c3240 : 0xff232834));
    g.drawRoundedRectangle(r.reduced(0.5f), radius, 1.0f);
}
void drawPanel(juce::Graphics& g, juce::Rectangle<float> r, float radius) {
    g.setColour(panelFill);
    g.fillRoundedRectangle(r, radius);
    g.setColour(panelLine);
    g.drawRoundedRectangle(r.reduced(0.5f), radius, 1.0f);
}
void drawLinkIcon(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) {
    // two chain links on a diagonal (Lucide "link-2" style)
    const float s = r.getWidth() / 24.0f;
    const auto o = r.getPosition();
    juce::Path p;
    auto link = [&](float cx, float cy) {
        juce::Path l;
        l.addRoundedRectangle(-5.5f, -3.2f, 11.0f, 6.4f, 3.2f);
        l.applyTransform(juce::AffineTransform::rotation(-juce::MathConstants<float>::pi / 4.0f).translated(cx, cy).scaled(s).translated(o.x, o.y));
        p.addPath(l);
    };
    link(9.0f, 15.0f);
    link(15.0f, 9.0f);
    g.setColour(c);
    g.strokePath(p, juce::PathStrokeType(1.75f * s * 1.1f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}
}

using namespace Theme;

namespace mui {

// ---- FlatButton -----------------------------------------------------------------------------
void FlatButton::paintButton(juce::Graphics& g, bool over, bool down) {
    auto r = getLocalBounds().toFloat();
    const bool enabled = isEnabled();
    if (style == Style::round) {
        const auto c = r.reduced(6.0f);
        g.setColour(juce::Colours::white.withAlpha(over ? 0.10f : 0.06f));
        g.fillEllipse(r);
        g.setColour(juce::Colour(on ? 0xffffffff : 0xffeef1f6).withMultipliedBrightness(down ? 0.9f : 1.0f));
        g.fillEllipse(c);
        AMUI::drawIcon(g, on ? AMUI::Icon::stop : AMUI::Icon::play, c.withSizeKeepingCentre(22.0f, 22.0f), bg);
        return;
    }
    if (style == Style::hero) {
        juce::Path p; p.addRoundedRectangle(r.reduced(1.0f), 12.0f);
        juce::DropShadow(acc.withAlpha(over ? 0.38f : 0.24f), 20, { 0, 4 }).drawForPath(g, p);
        g.setGradientFill(accent(r));
        g.fillPath(p);
        if (over) { g.setColour(juce::Colours::white.withAlpha(0.08f)); g.fillPath(p); }
        if (down) { g.setColour(juce::Colours::black.withAlpha(0.12f)); g.fillPath(p); }
        const auto text = getButtonText();
        const auto f = button(22.0f).withExtraKerningFactor(AMUI::kerningHero);
        const float w = (float) juce::GlyphArrangement::getStringWidthInt(f, text) + 30.0f;
        auto content = r.withSizeKeepingCentre(w, 30.0f);
        AMUI::drawIcon(g, icon, content.removeFromLeft(22.0f).withSizeKeepingCentre(20.0f, 20.0f), juce::Colours::white);
        g.setColour(juce::Colours::white);
        g.setFont(f);
        g.drawText(text, content.withTrimmedLeft(8.0f), juce::Justification::centredLeft, false);
        return;
    }
    g.setColour(on ? acc.withAlpha(0.10f) : (over ? juce::Colour(0xff181d26) : fieldFill));
    g.fillRoundedRectangle(r.reduced(0.5f), 10.0f);
    g.setColour(on ? acc.withAlpha(0.8f) : juce::Colour(over ? 0xff2c3240 : 0xff232834));
    g.drawRoundedRectangle(r.reduced(0.5f), 10.0f, 1.0f);
    const auto colour = (on ? acc : inkText).withAlpha(enabled ? 1.0f : 0.4f);
    if (style == Style::icon || getButtonText().isEmpty()) {
        AMUI::drawIcon(g, icon, r.withSizeKeepingCentre(18.0f, 18.0f), colour);
    } else {
        const auto f = button(15.0f);
        const auto text = getButtonText();
        const float w = (float) juce::GlyphArrangement::getStringWidthInt(f, text) + 28.0f;
        auto content = r.withSizeKeepingCentre(w, 20.0f);
        AMUI::drawIcon(g, icon, content.removeFromLeft(18.0f), colour);
        g.setColour(colour);
        g.setFont(f);
        g.drawText(text, content.withTrimmedLeft(10.0f), juce::Justification::centredLeft, false);
    }
    if (dot) {
        const float pulse = 0.5f + 0.5f * std::sin((float) juce::Time::getMillisecondCounter() * 0.006f);
        const auto c = juce::Point<float>(r.getRight() - 4.0f, r.getY() + 4.0f);
        g.setColour(warn.withAlpha(0.12f + 0.22f * pulse)); g.fillEllipse(juce::Rectangle<float>(20.0f, 20.0f).withCentre(c));
        g.setColour(bg); g.fillEllipse(juce::Rectangle<float>(13.0f, 13.0f).withCentre(c));
        g.setColour(warn.withAlpha(0.45f + 0.55f * pulse)); g.fillEllipse(juce::Rectangle<float>(9.0f, 9.0f).withCentre(c));
    }
}

// ---- ChoiceChip -----------------------------------------------------------------------------
void ChoiceChip::paint(juce::Graphics& g) {
    const auto r = getLocalBounds().toFloat();
    const bool over = isMouseOver();
    fillField(g, r, over);
    if (linked) { g.setColour(acc.withAlpha(0.35f)); g.drawRoundedRectangle(r.reduced(0.5f), 10.0f, 1.0f); }
    overline(g, label, { 14.0f, 5.0f, r.getWidth() - 50.0f, 14.0f }, quiet, 10.5f);
    g.setColour(fg);
    g.setFont(semi(15.0f));
    g.drawFittedText(value, juce::Rectangle<int>(14, 18, getWidth() - 52, 18), juce::Justification::centredLeft, 1, 0.9f);
    const auto icon = juce::Rectangle<float>(r.getWidth() - 34.0f, 0.0f, 30.0f, r.getHeight()).withSizeKeepingCentre(15.0f, 15.0f);
    if (linked) drawLinkIcon(g, icon, acc);
    else AMUI::drawIcon(g, AMUI::Icon::chevron, icon, quiet);
}

void ChoiceChip::mouseUp(const juce::MouseEvent& e) {
    if (getLocalBounds().contains(e.getPosition()) && onOpen) onOpen();
}

// ---- Pill -----------------------------------------------------------------------------------
void Pill::paint(juce::Graphics& g) {
    const auto r = getLocalBounds().toFloat().reduced(0.5f);
    const bool over = isMouseOver();
    g.setColour(on ? acc.withAlpha(0.08f) : (over ? juce::Colour(0xff151920) : juce::Colour(0x00000000)));
    g.fillRoundedRectangle(r, 10.0f);
    g.setColour(on ? acc.withAlpha(0.55f) : juce::Colour(over ? 0xff2c3240 : 0xff1f242e));
    g.drawRoundedRectangle(r, 10.0f, 1.0f);
    auto content = r.reduced(14.0f, 0.0f);
    if (dot) {
        const auto d = content.removeFromLeft(8.0f).withSizeKeepingCentre(8.0f, 8.0f);
        const auto c = live ? juce::Colour(0xff3ddc84) : quiet;
        if (live) { g.setColour(c.withAlpha(0.25f)); g.fillEllipse(d.expanded(4.0f)); }
        g.setColour(c);
        g.fillEllipse(d);
        content.removeFromLeft(8.0f);
    } else {
        AMUI::drawIcon(g, AMUI::Icon::right, content.removeFromLeft(16.0f).withSizeKeepingCentre(15.0f, 15.0f), on ? acc : quiet);
        content.removeFromLeft(8.0f);
    }
    g.setColour(on || dot ? inkText : mute);
    g.setFont(semi(13.0f));
    g.drawFittedText(text, content.toNearestInt(), juce::Justification::centredLeft, 1, 0.85f);
}

// ---- Segmented ------------------------------------------------------------------------------
int Segmented::cellAt(float x) const {
    if (items.isEmpty()) return -1;
    return juce::jlimit(0, items.size() - 1, (int) ((x - 4.0f) / ((getWidth() - 8.0f) / (float) items.size())));
}

void Segmented::paint(juce::Graphics& g) {
    const auto r = getLocalBounds().toFloat();
    g.setColour(juce::Colour(0xff0d1015));
    g.fillRoundedRectangle(r, 10.0f);
    g.setColour(fieldLine);
    g.drawRoundedRectangle(r.reduced(0.5f), 10.0f, 1.0f);
    if (items.isEmpty()) return;
    const float w = (r.getWidth() - 8.0f) / (float) items.size();
    for (int i = 0; i < items.size(); ++i) {
        const auto cell = juce::Rectangle<float>(4.0f + w * (float) i, 4.0f, w, r.getHeight() - 8.0f).reduced(1.0f, 0.0f);
        if (i == selected) {
            g.setColour(accentSelected ? acc.withAlpha(0.10f) : juce::Colour(0xff222834));
            g.fillRoundedRectangle(cell, 7.0f);
            if (accentSelected) { g.setColour(acc.withAlpha(0.85f)); g.drawRoundedRectangle(cell.reduced(0.5f), 7.0f, 1.0f); }
        } else if (i == hovered) { g.setColour(juce::Colour(0xff161a22)); g.fillRoundedRectangle(cell, 7.0f); }
        g.setColour(i == selected ? fg : mute);
        g.setFont(semi(textSize));
        g.drawFittedText(items[i], cell.toNearestInt(), juce::Justification::centred, 1, 0.8f);
    }
}

void Segmented::mouseMove(const juce::MouseEvent& e) {
    const int h = cellAt(e.position.x);
    if (h != hovered) { hovered = h; repaint(); }
}

void Segmented::mouseUp(const juce::MouseEvent& e) {
    if (items.isEmpty() || !getLocalBounds().contains(e.getPosition())) return;
    if (onSelect) onSelect(cellAt(e.position.x));
}

// ---- SteppedKnob ----------------------------------------------------------------------------
juce::String SteppedKnob::helpText() const {
    auto t = help;
    if (value >= 0 && value < (int) levelHelp.size()) t << "  Agora: " << levels[value] << ", " << levelHelp[(size_t) value];
    return t;
}

void SteppedKnob::paint(juce::Graphics& g) {
    const auto c = centre();
    const int n = juce::jmax(1, levels.size());
    const float r = 48.0f, start = -juce::MathConstants<float>::pi * 0.75f, span = juce::MathConstants<float>::pi * 1.5f;
    const float gap = juce::degreesToRadians(10.0f), seg = span / (float) n;
    for (int i = 0; i < n; ++i) {
        juce::Path arc;
        const float a0 = start + seg * (float) i + gap * 0.5f, a1 = start + seg * (float) (i + 1) - gap * 0.5f;
        arc.addCentredArc(c.x, c.y, r, r, 0.0f, a0, a1, true);
        const auto colour = acc.interpolatedWith(acc2, (float) i / (float) juce::jmax(1, n - 1));
        g.setColour(i <= value ? colour : juce::Colour(0xff232833));
        g.strokePath(arc, juce::PathStrokeType(7.0f, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
        const auto dot = c.getPointOnCircumference(r + 13.0f, (a0 + a1) * 0.5f);
        g.setColour(i == value ? colour : juce::Colour(0xff3a404c));
        g.fillEllipse(juce::Rectangle<float>(4.5f, 4.5f).withCentre(dot));
    }
    const auto body = juce::Rectangle<float>(66.0f, 66.0f).withCentre(c);
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff222731), body.getX(), body.getY(), juce::Colour(0xff0e1116), body.getX(), body.getBottom(), false));
    g.fillEllipse(body);
    g.setColour(juce::Colour(isMouseOver() ? 0xff3a4150 : 0xff272c37));
    g.drawEllipse(body, 1.0f);
    const float pointer = start + seg * ((float) value + 0.5f);
    g.setColour(juce::Colours::white);
    g.drawLine(juce::Line<float>(c.getPointOnCircumference(14.0f, pointer), c.getPointOnCircumference(26.0f, pointer)), 3.5f);

    g.setFont(label(10.5f));
    g.setColour(quiet);
    g.drawText(minLabel, juce::Rectangle<float>(c.x - 110.0f, 130.0f, 100.0f, 14.0f), juce::Justification::centredRight, false);
    g.drawText(maxLabel, juce::Rectangle<float>(c.x + 10.0f, 130.0f, 100.0f, 14.0f), juce::Justification::centredLeft, false);
    g.setFont(label(13.0f));
    g.setColour(inkText);
    g.drawText(title, juce::Rectangle<float>(0.0f, 152.0f, (float) getWidth(), 18.0f), juce::Justification::centred, false);
    g.setFont(semi(16.0f));
    g.setColour(acc);
    g.drawText(levels[juce::jlimit(0, n - 1, value)], juce::Rectangle<float>(0.0f, 172.0f, (float) getWidth(), 22.0f), juce::Justification::centred, false);
}

void SteppedKnob::set(int v) {
    v = juce::jlimit(0, juce::jmax(0, levels.size() - 1), v);
    if (v == value) return;
    value = v;
    repaint();
    if (onChange) onChange(value);
}

void SteppedKnob::mouseDown(const juce::MouseEvent&) { dragStartValue = value; dragged = false; }

void SteppedKnob::mouseDrag(const juce::MouseEvent& e) {
    const int steps = (int) std::round((float) -e.getDistanceFromDragStartY() / 26.0f + (float) e.getDistanceFromDragStartX() / 40.0f);
    if (std::abs(e.getDistanceFromDragStartY()) > 4 || std::abs(e.getDistanceFromDragStartX()) > 4) dragged = true;
    if (dragged) set(dragStartValue + steps);
}

void SteppedKnob::mouseUp(const juce::MouseEvent& e) {
    if (dragged) return;
    const auto c = centre();
    const float d = e.position.getDistanceFrom(c);
    const int n = juce::jmax(1, levels.size());
    if (d > 34.0f && d < 70.0f) {
        const float a = std::atan2(e.position.x - c.x, c.y - e.position.y);
        const float start = -juce::MathConstants<float>::pi * 0.75f, span = juce::MathConstants<float>::pi * 1.5f;
        set(juce::jlimit(0, n - 1, (int) std::floor((a - start) / span * (float) n)));
    } else if (d <= 34.0f) {
        set(value + 1 >= n ? 0 : value + 1);
    }
}

void SteppedKnob::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& w) {
    const float delta = std::abs(w.deltaY) > std::abs(w.deltaX) ? w.deltaY : w.deltaX;
    if (std::abs(delta) > 0.0f) set(value + (delta > 0 ? 1 : -1));
}

// ---- DragTile -------------------------------------------------------------------------------
void DragTile::paint(juce::Graphics& g) {
    const auto r = getLocalBounds().toFloat().reduced(1.0f);
    const bool over = isMouseOver();
    g.setColour(juce::Colour(over ? 0xff161a22 : 0xff0f1217));
    g.fillRoundedRectangle(r, 10.0f);
    juce::Path outline;
    outline.addRoundedRectangle(r, 10.0f);
    juce::Path dashed;
    const float dashes[] { 5.0f, 4.0f };
    juce::PathStrokeType(1.0f).createDashedStroke(dashed, outline, dashes, 2);
    g.setColour(over ? acc.withAlpha(0.6f) : juce::Colour(0xff2a303c));
    g.fillPath(dashed);
    const auto f = button(15.0f);
    const float w = (float) juce::GlyphArrangement::getStringWidthInt(f, text) + 26.0f;
    auto content = r.withSizeKeepingCentre(w, 18.0f);
    auto grip = content.removeFromLeft(10.0f);
    g.setColour(mute);
    for (int y = 0; y < 3; ++y) for (int x = 0; x < 2; ++x)
        g.fillEllipse(grip.getX() + 1.0f + 5.0f * (float) x, grip.getY() + 3.0f + 5.0f * (float) y, 2.4f, 2.4f);
    g.setColour(inkText);
    g.setFont(f);
    g.drawText(text, content.withTrimmedLeft(10.0f), juce::Justification::centredLeft, false);
}

// ---- HelpStrip ------------------------------------------------------------------------------
void HelpStrip::paint(juce::Graphics& g) {
    const auto r = getLocalBounds().toFloat();
    g.setColour(juce::Colour(0xff0d1015));
    g.fillRoundedRectangle(r, 9.0f);
    g.setColour(juce::Colour(0xff1a1e26));
    g.drawRoundedRectangle(r.reduced(0.5f), 9.0f, 1.0f);
    auto badge = juce::Rectangle<float>(10.0f, r.getCentreY() - 9.0f, 18.0f, 18.0f);
    g.setColour(acc.withAlpha(0.18f));
    g.fillEllipse(badge);
    g.setColour(acc);
    g.setFont(semi(12.5f));
    g.drawText("?", badge, juce::Justification::centred, false);
    g.setColour(mute);
    g.setFont(font(14.0f));
    g.drawFittedText(text, r.withTrimmedLeft(38.0f).withTrimmedRight(12.0f).toNearestInt(), juce::Justification::centredLeft, 1, 0.85f);
}

// ---- AlternativeRow / StepField -------------------------------------------------------------
void AlternativeRow::paint(juce::Graphics& g) {
    const auto r = getLocalBounds().toFloat();
    fillField(g, r, isMouseOver());
    g.setColour(fg);
    g.setFont(semi(15.5f));
    g.drawText(name, r.withTrimmedLeft(16.0f), juce::Justification::centredLeft, false);
    g.setColour(quiet);
    g.setFont(font(13.0f));
    g.drawText(reason, r.withTrimmedRight(16.0f), juce::Justification::centredRight, false);
}

void StepField::paint(juce::Graphics& g) {
    const auto r = getLocalBounds().toFloat();
    overline(g, label, { 0.0f, 0.0f, r.getWidth(), 16.0f }, quiet, 11.0f);
    g.setColour(fg);
    g.setFont(semi(15.5f));
    g.drawFittedText(value, juce::Rectangle<int>(0, 20, getWidth() - 50, 24), juce::Justification::centredLeft, 1, 0.8f);
    AMUI::drawIcon(g, AMUI::Icon::left, { r.getRight() - 46.0f, 24.0f, 16.0f, 16.0f }, mute);
    AMUI::drawIcon(g, AMUI::Icon::right, { r.getRight() - 20.0f, 24.0f, 16.0f, 16.0f }, mute);
}

void StepField::mouseUp(const juce::MouseEvent& e) {
    if (!getLocalBounds().contains(e.getPosition())) return;
    if (e.position.x > (float) getWidth() - 26.0f) { if (onStep) onStep(1); }
    else if (e.position.x > (float) getWidth() - 52.0f) { if (onStep) onStep(-1); }
    else if (onOpen) onOpen();
}

// ---- FX knobs -------------------------------------------------------------------------------
void drawArcKnob(juce::Graphics& g, juce::Point<float> c, float radius, float proportion, bool hot) {
    const float a0 = juce::MathConstants<float>::pi * 1.25f, a1 = juce::MathConstants<float>::pi * 2.75f;
    const float a = a0 + (a1 - a0) * juce::jlimit(0.0f, 1.0f, proportion);
    juce::Path track; track.addCentredArc(c.x, c.y, radius, radius, 0.0f, a0, a1, true);
    g.setColour(juce::Colour(0xff20252f));
    g.strokePath(track, juce::PathStrokeType(4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    juce::Path value; value.addCentredArc(c.x, c.y, radius, radius, 0.0f, a0, juce::jmax(a0 + 0.01f, a), true);
    juce::DropShadow(acc.withAlpha(hot ? 0.6f : 0.35f), 8, {}).drawForPath(g, value);
    g.setGradientFill(juce::ColourGradient(acc, c.x - radius, c.y + radius, acc2, c.x + radius, c.y - radius, false));
    g.strokePath(value, juce::PathStrokeType(4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    const float body = radius - 8.0f;
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff2a303c), c.x - body * 0.3f, c.y - body * 0.6f, juce::Colour(0xff14171e), c.x + body * 0.4f, c.y + body, true));
    g.fillEllipse(c.x - body, c.y - body, body * 2.0f, body * 2.0f);
    g.setColour(juce::Colour(hot ? 0xff3a4150 : 0xff2e3440));
    g.drawEllipse(c.x - body, c.y - body, body * 2.0f, body * 2.0f, 1.0f);
    const float ang = a - juce::MathConstants<float>::halfPi;
    juce::Line<float> needle(c, c.translated(std::cos(ang) * (body - 4.0f), std::sin(ang) * (body - 4.0f)));
    g.setColour(juce::Colours::white);
    g.drawLine(needle.withShortenedStart(body * 0.15f), 2.5f);
}

FxKnob::FxKnob() {
    setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    setMouseDragSensitivity(220);
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

void FxKnob::paint(juce::Graphics& g) {
    const auto r = getLocalBounds().toFloat();
    const bool hot = isMouseOverOrDragging() && isEnabled();
    const float radius = juce::jmin(28.0f, r.getWidth() * 0.5f - 4.0f);
    const juce::Point<float> c { r.getCentreX(), 6.0f + radius };
    drawArcKnob(g, c, radius, (float) valueToProportionOfLength(getValue()), hot);
    g.setColour(isEnabled() ? acc : quiet);
    g.setFont(semi(13.5f));
    g.drawText(format ? format(getValue()) : juce::String(getValue(), 1), juce::Rectangle<float>(0.0f, c.y + radius + 8.0f, r.getWidth(), 18.0f), juce::Justification::centred, false);
    overline(g, title, { 0.0f, c.y + radius + 27.0f, r.getWidth(), 14.0f }, mute.withAlpha(isEnabled() ? 1.0f : 0.5f), 10.5f, juce::Justification::centred);
}

MasterKnob::MasterKnob() {
    title = "MASTER";
    format = [](double v) { return v <= -35.9 ? juce::String::fromUTF8("-∞") : (v > 0.05 ? "+" : "") + juce::String(v, 1).replaceCharacter('.', ',') + " dB"; };
}

void MasterKnob::paint(juce::Graphics& g) {
    const auto r = getLocalBounds().toFloat();
    const float radius = juce::jmin(22.0f, r.getHeight() * 0.5f - 2.0f);
    const juce::Point<float> c { 2.0f + radius, r.getCentreY() };
    drawArcKnob(g, c, radius, (float) valueToProportionOfLength(getValue()), isMouseOverOrDragging());
    const float tx = c.x + radius + 12.0f;
    overline(g, "MASTER", { tx, r.getCentreY() - 19.0f, 80.0f, 14.0f }, quiet, 11.0f);
    g.setColour(fg);
    g.setFont(semi(17.0f));
    g.drawText(format(getValue()), juce::Rectangle<float>(tx, r.getCentreY() - 3.0f, 80.0f, 22.0f), juce::Justification::centredLeft, false);
    for (int ch = 0; ch < 2; ++ch) {
        const auto bar = juce::Rectangle<float>(r.getRight() - 18.0f + 9.0f * (float) ch, r.getCentreY() - 20.0f, 6.0f, 40.0f);
        g.setColour(juce::Colour(0xff181c24));
        g.fillRoundedRectangle(bar, 3.0f);
        const float peak = level ? level(ch) : 0.0f;
        const float dbv = juce::Decibels::gainToDecibels(peak, -60.0f);
        const float h = juce::jlimit(0.0f, 1.0f, (dbv + 48.0f) / 48.0f) * bar.getHeight();
        if (h > 0.5f) {
            g.setGradientFill(juce::ColourGradient(acc, 0.0f, bar.getBottom(), pink, 0.0f, bar.getY(), false));
            g.fillRoundedRectangle(bar.withTrimmedTop(bar.getHeight() - h), 3.0f);
        }
    }
}

void PowerSwitch::paintButton(juce::Graphics& g, bool over, bool) {
    const auto r = getLocalBounds().toFloat().withSizeKeepingCentre(32.0f, 18.0f);
    const bool on = getToggleState();
    if (on) {
        juce::Path p; p.addRoundedRectangle(r, 9.0f);
        juce::DropShadow(acc.withAlpha(0.45f), 10, {}).drawForPath(g, p);
        g.setGradientFill(accent(r));
    } else g.setColour(juce::Colour(over ? 0xff2e3440 : 0xff262b36));
    g.fillRoundedRectangle(r, 9.0f);
    const auto knob = juce::Rectangle<float>(14.0f, 14.0f).withCentre({ on ? r.getRight() - 9.0f : r.getX() + 9.0f, r.getCentreY() });
    g.setColour(on ? juce::Colours::white : quiet);
    g.fillEllipse(knob);
}

void Choice::paint(juce::Graphics& g) {
    const auto r = getLocalBounds().toFloat();
    g.setColour(juce::Colour(0xff0b0d12));
    g.fillRoundedRectangle(r, 8.0f);
    g.setColour(juce::Colour(0xff1f242e));
    g.drawRoundedRectangle(r.reduced(0.5f), 8.0f, 1.0f);
    if (items.isEmpty()) return;
    const float w = (r.getWidth() - 4.0f) / (float) items.size();
    for (int i = 0; i < items.size(); ++i) {
        const auto cell = juce::Rectangle<float>(2.0f + w * (float) i, 2.0f, w, r.getHeight() - 4.0f);
        if (i == selected) { g.setColour(juce::Colour(0xff20252f)); g.fillRoundedRectangle(cell, 6.0f); }
        g.setColour(i == selected ? fg : juce::Colour(0xff7d8594));
        g.setFont(label(10.5f));
        g.drawText(items[i], cell, juce::Justification::centred, false);
    }
}

void Choice::mouseUp(const juce::MouseEvent& e) {
    if (items.isEmpty() || !getLocalBounds().contains(e.getPosition())) return;
    const int i = juce::jlimit(0, items.size() - 1, (int) ((e.position.x - 2.0f) / ((getWidth() - 4.0f) / (float) items.size())));
    if (onSelect) onSelect(i);
}
}
