// Offline measurements of the OptoLeveler DSP core.
// Writes CSV files that tests/run_tests.py checks against the published
// behaviour of the vintage unit and plots.
//
// Runs at 176.4 kHz, the rate the plugin uses internally (4x oversampling at 44.1 kHz).

#include "../Source/dsp/OptoLeveler.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using opto::OptoLeveler;
using opto::Parameters;

static constexpr double fs = 176400.0;
static const double twoPi = 2.0 * 3.14159265358979323846;

static float db2lin (double db) { return float (std::pow (10.0, db / 20.0)); }

struct Run
{
    OptoLeveler dsp;
    std::vector<float> l, r;
    double phase = 0;
    explicit Run (const Parameters& p) { dsp.prepare (fs, 2); dsp.setParameters (p); dsp.reset(); }

    // Feeds a sine and calls onBlock(gr, outputBlock) every `block` samples.
    template <typename F>
    void sine (double hz, double dbfs, double seconds, int block, F&& onBlock)
    {
        const int n = int (seconds * fs);
        l.resize (size_t (block)); r.resize (size_t (block));
        const float a = db2lin (dbfs) * float (std::sqrt (2.0));   // dbfs is RMS
        for (int done = 0; done < n; done += block)
        {
            const int m = std::min (block, n - done);
            for (int i = 0; i < m; ++i)
            {
                l[size_t (i)] = r[size_t (i)] = a * float (std::sin (phase));
                phase += twoPi * hz / fs;
                if (phase > twoPi) phase -= twoPi;
            }
            float* d[2] { l.data(), r.data() };
            dsp.process (d, 2, m);
            onBlock (dsp.getCellGainReductionDb(), l.data(), m);
        }
    }
};

static double rms (const std::vector<float>& v)
{
    double s = 0; for (float x : v) s += double (x) * x;
    return std::sqrt (s / double (std::max<size_t> (1, v.size())));
}

static double goertzelAmp (const std::vector<float>& v, double hz)
{
    double re = 0, im = 0;
    for (size_t i = 0; i < v.size(); ++i)
    {
        // Hann window
        const double w = 0.5 - 0.5 * std::cos (twoPi * double (i) / double (v.size() - 1));
        re += w * v[i] * std::cos (twoPi * hz * double (i) / fs);
        im += w * v[i] * std::sin (twoPi * hz * double (i) / fs);
    }
    return 2.0 * std::sqrt (re * re + im * im) / (0.5 * double (v.size()));
}

static void staticCurves (const std::string& dir)
{
    FILE* f = std::fopen ((dir + "/static.csv").c_str(), "w");
    std::fprintf (f, "mode,pr,in_db,out_db,gr_db\n");
    for (int limit = 0; limit < 2; ++limit)
        for (float pr : { 40.0f, 60.0f, 80.0f })
            for (double in = -40; in <= 6.01; in += 2)
            {
                Parameters p; p.peakReduction = pr; p.limit = limit; p.gain = 50;
                Run run (p);
                std::vector<float> tail; float gr = 0;
                const double secs = 4.0;
                long count = 0; const long tailStart = long ((secs - 0.5) * fs);
                run.sine (1000, in, secs, 4096, [&] (float g, const float* o, int m) {
                    for (int i = 0; i < m; ++i, ++count) if (count >= tailStart) tail.push_back (o[i]);
                    gr = g;
                });
                std::fprintf (f, "%s,%g,%g,%.3f,%.3f\n", limit ? "limit" : "compress", pr, in,
                              20 * std::log10 (rms (tail) + 1e-12), gr);
            }
    std::fclose (f);
}

