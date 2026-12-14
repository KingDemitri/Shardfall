#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cstring>

// ================================================================ settings shared by all instances
namespace
{
juce::CriticalSection settingsLock;
juce::PropertiesFile& settingsFile()
{
    static juce::PropertiesFile f (ShardSettings::folder().getChildFile ("settings.xml"),
                                   [] { juce::PropertiesFile::Options o; o.storageFormat = juce::PropertiesFile::storeAsXML; o.millisecondsBeforeSaving = 0; return o; }());
    return f;
}
const char* presetExt() { return ".shard"; }

uint64_t fnv (const void* data, size_t n)
{
    uint64_t h = 1469598103934665603ull;
    auto* p = static_cast<const uint8_t*> (data);
    for (size_t i = 0; i < n; ++i) h = (h ^ p[i]) * 1099511628211ull;
    return h;
}
} // namespace

namespace ShardSettings
{
juce::File folder() { return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Shardfall"); }
juce::File presetsFolder() { auto f = folder().getChildFile ("Presets"); f.createDirectory(); return f; }
bool helpTips() { const juce::ScopedLock l (settingsLock); return settingsFile().getBoolValue ("helpTips", true); }
void setHelpTips (bool b) { const juce::ScopedLock l (settingsLock); settingsFile().setValue ("helpTips", b); }
bool hasDefaultScale() { const juce::ScopedLock l (settingsLock); return settingsFile().containsKey ("defaultScale"); }
float defaultScale() { const juce::ScopedLock l (settingsLock); return (float) juce::jlimit (0.6, 1.5, settingsFile().getDoubleValue ("defaultScale", 1.0)); }
void setDefaultScale (float s) { const juce::ScopedLock l (settingsLock); settingsFile().setValue ("defaultScale", s); }
} // namespace ShardSettings

// ================================================================ parameters
static juce::AudioProcessorValueTreeState::ParameterLayout makeLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    for (auto& d : shard::paramTable())
    {
        const juce::ParameterID pid { d.id, 1 };
        if (d.kind == ParamDef::Choice)
            layout.add (std::make_unique<juce::AudioParameterChoice> (pid, d.name, d.choices, (int) d.def));
        else
        {
            juce::NormalisableRange<float> r (d.lo, d.hi);
            if (d.centre > 0) r.setSkewForCentre (d.centre);
            layout.add (std::make_unique<juce::AudioParameterFloat> (pid, d.name, r, d.def, juce::AudioParameterFloatAttributes().withLabel (d.unit)));
        }
    }
    return layout;
}

ShardProcessor::ShardProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Capture In", juce::AudioChannelSet::stereo(), false)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", makeLayout())
{
    for (auto& d : shard::paramTable())
    {
        defs.push_back (&d);
        raw.push_back (apvts.getRawParameterValue (d.id));
    }
    const char* seqIds[] = { "seqOn", "seqLength", "seqMutate", "seqSwap", "seqRatchets", "seqRepeats", "seqNote" };
    for (int i = 0; i < 7; ++i) seqRaw[i] = apvts.getRawParameterValue (seqIds[i]);
    formats.registerBasicFormats();
    editorScale = ShardSettings::defaultScale(); // a saved project overrides this
    loadStarterPattern (0);
    setPools (std::make_shared<sf::PoolSet>());
    startTimer (100); // undo history, capture
}

ShardProcessor::~ShardProcessor()
{
    *alive = false;
    stopTimer();
}

bool ShardProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto out = l.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::stereo() && out != juce::AudioChannelSet::mono()) return false;
    const auto in = l.getMainInputChannelSet();
    return in.isDisabled() || in == juce::AudioChannelSet::stereo() || in == juce::AudioChannelSet::mono();
}

void ShardProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    sr = sampleRate;
    engine.prepare (sampleRate, std::min (std::max (32, samplesPerBlock), 2048));
    sequencer.reset();
    patternDirty = true;
    captureState = capIdle;
    const juce::SpinLock::ScopedLockType l (poolLock);
    if (pendingPools != nullptr) engine.setPools (pendingPools);
    poolsDirty = false;
}

sf::Params ShardProcessor::snapshotParams() const
{
    sf::Params p;
    for (size_t i = 0; i < defs.size(); ++i) defs[i]->apply (p, raw[i]->load());
    return p;
}

void ShardProcessor::playUiNote (int note, bool on)
{
    int s1, z1, s2, z2;
    uiNoteFifo.prepareToWrite (1, s1, z1, s2, z2);
    if (z1 > 0) uiNotes[(size_t) s1] = { note, on };
    else if (z2 > 0) uiNotes[(size_t) s2] = { note, on };
    uiNoteFifo.finishedWrite (z1 + z2);
}

