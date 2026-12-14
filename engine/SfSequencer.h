// Shardfall step sequencer. Portable C++17, no JUCE.
//
// Follows the host transport in 1/16 steps. The written pattern is a base; every cycle it is
// "realised" with the variation measured in the SRA tracks:
//   - Mutate: the share of steps that differ from the same step one cycle earlier (SRA: 20-40%).
//     Each step flips away from the written pattern with q = (1 - sqrt(1 - 2T)) / 2, so two
//     consecutive cycles differ on about T of the steps.
//   - Swap: chance a hit uses a different sound from its step's usual one (SRA: 35-78% of steps
//     sound different a bar later; 30% swap gives about half).
//   - Ratchets: short 3 x 1/32 stutters, about this many per bar (SRA: ~1 per bar, 3 hits long).
//   - No exact repeats: if a bar comes out identical to the one before, one step is flipped.
#pragma once
#include "SfDsp.h"
#include <array>

namespace sf
{
constexpr int kMaxSteps = 64;

struct SeqStep
{
    bool on = false;
    float level = 0.8f;    // velocity, 0..1
    float chance = 1.0f;   // 0..1: when on, how often it actually plays
    int pitch = 0;         // semitones from the sequencer's note
    bool ratchet = false;  // always a 3 x 1/32 ratchet
    bool lock = true;      // same sound every time (unless swapped); off: a random pick each time
    uint32_t seed = 1;     // which sounds a locked step uses
};

struct SeqPattern
{
    std::array<SeqStep, kMaxSteps> steps {};
    uint64_t hash() const
    {
        uint64_t h = 1469598103934665603ull;
        auto mix = [&h] (uint64_t v) { h = (h ^ v) * 1099511628211ull; };
        for (auto& s : steps)
        {
            mix ((uint64_t) s.on); mix ((uint64_t) std::lround (s.level * 1000.0f)); mix ((uint64_t) std::lround (s.chance * 1000.0f));
            mix ((uint64_t) (s.pitch + 100)); mix ((uint64_t) s.ratchet); mix ((uint64_t) s.lock); mix (s.seed);
        }
        return h;
    }
};

struct SeqSettings
{
    bool on = false;
    int length = 16;          // 16, 32 or 64 steps
    float mutate = 0.3f;      // target share of steps that change from one cycle to the next
    float swap = 0.3f;
    float ratchets = 1.0f;    // per bar (16 steps)
    bool allowRepeats = false;
    int note = 60;            // the key the sequencer plays (C5 in FL)
};

struct SeqEvent
{
    int offset = 0;           // sample in the block
    int note = 60;
    float velocity = 0.8f;
    bool ratchet = false;
    int picks[4] { -1, -1, -1, -1 }; // per layer: a fixed sound index (taken modulo the pool size), or -1 for random
};

class Sequencer
{
public:
    static constexpr int kMaxEvents = 64;

    void reset() { lastStep = -1; cycle = -1; haveRealised = false; }
    void setPattern (const SeqPattern& p) { pattern = p; }
    const SeqPattern& getPattern() const { return pattern; }
    int currentStep() const { return shownStep; }

    // the steps that play this cycle (for the editor's display)
    const std::array<uint8_t, kMaxSteps>& realisedSteps() const { return played; }

