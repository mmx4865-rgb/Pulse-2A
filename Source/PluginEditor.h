#pragma once

#include "PluginProcessor.h"

// Everything is laid out on a 1000 x 385 design canvas and scaled to the
// window, so the editor can be resized freely (fixed aspect ratio).

class Pulse2ALookAndFeel : public juce::LookAndFeel_V4
{
public:
    Pulse2ALookAndFeel();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider&) override;
    juce::Font getLabelFont (juce::Label&) override;

    static void drawBigKnob (juce::Graphics&, juce::Rectangle<float> area, float angle,
                             float startAngle, float endAngle, bool withNumbers);
    static void drawChickenHead (juce::Graphics&, juce::Rectangle<float> area, float angle);
    static void drawChickenBody (juce::Graphics&, juce::Point<float> centre, float radius, float angle, float skirtRatio = 0.42f);
};

// Chrome bat-handle toggle on a hex nut and knurled washer.
class BatToggle : public juce::Component
{
public:
    std::function<void (bool)> onToggle;
    void setOn (bool shouldBeOn) { if (on != shouldBeOn) { on = shouldBeOn; repaint(); } }
    bool isOn() const { return on; }

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    bool on = false;
};

// Glass jewel pilot lamp.
class PilotLamp : public juce::Component
{
public:
    void setLit (bool l) { if (lit != l) { lit = l; repaint(); } }
    void paint (juce::Graphics&) override;
private:
    bool lit = true;
};

// VU meter with ~300 ms ballistics. Shows gain reduction or output level.
class VuMeter : public juce::Component
{
public:
    VuMeter() { setOpaque (false); }
    void setValueVu (float vu) { target = vu; }
    void tick (float dtSeconds);
    void setCaption (juce::String c) { if (c != caption) { caption = std::move (c); repaint(); } }
    void paint (juce::Graphics&) override;

private:
    float target = 0.0f, needle = 0.0f;
    juce::String caption { "GAIN REDUCTION" };
};

class Pulse2AEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit Pulse2AEditor (Pulse2AProcessor&);
    ~Pulse2AEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    static constexpr float designW = 1000.0f, designH = 385.0f;

private:
    void timerCallback() override;
    void setRearPanel (bool rear);
    void renderBackground();
    void drawFront (juce::Graphics&);
    void drawRear (juce::Graphics&);
    juce::Rectangle<int> scaled (float x, float y, float w, float h) const;

    Pulse2AProcessor& proc;
    Pulse2ALookAndFeel lnf;

    juce::Slider gainKnob, peakKnob, emphasisKnob, meterKnob;
    juce::Label gainValue, peakValue;
    BatToggle limitSwitch, powerSwitch, linkSwitch;
    PilotLamp lamp;
    VuMeter meter;
    juce::TextButton rearButton { "REAR PANEL" }, frontButton { "FRONT PANEL" };
    bool showRear = false;

    juce::Image background;

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    std::unique_ptr<SliderAttachment> gainAtt, peakAtt, emphAtt, meterAtt;
    std::unique_ptr<juce::ParameterAttachment> limitAtt, powerAtt, linkAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Pulse2AEditor)
};
