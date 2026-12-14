// Shardfall engine. Portable C++17, no JUCE.
//
// A hit is four layers (Transient, Body, Shimmer, Tail), each playing one sound picked from its pool.
// Per voice: layers -> metal bank -> crush -> two-stage shape + hard gate -> pan.
// Transient/Body/Shimmer go to the hit bus, the Tail layer and the metal ring go to the tail bus
// (in Hold mode everything does). Each bus gets its own width and Glue (3-band up/down compression).
// Rolls retrigger the hit on a grid with uneven gaps; crush rate, pitch and level drift per repeat.
#pragma once
#include "SfSample.h"
#include "SfSequencer.h"
#include <atomic>

namespace sf
{
inline const char* layerName (int i)
{
    static const char* n[kLayers] = { "Transient", "Body", "Shimmer", "Tail" };
    return n[std::clamp (i, 0, kLayers - 1)];
}

// ------------------------------------------------------------------ metal bank voicings
constexpr int kMetalTypes = 6;
constexpr int kModes = 8;
inline const char* metalName (int t)
{
    static const char* n[kMetalTypes] = { "Saint", "Bell", "Plate", "Glass", "Pipe", "Blade" };
    return n[std::clamp (t, 0, kMetalTypes - 1)];
}
// partial ratios. Saint: measured from the Saint hits (312, 495, 689, 839, 1561, 1851 Hz).
// Blade: measured from the sword samples. The others are textbook bell / plate / wine glass / free bar.
inline const float* metalRatios (int t)
{
    static const float r[kMetalTypes][kModes] = {
        { 1.0f, 1.587f, 2.208f, 2.689f, 3.42f, 5.003f, 5.933f, 7.1f },
        { 0.5f, 1.0f, 1.183f, 1.506f, 2.0f, 2.514f, 2.662f, 3.011f },
        { 1.0f, 1.58f, 2.24f, 2.92f, 3.6f, 4.12f, 5.02f, 5.81f },
        { 1.0f, 1.004f, 2.32f, 2.33f, 4.25f, 6.63f, 9.38f, 12.6f },
        { 1.0f, 2.756f, 2.77f, 5.404f, 8.933f, 13.34f, 18.64f, 24.8f },
        { 1.0f, 1.184f, 1.643f, 1.756f, 2.083f, 2.71f, 3.3f, 4.1f },
    };
    return r[std::clamp (t, 0, kMetalTypes - 1)];
}

struct LayerParams
{
    bool on = true;
    float levelDb = 0.0f, pitch = 0.0f;
    bool key = false;
    float start = 0.0f;       // 0..1 of the sound
    float lengthSec = 30.0f;  // >= 29.9: the whole sound
    float tone = 0.5f;        // 0..1, 0.5 open
    float offsetMs = 0.0f;
    bool reverse = false;
    int pick = 0;             // 0 random, 1 cycle
};

struct Params
{
    LayerParams layer[kLayers];
    // metal
    float metalMix = 0.0f; int metalType = 0; float metalTune = 0.0f; bool metalKey = true;
    float metalDecay = 1.2f, metalBright = 0.6f;
    // crush
    bool crushOn = true; float crushRate = 16000.0f, crushBits = 24.0f; bool crushSmooth = false;
    float crushDrift = 0.3f; int crushBand = 0; float crushXover = 1200.0f, crushDrive = 0.1f, crushMix = 1.0f;
    // shape
    float attackMs = 0.0f, frontMs = 40.0f, tailDb = -12.0f, tailDecay = 1.2f;
    bool gateOn = false, gateSync = true; float gateMs = 300.0f; int gateDiv = 7; float releaseMs = 80.0f;
    // roll
    int rollCount = 0, rollDiv = 2; float rollScatter = 0.3f, rollPitch = 0.0f, rollCrush = 0.0f, rollFade = 0.0f, rollDrift = 0.2f;
    // hold
    bool holdOn = false; float holdLoopMs = 250.0f; int holdChopDiv = 4; float holdDuty = 0.7f, holdStep = 0.5f, holdScan = 0.0f;
    // width + glue
    float widthLo = 0.8f, widthHi = 1.3f, spread = 0.2f;
    float glueTail = 0.6f, glueHits = 0.0f;
    float outDb = 0.0f, velSens = 0.6f;
};

// ------------------------------------------------------------------ Glue: 3-band upward + downward compression
// Bands split at 120 Hz and 2.5 kHz (complementary, so with Glue at 0 the bands sum back exactly).
// Down: above -10 dBFS at 3:1, +4 dB make-up. Up: below -24 dBFS lifted by three quarters of the gap (max +24 dB),
// fading out toward -80 dBFS so silence stays silent. Measured against the squashed SRA tails.
class Glue
{
public:
    void prepare (float sampleRate)
    {
        sr = sampleRate;
        for (auto* s : { &lo[0], &lo[1] }) s->set (120.0f, 0.5f, sr);
        for (auto* s : { &mid[0], &mid[1] }) s->set (2500.0f, 0.5f, sr);
        rel = std::exp (-1.0f / (0.08f * sr));
        gs = std::exp (-1.0f / (0.02f * sr));
        reset();
    }
    void reset()
    {
        for (int c = 0; c < 2; ++c) { lo[c].reset(); mid[c].reset(); }
        for (int b = 0; b < 3; ++b) { env[b] = 0.0f; gain[b] = 1.0f; }
    }
    void process (float* L, float* R, int n, float depth)
    {
        if (depth <= 0.001f && idle) return;
        idle = depth <= 0.001f;
        for (int i = 0; i < n; ++i)
        {
            float band[3][2];
            const float in[2] = { L[i], R[i] };
            for (int c = 0; c < 2; ++c)
            {
                const float l = lo[c].lowpass (in[c]);
                const float rest = in[c] - l;
                const float m = mid[c].lowpass (rest);
                band[0][c] = l; band[1][c] = m; band[2][c] = rest - m;
            }
            float outL = 0.0f, outR = 0.0f;
            for (int b = 0; b < 3; ++b)
            {
                const float a = std::max (std::abs (band[b][0]), std::abs (band[b][1]));
                env[b] = a > env[b] ? a : a + rel * (env[b] - a); // instant attack: a hit never meets a lifted gain
                const float lev = gainToDb (env[b] + 1.0e-9f);
                float gdb = 0.0f;
                if (lev > kDownAt) gdb -= (lev - kDownAt) * 0.6667f;                     // 3:1 above
                else if (lev < kUpAt)                                                   // lift 3/4 of the gap below
                    gdb += std::min ((kUpAt - lev) * 0.75f, kMaxLift) * clampf ((lev + 80.0f) / 16.0f, 0.0f, 1.0f);
                gdb += kMakeup;
                const float target = dbToGain (gdb * depth);
                gain[b] = target < gain[b] ? target : target + gs * (gain[b] - target); // cut at once, recover over 20 ms
                outL += band[b][0] * gain[b];
                outR += band[b][1] * gain[b];
            }
            L[i] = outL; R[i] = outR;
        }
        for (int b = 0; b < 3; ++b) if (! std::isfinite (gain[b]) || ! std::isfinite (env[b])) { reset(); break; }
    }
private:
    static constexpr float kDownAt = -10.0f, kUpAt = -24.0f, kMaxLift = 24.0f, kMakeup = 4.0f;
    float sr = 48000.0f, rel = 0, gs = 0;
    Svf lo[2], mid[2];
    float env[3] {}, gain[3] { 1, 1, 1 };
    bool idle = true;
};

// ------------------------------------------------------------------ crush (one bus, two channels)
// Smoothing filters are 4-pole Butterworth (two SVF stages), before and after the hold.
struct CrushBus
{
    Svf split[2], pre[2][2], post[2][2];
    float held[2] {};
    void reset()
    {
        for (int c = 0; c < 2; ++c)
        {
            split[c].reset(); held[c] = 0.0f;
            for (int k = 0; k < 2; ++k) { pre[c][k].reset(); post[c][k].reset(); }
        }
    }
};

// ------------------------------------------------------------------ voice
struct Voice
{
    static constexpr int kMaxStrikes = 17;
    bool active = false;
    int note = -1;
    uint64_t gen = 0, age = 0;
    float velGain = 1.0f, panL = 1.0f, panR = 1.0f;

