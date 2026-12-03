#include "PluginEditor.h"

using namespace juce;

namespace palette
{
    const Colour panel      { 0xffebe6da };
    const Colour panelDark  { 0xffd9d3c4 };
    const Colour frame      { 0xff1e1d1b };
    const Colour ink        { 0xff4a4640 };
    const Colour inkLight   { 0xff7d776d };
    const Colour red        { 0xffb3261e };
    const Colour meterFace  { 0xfff6ecd0 };
    const Colour needle     { 0xff151515 };
    const Colour scaleRed   { 0xffa8231b };
}

namespace
{
    constexpr float pi = MathConstants<float>::pi;

    String utf8 (const char* s) { return String (CharPointer_UTF8 (s)); }

    void spacedText (Graphics& g, const String& text, Rectangle<float> r, float height,
                     float kerning, Colour c, Justification j, bool bold = false)
    {
        g.setColour (c);
        g.setFont (FontOptions (height, bold ? Font::bold : Font::plain).withKerningFactor (kerning));
        g.drawText (text, r, j, false);
    }

    // Slotted chrome screw head.
    void drawScrew (Graphics& g, Point<float> c, float r, float slotAngle)
    {
        g.setColour (Colours::black.withAlpha (0.25f));
        g.fillEllipse (Rectangle<float> (r * 2.2f, r * 2.2f).withCentre (c.translated (r * 0.15f, r * 0.2f)));
        ColourGradient body (Colour (0xfff2f0ea), c.x - r, c.y - r, Colour (0xff8f8b83), c.x + r, c.y + r, false);
        g.setGradientFill (body);
        g.fillEllipse (Rectangle<float> (r * 2, r * 2).withCentre (c));
        g.setColour (Colour (0xff6c6860));
        g.drawEllipse (Rectangle<float> (r * 2, r * 2).withCentre (c), r * 0.12f);
        const auto d = Point<float> (std::cos (slotAngle), std::sin (slotAngle)) * (r * 0.75f);
        g.setColour (Colour (0xff4b4842));
        g.drawLine ({ c - d, c + d }, r * 0.28f);
        g.setColour (Colours::white.withAlpha (0.6f));
        g.drawLine ({ (c - d).translated (0, r * 0.12f), (c + d).translated (0, r * 0.12f) }, r * 0.08f);
    }

    void drawRivet (Graphics& g, Point<float> c, float r)
    {
        g.setColour (Colours::black.withAlpha (0.22f));
        g.fillEllipse (Rectangle<float> (r * 2.1f, r * 2.1f).withCentre (c.translated (r * 0.15f, r * 0.25f)));
        ColourGradient dome (Colour (0xfffbfaf6), c.x - r * 0.4f, c.y - r * 0.5f, Colour (0xff9e998f), c.x + r, c.y + r, true);
        g.setGradientFill (dome);
        g.fillEllipse (Rectangle<float> (r * 2, r * 2).withCentre (c));
    }

    // VU scale is not linear in dB: position follows the voltage, as on a real VU face.
    float vuToAngle (float vu, float minA, float maxA)
    {
        const float v = jlimit (-20.0f, 3.0f, vu);
        const float p = std::pow (10.0f, v / 20.0f);
        const float pMin = std::pow (10.0f, -1.0f), pMax = std::pow (10.0f, 3.0f / 20.0f);
        return minA + (maxA - minA) * (p - pMin) / (pMax - pMin);
    }
}

// ============================================================================ look and feel
Pulse2ALookAndFeel::Pulse2ALookAndFeel()
{
    setColour (Label::textColourId, palette::ink);
    setColour (Label::backgroundColourId, Colour (0xfff8f5ee));
    setColour (Label::outlineColourId, Colour (0xff9a958c));
    setColour (Label::textWhenEditingColourId, palette::ink);
    setColour (TextEditor::backgroundColourId, Colour (0xfff8f5ee));
    setColour (TextEditor::textColourId, palette::ink);
    setColour (TextEditor::highlightColourId, palette::red.withAlpha (0.25f));
    setColour (TextButton::buttonColourId, Colours::transparentBlack);
    setColour (TextButton::buttonOnColourId, Colours::transparentBlack);
    setColour (TextButton::textColourOffId, palette::inkLight);
    setColour (TextButton::textColourOnId, palette::ink);
    setColour (ComboBox::outlineColourId, Colours::transparentBlack);
}

Font Pulse2ALookAndFeel::getLabelFont (Label& l)
{
    return Font (FontOptions (Font::getDefaultMonospacedFontName(), (float) l.getHeight() * 0.72f, Font::plain));
}

