#include "PluginProcessor.h"
#include "PluginEditor.h"

Pulse2AProcessor::Pulse2AProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "Pulse2A", createLayout())
{
    pPeak     = apvts.getRawParameterValue (ParamIDs::peakReduction);
    pGain     = apvts.getRawParameterValue (ParamIDs::gain);
    pLimit    = apvts.getRawParameterValue (ParamIDs::limit);
    pEmphasis = apvts.getRawParameterValue (ParamIDs::emphasis);
    pLink     = apvts.getRawParameterValue (ParamIDs::stereoLink);
    pBypass   = apvts.getRawParameterValue (ParamIDs::bypass);
}

juce::AudioProcessorValueTreeState::ParameterLayout Pulse2AProcessor::createLayout()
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

    layout.add (std::make_unique<AudioParameterBool> (
        ParameterID { ParamIDs::bypass, 1 }, "Bypass", false));

    layout.add (std::make_unique<AudioParameterChoice> (
        ParameterID { ParamIDs::meterMode, 1 }, "Meter", StringArray { "Gain Reduction", "+10", "+4" }, 0));

    return layout;
}

bool Pulse2AProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in  = layouts.getMainInputChannelSet();
    const auto out = layouts.getMainOutputChannelSet();
    const auto mono = juce::AudioChannelSet::mono(), stereo = juce::AudioChannelSet::stereo();
    if (out != mono && out != stereo) return false;
    // mono -> mono, stereo -> stereo, and mono -> stereo (mono track into a
    // stereo insert in Logic, Pro Tools, Cubase...)
    return in == out || (in == mono && out == stereo);
}

void Pulse2AProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    // Always prepared for two channels: hosts may change the layout between
    // prepareToPlay and processBlock, and the buffer decides what is processed.
    const int numChannels = opto::OptoLeveler::maxChannels;
    maxBlock = juce::jmax (1, samplesPerBlock);

    oversampling = std::make_unique<juce::dsp::Oversampling<float>> (
        (size_t) numChannels, oversamplingFactorLog2,
        juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true,
        true);   // integer latency: a fractional delay makes the reported latency exact, so
                 // the DAW's compensation leaves no sub-sample timing offset at any rate
    oversampling->initProcessing ((size_t) maxBlock);

    leveler.prepare (sampleRate * double (1 << oversamplingFactorLog2), numChannels);

    const int latency = (int) std::round (oversampling->getLatencyInSamples());
    setLatencySamples (latency);

    // dry path delayed by the same latency, so bypass keeps the timing
    dryDelay.setSize (numChannels, juce::jmax (1, latency), false, true);
    dryDelay.clear();
    dryPos = 0;
    dryScratch.setSize (numChannels, maxBlock, false, true);

    bypassMix.reset (sampleRate, 0.02);
    bypassMix.setCurrentAndTargetValue (pBypass->load() > 0.5f ? 1.0f : 0.0f);
}

void Pulse2AProcessor::delayDry (juce::AudioBuffer<float>& buffer, int start, int n)
{
    const int len = dryDelay.getNumSamples();
    if (len == 0) return;   // not prepared yet: pass through
    const int latency = getLatencySamples();
    for (int c = 0; c < juce::jmin (buffer.getNumChannels(), dryDelay.getNumChannels()); ++c)
    {
        auto* d = dryDelay.getWritePointer (c);
        auto* x = buffer.getWritePointer (c, start);
        int pos = dryPos;
        for (int i = 0; i < n; ++i)
        {
            const float in = x[i];
            x[i] = latency > 0 ? d[pos] : in;
            d[pos] = in;
            if (++pos >= len) pos = 0;
        }
    }
    dryPos = (dryPos + n) % len;
}

void Pulse2AProcessor::prepareInputs (juce::AudioBuffer<float>& buffer)
{
    const int numIn = getTotalNumInputChannels();
    const int numOut = getTotalNumOutputChannels();
    if (numIn == 1 && numOut >= 2)
        buffer.copyFrom (1, 0, buffer, 0, 0, buffer.getNumSamples());   // mono source on both sides
    else
        for (int c = numIn; c < numOut; ++c)
            buffer.clear (c, 0, buffer.getNumSamples());
}

void Pulse2AProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    // Hosts that bypass without our parameter: pass audio, keep the latency.
    prepareInputs (buffer);
    for (int start = 0; start < buffer.getNumSamples(); start += maxBlock)
        delayDry (buffer, start, juce::jmin (maxBlock, buffer.getNumSamples() - start));
}

void Pulse2AProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();
    if (numSamples == 0 || oversampling == nullptr) return;

    prepareInputs (buffer);

    opto::Parameters p;
    p.peakReduction = pPeak->load();
    p.gain          = pGain->load();
    p.limit         = pLimit->load() > 0.5f;
    p.emphasis      = pEmphasis->load();
    p.stereoLink    = pLink->load() > 0.5f;
    leveler.setParameters (p);
    bypassMix.setTargetValue (pBypass->load() > 0.5f ? 1.0f : 0.0f);

    // Some hosts send more samples than they announced in prepareToPlay:
    // work in chunks the oversampler was prepared for.
    const int nch = juce::jmin (buffer.getNumChannels(), dryScratch.getNumChannels());
    juce::dsp::AudioBlock<float> whole = juce::dsp::AudioBlock<float> (buffer).getSubsetChannelBlock (0, (size_t) nch);
    for (int start = 0; start < numSamples; start += maxBlock)
    {
        const int n = juce::jmin (maxBlock, numSamples - start);
        auto block = whole.getSubBlock ((size_t) start, (size_t) n);

        // dry copy goes through a delay equal to the latency, every block, so
        // bypass is instant and time-aligned whenever the host switches it
        for (int c = 0; c < nch; ++c)
            dryScratch.copyFrom (c, 0, buffer, c, start, n);
        delayDry (dryScratch, 0, n);

        auto up = oversampling->processSamplesUp (block);
        float* channels[opto::OptoLeveler::maxChannels] {};
        const int och = (int) juce::jmin (up.getNumChannels(), (size_t) opto::OptoLeveler::maxChannels);
        for (int c = 0; c < och; ++c) channels[c] = up.getChannelPointer ((size_t) c);
        leveler.process (channels, och, (int) up.getNumSamples());
        oversampling->processSamplesDown (block);

        if (bypassMix.isSmoothing() || bypassMix.getTargetValue() > 0.0f)
        {
            for (int i = 0; i < n; ++i)
            {
                const float b = bypassMix.getNextValue();
                for (int c = 0; c < nch; ++c)
                {
                    auto* y = buffer.getWritePointer (c, start);
                    y[i] = y[i] * (1.0f - b) + dryScratch.getSample (c, i) * b;
                }
            }
        }
    }

    gainReductionDb.store (leveler.getGainReductionDb());
    float rms = 0.0f;
    for (int c = 0; c < buffer.getNumChannels(); ++c)
        rms = juce::jmax (rms, buffer.getRMSLevel (c, 0, buffer.getNumSamples()));
    outputRmsDbfs.store (juce::Decibels::gainToDecibels (rms, -100.0f));
}

void Pulse2AProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void Pulse2AProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorParameter* Pulse2AProcessor::getBypassParameter() const
{
    return apvts.getParameter (ParamIDs::bypass);
}

juce::AudioProcessorEditor* Pulse2AProcessor::createEditor()
{
    return new Pulse2AEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new Pulse2AProcessor();
}