    struct Layer
    {
        const Sample* smp = nullptr;
        double pos = 0.0, inc = 1.0, startPos = 0.0;
        float gain = 1.0f;
        ToneFilter tone[2];
        int delay = 0;
        int lenSamples = 0, played = 0;
        bool reverse = false, done = true;
    } layer[kLayers];

    // strikes (the first hit plus its roll repeats)
    int strikes = 1, strike = 0;
    long strikeAt[kMaxStrikes] {};
    float strikePitch[kMaxStrikes] {}, strikeRate[kMaxStrikes] {}, strikeGain[kMaxStrikes] {}, strikeStart[kMaxStrikes] {};
    long t = 0, tS = 0;

    // shape
    float drop = 1.0f, decay = 1.0f, gate = 1.0f, att = 1.0f, rel = 1.0f, strikeLevel = 1.0f;
    bool released = false;

    // crush
    float rate = 16000.0f, phase = 1.0f;
    CrushBus busA, busB;

    // metal
    Mode modes[kModes];
    float modePan[kModes] {};
    float metalEnergy = 0.0f;

    // hold
    long chopPos = 0, chopLen = 1;
    float chopGain = 1.0f;
    double loopLen = 1.0;

    float quietTime = 0.0f;
};

class Engine
{
public:
    static constexpr int kVoices = 16;