void Pulse2ALookAndFeel::drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos,
                                           float startAngle, float endAngle, Slider& s)
{
    const auto area = Rectangle<float> ((float) x, (float) y, (float) w, (float) h);
    const float angle = startAngle + pos * (endAngle - startAngle);
    if (s.getProperties()["chickenHead"])
        drawChickenHead (g, area, angle);
    else
        drawBigKnob (g, area, angle, startAngle, endAngle, ! s.getProperties()["noNumbers"]);
}

void Pulse2ALookAndFeel::drawBigKnob (Graphics& g, Rectangle<float> area, float angle,
                                      float startAngle, float endAngle, bool withNumbers)
{
    const auto c = area.getCentre();
    const float half = jmin (area.getWidth(), area.getHeight()) * 0.5f;
    const float rk = half * (withNumbers ? 0.6f : 0.66f);

    // engraved scale: 50 steps, majors every 10
    for (int i = 0; i <= 50; ++i)
    {
        const float a = startAngle + (endAngle - startAngle) * (float) i / 50.0f;
        const bool major = i % 5 == 0;
        const float r1 = rk * 1.1f, r2 = rk * (major ? 1.3f : 1.22f);
        g.setColour (palette::ink.withAlpha (major ? 0.95f : 0.7f));
        g.drawLine ({ c.getPointOnCircumference (r1, a), c.getPointOnCircumference (r2, a) }, rk * (major ? 0.035f : 0.022f));
        if (withNumbers && i % 10 == 0)
        {
            const auto t = c.getPointOnCircumference (rk * 1.5f, a);
            spacedText (g, String (i * 2), Rectangle<float> (rk * 0.6f, rk * 0.3f).withCentre (t), rk * 0.27f, 0.05f,
                        palette::ink, Justification::centred);
        }
    }

    // bakelite chicken-head, the same family as the meter selector
    drawChickenBody (g, c, rk * 1.05f, angle, 0.52f);
}

void Pulse2ALookAndFeel::drawChickenHead (Graphics& g, Rectangle<float> area, float angle)
{
    const auto c = area.getCentre();
    const float r = jmin (area.getWidth(), area.getHeight()) * 0.5f * 0.9f;

    // engraved dial plate with three detent marks
    g.setColour (palette::ink.withAlpha (0.05f));
    g.fillEllipse (Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c));
    g.setColour (palette::ink.withAlpha (0.45f));
    g.drawEllipse (Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c), r * 0.03f);
    for (float a : { -0.87f, 0.0f, 0.87f })
        g.drawLine ({ c.getPointOnCircumference (r * 0.86f, a), c.getPointOnCircumference (r * 1.0f, a) }, r * 0.06f);

    drawChickenBody (g, c, r, angle);
}

void Pulse2ALookAndFeel::drawChickenBody (Graphics& g, Point<float> c, float r, float angle, float skirtRatio)
{
    const auto t = AffineTransform::rotation (angle).translated (c);

    // round bakelite skirt
    const float rs = r * skirtRatio;
    g.setColour (Colours::black.withAlpha (0.3f));
    g.fillEllipse (Rectangle<float> (rs * 2.1f, rs * 2.1f).withCentre (c.translated (r * 0.06f, r * 0.1f)));
    ColourGradient skirt (Colour (0xff3a3835), c.x - rs * 0.5f, c.y - rs * 0.6f, Colour (0xff080808), c.x + rs, c.y + rs, true);
    g.setGradientFill (skirt);
    g.fillEllipse (Rectangle<float> (rs * 2, rs * 2).withCentre (c));
    for (int i = 0; i < 36; ++i)
    {
        const float a = (float) i * 2.0f * pi / 36.0f;
        g.setColour (Colours::white.withAlpha (0.06f));
        g.drawLine ({ c.getPointOnCircumference (rs * 0.86f, a), c.getPointOnCircumference (rs * 0.99f, a) }, r * 0.02f);
    }

    // the "chicken head": long tapered pointer with a rounded tail, on top of the skirt
    Path p;
    p.startNewSubPath (0.0f, -r * 0.95f);
    p.cubicTo (r * 0.1f, -r * 0.6f, r * 0.24f, -r * 0.2f, r * 0.24f, r * 0.12f);
    p.cubicTo (r * 0.24f, r * 0.42f, r * 0.12f, r * 0.55f, 0.0f, r * 0.55f);
    p.cubicTo (-r * 0.12f, r * 0.55f, -r * 0.24f, r * 0.42f, -r * 0.24f, r * 0.12f);
    p.cubicTo (-r * 0.24f, -r * 0.2f, -r * 0.1f, -r * 0.6f, 0.0f, -r * 0.95f);
    p.closeSubPath();

    g.setColour (Colours::black.withAlpha (0.35f));
    g.fillPath (p, t.translated (r * 0.07f, r * 0.12f));
    ColourGradient bakelite (Colour (0xff6a6660), c.x - r * 0.3f, c.y - r * 0.4f, Colour (0xff060606), c.x + r * 0.4f, c.y + r * 0.5f, true);
    g.setGradientFill (bakelite);
    g.fillPath (p, t);
    // ridge highlight along the spine
    g.setColour (Colours::white.withAlpha (0.12f));
    g.strokePath (p, PathStrokeType (r * 0.025f), t);

    // white inlay line along the long end
    g.setColour (Colour (0xfff2ead6));
    g.drawLine ({ c.getPointOnCircumference (r * 0.25f, angle), c.getPointOnCircumference (r * 0.84f, angle) }, r * 0.06f);

    // nickel set-screw in the hub
    drawScrew (g, c, r * 0.1f, angle);
}

