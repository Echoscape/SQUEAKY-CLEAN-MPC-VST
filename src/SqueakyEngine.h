// SqueakyEngine.h - 8-band look-ahead gate (ECHOSCAPE Squeaky Clean). No SDK dependency.
//
// Band split: band k = LP_k(x) - LP_(k-1)(x), with LR4 low passes at 7 crossovers.
// The bands telescope back to exactly x, so with every gate open the output is the
// (delayed) input, bit for bit apart from rounding. Detection runs on the undelayed input;
// the audio is delayed by the look-ahead, so gates open just before a hit arrives.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>
#include "Effects.h"

namespace sq
{
constexpr int kBands = 8;
constexpr int kXovers = kBands - 1;
inline const double* crossovers()
{
    static const double f[kXovers] = { 90, 180, 360, 720, 1400, 2800, 5600 };
    return f;
}

enum Mode { ModeManual = 0, ModeNoiseGate, ModeTransients, ModeBleach };

struct Settings
{
    int mode = ModeNoiseGate;
    float thresholdDb = -40.0f;              // manual threshold (all bands)
    float rangeDb = -40.0f;                  // how far a closed gate turns a band down
    float releaseMs = 80.0f, holdMs = 20.0f;
    bool invert = false;                     // output what's removed instead
    float keep = 0.0f;                       // 0..1 of the removed part mixed back in
    std::array<float, kBands> bandOffsetDb {};
    std::array<bool, kBands> solo {};
};

// LR4 low pass = two cascaded Butterworth SVF low passes
struct LR4
{
    sp::dsp::Svf a, b;
    void set (double fc, double sr) { a.set (fc, 0.70710678, sr); b.set (fc, 0.70710678, sr); }
    void reset() { a.reset(); b.reset(); }
    double tick (double x)
    {
        double lp, bp, hp;
        a.tick (x, lp, bp, hp);
        const double y = lp;
        b.tick (y, lp, bp, hp);
        return lp;
    }
};

struct Splitter
{
    std::array<LR4, kXovers> lp;
    void prepare (double sr) { for (int i = 0; i < kXovers; ++i) lp[(size_t) i].set (crossovers()[i], sr); }
    void reset() { for (auto& f : lp) f.reset(); }
    void split (double x, std::array<float, kBands>& out)
    {
        double prev = 0.0;
        for (int i = 0; i < kXovers; ++i)
        {
            const double l = lp[(size_t) i].tick (x);
            out[(size_t) i] = (float) (l - prev);
            prev = l;
        }
        out[kBands - 1] = (float) (x - prev);
    }
};

class Engine
{
public:
    int latency() const { return look; }

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        look = (int) std::lround (0.005 * sr);          // 5 ms look-ahead
        det.prepare (sr); audL.prepare (sr); audR.prepare (sr);
        dl.assign ((size_t) look, 0.0f); dr.assign ((size_t) look, 0.0f);
        envRel = (float) std::exp (-1.0 / (0.020 * sr));
        avgCoef = (float) (1.0 - std::exp (-1.0 / (0.060 * sr)));
        atkCoef = (float) (1.0 - std::exp (-1.0 / (0.0005 * sr)));
        reset();
    }

    void reset()
    {
        det.reset(); audL.reset(); audR.reset();
        std::fill (dl.begin(), dl.end(), 0.0f); std::fill (dr.begin(), dr.end(), 0.0f);
        w = 0;
        env.fill (0); avg.fill (0); gain.fill (1); holdLeft.fill (0); open.fill (true);
        floorDb.fill (-60.0f);
        counter = 0;
    }

    // per-band gain reduction in dB, for a meter or display
    float bandGainDb (int b) const { return 20.0f * std::log10 (std::max (1e-5f, gain[(size_t) b])); }