    void prepare (double sampleRate, int maxBlock)
    {
        sr = (float) sampleRate;
        block = std::max (16, maxBlock);
        for (auto* v : { &hitL, &hitR, &tailL, &tailR }) v->assign ((size_t) block, 0.0f);
        glueHit.prepare (sr);
        glueTail.prepare (sr);
        for (int c = 0; c < 2; ++c) { widthSplit[c].set (2500.0f, 0.5f, sr); widthSplit[c].reset(); }
        allNotesOff();
    }

    // audio thread: the pools to play from (owned elsewhere, kept alive until oldestGenerationInUse passes them)
    void setPools (const PoolSet* p) { pools = p; }
    uint64_t oldestGenerationInUse() const { return oldestGen.load(); }

    void allNotesOff() { for (auto& v : voices) v.active = false; }

    void noteOff (int note)
    {
        for (auto& v : voices) if (v.active && v.note == note) v.released = true;
    }

    // picks (optional): per layer, a fixed sound (taken modulo the pool size) or -1 for the usual Random / Cycle pick
    void noteOn (int note, float velocity, const Params& p, float bpm, const int* picks = nullptr)
    {
        if (pools == nullptr) return;
        // same key: retrigger that voice (a cut, like a sampler's choke); else a free one; else the oldest
        Voice* v = nullptr;
        for (auto& x : voices) if (x.active && x.note == note) { v = &x; break; }
        if (v == nullptr) for (auto& x : voices) if (! x.active) { v = &x; break; }
        if (v == nullptr) { v = &voices[0]; for (auto& x : voices) if (x.age < v->age) v = &x; }

        Voice& V = *v;
        const bool wasActive = V.active && V.note == note;
        V.active = true;
        V.note = note;
        V.gen = pools->generation;
        V.age = ++ageCounter;
        V.released = false;
        V.rel = 1.0f;
        V.t = 0;
        V.quietTime = 0.0f;
        V.velGain = 1.0f - clampf (p.velSens, 0.0f, 1.0f) * (1.0f - clampf (velocity, 0.0f, 1.0f));
        const float pan = clampf (p.spread, 0.0f, 1.0f) * rng.bi();
        V.panL = std::cos ((pan + 1.0f) * kPi * 0.25f) * 1.41421356f;
        V.panR = std::sin ((pan + 1.0f) * kPi * 0.25f) * 1.41421356f;

        // pick one sound per layer for this hit (the whole roll uses the same ones)
        for (int l = 0; l < kLayers; ++l)
        {
            auto& L = V.layer[l];
            const auto& lp = p.layer[l];
            const auto& pool = pools->layer[(size_t) l];
            L.smp = nullptr;
            L.done = true;
            if (! lp.on || pool.empty()) continue;
            int idx = 0;
            const int n = (int) pool.size();
            if (picks != nullptr && picks[l] >= 0) idx = picks[l] % n;
            else if (lp.pick == 1) { idx = cycle[l] % n; cycle[l] = (cycle[l] + 1) % n; }
            else
            {
                idx = std::min (n - 1, (int) (rng.next() * (float) n));
                if (n > 1 && idx == lastPick[l]) idx = (idx + 1 + (int) (rng.next() * (float) (n - 1))) % n;
            }
            lastPick[l] = idx;
            L.smp = pool[(size_t) idx].get();
            if (! wasActive) { L.tone[0].reset(); L.tone[1].reset(); }
        }

        // the roll: strike times with uneven gaps, plus per-repeat pitch / crush / level / start drift
        const int repeats = p.holdOn ? 0 : std::clamp (p.rollCount, 0, Voice::kMaxStrikes - 1);
        V.strikes = repeats + 1;
        const float spb = 60.0f / std::max (20.0f, bpm) * sr;
        const float gap = divBeats (p.rollDiv) * spb;
        const float baseRate = p.crushRate * std::pow (2.0f, clampf (p.crushDrift, 0.0f, 1.0f) * rng.bi());
        long at = 0;
        for (int k = 0; k < V.strikes; ++k)
        {
            const float f = repeats > 0 ? (float) k / (float) repeats : 0.0f;
            V.strikeAt[k] = at;
            const float d = clampf (p.rollDrift, 0.0f, 1.0f);
            V.strikePitch[k] = p.rollPitch * f + (k > 0 ? d * rng.bi() : 0.0f);
            V.strikeRate[k] = baseRate * std::pow (2.0f, (p.rollCrush * 1.5f) * f + (k > 0 ? d * 0.7f * rng.bi() : 0.0f));
            const float fade = clampf (p.rollFade, -1.0f, 1.0f);
            V.strikeGain[k] = fade >= 0.0f ? 1.0f - 0.85f * fade * f : 1.0f - 0.85f * (-fade) * (1.0f - f);
            V.strikeStart[k] = k > 0 ? d * 0.15f * rng.next() : 0.0f;
            float g = gap;
            const float sc = clampf (p.rollScatter, 0.0f, 1.0f);
            if (rng.next() < sc) { const float r = rng.next(); g *= r < 0.4f ? 0.5f : (r < 0.75f ? 1.5f : 2.0f); }
            at += std::max (1L, (long) g);
        }
        V.strike = 0;
        startStrike (V, p, bpm, wasActive);

        // metal bank
        const float* ratio = metalRatios (p.metalType);
        const float base = 261.63f * std::pow (2.0f, ((p.metalKey ? (float) (note - 60) : 0.0f) + p.metalTune) / 12.0f);
        const float br = clampf (p.metalBright, 0.0f, 1.0f);
        for (int k = 0; k < kModes; ++k)
        {
            const float rr = ratio[k];
            const float t60 = std::max (0.02f, p.metalDecay) / (1.0f + (1.0f - br) * 0.9f * (rr - 1.0f));
            const float g = 1.0f / (1.0f + (1.0f - br) * 0.7f * (float) k);
            V.modes[k].set (base * rr, t60, sr, g);
            if (! wasActive) V.modes[k].reset();
            V.modePan[k] = (k % 2 == 0 ? -0.35f : 0.35f) * (0.5f + 0.5f * (float) k / kModes);
        }
        if (! wasActive) { V.busA.reset(); V.busB.reset(); V.phase = 1.0f; }
    }