// ============================================================================ bat-handle toggle
void BatToggle::mouseDown (const MouseEvent&)
{
    on = ! on;
    repaint();
    if (onToggle) onToggle (on);
}

void BatToggle::paint (Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    const auto c = b.getCentre();
    const float s = jmin (b.getWidth(), b.getHeight()) * 0.5f * 0.84f;

    // knurled washer
    const float rw = s * 0.62f;
    g.setColour (Colours::black.withAlpha (0.25f));
    g.fillEllipse (Rectangle<float> (rw * 2.1f, rw * 2.1f).withCentre (c.translated (s * 0.04f, s * 0.07f)));
    ColourGradient washer (Colour (0xfff4f2ec), c.x - rw, c.y - rw, Colour (0xff86827a), c.x + rw, c.y + rw, false);
    g.setGradientFill (washer);
    g.fillEllipse (Rectangle<float> (rw * 2, rw * 2).withCentre (c));
    for (int i = 0; i < 48; ++i)
    {
        const float a = (float) i * 2.0f * pi / 48.0f;
        g.setColour (Colours::black.withAlpha (0.18f));
        g.drawLine ({ c.getPointOnCircumference (rw * 0.9f, a), c.getPointOnCircumference (rw, a) }, s * 0.015f);
    }

    // hex nut with lit facets
    Path hex;
    hex.addPolygon (c, 6, s * 0.44f, pi / 6.0f);
    ColourGradient nut (Colour (0xffe8e6e0), c.x - s * 0.4f, c.y - s * 0.4f, Colour (0xff6f6b64), c.x + s * 0.4f, c.y + s * 0.4f, false);
    g.setGradientFill (nut);
    g.fillPath (hex);
    for (int i = 0; i < 6; ++i)
    {
        const float a = pi / 6.0f + (float) i * pi / 3.0f;
        g.setColour (Colours::black.withAlpha (0.08f + 0.05f * (float) (i % 3)));
        Path facet;
        facet.addTriangle (c, c.getPointOnCircumference (s * 0.44f, a), c.getPointOnCircumference (s * 0.44f, a + pi / 3.0f));
        g.fillPath (facet);
    }
    g.setColour (Colour (0xff55524c));
    g.strokePath (hex, PathStrokeType (s * 0.02f));

    // threaded bushing
    ColourGradient bush (Colour (0xffd8d5cd), c.x - s * 0.2f, c.y - s * 0.2f, Colour (0xff5a5751), c.x + s * 0.2f, c.y + s * 0.2f, false);
    g.setGradientFill (bush);
    g.fillEllipse (Rectangle<float> (s * 0.46f, s * 0.46f).withCentre (c));
    g.setColour (Colour (0xff1c1b19));
    g.fillEllipse (Rectangle<float> (s * 0.2f, s * 0.2f).withCentre (c));

    // The bat stands out of the panel at an angle, thrown up (on) or down (off).
    // Seen from the front it is foreshortened: a short lever that widens
    // towards the viewer, a large ball tip, and a shadow that falls away from it.
    const float dir = on ? -1.0f : 1.0f;
    const float len = s * 0.6f;                       // projected length
    const Point<float> tip { c.x, c.y + dir * len };
    const float w0 = s * 0.12f, w1 = s * 0.2f, ball = s * 0.27f;

    auto leverPath = [&] (Point<float> from, Point<float> to, float wa, float wb, float rb)
    {
        Path p;
        p.startNewSubPath (from.x - wa, from.y);
        p.lineTo (to.x - wb, to.y);
        p.lineTo (to.x + wb, to.y);
        p.lineTo (from.x + wa, from.y);
        p.closeSubPath();
        p.addEllipse (Rectangle<float> (rb * 2, rb * 2).withCentre (to));
        return p;
    };

    // soft shadow on the panel, thrown down-right by light from the upper left;
    // it starts at the bushing and lands well away from the raised tip
    const Point<float> shadowTip = c.translated (s * 0.42f, on ? s * 0.08f : s * 0.62f);
    for (int i = 0; i < 9; ++i)
    {
        const float grow = s * 0.022f * (float) i;
        g.setColour (Colours::black.withAlpha (0.035f));
        g.fillPath (leverPath (c, shadowTip, w0 + grow, w1 * 0.9f + grow, ball * 0.85f + grow));
    }

    // collar where the lever leaves the bushing
    g.setColour (Colour (0xff2a2926));
    g.fillEllipse (Rectangle<float> (w0 * 2.8f, w0 * 2.0f).withCentre (c));

    // chrome lever: cylinder shading across, darker near the bushing
    auto lever = leverPath (c, tip, w0, w1, 0.0f);
    ColourGradient metal (Colour (0xff5f5b55), tip.x - w1, 0, Colour (0xff5f5b55), tip.x + w1, 0, false);
    metal.addColour (0.28, Colour (0xffffffff));
    metal.addColour (0.48, Colour (0xffc9c5bc));
    metal.addColour (0.78, Colour (0xff86827a));
    g.setGradientFill (metal);
    g.fillPath (lever);
    ColourGradient depth (Colours::black.withAlpha (0.45f), c.x, c.y, Colours::transparentBlack, tip.x, tip.y, false);
    g.setGradientFill (depth);
    g.fillPath (lever);

    // ball tip, nearest to the viewer: biggest and brightest
    g.setColour (Colours::black.withAlpha (0.25f));
    g.fillEllipse (Rectangle<float> (ball * 2.1f, ball * 2.1f).withCentre (tip.translated (ball * 0.12f, ball * 0.18f)));
    ColourGradient ballShine (Colours::white, tip.x - ball * 0.35f, tip.y - ball * 0.4f, Colour (0xff6d6962), tip.x + ball * 0.9f, tip.y + ball * 0.9f, true);
    ballShine.addColour (0.35, Colour (0xffe4e1da));
    g.setGradientFill (ballShine);
    g.fillEllipse (Rectangle<float> (ball * 2, ball * 2).withCentre (tip));
    g.setColour (Colours::white.withAlpha (0.9f));
    g.fillEllipse (Rectangle<float> (ball * 0.55f, ball * 0.4f).withCentre (tip.translated (-ball * 0.38f, -ball * 0.42f)));
    g.setColour (Colour (0xff4e4b45));
    g.drawEllipse (Rectangle<float> (ball * 2, ball * 2).withCentre (tip), s * 0.014f);
}