// ================================================================ audio
void ShardProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals nd;
    const int n = buffer.getNumSamples();
    if (n <= 0) return;
    for (size_t i = 0; i < defs.size(); ++i) defs[i]->apply (params, raw[i]->load());

    if (poolsDirty.load())
    {
        const juce::SpinLock::ScopedTryLockType l (poolLock);
        if (l.isLocked()) { engine.setPools (pendingPools); poolsDirty = false; }
    }

    float bpm = 120.0f;
    double ppq = 0.0;
    bool playing = false, havePpq = false;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            if (auto b = pos->getBpm()) bpm = (float) juce::jlimit (20.0, 400.0, *b);
            if (auto q = pos->getPpqPosition()) { ppq = *q; havePpq = true; }
            playing = pos->getIsPlaying();
        }
    lastBpm = bpm;

    // the sequencer: which steps start in this block
    if (patternDirty.load())
    {
        const juce::SpinLock::ScopedTryLockType l (patternLock);
        if (l.isLocked()) { sequencer.setPattern (pendingPattern); patternDirty = false; }
    }
    sf::SeqSettings seqSet;
    seqSet.on = seqRaw[0]->load() > 0.5f;
    seqSet.length = 16 << juce::jlimit (0, 2, (int) std::lround (seqRaw[1]->load()));
    seqSet.mutate = seqRaw[2]->load() / 100.0f;
    seqSet.swap = seqRaw[3]->load() / 100.0f;
    seqSet.ratchets = seqRaw[4]->load();
    seqSet.allowRepeats = seqRaw[5]->load() > 0.5f;
    seqSet.note = 60 + (int) std::lround (seqRaw[6]->load());
    const int numSeq = sequencer.process (ppq, bpm / 60.0 / sr, n, playing && havePpq, seqSet, seqEvents.data());
    seqStep = sequencer.currentStep();
    {
        const auto& pl = sequencer.realisedSteps();
        uint64_t lo = 0, hi = 0;
        for (int k = 0; k < 32; ++k) { lo |= (uint64_t) pl[(size_t) k] << k; hi |= (uint64_t) pl[(size_t) (k + 32)] << k; }
        seqPlayedLo = lo; seqPlayedHi = hi;
    }

    // capture: start, and take the input before the output overwrites it
    if (captureState.load() == capArmed)
    {
        const int want = juce::jlimit (256, capBuf.getNumSamples(), (int) (capBeats.load() * 60.0f / bpm * (float) sr));
        capWanted = want;
        capWritten = 0;
        captureState = capRecording;
    }
    const bool recording = captureState.load() == capRecording;
    auto writeCapture = [this, n] (const float* l, const float* r)
    {
        const int w = capWritten.load(), m = std::min (n, capWanted.load() - w);
        if (m <= 0) return;
        capBuf.copyFrom (0, w, l, m);
        capBuf.copyFrom (1, w, r, m);
        capWritten = w + m;
        if (w + m >= capWanted.load()) captureState = capDone;
    };
    if (recording && capSourceAudio.load() == 0)
    {
        const auto in = getBusBuffer (buffer, true, 0);
        if (in.getNumChannels() > 0) writeCapture (in.getReadPointer (0), in.getReadPointer (std::min (1, in.getNumChannels() - 1)));
        else
        {
            // no input connected: record silence so the capture still finishes
            const int w = capWritten.load(), m = std::min (n, capWanted.load() - w);
            if (m > 0) { capBuf.clear (0, w, m); capBuf.clear (1, w, m); capWritten = w + m; }
            if (capWritten.load() >= capWanted.load()) captureState = capDone;
        }
    }

    const int numCh = buffer.getNumChannels();
    float* L = buffer.getWritePointer (0);
    float* R = numCh > 1 ? buffer.getWritePointer (1) : L;

    int pos = 0;
    auto renderTo = [&] (int end)
    {
        if (end > pos)
        {
            if (R == L)
            {
                // mono output: render the left channel only, through a scratch right channel
                for (int s = pos; s < end; s += 256)
                {
                    float tmp[256];
                    const int m = std::min (256, end - s);
                    engine.process (L + s, tmp, m, params, bpm);
                    for (int i = 0; i < m; ++i) L[s + i] = 0.5f * (L[s + i] + tmp[i]);
                }
            }
            else engine.process (L + pos, R + pos, end - pos, params, bpm);
        }
        pos = end;
    };
    auto hit = [&] (int note, float vel)
    {
        engine.noteOn (note, vel, params, bpm);
        for (int l = 0; l < sf::kLayers; ++l) if (params.layer[l].on) ++hitFlash[l];
    };
    auto seqHit = [&] (const sf::SeqEvent& e)
    {
        if (e.ratchet && params.rollCount == 0)
        {
            sf::Params r = params; // a short 3-hit stutter on 1/32s
            r.rollCount = 2; r.rollDiv = 2; r.rollScatter = 0.0f; r.rollPitch = 0.0f; r.rollFade = 0.2f;
            engine.noteOn (e.note, e.velocity, r, bpm, e.picks);
        }
        else engine.noteOn (e.note, e.velocity, params, bpm, e.picks);
        for (int l = 0; l < sf::kLayers; ++l) if (params.layer[l].on) ++hitFlash[l];
    };
    int nextSeq = 0;
    {   // clicks on the editor's audition button
        int s1, z1, s2, z2;
        uiNoteFifo.prepareToRead (uiNoteFifo.getNumReady(), s1, z1, s2, z2);
        for (int i = 0; i < z1 + z2; ++i)
        {
            const auto& e = uiNotes[(size_t) (i < z1 ? s1 + i : s2 + i - z1)];
            if (e.second) hit (e.first, 0.85f); else engine.noteOff (e.first);
        }
        uiNoteFifo.finishedRead (z1 + z2);
    }
    for (const auto m : midi)
    {
        const auto msg = m.getMessage();
        while (nextSeq < numSeq && seqEvents[(size_t) nextSeq].offset <= m.samplePosition)
        {
            renderTo (juce::jlimit (pos, n, seqEvents[(size_t) nextSeq].offset));
            seqHit (seqEvents[(size_t) nextSeq++]);
        }
        renderTo (juce::jlimit (pos, n, m.samplePosition));
        if (msg.isNoteOn()) hit (msg.getNoteNumber(), msg.getFloatVelocity());
        else if (msg.isNoteOff()) engine.noteOff (msg.getNoteNumber());
        else if (msg.isAllNotesOff() || msg.isAllSoundOff()) engine.allNotesOff();
    }
    while (nextSeq < numSeq)
    {
        renderTo (juce::jlimit (pos, n, seqEvents[(size_t) nextSeq].offset));
        seqHit (seqEvents[(size_t) nextSeq++]);
    }
    renderTo (n);
    midi.clear();
    for (int ch = 2; ch < numCh; ++ch) buffer.clear (ch, 0, n);

    if (recording && capSourceAudio.load() == 1 && captureState.load() == capRecording) writeCapture (L, R);
    tailSec = engine.tailSeconds (params, bpm);
}