    void process (float* outL, float* outR, int n, const Params& p, float bpm)
    {
        int done = 0;
        while (done < n)
        {
            const int m = std::min (block, n - done);
            renderBlock (outL + done, outR + done, m, p, bpm);
            done += m;
        }
        uint64_t oldest = pools != nullptr ? pools->generation : 0;
        for (auto& v : voices) if (v.active) oldest = std::min (oldest, v.gen);
        oldestGen = oldest;
    }

    int activeVoices() const { int c = 0; for (auto& v : voices) c += v.active ? 1 : 0; return c; }

    // how long a note can keep sounding after its last MIDI event (for the host's tail)
    float tailSeconds (const Params& p, float bpm) const
    {
        const float spb = 60.0f / std::max (20.0f, bpm);
        if (p.holdOn) return p.releaseMs / 1000.0f + 0.6f;
        float longest = 0.0f;
        if (pools != nullptr)
            for (int l = 0; l < kLayers; ++l)
                for (auto& s : pools->layer[(size_t) l])
                {
                    const float ratio = std::pow (2.0f, std::min (0.0f, p.layer[l].pitch - (p.layer[l].key ? 24.0f : 0.0f)) / 12.0f); // slowest playback
                    longest = std::max (longest, (float) ((double) s->length() / s->sampleRate) / ratio + p.layer[l].offsetMs / 1000.0f);
                }
        float t = std::max ({ longest, p.metalDecay * (p.metalMix > 0.0f ? 1.0f : 0.0f), p.frontMs / 1000.0f + p.tailDecay });
        if (p.gateOn) t = std::min (t, p.gateSync ? divBeats (p.gateDiv) * spb : p.gateMs / 1000.0f);
        const float roll = (float) std::clamp (p.rollCount, 0, 16) * divBeats (p.rollDiv) * spb * 2.0f;
        return std::min (40.0f, t + roll + 0.5f);
    }

private:
    void startStrike (Voice& V, const Params& p, float bpm, bool keepFilters)
    {
        (void) keepFilters;
        const int k = V.strike;
        V.tS = 0;
        V.drop = 1.0f; V.decay = 1.0f; V.gate = 1.0f;
        V.att = p.attackMs > 0.05f ? 0.0f : 1.0f;
        V.strikeLevel = V.strikeGain[k];
        V.rate = clampf (V.strikeRate[k], 500.0f, 96000.0f);
        setCrushFilters (V, p);
        const float spb = 60.0f / std::max (20.0f, bpm) * sr;
        V.chopLen = std::max (1L, (long) (divBeats (p.holdChopDiv) * spb));
        V.chopPos = 0;
        V.chopGain = 0.0f;
        for (int l = 0; l < kLayers; ++l)
        {
            auto& L = V.layer[l];
            const auto& lp = p.layer[l];
            if (L.smp == nullptr) { L.done = true; continue; }
            const float st = lp.pitch + (lp.key ? (float) (V.note - 60) : 0.0f) + V.strikePitch[k];
            L.inc = L.smp->sampleRate / (double) sr * std::pow (2.0, (double) st / 12.0);
            L.gain = dbToGain (lp.levelDb);
            L.reverse = lp.reverse;
            const double len = (double) L.smp->length();
            const double s = clampf (lp.start + V.strikeStart[k], 0.0f, 0.98f) * len;
            L.startPos = L.reverse ? len - 1.0 - s : s;
            L.pos = L.startPos;
            L.delay = (int) (clampf (lp.offsetMs, 0.0f, 500.0f) * 0.001f * sr);
            L.lenSamples = lp.lengthSec >= 29.9f ? INT32_MAX : std::max (8, (int) (lp.lengthSec * sr));
            L.played = 0;
            L.done = false;
            L.tone[0].set (lp.tone, sr);
            L.tone[1].set (lp.tone, sr);
        }
        V.loopLen = std::max (16.0, (double) p.holdLoopMs * 0.001 * sr);
    }

