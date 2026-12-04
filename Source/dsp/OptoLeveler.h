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
    static constexpr float cellAttackMs    = 8.69046f;   // tuned: measured attack (63 %) = 10.0 ms
    static constexpr float darkConductance = 0.03f;   // assumed: residual conductance of a dark cell
    static constexpr float fastReleaseMs   = 40.2209f;   // tuned: measured first half of release = 60.0 ms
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
    inline float onePoleCoeff (float hz, float fs) { return 1.0f - std::exp (-2.0f * pi * hz / fs); }
    inline float timeCoeff (float seconds, float fs) { return 1.0f - std::exp (-1.0f / (seconds * fs)); }

    // Asymmetric tanh stage, unity small-signal gain. bias != 0 -> even harmonics.
    inline float tube (float x, float sat, float bias)
    {
        const float k  = 1.0f / sat;
        const float t0 = std::tanh (bias);
        return (std::tanh (k * x + bias) - t0) / (k * (1.0f - t0 * t0));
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
        fs = float (sampleRate);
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
        cOutHf      = onePoleCoeff (std::min (C::outXfmrHfHz, 0.45f * fs), fs);
        cDc         = onePoleCoeff (C::dcBlockHz, fs);
        cEmph       = onePoleCoeff (C::emphasisHz, fs);
        cSmooth     = timeCoeff (0.02f, fs);
        cLevel      = timeCoeff (C::levelTrackMs * 1e-3f, fs);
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
        const float toInternal = detail::dbToGain (Constants::dBFSToDBu);
        const float toFS = 1.0f / toInternal;

        const float tGain = detail::dbToGain (gainKnobToDb (params.gain));
        const float tSc   = peakReductionToScGain (params.peakReduction);
        const float tEmph = params.emphasis * 0.01f;
        const bool link   = params.stereoLink && nch > 1;

        for (int i = 0; i < numSamples; ++i)
        {
            smGain += (tGain - smGain) * cSmooth;
            smSc   += (tSc   - smSc)   * cSmooth;
            smEmph += (tEmph - smEmph) * cSmooth;

            // 1) per channel: input transformer, then side-chain drive from the
            //    previous output of tube 1 (feedback), then light per channel.
            float target[maxChannels] {};
            float xin[maxChannels] {};
            for (int c = 0; c < nch; ++c)
            {
                auto& s = ch[size_t (c)];
                xin[c] = inputTransformer (s, data[c][i] * toInternal);
                target[c] = conductanceTarget (s);
            }

            if (link)
            {
                const float t = std::max (target[0], target[1]);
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
                const float G = cell[size_t (c)].fast + cell[size_t (c)].slow;
                const float attenuated = xin[c] / (1.0f + G);          // LDR shunt divider
                // tube 1 adds its harmonics; its level loss is restored so the gain reduction
                // read by the meter (the cell) is the reduction heard at the output
                const float v1raw = detail::tube (attenuated, Constants::tube1Sat, Constants::tube1Bias);
                s.t1Mean += (v1raw - s.t1Mean) * cDc;
                s.t1LinMean += (attenuated - s.t1LinMean) * cDc;
                const float nl = v1raw - s.t1Mean, ln = attenuated - s.t1LinMean;
                s.t1PowNl += (nl * nl - s.t1PowNl) * cLevel;
                s.t1PowLin += (ln * ln - s.t1PowLin) * cLevel;
                const float v1 = s.t1PowNl > 1e-12f ? v1raw * std::sqrt (s.t1PowLin / s.t1PowNl) : v1raw;
                s.lastTube1 = v1;

                const float pre = v1 * smGain;
                s.biasEnv += (std::abs (pre) / Constants::tube2Sat - s.biasEnv) * cBiasEnv;
                const float bias = Constants::tube2Bias + Constants::tube2BiasShift * std::min (s.biasEnv, 1.0f);
                const float v2 = detail::tube (pre, Constants::tube2Sat, bias);

                float y = outputTransformer (s, v2);

                // the same linear filters without the non-linear parts: the level Gain asks for
                s.linHf += (pre - s.linHf) * cOutHf;
                s.linDc += (s.linHf - s.linDc) * cDc;
                const float lin = s.linHf - s.linDc;
                s.powLin += (lin * lin - s.powLin) * cLevel;
                s.powOut += (y * y - s.powOut) * cLevel;
                if (s.powOut > 1e-12f)
                    y *= std::sqrt (s.powLin / s.powOut);
                data[c][i] = y * toFS;
            }
        }

        float g = 0.0f;
        for (int c = 0; c < nch; ++c) g = std::max (g, cell[size_t (c)].fast + cell[size_t (c)].slow);
        lastGrDb = 20.0f * std::log10 (1.0f + g);
    }

    // Gain reduction shown by the meter (second photoresistor of the T4 cell).
    float getGainReductionDb() const { return lastGrDb; }