// ================================================================ parameters by id
void ShardProcessor::setParam (const juce::String& id, float plainValue)
{
    if (auto* p = apvts.getParameter (id))
        p->setValueNotifyingHost (p->convertTo0to1 (plainValue));
}

float ShardProcessor::getParam (const juce::String& id) const
{
    if (auto* v = apvts.getRawParameterValue (id)) return v->load();
    return 0.0f;
}

// ================================================================ pools
bool ShardProcessor::isAudioFile (const juce::File& f)
{
    return f.hasFileExtension ("wav;aif;aiff;flac;mp3;ogg");
}

void ShardProcessor::setPools (std::shared_ptr<sf::PoolSet> p)
{
    {
        const juce::ScopedLock l (stateLock);
        p->generation = nextGeneration++;
        pools = p;
        keep.push_back (p);
    }
    {
        const juce::SpinLock::ScopedLockType l (poolLock);
        pendingPools = p.get();
        poolsDirty = true;
    }
    ++stateVersion;
    collectGarbage();
}

sf::PoolPtr ShardProcessor::currentPools() const
{
    const juce::ScopedLock l (stateLock);
    return pools;
}

int ShardProcessor::poolSize (int layer) const
{
    auto p = currentPools();
    return p ? (int) p->layer[(size_t) juce::jlimit (0, 3, layer)].size() : 0;
}

juce::StringArray ShardProcessor::poolNames (int layer) const
{
    juce::StringArray s;
    if (auto p = currentPools())
        for (auto& smp : p->layer[(size_t) juce::jlimit (0, 3, layer)]) s.add (juce::String (smp->name));
    return s;
}

void ShardProcessor::collectGarbage()
{
    const juce::ScopedLock l (stateLock);
    const uint64_t oldest = engine.oldestGenerationInUse();
    const juce::SpinLock::ScopedLockType pl (poolLock);
    keep.erase (std::remove_if (keep.begin(), keep.end(), [&] (const sf::PoolPtr& s)
                                {
                                    return s != pools && s.get() != pendingPools && s->generation < oldest && s.use_count() <= 1;
                                }),
                keep.end());
    // forget FLAC copies and decode records of sounds that no longer exist anywhere
    for (auto it = flacOf.begin(); it != flacOf.end();) it = it->second.owner.expired() ? flacOf.erase (it) : std::next (it);
    for (auto it = byFlacHash.begin(); it != byFlacHash.end();) it = it->second.expired() ? byFlacHash.erase (it) : std::next (it);
}

std::shared_ptr<sf::Sample> ShardProcessor::readFile (const juce::File& f, juce::String& error) const
{
    std::unique_ptr<juce::AudioFormatReader> r (const_cast<juce::AudioFormatManager&> (formats).createReaderFor (f));
    if (r == nullptr) { error = "Can't read " + f.getFileName(); return nullptr; }
    const double sec = (double) r->lengthInSamples / r->sampleRate;
    if (sec > sf::kMaxSampleSec) { error = f.getFileName() + " is longer than 30 seconds"; return nullptr; }
    if (r->lengthInSamples < 16) { error = f.getFileName() + " is too short"; return nullptr; }
    juce::AudioBuffer<float> b ((int) std::min (2u, std::max (1u, r->numChannels)), (int) r->lengthInSamples);
    r->read (&b, 0, (int) r->lengthInSamples, 0, true, b.getNumChannels() > 1);
    auto s = std::make_shared<sf::Sample>();
    s->sampleRate = r->sampleRate;
    s->l.assign (b.getReadPointer (0), b.getReadPointer (0) + b.getNumSamples());
    if (b.getNumChannels() > 1) s->r.assign (b.getReadPointer (1), b.getReadPointer (1) + b.getNumSamples());
    s->name = f.getFileNameWithoutExtension().toStdString();
    s->path = f.getFullPathName().toStdString();
    if (! sf::prepareSample (*s)) { error = f.getFileName() + " is silent"; return nullptr; }
    return s;
}

juce::String ShardProcessor::addFiles (int layer, const juce::Array<juce::File>& items)
{
    juce::Array<juce::File> files;
    for (auto& f : items)
    {
        if (f.isDirectory())
        {
            auto found = f.findChildFiles (juce::File::findFiles, true, "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg");
            found.sort();
            files.addArray (found);
        }
        else if (isAudioFile (f)) files.add (f);
    }
    std::vector<std::shared_ptr<sf::Sample>> got;
    juce::String firstError;
    int failed = 0;
    for (auto& f : files)
    {
        if ((int) got.size() + poolSize (layer) >= sf::kMaxPool) break;
        juce::String err;
        if (auto s = readFile (f, err)) got.push_back (s);
        else { ++failed; if (firstError.isEmpty()) firstError = err; }
    }
    const int n = (int) got.size();
    addPrepared (layer, std::move (got));
    juce::String msg = n == 0 ? juce::String ("No sounds added") : "Added " + juce::String (n) + (n == 1 ? " sound to " : " sounds to ") + sf::layerName (layer);
    if (failed > 0) msg << " (" << failed << " skipped: " << firstError << ")";
    if (poolSize (layer) >= sf::kMaxPool) msg << " (pool full: " << sf::kMaxPool << " max)";
    return msg;
}

bool ShardProcessor::addBuffer (int layer, const juce::AudioBuffer<float>& b, double sampleRate, const juce::String& name, const juce::String& path)
{
    if (b.getNumSamples() < 16 || sampleRate < 1000.0) return false;
    auto s = std::make_shared<sf::Sample>();
    s->sampleRate = sampleRate;
    s->l.assign (b.getReadPointer (0), b.getReadPointer (0) + b.getNumSamples());
    if (b.getNumChannels() > 1) s->r.assign (b.getReadPointer (1), b.getReadPointer (1) + b.getNumSamples());
    s->name = name.toStdString();
    s->path = path.toStdString();
    if (! sf::prepareSample (*s)) return false;
    addPrepared (layer, { s });
    return true;
}

