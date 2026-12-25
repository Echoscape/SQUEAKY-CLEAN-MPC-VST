// EchoDSP.h - shared building blocks for the ECHOSCAPE MPC effects.
// Allocation happens only in prepare(); everything else is realtime-safe.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>
#include "Effects.h"

namespace echo
{
using namespace sp::dsp;
constexpr double kTwoPi = 6.283185307179586;

// ------------------------------------------------------------------ tempo-synced rates

inline const std::vector<std::string>& rateNames()
{
    static const std::vector<std::string> n { "4 Bars", "2 Bars", "1 Bar", "1/2", "1/4", "1/8", "1/16",
                                              "1/2T", "1/4T", "1/8T", "1/16T", "1/4D", "1/8D", "Bar/5", "Bar/7" };
    return n;
}

inline double rateBeats (int idx)
{
    static const double b[] = { 16, 8, 4, 2, 1, 0.5, 0.25, 4.0 / 3, 2.0 / 3, 1.0 / 3, 1.0 / 6, 1.5, 0.75, 0.8, 4.0 / 7 };
    return b[std::clamp (idx, 0, 14)];
}

inline const std::vector<std::string>& lfoShapeNames()
{
    static const std::vector<std::string> n { "Sine", "Triangle", "Saw Up", "Saw Down", "Square", "S&H", "Smooth Rnd", "Steps" };
    return n;
}

inline float hash01 (int64_t i)
{
    uint32_t x = (uint32_t) (i * 2654435761u) ^ 0x9E3779B9u;
    x ^= x >> 15; x *= 0x2C1B3C6Du; x ^= x >> 12; x *= 0x297A2D39u; x ^= x >> 15;
    return (float) (x & 0xFFFFFF) / 16777215.0f;
}

// Bipolar LFO value (-1..1) at a song position, so it locks to the MPC's bar grid.
inline float lfoAt (double ppq, double beats, int shape, double offset = 0.0)
{
    const double c = ppq / std::max (1e-6, beats) + offset;
    const double fl = std::floor (c);
    const float f = (float) (c - fl);
    const int64_t idx = (int64_t) fl;
    switch (shape)
    {
        case 1:  return f < 0.5f ? f * 4.0f - 1.0f : 3.0f - f * 4.0f;
        case 2:  return f * 2.0f - 1.0f;
        case 3:  return 1.0f - f * 2.0f;
        case 4:  return f < 0.5f ? 1.0f : -1.0f;
        case 5:  return hash01 (idx) * 2.0f - 1.0f;
        case 6:  { const float s = f * f * (3.0f - 2.0f * f); return lerpf (hash01 (idx), hash01 (idx + 1), s) * 2.0f - 1.0f; }
        case 7:  return std::floor (f * 4.0f) / 1.5f - 1.0f;
        default: return fastSin01 (f);
    }
}

// ------------------------------------------------------------------ notes & scales

inline const std::vector<std::string>& noteNames()
{
    static const std::vector<std::string> n { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return n;
}

struct ScaleDef { const char* name; std::vector<int> steps; };

inline const std::vector<ScaleDef>& scales()
{
    static const std::vector<ScaleDef> s {
        { "Chromatic", { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 } },
        { "Major", { 0, 2, 4, 5, 7, 9, 11 } },          { "Minor", { 0, 2, 3, 5, 7, 8, 10 } },
        { "Dorian", { 0, 2, 3, 5, 7, 9, 10 } },         { "Phrygian", { 0, 1, 3, 5, 7, 8, 10 } },
        { "Lydian", { 0, 2, 4, 6, 7, 9, 11 } },         { "Mixolydian", { 0, 2, 4, 5, 7, 9, 10 } },
        { "Locrian", { 0, 1, 3, 5, 6, 8, 10 } },        { "Harm Minor", { 0, 2, 3, 5, 7, 8, 11 } },
        { "Mel Minor", { 0, 2, 3, 5, 7, 9, 11 } },      { "Maj Pent", { 0, 2, 4, 7, 9 } },
        { "Min Pent", { 0, 3, 5, 7, 10 } },             { "Blues", { 0, 3, 5, 6, 7, 10 } },
        { "Whole Tone", { 0, 2, 4, 6, 8, 10 } },        { "Hirajoshi", { 0, 2, 3, 7, 8 } },
        { "In Sen", { 0, 1, 5, 7, 10 } },               { "Dbl Harmonic", { 0, 1, 4, 5, 7, 8, 11 } },
        { "Hung Minor", { 0, 2, 3, 6, 7, 8, 11 } },     { "Fifths", { 0, 7 } },
        { "Octaves", { 0 } },
    };
    return s;
}

inline std::vector<std::string> scaleNames()
{
    std::vector<std::string> n;
    for (auto& s : scales()) n.push_back (s.name);
    return n;
}

// semitone offset of a scale degree (negative degrees go down octaves)
inline int degreeToSemis (int scale, int degree)
{
    const auto& st = scales()[(size_t) std::clamp (scale, 0, (int) scales().size() - 1)].steps;
    const int n = (int) st.size();
    const int oct = (degree >= 0) ? degree / n : -((-degree + n - 1) / n);
    return oct * 12 + st[(size_t) (degree - oct * n)];
}

inline double midiToHz (double m) { return 440.0 * std::pow (2.0, (m - 69.0) / 12.0); }

// ------------------------------------------------------------------ waveshapers

inline const std::vector<std::string>& shapeNames()
{
    static const std::vector<std::string> n { "Soft", "Hard", "Tube", "Fold", "Sine Fold", "Rectify", "Half Rect", "Asym",
                                              "Cheby 2", "Cheby 3", "Cheby 5", "Bits 4", "Bits 2", "Saturate", "Spike", "Crunch" };
    return n;
}

inline float waveshape (int i, float x)
{
    switch (i)
    {
        case 1:  return std::clamp (x, -1.0f, 1.0f);
        case 2:  return x > 0 ? fastTanh (x) : fastTanh (x * 0.6f) * 1.2f;
        case 3:  { float y = x - 1.0f; y = y - 4.0f * std::floor (y * 0.25f); return std::fabs (y - 2.0f) - 1.0f; }
        case 4:  return fastSin01 (x * 0.25);
        case 5:  return 2.0f * std::fabs (fastTanh (x)) - 1.0f;
        case 6:  return 2.0f * std::max (0.0f, fastTanh (x)) - 1.0f;
        case 7:  return fastTanh (x + 0.3f) - 0.2913f;
        case 8:  { const float t = fastTanh (x); return 2.0f * t * t - 1.0f; }
        case 9:  { const float t = fastTanh (x); return t * (4.0f * t * t - 3.0f); }
        case 10: { const float t = fastTanh (x), t2 = t * t; return t * (16.0f * t2 * t2 - 20.0f * t2 + 5.0f); }
        case 11: return std::round (fastTanh (x) * 8.0f) * 0.125f;
        case 12: return std::round (fastTanh (x) * 2.0f) * 0.5f;
        case 13: return x / (1.0f + std::fabs (x));
        case 14: { const float t = fastTanh (x); return t * std::fabs (t); }
        case 15: { const float t = fastTanh (x * 1.5f); return 0.5f * (std::clamp (x * 1.5f, -1.0f, 1.0f) + std::round (t * 6.0f) / 6.0f); }
        default: return fastTanh (x);
    }
}

// Morph modes shared by Brain Freeze and Meltdown
enum MorphMode { MorphImmediate = 0, MorphSmooth, MorphLinear };

inline float morphWeight (float m, int mode)
{
    m = std::clamp (m, 0.0f, 1.0f);
    if (mode == MorphImmediate) return m < 0.5f ? 0.0f : 1.0f;
    if (mode == MorphSmooth) return m * m * (3.0f - 2.0f * m);
    return m;
}

// ------------------------------------------------------------------ resonator voice
// A tuned delay loop with damping and a morphing waveshaper inside the feedback path:
// input excites it, the shaper keeps re-colouring the ringing ("living wavetable").
struct Resonator
{
    DelayLine dl;
    double sr = 44100, period = 100, target = 100, glide = 0.01;
    float fb = 0.9f, damp = 0.5f, lp = 0, drive = 1.0f, morph = 0.0f, dcx = 0, dcy = 0;
    int shapeA = 0, shapeB = 0;

    void prepare (double s) { sr = s; dl.prepare ((int) (s / 20.0) + 16); reset(); }
    void reset() { dl.clear(); lp = 0; dcx = dcy = 0; }
    void setNote (double hz, double glideMs)
    {
        target = std::clamp (sr / std::max (20.0, hz), 2.0, (double) dl.mask - 4.0);
        glide = 1.0 - std::exp (-1.0 / std::max (1.0, glideMs * 0.001 * sr));
    }
    void snap() { period = target; }
    float process (float x)
    {
        period += (target - period) * glide;
        const float y = dl.read (period - 1.0);
        lp += (y - lp) * damp;
        const float d = lp * drive;
        const float s = morph <= 0.0f ? waveshape (shapeA, d) : lerpf (waveshape (shapeA, d), waveshape (shapeB, d), morph);
        // DC blocker inside the loop keeps asymmetric shapes from drifting
        const float o = s - dcx + 0.995f * dcy;
        dcx = s; dcy = o;
        dl.push (x + o * fb);
        return o;
    }
};

// ------------------------------------------------------------------ FFT (radix-2, in place)
struct FFT
{
    int n = 0, bits = 0;
    std::vector<int> rev;
    std::vector<float> cosT, sinT;

    void prepare (int size)
    {
        n = size; bits = 0;
        while ((1 << bits) < n) ++bits;
        rev.assign ((size_t) n, 0);
        for (int i = 0; i < n; ++i)
        {
            int r = 0;
            for (int b = 0; b < bits; ++b) if (i & (1 << b)) r |= 1 << (bits - 1 - b);
            rev[(size_t) i] = r;
        }
        cosT.resize ((size_t) n / 2); sinT.resize ((size_t) n / 2);
        for (int i = 0; i < n / 2; ++i) { cosT[(size_t) i] = (float) std::cos (kTwoPi * i / n); sinT[(size_t) i] = (float) std::sin (kTwoPi * i / n); }
    }

    // inverse = true computes the unscaled inverse transform
    void run (float* re, float* im, bool inverse) const
    {
        for (int i = 0; i < n; ++i)
        {
            const int r = rev[(size_t) i];
            if (r > i) { std::swap (re[i], re[r]); std::swap (im[i], im[r]); }
        }
        for (int len = 2; len <= n; len <<= 1)
        {
            const int half = len >> 1, step = n / len;
            for (int i = 0; i < n; i += len)
                for (int j = 0; j < half; ++j)
                {
                    const float wr = cosT[(size_t) (j * step)], wi = inverse ? sinT[(size_t) (j * step)] : -sinT[(size_t) (j * step)];
                    const int a = i + j, b = a + half;
                    const float tr = re[b] * wr - im[b] * wi, ti = re[b] * wi + im[b] * wr;
                    re[b] = re[a] - tr; im[b] = im[a] - ti;
                    re[a] += tr; im[a] += ti;
                }
        }
    }
};

// smoothed parameter
struct Smooth
{
    float v = 0, coef = 0.001f;
    void init (double sr, double ms, float value) { coef = (float) (1.0 - std::exp (-1.0 / (ms * 0.001 * sr))); v = value; }
    float next (float target) { v += (target - v) * coef; return v; }
};

inline float dbToGain (float db) { return std::pow (10.0f, db / 20.0f); }
} // namespace echo
