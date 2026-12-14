#pragma once
#include "PluginProcessor.h"
#include "HelpText.h"

// ============================================================ look
namespace pal
{
const juce::Colour bg { 0xff0c0e16 }, panel { 0xff141824 }, panelHi { 0xff1c2131 }, border { 0xff2a3046 },
    text { 0xffe8ecf6 }, dim { 0xff8a92aa }, accent { 0xff7fd8ff }, gold { 0xffd9ad55 }, goldHi { 0xfff2d18a },
    violet { 0xffb491ff }, track { 0xff242a3c }, warn { 0xffff5a6a };
inline juce::Font font (float h, bool bold = false) { return juce::Font (juce::FontOptions (h, bold ? juce::Font::bold : juce::Font::plain)); }
}

class ShardLook : public juce::LookAndFeel_V4
{
public:
    ShardLook();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider&) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool highlighted, bool down) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool highlighted, bool down) override;
    void drawComboBox (juce::Graphics&, int w, int h, bool down, int bx, int by, int bw, int bh, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override { return pal::font (14.0f, true); }
    juce::Font getPopupMenuFont() override { return pal::font (16.0f); }
    juce::Font getTextButtonFont (juce::TextButton&, int) override { return pal::font (14.0f, true); }
    juce::Font getLabelFont (juce::Label& l) override { return l.getFont(); }
};

// ============================================================ parameter-bound controls
class Knob : public juce::Component
{
public:
    Knob (juce::AudioProcessorValueTreeState&, const juce::String& id, const juce::String& label, int colour = 0);
    void resized() override;
    juce::Slider slider;
    juce::Label name;
    const juce::String paramId;
private:
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
};

class ParamToggle : public juce::ToggleButton
{
public:
    ParamToggle (juce::AudioProcessorValueTreeState&, const juce::String& id, const juce::String& text);
private:
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> att;
};

class Segmented : public juce::Component
{
public:
    Segmented (juce::AudioProcessorValueTreeState&, const juce::String& id);
    void resized() override;
    juce::OwnedArray<juce::TextButton> buttons;
private:
    void show (int index);
    std::unique_ptr<juce::ParameterAttachment> att;
};

class ParamCombo : public juce::ComboBox
{
public:
    ParamCombo (juce::AudioProcessorValueTreeState&, const juce::String& id);
private:
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> att;
};

class UndoArrowButton : public juce::Button
{
public:
    explicit UndoArrowButton (bool redoArrow) : juce::Button (redoArrow ? "Redo" : "Undo"), isRedo (redoArrow) {}
    void paintButton (juce::Graphics&, bool over, bool down) override;
private:
    bool isRedo;
};

// ============================================================ a layer's pool: drop zone, names, right-click menu
class PoolView : public juce::Component, public juce::FileDragAndDropTarget, public juce::SettableTooltipClient
{
public:
    PoolView (ShardProcessor&, int layer);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { dragOver = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { dragOver = false; repaint(); }
    void refresh();
    void tick();
    void showMenu();
    void handleMenu (int result);
    std::function<void (const juce::String&)> onMessage;
private:
    ShardProcessor& proc;
    const int layer;
    juce::StringArray names;
    bool dragOver = false;
    int seenHits = 0;
    float flash = 0.0f;
};

class LayerCard : public juce::Component
{
public:
    LayerCard (ShardProcessor&, int layer);
    void paint (juce::Graphics&) override;
    void resized() override;
    void tick();
    void openLoadDialog();
    PoolView pool;
private:
    ShardProcessor& proc;
    const int layer;
    ParamToggle on, key, rev;
    Segmented pick;
    juce::TextButton load { "Load" }, clear { "Clear" };
    Knob level, pitch, tone, start, length, offset;
    std::unique_ptr<juce::FileChooser> chooser;
    bool shownOn = true;
};

// ============================================================ the sequencer's step grid
class StepGrid : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit StepGrid (ShardProcessor&);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void tick();
    void showStepMenu (int step);
    void handleStepMenu (int step, int result);
    juce::Rectangle<float> cellBounds (int step) const;
    int stepAt (juce::Point<float>) const;
    int length() const;
private:
    ShardProcessor& proc;
    int shownStep = -2, dragStep = -1;
    uint64_t shownLo = 0, shownHi = 0, shownHash = 0;
    float dragStartLevel = 0.0f;
    bool dragged = false;
};

// ============================================================ editor
class ShardEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    static constexpr int W = 1300;
    static constexpr int H = 1062;

    explicit ShardEditor (ShardProcessor&);
    ~ShardEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    juce::Component& getContent() { return content; }

private:
    struct Content : juce::Component
    {
        std::function<void (juce::Graphics&)> painter;
        void paint (juce::Graphics& g) override { if (painter) painter (g); }
    };
    void layout();
    void paintContent (juce::Graphics&);
    void timerCallback() override;
    void setHelp (bool on);
    void showLogoMenu();
    void handleLogoMenu (int result);
    void showPresetMenu();
    void handlePresetMenu (int result, const juce::Array<juce::File>& files);
    void stepPreset (int delta);
    void askPresetName();
    void savePresetNamed (const juce::String&);
    void flash (const juce::String&);
    void doUndo (bool redo);
    void doVary();
    void toggleCapture();
    void refreshCapture();

    ShardProcessor& proc;
    ShardLook look;
    Content content;
    juce::TextButton logo { "SHARDFALL" }, presetBtn, prev { "<" }, next { ">" }, save { "Save" }, help { "?" }, varyBtn { "Vary" }, hitBtn { "Hit" };
    UndoArrowButton undoBtn { false }, redoBtn { true };
    Knob vel, out;
    juce::OwnedArray<LayerCard> cards;
    // metal
    ParamCombo metalType; ParamToggle metalKey; Knob metalMix, metalTune, metalDecay, metalBright;
    // crush
    ParamToggle crushOn, crushSmooth; Segmented crushBand; Knob crushRate, crushBits, crushDrift, crushDrive, crushXover, crushMix;
    // shape
    ParamToggle gateOn, gateSync; ParamCombo gateDiv; Knob attack, front, tailLevel, tailDecay, gateMs;
    // roll
    ParamCombo rollCount, rollDiv; Knob rollScatter, rollPitch, rollCrush, rollFade, rollDrift;
    // hold
    ParamToggle holdOn; ParamCombo holdChop; Knob holdLoop, holdDuty, holdStep, holdScan, release;
    // width + glue
    Knob widthLo, widthHi, spread, glueTail, glueHits;
    // sequencer
    ParamToggle seqOn, seqRepeats; Segmented seqLength; Knob seqMutate, seqSwap, seqRatchets, seqNote;
    juce::TextButton seqPatternBtn { "Patterns" };
    StepGrid stepGrid;
    void showPatternMenu();
    void handlePatternMenu (int result);
    // capture
    juce::TextButton capIn { "Input" }, capOwn { "Own out" }, capRec { "Record" };
    juce::ComboBox capLength, capTarget;
    juce::ToggleButton capSlice { "Slice" };
    juce::Label capStatus;

    juce::Label message;
    struct ActivitySpy : juce::MouseListener
    {
        std::function<void()> onDown;
        void mouseDown (const juce::MouseEvent&) override { if (onDown) onDown(); }
    } activitySpy;
    std::unique_ptr<juce::TooltipWindow> tips;
    bool sizeReady = false, hitDown = false;
    int seenVersion = -1, messageTicks = 0;
    juce::Rectangle<int> metalArea, crushArea, shapeArea, rollArea, holdArea, glueArea, capArea, seqArea;
};
