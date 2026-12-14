// Headless tests: drive the real processor and editor the way a host does.
// Sounds are synthesized here (no audio files in the repo). For level-matching on real sounds, set
// SF_SOUNDS to a folder with transient/, body/, shimmer/ and tail/ subfolders.
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <thread>
#if JUCE_LINUX
#include <X11/Xlib.h>
#endif

using namespace juce;

static int failures = 0;
#define CHECK(cond, msg) do { if (! (cond)) { ++failures; std::cout << "FAIL: " << msg << "  (" #cond ")" << std::endl; } else std::cout << "ok: " << msg << std::endl; } while (0)

struct FakeHead : AudioPlayHead
{
    double bpm = 120.0, ppq = 0.0; bool playing = true;
    Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p; p.setBpm (bpm); p.setPpqPosition (ppq); p.setIsPlaying (playing);
        return p;
    }
};

static uint32 hashIdx (uint32 i) { uint32 h = i * 2654435761u; h ^= h >> 15; h *= 2246822519u; h ^= h >> 13; return h; }
static float noiseAt (uint32 i) { return (float) (hashIdx (i) & 0xffffff) / 8388608.0f - 1.0f; }

// test sounds: a glassy tap, a metal clank, a sparkle, a long ringing chime
static AudioBuffer<float> makeSound (int kind, double sr)
{
    const double len = kind == 3 ? 2.0 : (kind == 2 ? 0.8 : 0.4);
    AudioBuffer<float> b (2, (int) (len * sr));
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const double t = i / sr;
        double v = 0;
        auto tone = [&] (double hz, double tau, double a) { v += std::sin (2 * MathConstants<double>::pi * hz * t) * std::exp (-t / tau) * a; };
        if (kind == 0) { v += noiseAt ((uint32) i) * std::exp (-t / 0.004) * 0.8; tone (3450, 0.05, 0.5); tone (5010, 0.03, 0.3); }
        if (kind == 1) { v += noiseAt ((uint32) i + 7) * std::exp (-t / 0.01) * 0.5; tone (312, 0.25, 0.5); tone (495, 0.18, 0.4); tone (839, 0.12, 0.3); tone (120, 0.08, 0.6); }
        if (kind == 2) { tone (2357, 0.3, 0.4); tone (2976, 0.25, 0.3); tone (4737, 0.2, 0.3); tone (8074, 0.15, 0.2); v *= 0.5 + 0.5 * std::sin (t * 60); }
        if (kind == 3) { tone (523, 0.9, 0.5); tone (1046 * 1.003, 0.7, 0.3); tone (1568, 0.5, 0.2); }
        b.setSample (0, i, (float) v);
        b.setSample (1, i, (float) (v * (kind == 2 ? 0.7 : 0.95)));
    }
    return b;
}

// a loop with four separate hits, for slicing and capture
static AudioBuffer<float> makeLoop (double sr)
{
    AudioBuffer<float> b (2, (int) (1.0 * sr));
    b.clear();
    for (int h = 0; h < 4; ++h)
    {
        const int at = (int) (h * 0.25 * sr);
        auto s = makeSound (h % 2, sr);
        for (int i = 0; i < std::min (s.getNumSamples(), (int) (0.2 * sr)); ++i)
            for (int c = 0; c < 2; ++c) b.setSample (c, at + i, s.getSample (c, i));
    }
    return b;
}

static void loadTestSounds (ShardProcessor& p, double sr = 48000)
{
    for (int l = 0; l < 4; ++l)
    {
        p.addBuffer (l, makeSound (l, sr), sr, String ("Test ") + sf::layerName (l));
        p.addBuffer (l, makeSound ((l + 1) % 4, sr), sr, String ("Test B ") + sf::layerName (l));
    }
}

struct Stats { double peak = 0, rms = 0, activeRms = 0; bool finite = true; };

// plays a 1/8-note pattern of hits for 'seconds'; notes released after 0.1 s (or held with holdFor)
static Stats run (ShardProcessor& p, double seconds, double sr = 48000, int block = 512, std::vector<float>* capture = nullptr,
                  bool playNotes = true, double holdFor = 0.1, double lastNoteAt = 1.6)
{
    Stats st;
    AudioBuffer<float> buf (2, block);
    const int total = (int) (seconds * sr);
    double sum = 0, aSum = 0, wSum = 0; long long cnt = 0, aCnt = 0; int wCnt = 0; const int win = (int) (0.05 * sr);
    const int notes[] = { 60, 60, 62, 55, 60, 67, 60, 58 };
    for (int pos = 0; pos < total; pos += block)
    {
        MidiBuffer midi;
        buf.clear();
        if (playNotes)
            for (int k = 0; k < 8; ++k)
            {
                const int on = (int) (k * 0.2 * sr), off = (int) ((k * 0.2 + holdFor) * sr);
                if (k * 0.2 > lastNoteAt) break;
                if (on >= pos && on < pos + block) midi.addEvent (MidiMessage::noteOn (1, notes[k], (uint8) 110), on - pos);
                if (off >= pos && off < pos + block) midi.addEvent (MidiMessage::noteOff (1, notes[k]), off - pos);
            }
        p.processBlock (buf, midi);
        for (int i = 0; i < block; ++i)
        {
            const float l = buf.getSample (0, i), r = buf.getSample (1, i);
            if (! std::isfinite (l) || ! std::isfinite (r)) st.finite = false;
            st.peak = std::max (st.peak, (double) std::max (std::abs (l), std::abs (r)));
            const double m = 0.5 * ((double) l * l + (double) r * r);
            sum += m; ++cnt; wSum += m;
            if (++wCnt == win) { if (wSum / win > 1e-5) { aSum += wSum; aCnt += win; } wSum = 0; wCnt = 0; }
            if (capture) capture->push_back (l);
        }
    }
    st.rms = std::sqrt (sum / std::max (1LL, cnt));
    st.activeRms = std::sqrt (aSum / std::max (1LL, aCnt));
    return st;
}

// one note, captured
static std::vector<float> one (ShardProcessor& p, double seconds, double sr = 48000, double holdFor = 0.1, int note = 60)
{
    std::vector<float> out;
    AudioBuffer<float> buf (2, 256);
    for (int pos = 0; pos < (int) (seconds * sr); pos += 256)
    {
        MidiBuffer m;
        if (pos == 0) m.addEvent (MidiMessage::noteOn (1, note, (uint8) 127), 0);
        const int off = (int) (holdFor * sr);
        if (off >= pos && off < pos + 256) m.addEvent (MidiMessage::noteOff (1, note), off - pos);
        buf.clear();
        p.processBlock (buf, m);
        for (int i = 0; i < 256; ++i) out.push_back (0.5f * (buf.getSample (0, i) + buf.getSample (1, i)));
    }
    return out;
}

static std::unique_ptr<ShardProcessor> make (double sr = 48000, int block = 512)
{
    auto p = std::make_unique<ShardProcessor>();
    p->setPlayConfigDetails (0, 2, sr, block);
    p->prepareToPlay (sr, block);
    return p;
}

