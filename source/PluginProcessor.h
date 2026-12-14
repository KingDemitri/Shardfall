#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "Params.h"

// options that apply to every instance (the logo menu), kept in Documents/Shardfall/settings.xml
namespace ShardSettings
{
juce::File folder();
juce::File presetsFolder();
bool helpTips();
void setHelpTips (bool);
float defaultScale();
void setDefaultScale (float);
}

class ShardProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    ShardProcessor();
    ~ShardProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Shardfall"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return tailSec.load(); }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    void setParam (const juce::String& id, float plainValue);
    float getParam (const juce::String& id) const;

    // ---- the four pools (message thread)
    juce::String addFiles (int layer, const juce::Array<juce::File>& filesOrFolders); // a message for the user
    bool addBuffer (int layer, const juce::AudioBuffer<float>&, double sampleRate, const juce::String& name, const juce::String& path = {});
    void clearLayer (int layer);
    void removeSample (int layer, int index);
    int sliceSample (int layer, int index);               // cuts one sound at its hits; returns how many pieces
    sf::PoolPtr currentPools() const;
    int poolSize (int layer) const;
    juce::StringArray poolNames (int layer) const;
    void collectGarbage();                                 // frees pool sets the audio thread has let go of
    static bool isAudioFile (const juce::File&);

    // ---- capture
    enum CaptureState { capIdle = 0, capArmed, capRecording, capDone };
    void armCapture();
    void cancelCapture() { captureState = capIdle; }
    int captureStatus() const { return captureState.load(); }
    float captureProgress() const;
    int capSource = 0, capLength = 2, capTarget = 3;       // Input / Own output; index into captureLengths(); layer
    bool capSlice = true;
    static juce::StringArray captureLengths();

    // ---- presets
    struct FactoryPreset { juce::String category, name; std::vector<std::pair<const char*, float>> values; };
    static const std::vector<FactoryPreset>& factoryPresets();
    void applyFactoryPreset (int i);
    void resetToDefaults();
    bool saveUserPreset (const juce::String& name);
    bool loadUserPreset (const juce::File&);
    // the preset name is read by the editor and by host saves on other threads: always go through these
    juce::String getPresetName() const { const juce::ScopedLock l (stateLock); return presetName; }
    void setPresetInfo (const juce::String& name, int factory) { { const juce::ScopedLock l (stateLock); presetName = name; factoryIndex = factory; } ++stateVersion; }
    std::atomic<int> factoryIndex { -1 };
    void vary();

    // ---- what the editor shows
    std::atomic<float> editorScale { 1.0f };
    std::atomic<int> stateVersion { 0 };
    std::atomic<int> hitFlash[sf::kLayers] { { 0 }, { 0 }, { 0 }, { 0 } };
    juce::String takeMessage();                            // a message for the editor (missing files, capture done)
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);
    bool embedAll = false;                                 // save every sound inside the project, not just captures

    // ---- undo / redo (message thread). Every edit you make in the plugin becomes one step; ~1000 are kept.
    bool undo();
    bool redo();
    bool canUndo() const { return historyPos > 0; }
    bool canRedo() const { return historyPos >= 0 && historyPos + 1 < (int) history.size(); }
    void noteUserActivity() { userTouched = true; }
    void checkpoint (bool userEdit = true) { captureIfChanged (userEdit); }
    int historySize() const { return (int) history.size(); }
    static constexpr int maxHistory = 1000;

    void playUiNote (int note, bool on);
    sf::Params snapshotParams() const;

private:
    void setPools (std::shared_ptr<sf::PoolSet>);
    void addPrepared (int layer, std::vector<std::shared_ptr<sf::Sample>>);
    std::shared_ptr<sf::Sample> readFile (const juce::File&, juce::String& error) const;
    juce::ValueTree stateTree (bool withPools, bool embedEverything) const;
    void applyStateTree (const juce::ValueTree&, bool withPools);
    juce::ValueTree poolsTree (bool embedEverything) const;
    std::shared_ptr<sf::PoolSet> poolsFromTree (const juce::ValueTree&, int& missing);
    void postMessage (const juce::String&);

    void timerCallback() override;
    void finishCapture();
    struct Snapshot { juce::MemoryBlock packed; sf::PoolPtr pools; };
    Snapshot makeSnapshot() const;
    void applySnapshot (const Snapshot&);
    void captureIfChanged (bool userEdit);
    uint64_t fullHash() const;
    std::vector<Snapshot> history;
    int historyPos = -1;
    uint64_t baselineHash = 0, pendingHash = 0;
    int pendingTicks = 0;
    std::atomic<bool> userTouched { false }, historyResetPending { true };

    sf::Engine engine;
    std::vector<const ParamDef*> defs;
    std::vector<std::atomic<float>*> raw;

    // pools: the message thread owns every set that might still be playing; the audio thread gets raw pointers
    sf::PoolPtr pools;
    std::vector<sf::PoolPtr> keep;
    uint64_t nextGeneration = 1;
    juce::SpinLock poolLock;
    const sf::PoolSet* pendingPools = nullptr;
    std::atomic<bool> poolsDirty { false };

    // embedded copies (FLAC) of sounds that have no file on disk (captures, slices), by sample
    // (each entry remembers its sound weakly, so a freed sound's address can never pick up a stale copy)
    struct FlacEntry { std::weak_ptr<const sf::Sample> owner; std::shared_ptr<const juce::MemoryBlock> flac; };
    mutable std::map<const sf::Sample*, FlacEntry> flacOf;
    std::shared_ptr<const juce::MemoryBlock> flacFor (const sf::SamplePtr&) const;
    mutable std::map<uint64_t, std::weak_ptr<const sf::Sample>> byFlacHash; // decoded embedded sounds, reused on reload
    std::atomic<float> capBeats { 4.0f };

    // capture: the audio thread writes, the message thread collects
    juce::AudioBuffer<float> capBuf;
    std::atomic<int> captureState { capIdle }, capWritten { 0 }, capWanted { 0 };
    std::atomic<int> capSourceAudio { 0 };
    double capRate = 48000.0;

    juce::String presetName { "Init" };
    mutable juce::CriticalSection stateLock;  // hosts call get/setStateInformation from any thread
    juce::CriticalSection messageLock;
    juce::String pendingMessage;
    juce::AudioFormatManager formats;

    // audio thread
    double sr = 48000.0;
    sf::Params params;
    juce::AbstractFifo uiNoteFifo { 64 };
    std::array<std::pair<int, bool>, 64> uiNotes {};
    std::atomic<double> tailSec { 2.0 };
    std::atomic<float> lastBpm { 120.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ShardProcessor)
};
