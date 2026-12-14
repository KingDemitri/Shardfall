#pragma once
// Plain-words hover help for every control (shown when the ? button is on).
#include <juce_core/juce_core.h>
#include "Params.h"

namespace shardhelp
{
inline const std::map<juce::String, juce::String>& table()
{
    static const std::map<juce::String, juce::String> t = {
        // layers (shared by the four)
        { "layer.on", "Turns this layer on. Each hit plays one sound from every layer that's on and has sounds in it." },
        { "layer.level", "How loud this layer is in the hit." },
        { "layer.pitch", "Shifts this layer up or down in semitones (playing it faster or slower, like a sampler)." },
        { "layer.key", "On: the layer follows the keys you play (C5 plays it as recorded). Off: every key plays it at the same pitch, so the keyboard just triggers hits." },
        { "layer.start", "Where in the sound playback starts. Skip a soft attack, or start inside a ringing tail." },
        { "layer.length", "Cuts the sound off after this time with a 3 ms fade. All the way up plays the whole sound." },
        { "layer.tone", "Left of centre darkens (low-pass), right of centre thins it out (high-pass). The middle is untouched." },
        { "layer.offset", "Delays this layer against the others, in milliseconds. Flams, or a tail that blooms in after the hit." },
        { "layer.rev", "Plays this layer's sound backwards (from the Start point toward the beginning)." },
        { "layer.pick", "Random: each hit picks a different sound from the pool, never the same twice in a row. Cycle: goes through them in order." },
        // metal
        { "metalMix", "The metal bank: eight tuned resonators that the hit rings, like striking a bell or a pipe. It adds the out-of-tune metallic partials of the SRA hits. 0% is off." },
        { "metalType", "The metal's voicing. Saint: measured from the Silk Road Assassins Saint hits. Bell, Plate, Glass and Pipe: classic struck objects. Blade: measured from your sword samples." },
        { "metalTune", "Tunes the metal bank in semitones." },
        { "metalKey", "On: the metal follows the keys you play. Off: it rings at one pitch on every key." },
        { "metalDecay", "How long the metal rings. Its ring goes to the tail bus, so Glue Tail lifts it." },
        { "metalBright", "Low: the upper partials die fast and quiet (a dull clank). High: long, bright, glassy ring." },
        // crush
        { "crushOn", "Turns the crusher on: sample-rate reduction, the 'analog bitcrush' measured in the SRA tracks." },
        { "crushRate", "The sample rate the hit is resampled to. Lower is crunchier: aliasing folds the top end back down as clangy, out-of-tune tones. The SRA hits measured 11.9 to 18.5 kHz." },
        { "crushBits", "Bit depth. 24 is off. Lower adds hiss and grit that follows the sound's level." },
        { "crushSmooth", "Off: raw, stepped samples with mirror images up to the top (the SRA sound). On: filtered like a vintage sampler: darker, cut off at half the rate, no fizz." },
        { "crushDrift", "How much the crush rate changes from hit to hit (up to an octave either way). The SRA tracks never crush two hits at quite the same rate." },
        { "crushBand", "Which part gets crushed. All: everything. Highs: only above the crossover (the body stays clean). Lows: only below it (the low end folds up into the highs)." },
        { "crushXover", "Where Highs and Lows split for the crush band." },
        { "crushDrive", "Saturation before the crush. Adds crunch and density." },
        { "crushMix", "Blend of crushed and clean sound." },
        // shape
        { "attack", "Fade-in at the start of each hit. 0 keeps the click." },
        { "front", "How long the hit stays at full level before it drops to the tail." },
        { "tailLevel", "Where the hit drops to after the front: the two-stage shape of the SRA hits (a sharp front, then a quieter tail that hangs)." },
        { "tailDecay", "How long the tail takes to die away (to -60 dB). The Tail layer and the metal ring follow this too." },
        { "gateOn", "Hard gate: cuts the hit to silence in 1 ms after the gate time, like the chopped SRA tails (they drop 85-105 dB in 5 ms)." },
        { "gateSync", "On: the gate time is a note length at your project tempo. Off: it's in milliseconds." },
        { "gateMs", "Gate time in milliseconds (when Sync is off)." },
        { "gateDiv", "Gate time as a note length (when Sync is on)." },
        { "release", "Hold mode: how long the sound fades after you let go of the key." },
        // roll
        { "rollCount", "Each hit repeats this many more times, like a drum roll or stutter. Each repeat restarts the sounds and cuts the last one." },
        { "rollDiv", "The roll's grid: the gap between repeats." },
        { "rollScatter", "Makes the roll uneven: some gaps become half, 1.5x or double the grid. The SRA rolls aren't straight ratchets." },
        { "rollPitch", "Pitch change across the roll, in semitones: the last repeat is this far from the first." },
        { "rollCrush", "Crush rate change across the roll. Negative sweeps darker and crunchier, positive cleaner." },
        { "rollFade", "Positive: the roll fades out. Negative: it builds up into the last hit." },
        { "rollDrift", "Random changes per repeat: a little pitch, start point and crush rate, so no two repeats match." },
        // hold
        { "holdOn", "Hold mode: the sounds loop while you hold the key and get chopped on the grid, like the long Shadow Realm textures. Everything goes through Glue Tail." },
        { "holdLoop", "Length of the looped window in milliseconds." },
        { "holdChop", "The chop grid: the sound is gated on and off at this note length." },
        { "holdDuty", "How much of each chop is open. 100% is a steady drone with no chop." },
        { "holdStep", "Each chop block gets a new crush rate, so the top end jumps between blocks (as in Shadow Realm)." },
        { "holdScan", "Moves the loop forward through the sound on every chop block." },
        // width + glue
        { "widthLo", "Stereo width below 2.5 kHz. 0% is mono, 100% unchanged, 200% extra wide." },
        { "widthHi", "Stereo width above 2.5 kHz. The SRA hits are wider up top than in the mids." },
        { "spread", "Pans each hit to a random spot. 0% keeps every hit centred." },
        { "glueTail", "3-band upward and downward compression on the tail bus (Tail layer, metal ring, Hold mode). It holds the tail up like the squashed SRA tails. On by default, because those sounds measured squashed." },
        { "glueHits", "The same compression on the hit bus (Transient, Body, Shimmer). Off by default: the punchy SRA hits measured unsquashed." },
        // sequencer
        { "seqOn", "Plays the step pattern in time with your project (press play in FL). Each step plays a hit; MIDI notes still work alongside it." },
        { "seqLength", "Pattern length in 1/16 steps: 16 is one bar, 32 two bars, 64 four bars." },
        { "seqMutate", "How much of the pattern changes from one time round to the next. The SRA tracks change about 20-40% of their steps every bar and almost never repeat a bar exactly. 0% plays exactly what you wrote." },
        { "seqSwap", "Chance a hit uses a different sound from its step's usual one. 30% makes about half the steps sound different a bar later, like the SRA tracks." },
        { "seqRatchets", "About this many short stutters (3 hits on 1/32s) per bar, on random steps. SRA averages about one per bar." },
        { "seqRepeats", "Off: if a bar comes out exactly like the bar before, one step is changed (the SRA tracks almost never repeat a bar). On: exact repeats are allowed (Taste of Metal repeats more)." },
        { "seqNote", "Transposes the whole pattern in semitones (layers with Key on, and the metal, follow it)." },
        { "ui.seqGrid", "The pattern. Click a step to turn it on or off; drag up or down to set its level. Right-click for its chance, pitch, ratchet and sound options. The bright frame is the step playing now; dimmed steps are skipped this time round." },
        { "ui.seqPattern", "Starter patterns measured from the SRA tracks (which steps they hit, and how often), plus clear and random." },
        // global
        { "velSens", "How much playing softer makes the hit quieter. 0% ignores velocity." },
        { "outGain", "Final volume." },
        // the rest of the window
        { "ui.logo", "Shardfall menu: help tips, window size, and the folder with your presets and settings." },
        { "ui.preset", "Pick a preset. Presets set the processing only: your sounds stay in their layers. Your own presets (Save) also carry their sounds." },
        { "ui.prev", "Previous preset." },
        { "ui.next", "Next preset." },
        { "ui.save", "Save everything as your own preset, sounds included, so the whole hit comes back on any project." },
        { "ui.undo", "Undo (Ctrl+Z). Steps back through your edits, sounds included." },
        { "ui.redo", "Redo (Ctrl+Shift+Z or Ctrl+Y)." },
        { "ui.help", "Turns these hover tips on and off." },
        { "ui.vary", "Nudges the crush, roll, metal tuning, start points and tone by small random amounts, for a new take on the same hit. Levels don't change. Undo goes back." },
        { "ui.pool", "This layer's pool. Drop sounds or whole folders here (or use Load). Each hit picks one. Right-click to remove a sound or slice one at its hits." },
        { "ui.load", "Add sounds or a folder to this layer's pool." },
        { "ui.clear", "Empties this layer's pool." },
        { "ui.audition", "Plays one hit (C5), so you can hear changes without a keyboard." },
        { "ui.capSource", "What Capture records. Input: audio sent into Shardfall (in FL, route a mixer track to it as a sidechain). Own output: Shardfall itself, to re-mangle what you just made." },
        { "ui.capLength", "How long Capture records, at your project tempo." },
        { "ui.capTarget", "Which layer the recording goes into." },
        { "ui.capSlice", "On: the recording is cut at each hit and every piece becomes its own sound in the pool (use Cycle and Rolls to re-sequence it). Off: it's added as one sound." },
        { "ui.capRec", "Starts recording now. It stops by itself after the length and the result lands in the chosen layer." },
    };
    return t;
}

inline juce::String helpFor (const juce::String& id)
{
    const auto& t = table();
    auto it = t.find (shard::helpKeyFor (id));
    return it != t.end() ? it->second : juce::String();
}
} // namespace shardhelp