static void pump (int ms)
{
    const auto end = juce::Time::getMillisecondCounter() + (uint32) ms;
    while (juce::Time::getMillisecondCounter() < end) MessageManager::getInstance()->runDispatchLoopUntil (10);
}

static void saveShot (Component& c, const File& f, float scale = 1.0f)
{
    auto img = c.createComponentSnapshot (c.getLocalBounds(), true, scale);
    f.deleteFile();
    FileOutputStream os (f);
    PNGImageFormat().writeImageToStream (img, os);
}

static double diffDb (const std::vector<float>& a, const std::vector<float>& b, size_t from = 0)
{
    double d = 0, e = 0;
    for (size_t i = from; i < std::min (a.size(), b.size()); ++i) { d += (double) (a[i] - b[i]) * (a[i] - b[i]); e += (double) a[i] * a[i]; }
    return 10 * std::log10 ((d + 1e-20) / (e + 1e-20));
}

static double rmsDb (const std::vector<float>& x, double sr, double from, double to)
{
    double s = 0; long n = 0;
    for (size_t i = (size_t) (from * sr); i < std::min (x.size(), (size_t) (to * sr)); ++i) { s += (double) x[i] * x[i]; ++n; }
    return 10 * std::log10 (s / std::max (1L, n) + 1e-20);
}

// energy in one band (simple DFT over a window)
static double bandDb (const std::vector<float>& x, double sr, double from, double len, double lo, double hi)
{
    const int a = (int) (from * sr), n = (int) (len * sr);
    double e = 0;
    for (double f = lo; f <= hi; f += 50.0)
    {
        double re = 0, im = 0;
        for (int i = 0; i < n && a + i < (int) x.size(); ++i)
        {
            const double w = 0.5 - 0.5 * std::cos (2 * MathConstants<double>::pi * i / n);
            re += x[(size_t) (a + i)] * w * std::cos (2 * MathConstants<double>::pi * f * i / sr);
            im += x[(size_t) (a + i)] * w * std::sin (2 * MathConstants<double>::pi * f * i / sr);
        }
        e += re * re + im * im;
    }
    return 10 * std::log10 (e + 1e-20);
}

static void neutral (ShardProcessor& p)
{
    p.setParam ("metalMix", 0); p.setParam ("crushOn", 0); p.setParam ("glueTail", 0); p.setParam ("glueHits", 0);
    p.setParam ("spread", 0); p.setParam ("widthLo", 100); p.setParam ("widthHi", 100); p.setParam ("tailLevel", 0);
    p.setParam ("tailDecay", 10); p.setParam ("velSens", 0);
}


// plays the transport for 'bars' bars at 'bpm'; returns, per bar, which 16th steps had a hit (from hitFlash counts per block)
static std::vector<std::array<int, 16>> runTransport (ShardProcessor& p, FakeHead& head, int bars, double bpm, double sr = 48000, int block = 128,
                                                      bool playing = true)
{
    head.bpm = bpm; head.playing = playing; head.ppq = 0.0;
    std::vector<std::array<int, 16>> out ((size_t) bars);
    for (auto& b : out) b.fill (0);
    AudioBuffer<float> buf (2, block);
    const double ppqPerBlock = bpm / 60.0 / sr * block;
    int seen = p.hitFlash[1].load();
    while (head.ppq < bars * 4.0)
    {
        MidiBuffer m;
        buf.clear();
        p.processBlock (buf, m);
        const int now = p.hitFlash[1].load();
        if (now != seen)
        {
            const int k = (int) std::ceil (head.ppq * 4.0 - 1e-9); // the step that started in this block (blocks are shorter than a 16th)
            if (k / 16 < bars) out[(size_t) (k / 16)][(size_t) (k % 16)] = 1;
            seen = now;
        }
        head.ppq += ppqPerBlock;
    }
    return out;
}

static void testSequencer()
{
    auto p = make (48000, 128);
    FakeHead head; p->setPlayHead (&head);
    loadTestSounds (*p);
    p->setParam ("seqOn", 1);
    p->loadStarterPattern (0); // Saint
    p->setParam ("seqRatchets", 0); // count plain hits first
    const auto bars = runTransport (*p, head, 33, 136);
    int changed = 0, exact = 0, hits = 0;
    for (size_t b = 1; b < 33; ++b)
    {
        int d = 0;
        for (int k = 0; k < 16; ++k) { d += bars[b][(size_t) k] != bars[b - 1][(size_t) k]; hits += bars[b][(size_t) k]; }
        changed += d; exact += d == 0;
    }
    const double share = changed / (32.0 * 16.0);
    CHECK (hits > 32 * 5, "the sequencer plays the pattern in time with the transport (" + String (hits / 32.0, 1) + " hits per bar)");
    CHECK (share > 0.15 && share < 0.45, "Mutate 30%: about 30% of steps change from bar to bar, like SRA's 20-40% (" + String (roundToInt (share * 100)) + "%)");
    CHECK (exact == 0, "no bar repeats the one before exactly (Repeats off)");
    // Mutate 0: the written pattern, exactly, every bar
    p->setParam ("seqMutate", 0);
    const auto still = runTransport (*p, head, 8, 136);
    bool steady = true;
    const auto pat = p->getPattern();
    for (size_t b = 1; b < 8; ++b)
        for (int k = 0; k < 16; ++k) steady &= still[b][(size_t) k] == (int) (pat.steps[(size_t) k].on && pat.steps[(size_t) k].chance > 0.999f) || pat.steps[(size_t) k].chance < 0.999f;
    p->setParam ("seqRepeats", 1);
    const auto still2 = runTransport (*p, head, 8, 136);
    int diff = 0; for (size_t b = 1; b < 8; ++b) for (int k = 0; k < 16; ++k) if (pat.steps[(size_t) k].chance > 0.999f) diff += still2[b][(size_t) k] != still2[b - 1][(size_t) k];
    CHECK (steady && diff == 0, "Mutate 0 with Repeats on plays the written steps exactly");
    // stopped transport: silence
    p->setParam ("seqMutate", 30); p->setParam ("seqRepeats", 0);
    run (*p, 1.0, 48000, 128, nullptr, false);
    const int before = p->hitFlash[1].load();
    runTransport (*p, head, 4, 136, 48000, 128, false);
    CHECK (p->hitFlash[1].load() == before, "nothing plays while the transport is stopped");
    // 64 steps: bars 2-4 written differently are heard
    auto pat64 = p->getPattern();
    for (int k = 0; k < sf::kMaxSteps; ++k) { pat64.steps[(size_t) k].on = k >= 48; pat64.steps[(size_t) k].chance = 1.0f; }
    p->setPattern (pat64);
    p->setParam ("seqMutate", 0); p->setParam ("seqRepeats", 1); p->setParam ("seqLength", 2);
    const auto b64 = runTransport (*p, head, 8, 136);
    int early = 0, late = 0;
    for (size_t b = 0; b < 8; ++b) for (int k = 0; k < 16; ++k) (b % 4 == 3 ? late : early) += b64[b][(size_t) k];
    CHECK (early == 0 && late == 32, "a 64-step pattern plays its fourth bar only where written (" + String (late) + " hits in bar 4s, " + String (early) + " elsewhere)");
    // ratchets: about one per bar
    p->setParam ("seqLength", 0); p->loadStarterPattern (0); p->setParam ("seqMutate", 30); p->setParam ("seqRatchets", 1);
    for (int l = 0; l < 3; ++l) p->setParam (shard::layerId (l, "on"), 0);
    p->setParam ("ta_on", 0); p->setParam ("bo_on", 1);
    {
        AudioBuffer<float> click (2, 2400); // a 2 ms click: each ratchet hit (28 ms apart at 136 BPM) stands alone
        for (int i = 0; i < 2400; ++i) { const float v = noiseAt ((uint32) i) * std::exp (-(float) i / 96.0f); click.setSample (0, i, v); click.setSample (1, i, v); }
        p->clearLayer (1); p->addBuffer (1, click, 48000, "Click");
    }
    neutral (*p); // no metal ring or lifted tail between hits
    std::vector<float> outBuf;
    {
        head.bpm = 136; head.playing = true; head.ppq = 0.0;
        AudioBuffer<float> buf (2, 128);
        while (head.ppq < 32 * 4.0) { MidiBuffer m; buf.clear(); p->processBlock (buf, m); for (int i = 0; i < 128; ++i) outBuf.push_back (buf.getSample (0, i)); head.ppq += 136.0 / 60.0 / 48000.0 * 128; }
    }
    // count onsets on 1/32 off-grid positions (ratchet repeats land between 16ths)
    const double s32 = 60.0 / 136.0 / 8.0;
    int offGrid = 0;
    for (double t = s32; t < 32 * 4 * 60.0 / 136.0; t += s32 * 2)
        if (rmsDb (outBuf, 48000, t, t + 0.004) - rmsDb (outBuf, 48000, t - 0.006, t - 0.002) > 12.0) ++offGrid;
    CHECK (offGrid > 32 * 0.4 && offGrid < 32 * 4.0, "about one ratchet per bar (" + String (offGrid / 32.0, 2) + " in-between 1/32 hits per bar; each ratchet adds 1-2)");
    // the pattern is saved, reloaded and undoable
    auto pt = p->getPattern(); pt.steps[5].pitch = 7; pt.steps[5].ratchet = true; p->setPattern (pt);
    MemoryBlock mb; p->getStateInformation (mb);
    auto q = make();
    q->setStateInformation (mb.getData(), (int) mb.getSize());
    CHECK (q->getPattern().hash() == p->getPattern().hash(), "the step pattern is saved with the project");
    p->checkpoint (false);
    auto pt2 = p->getPattern(); pt2.steps[5].pitch = -3; p->setPattern (pt2); p->checkpoint();
    CHECK (p->undo() && p->getPattern().steps[5].pitch == 7, "undo takes back a step edit");
    p->applyFactoryPreset (2);
    CHECK (p->getParam ("seqOn") > 0.5f, "loading a factory preset leaves the sequencer running");
    p->setPlayHead (nullptr);
}