static void timing (const std::string& dir)
{
    // Attack: quiet -> loud step. Release: loud for `hold` seconds, then quiet.
    FILE* f = std::fopen ((dir + "/timing.csv").c_str(), "w");
    std::fprintf (f, "test,t,gr_db\n");
    const int block = 88; // 0.5 ms resolution

    {
        Parameters p; p.peakReduction = 75;
        Run run (p); double t = 0;
        auto rec = [&] (float g, const float*, int m) { std::fprintf (f, "attack,%.5f,%.4f\n", t, g); t += m / fs; };
        run.sine (1000, -40, 1.0, block, rec);
        run.sine (1000, -10, 1.0, block, rec);
    }
    for (double hold : { 0.3, 10.0 })
    {
        Parameters p; p.peakReduction = 75;
        Run run (p); double t = -hold - 0.5;
        const std::string name = hold < 1 ? "release_short" : "release_long";
        auto rec = [&] (float g, const float*, int m) { std::fprintf (f, "%s,%.5f,%.4f\n", name.c_str(), t, g); t += m / fs; };
        run.sine (1000, -40, 0.5, block * 20, rec);   // t == 0 is the moment the signal drops
        run.sine (1000, -10, hold, block * 20, rec);
        t = 0;
        run.sine (1000, -40, 25.0, block * 20, rec);
    }
    std::fclose (f);
}

static void harmonics (const std::string& dir)
{
    FILE* f = std::fopen ((dir + "/thd.csv").c_str(), "w");
    std::fprintf (f, "freq,gain_knob,pr,in_db,out_db,h2_db,h3_db,h4_db,h5_db,thd_pct\n");
    for (double hz : { 1000.0, 50.0 })
        for (float gk : { 50.0f, 70.0f, 85.0f })
            for (float pr : { 0.0f, 70.0f })
                for (double in : { -30.0, -18.0, -10.0, -4.0, 0.0 })
                {
                    Parameters p; p.peakReduction = pr; p.gain = gk;
                    Run run (p);
                    std::vector<float> tail; long count = 0;
                    const double secs = 3.0; const long tailStart = long ((secs - 1.0) * fs);
                    run.sine (hz, in, secs, 4096, [&] (float, const float* o, int m) {
                        for (int i = 0; i < m; ++i, ++count) if (count >= tailStart) tail.push_back (o[i]);
                    });
                    const double h1 = goertzelAmp (tail, hz);
                    double hs[6] {}; double sum = 0;
                    for (int k = 2; k <= 7; ++k)
                    {
                        const double a = goertzelAmp (tail, hz * k);
                        if (k <= 5) hs[k] = a;
                        sum += a * a;
                    }
                    auto rel = [&] (double a) { return 20 * std::log10 (a / h1 + 1e-12); };
                    std::fprintf (f, "%g,%g,%g,%g,%.3f,%.2f,%.2f,%.2f,%.2f,%.4f\n", hz, gk, pr, in,
                                  20 * std::log10 (rms (tail) + 1e-12),
                                  rel (hs[2]), rel (hs[3]), rel (hs[4]), rel (hs[5]), 100 * std::sqrt (sum) / h1);
                }
    std::fclose (f);
}

static void frequencyResponse (const std::string& dir)
{
    FILE* f = std::fopen ((dir + "/freq.csv").c_str(), "w");
    std::fprintf (f, "freq,gain_db\n");
    for (double hz : { 10.0, 20.0, 30.0, 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0, 15000.0, 20000.0, 30000.0 })
    {
        Parameters p; p.peakReduction = 0; p.gain = 50;
        Run run (p);
        std::vector<float> tail; long count = 0; const double secs = 1.5; const long tailStart = long (0.5 * fs);
        run.sine (hz, -30, secs, 4096, [&] (float, const float* o, int m) {
            for (int i = 0; i < m; ++i, ++count) if (count >= tailStart) tail.push_back (o[i]);
        });
        std::fprintf (f, "%g,%.3f\n", hz, 20 * std::log10 (rms (tail) + 1e-12) + 30.0);
    }
    std::fclose (f);
}

// ---------------------------------------------------------------------------
// Precise figures (written to precise.csv, checked to 0.1 % by run_tests.py).

using Series = std::vector<std::pair<double, double>>;

static double crossing (const Series& v, double level, bool rising)
{
    for (size_t i = 1; i < v.size(); ++i)
    {
        const bool c = rising ? (v[i].second >= level && v[i - 1].second < level)
                              : (v[i].second <= level && v[i - 1].second > level);
        if (c)
        {
            const double f = (level - v[i - 1].second) / (v[i].second - v[i - 1].second);
            return v[i - 1].first + f * (v[i].first - v[i - 1].first);
        }
    }
    return std::nan ("");
}

