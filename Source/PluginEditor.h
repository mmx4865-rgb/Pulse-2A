#pragma once

#include "PluginProcessor.h"

class LumenLookAndFeel : public juce::LookAndFeel_V4
{
public:
    LumenLookAndFeel();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider&) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool highlighted, bool down) override;
};

// VU-style meter with ~300 ms ballistics. Shows gain reduction or output level.
class VuMeter : public juce::Component
{
public:
    void setValueVu (float vu) { target = vu; }
    void tick (float dtSeconds);
    void setCaption (juce::String c) { caption = std::move (c); repaint(); }
    void paint (juce::Graphics&) override;

private:
    float target = 0.0f, needle = 0.0f;
    juce::String caption;
};

class LumenLevelerEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit LumenLevelerEditor (LumenLevelerProcessor&);
    ~LumenLevelerEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;

    LumenLevelerProcessor& proc;
    LumenLookAndFeel lnf;

    juce::Slider gainKnob, peakKnob, emphasisKnob;
    juce::Label gainLabel, peakLabel, emphasisLabel;
    juce::ToggleButton limitSwitch { "LIMIT" }, linkSwitch { "STEREO LINK" };
    juce::ComboBox meterBox;
    VuMeter meter;

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using ComboAttachment  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    std::unique_ptr<SliderAttachment> gainAtt, peakAtt, emphAtt;
    std::unique_ptr<ButtonAttachment> limitAtt, linkAtt;
    std::unique_ptr<ComboAttachment> meterAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LumenLevelerEditor)
};