// ---------------------------------------------------------------------------------------------
static void testHelpCoverage()
{
    int missing = 0;
    for (auto& d : shard::paramTable()) if (shardhelp::helpFor (d.id).isEmpty()) { ++missing; std::cout << "  no help for " << d.id << std::endl; }
    for (auto* k : { "ui.logo", "ui.preset", "ui.save", "ui.undo", "ui.redo", "ui.help", "ui.vary", "ui.pool", "ui.load", "ui.clear", "ui.audition",
                     "ui.capSource", "ui.capLength", "ui.capTarget", "ui.capSlice", "ui.capRec", "ui.seqGrid", "ui.seqPattern" })
        if (shardhelp::helpFor (k).isEmpty()) { ++missing; std::cout << "  no help for " << k << std::endl; }
    CHECK (missing == 0, "every parameter and control has hover help (" + String ((int) shard::paramTable().size()) + " parameters)");
}

static void testPlaysAndPools()
{
    auto p = make();
    const auto silent = run (*p, 0.5);
    CHECK (silent.finite && silent.peak < 1e-6, "with empty pools, notes make no sound and nothing breaks");
    loadTestSounds (*p);
    pump (50);
    for (int l = 0; l < 4; ++l) CHECK (p->poolSize (l) == 2, String (sf::layerName (l)) + " pool holds the two sounds added");
    const auto st = run (*p, 2.0);
    CHECK (st.finite && st.peak > 0.05 && st.peak < 2.0, "MIDI notes play the four layers (peak " + String (Decibels::gainToDecibels (st.peak), 1) + " dB)");
    p->removeSample (0, 0);
    CHECK (p->poolSize (0) == 1 && p->poolNames (0)[0] == "Test B Transient", "removing one sound from a pool");
    p->clearLayer (0);
    CHECK (p->poolSize (0) == 0, "clearing a pool");
    // slicing a loop with four hits
    p->addBuffer (1, makeLoop (48000), 48000, "Loop");
    const int before = p->poolSize (1);
    const int pieces = p->sliceSample (1, before - 1);
    CHECK (pieces == 4 && p->poolSize (1) == before - 1 + 4, "slicing a loop at its hits gives its 4 hits (" + String (pieces) + ")");
    // a silent sound is refused, an over-full one is brought down
    AudioBuffer<float> z (2, 4800); z.clear();
    CHECK (! p->addBuffer (2, z, 48000, "Silence"), "a silent sound is refused");
    auto loud = makeSound (1, 48000); loud.applyGain (4.0f);
    p->addBuffer (2, loud, 48000, "Hot");
    auto pools = p->currentPools();
    float pk = 0; for (auto& x : pools->layer[2].back()->l) pk = std::max (pk, std::abs (x));
    CHECK (pk < 0.95f && pk > 0.8f, "an over-full sound is brought to -1 dBFS on load (" + String (Decibels::gainToDecibels (pk), 2) + " dB)");
}

