#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include "dsp/OptoLeveler.h"

namespace ParamIDs
{
    inline constexpr auto peakReduction = "peakReduction";
    inline constexpr auto gain          = "gain";
    inline constexpr auto limit         = "limit";
    inline constexpr auto emphasis      = "emphasis";
    inline constexpr auto stereoLink    = "stereoLink";
    inline constexpr auto meterMode     = "meterMode";
    inline constexpr auto bypass        = "bypass";
}

class LumenLevelerProcessor : public juce::AudioProcessor
{
public:
    LumenLevelerProcessor();
    ~LumenLevelerProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    using AudioProcessor::processBlockBypassed;
    juce::AudioProcessorParameter* getBypassParameter() const override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;

    // Read by the editor's meter (audio thread writes, UI thread reads).
    std::atomic<float> gainReductionDb { 0.0f };
    std::atomic<float> outputRmsDbfs { -100.0f };

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    static constexpr size_t oversamplingFactorLog2 = 2;   // 4x: keeps the tube/transformer harmonics alias-free
    std::unique_ptr<juce::dsp::Oversampling<float>> oversampling;
    opto::OptoLeveler leveler;

    std::atomic<float>* pPeak = nullptr;
    std::atomic<float>* pGain = nullptr;
    std::atomic<float>* pLimit = nullptr;
    std::atomic<float>* pEmphasis = nullptr;
    std::atomic<float>* pLink = nullptr;
    std::atomic<float>* pBypass = nullptr;

    void prepareInputs (juce::AudioBuffer<float>&);
    void delayDry (juce::AudioBuffer<float>&, int start, int n);

    int maxBlock = 512;
    juce::AudioBuffer<float> dryDelay, dryScratch;
    int dryPos = 0;
    juce::LinearSmoothedValue<float> bypassMix;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LumenLevelerProcessor)
};