void ShardProcessor::addPrepared (int layer, std::vector<std::shared_ptr<sf::Sample>> items)
{
    if (items.empty()) return;
    layer = juce::jlimit (0, 3, layer);
    auto cur = currentPools();
    auto next = std::make_shared<sf::PoolSet> (*cur);
    auto& v = next->layer[(size_t) layer];
    for (auto& s : items) if ((int) v.size() < sf::kMaxPool) v.push_back (s);
    setPools (next);
}

void ShardProcessor::clearLayer (int layer)
{
    auto next = std::make_shared<sf::PoolSet> (*currentPools());
    next->layer[(size_t) juce::jlimit (0, 3, layer)].clear();
    setPools (next);
}

void ShardProcessor::removeSample (int layer, int index)
{
    auto next = std::make_shared<sf::PoolSet> (*currentPools());
    auto& v = next->layer[(size_t) juce::jlimit (0, 3, layer)];
    if (index < 0 || index >= (int) v.size()) return;
    v.erase (v.begin() + index);
    setPools (next);
}

int ShardProcessor::sliceSample (int layer, int index)
{
    auto cur = currentPools();
    const auto& v = cur->layer[(size_t) juce::jlimit (0, 3, layer)];
    if (index < 0 || index >= (int) v.size()) return 0;
    auto pieces = sf::sliceAtHits (*v[(size_t) index]);
    if (pieces.size() < 2) return 0;
    auto next = std::make_shared<sf::PoolSet> (*cur);
    auto& nv = next->layer[(size_t) juce::jlimit (0, 3, layer)];
    nv.erase (nv.begin() + index);
    int added = 0;
    for (auto& p : pieces) if ((int) nv.size() < sf::kMaxPool) { nv.insert (nv.begin() + index + added, p); ++added; }
    setPools (next);
    return added;
}

// ================================================================ capture
juce::StringArray ShardProcessor::captureLengths() { return { "1 beat", "2 beats", "1 bar", "2 bars", "4 bars" }; }

void ShardProcessor::armCapture()
{
    if (captureState.load() != capIdle) return;
    static const float beats[] = { 1.0f, 2.0f, 4.0f, 8.0f, 16.0f };
    capBeats = beats[juce::jlimit (0, 4, capLength)];
    capSourceAudio = capSource;
    const int need = (int) (sr * 30.0);
    if (capBuf.getNumSamples() < need || std::abs (capRate - sr) > 1.0) capBuf.setSize (2, need, false, true, false);
    capRate = sr;
    captureState = capArmed;
}

float ShardProcessor::captureProgress() const
{
    const int w = capWanted.load();
    return w > 0 ? juce::jlimit (0.0f, 1.0f, (float) capWritten.load() / (float) w) : 0.0f;
}

void ShardProcessor::finishCapture()
{
    const int n = capWritten.load();
    auto s = std::make_shared<sf::Sample>();
    s->sampleRate = capRate;
    s->l.assign (capBuf.getReadPointer (0), capBuf.getReadPointer (0) + n);
    s->r.assign (capBuf.getReadPointer (1), capBuf.getReadPointer (1) + n);
    static int counter = 0;
    s->name = "Capture " + std::to_string (++counter);
    captureState = capIdle;
    if (! sf::prepareSample (*s)) { postMessage ("Capture was silent: nothing added"); return; }
    std::vector<std::shared_ptr<sf::Sample>> items;
    if (capSlice)
    {
        auto pieces = sf::sliceAtHits (*s);
        if (pieces.size() >= 2) items = std::move (pieces);
    }
    if (items.empty()) items.push_back (s);
    const int count = (int) items.size();
    noteUserActivity();
    addPrepared (capTarget, std::move (items));
    postMessage ("Captured into " + juce::String (sf::layerName (capTarget)) + (count > 1 ? ": " + juce::String (count) + " slices" : juce::String()));
}

void ShardProcessor::postMessage (const juce::String& s)
{
    const juce::ScopedLock l (messageLock);
    pendingMessage = s;
}

juce::String ShardProcessor::takeMessage()
{
    const juce::ScopedLock l (messageLock);
    auto s = pendingMessage;
    pendingMessage.clear();
    return s;
}

// ================================================================ sequencer pattern
sf::SeqPattern ShardProcessor::getPattern() const
{
    const juce::ScopedLock l (stateLock);
    return pattern;
}

void ShardProcessor::setPattern (const sf::SeqPattern& p)
{
    {
        const juce::ScopedLock l (stateLock);
        pattern = p;
    }
    {
        const juce::SpinLock::ScopedLockType l (patternLock);
        pendingPattern = p;
        patternDirty = true;
    }
    ++stateVersion;
}

juce::StringArray ShardProcessor::starterPatternNames() { return { "Saint", "Split Matter", "Taste of Metal", "Vessel (96 BPM)", "Native Sketches" }; }

