#include "PluginEditor.h"

namespace colours
{
    const juce::Colour panel    { 0xff2b2d30 };
    const juce::Colour panelHi  { 0xff3a3d41 };
    const juce::Colour ink      { 0xffe8e2d4 };
    const juce::Colour inkDim   { 0xff9c978c };
    const juce::Colour accent   { 0xffd9a441 };   // warm amber
    const juce::Colour meterBg  { 0xfff3e9cf };
    const juce::Colour needle   { 0xff1d1d1d };
    const juce::Colour red      { 0xffb8322a };
}

// ============================================================================ look and feel
LumenLookAndFeel::LumenLookAndFeel()
{
    setColour (juce::ComboBox::backgroundColourId, colours::panelHi);
    setColour (juce::ComboBox::textColourId, colours::ink);
    setColour (juce::ComboBox::outlineColourId, colours::inkDim.withAlpha (0.4f));
    setColour (juce::ComboBox::arrowColourId, colours::ink);
    setColour (juce::PopupMenu::backgroundColourId, colours::panelHi);
    setColour (juce::PopupMenu::textColourId, colours::ink);
    setColour (juce::Label::textColourId, colours::ink);
    setColour (juce::Slider::textBoxTextColourId, colours::inkDim);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
}

void LumenLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                                         float startAngle, float endAngle, juce::Slider&)
{
    using namespace juce;
    const auto bounds = Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (4.0f);
    const float radius = jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto centre = bounds.getCentre();
    const float knobR = radius * 0.72f;

    // scale: 11 ticks with 0..100 numbers on the big knobs
    g.setColour (colours::inkDim);
    const bool big = radius > 50.0f;
    for (int i = 0; i <= 10; ++i)
    {
        const float a = startAngle + (endAngle - startAngle) * (float) i / 10.0f;
        const auto p1 = centre.getPointOnCircumference (knobR + 4.0f, a);
        const auto p2 = centre.getPointOnCircumference (knobR + (i % 5 == 0 ? 11.0f : 8.0f), a);
        g.drawLine ({ p1, p2 }, i % 5 == 0 ? 1.6f : 1.0f);
        if (big && i % 2 == 0)
        {
            const auto t = centre.getPointOnCircumference (radius - 4.0f, a);
            g.setFont (FontOptions (11.0f));
            g.drawText (String (i * 10), Rectangle<float> (24, 14).withCentre (t), Justification::centred);
        }
    }

    // knob body
    ColourGradient body (Colour (0xff4a4a4a), centre.x, centre.y - knobR, Colour (0xff121212), centre.x, centre.y + knobR, false);
    g.setGradientFill (body);
    g.fillEllipse (Rectangle<float> (knobR * 2, knobR * 2).withCentre (centre));
    g.setColour (Colours::black.withAlpha (0.6f));
    g.drawEllipse (Rectangle<float> (knobR * 2, knobR * 2).withCentre (centre), 1.5f);
    g.setColour (Colour (0xff2a2a2a));
    g.fillEllipse (Rectangle<float> (knobR * 1.4f, knobR * 1.4f).withCentre (centre));

    // pointer
    const float a = startAngle + pos * (endAngle - startAngle);
    g.setColour (colours::ink);
    g.drawLine ({ centre.getPointOnCircumference (knobR * 0.35f, a), centre.getPointOnCircumference (knobR * 0.92f, a) }, big ? 3.0f : 2.0f);
}

void LumenLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool, bool)
{
    using namespace juce;
    auto r = b.getLocalBounds().toFloat().reduced (2.0f);
    auto sw = r.removeFromLeft (44.0f).withSizeKeepingCentre (40.0f, 20.0f);
    g.setColour (colours::panelHi.darker (0.4f));
    g.fillRoundedRectangle (sw, 10.0f);
    const bool on = b.getToggleState();
    g.setColour (on ? colours::accent : colours::inkDim);
    g.fillEllipse (Rectangle<float> (16.0f, 16.0f).withCentre ({ on ? sw.getRight() - 10.0f : sw.getX() + 10.0f, sw.getCentreY() }));
    g.setColour (colours::ink);
    g.setFont (FontOptions (12.5f, Font::bold));
    g.drawText (b.getButtonText(), r.withTrimmedLeft (6.0f), Justification::centredLeft);
}

// ============================================================================ meter
void VuMeter::tick (float dt)
{
    // VU: ~300 ms to 99 % -> one-pole with tau ~65 ms
    const float coeff = 1.0f - std::exp (-dt / 0.065f);
    needle += (target - needle) * coeff;
    repaint();
}