// ============================================================================ pilot lamp
void PilotLamp::paint (Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    const auto c = b.getCentre();
    const float r = jmin (b.getWidth(), b.getHeight()) * 0.5f;

    if (lit)
    {
        ColourGradient glow (Colour (0xff6dff7a).withAlpha (0.45f), c.x, c.y, Colours::transparentBlack, c.x + r, c.y, true);
        g.setGradientFill (glow);
        g.fillEllipse (b);
    }
    // chrome bezel
    const float rb = r * 0.62f;
    ColourGradient bezel (Colour (0xfff5f3ee), c.x - rb, c.y - rb, Colour (0xff77736b), c.x + rb, c.y + rb, false);
    g.setGradientFill (bezel);
    g.fillEllipse (Rectangle<float> (rb * 2, rb * 2).withCentre (c));
    // faceted glass jewel
    const float rj = rb * 0.72f;
    ColourGradient glass (lit ? Colour (0xffc9ffcf) : Colour (0xff3c5a40), c.x - rj * 0.3f, c.y - rj * 0.4f,
                          lit ? Colour (0xff119a2b) : Colour (0xff0d2512), c.x + rj, c.y + rj, true);
    g.setGradientFill (glass);
    g.fillEllipse (Rectangle<float> (rj * 2, rj * 2).withCentre (c));
    g.setColour (Colours::white.withAlpha (lit ? 0.25f : 0.1f));
    for (int i = 0; i < 6; ++i)
        g.drawLine ({ c, c.getPointOnCircumference (rj, (float) i * pi / 3.0f) }, rj * 0.06f);
    g.setColour (Colours::white.withAlpha (0.8f));
    g.fillEllipse (Rectangle<float> (rj * 0.5f, rj * 0.35f).withCentre (c.translated (-rj * 0.35f, -rj * 0.4f)));
}

// ============================================================================ VU meter
void VuMeter::tick (float dt)
{
    const float coeff = 1.0f - std::exp (-dt / 0.065f);   // VU: ~300 ms to 99 %
    const float before = needle;
    needle += (target - needle) * coeff;
    if (std::abs (needle - before) > 0.002f) repaint();
}