void ShardProcessor::loadStarterPattern (int index)
{
    // how often each 1/16 step had a hit in these tracks (measured, 8-bar local grid fits).
    // Step 1 reads low because the kick lives below the band the onsets were measured in.
    static const float density[5][16] = {
        { .08f, .56f, .49f, .83f, .22f, .46f, .22f, .78f, .85f, .85f, .69f, .93f, .42f, .58f, .49f, .58f },
        { .30f, .51f, .63f, .69f, .71f, .61f, .50f, .46f, .50f, .56f, .53f, .53f, .73f, .76f, .79f, .71f },
        { .31f, .91f, .38f, .94f, .46f, .94f, .49f, .94f, .45f, .94f, .53f, .94f, .50f, .83f, .34f, .91f },
        { .52f, .94f, .88f, .83f, .90f, 1.0f, .67f, .73f, .65f, .88f, .85f, .60f, .90f, .92f, .69f, .81f },
        { .27f, .62f, .51f, .78f, .30f, .41f, .46f, .68f, .49f, .54f, .32f, .65f, .49f, .54f, .43f, .65f } };
    const int n = starterPatternNames().size();
    sf::SeqPattern p;
    juce::Random r;
    for (int k = 0; k < sf::kMaxSteps; ++k)
    {
        auto& st = p.steps[(size_t) k];
        // a few sounds shared across steps, as the tracks reuse their sources
        st.seed = sf::Sequencer::mixSeed ((uint32_t) (index * 31 + 1), (uint32_t) (k % 16) % 5);
        if (index >= 0 && index < n)
        {
            const float d = density[index][k % 16];
            const float on = index == 3 ? 0.8f : 0.55f; // Vessel is busy everywhere: only its strongest steps are written
            st.on = d >= on;
            st.chance = juce::jlimit (0.5f, 1.0f, d / 0.85f);
            st.level = juce::jlimit (0.45f, 1.0f, 0.4f + 0.6f * d);
        }
        else if (index == n + 1)
        {
            st.on = r.nextFloat() < 0.5f;
            st.level = 0.5f + 0.5f * r.nextFloat();
            st.seed = (uint32_t) r.nextInt();
        }
    }
    setPattern (p);
}

// ================================================================ presets
const std::vector<ShardProcessor::FactoryPreset>& ShardProcessor::factoryPresets()
{
    // values are plain parameter values, applied on top of the defaults. Presets never touch your sounds.
    // outGain trims level-match every preset to about -16 dB RMS while playing, measured on the user's own sounds.
    static const std::vector<FactoryPreset> all = {
        { "Start", "Init", {} },
        { "SRA", "Saint Crunch", { { "outGain", -3.5f }, { "crushRate", 18400 }, { "crushDrift", 15 }, { "front", 160 }, { "tailLevel", -8 }, { "tailDecay", 4 },
                                   { "metalMix", 35 }, { "metalType", 0 }, { "gateOn", 1 }, { "gateDiv", 10 } } },
        { "SRA", "Split Matter Glow", { { "crushRate", 11900 }, { "crushBits", 12 }, { "crushDrift", 40 }, { "metalType", 3 }, { "metalMix", 30 },
                                        { "front", 50 }, { "tailLevel", -14 }, { "tailDecay", 1.2f }, { "gateOn", 1 }, { "gateDiv", 6 }, { "widthHi", 150 } } },
        { "SRA", "Taste of Metal", { { "outGain", -3.0f }, { "crushRate", 18500 }, { "crushDrift", 0 }, { "metalType", 5 }, { "metalMix", 40 }, { "rollCount", 1 },
                                     { "rollDiv", 4 }, { "rollScatter", 0 }, { "gateOn", 1 }, { "gateDiv", 7 }, { "widthLo", 40 }, { "widthHi", 60 }, { "spread", 0 } } },
        { "SRA", "Vessel Roll", { { "outGain", -3.5f }, { "rollCount", 5 }, { "rollDiv", 2 }, { "rollScatter", 50 }, { "rollPitch", -5 }, { "rollCrush", -50 },
                                  { "crushRate", 22000 }, { "crushSmooth", 1 }, { "front", 30 }, { "tailLevel", -14 }, { "gateOn", 1 }, { "gateDiv", 7 } } },
        { "SRA", "Shadow Hold", { { "outGain", 1.5f }, { "holdOn", 1 }, { "holdChop", 4 }, { "holdDuty", 80 }, { "holdStep", 60 }, { "holdLoop", 400 }, { "crushRate", 14800 },
                                  { "glueTail", 70 }, { "release", 150 }, { "widthHi", 160 } } },
        { "Kingdom Hearts", "Keyblade Clang", { { "outGain", -1.5f }, { "metalType", 5 }, { "metalMix", 50 }, { "metalBright", 80 }, { "metalDecay", 1.6f }, { "sh_level", -6 },
                                                { "crushRate", 20000 }, { "crushSmooth", 1 }, { "crushDrift", 10 }, { "spread", 40 }, { "tailDecay", 2 } } },
        { "Kingdom Hearts", "Save Point", { { "outGain", 0.5f }, { "sh_level", -2 }, { "tr_level", -12 }, { "bo_level", -14 }, { "metalType", 1 }, { "metalMix", 30 },
                                            { "metalDecay", 3 }, { "crushOn", 0 }, { "widthHi", 170 }, { "glueTail", 50 }, { "tailLevel", -6 },
                                            { "tailDecay", 4 }, { "front", 120 } } },
        { "Kingdom Hearts", "Cure Sparkle", { { "outGain", 0.5f }, { "rollCount", 6 }, { "rollDiv", 1 }, { "rollPitch", 12 }, { "rollFade", 60 }, { "rollScatter", 10 },
                                              { "metalType", 3 }, { "metalMix", 30 }, { "sh_level", -3 }, { "bo_level", -18 }, { "crushRate", 24000 },
                                              { "crushSmooth", 1 } } },
        { "Kingdom Hearts", "Heartless Hit", { { "outGain", -2.0f }, { "bo_level", 0 }, { "metalType", 0 }, { "metalMix", 45 }, { "metalTune", -12 }, { "crushRate", 8000 },
                                               { "crushBits", 8 }, { "crushDrive", 50 }, { "gateOn", 1 }, { "gateDiv", 4 }, { "sh_on", 0 } } },
        { "Mangle", "Glass Rain", { { "outGain", -5.0f }, { "rollCount", 12 }, { "rollDiv", 0 }, { "rollScatter", 70 }, { "rollPitch", 7 }, { "rollDrift", 60 },
                                    { "crushDrift", 80 }, { "metalType", 3 }, { "sh_level", -4 } } },
        { "Mangle", "Old Sampler", { { "outGain", 4.0f }, { "crushRate", 26040 }, { "crushBits", 12 }, { "crushSmooth", 1 }, { "crushDrift", 0 }, { "metalMix", 0 }, { "glueHits", 30 } } },
        { "Mangle", "Crushed Lows", { { "outGain", 2.5f }, { "crushBand", 2 }, { "crushRate", 4000 }, { "crushXover", 300 }, { "crushDrive", 40 }, { "metalMix", 10 } } },
        { "Mangle", "Wide Shards", { { "outGain", -3.0f }, { "widthHi", 200 }, { "widthLo", 120 }, { "spread", 100 }, { "glueHits", 30 }, { "rollCount", 2 }, { "rollDiv", 4 } } },
        { "Mangle", "Reverse Swell", { { "outGain", -1.5f }, { "ta_rev", 1 }, { "sh_rev", 1 }, { "tr_on", 0 }, { "tailLevel", 0 }, { "front", 300 }, { "glueTail", 80 } } },
    };
    return all;
}