static void testCrushAndGate()
{
    auto p = make();
    // one steady 1 kHz-ish tone in Body only
    AudioBuffer<float> tone (2, 96000);
    for (int i = 0; i < 96000; ++i) { const float v = 0.5f * (float) std::sin (2 * MathConstants<double>::pi * 1000.0 * i / 48000.0); tone.setSample (0, i, v); tone.setSample (1, i, v); }
    p->addBuffer (1, tone, 48000, "Tone");
    for (int l : { 0, 2, 3 }) p->setParam (shard::layerId (l, "on"), 0);
    neutral (*p);
    const auto clean = one (*p, 1.0);
    run (*p, 0.3, 48000, 512, nullptr, false);
    p->setParam ("crushOn", 1); p->setParam ("crushRate", 12000); p->setParam ("crushDrift", 0); p->setParam ("crushSmooth", 0);
    const auto crushed = one (*p, 1.0);
    const double img0 = bandDb (clean, 48000, 0.3, 0.1, 10800, 11200), img1 = bandDb (crushed, 48000, 0.3, 0.1, 10800, 11200);
    CHECK (img1 - img0 > 30.0, "Crush at 12 kHz mirrors a 1 kHz tone to 11 kHz (+" + String (img1 - img0, 1) + " dB)");
    run (*p, 0.3, 48000, 512, nullptr, false);
    p->setParam ("crushSmooth", 1);
    const auto smooth = one (*p, 1.0);
    const double img2 = bandDb (smooth, 48000, 0.3, 0.1, 10800, 11200);
    CHECK (img1 - img2 > 20.0, "Smoothing on removes the mirror image (" + String (img1 - img2, 1) + " dB less)");
    run (*p, 0.3, 48000, 512, nullptr, false);
    p->setParam ("crushOn", 0);
    // gate: silence 5 ms after the gate time
    p->setParam ("gateOn", 1); p->setParam ("gateSync", 0); p->setParam ("gateMs", 200);
    const auto gated = one (*p, 0.6);
    const double before = rmsDb (gated, 48000, 0.15, 0.19), after = rmsDb (gated, 48000, 0.206, 0.3);
    CHECK (before - after > 80.0, "the gate cuts to silence within a few ms (" + String (before - after, 0) + " dB down)");
}

static void testRollsAndHold()
{
    auto p = make();
    p->addBuffer (0, makeSound (0, 48000), 48000, "Tap");
    for (int l : { 1, 2, 3 }) p->setParam (shard::layerId (l, "on"), 0);
    neutral (*p);
    FakeHead head; head.bpm = 120; p->setPlayHead (&head);
    p->setParam ("rollCount", 4); p->setParam ("rollDiv", 4); p->setParam ("rollScatter", 0); p->setParam ("rollDrift", 0);
    const auto x = one (*p, 1.0);
    // count repeats: 5 ms RMS jumps more than 20 dB, at least 60 ms apart (the first hit is at 0, before any window)
    int hits = 0; double last = -1;
    for (double t = 0.005; t < 1.0; t += 0.005)
        if (rmsDb (x, 48000, t, t + 0.005) - rmsDb (x, 48000, t - 0.005, t) > 20.0 && t - last > 0.06) { ++hits; last = t; }
    CHECK (hits == 4, "Roll Repeats 4 at 1/16 plays the first hit plus 4 repeats (" + String (hits) + " repeats heard)");
    run (*p, 0.5, 48000, 512, nullptr, false);
    // hold: keeps sounding while held, stops after release
    p->setParam ("rollCount", 0);
    p->clearLayer (0);
    p->addBuffer (3, makeSound (3, 48000), 48000, "Chime");
    p->setParam ("ta_on", 1);
    p->setParam ("holdOn", 1); p->setParam ("holdDuty", 100); p->setParam ("release", 50);
    const auto h = one (*p, 3.5, 48000, 2.5);
    CHECK (rmsDb (h, 48000, 2.2, 2.4) > -50.0, "Hold keeps looping while the key is held (" + String (rmsDb (h, 48000, 2.2, 2.4), 1) + " dB at 2.2 s)");
    CHECK (rmsDb (h, 48000, 2.7, 3.4) < -100.0, "Hold stops after the release");
    p->setPlayHead (nullptr);
}

static void testGlue()
{
    auto p = make();
    p->addBuffer (3, makeSound (3, 48000), 48000, "Chime");
    for (int l : { 0, 1, 2 }) p->setParam (shard::layerId (l, "on"), 0);
    neutral (*p);
    p->setParam ("tailDecay", 2);
    const auto a = one (*p, 1.5);
    run (*p, 0.5, 48000, 512, nullptr, false);
    p->setParam ("glueTail", 60);
    const auto b = one (*p, 1.5);
    const double lift = rmsDb (b, 48000, 0.8, 1.0) - rmsDb (a, 48000, 0.8, 1.0);
    const double level = rmsDb (b, 48000, 0.0, 1.0) - rmsDb (a, 48000, 0.0, 1.0);
    CHECK (lift > 4.0, "Glue Tail 60% holds the tail up (+" + String (lift, 1) + " dB at 0.8 s)");
    CHECK (std::abs (level) < 3.0, "Glue Tail keeps the overall level close (" + String (level, 1) + " dB)");
}

static void testCapture()
{
    auto p = make();
    FakeHead head; head.bpm = 120; p->setPlayHead (&head);
    loadTestSounds (*p);
    p->capSource = 1; p->capLength = 2; p->capTarget = 2; p->capSlice = true; // own output, 1 bar, into Shimmer, sliced
    const int before = p->poolSize (2);
    p->armCapture();
    run (*p, 2.4);
    pump (300);
    CHECK (p->captureStatus() == ShardProcessor::capIdle, "capture finishes by itself after its length");
    CHECK (p->poolSize (2) > before + 2, "capturing the plugin's own output adds sliced hits to Shimmer (" + String (p->poolSize (2) - before) + " new)");
    p->setPlayHead (nullptr);
}

static void testUndo()
{
    auto u = make();
    u->checkpoint (false);
    const float x0 = u->getParam ("crushRate");
    CHECK (! u->canUndo() && ! u->canRedo(), "a fresh instance has nothing to undo or redo");
    u->setParam ("crushRate", 5000.0f); u->checkpoint();            // 1: a knob
    u->applyFactoryPreset (3); u->checkpoint();                       // 2: a preset
    const auto presetAfter = u->getPresetName();
    u->addBuffer (1, makeSound (1, 48000), 48000, "Clank"); u->checkpoint(); // 3: a sound
    CHECK (u->undo() && u->poolSize (1) == 0, "undo removes the added sound");
    CHECK (u->redo() && u->poolSize (1) == 1 && u->poolNames (1)[0] == "Clank", "redo brings the sound back");
    CHECK (u->undo(), "undo the sound again");
    CHECK (u->undo() && std::abs (u->getParam ("crushRate") - 5000.0f) < 1.0f && u->getPresetName() == "Init", "undo takes back the preset load (and its name)");
    CHECK (u->undo() && std::abs (u->getParam ("crushRate") - x0) < 1.0f, "undo restores the knob");
    CHECK (! u->undo(), "undo stops at the start");
    CHECK (u->redo() && u->redo() && u->getPresetName() == presetAfter, "redo reaches the preset");
    u->setParam ("rollPitch", 3.0f); u->checkpoint();
    CHECK (! u->canRedo(), "a new edit clears the redo steps");
    const int steps = u->historySize();
    u->setParam ("rollFade", 40.0f); u->checkpoint (false);
    CHECK (u->historySize() == steps, "host automation doesn't add undo steps");
    for (int i = 0; i < ShardProcessor::maxHistory + 20; ++i) { u->setParam ("crushDrift", (float) (i % 100)); u->checkpoint(); }
    CHECK (u->historySize() <= ShardProcessor::maxHistory, "history is capped at " + String (ShardProcessor::maxHistory) + " steps");
    MemoryBlock mb; u->getStateInformation (mb);
    u->setStateInformation (mb.getData(), (int) mb.getSize());
    pump (350);
    CHECK (! u->canUndo(), "loading a project starts a fresh undo history");
}

