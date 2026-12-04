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

// ---------------------------------------------------------------------------
// Attack and release as heard through the whole plug-in (oversampling included),
// at a host sample rate, with the reported latency compensated as a DAW does.
// The output with Peak Reduction 75 is compared with Peak Reduction 0, each as
// the energy over exactly two periods of the 1 kHz tone, then averaged over a
// half period (the cell moves in half-cycle steps).
struct Seg { double dbfs, secs; };

static std::vector<double> renderThrough (double rate, float pr, const std::vector<Seg>& segs)
{
    Pulse2AProcessor p;
    p.setPlayConfigDetails (2, 2, rate, 512);
    setParam (p, "peakReduction", pr / 100.0f);
    setParam (p, "gain", 0.5f);
    p.prepareToPlay (rate, 512);
    const int L = p.getLatencySamples();
    std::vector<double> in, out;
    double ph = 0;
    for (auto& sg : segs)
        for (int i = 0, n = int (sg.secs * rate); i < n; ++i)
        {
            in.push_back (std::pow (10.0, sg.dbfs / 20.0) * std::sqrt (2.0) * std::sin (ph));
            ph += 2 * MathConstants<double>::pi * 1000.0 / rate;
        }
    in.resize (in.size() + size_t (L), 0.0);
    AudioBuffer<float> b (2, 512); MidiBuffer midi;
    for (size_t done = 0; done < in.size(); done += 512)
    {
        const int m = (int) std::min<size_t> (512, in.size() - done);
        b.setSize (2, m, false, false, true);
        for (int i = 0; i < m; ++i) b.setSample (0, i, (float) in[done + size_t (i)]), b.setSample (1, i, (float) in[done + size_t (i)]);
        p.processBlock (b, midi);
        for (int i = 0; i < m; ++i) out.push_back (b.getSample (0, i));
    }
    return std::vector<double> (out.begin() + L, out.end());   // latency compensation
}

static std::vector<std::pair<double, double>> heardGr (double rate, const std::vector<Seg>& segs)
{
    const auto a = renderThrough (rate, 0, segs), b = renderThrough (rate, 75, segs);
    const size_t n = std::min (a.size(), b.size());
    std::vector<double> ca (n + 1, 0.0), cb (n + 1, 0.0);
    for (size_t i = 0; i < n; ++i) { ca[i + 1] = ca[i] + a[i] * a[i]; cb[i + 1] = cb[i] + b[i] * b[i]; }
    auto span = [] (const std::vector<double>& c, double x0, double x1) {
        auto at = [&c] (double x) { const size_t i = size_t (x); const double f = x - double (i); return c[i] + f * (c[i + 1] - c[i]); };
        return at (x1) - at (x0);
    };
    const double period = rate / 1000.0;
    std::vector<double> gr;
    const size_t first = size_t (period) + 1;
    for (size_t i = first; double (i) + period + 1 < double (n); ++i)
        gr.push_back (10 * std::log10 (span (ca, double (i) - period, double (i) + period) / span (cb, double (i) - period, double (i) + period)));
    std::vector<double> cg (gr.size() + 1, 0.0);
    for (size_t i = 0; i < gr.size(); ++i) cg[i + 1] = cg[i] + gr[i];
    const double q = period / 4;
    std::vector<std::pair<double, double>> g;
    for (size_t i = size_t (q) + 1; double (i) + q + 1 < double (gr.size()); ++i)
        g.push_back ({ double (i + first) / rate, span (cg, double (i) - q + 0.5, double (i) + q + 0.5) / (2 * q) });
    return g;
}

static double crossingTime (const std::vector<std::pair<double, double>>& v, double t0, double level, bool rising)
{
    for (size_t i = 1; i < v.size(); ++i)
    {
        if (v[i - 1].first < t0) continue;
        const bool c = rising ? (v[i].second >= level && v[i - 1].second < level) : (v[i].second <= level && v[i - 1].second > level);
        if (c) return v[i - 1].first + (level - v[i - 1].second) / (v[i].second - v[i - 1].second) * (v[i].first - v[i - 1].first) - t0;
    }
    return std::nan ("");
}

static double heardAttackMs (double rate)
{
    const auto g = heardGr (rate, { { -40, 1.0 }, { -10, 1.0 } });
    double fin = 0; for (auto& x : g) if (x.first <= 1.995) fin = x.second;
    return 1000 * crossingTime (g, 1.0, 0.63 * fin, true);
}

static double heardReleaseHalfMs (double rate)
{
    const auto g = heardGr (rate, { { -40, 0.5 }, { -10, 0.3 }, { -40, 0.5 } });
    double peak = 0; for (auto& x : g) if (x.first < 0.8) peak = x.second;
    return 1000 * crossingTime (g, 0.8, 0.5 * peak, false);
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
    if (argc > 2 && String (argv[1]) == "--timing")   // quick check used while tuning
    {
        const double rate = String (argv[2]).getDoubleValue();
        std::printf ("%.6f %.6f\n", heardAttackMs (rate), heardReleaseHalfMs (rate));
        return 0;
    }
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

    std::puts ("\n== attack and release heard through the plug-in (0.1 % of 10 ms / 60 ms)");
    for (double rate : { 44100.0, 48000.0, 88200.0, 96000.0, 192000.0 })
    {
        const double a = heardAttackMs (rate), r = heardReleaseHalfMs (rate);
        expect (std::abs (a - 10.0) <= 0.01, String (rate / 1000.0, 1) + " kHz: attack " + String (a, 4) + " ms (error " + String (100 * (a - 10.0) / 10.0, 3) + " %)");
        expect (std::abs (r - 60.0) <= 0.06, String (rate / 1000.0, 1) + " kHz: first half of release " + String (r, 4) + " ms (error " + String (100 * (r - 60.0) / 60.0, 3) + " %)");
    }

    std::printf ("\n%s: %d failure(s)\n", failures ? "FAILED" : "OK", failures);
    return failures ? 1 : 0;
}
