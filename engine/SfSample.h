// Samples and the four layer pools. Portable C++17, no JUCE.
// Everything here runs on the message thread; the audio thread only reads finished, immutable data.
#pragma once
#include "SfDsp.h"
#include <array>
#include <memory>
#include <string>

namespace sf
{
constexpr int kLayers = 4;            // Transient, Body, Shimmer, Tail
constexpr int kMaxPool = 256;         // samples per layer
constexpr double kMaxSampleSec = 30.0;

struct Sample
{
    std::vector<float> l, r;
    double sampleRate = 44100.0;
    std::string name;
    std::string path;                 // where it came from on disk; empty for captures and slices
    size_t length() const { return l.size(); }
};
using SamplePtr = std::shared_ptr<const Sample>;

// The four pools. Immutable once handed to the audio thread; a change makes a new set.
struct PoolSet
{
    std::array<std::vector<SamplePtr>, kLayers> layer;
    uint64_t generation = 0;
    size_t totalFrames() const
    {
        size_t n = 0;
        for (auto& v : layer) for (auto& s : v) n += s->length();
        return n;
    }
};
using PoolPtr = std::shared_ptr<const PoolSet>;

// Clean up a freshly loaded sound: drop NaNs, trim silence at the start (keeping 2 ms before the hit),
// and bring the peak to -1 dBFS so quiet and over-full files play at the same level.
inline bool prepareSample (Sample& s)
{
    if (s.r.size() != s.l.size()) s.r = s.l;
    for (auto* v : { &s.l, &s.r }) for (auto& x : *v) if (! std::isfinite (x)) x = 0.0f;
    float peak = 0.0f;
    for (size_t i = 0; i < s.l.size(); ++i) peak = std::max (peak, std::max (std::abs (s.l[i]), std::abs (s.r[i])));
    if (peak < 1.0e-6f || s.l.size() < 16) return false;
    const float thr = peak * 0.001f; // -60 dB below the peak
    size_t first = 0;
    while (first < s.l.size() && std::abs (s.l[first]) < thr && std::abs (s.r[first]) < thr) ++first;
    const size_t pre = (size_t) (0.002 * s.sampleRate);
    first = first > pre ? first - pre : 0;
    size_t last = s.l.size();
    while (last > first + 16 && std::abs (s.l[last - 1]) < thr * 0.1f && std::abs (s.r[last - 1]) < thr * 0.1f) --last;
    if (first > 0 || last < s.l.size())
    {
        s.l.assign (s.l.begin() + (long) first, s.l.begin() + (long) last);
        s.r.assign (s.r.begin() + (long) first, s.r.begin() + (long) last);
    }
    const float g = 0.891f / peak; // -1 dBFS
    for (auto* v : { &s.l, &s.r }) for (auto& x : *v) x *= g;
    // 1 ms fade at the very end so a sound cut short doesn't click
    const size_t f = std::min (s.l.size() / 4, (size_t) (0.001 * s.sampleRate) + 1);
    for (size_t i = 0; i < f; ++i)
    {
        const float k = (float) i / (float) f;
        s.l[s.l.size() - 1 - i] *= k;
        s.r[s.r.size() - 1 - i] *= k;
    }
    return true;
}

// Cut a sound at its hits (for captured loops): every onset becomes its own sample.
// Onset = the 5 ms level jumps 6 dB above the slowest level of the previous 20 ms, at most every 40 ms.
inline std::vector<std::shared_ptr<Sample>> sliceAtHits (const Sample& src, int maxSlices = 32)
{
    std::vector<std::shared_ptr<Sample>> out;
    const size_t n = src.length();
    const size_t hop = std::max<size_t> (1, (size_t) (0.005 * src.sampleRate));
    if (n < hop * 8) return out;
    std::vector<float> lv;
    for (size_t i = 0; i + hop <= n; i += hop)
    {
        double e = 0;
        for (size_t k = i; k < i + hop; ++k) e += 0.5 * ((double) src.l[k] * src.l[k] + (double) src.r[k] * src.r[k]);
        lv.push_back (gainToDb ((float) std::sqrt (e / (double) hop)));
    }
    const float top = *std::max_element (lv.begin(), lv.end());
    std::vector<size_t> starts { 0 };
    for (size_t i = 4; i < lv.size(); ++i)
    {
        float lo = lv[i - 1];
        for (size_t k = i - 4; k < i; ++k) lo = std::min (lo, lv[k]);
        if (lv[i] > top - 40.0f && lv[i] - lo > 6.0f && (i * hop - starts.back()) > (size_t) (0.04 * src.sampleRate))
            starts.push_back (i * hop > hop ? i * hop - hop : 0);
        if ((int) starts.size() >= maxSlices) break;
    }
    for (size_t s = 0; s < starts.size(); ++s)
    {
        const size_t a = starts[s], b = s + 1 < starts.size() ? starts[s + 1] : n;
        if (b <= a + hop * 4) continue;
        auto sl = std::make_shared<Sample>();
        sl->sampleRate = src.sampleRate;
        sl->l.assign (src.l.begin() + (long) a, src.l.begin() + (long) b);
        sl->r.assign (src.r.begin() + (long) a, src.r.begin() + (long) b);
        sl->name = src.name + " " + std::to_string (s + 1);
        if (prepareSample (*sl)) out.push_back (sl);
    }
    return out;
}
} // namespace sf