    void setCrushFilters (Voice& V, const Params& p)
    {
        const float cut = std::min (V.rate * 0.45f, sr * 0.45f);
        for (auto* b : { &V.busA, &V.busB })
            for (int c = 0; c < 2; ++c)
            {
                b->split[c].set (p.crushXover, 0.5f, sr);
                for (int k = 0; k < 2; ++k)
                {
                    const float q = k == 0 ? 0.5412f : 1.3066f; // 4th-order Butterworth
                    b->pre[c][k].set (cut, q, sr);
                    b->post[c][k].set (cut, q, sr);
                }
            }
    }

    static inline float readSample (const std::vector<float>& d, double pos)
    {
        if (! (pos >= 0.0)) return 0.0f;
        const size_t i = (size_t) pos;
        if (i + 1 >= d.size()) return i < d.size() ? d[i] : 0.0f;
        const float f = (float) (pos - (double) i);
        return d[i] + (d[i + 1] - d[i]) * f;
    }

    inline float crushOne (CrushBus& b, int c, float x, bool tick, const Params& p, float driveG, float driveN, float q)
    {
        const float lo = b.split[c].lowpass (x);
        const float target = p.crushBand == 0 ? x : (p.crushBand == 1 ? x - lo : lo);
        const float rest = x - target;
        float y = driveG > 1.001f ? std::tanh (target * driveG) * driveN : target;
        if (p.crushSmooth) y = b.pre[c][1].lowpass (b.pre[c][0].lowpass (y));
        if (tick) b.held[c] = q > 0.0f ? std::round (y * q) / q : y;
        float o = b.held[c];
        if (p.crushSmooth) o = b.post[c][1].lowpass (b.post[c][0].lowpass (o));
        const float wet = o + rest;
        return x + (wet - x) * p.crushMix;
    }