void ShardProcessor::resetToDefaults (bool includeSequencer)
{
    for (auto& d : shard::paramTable())
        if (includeSequencer || ! d.id.startsWith ("seq")) setParam (d.id, d.def);
}

void ShardProcessor::applyFactoryPreset (int i)
{
    const auto& all = factoryPresets();
    if (i < 0 || i >= (int) all.size()) return;
    resetToDefaults (false); // presets change the sound, not the sequencer
    for (auto& kv : all[(size_t) i].values) setParam (kv.first, kv.second);
    setPresetInfo (all[(size_t) i].name, i);
}

bool ShardProcessor::saveUserPreset (const juce::String& name)
{
    const auto clean = juce::File::createLegalFileName (name.trim()).replace ("&", "and").replace ("/", "-");
    if (clean.isEmpty()) return false;
    juce::ValueTree t;
    {
        const juce::ScopedLock l (stateLock);
        t = stateTree (true, true); // a user preset carries its sounds
    }
    t.removeProperty ("uiScale", nullptr);
    t.removeProperty ("factoryIndex", nullptr);
    t.setProperty ("preset", clean, nullptr);
    auto f = ShardSettings::presetsFolder().getChildFile (clean + presetExt());
    juce::MemoryBlock mb;
    {
        juce::MemoryOutputStream rawOut (mb, false);
        juce::GZIPCompressorOutputStream gz (rawOut, 6);
        t.writeToStream (gz);
    }
    if (f.replaceWithData (mb.getData(), mb.getSize()))
    {
        setPresetInfo (clean, -1);
        return true;
    }
    return false;
}

bool ShardProcessor::loadUserPreset (const juce::File& f)
{
    juce::MemoryBlock mb;
    if (! f.loadFileAsData (mb)) return false;
    juce::MemoryInputStream in (mb, false);
    juce::GZIPDecompressorInputStream gz (in);
    auto t = juce::ValueTree::readFromStream (gz);
    if (! t.hasType ("SHARDFALL")) return false;
    applyStateTree (t, true);
    setPresetInfo (f.getFileNameWithoutExtension(), -1);
    return true;
}

void ShardProcessor::vary()
{
    juce::Random r;
    auto nudge = [&] (const juce::String& id, float amount, bool multiply = false)
    {
        auto* d = shard::findParam (id);
        if (d == nullptr) return;
        float v = getParam (id);
        v = multiply ? v * std::pow (2.0f, amount * (r.nextFloat() * 2.0f - 1.0f)) : v + amount * (r.nextFloat() * 2.0f - 1.0f);
        setParam (id, juce::jlimit (d->lo, d->hi, v));
    };
    nudge ("crushRate", 0.35f, true);
    nudge ("crushDrift", 12.0f);
    nudge ("rollScatter", 15.0f);
    nudge ("rollDrift", 10.0f);
    if (getParam ("metalMix") > 0.5f) { nudge ("metalTune", 2.0f); nudge ("metalBright", 8.0f); }
    for (int l = 0; l < sf::kLayers; ++l)
    {
        if (getParam (shard::layerId (l, "start")) > 0.5f || r.nextBool()) nudge (shard::layerId (l, "start"), 3.0f);
        nudge (shard::layerId (l, "tone"), 6.0f);
    }
    nudge ("spread", 10.0f);
}

// ================================================================ state
std::shared_ptr<const juce::MemoryBlock> ShardProcessor::flacFor (const sf::SamplePtr& sp) const
{
    const sf::Sample& s = *sp;
    auto it = flacOf.find (&s);
    if (it != flacOf.end() && it->second.owner.lock() == sp) return it->second.flac;
    juce::MemoryBlock flac;
    {
        juce::AudioBuffer<float> b (2, (int) s.length());
        b.copyFrom (0, 0, s.l.data(), (int) s.length());
        b.copyFrom (1, 0, s.r.data(), (int) s.length());
        auto os = std::make_unique<juce::MemoryOutputStream> (flac, false);
        std::unique_ptr<juce::OutputStream> stream (os.release());
        juce::FlacAudioFormat fmt;
        const double wr = juce::jlimit (8000.0, 192000.0, s.sampleRate);
        if (auto w = fmt.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (wr).withNumChannels (2).withBitsPerSample (24)))
            w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }
    auto p = std::make_shared<const juce::MemoryBlock> (std::move (flac));
    flacOf[&s] = { sp, p };
    return p;
}

juce::ValueTree ShardProcessor::poolsTree (bool embedEverything) const
{
    juce::ValueTree t ("POOLS");
    if (pools == nullptr) return t;
    for (int l = 0; l < sf::kLayers; ++l)
    {
        juce::ValueTree lt ("LAYER");
        lt.setProperty ("index", l, nullptr);
        for (auto& s : pools->layer[(size_t) l])
        {
            juce::ValueTree st ("SAMPLE");
            st.setProperty ("name", juce::String (s->name), nullptr);
            const juce::String path (s->path);
            st.setProperty ("path", path, nullptr);
            if (embedEverything || embedAll || path.isEmpty() || ! juce::File::isAbsolutePath (path) || ! juce::File (path).existsAsFile())
                st.setProperty ("flac", juce::var (*flacFor (s)), nullptr);
            lt.addChild (st, -1, nullptr);
        }
        t.addChild (lt, -1, nullptr);
    }
    return t;
}

