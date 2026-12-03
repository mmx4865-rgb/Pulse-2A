#include "PluginProcessor.h"
#include "PluginEditor.h"

LumenLevelerProcessor::LumenLevelerProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "LumenLeveler", createLayout())
{
    pPeak     = apvts.getRawParameterValue (ParamIDs::peakReduction);
    pGain     = apvts.getRawParameterValue (ParamIDs::gain);
    pLimit    = apvts.getRawParameterValue (ParamIDs::limit);
    pEmphasis = apvts.getRawParameterValue (ParamIDs::emphasis);
    pLink     = apvts.getRawParameterValue (ParamIDs::stereoLink);
}

juce::AudioProcessorValueTreeState::ParameterLayout LumenLevelerProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;

    auto knobAttrs = AudioParameterFloatAttributes().withStringFromValueFunction (
        [] (float v, int) { return String (v, 1); });

    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { ParamIDs::peakReduction, 1 }, "Peak Reduction",
        NormalisableRange<float> (0.0f, 100.0f, 0.1f), 0.0f, knobAttrs));

    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { ParamIDs::gain, 1 }, "Gain",
        NormalisableRange<float> (0.0f, 100.0f, 0.1f), 50.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) {
            const float db = opto::gainKnobToDb (v);
            return String (v, 1) + " (" + (db >= 0 ? "+" : "") + String (db, 1) + " dB)";
        })));

    layout.add (std::make_unique<AudioParameterBool> (
        ParameterID { ParamIDs::limit, 1 }, "Compress/Limit", false,
        AudioParameterBoolAttributes().withStringFromValueFunction ([] (bool v, int) { return v ? "Limit" : "Compress"; })));

    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { ParamIDs::emphasis, 1 }, "HF Emphasis",
        NormalisableRange<float> (0.0f, 100.0f, 0.1f), 0.0f, knobAttrs));

    layout.add (std::make_unique<AudioParameterBool> (
        ParameterID { ParamIDs::stereoLink, 1 }, "Stereo Link", true));

    layout.add (std::make_unique<AudioParameterChoice> (
        ParameterID { ParamIDs::meterMode, 1 }, "Meter", StringArray { "Gain Reduction", "+4", "+10" }, 0));

    return layout;
}

bool LumenLevelerProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in  = layouts.getMainInputChannelSet();
    const auto out = layouts.getMainOutputChannelSet();
    if (in != out) return false;
    return out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();
}

void LumenLevelerProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    const int numChannels = juce::jmax (1, getTotalNumOutputChannels());

    oversampling = std::make_unique<juce::dsp::Oversampling<float>> (
        (size_t) numChannels, oversamplingFactorLog2,
        juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, false);
    oversampling->initProcessing ((size_t) samplesPerBlock);

    leveler.prepare (sampleRate * double (1 << oversamplingFactorLog2), numChannels);
    setLatencySamples ((int) std::round (oversampling->getLatencyInSamples()));
}

void LumenLevelerProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numIn = getTotalNumInputChannels();
    for (int c = numIn; c < getTotalNumOutputChannels(); ++c)
        buffer.clear (c, 0, buffer.getNumSamples());

    opto::Parameters p;
    p.peakReduction = pPeak->load();
    p.gain          = pGain->load();
    p.limit         = pLimit->load() > 0.5f;
    p.emphasis      = pEmphasis->load();
    p.stereoLink    = pLink->load() > 0.5f;
    leveler.setParameters (p);

    juce::dsp::AudioBlock<float> block (buffer);
    auto up = oversampling->processSamplesUp (block);

    float* channels[opto::OptoLeveler::maxChannels] {};
    const int nch = (int) juce::jmin (up.getNumChannels(), (size_t) opto::OptoLeveler::maxChannels);
    for (int c = 0; c < nch; ++c) channels[c] = up.getChannelPointer ((size_t) c);
    leveler.process (channels, nch, (int) up.getNumSamples());

    oversampling->processSamplesDown (block);

    gainReductionDb.store (leveler.getGainReductionDb());
    float rms = 0.0f;
    for (int c = 0; c < buffer.getNumChannels(); ++c)
        rms = juce::jmax (rms, buffer.getRMSLevel (c, 0, buffer.getNumSamples()));
    outputRmsDbfs.store (juce::Decibels::gainToDecibels (rms, -100.0f));
}

void LumenLevelerProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void LumenLevelerProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* LumenLevelerProcessor::createEditor()
{
    return new LumenLevelerEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new LumenLevelerProcessor();
}