    void renderBlock (float* outL, float* outR, int n, const Params& p, float bpm)
    {
        std::fill (hitL.begin(), hitL.begin() + n, 0.0f);
        std::fill (hitR.begin(), hitR.begin() + n, 0.0f);
        std::fill (tailL.begin(), tailL.begin() + n, 0.0f);
        std::fill (tailR.begin(), tailR.begin() + n, 0.0f);

        const float driveG = 1.0f + clampf (p.crushDrive, 0.0f, 1.0f) * 9.0f;
        const float driveN = 1.0f / std::sqrt (driveG);
        const float q = p.crushBits >= 23.5f ? 0.0f : std::pow (2.0f, std::round (clampf (p.crushBits, 2.0f, 24.0f)) - 1.0f);
        const float attInc = 1.0f / std::max (1.0f, p.attackMs * 0.001f * sr);
        const long front = (long) (std::max (0.0f, p.frontMs) * 0.001f * sr);
        const float tailLin = dbToGain (p.tailDb);
        const float dropCoef = std::exp (-1.0f / (0.02f * sr));
        const float decCoef = std::exp (-6.9078f / (std::max (0.02f, p.tailDecay) * sr));
        const float spb = 60.0f / std::max (20.0f, bpm) * sr;
        const long gateLen = std::max (16L, (long) (p.gateSync ? divBeats (p.gateDiv) * spb : p.gateMs * 0.001f * sr));
        const float gateStep = 1.0f / (0.001f * sr);  // the hard cut: 1 ms to silence
        const float relStep = 1.0f / std::max (1.0f, p.releaseMs * 0.001f * sr);
        const float edge = 1.0f / (0.001f * sr);       // chop edges: 1 ms
        const float metalMix = clampf (p.metalMix, 0.0f, 1.0f);
        const float metalOut = metalMix * 2.2f;
        const float aKeep = 1.0f - 0.5f * metalMix;

        for (auto& V : voices)
        {
            if (! V.active) continue;
            float energy = 0.0f;
            for (int i = 0; i < n; ++i)
            {
                // next roll repeat
                if (V.strike + 1 < V.strikes && V.t >= V.strikeAt[V.strike + 1]) { ++V.strike; startStrike (V, p, bpm, true); }

                float aL = 0, aR = 0, bL = 0, bR = 0;
                for (int l = 0; l < kLayers; ++l)
                {
                    auto& L = V.layer[l];
                    if (L.done) continue;
                    if (L.delay > 0) { --L.delay; continue; }
                    const auto& s = *L.smp;
                    const double len = (double) s.length();
                    float vl = readSample (s.l, L.pos), vr = readSample (s.r, L.pos);
                    // length: 3 ms fade at the end of the chosen length
                    if (L.played > L.lenSamples)
                    {
                        const float k = 1.0f - (float) (L.played - L.lenSamples) / (0.003f * sr);
                        if (k <= 0.0f) { L.done = true; continue; }
                        vl *= k; vr *= k;
                    }
                    ++L.played;
                    if (p.holdOn)
                    {
                        // loop a short window, with a 2 ms dip at the seam
                        const double travelled = std::abs (L.pos - L.startPos);
                        const double win = V.loopLen * L.inc;
                        const double seam = std::min (travelled, win - travelled);
                        const float fade = (float) std::min (1.0, seam / std::max (1.0, 0.002 * sr * L.inc));
                        vl *= fade; vr *= fade;
                        L.pos += L.reverse ? -L.inc : L.inc;
                        if (std::abs (L.pos - L.startPos) >= win || L.pos < 0.0 || L.pos >= len - 1.0) L.pos = L.startPos;
                    }
                    else
                    {
                        L.pos += L.reverse ? -L.inc : L.inc;
                        if (L.pos < 0.0 || L.pos >= len - 1.0) L.done = true;
                    }
                    vl = L.tone[0].tick (vl) * L.gain;
                    vr = L.tone[1].tick (vr) * L.gain;
                    if (l == 3 || p.holdOn) { bL += vl; bR += vr; }
                    else { aL += vl; aR += vr; }
                }

                // metal bank, excited by the hit layers, rings into the tail bus
                if (metalMix > 0.0f)
                {
                    const float ex = 0.5f * (aL + aR) + 0.25f * (bL + bR);
                    float mL = 0.0f, mR = 0.0f;
                    for (int k = 0; k < kModes; ++k)
                    {
                        const float y = V.modes[k].tick (ex);
                        mL += y * (1.0f - V.modePan[k]);
                        mR += y * (1.0f + V.modePan[k]);
                    }
                    // a sound tuned right onto a partial can drive a long-ringing mode very hard:
                    // the ring saturates softly instead (linear below ~-10 dBFS, never above 0.6)
                    mL = 0.6f * std::tanh (mL * (1.0f / 0.6f));
                    mR = 0.6f * std::tanh (mR * (1.0f / 0.6f));
                    bL += mL * metalOut; bR += mR * metalOut;
                    aL *= aKeep; aR *= aKeep;
                    V.metalEnergy = std::max (std::abs (mL), V.metalEnergy * 0.9999f);
                }

                // crush (sample-and-hold at the strike's rate, optional bits, smoothing and band)
                if (p.crushOn && (V.rate < sr * 0.999f || q > 0.0f || driveG > 1.001f))
                {
                    V.phase += V.rate / sr;
                    bool tick = V.rate >= sr * 0.999f;
                    if (V.phase >= 1.0f) { V.phase -= std::floor (V.phase); tick = true; }
                    aL = crushOne (V.busA, 0, aL, tick, p, driveG, driveN, q);
                    aR = crushOne (V.busA, 1, aR, tick, p, driveG, driveN, q);
                    bL = crushOne (V.busB, 0, bL, tick, p, driveG, driveN, q);
                    bR = crushOne (V.busB, 1, bR, tick, p, driveG, driveN, q);
                }

                // shape
                float ga, gb;
                if (V.att < 1.0f) V.att = std::min (1.0f, V.att + attInc);
                if (p.holdOn)
                {
                    // chop on the grid; each new block can step the crush rate and move the loop
                    if (V.chopPos >= V.chopLen)
                    {
                        V.chopPos = 0;
                        if (p.holdStep > 0.0f)
                        {
                            V.rate = clampf (V.strikeRate[0] * std::pow (2.0f, p.holdStep * 1.5f * rng.bi()), 500.0f, 96000.0f);
                            setCrushFilters (V, p);
                        }
                        if (p.holdScan > 0.0f)
                            for (auto& L : V.layer)
                                if (L.smp != nullptr)
                                {
                                    const double len = (double) L.smp->length();
                                    double s = L.startPos + (L.reverse ? -1.0 : 1.0) * p.holdScan * 0.5 * V.loopLen * L.inc;
                                    if (s < 0.0 || s >= len - 1.0) s = L.reverse ? len - 2.0 : 0.0;
                                    L.startPos = s; L.pos = s;
                                }
                    }
                    const bool open = (float) V.chopPos < clampf (p.holdDuty, 0.05f, 1.0f) * (float) V.chopLen || p.holdDuty >= 0.999f;
                    V.chopGain = open ? std::min (1.0f, V.chopGain + edge) : std::max (0.0f, V.chopGain - edge);
                    ++V.chopPos;
                    if (V.released) V.rel = std::max (0.0f, V.rel - relStep);
                    ga = gb = V.att * V.chopGain * V.rel;
                    if (V.released && V.rel <= 0.0f) { V.active = false; break; }
                }
                else
                {
                    if (V.tS >= front)
                    {
                        V.drop *= dropCoef;
                        V.decay *= decCoef;
                    }
                    ga = V.att * (tailLin + (1.0f - tailLin) * V.drop) * V.decay;
                    gb = V.att * V.decay;
                    if (p.gateOn && V.tS >= gateLen) V.gate = std::max (0.0f, V.gate - gateStep);
                    ga *= V.gate; gb *= V.gate;
                }
                const float lev = V.velGain * V.strikeLevel;
                ga *= lev; gb *= lev;
                const float oaL = aL * ga * V.panL, oaR = aR * ga * V.panR;
                const float obL = bL * gb * V.panL, obR = bR * gb * V.panR;
                hitL[(size_t) i] += oaL; hitR[(size_t) i] += oaR;
                tailL[(size_t) i] += obL; tailR[(size_t) i] += obR;
                energy = std::max (energy, std::abs (oaL) + std::abs (oaR) + std::abs (obL) + std::abs (obR));
                ++V.t; ++V.tS;
            }
            if (! V.active) continue;

            // finished? (the last strike played out, or was gated, and nothing is ringing)
            const bool lastStrike = V.strike + 1 >= V.strikes;
            if (! p.holdOn && lastStrike)
            {
                bool layersDone = true;
                for (auto& L : V.layer) layersDone &= L.done;
                const bool gated = p.gateOn && V.gate <= 0.0f;
                if (gated) V.active = false;
                else if (energy < 1.0e-5f && (layersDone || V.decay < 1.0e-4f)) V.quietTime += (float) n / sr;
                else V.quietTime = 0.0f;
                if (V.quietTime > 0.05f) V.active = false;
            }
            if (p.holdOn)
            {
                bool any = false;
                for (auto& L : V.layer) any |= L.smp != nullptr;
                if (! any) V.active = false;
            }
            if (! std::isfinite (energy)) { V.active = false; }
        }

        // width per band on each bus (M/S, split at 2.5 kHz), then Glue, then the sum
        widthAndGlue (hitL.data(), hitR.data(), n, p, glueHit, p.glueHits, 0);
        widthAndGlue (tailL.data(), tailR.data(), n, p, glueTail, p.holdOn ? std::max (p.glueTail, p.glueHits) : p.glueTail, 1);
        const float out = dbToGain (p.outDb) * 0.5623f; // 5 dB of built-in headroom: four full-scale layers add up
        for (int i = 0; i < n; ++i)
        {
            float l = (hitL[(size_t) i] + tailL[(size_t) i]) * out;
            float r = (hitR[(size_t) i] + tailR[(size_t) i]) * out;
            if (! std::isfinite (l) || ! std::isfinite (r)) { l = r = 0.0f; glueHit.reset(); glueTail.reset(); widthSplit[0].reset(); widthSplit[1].reset(); }
            outL[i] = l; outR[i] = r;
        }
    }

