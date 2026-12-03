// Offline measurements of the OptoLeveler DSP core.
// Writes CSV files that tests/run_tests.py checks against the published
// behaviour of the vintage unit and plots.
//
// Runs at 176.4 kHz, the rate the plugin uses internally (4x oversampling at 44.1 kHz).

#include "../Source/dsp/OptoLeveler.h"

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
            onBlock (dsp.getGainReductionDb(), l.data(), m);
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

int main (int argc, char** argv)
{
    const std::string dir = argc > 1 ? argv[1] : ".";
    staticCurves (dir);
    timing (dir);
    harmonics (dir);
    frequencyResponse (dir);
    std::puts ("measurements written");
}