void VuMeter::paint (juce::Graphics& g)
{
    using namespace juce;
    auto r = getLocalBounds().toFloat();
    g.setColour (Colour (0xff17181a));
    g.fillRoundedRectangle (r, 8.0f);
    auto face = r.reduced (8.0f);
    ColourGradient light (colours::meterBg, face.getCentreX(), face.getY(), colours::meterBg.darker (0.12f), face.getCentreX(), face.getBottom(), false);
    g.setGradientFill (light);
    g.fillRoundedRectangle (face, 5.0f);

    const float minA = -0.78f, maxA = 0.78f;        // radians from vertical
    // fit the scale (labels included) inside the face
    const float radius = jmin (face.getHeight() * 1.1f, (face.getWidth() * 0.5f - 18.0f) / std::sin (maxA) / 0.99f);
    const Point<float> pivot { face.getCentreX(), face.getY() + 16.0f + radius * 0.99f };
    auto vuToAngle = [&] (float vu) {
        // VU scale is not linear in dB: use the 'percent of 0 VU' voltage law, as real VU faces do
        const float v = jlimit (-20.0f, 3.0f, vu);
        const float pct = std::pow (10.0f, v / 20.0f);                 // 0 VU == 1
        const float pMin = std::pow (10.0f, -20.0f / 20.0f), pMax = std::pow (10.0f, 3.0f / 20.0f);
        return minA + (maxA - minA) * (pct - pMin) / (pMax - pMin);
    };

    // scale arc
    for (float vu : { -20.f, -10.f, -7.f, -5.f, -3.f, -2.f, -1.f, 0.f, 1.f, 2.f, 3.f })
    {
        const float a = vuToAngle (vu);
        const bool red = vu > 0.0f;
        g.setColour (red ? colours::red : colours::needle);
        g.drawLine ({ pivot.getPointOnCircumference (radius * 0.86f, a), pivot.getPointOnCircumference (radius * 0.93f, a) }, 1.4f);
        g.setFont (FontOptions (10.5f, red ? Font::bold : Font::plain));
        const auto t = pivot.getPointOnCircumference (radius * 0.99f, a);
        g.drawText (vu > 0 ? "+" + String ((int) vu) : String ((int) vu), Rectangle<float> (26, 12).withCentre (t), Justification::centred);
    }
    Path arc;
    arc.addCentredArc (pivot.x, pivot.y, radius * 0.86f, radius * 0.86f, 0.0f, minA, vuToAngle (0.0f), true);
    g.setColour (colours::needle);
    g.strokePath (arc, PathStrokeType (1.4f));
    Path redArc;
    redArc.addCentredArc (pivot.x, pivot.y, radius * 0.86f, radius * 0.86f, 0.0f, vuToAngle (0.0f), maxA, true);
    g.setColour (colours::red);
    g.strokePath (redArc, PathStrokeType (3.0f));

    g.setColour (colours::needle.withAlpha (0.75f));
    g.setFont (FontOptions (13.0f, Font::bold));
    g.drawText ("VU", face.withTrimmedTop (face.getHeight() * 0.48f).withHeight (16.0f), Justification::centred);
    g.setFont (FontOptions (10.0f));
    g.drawText (caption, face.withTrimmedTop (face.getHeight() * 0.66f).withHeight (14.0f), Justification::centred);

    // needle
    g.saveState();
    g.reduceClipRegion (face.toNearestInt());
    const float a = vuToAngle (needle);
    g.setColour (colours::needle);
    g.drawLine ({ pivot.getPointOnCircumference (radius * 0.25f, a), pivot.getPointOnCircumference (radius * 0.95f, a) }, 1.6f);
    g.restoreState();
}

// ============================================================================ editor
LumenLevelerEditor::LumenLevelerEditor (LumenLevelerProcessor& p)
    : AudioProcessorEditor (&p), proc (p)
{
    setLookAndFeel (&lnf);

    auto setupKnob = [this] (juce::Slider& s, juce::Label& l, const juce::String& text, bool big)
    {
        s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        s.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
        s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, big ? 120 : 70, 18);
        s.setDoubleClickReturnValue (true, s.getValue());
        addAndMakeVisible (s);
        l.setText (text, juce::dontSendNotification);
        l.setJustificationType (juce::Justification::centred);
        l.setFont (juce::FontOptions (big ? 15.0f : 12.0f, juce::Font::bold));
        addAndMakeVisible (l);
    };
    setupKnob (gainKnob, gainLabel, "GAIN", true);
    setupKnob (peakKnob, peakLabel, "PEAK REDUCTION", true);
    setupKnob (emphasisKnob, emphasisLabel, "HF EMPHASIS", false);

    addAndMakeVisible (limitSwitch);
    addAndMakeVisible (linkSwitch);
    meterBox.addItemList ({ "Gain Reduction", "Output +4", "Output +10" }, 1);
    addAndMakeVisible (meterBox);
    addAndMakeVisible (meter);

    auto& s = proc.apvts;
    gainAtt  = std::make_unique<SliderAttachment> (s, ParamIDs::gain, gainKnob);
    peakAtt  = std::make_unique<SliderAttachment> (s, ParamIDs::peakReduction, peakKnob);
    emphAtt  = std::make_unique<SliderAttachment> (s, ParamIDs::emphasis, emphasisKnob);
    limitAtt = std::make_unique<ButtonAttachment> (s, ParamIDs::limit, limitSwitch);
    linkAtt  = std::make_unique<ButtonAttachment> (s, ParamIDs::stereoLink, linkSwitch);
    meterAtt = std::make_unique<ComboAttachment> (s, ParamIDs::meterMode, meterBox);

    // double-click resets to the defaults rather than to the value at open time
    gainKnob.setDoubleClickReturnValue (true, 50.0);
    peakKnob.setDoubleClickReturnValue (true, 0.0);
    emphasisKnob.setDoubleClickReturnValue (true, 0.0);

    setSize (760, 380);
    startTimerHz (30);
}