    void widthAndGlue (float* L, float* R, int n, const Params& p, Glue& g, float depth, int bus)
    {
        const float wl = clampf (p.widthLo, 0.0f, 2.0f), wh = clampf (p.widthHi, 0.0f, 2.0f);
        if (std::abs (wl - 1.0f) > 1.0e-4f || std::abs (wh - 1.0f) > 1.0e-4f)
        {
            Svf& s = widthSplit[bus];
            for (int i = 0; i < n; ++i)
            {
                const float m = 0.5f * (L[i] + R[i]), sd = 0.5f * (L[i] - R[i]);
                const float lo = s.lowpass (sd);
                const float side = lo * wl + (sd - lo) * wh;
                L[i] = m + side; R[i] = m - side;
            }
        }
        g.process (L, R, n, clampf (depth, 0.0f, 1.0f));
    }

    float sr = 48000.0f;
    int block = 512;
    const PoolSet* pools = nullptr;
    std::atomic<uint64_t> oldestGen { 0 };
    Voice voices[kVoices];
    uint64_t ageCounter = 0;
    int cycle[kLayers] {}, lastPick[kLayers] { -1, -1, -1, -1 };
    Rng rng;
    std::vector<float> hitL, hitR, tailL, tailR;
    Glue glueHit, glueTail;
    Svf widthSplit[2];
};
} // namespace sf
