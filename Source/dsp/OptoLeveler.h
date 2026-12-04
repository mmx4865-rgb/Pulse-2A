// OptoLeveler.h
// Circuit-order model of a vintage tube/opto leveling amplifier
// (T4-style electro-optical attenuator, feedback side-chain, tube gain stages,
// input/output transformers). Header-only and free of JUCE so that the plugin
// and the offline measurement tests run exactly the same code.
//
// Signal flow (one channel):
//
//   in -> InputTransformer -> T4 attenuator -> Tube1 (12AX7) --+--> Gain -> Tube2 (12BH7/6P1)
//                                   ^                         |          -> OutputTransformer -> out
//                                   |                         |
//                LDR <- EL panel <- side-chain amp <- PeakReduction <- Emphasis
//
// The side-chain is taken after the attenuator and the first tube stage, but
// before the Gain control: a feedback compressor whose amount of gain
// reduction does not change when Gain is moved.
//
// Internal level unit: 1.0 == 0 dBu (0.775 V). Plugin samples are converted
// with the calibration +4 dBu == -18 dBFS (0 dBFS == +22 dBu).
//
// Every constant that was chosen rather than taken from a published source is
// listed in Constants and marked "assumed". See docs/MODEL.md.

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace opto
{

struct Constants
{
    // ---- calibration -------------------------------------------------------
    static constexpr float dBFSToDBu = 22.0f;                 // 0 dBFS == +22 dBu

    // ---- T4 cell (published: ~10 ms attack, ~50 % release fast, rest 1-15 s,
    //      programme dependent; ratio ~3-4:1 soft knee / ~inf:1 limit) --------
    static constexpr float attackMs        = 10.0f;   // published (approx.): measured result, see cellAttackMs
    static constexpr float cellAttackMs    = 8.59214f;   // tuned: attack heard through the plug-in (63 % of final GR) = 10.0 ms
    static constexpr float darkConductance = 0.03f;   // assumed: residual conductance of a dark cell
    static constexpr float fastReleaseMs   = 39.08695f;   // tuned: first half of release heard through the plug-in = 60.0 ms
    static constexpr float slowReleaseMinS = 1.0f;    // published (range)
    static constexpr float slowReleaseMaxS = 15.0f;   // published (range)
    static constexpr float fastShare       = 0.5f;    // "first half fast": published (approx.)
    static constexpr float slowChargeMs    = 250.0f;  // assumed: slow part needs sustained light
    static constexpr float memoryUpS       = 4.0f;    // assumed: how fast the cell "remembers"
    static constexpr float memoryDownS     = 25.0f;   // assumed: how fast it forgets

    // EL panel + photoresistor law: conductance ~ (|v| - v0)^exponent.
    // In a feedback loop the steady-state ratio is 1 + exponent, so the
    // exponent is tuned for a soft ~3.5:1 in COMPRESS (tests/run_tests.py).
    static constexpr float lightExponent   = 2.67816f;   // tuned: measured COMPRESS ratio = 3.00:1
    static constexpr float elThreshold     = 0.02f;   // assumed: EL panel turn-on
    static constexpr float scAmpLimit      = 60.0f;   // assumed: side-chain amp swing
    // Brightest panel / lowest LDR resistance: caps gain reduction near the published 40 dB maximum
    // (SOS 2016). The cell flickers dark at each zero crossing, so the cap sits slightly above 40.
    static constexpr float maxGrDb         = 40.1334f; // tuned: measured max GR (PR 100, LIMIT, +6 dBFS) = 40.0 dB
    // LIMIT: a steeper EL/side-chain response inside the same feedback loop
    // (ratio = 1 + exponent), so the curve flattens without folding over.
    // (An input feed-forward path was tried and removed: it folds the curve
    // over at high Peak Reduction.)
    static constexpr float limitExponent   = 199.0f;  // tuned: output rises < 0.1 dB per 10 dB of input ("inf:1")

    // ---- tubes (assumed: low-level 2nd-harmonic-dominant colour) ------------
    static constexpr float tube1Sat   = 30.0f;  // 12AX7 stage swing, internal units
    static constexpr float tube1Bias  = 0.03f;  // asymmetry -> 2nd harmonic
    static constexpr float tube2Sat   = 34.0f;  // output stage swing (~ +30 dBu clip region): level keeps rising when Gain is pushed
    static constexpr float tube2Bias  = 0.06f;
    static constexpr float tube2BiasShift = 0.28f; // bias moves with drive -> more 2nd when pushed
    static constexpr float biasEnvMs  = 40.0f;

    // ---- transformers (published: "thickening", deeper/lower when driven;
    //      smooth highs). Values assumed. ------------------------------------
    static constexpr float inXfmrLowHz   = 120.0f;
    static constexpr float inXfmrSat     = 18.0f;
    static constexpr float outXfmrLowHz  = 150.0f;
    static constexpr float outXfmrSat    = 6.0f;
    static constexpr float outXfmrHfHz   = 32000.0f; // gentle top roll-off ("smooth highs")
    static constexpr float dcBlockHz     = 6.0f;
    // Output-stage level tracking: the output tube and transformer add their harmonics,
    // but the level they would swallow when driven is restored, so the output follows the
    // Gain knob in dB (product decision: Gain must make up for the compression it follows).
    static constexpr float levelTrackMs  = 150.0f;
    static constexpr float meterAverageMs = 50.0f;   // meter: power average of the heard reduction

    // ---- R37 side-chain emphasis ------------------------------------------
    static constexpr float emphasisHz    = 1000.0f;  // assumed corner
};

struct Parameters
{
    float peakReduction = 0.0f;   // 0..100 (front-panel knob)
    float gain          = 50.0f;  // 0..100 (front-panel knob), 50 ~ unity
    bool  limit         = false;  // COMPRESS / LIMIT switch
    float emphasis      = 0.0f;   // 0..100 (rear R37 trim): less low end in side-chain
    bool  stereoLink    = true;
};

// ---------------------------------------------------------------------------
namespace detail
{
    inline constexpr float pi = 3.14159265358979f;   // M_PI is not standard (MSVC)
    // Coefficients and filter/averaging states are double: at 4x a high host rate
    // (up to 768 kHz) the slowest coefficients are ~1e-7, below float resolution.
    inline double onePoleCoeff (double hz, double fs) { return 1.0 - std::exp (-2.0 * double (pi) * hz / fs); }
    inline double timeCoeff (double seconds, double fs) { return 1.0 - std::exp (-1.0 / (seconds * fs)); }

    // Asymmetric tanh stage, unity small-signal gain. bias != 0 -> even harmonics.
    inline double tube (double x, double sat, double bias)
    {
        const double k  = 1.0 / sat;
        const double t0 = std::tanh (bias);
        return (std::tanh (k * x + bias) - t0) / (k * (1.0 - t0 * t0));
    }

    inline float dbToGain (float db) { return std::pow (10.0f, db / 20.0f); }
}

// Gain mapping of the two front-panel knobs (shared with UI/tests).
inline float gainKnobToDb (float knob)          { return -40.0f + 0.8f * knob; }    // 0..100 -> -40..+40 dB (original: ~40 dB of gain)
inline float peakReductionToScGain (float knob)
{
    if (knob <= 0.0f) return 0.0f;
    return detail::dbToGain (-46.0f + 0.7f * knob);                                   // 0..100 -> -46..+24 dB
}

class OptoLeveler
{
public:
    static constexpr int maxChannels = 2;

    void prepare (double sampleRate, int numChannels)
    {
        fs = sampleRate;
        channels = std::clamp (numChannels, 1, maxChannels);

        using namespace detail;
        using C = Constants;
        cAttack     = timeCoeff (C::cellAttackMs * 1e-3f, fs);
        cFastRel    = timeCoeff (C::fastReleaseMs * 1e-3f, fs);
        cSlowCharge = timeCoeff (C::slowChargeMs * 1e-3f, fs);
        cMemUp      = timeCoeff (C::memoryUpS, fs);
        cMemDown    = timeCoeff (C::memoryDownS, fs);
        cBiasEnv    = timeCoeff (C::biasEnvMs * 1e-3f, fs);
        cInLow      = onePoleCoeff (C::inXfmrLowHz, fs);
        cOutLow     = onePoleCoeff (C::outXfmrLowHz, fs);
        cOutHf      = onePoleCoeff (std::min (double (C::outXfmrHfHz), 0.45 * fs), fs);
        cDc         = onePoleCoeff (C::dcBlockHz, fs);
        cEmph       = onePoleCoeff (C::emphasisHz, fs);
        cSmooth     = timeCoeff (0.02f, fs);
        cLevel      = timeCoeff (C::levelTrackMs * 1e-3f, fs);
        cMeter      = timeCoeff (C::meterAverageMs * 1e-3f, fs);
        reset();
    }

    void reset()
    {
        for (auto& c : ch) c = ChannelState{};
        for (auto& c : cell) c = CellState{};
        smGain = detail::dbToGain (gainKnobToDb (params.gain));
        smSc   = peakReductionToScGain (params.peakReduction);
        smEmph = params.emphasis * 0.01f;
    }

    void setParameters (const Parameters& p) { params = p; }

    // In-place processing of float samples in dBFS scale.
    void process (float* const* data, int numChannels, int numSamples)
    {
        const int nch = std::min (numChannels, channels);
        const double toInternal = detail::dbToGain (Constants::dBFSToDBu);
        const double toFS = 1.0f / toInternal;

        const double tGain = detail::dbToGain (gainKnobToDb (params.gain));
        const double tSc   = peakReductionToScGain (params.peakReduction);
        const double tEmph = params.emphasis * 0.01f;
        const bool link   = params.stereoLink && nch > 1;

        for (int i = 0; i < numSamples; ++i)
        {
            smGain += (tGain - smGain) * cSmooth;
            smSc   += (tSc   - smSc)   * cSmooth;
            smEmph += (tEmph - smEmph) * cSmooth;

            // 1) per channel: input transformer, then side-chain drive from the
            //    previous output of tube 1 (feedback), then light per channel.
            double target[maxChannels] {};
            double xin[maxChannels] {};
            for (int c = 0; c < nch; ++c)
            {
                auto& s = ch[size_t (c)];
                xin[c] = inputTransformer (s, double (data[c][i]) * toInternal);
                target[c] = conductanceTarget (s);
            }

            if (link)
            {
                const double t = std::max (target[0], target[1]);
                target[0] = target[1] = t;
                updateCell (cell[0], t);
                cell[1] = cell[0];
            }
            else
            {
                for (int c = 0; c < nch; ++c) updateCell (cell[size_t (c)], target[c]);
            }

            // 2) audio path
            for (int c = 0; c < nch; ++c)
            {
                auto& s = ch[size_t (c)];
                const double G = cell[size_t (c)].fast + cell[size_t (c)].slow;
                const double attenuated = xin[c] / (1.0f + G);          // LDR shunt divider
                // meter: the reduction as heard (input-power weighted), not a snapshot of the
                // cell, whose conductance ripples within each cycle
                s.meterIn  += (xin[c] * xin[c] - s.meterIn) * cMeter;
                s.meterOut += (attenuated * attenuated - s.meterOut) * cMeter;
                // tube 1 adds its harmonics; its level loss is restored so the gain reduction
                // read by the meter (the cell) is the reduction heard at the output
                const double v1raw = detail::tube (attenuated, Constants::tube1Sat, Constants::tube1Bias);
                s.t1Mean += (v1raw - s.t1Mean) * cDc;
                s.t1LinMean += (attenuated - s.t1LinMean) * cDc;
                const double nl = v1raw - s.t1Mean, ln = attenuated - s.t1LinMean;
                s.t1PowNl += (nl * nl - s.t1PowNl) * cLevel;
                s.t1PowLin += (ln * ln - s.t1PowLin) * cLevel;
                const double v1 = s.t1PowNl > 1e-12f ? v1raw * std::sqrt (s.t1PowLin / s.t1PowNl) : v1raw;
                s.lastTube1 = v1;

                const double pre = v1 * smGain;
                s.biasEnv += (std::abs (pre) / Constants::tube2Sat - s.biasEnv) * cBiasEnv;
                const double bias = Constants::tube2Bias + Constants::tube2BiasShift * std::min (s.biasEnv, 1.0);
                const double v2 = detail::tube (pre, Constants::tube2Sat, bias);

                double y = outputTransformer (s, v2);

                // the same linear filters without the non-linear parts: the level Gain asks for
                s.linHf += (pre - s.linHf) * cOutHf;
                s.linDc += (s.linHf - s.linDc) * cDc;
                const double lin = s.linHf - s.linDc;
                s.powLin += (lin * lin - s.powLin) * cLevel;
                s.powOut += (y * y - s.powOut) * cLevel;
                if (s.powOut > 1e-12f)
                    y *= std::sqrt (s.powLin / s.powOut);
                data[c][i] = float (y * toFS);
            }
        }

        double g = 0.0, heard = 0.0;
        for (int c = 0; c < nch; ++c)
        {
            const double gc = cell[size_t (c)].fast + cell[size_t (c)].slow;
            g = std::max (g, gc);
            const auto& s = ch[size_t (c)];
            heard = std::max (heard, s.meterIn > 1e-10f && s.meterOut > 0.0f
                                        ? 10.0f * std::log10 (s.meterIn / s.meterOut)
                                        : 20.0f * std::log10 (1.0f + gc));
        }
        lastCellGrDb = float (20.0 * std::log10 (1.0 + g));
        lastGrDb = float (heard);
    }

    // Gain reduction shown by the meter: what the cell takes off the signal, averaged
    // over ~50 ms and weighted by the signal's power, i.e. the reduction that is heard.
    float getGainReductionDb() const { return lastGrDb; }
    // The cell's instantaneous gain reduction (for timing plots).
    float getCellGainReductionDb() const { return lastCellGrDb; }

private:
    struct ChannelState
    {
        double inLow = 0, outLow = 0, outHf = 0, dc = 0;
        double lastTube1 = 0, emphLow = 0, biasEnv = 0;
        double linHf = 0, linDc = 0, powLin = 0, powOut = 0;
        double t1Mean = 0, t1LinMean = 0, t1PowNl = 0, t1PowLin = 0;
        double meterIn = 0, meterOut = 0;
    };

    struct CellState { double fast = 0, slow = 0, memory = 0; };

    double inputTransformer (ChannelState& s, double x)
    {
        // Core saturation is driven by flux, which grows as frequency falls:
        // approximate it with the low band and saturate only that part.
        s.inLow += (x - s.inLow) * cInLow;
        const double sat = Constants::inXfmrSat * std::tanh (s.inLow / Constants::inXfmrSat);
        return x + (sat - s.inLow);
    }

    double outputTransformer (ChannelState& s, double x)
    {
        s.outLow += (x - s.outLow) * cOutLow;
        const double sat = Constants::outXfmrSat * std::tanh (s.outLow / Constants::outXfmrSat);
        double y = x + (sat - s.outLow);
        s.outHf += (y - s.outHf) * cOutHf;              // smooth top end
        s.dc += (s.outHf - s.dc) * cDc;                  // coupling capacitor
        return s.outHf - s.dc;
    }

    double conductanceTarget (ChannelState& s)
    {
        if (smSc <= 0.0f) return 0.0f;
        double sc = s.lastTube1;                          // feedback point

        s.emphLow += (sc - s.emphLow) * cEmph;           // R37: thin out the lows
        sc -= 0.85f * smEmph * s.emphLow;

        // side-chain amplifier (gain = Peak Reduction) with finite swing
        double v = smSc * sc;
        v = Constants::scAmpLimit * std::tanh (v / Constants::scAmpLimit);

        // EL panel brightness -> photoresistor conductance (normalised to the series R)
        const double drive = std::abs (v) - Constants::elThreshold;
        if (drive <= 0.0f) return 0.0f;
        const double e = params.limit ? Constants::limitExponent : Constants::lightExponent;
        return std::exp (std::min (e * std::log (drive), logMaxConductance));
    }

    void updateCell (CellState& c, double target)
    {
        using C = Constants;
        const double dark = C::darkConductance;
        const double fastT = C::fastShare * target;
        const double slowT = (1.0 - C::fastShare) * target;

        // A photoresistor's conductance rises multiplicatively (it cannot jump to
        // a far-away value just because the panel is very bright), so attack
        // runs in the log domain; recovery is an ordinary exponential decay.
        if (fastT > c.fast)
            c.fast = std::max (c.fast, dark) * std::pow (fastT / std::max (c.fast, dark), cAttack);
        else
            c.fast += (fastT - c.fast) * cFastRel;

        // programme dependence: the longer the cell has been lit, the slower
        // the second half of the release.
        const double lit = std::min (1.0, target / 10.0);   // ~20 dB GR counts as fully lit
        c.memory += (lit - c.memory) * (lit > c.memory ? cMemUp : cMemDown);

        if (slowT > c.slow)
            c.slow = std::max (c.slow, dark) * std::pow (slowT / std::max (c.slow, dark), cSlowCharge);
        else
        {
            const double tau = C::slowReleaseMinS + (C::slowReleaseMaxS - C::slowReleaseMinS) * c.memory;
            c.slow += (slowT - c.slow) * (1.0 / (tau * fs));
        }
    }

    Parameters params;
    double fs = 48000.0;
    int channels = 2;

    double cAttack = 0, cFastRel = 0, cSlowCharge = 0, cMemUp = 0, cMemDown = 0, cBiasEnv = 0;
    double cInLow = 0, cOutLow = 0, cOutHf = 0, cDc = 0, cEmph = 0, cSmooth = 0, cLevel = 0, cMeter = 0;
    // conductance G with 20*log10(1 + G) == maxGrDb
    const double logMaxConductance = std::log (std::pow (10.0, double (Constants::maxGrDb) / 20.0) - 1.0);
    double smGain = 1, smSc = 0, smEmph = 0;
    float lastGrDb = 0, lastCellGrDb = 0;

    std::array<ChannelState, maxChannels> ch {};
    std::array<CellState, maxChannels> cell {};
};

} // namespace opto