    void process (const float* inL, const float* inR, float* outL, float* outR, int n, const Settings& s)
    {
        const bool hard = s.mode == ModeBleach, transients = s.mode == ModeTransients;
        const float rangeGain = std::pow (10.0f, (hard ? -90.0f : s.rangeDb) / 20.0f);
        const float relMs = transients ? 15.0f : hard ? 30.0f : s.releaseMs;
        const float relCoef = (float) (1.0 - std::exp (-1.0 / (std::max (1.0f, relMs) * 0.001 * sr)));
        const int holdSamples = (int) ((s.holdMs * 0.001 + 0.005) * sr);  // + look-ahead so tails aren't cut early
        // Auto modes: the gate opens when the band's PEAK level clears floor + margin + crest
        // (noise peaks run ~9 dB above its average) and closes when its AVERAGE level falls back
        // under floor + margin. Two detectors = fast opening without chattering on noise.
        const float margin = s.mode == ModeNoiseGate ? 6.0f : transients ? 14.0f : 9.0f;
        const float crest = 9.0f;
        const float floorRise = (float) (3.0 * kCheck / sr);                // noise floor estimate rises 3 dB/s
        bool anySolo = false;
        for (bool b : s.solo) anySolo |= b;

        std::array<float, kBands> bd {}, bl {}, br {};
        for (int i = 0; i < n; ++i)
        {
            const float xl = inL[i], xr = inR[i];

            // detection on the undelayed mono signal
            det.split (0.5 * (xl + xr), bd);
            for (int b = 0; b < kBands; ++b)
            {
                const float a = std::fabs (bd[(size_t) b]);
                env[(size_t) b] = a > env[(size_t) b] ? a : env[(size_t) b] * envRel;
                avg[(size_t) b] += (a - avg[(size_t) b]) * avgCoef;
            }

            if (++counter >= kCheck)
            {
                counter = 0;
                for (int b = 0; b < kBands; ++b)
                {
                    const float edb = 20.0f * std::log10 (env[(size_t) b] + 1e-9f);
                    const float adb = 20.0f * std::log10 (avg[(size_t) b] + 1e-9f);
                    float& fl = floorDb[(size_t) b];
                    if (adb < fl) fl += (adb - fl) * 0.3f; else fl += floorRise;
                    const float off = s.bandOffsetDb[(size_t) b];
                    bool opening, closing;
                    if (s.mode == ModeManual)
                    {
                        const float thr = s.thresholdDb + off;
                        opening = edb > thr;
                        closing = edb < thr - 3.0f;
                    }
                    else
                    {
                        opening = edb > fl + margin + crest + off;
                        closing = adb < fl + margin + off;
                    }
                    if (opening) { open[(size_t) b] = true; holdLeft[(size_t) b] = holdSamples; }
                    else if (closing)
                    {
                        holdLeft[(size_t) b] -= kCheck;
                        if (holdLeft[(size_t) b] <= 0) open[(size_t) b] = false;
                    }
                }
            }

            // delayed audio, split the same way
            const float dlx = dl[(size_t) w], drx = dr[(size_t) w];
            dl[(size_t) w] = xl; dr[(size_t) w] = xr;
            if (++w >= look) w = 0;
            audL.split (dlx, bl);
            audR.split (drx, br);

            float gl = 0, gr = 0, sl = 0, srr = 0;
            for (int b = 0; b < kBands; ++b)
            {
                float& g = gain[(size_t) b];
                const float target = open[(size_t) b] ? 1.0f : rangeGain;
                g += (target - g) * (target > g ? atkCoef : relCoef);
                const float yl = bl[(size_t) b] * g, yr = br[(size_t) b] * g;
                gl += yl; gr += yr;
                if (s.solo[(size_t) b]) { sl += yl; srr += yr; }
            }
            if (anySolo) { gl = sl; gr = srr; }

            const float remL = dlx - gl, remR = drx - gr;
            if (s.invert) { outL[i] = remL; outR[i] = remR; }
            else { outL[i] = gl + remL * s.keep; outR[i] = gr + remR * s.keep; }
        }
    }

private:
    static constexpr int kCheck = 16;
    double sr = 44100;
    int look = 220, w = 0, counter = 0;
    Splitter det, audL, audR;
    std::vector<float> dl, dr;
    std::array<float, kBands> env {}, avg {}, gain {}, floorDb {};
    std::array<int, kBands> holdLeft {};
    std::array<bool, kBands> open {};
    float envRel = 0.999f, atkCoef = 0.05f, avgCoef = 0.001f;
};
} // namespace sq