// Timing is measured on the audio, as a listener (or a reviewer with a scope) would:
// the output with Peak Reduction 75 against the same input through Peak Reduction 0,
// each as an RMS envelope over two periods of the 1 kHz tone.
struct Segment { double dbfs, secs; };

static std::vector<float> render (float pr, const std::vector<Segment>& segs)
{
    Parameters p; p.peakReduction = pr;
    Run run (p); std::vector<float> out;
    for (auto& sg : segs)
        run.sine (1000, sg.dbfs, sg.secs, 4096, [&] (float, const float* o, int m) { out.insert (out.end(), o, o + m); });
    return out;
}

static Series heardGr (const std::vector<Segment>& segs)
{
    const auto a = render (0, segs), b = render (75, segs);
    const size_t n = std::min (a.size(), b.size());
    std::vector<double> ca (n + 1, 0.0), cb (n + 1, 0.0);
    for (size_t i = 0; i < n; ++i) { ca[i + 1] = ca[i] + double (a[i]) * a[i]; cb[i + 1] = cb[i] + double (b[i]) * b[i]; }
    // energy in [x0, x1) with fractional ends (exactly two periods, whatever the rate)
    auto energy = [] (const std::vector<double>& c, double x0, double x1) {
        auto at = [&c] (double x) { const size_t i = size_t (x); const double f = x - double (i); return c[i] + f * (c[i + 1] - c[i]); };
        return at (x1) - at (x0);
    };
    const double period = fs / 1000.0;   // one period of the 1 kHz tone, in samples
    std::vector<double> gr;
    for (size_t i = size_t (period) + 1; double (i) + period + 1 < double (n); ++i)
        gr.push_back (10 * std::log10 (energy (ca, double (i) - period, double (i) + period)
                                       / energy (cb, double (i) - period, double (i) + period)));
    // the cell moves in steps, once per half cycle: a centred half-period average removes them
    std::vector<double> cg (gr.size() + 1, 0.0);
    for (size_t i = 0; i < gr.size(); ++i) cg[i + 1] = cg[i] + gr[i];
    const double q = period / 4;
    const size_t first = size_t (period) + 1;
    Series g;
    for (size_t i = size_t (q) + 1; double (i) + q + 1 < double (gr.size()); ++i)
        g.push_back ({ double (i + first) / fs, energy (cg, double (i) - q + 0.5, double (i) + q + 0.5) / (2 * q) });
    return g;
}

static double attackMs()
{
    const Series g = heardGr ({ { -40, 1.0 }, { -10, 1.0 } });
    double fin = 0; Series after;
    for (auto& x : g) { if (x.first >= 1.0) after.push_back (x); if (x.first <= 1.995) fin = x.second; }
    return 1000 * (crossing (after, 0.63 * fin, true) - 1.0);
}

static double releaseHalfMs()
{
    const Series g = heardGr ({ { -40, 0.5 }, { -10, 0.3 }, { -40, 0.5 } });
    double peak = 0; Series after;
    for (auto& x : g) { if (x.first < 0.8) peak = x.second; else after.push_back (x); }
    return 1000 * (crossing (after, 0.5 * peak, false) - 0.8);
}

// steady state: output RMS (dBFS) over the last `tailSecs`, and the meter's gain reduction
template <typename Gen>
static double steadyOut (const Parameters& p, Gen&& gen, double secs, double tailSecs, float* grOut)
{
    OptoLeveler dsp; dsp.prepare (fs, 2); dsp.setParameters (p); dsp.reset();
    const int n = int (secs * fs), block = 4096; const long tailStart = long ((secs - tailSecs) * fs);
    std::vector<float> l (block), r (block); double sum = 0; long cnt = 0;
    for (int done = 0; done < n; done += block)
    {
        const int m = std::min (block, n - done);
        for (int i = 0; i < m; ++i) l[size_t (i)] = r[size_t (i)] = gen (done + i);
        float* d[2] { l.data(), r.data() };
        dsp.process (d, 2, m);
        for (int i = 0; i < m; ++i) if (done + i >= tailStart) { sum += double (l[size_t (i)]) * l[size_t (i)]; ++cnt; }
    }
    if (grOut) *grOut = dsp.getGainReductionDb();
    return 10 * std::log10 (sum / double (cnt));
}