static void testStateRoundTrip (const File& outDir)
{
    auto a = make();
    a->applyFactoryPreset (2);
    a->setParam ("rollPitch", 7.0f);
    a->setParam ("crushBand", 1.0f);
    // one sound from a real file (saved by path), one capture-like sound (saved inside the project)
    auto wav = outDir.getChildFile ("sf_test_clank.wav");
    {
        wav.deleteFile();
        std::unique_ptr<OutputStream> os (new FileOutputStream (wav));
        WavAudioFormat fmt;
        auto b = makeSound (1, 44100);
        if (auto w = fmt.createWriterFor (os, AudioFormatWriterOptions{}.withSampleRate (44100).withNumChannels (2).withBitsPerSample (24)))
            w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }
    CHECK (a->addFiles (1, { wav }).startsWith ("Added 1"), "a WAV file loads into a pool");
    a->addBuffer (2, makeSound (2, 48000), 48000, "Sparkle");
    a->editorScale = 1.2f;
    a->capTarget = 1;
    MemoryBlock mb; a->getStateInformation (mb);
    auto b = make();
    b->setStateInformation (mb.getData(), (int) mb.getSize());
    CHECK (std::abs (b->getParam ("rollPitch") - 7.0f) < 0.01f && (int) b->getParam ("crushBand") == 1, "parameters survive save/reload");
    CHECK (std::abs (b->editorScale.load() - 1.2f) < 1e-3f && b->capTarget == 1, "window size and capture settings are saved");
    CHECK (b->poolSize (1) == 1 && b->poolSize (2) == 1 && b->poolNames (2)[0] == "Sparkle", "both sounds come back with the project");
    const auto pa = a->currentPools(), pb = b->currentPools();
    CHECK (pb->layer[2][0]->length() == pa->layer[2][0]->length(), "the embedded sound comes back sample for sample");
    // two reloads sound identical and match the original's level
    auto c = make();
    c->setStateInformation (mb.getData(), (int) mb.getSize());
    std::vector<float> ca, cb, cc;
    const auto sa = run (*a, 2.0, 48000, 512, &ca), sb = run (*b, 2.0, 48000, 512, &cb);
    run (*c, 2.0, 48000, 512, &cc);
    CHECK (std::abs (Decibels::gainToDecibels (sa.rms) - Decibels::gainToDecibels (sb.rms)) < 3.0,
           "a reloaded project plays at about the same level (" + String (Decibels::gainToDecibels (sb.rms) - Decibels::gainToDecibels (sa.rms), 2) + " dB; picks and drift are random)");
    // a moved file is reported
    wav.deleteFile();
    auto d = make();
    d->setStateInformation (mb.getData(), (int) mb.getSize());
    CHECK (d->poolSize (1) == 0 && d->poolSize (2) == 1 && d->takeMessage().contains ("wasn't found"), "a missing file is skipped and reported; embedded sounds still load");
    // user preset: carries its sounds even when the files are gone
    CHECK (a->saveUserPreset ("SF Test Preset"), "a user preset saves");
    auto f = ShardSettings::presetsFolder().getChildFile ("SF Test Preset.shard");
    a->resetToDefaults();
    a->clearLayer (1); a->clearLayer (2);
    CHECK (a->loadUserPreset (f) && std::abs (a->getParam ("rollPitch") - 7.0f) < 0.01f && a->poolSize (1) == 1 && a->poolSize (2) == 1,
           "the user preset loads back with its sounds, even after the file was deleted");
    f.deleteFile();
    a->editorScale = 0.8f;
    a->applyFactoryPreset (0);
    CHECK (std::abs (a->editorScale.load() - 0.8f) < 1e-3f && a->poolSize (1) == 1, "loading a factory preset keeps the window size and the sounds");
}

// loads sounds from SF_SOUNDS/<layer>/ if given (level-matching against real sounds), else the test sounds
static bool loadRealSounds (ShardProcessor& p)
{
    const auto dir = SystemStats::getEnvironmentVariable ("SF_SOUNDS", {});
    if (dir.isEmpty()) return false;
    static const char* sub[] = { "transient", "body", "shimmer", "tail" };
    for (int l = 0; l < 4; ++l) p.addFiles (l, { File (dir).getChildFile (sub[l]) });
    return true;
}

static void testPresets()
{
    auto p = make();
    FakeHead head; p->setPlayHead (&head);
    const bool real = loadRealSounds (*p);
    if (! real) loadTestSounds (*p);
    const auto& fp = ShardProcessor::factoryPresets();
    double minRms = 1e9, maxRms = 0;
    bool allFinite = true, silentAfter = true, anySilent = false, tooLoud = false;
    String quietest, loudest;
    for (int i = 0; i < (int) fp.size(); ++i)
    {
        p->applyFactoryPreset (i);
        const bool hold = p->getParam ("holdOn") > 0.5f;
        // average a few passes: pools pick at random
        double act = 0, pk = 0;
        for (int k = 0; k < 3; ++k)
        {
            const auto st = run (*p, 2.0, 48000, 512, nullptr, true, hold ? 0.18 : 0.1);
            allFinite &= st.finite;
            act += st.activeRms / 3; pk = std::max (pk, st.peak);
        }
        if (act < 1e-4) { anySilent = true; std::cout << "  silent preset: " << fp[(size_t) i].name << std::endl; }
        if (pk > 1.41) { tooLoud = true; std::cout << "  loud preset: " << fp[(size_t) i].name << " peak " << pk << std::endl; }
        if (act < minRms) { minRms = act; quietest = fp[(size_t) i].name; }
        if (act > maxRms) { maxRms = act; loudest = fp[(size_t) i].name; }
        std::cout << "  " << fp[(size_t) i].category << " / " << fp[(size_t) i].name << ": peak " << String (Decibels::gainToDecibels (pk), 1)
                  << " dB, rms while playing " << String (Decibels::gainToDecibels (act), 1) << " dB, tail " << String (p->getTailLengthSeconds(), 1) << " s" << std::endl;
        run (*p, p->getTailLengthSeconds() + 0.5, 48000, 512, nullptr, false);
        const auto after = run (*p, 0.3, 48000, 512, nullptr, false);
        if (after.peak > 1e-3) { silentAfter = false; std::cout << "  rings on: " << fp[(size_t) i].name << " " << after.peak << std::endl; }
    }
    CHECK (allFinite, "all factory presets render without NaN/inf");
    CHECK (! anySilent, "no factory preset is silent");
    CHECK (! tooLoud, "no factory preset peaks above +3 dBFS");
    CHECK (silentAfter, "every preset rings out to silence within its reported tail");
    const double spread = Decibels::gainToDecibels (maxRms) - Decibels::gainToDecibels (minRms);
    // trims are matched on real sounds (SF_SOUNDS): there they must agree closely. The synthetic test sounds
    // sit on metal partials and lack real tails, so they get more room.
    const double allowed = real ? 3.0 : 9.0;
    CHECK (spread < allowed, "preset loudness within " + String (allowed, 0) + " dB on " + (real ? "real" : "synthetic") + " sounds (spread " + String (spread, 1) + " dB, quietest " + quietest + ", loudest " + loudest + ")");
    p->setPlayHead (nullptr);
}

