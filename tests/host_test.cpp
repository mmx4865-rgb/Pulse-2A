// Loads the built plugin binaries the way a DAW does and exercises them:
// several sample rates and block sizes (including 1 and odd sizes), mono and
// stereo, automation, state save/restore, latency, NaN/denormal safety, and
// opening the editor (a snapshot is written to a PNG for review).
//
// Usage: lumen_host_test <plugin file or LV2 URI> [...] --snapshot out.png
// LV2 plugins are identified by URI; put the bundle's folder in LV2_PATH.

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <random>

using namespace juce;

static int failures = 0;
static void expect (bool ok, const String& what)
{
    std::printf ("  [%s] %s\n", ok ? "PASS" : "FAIL", what.toRawUTF8());
    if (! ok) ++failures;
}

static bool allFinite (const AudioBuffer<float>& b)
{
    for (int c = 0; c < b.getNumChannels(); ++c)
        for (int i = 0; i < b.getNumSamples(); ++i)
            if (! std::isfinite (b.getSample (c, i)) || std::abs (b.getSample (c, i)) > 64.0f) return false;
    return true;
}

static void processFor (AudioPluginInstance& p, int channels, double seconds, double sr, int maxBlock, std::mt19937& rng, float amp, bool randomBlocks)
{
    AudioBuffer<float> buf (channels, maxBlock);
    MidiBuffer midi;
    std::uniform_int_distribution<int> bs (1, maxBlock);
    double phase = 0;
    const int total = int (seconds * sr);
    bool finite = true;
    for (int done = 0; done < total;)
    {
        const int n = randomBlocks ? bs (rng) : maxBlock;
        buf.setSize (channels, n, false, false, true);
        for (int i = 0; i < n; ++i)
        {
            const float v = amp * (float) std::sin (phase);
            phase += 2.0 * MathConstants<double>::pi * 220.0 / sr;
            for (int c = 0; c < channels; ++c) buf.setSample (c, i, v);
        }
        p.processBlock (buf, midi);
        finite = finite && allFinite (buf);
        done += n;
    }
    expect (finite, "output finite and bounded (" + String (channels) + " ch, " + String (sr) + " Hz, block<=" + String (maxBlock) + (randomBlocks ? " random" : "") + ")");
}

static float steadyRms (AudioPluginInstance& p, int channels, double sr, float amp)
{
    const int block = 512;
    AudioBuffer<float> buf (channels, block);
    MidiBuffer midi; double phase = 0; float rms = 0;
    for (int k = 0; k < int (2.0 * sr / block); ++k)
    {
        for (int i = 0; i < block; ++i)
        {
            const float v = amp * (float) std::sin (phase);
            phase += 2.0 * MathConstants<double>::pi * 1000.0 / sr;
            for (int c = 0; c < channels; ++c) buf.setSample (c, i, v);
        }
        p.processBlock (buf, midi);
        rms = buf.getRMSLevel (0, 0, block);
    }
    return Decibels::gainToDecibels (rms);
}

static AudioProcessorParameter* findParam (AudioPluginInstance& p, const String& name)
{
    for (auto* prm : p.getParameters())
        if (prm->getName (64).equalsIgnoreCase (name)) return prm;
    return nullptr;
}

