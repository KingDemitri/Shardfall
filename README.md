# Shardfall

A percussion mangler instrument (VST3 / AU) for Silk Road Assassins-style hits and fantasy sound design.

Each hit is four layers (Transient, Body, Shimmer, Tail), each playing a sound picked from its own pool.
Drop sounds or whole folders onto a layer; every hit picks one (random or in turn).

- **Metal**: eight tuned resonators the hit rings (Saint voicing measured from SRA's *Saint*, Blade from sword samples, plus Bell, Plate, Glass, Pipe).
- **Crush**: sample-rate reduction with per-hit drift, optional bit depth, smoothing, and crush-only-highs / crush-only-lows.
- **Shape + Gate**: a two-stage envelope (sharp front, lower tail) and a 1 ms hard gate, synced or in ms.
- **Roll**: retriggers with uneven gaps, and pitch / crush / level drift across the roll.
- **Hold**: loops the sounds while the key is held, chopped on the grid, with the crush rate stepping per block.
- **Width + Glue**: width per band, and 3-band up/down compression, on by default for the tail bus only.
- **Capture**: records the audio input or Shardfall's own output into a layer, optionally sliced at its hits.
- Vary, undo/redo, hover help (?), resizable window, factory and user presets (user presets carry their sounds).

Projects store sound file paths; captured and sliced sounds are saved inside the project.
The logo menu can save every sound inside the project instead.

## Build

CMake + JUCE 8.0.15 (fetched automatically). GitHub Actions builds Windows VST3, macOS VST3/AU and runs the
headless tests and pluginval on Linux and Windows.

```
cmake -B build -DCMAKE_BUILD_TYPE=Release -DSF_BUILD_TESTS=ON
cmake --build build --target Shardfall_VST3 ShardfallTest
```

No audio files belong in this repository: the tests synthesize their own sounds.
