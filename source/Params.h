#pragma once
// Every automatable parameter is declared once here: id, name, range, default, and how it
// reaches the engine. The parameter layout, the audio-thread read and the presets all use it.
#include <juce_audio_processors/juce_audio_processors.h>
#include "SfEngine.h"
#include <functional>

struct ParamDef
{
    enum Kind { Float, Choice } kind;
    juce::String id, name;
    float lo = 0, hi = 1, def = 0, centre = 0; // centre > 0: skew so this value sits mid-travel
    juce::String unit;
    juce::StringArray choices;
    std::function<void (sf::Params&, float)> apply; // plain (denormalised) value
};

namespace shard
{
inline const juce::StringArray& offOn() { static const juce::StringArray a { "Off", "On" }; return a; }
inline const char* layerPrefix (int l) { static const char* p[] = { "tr_", "bo_", "sh_", "ta_" }; return p[std::clamp (l, 0, 3)]; }
inline juce::String layerId (int l, const char* suffix) { return juce::String (layerPrefix (l)) + suffix; }

inline juce::StringArray divNames()
{
    juce::StringArray s;
    for (int i = 0; i < sf::kNumDivs; ++i) s.add (sf::divName (i));
    return s;
}
inline juce::StringArray metalNames()
{
    juce::StringArray s;
    for (int i = 0; i < sf::kMetalTypes; ++i) s.add (sf::metalName (i));
    return s;
}
inline juce::StringArray rollCounts()
{
    juce::StringArray s { "Off" };
    for (int i = 1; i <= 16; ++i) s.add (juce::String (i));
    return s;
}

inline const std::vector<ParamDef>& paramTable()
{
    static const std::vector<ParamDef> table = [] {
        using P = sf::Params;
        std::vector<ParamDef> v;
        auto fl = [&] (juce::String id, juce::String name, float lo, float hi, float def, float centre, juce::String unit,
                       std::function<void (P&, float)> f) {
            v.push_back ({ ParamDef::Float, id, name, lo, hi, def, centre, unit, {}, std::move (f) });
        };
        auto ch = [&] (juce::String id, juce::String name, juce::StringArray c, int def, std::function<void (P&, float)> f) {
            v.push_back ({ ParamDef::Choice, id, name, 0, (float) c.size() - 1, (float) def, 0, {}, c, std::move (f) });
        };
        auto idx = [] (float x) { return (int) std::lround (x); };
        auto on = [] (float x) { return x > 0.5f; };

        // ---- the four layers
        static const char* names[] = { "Transient ", "Body ", "Shimmer ", "Tail " };
        static const float levels[] = { -4.0f, -2.0f, -8.0f, -6.0f };
        for (int l = 0; l < sf::kLayers; ++l)
        {
            const juce::String N = names[l];
            ch (layerId (l, "on"), N + "On", offOn(), 1, [l, on] (P& p, float x) { p.layer[l].on = on (x); });
            fl (layerId (l, "level"), N + "Level", -48.0f, 6.0f, levels[l], 0, "dB", [l] (P& p, float x) { p.layer[l].levelDb = x; });
            fl (layerId (l, "pitch"), N + "Pitch", -24.0f, 24.0f, 0.0f, 0, "st", [l] (P& p, float x) { p.layer[l].pitch = x; });
            ch (layerId (l, "key"), N + "Key Follow", offOn(), l == 2 ? 1 : 0, [l, on] (P& p, float x) { p.layer[l].key = on (x); });
            fl (layerId (l, "start"), N + "Start", 0.0f, 100.0f, 0.0f, 0, "%", [l] (P& p, float x) { p.layer[l].start = x / 100.0f; });
            fl (layerId (l, "length"), N + "Length", 0.005f, 30.0f, 30.0f, 0.5f, "s", [l] (P& p, float x) { p.layer[l].lengthSec = x; });
            fl (layerId (l, "tone"), N + "Tone", 0.0f, 100.0f, 50.0f, 0, "%", [l] (P& p, float x) { p.layer[l].tone = x / 100.0f; });
            fl (layerId (l, "offset"), N + "Offset", 0.0f, 200.0f, 0.0f, 30.0f, "ms", [l] (P& p, float x) { p.layer[l].offsetMs = x; });
            ch (layerId (l, "rev"), N + "Reverse", offOn(), 0, [l, on] (P& p, float x) { p.layer[l].reverse = on (x); });
            ch (layerId (l, "pick"), N + "Pick", { "Random", "Cycle" }, 0, [l, idx] (P& p, float x) { p.layer[l].pick = idx (x); });
        }

        // ---- metal
        fl ("metalMix", "Metal Mix", 0, 100, 25, 0, "%", [] (P& p, float x) { p.metalMix = x / 100; });
        ch ("metalType", "Metal Type", metalNames(), 0, [idx] (P& p, float x) { p.metalType = idx (x); });
        fl ("metalTune", "Metal Tune", -24.0f, 24.0f, 0.0f, 0, "st", [] (P& p, float x) { p.metalTune = x; });
        ch ("metalKey", "Metal Key Follow", offOn(), 1, [on] (P& p, float x) { p.metalKey = on (x); });
        fl ("metalDecay", "Metal Decay", 0.05f, 8.0f, 1.2f, 1.0f, "s", [] (P& p, float x) { p.metalDecay = x; });
        fl ("metalBright", "Metal Brightness", 0, 100, 60, 0, "%", [] (P& p, float x) { p.metalBright = x / 100; });

        // ---- crush
        ch ("crushOn", "Crush On", offOn(), 1, [on] (P& p, float x) { p.crushOn = on (x); });
        fl ("crushRate", "Crush Rate", 1000.0f, 48000.0f, 16000.0f, 12000.0f, "Hz", [] (P& p, float x) { p.crushRate = x; });
        fl ("crushBits", "Crush Bits", 2.0f, 24.0f, 24.0f, 0, "bit", [] (P& p, float x) { p.crushBits = x; });
        ch ("crushSmooth", "Crush Smoothing", offOn(), 0, [on] (P& p, float x) { p.crushSmooth = on (x); });
        fl ("crushDrift", "Crush Drift", 0, 100, 30, 0, "%", [] (P& p, float x) { p.crushDrift = x / 100; });
        ch ("crushBand", "Crush Band", { "All", "Highs", "Lows" }, 0, [idx] (P& p, float x) { p.crushBand = idx (x); });
        fl ("crushXover", "Crush Crossover", 100.0f, 8000.0f, 1200.0f, 1000.0f, "Hz", [] (P& p, float x) { p.crushXover = x; });
        fl ("crushDrive", "Crush Drive", 0, 100, 10, 0, "%", [] (P& p, float x) { p.crushDrive = x / 100; });
        fl ("crushMix", "Crush Mix", 0, 100, 100, 0, "%", [] (P& p, float x) { p.crushMix = x / 100; });

        // ---- shape and gate
        fl ("attack", "Attack", 0.0f, 50.0f, 0.0f, 0, "ms", [] (P& p, float x) { p.attackMs = x; });
        fl ("front", "Front", 1.0f, 500.0f, 60.0f, 80.0f, "ms", [] (P& p, float x) { p.frontMs = x; });
        fl ("tailLevel", "Tail Level", -48.0f, 0.0f, -10.0f, 0, "dB", [] (P& p, float x) { p.tailDb = x; });
        fl ("tailDecay", "Tail Decay", 0.05f, 10.0f, 1.5f, 1.5f, "s", [] (P& p, float x) { p.tailDecay = x; });
        ch ("gateOn", "Gate", offOn(), 0, [on] (P& p, float x) { p.gateOn = on (x); });
        ch ("gateSync", "Gate Sync", offOn(), 1, [on] (P& p, float x) { p.gateSync = on (x); });
        fl ("gateMs", "Gate Time", 10.0f, 4000.0f, 300.0f, 300.0f, "ms", [] (P& p, float x) { p.gateMs = x; });
        ch ("gateDiv", "Gate Length", divNames(), 7, [idx] (P& p, float x) { p.gateDiv = idx (x); });
        fl ("release", "Release", 5.0f, 3000.0f, 80.0f, 200.0f, "ms", [] (P& p, float x) { p.releaseMs = x; });

        // ---- roll
        ch ("rollCount", "Roll Repeats", rollCounts(), 0, [idx] (P& p, float x) { p.rollCount = idx (x); });
        ch ("rollDiv", "Roll Rate", divNames(), 2, [idx] (P& p, float x) { p.rollDiv = idx (x); });
        fl ("rollScatter", "Roll Scatter", 0, 100, 30, 0, "%", [] (P& p, float x) { p.rollScatter = x / 100; });
        fl ("rollPitch", "Roll Pitch", -24.0f, 24.0f, 0.0f, 0, "st", [] (P& p, float x) { p.rollPitch = x; });
        fl ("rollCrush", "Roll Crush", -100.0f, 100.0f, 0.0f, 0, "%", [] (P& p, float x) { p.rollCrush = x / 100; });
        fl ("rollFade", "Roll Fade", -100.0f, 100.0f, 0.0f, 0, "%", [] (P& p, float x) { p.rollFade = x / 100; });
        fl ("rollDrift", "Roll Drift", 0, 100, 20, 0, "%", [] (P& p, float x) { p.rollDrift = x / 100; });

        // ---- hold
        ch ("holdOn", "Hold", offOn(), 0, [on] (P& p, float x) { p.holdOn = on (x); });
        fl ("holdLoop", "Hold Loop", 20.0f, 2000.0f, 250.0f, 250.0f, "ms", [] (P& p, float x) { p.holdLoopMs = x; });
        ch ("holdChop", "Hold Chop", divNames(), 4, [idx] (P& p, float x) { p.holdChopDiv = idx (x); });
        fl ("holdDuty", "Hold Duty", 5.0f, 100.0f, 75.0f, 0, "%", [] (P& p, float x) { p.holdDuty = x / 100; });
        fl ("holdStep", "Hold Crush Step", 0, 100, 50, 0, "%", [] (P& p, float x) { p.holdStep = x / 100; });
        fl ("holdScan", "Hold Scan", 0, 100, 0, 0, "%", [] (P& p, float x) { p.holdScan = x / 100; });

        // ---- width + glue
        fl ("widthLo", "Width Lows", 0.0f, 200.0f, 80.0f, 0, "%", [] (P& p, float x) { p.widthLo = x / 100; });
        fl ("widthHi", "Width Highs", 0.0f, 200.0f, 130.0f, 0, "%", [] (P& p, float x) { p.widthHi = x / 100; });
        fl ("spread", "Spread", 0, 100, 20, 0, "%", [] (P& p, float x) { p.spread = x / 100; });
        fl ("glueTail", "Glue Tail", 0, 100, 60, 0, "%", [] (P& p, float x) { p.glueTail = x / 100; });
        fl ("glueHits", "Glue Hits", 0, 100, 0, 0, "%", [] (P& p, float x) { p.glueHits = x / 100; });

        // ---- sequencer (its settings; the step pattern itself is saved with the state, not as parameters)
        ch ("seqOn", "Sequencer", offOn(), 0, [] (P&, float) {});
        ch ("seqLength", "Sequencer Length", { "16", "32", "64" }, 0, [] (P&, float) {});
        fl ("seqMutate", "Sequencer Mutate", 0, 50, 30, 0, "%", [] (P&, float) {});
        fl ("seqSwap", "Sequencer Swap", 0, 100, 30, 0, "%", [] (P&, float) {});
        fl ("seqRatchets", "Sequencer Ratchets", 0.0f, 4.0f, 1.0f, 0, "/bar", [] (P&, float) {});
        ch ("seqRepeats", "Sequencer Exact Repeats", offOn(), 0, [] (P&, float) {});
        fl ("seqNote", "Sequencer Transpose", -24.0f, 24.0f, 0.0f, 0, "st", [] (P&, float) {});

        // ---- global
        fl ("velSens", "Velocity", 0, 100, 60, 0, "%", [] (P& p, float x) { p.velSens = x / 100; });
        fl ("outGain", "Output", -36.0f, 12.0f, 0.0f, 0, "dB", [] (P& p, float x) { p.outDb = x; });
        return v;
    }();
    return table;
}

inline const ParamDef* findParam (const juce::String& id)
{
    for (auto& p : paramTable()) if (p.id == id) return &p;
    return nullptr;
}

// the help key for a parameter: layer parameters share one entry across the four layers
inline juce::String helpKeyFor (const juce::String& id)
{
    for (int l = 0; l < sf::kLayers; ++l)
        if (id.startsWith (layerPrefix (l))) return "layer." + id.substring (3);
    return id;
}
} // namespace shard