void VuMeter::paint (Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    const float u = b.getWidth() / 239.0f;   // design units

    // bezel
    g.setColour (Colours::black.withAlpha (0.3f));
    g.fillRoundedRectangle (b.translated (2 * u, 3 * u).reduced (u), 4 * u);
    ColourGradient bezel (Colour (0xff4a4842), b.getX(), b.getY(), Colour (0xff1a1917), b.getX(), b.getBottom(), false);
    g.setGradientFill (bezel);
    g.fillRoundedRectangle (b.reduced (u), 4 * u);
    g.setColour (Colour (0xff6a675f));
    g.drawRoundedRectangle (b.reduced (2 * u), 3.5f * u, u);

    auto face = b.reduced (10 * u, 9 * u);
    ColourGradient light (Colour (0xfffdf6df), face.getCentreX(), face.getY() + face.getHeight() * 0.45f,
                          Colour (0xffe6d8b2), face.getX(), face.getBottom(), true);
    g.setGradientFill (light);
    g.fillRect (face);
    // inner shadow under the bezel lip
    ColourGradient lip (Colours::black.withAlpha (0.28f), face.getX(), face.getY(), Colours::transparentBlack, face.getX(), face.getY() + 10 * u, false);
    g.setGradientFill (lip);
    g.fillRect (face.withHeight (10 * u));

    for (auto p : { b.getTopLeft().translated (6 * u, 6 * u), b.getTopRight().translated (-6 * u, 6 * u),
                    b.getBottomLeft().translated (6 * u, -6 * u), b.getBottomRight().translated (-6 * u, -6 * u) })
    {
        ColourGradient dome (Colour (0xfff6f4ef), p.x - 2 * u, p.y - 2 * u, Colour (0xff8a867e), p.x + 3 * u, p.y + 3 * u, true);
        g.setGradientFill (dome);
        g.fillEllipse (Rectangle<float> (7 * u, 7 * u).withCentre (p));
    }

    g.saveState();
    g.reduceClipRegion (face.toNearestInt());

    const Point<float> pivot { face.getCentreX(), face.getBottom() - 9 * u };
    const float radius = 92 * u;
    const float minA = -0.82f, maxA = 0.82f;

    // scale
    Path arc;
    arc.addCentredArc (pivot.x, pivot.y, radius, radius, 0.0f, minA, vuToAngle (0.0f, minA, maxA), true);
    g.setColour (palette::needle);
    g.strokePath (arc, PathStrokeType (0.9f * u));
    Path red;
    red.addCentredArc (pivot.x, pivot.y, radius + 1.6f * u, radius + 1.6f * u, 0.0f, vuToAngle (0.0f, minA, maxA), maxA, true);
    g.setColour (palette::scaleRed);
    g.strokePath (red, PathStrokeType (3.2f * u));

    for (int v = -20; v <= 3; ++v)
    {
        const bool labelled = v == -20 || v == -10 || v == -7 || v == -5 || v >= -3;
        if (v < -10 && ! labelled && v % 2 != 0) continue;
        const float vu = (float) v;
        const float a = vuToAngle (vu, minA, maxA);
        g.setColour (vu > 0 ? palette::scaleRed : palette::needle);
        g.drawLine ({ pivot.getPointOnCircumference (radius, a), pivot.getPointOnCircumference (radius + (labelled ? 7.0f : 4.0f) * u, a) },
                    (labelled ? 1.0f : 0.6f) * u);
        if (labelled)
        {
            const auto t = pivot.getPointOnCircumference (radius + 14 * u, a);
            spacedText (g, vu > 0 ? "+" + String ((int) vu) : String ((int) vu), Rectangle<float> (20 * u, 9 * u).withCentre (t),
                        7.2f * u, 0.0f, vu > 0 ? palette::scaleRed : palette::needle, Justification::centred);
        }
    }

    spacedText (g, "VU", Rectangle<float> (40 * u, 14 * u).withCentre ({ pivot.x, pivot.y - 48 * u }), 12 * u, 0.15f,
                palette::needle.withAlpha (0.85f), Justification::centred);
    spacedText (g, caption, Rectangle<float> (140 * u, 8 * u).withCentre ({ pivot.x, pivot.y - 28 * u }), 5.0f * u, 0.25f,
                palette::needle.withAlpha (0.6f), Justification::centred);
    spacedText (g, "PULSE-2A", Rectangle<float> (90 * u, 8 * u).withCentre ({ pivot.x, pivot.y - 14 * u }), 5.2f * u, 0.4f,
                palette::needle.withAlpha (0.55f), Justification::centred);

    // needle with a soft shadow
    const float a = vuToAngle (needle, minA, maxA);
    g.setColour (Colours::black.withAlpha (0.15f));
    g.drawLine ({ pivot.translated (2 * u, 2 * u), pivot.getPointOnCircumference (radius + 6 * u, a).translated (2 * u, 2 * u) }, 1.2f * u);
    g.setColour (palette::needle);
    g.drawLine ({ pivot, pivot.getPointOnCircumference (radius + 6 * u, a) }, 1.1f * u);
    g.fillEllipse (Rectangle<float> (7 * u, 7 * u).withCentre (pivot));

    // glass reflection
    ColourGradient glass (Colours::white.withAlpha (0.16f), face.getX(), face.getY(), Colours::transparentWhite, face.getCentreX(), face.getCentreY(), false);
    g.setGradientFill (glass);
    Path refl;
    refl.addTriangle (face.getTopLeft(), face.getTopRight().translated (-face.getWidth() * 0.35f, 0), face.getBottomLeft().translated (0, -face.getHeight() * 0.3f));
    g.fillPath (refl);
    g.restoreState();
}