static float sineGen (double dbfs, long i) { return db2lin (dbfs) * float (std::sqrt (2.0) * std::sin (twoPi * 1000.0 * double (i) / fs)); }

// voice-like: 150 Hz harmonic tone with a +-9 dB syllable envelope at 4 Hz
static float voiceGen (double dbfs, long i)
{
    const double t = double (i) / fs;
    double v = 0;
    for (int k = 1; k <= 12; ++k) v += std::sin (twoPi * 150.0 * k * (t + 0.0003 * k)) / k;
    const double env = std::pow (10.0, 9.0 * std::sin (twoPi * 4.0 * t) / 20.0);
    return float (db2lin (dbfs) * std::sqrt (2.0) * 0.71 * v / 1.6 * env);
}

static void precise (const std::string& dir)
{
    FILE* f = std::fopen ((dir + "/precise.csv").c_str(), "w");
    std::fprintf (f, "item,condition,expected,measured\n");
    // the DSP core alone (no oversampling filters): within 0.5 %. The 0.1 % check of
    // attack and release is made through the whole plug-in in tests/processor_test.cpp.
    std::fprintf (f, "core_attack_ms,PR 75 step -40 to -10 dBFS (core alone),10,%.6f\n", attackMs());
    std::fprintf (f, "core_release_half_ms,PR 75 after 0.3 s at -10 dBFS (core alone),60,%.6f\n", releaseHalfMs());
    {
        Parameters p; p.peakReduction = 100; p.limit = true; float gr = 0;
        steadyOut (p, [] (long i) { return sineGen (6.0, i); }, 4.0, 0.5, &gr);
        std::fprintf (f, "max_gr_db,PR 100 LIMIT +6 dBFS,40,%.6f\n", gr);
    }
    // Gain: output change against the knob's dB (0.8 dB per step), under ~15 dB of GR
    for (int sig = 0; sig < 2; ++sig)
    {
        auto gen = [sig] (long i) { return sig ? voiceGen (-18.0, i) : sineGen (-18.0, i); };
        Parameters p; p.peakReduction = 85; p.gain = 50;
        const double ref = steadyOut (p, gen, 6.0, 2.0, nullptr);
        for (float g : { 60.0f, 70.0f, 80.0f, 90.0f, 100.0f })
        {
            p.gain = g;
            std::fprintf (f, "gain_db,%s PR 85 GAIN 50 to %g,%g,%.6f\n", sig ? "voice" : "sine", double (g),
                          double (0.8f * (g - 50.0f)), steadyOut (p, gen, 6.0, 2.0, nullptr) - ref);
        }
    }
    // Gain reduction: the meter (cell) against the reduction measured at the output
    for (double in : { -18.0, -10.0 })
        for (float pr : { 60.0f, 70.0f, 85.0f })
        {
            Parameters p0; Parameters p; p.peakReduction = pr; float gr = 0;
            const double o0 = steadyOut (p0, [in] (long i) { return sineGen (in, i); }, 4.0, 0.5, nullptr);
            const double o  = steadyOut (p,  [in] (long i) { return sineGen (in, i); }, 4.0, 0.5, &gr);
            std::fprintf (f, "gr_meter_db,in %g dBFS PR %g,%.6f,%.6f\n", in, double (pr), o0 - o, double (gr));
        }
    std::fclose (f);
}

int main (int argc, char** argv)
{
    const std::string dir = argc > 1 ? argv[1] : ".";
    if (argc > 2 && std::string (argv[2]) == "--timing")   // quick check used while tuning
    {
        std::printf ("%.6f %.6f\n", attackMs(), releaseHalfMs());
        return 0;
    }
    staticCurves (dir);
    timing (dir);
    harmonics (dir);
    frequencyResponse (dir);
    precise (dir);
    std::puts ("measurements written");
}