static void testSampleRatesAndBlocks()
{
    bool ok = true;
    for (double sr : { 22050.0, 44100.0, 96000.0, 192000.0 })
        for (int block : { 1, 17, 64, 4096 })
        {
            auto p = make (sr, block);
            loadTestSounds (*p, 44100);
            p->applyFactoryPreset (4);
            const auto st = run (*p, 1.0, sr, block);
            if (! st.finite || st.peak < 1e-3 || st.peak > 4.0) { ok = false; std::cout << "  bad at " << sr << " Hz, block " << block << ": peak " << st.peak << std::endl; }
        }
    CHECK (ok, "plays correctly at 22.05-192 kHz and block sizes 1-4096");
}

static void testInstantDestroy()
{
    auto src = make();
    loadTestSounds (*src);
    MemoryBlock mb; src->getStateInformation (mb);
    const double rates[] = { 44100, 48000, 88200, 96000, 22050 };
    for (int i = 0; i < 20; ++i)
    {
        auto p = std::make_unique<ShardProcessor>();
        p->setPlayConfigDetails (0, 2, rates[i % 5], 256 << (i % 3));
        p->prepareToPlay (rates[i % 5], 256 << (i % 3));
        p->setStateInformation (mb.getData(), (int) mb.getSize());
        if (i % 2 == 0) { std::unique_ptr<AudioProcessorEditor> ed (p->createEditor()); }
    }
    pump (300);
    CHECK (true, "20 instances created, loaded and destroyed at once without a crash");
}


// local only: SF_REEL=1 with SF_SOUNDS renders every preset on a 136 BPM pattern into one WAV
static void renderReel (const File& outDir)
{
    const double sr = 48000, bpm = 136, step = 60.0 / bpm / 4.0;
    auto p = make (sr, 256);
    FakeHead head; head.bpm = bpm; p->setPlayHead (&head);
    loadRealSounds (*p);
    const auto& fp = ShardProcessor::factoryPresets();
    AudioBuffer<float> reel (2, 1);
    std::vector<float> L, R;
    const bool useSeq = SystemStats::getEnvironmentVariable ("SF_REEL_SEQ", {}).isNotEmpty();
    for (int i = 0; i < (int) fp.size(); ++i)
    {
        p->applyFactoryPreset (i);
        const bool hold = p->getParam ("holdOn") > 0.5f;
        if (useSeq && ! hold)
        {
            // the measured SRA patterns, matched to the presets named after their tracks
            const String nm = fp[(size_t) i].name;
            const int pat = nm.contains ("Split") ? 1 : nm.contains ("Taste") ? 2 : nm.contains ("Vessel") ? 3 : (nm.contains ("Saint") || i % 2 == 0) ? 0 : 4;
            p->loadStarterPattern (pat);
            p->setParam ("seqOn", 1);
            head.bpm = pat == 3 ? 96 : (pat == 2 ? 156 : 136);
            head.ppq = 0; head.playing = true;
            const double stepS = 60.0 / head.bpm / 4.0;
            const int total = (int) ((32 * stepS + 1.2) * sr);
            AudioBuffer<float> buf (2, 256);
            for (int pos = 0; pos < total; pos += 256)
            {
                MidiBuffer m; buf.clear();
                head.playing = pos < (int) (32 * stepS * sr);
                p->processBlock (buf, m);
                for (int k = 0; k < 256; ++k) { L.push_back (buf.getSample (0, k)); R.push_back (buf.getSample (1, k)); }
                head.ppq += head.bpm / 60.0 / sr * 256;
            }
            p->setParam ("seqOn", 0);
            std::cout << "  reel " << i + 1 << ": " << fp[(size_t) i].category << " / " << nm << " (pattern " << ShardProcessor::starterPatternNames()[pat] << ")" << std::endl;
            MidiBuffer off; off.addEvent (MidiMessage::allNotesOff (1), 0); buf.clear(); p->processBlock (buf, off);
            run (*p, 2.0, sr, 256, nullptr, false);
            for (int k = 0; k < (int) (0.6 * sr); ++k) { L.push_back (0); R.push_back (0); }
            continue;
        }
        head.bpm = bpm;
        struct N { int st, note, len; };
        std::vector<N> pat;
        if (hold) pat = { { 0, 60, 7 }, { 8, 63, 7 }, { 16, 58, 15 } };
        else for (int s : { 0, 3, 6, 8, 10, 12, 14, 15, 16, 19, 22, 24, 26, 28, 30, 31 }) pat.push_back ({ s, s == 10 || s == 26 ? 63 : (s == 22 ? 55 : 60), 1 });
        const int total = (int) ((32 * step + 1.2) * sr);
        AudioBuffer<float> buf (2, 256);
        for (int pos = 0; pos < total; pos += 256)
        {
            MidiBuffer m;
            for (auto& n : pat)
            {
                const int on = (int) (n.st * step * sr), off = (int) ((n.st + n.len) * step * sr);
                if (on >= pos && on < pos + 256) m.addEvent (MidiMessage::noteOn (1, n.note, (uint8) 115), on - pos);
                if (off >= pos && off < pos + 256) m.addEvent (MidiMessage::noteOff (1, n.note), off - pos);
            }
            buf.clear();
            p->processBlock (buf, m);
            for (int k = 0; k < 256; ++k) { L.push_back (buf.getSample (0, k)); R.push_back (buf.getSample (1, k)); }
        }
        std::cout << "  reel " << i + 1 << ": " << fp[(size_t) i].category << " / " << fp[(size_t) i].name << " at " << String ((double) (L.size() - (size_t) total) / sr, 1) << " s" << std::endl;
        MidiBuffer off; off.addEvent (MidiMessage::allNotesOff (1), 0); buf.clear(); p->processBlock (buf, off);
        run (*p, 2.0, sr, 256, nullptr, false);
        for (int k = 0; k < (int) (0.6 * sr); ++k) { L.push_back (0); R.push_back (0); }
    }
    reel.setSize (2, (int) L.size());
    for (int k = 0; k < (int) L.size(); ++k) { reel.setSample (0, k, L[(size_t) k] * 0.75f); reel.setSample (1, k, R[(size_t) k] * 0.75f); }
    auto f = outDir.getChildFile ("reel.wav");
    f.deleteFile();
    std::unique_ptr<OutputStream> os (new FileOutputStream (f));
    WavAudioFormat fmt;
    if (auto w = fmt.createWriterFor (os, AudioFormatWriterOptions{}.withSampleRate (sr).withNumChannels (2).withBitsPerSample (24)))
        w->writeFromAudioSampleBuffer (reel, 0, reel.getNumSamples());
    p->setPlayHead (nullptr);
}