static void testPlugin (AudioPluginFormatManager& fm, const String& path, const File& snapshot)
{
    std::printf ("\n== %s\n", path.toRawUTF8());
    OwnedArray<PluginDescription> types;
    for (auto* f : fm.getFormats())
    {
        if (! f->fileMightContainThisPluginType (path)) continue;
        KnownPluginList list;
        list.scanAndAddFile (path, true, types, *f);
        if (! types.isEmpty()) { std::printf ("  format: %s\n", f->getName().toRawUTF8()); break; }
    }
    expect (! types.isEmpty(), "plugin found by the host scanner");
    if (types.isEmpty()) return;

    const auto& desc = *types[0];
    std::printf ("  name: %s / %s, category: %s\n", desc.name.toRawUTF8(), desc.manufacturerName.toRawUTF8(), desc.category.toRawUTF8());

    std::mt19937 rng (1234);
    for (double sr : { 44100.0, 48000.0, 88200.0, 96000.0, 192000.0, 384000.0 })
    {
        String err;
        auto inst = fm.createPluginInstance (desc, sr, 512, err);
        expect (inst != nullptr, "instantiate at " + String (sr) + " Hz " + err);
        if (! inst) continue;

        // LV2 ports are fixed when the bundle is built (stereo here), so a host
        // cannot switch an LV2 instance to mono at run time.
        // JUCE's VST3 *test host* does not pass a layout change on to the plugin
        // (the plugin stays stereo), so mono audio is checked in processor_test
        // and only the layout negotiation is checked here for VST3.
        const bool fixedPorts = desc.pluginFormatName == "LV2" || desc.pluginFormatName == "VST3";
        for (int ch : { 2, 1 })
        {
            if (fixedPorts && ch == 1) continue;
            inst->releaseResources();   // DAWs deactivate a plugin before changing its layout
            auto layout = inst->getBusesLayout();
            const auto set = ch == 2 ? AudioChannelSet::stereo() : AudioChannelSet::mono();
            layout.getMainInputChannelSet() = set;
            layout.getMainOutputChannelSet() = set;
            const bool ok = inst->setBusesLayout (layout);
            expect (ok, String (ch) + "-channel layout accepted");
            if (! ok) continue;
            inst->prepareToPlay (sr, 512);
            if (auto* pr = findParam (*inst, "Peak Reduction")) pr->setValueNotifyingHost (0.7f);
            processFor (*inst, ch, 1.0, sr, 512, rng, 0.5f, true);
            processFor (*inst, ch, 0.2, sr, 1, rng, 0.5f, false);
            inst->releaseResources();
        }
    }

    // layout negotiation, as a DAW does it before inserting the plugin
    if (desc.pluginFormatName != "LV2")
    {
        String e2;
        auto p = fm.createPluginInstance (desc, 48000.0, 512, e2);
        p->releaseResources();
        auto layoutFor = [] (AudioChannelSet in, AudioChannelSet out)
        {
            AudioProcessor::BusesLayout l;
            l.inputBuses.add (in); l.outputBuses.add (out);
            return l;
        };
        const auto mono = AudioChannelSet::mono(), stereo = AudioChannelSet::stereo();
        expect (p->checkBusesLayoutSupported (layoutFor (stereo, stereo)), "negotiates stereo -> stereo");
        expect (p->checkBusesLayoutSupported (layoutFor (mono, mono)),     "negotiates mono -> mono");
        expect (p->checkBusesLayoutSupported (layoutFor (mono, stereo)),   "negotiates mono -> stereo (mono track, stereo insert)");
        expect (! p->checkBusesLayoutSupported (layoutFor (stereo, mono)), "refuses stereo -> mono");
        expect (! p->checkBusesLayoutSupported (layoutFor (AudioChannelSet::create5point1(), AudioChannelSet::create5point1())), "refuses 5.1");
    }

    String err;
    auto inst = fm.createPluginInstance (desc, 48000.0, 512, err);
    if (! inst) return;
    inst->prepareToPlay (48000.0, 512);
    std::printf ("  latency: %d samples\n", inst->getLatencySamples());
    expect (inst->getLatencySamples() >= 0 && inst->getLatencySamples() < 64, "latency reported and small");

    // behaviour through the host: unity at rest, compression with Peak Reduction, Gain is make-up
    auto* pPeak = findParam (*inst, "Peak Reduction");
    auto* pGain = findParam (*inst, "Gain");
    expect (pPeak && pGain, "parameters visible to the host");
    if (pPeak && pGain)
    {
        pPeak->setValueNotifyingHost (0.0f); pGain->setValueNotifyingHost (0.5f);
        const float dry = steadyRms (*inst, 2, 48000.0, Decibels::decibelsToGain (-18.0f) * 1.414f);
        expect (std::abs (dry + 18.0f) < 0.5f, "unity at Peak Reduction 0 / Gain 50: " + String (dry, 2) + " dBFS");
        pPeak->setValueNotifyingHost (0.7f);
        const float comp = steadyRms (*inst, 2, 48000.0, Decibels::decibelsToGain (-18.0f) * 1.414f);
        expect (comp < dry - 3.0f, "Peak Reduction compresses: " + String (comp, 2) + " dBFS");
        pGain->setValueNotifyingHost (0.7f);
        const float made = steadyRms (*inst, 2, 48000.0, Decibels::decibelsToGain (-18.0f) * 1.414f);
        expect (std::abs ((made - comp) - 12.0f) < 1.5f, "Gain +12 dB is make-up only: +" + String (made - comp, 2) + " dB");
    }

    // host bypass: the host finds our bypass parameter, and bypassed audio is
    // the input delayed by exactly the reported latency (no timing jump)
    if (auto* bp = inst->getBypassParameter())
    {
        expect (true, "host bypass parameter exposed (" + bp->getName (32) + ")");
        if (auto* pr = findParam (*inst, "Peak Reduction")) pr->setValueNotifyingHost (0.8f);
        bp->setValueNotifyingHost (1.0f);
        const int L = inst->getLatencySamples();
        AudioBuffer<float> b (2, 256); MidiBuffer m;
        std::vector<float> in, out;
        for (int k = 0; k < 40; ++k)
        {
            for (int i = 0; i < 256; ++i)
            {
                const float v = 0.5f * std::sin (0.031f * float (k * 256 + i));
                b.setSample (0, i, v); b.setSample (1, i, v); in.push_back (v);
            }
            inst->processBlock (b, m);
            for (int i = 0; i < 256; ++i) out.push_back (b.getSample (0, i));
        }
        float err = 0;
        for (size_t i = 8192; i < out.size(); ++i) err = jmax (err, std::abs (out[i] - in[i - (size_t) L]));
        expect (err < 1e-5f, "bypassed audio == input delayed by the latency (max error " + String (err) + ")");
        bp->setValueNotifyingHost (0.0f);
        if (auto* pr = findParam (*inst, "Peak Reduction")) pr->setValueNotifyingHost (0.0f);
    }
    else if (desc.pluginFormatName != "LV2")
        expect (false, "host bypass parameter exposed");

    // automation at audio rate: move every parameter every block
    {
        AudioBuffer<float> buf (2, 64); MidiBuffer midi; bool finite = true;
        for (int k = 0; k < 3000; ++k)
        {
            for (auto* prm : inst->getParameters()) prm->setValue ((float) ((k * 7 + prm->getParameterIndex() * 13) % 101) / 100.0f);
            for (int i = 0; i < 64; ++i) buf.setSample (0, i, 0.5f * std::sin (0.07f * float (k * 64 + i))), buf.setSample (1, i, buf.getSample (0, i));
            inst->processBlock (buf, midi);
            finite = finite && allFinite (buf);
        }
        expect (finite, "fast automation of all parameters stays clean");
    }

    // silence in -> silence out (no denormals / DC)
    {
        AudioBuffer<float> buf (2, 512); MidiBuffer midi; float peak = 0;
        for (int k = 0; k < 400; ++k) { buf.clear(); inst->processBlock (buf, midi); peak = buf.getMagnitude (0, 512); }
        expect (peak < 1e-6f, "silence stays silent (" + String (peak) + ")");
    }

    // state round trip
    {
        for (auto* prm : inst->getParameters()) prm->setValueNotifyingHost (0.37f);
        {
            // LV2 delivers parameter changes to the plugin with the next run() call
            AudioBuffer<float> b (2, 512); b.clear(); MidiBuffer m;
            inst->processBlock (b, m);
        }
        MemoryBlock state; inst->getStateInformation (state);
        auto other = fm.createPluginInstance (desc, 48000.0, 512, err);
        other->setStateInformation (state.getData(), (int) state.getSize());
        other->prepareToPlay (48000.0, 512);
        {
            AudioBuffer<float> b (2, 512); b.clear(); MidiBuffer m;
            for (int k = 0; k < 4; ++k) { other->processBlock (b, m); MessageManager::getInstance()->runDispatchLoopUntil (10); }
        }
        bool same = true;
        for (int i = 0; i < inst->getParameters().size(); ++i)
        {
            const auto a = inst->getParameters()[i]->getCurrentValueAsText();
            const auto b = other->getParameters()[i]->getCurrentValueAsText();
            if (a != b) { std::printf ("    %s: %s != %s\n", inst->getParameters()[i]->getName (32).toRawUTF8(), a.toRawUTF8(), b.toRawUTF8()); same = false; }
        }
        expect (state.getSize() > 0 && same, "state saves and restores (" + String ((int) state.getSize()) + " bytes)");
    }

    // editor
    // An LV2 UI is an X11 child window that needs a real host window to embed
    // into; it is the same editor code that the VST3 run opens.
    if (inst->hasEditor() && desc.pluginFormatName != "LV2")
    {
        std::unique_ptr<AudioProcessorEditor> ed (inst->createEditorIfNeeded());
        expect (ed != nullptr && ed->getWidth() > 0, "editor opens (" + (ed ? String (ed->getWidth()) + "x" + String (ed->getHeight()) : String ("none")) + ")");
        if (ed && snapshot != File())
        {
            for (int i = 0; i < 20; ++i) MessageManager::getInstance()->runDispatchLoopUntil (20);
            auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f);
            snapshot.deleteFile();
            FileOutputStream out (snapshot);
            PNGImageFormat().writeImageToStream (img, out);
            std::printf ("  editor snapshot: %s\n", snapshot.getFullPathName().toRawUTF8());
        }
        inst->editorBeingDeleted (ed.get());
    }
}

int main (int argc, char** argv)
{
    std::setvbuf (stdout, nullptr, _IONBF, 0);
    ScopedJuceInitialiser_GUI gui;
    AudioPluginFormatManager fm;
    fm.addDefaultFormats();

    // LV2 hosts discover bundles by scanning a search path first.
    if (auto* lv2Path = std::getenv ("LV2_PATH"))
        for (auto* f : fm.getFormats())
            if (f->getName() == "LV2")
                f->searchPathsForPlugins (FileSearchPath (lv2Path), true, false);

    File snapshot;
    StringArray plugins;
    for (int i = 1; i < argc; ++i)
    {
        if (String (argv[i]) == "--snapshot" && i + 1 < argc) snapshot = File (argv[++i]);
        else plugins.add (argv[i]);
    }
    for (auto& p : plugins) testPlugin (fm, p, snapshot);
    std::printf ("\n%s: %d failure(s)\n", failures ? "FAILED" : "OK", failures);
    return failures ? 1 : 0;
}