// ============================================================================ editor
Pulse2AEditor::Pulse2AEditor (Pulse2AProcessor& p)
    : AudioProcessorEditor (&p), proc (p)
{
    setLookAndFeel (&lnf);

    auto setupKnob = [this] (Slider& s)
    {
        s.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
        s.setRotaryParameters (pi * 1.25f, pi * 2.75f, true);
        s.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
        s.setMouseDragSensitivity (300);
        addAndMakeVisible (s);
    };
    setupKnob (gainKnob);
    setupKnob (peakKnob);
    setupKnob (emphasisKnob);

    meterKnob.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
    meterKnob.setRotaryParameters (2.0f * pi - 0.87f, 2.0f * pi + 0.87f, true);
    meterKnob.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
    meterKnob.setMouseDragSensitivity (80);
    meterKnob.getProperties().set ("chickenHead", true);
    addAndMakeVisible (meterKnob);

    auto setupValue = [this] (Label& l, Slider& s)
    {
        l.setJustificationType (Justification::centred);
        l.setEditable (false, true);
        l.onTextChange = [&l, &s] { s.setValue (l.getText().getDoubleValue(), sendNotificationSync); };
        s.onValueChange = [&l, &s] { l.setText (String (s.getValue(), 0), dontSendNotification); };
        addAndMakeVisible (l);
    };
    setupValue (gainValue, gainKnob);
    setupValue (peakValue, peakKnob);

    addAndMakeVisible (limitSwitch);
    addAndMakeVisible (powerSwitch);
    addChildComponent (linkSwitch);
    addAndMakeVisible (lamp);
    addAndMakeVisible (meter);

    for (auto* b : { &rearButton, &frontButton })
    {
        b->setColour (TextButton::textColourOffId, palette::inkLight);
        b->setMouseCursor (MouseCursor::PointingHandCursor);
        addChildComponent (b);
    }
    rearButton.setVisible (true);
    rearButton.onClick = [this] { setRearPanel (true); };
    frontButton.onClick = [this] { setRearPanel (false); };

    auto& s = proc.apvts;
    gainAtt  = std::make_unique<SliderAttachment> (s, ParamIDs::gain, gainKnob);
    peakAtt  = std::make_unique<SliderAttachment> (s, ParamIDs::peakReduction, peakKnob);
    emphAtt  = std::make_unique<SliderAttachment> (s, ParamIDs::emphasis, emphasisKnob);
    meterAtt = std::make_unique<SliderAttachment> (s, ParamIDs::meterMode, meterKnob);

    auto bindToggle = [&s] (BatToggle& t, const char* id, bool inverted)
    {
        auto att = std::make_unique<ParameterAttachment> (*s.getParameter (id),
            [&t, inverted] (float v) { t.setOn ((v > 0.5f) != inverted); });
        auto* raw = att.get();
        t.onToggle = [raw, inverted] (bool on) { raw->setValueAsCompleteGesture ((on != inverted) ? 1.0f : 0.0f); };
        att->sendInitialUpdate();
        return att;
    };
    limitAtt = bindToggle (limitSwitch, ParamIDs::limit, false);
    powerAtt = bindToggle (powerSwitch, ParamIDs::bypass, true);   // up = ON = not bypassed
    linkAtt  = bindToggle (linkSwitch, ParamIDs::stereoLink, false);

    gainValue.setText (String (gainKnob.getValue(), 0), dontSendNotification);
    peakValue.setText (String (peakKnob.getValue(), 0), dontSendNotification);

    // double-click a knob: back to its default
    gainKnob.setDoubleClickReturnValue (true, 50.0);
    peakKnob.setDoubleClickReturnValue (true, 0.0);
    emphasisKnob.setDoubleClickReturnValue (true, 0.0);

    setRearPanel (false);
    setResizable (true, true);
    setResizeLimits (650, 250, 2000, 770);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio (designW / designH);
    setSize (1000, 385);
    startTimerHz (30);
}