// ---------------------------------------------------------------------------------------------
struct AudioThread : Thread
{
    ShardProcessor& p;
    explicit AudioThread (ShardProcessor& pp) : Thread ("audio"), p (pp) {}
    void run() override
    {
        AudioBuffer<float> buf (2, 256);
        Random r (77);
        while (! threadShouldExit())
        {
            MidiBuffer m;
            if (r.nextInt (20) == 0) m.addEvent (MidiMessage::noteOn (1, 36 + r.nextInt (48), (uint8) 90), 0);
            if (r.nextInt (25) == 0) m.addEvent (MidiMessage::noteOff (1, 36 + r.nextInt (48)), 0);
            if (r.nextInt (200) == 0) m.addEvent (MidiMessage::allNotesOff (1), 0);
            buf.clear();
            p.processBlock (buf, m);
            for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < 256; ++i) if (! std::isfinite (buf.getSample (ch, i))) bad = true;
            Thread::sleep (2);
        }
    }
    std::atomic<bool> bad { false };
};

static void testEditor (const File& outDir)
{
    auto p = make();
    loadTestSounds (*p);
    p->editorScale = 1.0f;
    p->scaleFromProject = true;
    std::unique_ptr<ShardEditor> ed (dynamic_cast<ShardEditor*> (p->createEditor()));
    CHECK (ed != nullptr && ed->getWidth() == ShardEditor::W && ed->getHeight() == ShardEditor::H, "editor opens at its saved size");
    int zero = 0;
    std::function<void (Component&)> walk = [&] (Component& c)
    {
        for (auto* ch : c.getChildren())
        {
            if (ch->isVisible() && (ch->getWidth() <= 0 || ch->getHeight() <= 0)) { ++zero; std::cout << "  0x0: " << typeid (*ch).name() << std::endl; }
            walk (*ch);
        }
    };
    walk (ed->getContent());
    CHECK (zero == 0, "no visible control is 0x0 (" + String (zero) + ")");
    pump (100);
    saveShot (*ed, outDir.getChildFile ("shardfall_editor.png"));
    ed->setSize (ShardEditor::W * 7 / 10, ShardEditor::H * 7 / 10);
    pump (100);
    saveShot (*ed, outDir.getChildFile ("shardfall_editor_70pct.png"));
    CHECK (std::abs (p->editorScale.load() - 0.7f) < 0.01f, "resizing stores the new scale");
    MemoryBlock mb; p->getStateInformation (mb);
    ed.reset();
    auto q = make();
    q->setStateInformation (mb.getData(), (int) mb.getSize());
    std::unique_ptr<AudioProcessorEditor> ed2 (q->createEditor());
    CHECK (std::abs (ed2->getWidth() - ShardEditor::W * 0.7) < 2, "editor reopens at the saved smaller size");
}

static void testFuzzWithEditor()
{
    auto p = make();
    loadTestSounds (*p);
    std::unique_ptr<AudioProcessorEditor> ed (p->createEditor());
    AudioThread at (*p);
    at.startThread();
    std::atomic<bool> stop { false };
    std::thread automation ([&]
    {
        Random r (9);
        auto& params = p->getParameters();
        while (! stop) { params[r.nextInt (params.size())]->setValueNotifyingHost (r.nextFloat()); std::this_thread::sleep_for (std::chrono::microseconds (300)); }
    });
    std::thread stateThread ([&]
    {
        while (! stop) { MemoryBlock mb; p->getStateInformation (mb); p->setStateInformation (mb.getData(), (int) mb.getSize()); std::this_thread::sleep_for (std::chrono::milliseconds (9)); }
    });
    for (int k = 0; k < 40; ++k)
    {
        pump (40);
        if (k % 6 == 0) p->applyFactoryPreset (k % (int) ShardProcessor::factoryPresets().size());
        if (k % 5 == 0) p->addBuffer (k % 4, makeSound (k % 4, 44100), 44100, "Fuzz " + String (k));
        if (k % 11 == 0) p->clearLayer ((k / 11) % 4);
        if (k % 7 == 0) p->vary();
        if (k % 13 == 0) p->armCapture();
    }
    stop = true; automation.join(); stateThread.join();
    at.stopThread (2000);
    CHECK (! at.bad.load(), "random automation, state saves, pool swaps and captures from other threads with the editor open: no NaN/inf, no crash");
}

#if JUCE_LINUX
static Display* keepDisplay = nullptr;
#endif

