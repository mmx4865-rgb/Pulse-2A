// Calls the AudioProcessor directly (no plugin wrapper in between), to check
// host behaviour that the plugin-format test hosts cannot produce legally:
// blocks larger than announced, empty blocks, re-preparing at another rate,
// and the mono -> stereo layout.

#include "../Source/PluginProcessor.h"

using namespace juce;

static int failures = 0;
static void expect (bool ok, const String& what)
{
    std::printf ("  [%s] %s\n", ok ? "PASS" : "FAIL", what.toRawUTF8());
    if (! ok) ++failures;
}

static bool finite (const AudioBuffer<float>& b)
{
    for (int c = 0; c < b.getNumChannels(); ++c)
        for (int i = 0; i < b.getNumSamples(); ++i)
            if (! std::isfinite (b.getSample (c, i)) || std::abs (b.getSample (c, i)) > 64.0f) return false;
    return true;
}

static void sine (AudioBuffer<float>& b, int channels, double& phase, float amp = 0.3f)
{
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const float v = amp * (float) std::sin (phase);
        phase += 0.05;
        for (int c = 0; c < channels; ++c) b.setSample (c, i, v);
    }
}

static void setParam (Pulse2AProcessor& p, const char* id, float normalised)
{
    p.apvts.getParameter (id)->setValueNotifyingHost (normalised);
}

static void snapshots (const File& dir)
{
    Pulse2AProcessor p;
    p.prepareToPlay (48000.0, 512);
    std::unique_ptr<AudioProcessorEditor> ed (p.createEditor());
    ed->setSize (2000, 770);
    auto save = [&] (const String& name)
    {
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        auto f = dir.getChildFile (name);
        f.deleteFile();
        FileOutputStream out (f);
        PNGImageFormat().writeImageToStream (img, out);
        std::printf ("  snapshot: %s\n", f.getFullPathName().toRawUTF8());
    };
    save ("editor_front.png");
    for (auto* c : ed->getChildren())
        if (auto* b = dynamic_cast<TextButton*> (c))
            if (b->getButtonText().startsWith ("REAR") && b->onClick) b->onClick();
    save ("editor_rear.png");
    expect (ed->getWidth() == 2000 && ed->getHeight() == 770, "editor resizes with fixed aspect ratio");
}

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI gui;
    if (argc > 2 && String (argv[1]) == "--snapshots") { snapshots (File (argv[2])); return failures ? 1 : 0; }
    std::setvbuf (stdout, nullptr, _IONBF, 0);
    std::puts ("== processor (direct calls)");

    {
        Pulse2AProcessor p;
        p.prepareToPlay (48000.0, 256);
        setParam (p, ParamIDs::peakReduction, 0.7f);
        AudioBuffer<float> b (2, 4096); MidiBuffer m; double ph = 0; bool ok = true;
        for (int k = 0; k < 20; ++k) { sine (b, 2, ph); p.processBlock (b, m); ok = ok && finite (b); }
        expect (ok, "blocks 16x larger than announced (4096 > 256)");
        AudioBuffer<float> empty (2, 0);
        p.processBlock (empty, m);
        expect (true, "empty block");

        // compare with the same audio cut into the announced size: identical result
        Pulse2AProcessor q;
        q.prepareToPlay (48000.0, 256);
        setParam (q, ParamIDs::peakReduction, 0.7f);
        Pulse2AProcessor r;
        r.prepareToPlay (48000.0, 256);
        setParam (r, ParamIDs::peakReduction, 0.7f);
        AudioBuffer<float> big (2, 4096), small (2, 4096); double p1 = 0, p2 = 0;
        float diff = 0;
        for (int k = 0; k < 10; ++k)
        {
            sine (big, 2, p1); sine (small, 2, p2);
            q.processBlock (big, m);
            for (int s = 0; s < 4096; s += 256)
            {
                AudioBuffer<float> part (small.getArrayOfWritePointers(), 2, s, 256);
                r.processBlock (part, m);
            }
            for (int i = 0; i < 4096; ++i) diff = jmax (diff, std::abs (big.getSample (0, i) - small.getSample (0, i)));
        }
        expect (diff < 1e-4f, "large block gives the same audio as announced-size blocks (max diff " + String (diff) + ")");
    }

    {
        Pulse2AProcessor p;
        bool ok = true; MidiBuffer m; double ph = 0;
        for (double sr : { 44100.0, 96000.0, 22050.0, 384000.0, 48000.0 })
        {
            p.prepareToPlay (sr, 512);
            AudioBuffer<float> b (2, 512);
            for (int k = 0; k < 50; ++k) { sine (b, 2, ph); p.processBlock (b, m); ok = ok && finite (b); }
        }
        expect (ok, "re-prepared at 44.1 / 96 / 22.05 / 384 / 48 kHz without release");
    }

    {
        Pulse2AProcessor p;
        AudioProcessor::BusesLayout layout;
        layout.inputBuses.add (AudioChannelSet::mono());
        layout.outputBuses.add (AudioChannelSet::stereo());
        expect (p.setBusesLayout (layout), "mono in -> stereo out accepted");
        p.prepareToPlay (48000.0, 512);
        AudioBuffer<float> b (2, 512); MidiBuffer m; double ph = 0; float l = 0, r = 0;
        for (int k = 0; k < 100; ++k)
        {
            b.clear(); sine (b, 1, ph);
            p.processBlock (b, m);
            l = b.getRMSLevel (0, 0, 512); r = b.getRMSLevel (1, 0, 512);
        }
        expect (l > 0.05f && std::abs (l - r) < 1e-5f, "mono source on both outputs (L " + String (l, 4) + ", R " + String (r, 4) + ")");

        AudioProcessor::BusesLayout bad;
        bad.inputBuses.add (AudioChannelSet::stereo());
        bad.outputBuses.add (AudioChannelSet::mono());
        expect (! p.checkBusesLayoutSupported (bad), "stereo in -> mono out refused");
    }

    {
        // bypass switched on in the middle of playback: no jump, aligned with latency
        Pulse2AProcessor p;
        p.prepareToPlay (48000.0, 128);
        const int L = p.getLatencySamples();
        setParam (p, ParamIDs::peakReduction, 0.8f);
        AudioBuffer<float> b (2, 128); MidiBuffer m; double ph = 0;
        std::vector<float> in, out;
        float maxStep = 0, prev = 0;
        for (int k = 0; k < 400; ++k)
        {
            if (k == 200) setParam (p, ParamIDs::bypass, 1.0f);
            sine (b, 2, ph);
            for (int i = 0; i < 128; ++i) in.push_back (b.getSample (0, i));
            p.processBlock (b, m);
            for (int i = 0; i < 128; ++i)
            {
                const float y = b.getSample (0, i);
                if (! out.empty()) maxStep = jmax (maxStep, std::abs (y - prev));
                prev = y; out.push_back (y);
            }
        }
        float err = 0;
        for (size_t i = 300 * 128; i < out.size(); ++i) err = jmax (err, std::abs (out[i] - in[i - (size_t) L]));
        expect (err < 1e-6f, "bypassed output == input delayed by latency " + String (L) + " (error " + String (err) + ")");
        expect (maxStep < 0.05f, "no click when bypass engages (largest sample step " + String (maxStep, 4) + ")");
    }

    std::printf ("\n%s: %d failure(s)\n", failures ? "FAILED" : "OK", failures);
    return failures ? 1 : 0;
}