Pulse2AEditor::~Pulse2AEditor()
{
    setLookAndFeel (nullptr);
}

Rectangle<int> Pulse2AEditor::scaled (float x, float y, float w, float h) const
{
    const float s = (float) getWidth() / designW;
    return Rectangle<float> (x * s, y * s, w * s, h * s).toNearestInt();
}

void Pulse2AEditor::setRearPanel (bool rear)
{
    showRear = rear;
    for (Component* c : { (Component*) &gainKnob, (Component*) &peakKnob, (Component*) &meterKnob, (Component*) &gainValue,
                          (Component*) &peakValue, (Component*) &limitSwitch, (Component*) &powerSwitch, (Component*) &lamp,
                          (Component*) &meter, (Component*) &rearButton })
        c->setVisible (! rear);
    for (Component* c : { (Component*) &emphasisKnob, (Component*) &linkSwitch, (Component*) &frontButton })
        c->setVisible (rear);
    renderBackground();
    repaint();
}

void Pulse2AEditor::resized()
{
    gainKnob.setBounds (scaled (185, 120, 154, 154));
    peakKnob.setBounds (scaled (645, 120, 154, 154));
    gainValue.setBounds (scaled (250, 269, 25, 13));
    peakValue.setBounds (scaled (709, 269, 25, 13));
    meter.setBounds (scaled (390, 117, 239, 156));
    meterKnob.setBounds (scaled (870, 70, 66, 66));
    lamp.setBounds (scaled (937, 31, 16, 16));
    limitSwitch.setBounds (scaled (38, 278, 64, 64));
    powerSwitch.setBounds (scaled (904, 278, 64, 64));
    rearButton.setBounds (scaled (840, 357, 80, 12));
    frontButton.setBounds (scaled (840, 357, 80, 12));

    emphasisKnob.setBounds (scaled (330, 140, 140, 140));
    linkSwitch.setBounds (scaled (620, 186, 60, 56));

    for (auto* b : { &rearButton, &frontButton })
        b->setButtonText (b == &rearButton ? "REAR PANEL  >" : "<  FRONT PANEL");

    renderBackground();
}

void Pulse2AEditor::renderBackground()
{
    if (getWidth() <= 0 || getHeight() <= 0) return;
    const float scale = Desktop::getInstance().getDisplays().getPrimaryDisplay() != nullptr
                          ? (float) Desktop::getInstance().getDisplays().getPrimaryDisplay()->scale : 1.0f;
    background = Image (Image::RGB, jmax (1, roundToInt ((float) getWidth() * scale)), jmax (1, roundToInt ((float) getHeight() * scale)), true);
    Graphics g (background);
    g.addTransform (AffineTransform::scale ((float) background.getWidth() / designW));

    // outer frame and brushed cream panel
    g.setColour (palette::frame);
    g.fillRect (0.0f, 0.0f, designW, designH);
    const Rectangle<float> panel (3.0f, 3.0f, designW - 6.0f, designH - 6.0f);
    ColourGradient base (palette::panel.brighter (0.03f), 0, panel.getY(), palette::panelDark, 0, panel.getBottom(), false);
    g.setGradientFill (base);
    g.fillRoundedRectangle (panel, 4.0f);
    Random rng (142);
    for (float x = panel.getX(); x < panel.getRight(); x += 0.7f)
    {
        g.setColour ((rng.nextBool() ? Colours::white : Colour (0xff6b5a3a)).withAlpha (rng.nextFloat() * 0.018f));
        g.drawVerticalLine ((int) x, panel.getY(), panel.getBottom());
    }
    g.setColour (palette::ink.withAlpha (0.25f));
    g.drawRoundedRectangle (Rectangle<float> (15.0f, 12.0f, designW - 30.0f, 359.0f), 2.0f, 0.8f);

    for (auto p : { Point<float> (24, 23), Point<float> (975, 23), Point<float> (24, 361), Point<float> (975, 361) })
        drawScrew (g, p, 7.0f, 0.9f);
    for (int i = 0; i < 10; ++i)
        drawRivet (g, { 57.0f + 98.0f * (float) i, 373.0f }, 4.2f);

    if (showRear) drawRear (g); else drawFront (g);
}