LumenLevelerEditor::~LumenLevelerEditor()
{
    setLookAndFeel (nullptr);
}

void LumenLevelerEditor::paint (juce::Graphics& g)
{
    using namespace juce;
    auto r = getLocalBounds().toFloat();
    ColourGradient bg (colours::panelHi, 0, 0, colours::panel, 0, r.getBottom(), false);
    g.setGradientFill (bg);
    g.fillAll();

    // brushed lines
    g.setColour (Colours::white.withAlpha (0.018f));
    for (int yy = 0; yy < getHeight(); yy += 3) g.drawHorizontalLine (yy, 0.0f, r.getRight());

    // header
    g.setColour (colours::ink);
    g.setFont (FontOptions (24.0f, Font::bold));
    g.drawText ("LUMEN  LEVELER", 24, 14, 400, 30, Justification::centredLeft);
    g.setColour (colours::accent);
    g.setFont (FontOptions (11.5f));
    g.drawText ("OPTICAL TUBE LEVELING AMPLIFIER", 26, 42, 400, 16, Justification::centredLeft);

    // rack ears
    g.setColour (Colours::black.withAlpha (0.35f));
    for (auto x : { 10.0f, r.getRight() - 22.0f })
        for (auto y : { 14.0f, r.getBottom() - 26.0f })
            g.fillEllipse (x, y, 12, 12);

    // lower strip
    g.setColour (Colours::black.withAlpha (0.25f));
    g.fillRoundedRectangle (16.0f, r.getBottom() - 92.0f, r.getWidth() - 32.0f, 76.0f, 6.0f);
}

void LumenLevelerEditor::resized()
{
    auto r = getLocalBounds().reduced (24, 0);
    r.removeFromTop (64);
    auto lower = r.removeFromBottom (100).reduced (12, 16);
    auto main = r;

    const int side = (int) (main.getWidth() * 0.29f);
    auto left  = main.removeFromLeft (side);
    auto right = main.removeFromRight (side);
    gainLabel.setBounds (left.removeFromTop (22));
    gainKnob.setBounds (left.reduced (6));
    peakLabel.setBounds (right.removeFromTop (22));
    peakKnob.setBounds (right.reduced (6));

    auto centre = main.reduced (6, 4);
    meterBox.setBounds (centre.removeFromBottom (26).withSizeKeepingCentre (160, 24));
    centre.removeFromBottom (8);
    meter.setBounds (centre.withSizeKeepingCentre (centre.getWidth(), juce::jmin (centre.getHeight(), 170)));

    limitSwitch.setBounds (lower.removeFromLeft (170).withSizeKeepingCentre (170, 28));
    linkSwitch.setBounds (lower.removeFromRight (190).withSizeKeepingCentre (190, 28));
    auto emph = lower.withSizeKeepingCentre (220, lower.getHeight() + 10);
    emphasisLabel.setBounds (emph.removeFromLeft (100));
    emphasisKnob.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    emphasisKnob.setBounds (emph.withSizeKeepingCentre (70, 70));
}

void LumenLevelerEditor::timerCallback()
{
    const int mode = meterBox.getSelectedItemIndex();
    if (mode <= 0)
    {
        meter.setCaption ("GAIN REDUCTION");
        meter.setValueVu (-proc.gainReductionDb.load());
    }
    else
    {
        const float ref = mode == 1 ? 4.0f : 10.0f;
        meter.setCaption (mode == 1 ? "OUTPUT  0 VU = +4 dBu" : "OUTPUT  0 VU = +10 dBu");
        const float dBu = proc.outputRmsDbfs.load() + opto::Constants::dBFSToDBu;
        meter.setValueVu (dBu - ref);
    }
    meter.tick (1.0f / 30.0f);
}