std::shared_ptr<sf::PoolSet> ShardProcessor::poolsFromTree (const juce::ValueTree& t, int& missing)
{
    auto out = std::make_shared<sf::PoolSet>();
    // reuse sounds we already have (same file, or same embedded data), so reloading a project is quick
    std::map<std::string, sf::SamplePtr> byPath;
    if (auto cur = currentPools())
        for (auto& v : cur->layer) for (auto& s : v) if (! s->path.empty()) byPath[s->path] = s;
    for (auto lt : t)
    {
        const int l = juce::jlimit (0, 3, (int) lt.getProperty ("index", 0));
        for (auto st : lt)
        {
            if ((int) out->layer[(size_t) l].size() >= sf::kMaxPool) break;
            const juce::String path = st.getProperty ("path").toString();
            const juce::String name = st.getProperty ("name").toString();
            sf::SamplePtr smp;
            if (auto* mb = st.getProperty ("flac").getBinaryData(); mb != nullptr && mb->getSize() > 0)
            {
                const uint64_t h = fnv (mb->getData(), mb->getSize());
                if (auto it = byFlacHash.find (h); it != byFlacHash.end()) smp = it->second.lock();
                if (smp == nullptr)
                {
                    juce::FlacAudioFormat fmt;
                    std::unique_ptr<juce::AudioFormatReader> r (fmt.createReaderFor (new juce::MemoryInputStream (*mb, true), true));
                    if (r != nullptr && r->lengthInSamples > 16)
                    {
                        juce::AudioBuffer<float> b ((int) std::max (1u, r->numChannels), (int) r->lengthInSamples);
                        r->read (&b, 0, (int) r->lengthInSamples, 0, true, b.getNumChannels() > 1);
                        auto s = std::make_shared<sf::Sample>();
                        s->sampleRate = r->sampleRate;
                        s->l.assign (b.getReadPointer (0), b.getReadPointer (0) + b.getNumSamples());
                        s->r = b.getNumChannels() > 1 ? std::vector<float> (b.getReadPointer (1), b.getReadPointer (1) + b.getNumSamples()) : s->l;
                        s->name = name.toStdString();
                        s->path = path.toStdString();
                        smp = s; // already prepared when it was first loaded: don't normalise twice
                        byFlacHash[h] = smp;
                        flacOf[smp.get()] = { smp, std::make_shared<const juce::MemoryBlock> (*mb) };
                    }
                }
            }
            else if (path.isNotEmpty())
            {
                if (auto it = byPath.find (path.toStdString()); it != byPath.end()) smp = it->second;
                else if (juce::File::isAbsolutePath (path) && juce::File (path).existsAsFile())
                {
                    juce::String err;
                    smp = readFile (juce::File (path), err);
                    if (smp) byPath[path.toStdString()] = smp;
                }
            }
            if (smp) out->layer[(size_t) l].push_back (smp);
            else ++missing;
        }
    }
    return out;
}

juce::ValueTree ShardProcessor::stateTree (bool withPools, bool embedEverything) const
{
    juce::ValueTree root ("SHARDFALL");
    root.setProperty ("version", 1, nullptr);
    juce::ValueTree paramTree ("PARAMS");
    for (auto& d : shard::paramTable()) paramTree.setProperty (d.id, getParam (d.id), nullptr);
    root.addChild (paramTree, -1, nullptr);
    root.setProperty ("preset", presetName, nullptr);
    root.setProperty ("factoryIndex", factoryIndex.load(), nullptr);
    root.setProperty ("uiScale", editorScale.load(), nullptr);
    root.setProperty ("capSource", capSource, nullptr);
    root.setProperty ("capLength", capLength, nullptr);
    root.setProperty ("capTarget", capTarget, nullptr);
    root.setProperty ("capSlice", capSlice, nullptr);
    root.setProperty ("embedAll", embedAll, nullptr);
    {
        juce::ValueTree seq ("SEQ");
        for (int k = 0; k < sf::kMaxSteps; ++k)
        {
            const auto& st = pattern.steps[(size_t) k];
            seq.setProperty ("s" + juce::String (k), juce::String ((int) st.on) + "," + juce::String (st.level, 3) + "," + juce::String (st.chance, 3) + ","
                                 + juce::String (st.pitch) + "," + juce::String ((int) st.ratchet) + "," + juce::String ((int) st.lock) + "," + juce::String ((juce::int64) st.seed),
                             nullptr);
        }
        root.addChild (seq, -1, nullptr);
    }
    if (withPools) root.addChild (poolsTree (embedEverything), -1, nullptr);
    return root;
}