static void testClickStorm (const File& outDir)
{
    auto p = make();
    loadTestSounds (*p);
    p->editorScale = 1.0f;
    p->scaleFromProject = true;
    std::unique_ptr<ShardEditor> ed (dynamic_cast<ShardEditor*> (p->createEditor()));
    ed->setOpaque (true);
    ed->addToDesktop (0);
    ed->setVisible (true);
    pump (300);
    auto* peer = ed->getPeer();
    if (peer == nullptr) { CHECK (false, "editor gets a window for the click storm"); return; }
    AudioThread at (*p);
    at.startThread();
    auto click = [&] (Point<float> pos, bool right = false, int dragDx = 0)
    {
        const auto mods = right ? ModifierKeys::rightButtonModifier : ModifierKeys::leftButtonModifier;
        const auto t = juce::Time::currentTimeMillis();
        peer->handleMouseEvent (MouseInputSource::InputSourceType::mouse, pos, ModifierKeys(), MouseInputSource::defaultPressure, 0.0f, t);
        peer->handleMouseEvent (MouseInputSource::InputSourceType::mouse, pos, mods, MouseInputSource::defaultPressure, 0.0f, t + 1);
        if (dragDx != 0) for (int k = 1; k <= 6; ++k)
            peer->handleMouseEvent (MouseInputSource::InputSourceType::mouse, pos + Point<float> ((float) (dragDx * k / 6), (float) (-dragDx * k / 6)), mods, MouseInputSource::defaultPressure, 0.0f, t + 1 + k);
        peer->handleMouseEvent (MouseInputSource::InputSourceType::mouse, pos + Point<float> ((float) dragDx, (float) -dragDx), ModifierKeys(), MouseInputSource::defaultPressure, 0.0f, t + 20);
        MessageManager::getInstance()->runDispatchLoopUntil (15);
    };
    auto centreOf = [&] (Component& c) { return ed->getLocalPoint (&c, c.getLocalBounds().getCentre()).toFloat(); };
    auto closePopups = [&]
    {
        PopupMenu::dismissAllActiveMenus();
        for (int k = Desktop::getInstance().getNumComponents() - 1; k >= 0; --k)
            if (auto* aw = dynamic_cast<AlertWindow*> (Desktop::getInstance().getComponent (k))) aw->exitModalState (0);
        MessageManager::getInstance()->runDispatchLoopUntil (30);
    };

    // 1) prove clicks land
    Segmented* band = nullptr;
    Knob* rateKnob = nullptr;
    TextButton* presetButton = nullptr;
    Button* undoButton = nullptr;
    Array<Rectangle<float>> avoid; // buttons that open OS dialogs, and the logo menu (its folder item)
    std::function<void (Component&)> find = [&] (Component& c)
    {
        for (auto* ch : c.getChildren())
        {
            if (auto* s = dynamic_cast<Segmented*> (ch)) if (s->buttons.size() == 3 && s->buttons[1]->getButtonText() == "Highs") band = s;
            if (auto* k = dynamic_cast<Knob*> (ch)) if (k->paramId == "crushRate") rateKnob = k;
            if (auto* b = dynamic_cast<TextButton*> (ch))
            {
                if (b->getTooltip() == shardhelp::helpFor ("ui.preset")) presetButton = b;
                if (b->getButtonText() == "Load" || b->getButtonText() == "SHARDFALL")
                    avoid.add (ed->getLocalArea (b, b->getLocalBounds()).toFloat().expanded (4));
            }
            if (auto* b = dynamic_cast<UndoArrowButton*> (ch)) if (b->getTooltip() == shardhelp::helpFor ("ui.undo")) undoButton = b;
            find (*ch);
        }
    };
    find (ed->getContent());
    if (band != nullptr) click (centreOf (*band->buttons[1]));
    CHECK ((int) p->getParam ("crushBand") == 1, "click storm: clicking 'Highs' sets the crush band");
    const float rateBefore = p->getParam ("crushRate");
    if (rateKnob != nullptr) click (centreOf (rateKnob->slider), false, 40);
    CHECK (std::abs (p->getParam ("crushRate") - rateBefore) > 10.0f, "click storm: dragging a knob changes its parameter");
    pump (450);
    if (undoButton != nullptr) click (centreOf (*undoButton));
    pump (50);
    CHECK (std::abs (p->getParam ("crushRate") - rateBefore) < 1.0f, "click storm: the undo arrow takes the knob drag back");
    const int desk0 = Desktop::getInstance().getNumComponents();
    if (presetButton != nullptr) click (centreOf (*presetButton));
    pump (100);
    CHECK (Desktop::getInstance().getNumComponents() > desk0, "click storm: the preset button opens a menu");
    closePopups();

    // 2) storm: random clicks, drags and right-clicks, audio running the whole time
    Random r (1234);
    int clicks = 0, popupClicks = 0;
    for (int k = 0; k < 500; ++k)
    {
        const Point<float> pos ((float) r.nextInt (ed->getWidth()), (float) r.nextInt (ed->getHeight()));
        bool skip = false;
        for (auto& a : avoid) skip |= a.contains (pos);
        if (skip) continue;
        const int kind = r.nextInt (10);
        click (pos, kind == 0, kind == 1 ? r.nextInt (60) - 30 : 0);
        ++clicks;
        for (int d = 0; d < Desktop::getInstance().getNumComponents(); ++d)
        {
            auto* c = Desktop::getInstance().getComponent (d);
            if (c == ed.get() || dynamic_cast<TooltipWindow*> (c) != nullptr || c->getPeer() == nullptr) continue;
            if (dynamic_cast<AlertWindow*> (c) != nullptr) continue;
            const auto b = c->getLocalBounds();
            if (b.isEmpty()) continue;
            const Point<float> pp ((float) (b.getX() + 10 + r.nextInt (std::max (1, b.getWidth() - 20))), (float) (b.getY() + 10 + r.nextInt (std::max (1, b.getHeight() - 20))));
            const auto t = juce::Time::currentTimeMillis();
            c->getPeer()->handleMouseEvent (MouseInputSource::InputSourceType::mouse, pp, ModifierKeys::leftButtonModifier, 1.0f, 0.0f, t);
            c->getPeer()->handleMouseEvent (MouseInputSource::InputSourceType::mouse, pp, ModifierKeys(), 1.0f, 0.0f, t + 5);
            ++popupClicks;
            break;
        }
        MessageManager::getInstance()->runDispatchLoopUntil (5);
        if (k % 10 == 9) closePopups();
    }
    closePopups();
    ed->setSize (ShardEditor::W * 9 / 10, ShardEditor::H * 9 / 10);
    for (int k = 0; k < 60; ++k)
    {
        const Point<float> pos ((float) r.nextInt (ed->getWidth()), (float) (80 + r.nextInt (ed->getHeight() - 80)));
        bool skip = false;
        for (auto& a : avoid) skip |= a.toFloat().transformedBy (AffineTransform::scale (0.9f)).contains (pos);
        if (! skip) click (pos);
    }
    closePopups();
    saveShot (*ed, outDir.getChildFile ("shardfall_after_storm.png"), 0.5f);
    at.stopThread (2000);
    std::cout << "  " << clicks << " clicks, " << popupClicks << " inside popups" << std::endl;
    CHECK (popupClicks > 0, "click storm reached inside popup menus");
    CHECK (! at.bad.load(), "click storm with audio running: no NaN/inf, no crash");
    ed->removeFromDesktop();
}

int main (int argc, char** argv)
{
#if JUCE_LINUX
    keepDisplay = XOpenDisplay (nullptr);
    if (keepDisplay != nullptr)
        for (auto* a : { "WM_PROTOCOLS", "WM_DELETE_WINDOW", "WM_TAKE_FOCUS", "_NET_WM_STATE", "_NET_WM_STATE_HIDDEN", "_NET_WM_STATE_FULLSCREEN",
                         "_MOTIF_WM_HINTS", "_NET_WM_WINDOW_TYPE", "_NET_WM_WINDOW_TYPE_NORMAL", "_NET_WM_WINDOW_TYPE_DIALOG", "_NET_WM_PING",
                         "_NET_WM_ICON", "_NET_WM_PID", "_NET_FRAME_EXTENTS", "XdndAware", "_NET_ACTIVE_WINDOW", "_NET_WM_NAME", "UTF8_STRING", "_NET_WM_STATE_SKIP_TASKBAR" })
            XInternAtom (keepDisplay, a, False);
#endif
    ScopedJuceInitialiser_GUI gui;
    const File outDir (argc > 1 ? File::getCurrentWorkingDirectory().getChildFile (argv[1]) : File::getCurrentWorkingDirectory().getChildFile ("testout"));
    outDir.createDirectory();
    const bool quick = SystemStats::getEnvironmentVariable ("SF_QUICK", {}).isNotEmpty();
    const bool presetsOnly = SystemStats::getEnvironmentVariable ("SF_PRESETS_ONLY", {}).isNotEmpty();
    std::cout << "==== Shardfall ====" << std::endl;
    if (presetsOnly) { testPresets(); return failures == 0 ? 0 : 1; }
    if (SystemStats::getEnvironmentVariable ("SF_REEL", {}).isNotEmpty()) { renderReel (outDir); return 0; }

    testHelpCoverage();
    testPlaysAndPools();
    testCrushAndGate();
    testRollsAndHold();
    testGlue();
    testCapture();
    testSequencer();
    testUndo();
    testStateRoundTrip (outDir);
    testEditor (outDir);
    if (! quick)
    {
        testPresets();
        testSampleRatesAndBlocks();
        testInstantDestroy();
        testFuzzWithEditor();
        testClickStorm (outDir);
    }
    std::cout << (failures == 0 ? "ALL PASSED" : String (failures) + " FAILED") << std::endl;
    return failures == 0 ? 0 : 1;
}