    // Finds the 16th-note steps that start inside this block. ppqStart = host position at the block's first sample.
    int process (double ppqStart, double ppqPerSample, int n, bool playing, const SeqSettings& s, SeqEvent* out)
    {
        if (! s.on || ! playing || ppqPerSample <= 0.0) { lastStep = -1; shownStep = -1; return 0; }
        const int L = s.length <= 16 ? 16 : (s.length <= 32 ? 32 : 64);
        int count = 0;
        const double stepsPerSample = ppqPerSample * 4.0;
        const double startStep = ppqStart * 4.0;
        long first = (long) std::ceil (startStep - 1.0e-9);
        const long end = (long) std::ceil (startStep + stepsPerSample * n - 1.0e-9);
        // transport jumped (loop, seek): forget the last step so a step right at the jump still plays
        if (lastStep >= 0 && (first > lastStep + 2 || first <= lastStep - 1)) lastStep = first - 1;
        if (first <= lastStep) first = lastStep + 1;
        for (long st = first; st < end && count < kMaxEvents; ++st)
        {
            if (st < 0) continue;
            const long cyc = st / L;
            const int k = (int) (st % L);
            if (cyc != cycle || ! haveRealised || L != lastLength) { realise (s, L); cycle = cyc; lastLength = L; }
            lastStep = st;
            shownStep = k;
            if (! played[(size_t) k]) continue;
            const auto& step = pattern.steps[(size_t) k];
            SeqEvent& e = out[count++];
            e.offset = std::clamp ((int) std::lround (((double) st - startStep) / stepsPerSample), 0, std::max (0, n - 1));
            e.note = std::clamp (s.note + step.pitch, 0, 127);
            e.velocity = clampf (step.level, 0.05f, 1.0f);
            e.ratchet = ratchet[(size_t) k] != 0;
            for (int l = 0; l < 4; ++l)
                e.picks[l] = ! step.lock ? -1 : (int) (mixSeed (swapped[(size_t) k] ? swapSeed[(size_t) k] : step.seed, (uint32_t) l) & 0x7fffffff);
        }
        return count;
    }

    static uint32_t mixSeed (uint32_t a, uint32_t b)
    {
        uint32_t h = a * 2654435761u ^ (b + 0x9E3779B9u);
        h ^= h >> 15; h *= 2246822519u; h ^= h >> 13; h *= 3266489917u; h ^= h >> 16;
        return h;
    }

private:
    void realise (const SeqSettings& s, int L)
    {
        const float T = clampf (s.mutate, 0.0f, 0.5f);
        const float q = 0.5f * (1.0f - std::sqrt (std::max (0.0f, 1.0f - 2.0f * T)));
        std::array<uint8_t, kMaxSteps> prev = played;
        for (int k = 0; k < L; ++k)
        {
            const auto& st = pattern.steps[(size_t) k];
            bool on = st.on;
            if (rng.next() < q) on = ! on;                       // mutate away from the written pattern
            if (on && st.on && rng.next() >= st.chance) on = false; // the step's own chance
            played[(size_t) k] = on ? 1 : 0;
        }
        // never the same bar twice in a row (per 16-step bar, against the last cycle)
        if (! s.allowRepeats && haveRealised && L == lastLength)
            for (int b = 0; b < L / 16; ++b)
            {
                bool same = true;
                for (int k = b * 16; k < b * 16 + 16; ++k) same &= played[(size_t) k] == prev[(size_t) k];
                if (same)
                {
                    const int k = b * 16 + 1 + (int) (rng.next() * 15.0f); // not the downbeat
                    played[(size_t) k] ^= 1;
                }
            }
        int hits = 0;
        for (int k = 0; k < L; ++k) hits += played[(size_t) k];
        const float perStep = hits > 0 ? clampf (s.ratchets, 0.0f, 8.0f) * (float) (L / 16) / (float) hits : 0.0f;
        for (int k = 0; k < L; ++k)
        {
            ratchet[(size_t) k] = played[(size_t) k] && (pattern.steps[(size_t) k].ratchet || rng.next() < perStep) ? 1 : 0;
            swapped[(size_t) k] = rng.next() < clampf (s.swap, 0.0f, 1.0f) ? 1 : 0;
            swapSeed[(size_t) k] = mixSeed ((uint32_t) (rng.next() * 16777216.0f), (uint32_t) k + 77u);
        }
        for (int k = L; k < kMaxSteps; ++k) played[(size_t) k] = 0;
        haveRealised = true;
    }

    SeqPattern pattern;
    std::array<uint8_t, kMaxSteps> played {}, ratchet {}, swapped {};
    std::array<uint32_t, kMaxSteps> swapSeed {};
    long lastStep = -1, cycle = -1;
    int lastLength = 16, shownStep = -1;
    bool haveRealised = false;
    Rng rng;
};
} // namespace sf