void Pulse2AEditor::drawFront (Graphics& g)
{
    // logo
    g.setColour (palette::red);
    g.setFont (FontOptions (38.0f, Font::bold).withKerningFactor (0.06f));
    g.drawText ("PULSE", Rectangle<float> (46, 26, 200, 40), Justification::centredLeft);
    const float pulseW = GlyphArrangement::getStringWidth (g.getCurrentFont(), "PULSE");
    g.setFont (FontOptions (38.0f, Font::plain).withKerningFactor (0.02f));
    g.drawText ("-2A", Rectangle<float> (46 + pulseW + 2, 26, 120, 40), Justification::centredLeft);
    g.setColour (palette::red.withAlpha (0.85f));
    g.fillRect (47.0f, 67.0f, 127.0f, 0.9f);
    spacedText (g, "ENGINEERING CO.", { 47, 70, 200, 10 }, 7.5f, 0.55f, palette::red, Justification::centredLeft);
    spacedText (g, utf8 ("LEVELING AMPLIFIER  \xc2\xb7  MODEL PULSE-2A"), { 47, 86, 400, 11 }, 8.5f, 0.38f, palette::ink, Justification::centredLeft);

    spacedText (g, utf8 ("\xe2\x97\x86  CLASSIC"), { 420, 27, 160, 12 }, 9.5f, 0.45f, palette::ink, Justification::centred);
    spacedText (g, "SERIES", { 420, 40, 160, 10 }, 7.5f, 0.55f, palette::inkLight, Justification::centred);

    spacedText (g, "GAIN", { 202, 252, 120, 12 }, 8.5f, 0.45f, palette::ink, Justification::centred);
    spacedText (g, "PEAK REDUCTION", { 642, 252, 160, 12 }, 8.5f, 0.45f, palette::ink, Justification::centred);

    spacedText (g, "GAIN REDUCTION", { 843, 46, 120, 9 }, 6.0f, 0.4f, palette::ink, Justification::centred);
    spacedText (g, "OUTPUT +10     +4", { 843, 56, 120, 9 }, 6.0f, 0.4f, palette::ink, Justification::centred);

    spacedText (g, "LIMIT", { 30, 266, 80, 10 }, 7.0f, 0.5f, palette::ink, Justification::centred);
    spacedText (g, "COMPRESS", { 20, 344, 100, 10 }, 7.0f, 0.5f, palette::ink, Justification::centred);
    spacedText (g, "ON", { 896, 266, 80, 10 }, 7.0f, 0.5f, palette::ink, Justification::centred);
    spacedText (g, "POWER", { 886, 344, 100, 10 }, 7.0f, 0.5f, palette::ink, Justification::centred);

    spacedText (g, utf8 ("PULSE AUDIO  \xc2\xb7  SERIAL 0142"), { 350, 358, 300, 10 }, 6.5f, 0.5f, palette::inkLight, Justification::centred);
}

void Pulse2AEditor::drawRear (Graphics& g)
{
    spacedText (g, utf8 ("PULSE-2A  \xc2\xb7  REAR PANEL"), { 47, 30, 400, 14 }, 11.0f, 0.4f, palette::red, Justification::centredLeft, true);
    spacedText (g, "SERVICE ADJUSTMENTS", { 47, 48, 400, 10 }, 7.5f, 0.5f, palette::ink, Justification::centredLeft);

    spacedText (g, "HF EMPHASIS  (R37)", { 300, 118, 200, 12 }, 8.0f, 0.4f, palette::ink, Justification::centred);
    spacedText (g, utf8 ("MORE SENSITIVE TO HIGHS  \xe2\x86\x92"), { 300, 282, 200, 10 }, 6.0f, 0.3f, palette::inkLight, Justification::centred);

    spacedText (g, "STEREO LINK", { 590, 146, 120, 10 }, 7.5f, 0.45f, palette::ink, Justification::centred);
    spacedText (g, "LINKED", { 590, 160, 120, 10 }, 6.5f, 0.45f, palette::inkLight, Justification::centred);
    spacedText (g, "DUAL MONO", { 590, 245, 120, 10 }, 6.5f, 0.45f, palette::inkLight, Justification::centred);

    spacedText (g, utf8 ("PULSE AUDIO  \xc2\xb7  SERIAL 0142"), { 350, 358, 300, 10 }, 6.5f, 0.5f, palette::inkLight, Justification::centred);
}

void Pulse2AEditor::paint (Graphics& g)
{
    if (background.isValid())
        g.drawImage (background, getLocalBounds().toFloat());
}

void Pulse2AEditor::timerCallback()
{
    const int mode = roundToInt (meterKnob.getValue());
    if (mode <= 0)
    {
        meter.setCaption ("GAIN REDUCTION");
        meter.setValueVu (-proc.gainReductionDb.load());
    }
    else
    {
        const float ref = mode == 1 ? 10.0f : 4.0f;
        meter.setCaption (mode == 1 ? "OUTPUT  0 VU = +10 dBu" : "OUTPUT  0 VU = +4 dBu");
        meter.setValueVu (proc.outputRmsDbfs.load() + opto::Constants::dBFSToDBu - ref);
    }
    meter.tick (1.0f / 30.0f);
    lamp.setLit (powerSwitch.isOn());
}