void ShardProcessor::applyStateTree (const juce::ValueTree& root, bool withPools)
{
    auto paramTree = root.getChildWithName ("PARAMS");
    for (auto& d : shard::paramTable())
    {
        const float v = paramTree.isValid() && paramTree.hasProperty (d.id) ? (float) paramTree.getProperty (d.id) : d.def;
        setParam (d.id, v);
    }
    capSource = juce::jlimit (0, 1, (int) root.getProperty ("capSource", capSource));
    capLength = juce::jlimit (0, 4, (int) root.getProperty ("capLength", capLength));
    capTarget = juce::jlimit (0, 3, (int) root.getProperty ("capTarget", capTarget));
    capSlice = (bool) root.getProperty ("capSlice", capSlice);
    embedAll = (bool) root.getProperty ("embedAll", embedAll);
    if (auto seq = root.getChildWithName ("SEQ"); seq.isValid())
    {
        sf::SeqPattern p;
        for (int k = 0; k < sf::kMaxSteps; ++k)
        {
            juce::StringArray f;
            f.addTokens (seq.getProperty ("s" + juce::String (k)).toString(), ",", {});
            if (f.size() < 7) continue;
            auto& st = p.steps[(size_t) k];
            st.on = f[0].getIntValue() != 0;
            st.level = juce::jlimit (0.0f, 1.0f, f[1].getFloatValue());
            st.chance = juce::jlimit (0.0f, 1.0f, f[2].getFloatValue());
            st.pitch = juce::jlimit (-24, 24, f[3].getIntValue());
            st.ratchet = f[4].getIntValue() != 0;
            st.lock = f[5].getIntValue() != 0;
            st.seed = (uint32_t) f[6].getLargeIntValue();
        }
        setPattern (p);
    }
    if (withPools)
    {
        auto pt = root.getChildWithName ("POOLS");
        if (pt.isValid())
        {
            int missing = 0;
            auto p = poolsFromTree (pt, missing);
            setPools (p);
            if (missing > 0) postMessage (juce::String (missing) + (missing == 1 ? " sound wasn't found" : " sounds weren't found") + " (moved or deleted files)");
        }
    }
}

void ShardProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    const juce::ScopedLock l (stateLock);
    juce::MemoryOutputStream out (destData, false);
    stateTree (true, false).writeToStream (out);
}

void ShardProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto t = juce::ValueTree::readFromData (data, (size_t) sizeInBytes);
    if (! t.hasType ("SHARDFALL")) return;
    const juce::ScopedLock l (stateLock);
    editorScale = juce::jlimit (0.6f, 1.5f, (float) t.getProperty ("uiScale", editorScale.load()));
    scaleFromProject = t.hasProperty ("uiScale");
    presetName = t.getProperty ("preset", "Init").toString();
    factoryIndex = (int) t.getProperty ("factoryIndex", -1);
    applyStateTree (t, true);
    historyResetPending = true; // a project load starts a fresh undo history
    ++stateVersion;
}

// ================================================================ undo / redo
uint64_t ShardProcessor::fullHash() const
{
    uint64_t h = 1469598103934665603ull;
    auto mix = [&h] (uint64_t v) { h = (h ^ v) * 1099511628211ull; };
    for (auto* r : raw)
    {
        const float v = r->load();
        uint32_t bits;
        std::memcpy (&bits, &v, sizeof bits);
        mix (bits);
    }
    mix ((uint64_t) (uintptr_t) currentPools().get());
    mix ((uint64_t) presetName.hashCode64());
    mix (pattern.hash());
    return h;
}

ShardProcessor::Snapshot ShardProcessor::makeSnapshot() const
{
    Snapshot s;
    {
        juce::MemoryOutputStream rawOut (s.packed, false);
        juce::GZIPCompressorOutputStream gz (rawOut, 6);
        stateTree (false, false).writeToStream (gz);
    }
    s.pools = currentPools();
    return s;
}

void ShardProcessor::applySnapshot (const Snapshot& s)
{
    juce::MemoryInputStream in (s.packed, false);
    juce::GZIPDecompressorInputStream gz (in);
    auto tree = juce::ValueTree::readFromStream (gz);
    if (! tree.isValid()) return;
    if (s.pools != currentPools())
    {
        // the snapshot's own set comes back (a copy with a new generation, so the audio thread swaps to it)
        setPools (std::make_shared<sf::PoolSet> (*s.pools));
        history[(size_t) historyPos].pools = currentPools();
    }
    applyStateTree (tree, false);
    presetName = tree.getProperty ("preset", "Init").toString();
    factoryIndex = (int) tree.getProperty ("factoryIndex", -1);
    ++stateVersion;
    baselineHash = pendingHash = fullHash();
    pendingTicks = 0;
    userTouched = false;
}

void ShardProcessor::captureIfChanged (bool userEdit)
{
    const auto h = fullHash();
    if (historyPos >= 0 && h == baselineHash) return;
    if (historyPos < 0 || ! userEdit)
    {
        if (historyPos < 0) { history.clear(); history.push_back (makeSnapshot()); historyPos = 0; }
        else history[(size_t) historyPos] = makeSnapshot();
    }
    else
    {
        history.erase (history.begin() + historyPos + 1, history.end());
        history.push_back (makeSnapshot());
        if ((int) history.size() > maxHistory) history.erase (history.begin());
        historyPos = (int) history.size() - 1;
    }
    baselineHash = pendingHash = fullHash();
    pendingTicks = 0;
}

bool ShardProcessor::undo()
{
    const juce::ScopedLock l (stateLock);
    captureIfChanged (true);
    if (! canUndo()) return false;
    --historyPos;
    applySnapshot (history[(size_t) historyPos]);
    return true;
}

bool ShardProcessor::redo()
{
    const juce::ScopedLock l (stateLock);
    captureIfChanged (true);
    if (! canRedo()) return false;
    ++historyPos;
    applySnapshot (history[(size_t) historyPos]);
    return true;
}

void ShardProcessor::timerCallback()
{
    if (captureState.load() == capDone) finishCapture();
    const juce::ScopedTryLock tl (stateLock);
    if (! tl.isLocked()) return; // the host is saving or loading right now: try again next tick
    collectGarbage();
    if (historyResetPending.exchange (false)) { history.clear(); historyPos = -1; captureIfChanged (false); return; }
    const auto h = fullHash();
    if (h == baselineHash || juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown()) return;
    if (h != pendingHash) { pendingHash = h; pendingTicks = 0; }
    else if (++pendingTicks >= 2) { captureIfChanged (userTouched.load()); userTouched = false; }
}

// ================================================================ editor + factory
juce::AudioProcessorEditor* ShardProcessor::createEditor() { return new ShardEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new ShardProcessor(); }
