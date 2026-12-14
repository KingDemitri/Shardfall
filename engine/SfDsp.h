// Shardfall DSP building blocks. Portable C++17, no JUCE.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace sf
{
constexpr float kPi = 3.14159265358979f;
constexpr float kTwoPi = 6.28318530717959f;

inline float clampf (float x, float lo, float hi)
{
    if (! (x >= lo)) return lo; // also catches NaN
    return x > hi ? hi : x;
}
inline float dbToGain (float db) { return std::pow (10.0f, db / 20.0f); }
inline float gainToDb (float g) { return 20.0f * std::log10 (std::max (g, 1.0e-9f)); }
inline float expMap (float t, float lo, float hi) { return lo * std::pow (hi / lo, clampf (t, 0.0f, 1.0f)); }

struct Rng
{
    uint32_t s = 0x9E3779B9u;
    void seed (uint32_t v) { s = v ? v : 0x9E3779B9u; }
    float next() // [0,1)
    {
        s ^= s << 13; s ^= s >> 17; s ^= s << 5;
        return (float) (s >> 8) * (1.0f / 16777216.0f);
    }
    float bi() { return next() * 2.0f - 1.0f; }
};

// Cytomic-style state variable filter.
struct Svf
{
    float ic1 = 0, ic2 = 0, k = 1, a1 = 0, a2 = 0, a3 = 0;
    void set (float hz, float q, float sr)
    {
        hz = clampf (hz, 10.0f, sr * 0.45f);
        const float g = std::tan (kPi * hz / sr);
        k = 1.0f / std::max (q, 0.05f);
        a1 = 1.0f / (1.0f + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }
    void tick (float v0, float& lp, float& bp, float& hp)
    {
        const float v3 = v0 - ic2;
        const float v1 = a1 * ic1 + a2 * v3;
        const float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1;
        ic2 = 2.0f * v2 - ic2;
        lp = v2; bp = v1; hp = v0 - k * v1 - v2;
    }
    float lowpass (float x) { float l, b, h; tick (x, l, b, h); return l; }
    void reset() { ic1 = ic2 = 0.0f; }
    bool finite() const { return std::isfinite (ic1) && std::isfinite (ic2); }
};

// One knob tone: below 0.48 a low-pass closes, above 0.52 a high-pass opens, the middle is open.
struct ToneFilter
{
    Svf f;
    int mode = 0; // -1 LP, +1 HP, 0 open
    void set (float knob, float sr)
    {
        knob = clampf (knob, 0.0f, 1.0f);
        if (knob < 0.48f) { mode = -1; f.set (expMap (knob / 0.48f, 300.0f, 20000.0f), 0.75f, sr); }
        else if (knob > 0.52f) { mode = 1; f.set (expMap ((knob - 0.52f) / 0.48f, 20.0f, 6000.0f), 0.75f, sr); }
        else mode = 0;
    }
    float tick (float x)
    {
        if (mode == 0) return x;
        float l, b, h;
        f.tick (x, l, b, h);
        return mode < 0 ? l : h;
    }
    void reset() { f.reset(); }
};

// Two-pole resonator: one partial of the metal bank.
struct Mode
{
    float c = 0, r2 = 0, y1 = 0, y2 = 0, g = 0;
    void set (float hz, float t60, float sr, float gain)
    {
        if (hz > sr * 0.45f) { g = 0.0f; c = r2 = 0.0f; return; } // above Nyquist-ish: silent rather than folded
        hz = std::max (hz, 20.0f);
        const float r = std::exp (-6.9078f / (std::max (t60, 0.01f) * sr));
        const float w = kTwoPi * hz / sr;
        c = 2.0f * r * std::cos (w);
        r2 = r * r;
        g = gain * std::sin (w) * std::sqrt (4.0f * (1.0f - r)); // roughly unit gain at resonance for steady drive
    }
    float tick (float x)
    {
        const float y = g * x + c * y1 - r2 * y2;
        y2 = y1; y1 = y;
        return y;
    }
    void reset() { y1 = y2 = 0.0f; }
};

// Note-length divisions, in beats. Fast ones first: the rolls live there.
static constexpr int kNumDivs = 14;
inline float divBeats (int i)
{
    static const float d[kNumDivs] = { 0.0625f, 1.0f / 12.0f, 0.125f, 1.0f / 6.0f, 0.25f, 1.0f / 3.0f, 0.375f,
                                       0.5f, 2.0f / 3.0f, 0.75f, 1.0f, 2.0f, 4.0f, 8.0f };
    return d[std::clamp (i, 0, kNumDivs - 1)];
}
inline const char* divName (int i)
{
    static const char* n[kNumDivs] = { "1/64", "1/32T", "1/32", "1/16T", "1/16", "1/8T", "1/16D",
                                       "1/8", "1/4T", "1/8D", "1/4", "1/2", "1 bar", "2 bars" };
    return n[std::clamp (i, 0, kNumDivs - 1)];
}
} // namespace sf