private:
    struct ChannelState
    {
        float inLow = 0, outLow = 0, outHf = 0, dc = 0;
        float lastTube1 = 0, emphLow = 0, biasEnv = 0;
        float linHf = 0, linDc = 0, powLin = 0, powOut = 0;
        float t1Mean = 0, t1LinMean = 0, t1PowNl = 0, t1PowLin = 0;
    };

    struct CellState { float fast = 0, slow = 0, memory = 0; };

    float inputTransformer (ChannelState& s, float x)
    {
        // Core saturation is driven by flux, which grows as frequency falls:
        // approximate it with the low band and saturate only that part.
        s.inLow += (x - s.inLow) * cInLow;
        const float sat = Constants::inXfmrSat * std::tanh (s.inLow / Constants::inXfmrSat);
        return x + (sat - s.inLow);
    }

    float outputTransformer (ChannelState& s, float x)
    {
        s.outLow += (x - s.outLow) * cOutLow;
        const float sat = Constants::outXfmrSat * std::tanh (s.outLow / Constants::outXfmrSat);
        float y = x + (sat - s.outLow);
        s.outHf += (y - s.outHf) * cOutHf;              // smooth top end
        s.dc += (s.outHf - s.dc) * cDc;                  // coupling capacitor
        return s.outHf - s.dc;
    }

    float conductanceTarget (ChannelState& s)
    {
        if (smSc <= 0.0f) return 0.0f;
        float sc = s.lastTube1;                          // feedback point

        s.emphLow += (sc - s.emphLow) * cEmph;           // R37: thin out the lows
        sc -= 0.85f * smEmph * s.emphLow;

        // side-chain amplifier (gain = Peak Reduction) with finite swing
        float v = smSc * sc;
        v = Constants::scAmpLimit * std::tanh (v / Constants::scAmpLimit);

        // EL panel brightness -> photoresistor conductance (normalised to the series R)
        const float drive = std::abs (v) - Constants::elThreshold;
        if (drive <= 0.0f) return 0.0f;
        const float e = params.limit ? Constants::limitExponent : Constants::lightExponent;
        return std::exp (std::min (e * std::log (drive), logMaxConductance));
    }

    void updateCell (CellState& c, float target)
    {
        using C = Constants;
        const float fastT = C::fastShare * target;
        const float slowT = (1.0f - C::fastShare) * target;

        // A photoresistor's conductance rises multiplicatively (it cannot jump to
        // a far-away value just because the panel is very bright), so attack
        // runs in the log domain; recovery is an ordinary exponential decay.
        if (fastT > c.fast)
            c.fast = std::max (c.fast, C::darkConductance) * std::pow (fastT / std::max (c.fast, C::darkConductance), cAttack);
        else
            c.fast += (fastT - c.fast) * cFastRel;

        // programme dependence: the longer the cell has been lit, the slower
        // the second half of the release.
        const float lit = std::min (1.0f, target / 10.0f);   // ~20 dB GR counts as fully lit
        c.memory += (lit - c.memory) * (lit > c.memory ? cMemUp : cMemDown);

        if (slowT > c.slow)
            c.slow = std::max (c.slow, C::darkConductance) * std::pow (slowT / std::max (c.slow, C::darkConductance), cSlowCharge);
        else
        {
            const float tau = C::slowReleaseMinS + (C::slowReleaseMaxS - C::slowReleaseMinS) * c.memory;
            c.slow += (slowT - c.slow) * (1.0f / (tau * fs));
        }
    }

    Parameters params;
    float fs = 48000.0f;
    int channels = 2;

    float cAttack = 0, cFastRel = 0, cSlowCharge = 0, cMemUp = 0, cMemDown = 0, cBiasEnv = 0;
    float cInLow = 0, cOutLow = 0, cOutHf = 0, cDc = 0, cEmph = 0, cSmooth = 0, cLevel = 0;
    // conductance G with 20*log10(1 + G) == maxGrDb
    const float logMaxConductance = std::log (std::pow (10.0f, Constants::maxGrDb / 20.0f) - 1.0f);
    float smGain = 1, smSc = 0, smEmph = 0;
    float lastGrDb = 0;

    std::array<ChannelState, maxChannels> ch {};
    std::array<CellState, maxChannels> cell {};
};

} // namespace opto
