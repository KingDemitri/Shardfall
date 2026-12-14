#include "PluginEditor.h"

using namespace juce;

// ============================================================ look & feel
ShardLook::ShardLook()
{
    setColour (ResizableWindow::backgroundColourId, pal::bg);
    setColour (Label::textColourId, pal::text);
    setColour (Slider::textBoxTextColourId, pal::dim);
    setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
    setColour (Slider::textBoxBackgroundColourId, Colours::transparentBlack);
    setColour (Slider::textBoxHighlightColourId, pal::accent.withAlpha (0.4f));
    setColour (PopupMenu::backgroundColourId, Colour (0xff171b28));
    setColour (PopupMenu::textColourId, pal::text);
    setColour (PopupMenu::highlightedBackgroundColourId, pal::accent.withAlpha (0.85f));
    setColour (PopupMenu::highlightedTextColourId, Colours::black);
    setColour (PopupMenu::headerTextColourId, pal::dim);
    setColour (TextButton::buttonColourId, pal::panelHi);
    setColour (TextButton::buttonOnColourId, pal::accent);
    setColour (TextButton::textColourOffId, pal::text);
    setColour (TextButton::textColourOnId, Colours::black);
    setColour (ToggleButton::textColourId, pal::text);
    setColour (ComboBox::backgroundColourId, pal::panelHi);
    setColour (ComboBox::textColourId, pal::text);
    setColour (ComboBox::outlineColourId, pal::border);
    setColour (ComboBox::arrowColourId, pal::accent);
    setColour (TextEditor::backgroundColourId, pal::panelHi);
    setColour (TextEditor::textColourId, pal::text);
    setColour (TextEditor::outlineColourId, pal::border);
    setColour (TextEditor::highlightColourId, pal::accent.withAlpha (0.4f));
    setColour (CaretComponent::caretColourId, pal::accent);
    setColour (AlertWindow::backgroundColourId, pal::panel);
    setColour (AlertWindow::textColourId, pal::text);
    setColour (AlertWindow::outlineColourId, pal::border);
    setColour (TooltipWindow::backgroundColourId, Colour (0xff1f2536));
    setColour (TooltipWindow::textColourId, pal::text);
    setColour (TooltipWindow::outlineColourId, pal::accent.withAlpha (0.6f));
}

void ShardLook::drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, Slider& s)
{
    const auto b = Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (3.0f);
    const float r = jmin (b.getWidth(), b.getHeight()) * 0.5f;
    const auto c = b.getCentre();
    const float ang = a0 + pos * (a1 - a0);
    const float stroke = jmax (3.0f, r * 0.17f);
    const int ci = (int) s.getProperties().getWithDefault ("col", 0);
    const auto col = ci == 1 ? pal::goldHi : (ci == 2 ? pal::violet : pal::accent);
    Path trackArc; trackArc.addCentredArc (c.x, c.y, r - stroke * 0.5f, r - stroke * 0.5f, 0, a0, a1, true);
    g.setColour (pal::track); g.strokePath (trackArc, PathStrokeType (stroke, PathStrokeType::curved, PathStrokeType::rounded));
    Path val; val.addCentredArc (c.x, c.y, r - stroke * 0.5f, r - stroke * 0.5f, 0, a0, ang, true);
    g.setColour (s.isEnabled() ? col : pal::dim); g.strokePath (val, PathStrokeType (stroke, PathStrokeType::curved, PathStrokeType::rounded));
    const float inner = r - stroke * 1.9f;
    g.setGradientFill (ColourGradient (Colour (0xff262c40), c.x, c.y - inner, Colour (0xff10131c), c.x, c.y + inner, false));
    g.fillEllipse (Rectangle<float> (inner * 2, inner * 2).withCentre (c));
    g.setColour (pal::border); g.drawEllipse (Rectangle<float> (inner * 2, inner * 2).withCentre (c), 1.0f);
    g.setColour (pal::text);
    g.drawLine ({ c.getPointOnCircumference (inner * 0.25f, ang), c.getPointOnCircumference (inner * 0.82f, ang) }, 2.2f);
}

void ShardLook::drawToggleButton (Graphics& g, ToggleButton& b, bool highlighted, bool)
{
    auto r = b.getLocalBounds().toFloat().reduced (1.0f);
    const bool on = b.getToggleState();
    g.setColour (on ? pal::accent : (highlighted ? pal::panelHi.brighter (0.1f) : pal::panelHi));
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (on ? pal::accent : pal::border); g.drawRoundedRectangle (r, 6.0f, 1.0f);
    g.setColour (on ? Colours::black : (b.isEnabled() ? pal::text : pal::dim));
    g.setFont (pal::font (13.5f, true));
    g.drawFittedText (b.getButtonText(), r.toNearestInt(), Justification::centred, 1);
}

void ShardLook::drawButtonBackground (Graphics& g, Button& b, const Colour&, bool highlighted, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    const bool on = b.getToggleState();
    auto col = on ? pal::accent : pal::panelHi;
    if (! on && highlighted) col = col.brighter (0.12f);
    if (down) col = col.darker (0.1f);
    g.setColour (col); g.fillRoundedRectangle (r, 6.0f);
    g.setColour (on ? pal::accent : pal::border); g.drawRoundedRectangle (r, 6.0f, 1.0f);
}

void ShardLook::drawComboBox (Graphics& g, int w, int h, bool, int, int, int, int, ComboBox& box)
{
    auto r = Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
    g.setColour (box.isMouseOver() ? pal::panelHi.brighter (0.08f) : pal::panelHi);
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (pal::border); g.drawRoundedRectangle (r, 6.0f, 1.0f);
    Path p;
    const float cx = (float) w - 13.0f, cy = (float) h * 0.5f;
    p.addTriangle (cx - 4.5f, cy - 2.5f, cx + 4.5f, cy - 2.5f, cx, cy + 3.0f);
    g.setColour (pal::accent); g.fillPath (p);
}

// ============================================================ controls
Knob::Knob (AudioProcessorValueTreeState& s, const String& id, const String& label, int colour) : paramId (id)
{
    slider.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (Slider::TextBoxBelow, false, 80, 16);
    slider.setMouseDragSensitivity (220);
    slider.getProperties().set ("col", colour);
    att = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (s, id, slider);
    slider.setTooltip (shardhelp::helpFor (id));
    if (auto* p = s.getParameter (id))
    {
        slider.setDoubleClickReturnValue (true, p->convertFrom0to1 (p->getDefaultValue()));
        const auto unit = p->getLabel();
        slider.textFromValueFunction = [unit, id] (double v)
        {
            const double a = std::abs (v);
            if (id.endsWith ("length") && v >= 29.9) return String ("Full");
            if (unit == "Hz" && v >= 1000) return String (v / 1000.0, a >= 10000 ? 1 : 2) + " kHz";
            if (unit == "ms" && v >= 1000) return String (v / 1000.0, 2) + " s";
            if (unit == "bit" && v >= 23.5) return String ("Off");
            const int dec = (unit == "%" || unit == "bit" || a >= 100) ? 0 : (a >= 10 ? 1 : 2);
            const String t = String (v, dec);
            return unit.isNotEmpty() ? t + " " + unit : t;
        };
        slider.valueFromTextFunction = [unit] (const String& t)
        {
            double v = t.retainCharacters ("-0123456789.").getDoubleValue();
            if (unit == "Hz" && t.containsIgnoreCase ("k")) v *= 1000.0;
            if (unit == "ms" && t.trimEnd().endsWithIgnoreCase ("s") && ! t.containsIgnoreCase ("ms")) v *= 1000.0;
            return v;
        };
        slider.updateText();
    }
    name.setText (label.toUpperCase(), dontSendNotification);
    name.setFont (pal::font (11.5f, true));
    name.setJustificationType (Justification::centred);
    name.setColour (Label::textColourId, pal::dim.brighter (0.3f));
    name.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (slider);
    addAndMakeVisible (name);
}

void Knob::resized()
{
    auto r = getLocalBounds();
    name.setBounds (r.removeFromTop (14));
    slider.setTextBoxStyle (Slider::TextBoxBelow, false, r.getWidth(), 15);
    slider.setBounds (r);
}

ParamToggle::ParamToggle (AudioProcessorValueTreeState& s, const String& id, const String& buttonText)
{
    setButtonText (buttonText);
    setTooltip (shardhelp::helpFor (id));
    att = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (s, id, *this);
}

Segmented::Segmented (AudioProcessorValueTreeState& s, const String& id)
{
    auto* p = dynamic_cast<AudioParameterChoice*> (s.getParameter (id));
    jassert (p != nullptr);
    for (int i = 0; p != nullptr && i < p->choices.size(); ++i)
    {
        auto* b = buttons.add (new TextButton (p->choices[i]));
        b->setClickingTogglesState (false);
        b->setTooltip (shardhelp::helpFor (id));
        b->onClick = [this, i] { if (att) att->setValueAsCompleteGesture ((float) i); };
        addAndMakeVisible (b);
    }
    if (p != nullptr)
    {
        att = std::make_unique<ParameterAttachment> (*p, [this] (float v) { show ((int) std::lround (v)); });
        att->sendInitialUpdate();
    }
}

void Segmented::show (int index)
{
    for (int i = 0; i < buttons.size(); ++i) buttons[i]->setToggleState (i == index, dontSendNotification);
}

void Segmented::resized()
{
    auto r = getLocalBounds();
    const int n = jmax (1, buttons.size());
    const int w = (r.getWidth() - (n - 1) * 3) / n;
    for (auto* b : buttons) { b->setBounds (r.removeFromLeft (w)); r.removeFromLeft (3); }
}

ParamCombo::ParamCombo (AudioProcessorValueTreeState& s, const String& id)
{
    if (auto* p = dynamic_cast<AudioParameterChoice*> (s.getParameter (id)))
        for (int i = 0; i < p->choices.size(); ++i) addItem (p->choices[i], i + 1);
    setTooltip (shardhelp::helpFor (id));
    setJustificationType (Justification::centredLeft);
    att = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (s, id, *this);
}

void UndoArrowButton::paintButton (Graphics& g, bool over, bool down)
{
    auto r = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (pal::panelHi.brighter (down ? 0.2f : over ? 0.1f : 0.0f));
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (pal::border); g.drawRoundedRectangle (r.reduced (0.5f), 6.0f, 1.0f);
    const auto col = isEnabled() ? (over ? pal::accent : pal::text) : pal::text.withAlpha (0.25f);
    const float cx = r.getCentreX(), cy = r.getCentreY(), u = r.getHeight() * 0.07f;
    Path p;
    p.startNewSubPath (cx - 3.2f * u, cy - 1.6f * u);
    p.lineTo (cx + 1.2f * u, cy - 1.6f * u);
    p.addCentredArc (cx + 1.2f * u, cy + 0.4f * u, 2.0f * u, 2.0f * u, 0.0f, 0.0f, MathConstants<float>::pi, false);
    p.lineTo (cx - 1.0f * u, cy + 2.4f * u);
    Path head;
    head.addTriangle (cx - 4.6f * u, cy - 1.6f * u, cx - 2.6f * u, cy - 3.3f * u, cx - 2.6f * u, cy + 0.1f * u);
    if (isRedo)
    {
        const auto flip = AffineTransform::scale (-1.0f, 1.0f, cx, cy);
        p.applyTransform (flip); head.applyTransform (flip);
    }
    g.setColour (col);
    g.strokePath (p, PathStrokeType (2.0f, PathStrokeType::curved, PathStrokeType::rounded));
    g.fillPath (head);
}

// ============================================================ pool view
PoolView::PoolView (ShardProcessor& p, int l) : proc (p), layer (l)
{
    setTooltip (shardhelp::helpFor ("ui.pool"));
    refresh();
}

void PoolView::refresh()
{
    names = proc.poolNames (layer);
    repaint();
}

void PoolView::tick()
{
    const int h = proc.hitFlash[layer].load();
    if (h != seenHits) { seenHits = h; if (! names.isEmpty()) flash = 1.0f; }
    if (flash > 0.0f) { flash = std::max (0.0f, flash - 0.12f); repaint(); }
}

void PoolView::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (dragOver ? pal::accent.withAlpha (0.15f) : Colour (0xff10131c));
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (dragOver ? pal::accent : pal::border.interpolatedWith (pal::accent, flash));
    g.drawRoundedRectangle (r.reduced (0.5f), 6.0f, 1.0f + flash);
    auto t = getLocalBounds().reduced (8, 5);
    if (names.isEmpty())
    {
        g.setColour (pal::dim); g.setFont (pal::font (14.0f));
        g.drawFittedText ("Drop sounds or a folder here", t, Justification::centred, 2);
        return;
    }
    g.setColour (pal::accent); g.setFont (pal::font (15.0f, true));
    g.drawText (String (names.size()) + (names.size() == 1 ? " sound" : " sounds"), t.removeFromTop (18), Justification::centredLeft);
    g.setColour (pal::text.withAlpha (0.75f)); g.setFont (pal::font (12.5f));
    const int lines = jmax (1, t.getHeight() / 15);
    for (int i = 0; i < jmin (lines, names.size()); ++i)
    {
        String s = names[i];
        if (i == lines - 1 && names.size() > lines) s = "+ " + String (names.size() - lines + 1) + " more";
        g.drawText (s, t.removeFromTop (15), Justification::centredLeft, true);
    }
}

void PoolView::mouseDown (const MouseEvent& e)
{
    if (e.mods.isPopupMenu() || ! names.isEmpty()) showMenu();
}

void PoolView::showMenu()
{
    PopupMenu m, rem, slice;
    m.addSectionHeader (String (sf::layerName (layer)) + " pool");
    for (int i = 0; i < jmin (names.size(), 120); ++i) { rem.addItem (100 + i, names[i]); slice.addItem (1000 + i, names[i]); }
    m.addSubMenu ("Remove a sound", rem, ! names.isEmpty());
    m.addSubMenu ("Slice a sound at its hits", slice, ! names.isEmpty());
    m.addItem (2, "Clear all", ! names.isEmpty());
    Component::SafePointer<PoolView> safe (this);
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (this), [safe] (int r) { if (safe != nullptr) safe->handleMenu (r); });
}

void PoolView::handleMenu (int r)
{
    if (r == 0) return;
    proc.noteUserActivity();
    if (r == 2) proc.clearLayer (layer);
    else if (r >= 1000) { const int n = proc.sliceSample (layer, r - 1000); if (onMessage) onMessage (n > 1 ? "Sliced into " + String (n) + " sounds" : "No separate hits found to slice"); }
    else if (r >= 100) proc.removeSample (layer, r - 100);
    refresh();
}

bool PoolView::isInterestedInFileDrag (const StringArray& files)
{
    for (auto& f : files) if (File (f).isDirectory() || ShardProcessor::isAudioFile (File (f))) return true;
    return false;
}

void PoolView::filesDropped (const StringArray& files, int, int)
{
    dragOver = false;
    Array<File> list;
    for (auto& f : files) list.add (File (f));
    proc.noteUserActivity();
    const auto msg = proc.addFiles (layer, list);
    if (onMessage) onMessage (msg);
    refresh();
}

// ============================================================ layer card
LayerCard::LayerCard (ShardProcessor& p, int l)
    : pool (p, l), proc (p), layer (l),
      on (p.apvts, shard::layerId (l, "on"), "ON"), key (p.apvts, shard::layerId (l, "key"), "Key"), rev (p.apvts, shard::layerId (l, "rev"), "Rev"),
      pick (p.apvts, shard::layerId (l, "pick")),
      level (p.apvts, shard::layerId (l, "level"), "Level"), pitch (p.apvts, shard::layerId (l, "pitch"), "Pitch"),
      tone (p.apvts, shard::layerId (l, "tone"), "Tone"), start (p.apvts, shard::layerId (l, "start"), "Start"),
      length (p.apvts, shard::layerId (l, "length"), "Length"), offset (p.apvts, shard::layerId (l, "offset"), "Offset")
{
    load.setTooltip (shardhelp::helpFor ("ui.load"));
    clear.setTooltip (shardhelp::helpFor ("ui.clear"));
    load.onClick = [this] { openLoadDialog(); };
    clear.onClick = [this] { proc.noteUserActivity(); proc.clearLayer (layer); pool.refresh(); };
    for (Component* c : std::initializer_list<Component*> { &pool, &on, &key, &rev, &pick, &load, &clear, &level, &pitch, &tone, &start, &length, &offset })
        addAndMakeVisible (c);
}

void LayerCard::openLoadDialog()
{
    chooser = std::make_unique<FileChooser> (String ("Add sounds to ") + sf::layerName (layer), File::getSpecialLocation (File::userMusicDirectory),
                                             "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg");
    Component::SafePointer<LayerCard> safe (this);
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::canSelectDirectories
                              | FileBrowserComponent::canSelectMultipleItems,
                          [safe] (const FileChooser& fc)
                          {
                              if (safe == nullptr || fc.getResults().isEmpty()) return;
                              safe->proc.noteUserActivity();
                              const auto msg = safe->proc.addFiles (safe->layer, fc.getResults());
                              if (safe->pool.onMessage) safe->pool.onMessage (msg);
                              safe->pool.refresh();
                          });
}

void LayerCard::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (pal::panel); g.fillRoundedRectangle (r, 10.0f);
    g.setColour (pal::border); g.drawRoundedRectangle (r.reduced (0.5f), 10.0f, 1.0f);
    static const char* num[] = { "I", "II", "III", "IV" };
    g.setColour (pal::text); g.setFont (pal::font (16.0f, true));
    g.drawText (String (num[layer]) + "  " + String (sf::layerName (layer)).toUpperCase(), 14, 8, 220, 24, Justification::centredLeft);
}

void LayerCard::resized()
{
    auto r = getLocalBounds().reduced (10, 8);
    auto top = r.removeFromTop (26);
    on.setBounds (top.removeFromRight (52));
    r.removeFromTop (6);
    pool.setBounds (r.removeFromTop (68));
    r.removeFromTop (6);
    auto row = r.removeFromTop (26);
    const int bw = (row.getWidth() - 9) / 4;
    load.setBounds (row.removeFromLeft (bw)); row.removeFromLeft (3);
    clear.setBounds (row.removeFromLeft (bw)); row.removeFromLeft (3);
    key.setBounds (row.removeFromLeft (bw)); row.removeFromLeft (3);
    rev.setBounds (row);
    r.removeFromTop (4);
    pick.setBounds (r.removeFromTop (24));
    r.removeFromTop (4);
    const int kh = r.getHeight() / 2, kw = r.getWidth() / 3;
    auto r1 = r.removeFromTop (kh), r2 = r;
    for (auto* k : { &level, &pitch, &tone }) k->setBounds (r1.removeFromLeft (kw).reduced (2, 0));
    for (auto* k : { &start, &length, &offset }) k->setBounds (r2.removeFromLeft (kw).reduced (2, 0));
}

void LayerCard::tick()
{
    pool.tick();
    const bool active = proc.getParam (shard::layerId (layer, "on")) > 0.5f;
    if (active != shownOn)
    {
        shownOn = active;
        for (Component* c : std::initializer_list<Component*> { &pool, &key, &rev, &pick, &level, &pitch, &tone, &start, &length, &offset })
            c->setAlpha (active ? 1.0f : 0.45f);
    }
}

// ============================================================ step grid
StepGrid::StepGrid (ShardProcessor& p) : proc (p)
{
    setTooltip (shardhelp::helpFor ("ui.seqGrid"));
}

int StepGrid::length() const { return 16 << jlimit (0, 2, roundToInt (proc.getParam ("seqLength"))); }

Rectangle<float> StepGrid::cellBounds (int k) const
{
    const int L = length();
    const int perRow = L <= 32 ? L : 32;
    const int rows = L <= 32 ? 1 : 2;
    const auto b = getLocalBounds().toFloat();
    const float w = b.getWidth() / (float) perRow, h = b.getHeight() / (float) rows;
    return { b.getX() + w * (float) (k % perRow), b.getY() + h * (float) (k / perRow), w, h };
}

int StepGrid::stepAt (Point<float> pt) const
{
    for (int k = 0; k < length(); ++k) if (cellBounds (k).contains (pt)) return k;
    return -1;
}

void StepGrid::paint (Graphics& g)
{
    const auto pat = proc.getPattern();
    const int L = length();
    const int now = proc.seqStep.load();
    const bool running = proc.getParam ("seqOn") > 0.5f && now >= 0;
    for (int k = 0; k < L; ++k)
    {
        const auto& st = pat.steps[(size_t) k];
        auto c = cellBounds (k).reduced (L > 16 ? 1.5f : 3.0f, 3.0f);
        const bool beat = (k % 4) == 0;
        g.setColour (beat ? pal::panelHi.brighter (0.06f) : pal::panelHi);
        g.fillRoundedRectangle (c, 4.0f);
        const bool played = k < 32 ? ((shownLo >> k) & 1) != 0 : ((shownHi >> (k - 32)) & 1) != 0;
        if (st.on)
        {
            auto fill = c.reduced (2.0f);
            fill = fill.withTrimmedTop (fill.getHeight() * (1.0f - jlimit (0.05f, 1.0f, st.level)));
            const float a = running && ! played ? 0.3f : (st.chance < 0.999f ? 0.65f : 1.0f);
            g.setColour (pal::accent.withAlpha (a));
            g.fillRoundedRectangle (fill, 3.0f);
        }
        else if (running && played)
        {
            g.setColour (pal::violet.withAlpha (0.55f)); // not written, but Mutate added it this time round
            g.fillRoundedRectangle (c.reduced (2.0f).withTrimmedTop (c.getHeight() * 0.55f), 3.0f);
        }
        if (st.ratchet)
        {
            g.setColour (pal::goldHi);
            for (int r = 0; r < 3; ++r) g.fillRect (c.getX() + 4.0f + (float) r * 4.0f, c.getY() + 4.0f, 2.0f, 6.0f);
        }
        if (st.pitch != 0 && c.getWidth() > 20.0f)
        {
            g.setColour (pal::text); g.setFont (pal::font (10.5f, true));
            g.drawText ((st.pitch > 0 ? "+" : "") + String (st.pitch), c.withTrimmedTop (c.getHeight() - 14.0f), Justification::centred);
        }
        if (! st.lock) { g.setColour (pal::violet); g.fillEllipse (c.getRight() - 8.0f, c.getY() + 4.0f, 4.0f, 4.0f); }
        g.setColour (running && k == now ? pal::goldHi : pal::border);
        g.drawRoundedRectangle (c, 4.0f, running && k == now ? 2.0f : 1.0f);
    }
}

void StepGrid::tick()
{
    const int now = proc.seqStep.load();
    const uint64_t lo = proc.seqPlayedLo.load(), hi = proc.seqPlayedHi.load(), h = proc.getPattern().hash() ^ (uint64_t) length();
    if (now != shownStep || lo != shownLo || hi != shownHi || h != shownHash) { shownStep = now; shownLo = lo; shownHi = hi; shownHash = h; repaint(); }
}

void StepGrid::mouseDown (const MouseEvent& e)
{
    const int k = stepAt (e.position);
    if (k < 0) return;
    proc.noteUserActivity();
    if (e.mods.isPopupMenu()) { showStepMenu (k); return; }
    dragStep = k;
    dragged = false;
    dragStartLevel = proc.getPattern().steps[(size_t) k].level;
}

void StepGrid::mouseDrag (const MouseEvent& e)
{
    if (dragStep < 0 || std::abs (e.getDistanceFromDragStartY()) < 3) return;
    dragged = true;
    auto p = proc.getPattern();
    auto& st = p.steps[(size_t) dragStep];
    st.on = true;
    st.level = jlimit (0.05f, 1.0f, dragStartLevel - (float) e.getDistanceFromDragStartY() / (float) jmax (40, (int) cellBounds (dragStep).getHeight()));
    proc.setPattern (p);
    repaint();
}

void StepGrid::mouseUp (const MouseEvent&)
{
    if (dragStep >= 0 && ! dragged)
    {
        auto p = proc.getPattern();
        p.steps[(size_t) dragStep].on = ! p.steps[(size_t) dragStep].on;
        proc.setPattern (p);
        repaint();
    }
    dragStep = -1;
}

void StepGrid::showStepMenu (int k)
{
    const auto st = proc.getPattern().steps[(size_t) k];
    PopupMenu m, chance, pitch;
    m.addSectionHeader ("Step " + String (k + 1));
    for (int c : { 100, 75, 50, 25 }) chance.addItem (100 + c, String (c) + "%", true, std::abs (st.chance * 100.0f - (float) c) < 1.0f);
    for (int pt = 12; pt >= -12; --pt) pitch.addItem (300 + pt + 12, (pt > 0 ? "+" : "") + String (pt) + " st", true, st.pitch == pt);
    m.addItem (1, "On", true, st.on);
    m.addSubMenu ("Chance", chance);
    m.addSubMenu ("Pitch", pitch);
    m.addItem (2, "Always ratchet (3 x 1/32)", true, st.ratchet);
    m.addItem (3, "Same sound every time (unless swapped)", true, st.lock);
    m.addItem (4, "Pick a new sound for this step");
    Component::SafePointer<StepGrid> safe (this);
    m.showMenuAsync (PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (cellBounds (k).toNearestInt())),
                     [safe, k] (int r) { if (safe != nullptr) safe->handleStepMenu (k, r); });
}

void StepGrid::handleStepMenu (int k, int r)
{
    if (r == 0) return;
    auto p = proc.getPattern();
    auto& st = p.steps[(size_t) k];
    if (r == 1) st.on = ! st.on;
    else if (r == 2) st.ratchet = ! st.ratchet;
    else if (r == 3) st.lock = ! st.lock;
    else if (r == 4) st.seed = (uint32_t) Random::getSystemRandom().nextInt();
    else if (r >= 300) st.pitch = r - 312;
    else if (r >= 100) st.chance = (float) (r - 100) / 100.0f;
    proc.noteUserActivity();
    proc.setPattern (p);
    repaint();
}

// ============================================================ editor
ShardEditor::ShardEditor (ShardProcessor& p)
    : AudioProcessorEditor (p), proc (p),
      vel (p.apvts, "velSens", "Velocity"), out (p.apvts, "outGain", "Output"),
      metalType (p.apvts, "metalType"), metalKey (p.apvts, "metalKey", "Key"),
      metalMix (p.apvts, "metalMix", "Mix", 1), metalTune (p.apvts, "metalTune", "Tune", 1),
      metalDecay (p.apvts, "metalDecay", "Decay", 1), metalBright (p.apvts, "metalBright", "Bright", 1),
      crushOn (p.apvts, "crushOn", "ON"), crushSmooth (p.apvts, "crushSmooth", "Smooth"), crushBand (p.apvts, "crushBand"),
      crushRate (p.apvts, "crushRate", "Rate", 2), crushBits (p.apvts, "crushBits", "Bits", 2), crushDrift (p.apvts, "crushDrift", "Drift", 2),
      crushDrive (p.apvts, "crushDrive", "Drive", 2), crushXover (p.apvts, "crushXover", "X-over", 2), crushMix (p.apvts, "crushMix", "Mix", 2),
      gateOn (p.apvts, "gateOn", "Gate"), gateSync (p.apvts, "gateSync", "Sync"), gateDiv (p.apvts, "gateDiv"),
      attack (p.apvts, "attack", "Attack"), front (p.apvts, "front", "Front"), tailLevel (p.apvts, "tailLevel", "Tail Lvl"),
      tailDecay (p.apvts, "tailDecay", "Tail Decay"), gateMs (p.apvts, "gateMs", "Gate Time"),
      rollCount (p.apvts, "rollCount"), rollDiv (p.apvts, "rollDiv"),
      rollScatter (p.apvts, "rollScatter", "Scatter"), rollPitch (p.apvts, "rollPitch", "Pitch"), rollCrush (p.apvts, "rollCrush", "Crush"),
      rollFade (p.apvts, "rollFade", "Fade"), rollDrift (p.apvts, "rollDrift", "Drift"),
      holdOn (p.apvts, "holdOn", "Hold"), holdChop (p.apvts, "holdChop"),
      holdLoop (p.apvts, "holdLoop", "Loop"), holdDuty (p.apvts, "holdDuty", "Duty"), holdStep (p.apvts, "holdStep", "Step"),
      holdScan (p.apvts, "holdScan", "Scan"), release (p.apvts, "release", "Release"),
      widthLo (p.apvts, "widthLo", "Width Lo"), widthHi (p.apvts, "widthHi", "Width Hi"), spread (p.apvts, "spread", "Spread"),
      glueTail (p.apvts, "glueTail", "Glue Tail"), glueHits (p.apvts, "glueHits", "Glue Hits"),
      seqOn (p.apvts, "seqOn", "ON"), seqRepeats (p.apvts, "seqRepeats", "Repeats"), seqLength (p.apvts, "seqLength"),
      seqMutate (p.apvts, "seqMutate", "Mutate", 2), seqSwap (p.apvts, "seqSwap", "Swap", 2),
      seqRatchets (p.apvts, "seqRatchets", "Ratchets", 1), seqNote (p.apvts, "seqNote", "Transpose"),
      stepGrid (p)
{
    float savedScale = jlimit (0.6f, 1.5f, proc.editorScale.load()); // read before setResizable() can resize us
    if (! proc.scaleFromProject && ! ShardSettings::hasDefaultScale())
        if (auto* d = Desktop::getInstance().getDisplays().getPrimaryDisplay())
            savedScale = jlimit (0.6f, savedScale, 0.92f * (float) d->userBounds.getHeight() / (float) H); // first open: fit the screen
    content.setLookAndFeel (&look);
    content.painter = [this] (Graphics& g) { paintContent (g); };
    addAndMakeVisible (content);
    content.setBounds (0, 0, W, H);

    logo.setTooltip (shardhelp::helpFor ("ui.logo"));
    logo.onClick = [this] { showLogoMenu(); };
    logo.setColour (TextButton::textColourOffId, pal::accent);
    presetBtn.setTooltip (shardhelp::helpFor ("ui.preset"));
    presetBtn.onClick = [this] { showPresetMenu(); };
    prev.setTooltip (shardhelp::helpFor ("ui.prev"));
    next.setTooltip (shardhelp::helpFor ("ui.next"));
    prev.onClick = [this] { stepPreset (-1); };
    next.onClick = [this] { stepPreset (1); };
    save.setTooltip (shardhelp::helpFor ("ui.save"));
    save.onClick = [this] { askPresetName(); };
    undoBtn.setTooltip (shardhelp::helpFor ("ui.undo"));
    redoBtn.setTooltip (shardhelp::helpFor ("ui.redo"));
    undoBtn.onClick = [this] { doUndo (false); };
    redoBtn.onClick = [this] { doUndo (true); };
    varyBtn.setTooltip (shardhelp::helpFor ("ui.vary"));
    varyBtn.onClick = [this] { doVary(); };
    hitBtn.setTooltip (shardhelp::helpFor ("ui.audition"));
    hitBtn.onStateChange = [this] { const bool d = hitBtn.isDown(); if (d != hitDown) { hitDown = d; proc.playUiNote (60, d); } };
    activitySpy.onDown = [this] { proc.noteUserActivity(); };
    help.setTooltip (shardhelp::helpFor ("ui.help"));
    help.setClickingTogglesState (true);
    help.onClick = [this] { setHelp (help.getToggleState()); };
    message.setFont (pal::font (14.0f, true));
    message.setColour (Label::textColourId, pal::goldHi);
    message.setJustificationType (Justification::centredRight);

    // capture
    capIn.setTooltip (shardhelp::helpFor ("ui.capSource"));
    capOwn.setTooltip (shardhelp::helpFor ("ui.capSource"));
    capIn.onClick = [this] { proc.capSource = 0; refreshCapture(); };
    capOwn.onClick = [this] { proc.capSource = 1; refreshCapture(); };
    capLength.addItemList (ShardProcessor::captureLengths(), 1);
    capLength.setTooltip (shardhelp::helpFor ("ui.capLength"));
    capLength.onChange = [this] { proc.capLength = capLength.getSelectedItemIndex(); };
    for (int l = 0; l < sf::kLayers; ++l) capTarget.addItem (String ("Into ") + sf::layerName (l), l + 1);
    capTarget.setTooltip (shardhelp::helpFor ("ui.capTarget"));
    capTarget.onChange = [this] { proc.capTarget = capTarget.getSelectedItemIndex(); };
    capSlice.setTooltip (shardhelp::helpFor ("ui.capSlice"));
    capSlice.onClick = [this] { proc.capSlice = capSlice.getToggleState(); };
    capRec.setTooltip (shardhelp::helpFor ("ui.capRec"));
    capRec.onClick = [this] { toggleCapture(); };
    capStatus.setFont (pal::font (12.5f, true));
    capStatus.setColour (Label::textColourId, pal::dim);
    capStatus.setJustificationType (Justification::centred);

    seqPatternBtn.setTooltip (shardhelp::helpFor ("ui.seqPattern"));
    seqPatternBtn.onClick = [this] { showPatternMenu(); };
    for (Component* c : std::initializer_list<Component*> { &seqOn, &seqRepeats, &seqLength, &seqMutate, &seqSwap, &seqRatchets, &seqNote, &seqPatternBtn, &stepGrid })
        content.addAndMakeVisible (c);
    for (Component* c : std::initializer_list<Component*> {
             &logo, &presetBtn, &prev, &next, &save, &undoBtn, &redoBtn, &varyBtn, &hitBtn, &vel, &out, &help, &message,
             &metalType, &metalKey, &metalMix, &metalTune, &metalDecay, &metalBright,
             &crushOn, &crushSmooth, &crushBand, &crushRate, &crushBits, &crushDrift, &crushDrive, &crushXover, &crushMix,
             &gateOn, &gateSync, &gateDiv, &attack, &front, &tailLevel, &tailDecay, &gateMs,
             &rollCount, &rollDiv, &rollScatter, &rollPitch, &rollCrush, &rollFade, &rollDrift,
             &holdOn, &holdChop, &holdLoop, &holdDuty, &holdStep, &holdScan, &release,
             &widthLo, &widthHi, &spread, &glueTail, &glueHits,
             &capIn, &capOwn, &capLength, &capTarget, &capSlice, &capRec, &capStatus })
        content.addAndMakeVisible (c);
    for (int l = 0; l < sf::kLayers; ++l)
    {
        auto* c = cards.add (new LayerCard (p, l));
        c->pool.onMessage = [this] (const String& s) { flash (s); };
        content.addAndMakeVisible (c);
    }

    content.addMouseListener (&activitySpy, true);
    setWantsKeyboardFocus (true);
    layout();
    refreshCapture();
    help.setToggleState (ShardSettings::helpTips(), dontSendNotification);
    setHelp (help.getToggleState());

    setResizable (true, true);
    getConstrainer()->setFixedAspectRatio ((double) W / H);
    setResizeLimits (W * 6 / 10, H * 6 / 10, W * 15 / 10, H * 15 / 10);
    setSize (roundToInt (W * savedScale), roundToInt (H * savedScale));
    sizeReady = true;
    timerCallback();
    startTimerHz (30);
}

ShardEditor::~ShardEditor()
{
    stopTimer();
    content.removeMouseListener (&activitySpy);
    tips.reset();
    content.setLookAndFeel (nullptr);
}

void ShardEditor::layout()
{
    // ---- top bar
    auto bar = Rectangle<int> (12, 6, W - 24, 60);
    auto btn = [&] (Component& c, int w, int gap = 6) { c.setBounds (bar.removeFromLeft (w).withSizeKeepingCentre (w, 38)); bar.removeFromLeft (gap); };
    btn (logo, 130, 14);
    btn (prev, 34, 4); btn (presetBtn, 270, 4); btn (next, 34, 8); btn (save, 60, 10);
    btn (undoBtn, 36, 4); btn (redoBtn, 36, 18);
    btn (varyBtn, 70, 8); btn (hitBtn, 60, 10);
    help.setBounds (bar.removeFromRight (38).withSizeKeepingCentre (38, 38)); bar.removeFromRight (10);
    out.setBounds (bar.removeFromRight (74)); bar.removeFromRight (4);
    vel.setBounds (bar.removeFromRight (74)); bar.removeFromRight (8);
    message.setBounds (bar.withSizeKeepingCentre (bar.getWidth(), 24));

    // ---- layer cards
    auto row1 = Rectangle<int> (12, 74, W - 24, 336);
    const int cw = (row1.getWidth() - 30) / 4;
    for (int l = 0; l < sf::kLayers; ++l) { cards[l]->setBounds (row1.removeFromLeft (cw)); row1.removeFromLeft (10); }

    // ---- metal, crush, shape
    const int y2 = 420, h2 = 200;
    metalArea = { 12, y2, 372, h2 };
    crushArea = { metalArea.getRight() + 10, y2, 488, h2 };
    shapeArea = { crushArea.getRight() + 10, y2, W - 12 - (crushArea.getRight() + 10), h2 };
    auto head = [] (Rectangle<int> a) { return a.reduced (12, 0).withTrimmedTop (32).removeFromTop (28); };
    auto knobs = [] (Rectangle<int> a, std::initializer_list<Knob*> ks)
    {
        auto r = a.reduced (8, 0).withTrimmedTop (68).withTrimmedBottom (10);
        const int kw = r.getWidth() / (int) ks.size();
        for (auto* k : ks) k->setBounds (r.removeFromLeft (kw).reduced (2, 0));
    };
    {
        auto h = head (metalArea);
        metalType.setBounds (h.removeFromLeft (130)); h.removeFromLeft (8);
        metalKey.setBounds (h.removeFromLeft (64));
        knobs (metalArea, { &metalMix, &metalTune, &metalDecay, &metalBright });
    }
    {
        auto h = head (crushArea);
        crushOn.setBounds (h.removeFromLeft (52)); h.removeFromLeft (8);
        crushSmooth.setBounds (h.removeFromLeft (84)); h.removeFromLeft (8);
        crushBand.setBounds (h.removeFromLeft (210));
        knobs (crushArea, { &crushRate, &crushBits, &crushDrift, &crushDrive, &crushXover, &crushMix });
    }
    {
        auto h = head (shapeArea);
        gateOn.setBounds (h.removeFromLeft (64)); h.removeFromLeft (8);
        gateSync.setBounds (h.removeFromLeft (64)); h.removeFromLeft (8);
        gateDiv.setBounds (h.removeFromLeft (110));
        knobs (shapeArea, { &attack, &front, &tailLevel, &tailDecay, &gateMs });
    }

    // ---- roll, hold, width + glue, capture
    const int y3 = 630, h3 = 860 - 12 - y3;
    rollArea = { 12, y3, 430, h3 };
    holdArea = { rollArea.getRight() + 10, y3, 360, h3 };
    glueArea = { holdArea.getRight() + 10, y3, 236, h3 };
    capArea = { glueArea.getRight() + 10, y3, W - 12 - (glueArea.getRight() + 10), h3 };
    {
        auto h = head (rollArea);
        rollCount.setBounds (h.removeFromLeft (96)); h.removeFromLeft (8);
        rollDiv.setBounds (h.removeFromLeft (96));
        knobs (rollArea, { &rollScatter, &rollPitch, &rollCrush, &rollFade, &rollDrift });
    }
    {
        auto h = head (holdArea);
        holdOn.setBounds (h.removeFromLeft (64)); h.removeFromLeft (8);
        holdChop.setBounds (h.removeFromLeft (100));
        knobs (holdArea, { &holdLoop, &holdDuty, &holdStep, &holdScan, &release });
    }
    {
        auto r = glueArea.reduced (8, 0).withTrimmedTop (32).withTrimmedBottom (8);
        const int kh = r.getHeight() / 2, kw = r.getWidth() / 3;
        auto a = r.removeFromTop (kh), b = r;
        for (auto* k : { &widthLo, &widthHi, &spread }) k->setBounds (a.removeFromLeft (kw).reduced (2, 0));
        b.removeFromLeft (kw / 2);
        for (auto* k : { &glueTail, &glueHits }) k->setBounds (b.removeFromLeft (kw).reduced (2, 0));
    }
    {
        seqArea = { 12, 860, W - 24, H - 12 - 860 };
        auto r = seqArea.reduced (12, 0).withTrimmedTop (32).withTrimmedBottom (10);
        auto left = r.removeFromLeft (430);
        auto a = left.removeFromTop (28);
        seqOn.setBounds (a.removeFromLeft (52)); a.removeFromLeft (8);
        seqLength.setBounds (a.removeFromLeft (150)); a.removeFromLeft (8);
        seqRepeats.setBounds (a.removeFromLeft (90)); a.removeFromLeft (8);
        seqPatternBtn.setBounds (a);
        left.removeFromTop (6);
        const int kw = left.getWidth() / 4;
        for (auto* k : { &seqMutate, &seqSwap, &seqRatchets, &seqNote }) k->setBounds (left.removeFromLeft (kw).reduced (2, 0));
        r.removeFromLeft (14);
        stepGrid.setBounds (r);
    }
    {
        auto r = capArea.reduced (12, 0).withTrimmedTop (32).withTrimmedBottom (10);
        auto a = r.removeFromTop (28);
        const int hw = (a.getWidth() - 4) / 2;
        capIn.setBounds (a.removeFromLeft (hw)); a.removeFromLeft (4); capOwn.setBounds (a);
        r.removeFromTop (6);
        capLength.setBounds (r.removeFromTop (28)); r.removeFromTop (6);
        capTarget.setBounds (r.removeFromTop (28)); r.removeFromTop (6);
        auto c = r.removeFromTop (30);
        capSlice.setBounds (c.removeFromLeft (hw)); c.removeFromLeft (4); capRec.setBounds (c);
        r.removeFromTop (4);
        capStatus.setBounds (r);
    }
}

void ShardEditor::paintContent (Graphics& g)
{
    g.fillAll (pal::bg);
    auto section = [&] (Rectangle<int> r, const String& title, Colour c)
    {
        g.setColour (pal::panel); g.fillRoundedRectangle (r.toFloat(), 10.0f);
        g.setColour (pal::border); g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 10.0f, 1.0f);
        g.setColour (c); g.setFont (pal::font (14.0f, true));
        g.drawText (title, r.getX() + 14, r.getY() + 6, 300, 22, Justification::centredLeft);
    };
    section (metalArea, "METAL", pal::goldHi);
    section (crushArea, "CRUSH", pal::violet);
    section (shapeArea, "SHAPE + GATE", pal::accent);
    section (rollArea, "ROLL", pal::accent);
    section (holdArea, "HOLD", pal::accent);
    section (glueArea, "WIDTH + GLUE", pal::accent);
    section (capArea, "CAPTURE", pal::accent);
    section (seqArea, "SEQUENCER", pal::goldHi);
}

void ShardEditor::paint (Graphics& g) { g.fillAll (pal::bg); }

void ShardEditor::resized()
{
    const float scale = (float) getWidth() / (float) W;
    content.setTransform (AffineTransform::scale (scale));
    if (sizeReady) proc.editorScale = scale;
}

void ShardEditor::setHelp (bool on)
{
    if (on && tips == nullptr) tips = std::make_unique<TooltipWindow> (this, 450);
    if (! on) tips.reset();
    ShardSettings::setHelpTips (on);
}

void ShardEditor::flash (const String& s)
{
    message.setText (s, dontSendNotification);
    messageTicks = 120;
}

void ShardEditor::refreshCapture()
{
    capIn.setToggleState (proc.capSource == 0, dontSendNotification);
    capOwn.setToggleState (proc.capSource == 1, dontSendNotification);
    capLength.setSelectedItemIndex (proc.capLength, dontSendNotification);
    capTarget.setSelectedItemIndex (proc.capTarget, dontSendNotification);
    capSlice.setToggleState (proc.capSlice, dontSendNotification);
}

void ShardEditor::toggleCapture()
{
    if (proc.captureStatus() == ShardProcessor::capIdle) proc.armCapture();
    else proc.cancelCapture();
}

void ShardEditor::timerCallback()
{
    for (auto* c : cards) c->tick();
    stepGrid.tick();
    const int v = proc.stateVersion.load();
    if (v != seenVersion)
    {
        seenVersion = v;
        const auto& fp = ShardProcessor::factoryPresets();
        const int fi = proc.factoryIndex;
        presetBtn.setButtonText (fi >= 0 && fi < (int) fp.size() ? fp[(size_t) fi].category + " / " + fp[(size_t) fi].name : proc.getPresetName());
        for (auto* c : cards) c->pool.refresh();
        refreshCapture();
    }
    const bool sync = proc.getParam ("gateSync") > 0.5f;
    gateDiv.setVisible (sync);
    gateMs.setAlpha (sync ? 0.35f : 1.0f);
    gateMs.setEnabled (! sync);
    const int cs = proc.captureStatus();
    capRec.setButtonText (cs == ShardProcessor::capIdle ? "Record" : "Stop");
    capRec.setToggleState (cs != ShardProcessor::capIdle, dontSendNotification);
    capStatus.setText (cs == ShardProcessor::capRecording ? "Recording " + String (roundToInt (proc.captureProgress() * 100)) + "%"
                       : cs == ShardProcessor::capArmed ? "Starting..." : "Ready", dontSendNotification);
    if (auto m = proc.takeMessage(); m.isNotEmpty()) flash (m);
    if (messageTicks > 0 && --messageTicks == 0) message.setText ({}, dontSendNotification);
    undoBtn.setEnabled (proc.canUndo());
    redoBtn.setEnabled (proc.canRedo());
}

void ShardEditor::doUndo (bool redo)
{
    const bool done = redo ? proc.redo() : proc.undo();
    if (! done) flash (redo ? "Nothing to redo" : "Nothing to undo");
    for (auto* c : cards) c->pool.refresh();
    timerCallback();
}

void ShardEditor::doVary()
{
    proc.noteUserActivity();
    proc.vary();
    flash ("Varied: crush, roll, metal, starts and tone nudged");
}

bool ShardEditor::keyPressed (const KeyPress& k)
{
    const auto mods = k.getModifiers();
    if (! mods.isCommandDown()) return false;
    const int c = k.getKeyCode();
    if ((c == 'Z' || c == 'z') && mods.isShiftDown()) { doUndo (true); return true; }
    if (c == 'Z' || c == 'z') { doUndo (false); return true; }
    if (c == 'Y' || c == 'y') { doUndo (true); return true; }
    return false;
}

// ------------------------------------------------------------ menus
void ShardEditor::showLogoMenu()
{
    PopupMenu m;
    m.addSectionHeader ("Shardfall");
    m.addItem (1, "Help tips on hover", true, help.getToggleState());
    m.addItem (5, "Save every sound inside the project", true, proc.embedAll);
    m.addItem (2, "Open new windows at this size");
    m.addItem (3, "Reset window size");
    m.addItem (4, "Open the Shardfall folder (presets, settings)");
    Component::SafePointer<ShardEditor> safe (this);
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&logo), [safe] (int r) { if (safe != nullptr) safe->handleLogoMenu (r); });
}

void ShardEditor::handleLogoMenu (int r)
{
    if (r == 1) { help.setToggleState (! help.getToggleState(), dontSendNotification); setHelp (help.getToggleState()); }
    else if (r == 5)
    {
        proc.embedAll = ! proc.embedAll;
        flash (proc.embedAll ? "Projects will carry every sound (bigger files, nothing goes missing)"
                             : "Projects point to your sound files (captures and slices are still saved inside)");
    }
    else if (r == 2) { ShardSettings::setDefaultScale ((float) getWidth() / (float) W); flash ("New windows will open at this size"); }
    else if (r == 3) setSize (W, H);
    else if (r == 4) { ShardSettings::folder().createDirectory(); ShardSettings::folder().startAsProcess(); }
}

void ShardEditor::showPresetMenu()
{
    PopupMenu m;
    const auto& fp = ShardProcessor::factoryPresets();
    StringArray cats;
    for (auto& f : fp) cats.addIfNotAlreadyThere (f.category);
    for (auto& c : cats)
    {
        PopupMenu sub;
        for (int i = 0; i < (int) fp.size(); ++i)
            if (fp[(size_t) i].category == c) sub.addItem (1 + i, fp[(size_t) i].name, true, i == proc.factoryIndex);
        m.addSubMenu (c, sub);
    }
    const auto files = ShardSettings::presetsFolder().findChildFiles (File::findFiles, false, "*.shard");
    PopupMenu user;
    for (int i = 0; i < files.size(); ++i) user.addItem (1000 + i, files[i].getFileNameWithoutExtension());
    if (files.isEmpty()) user.addItem (999, "(none yet: use Save)", false);
    m.addSeparator();
    m.addSubMenu ("Your presets (with their sounds)", user);
    m.addItem (900, "Reset to defaults");
    Component::SafePointer<ShardEditor> safe (this);
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&presetBtn),
                     [safe, files] (int r) { if (safe != nullptr) safe->handlePresetMenu (r, files); });
}

void ShardEditor::handlePresetMenu (int r, const Array<File>& files)
{
    if (r == 0) return;
    proc.noteUserActivity();
    if (r >= 1000 && r - 1000 < files.size()) { if (! proc.loadUserPreset (files[r - 1000])) flash ("Couldn't read that preset"); }
    else if (r == 900) { proc.resetToDefaults(); proc.setPresetInfo ("Init", -1); }
    else if (r >= 1 && r < 900) proc.applyFactoryPreset (r - 1);
}

void ShardEditor::stepPreset (int delta)
{
    proc.noteUserActivity();
    const int n = (int) ShardProcessor::factoryPresets().size();
    const int fi = proc.factoryIndex.load();
    const int cur = fi < 0 ? (delta > 0 ? -1 : 0) : fi;
    proc.applyFactoryPreset (((cur + delta) % n + n) % n);
}

void ShardEditor::askPresetName()
{
    auto* w = new AlertWindow ("Save preset", "Name your preset (its sounds are saved with it):", MessageBoxIconType::NoIcon);
    w->setLookAndFeel (&look);
    w->addTextEditor ("name", proc.getPresetName() == "Init" ? String() : proc.getPresetName());
    w->addButton ("Save", 1, KeyPress (KeyPress::returnKey));
    w->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
    Component::SafePointer<ShardEditor> safe (this);
    w->enterModalState (true, ModalCallbackFunction::create ([safe, w] (int r)
                        {
                            const auto name = w->getTextEditorContents ("name");
                            w->setLookAndFeel (nullptr);
                            if (safe != nullptr && r == 1) safe->savePresetNamed (name);
                        }), true);
}

void ShardEditor::savePresetNamed (const String& name)
{
    flash (proc.saveUserPreset (name) ? "Saved " + name + " with its sounds" : "Couldn't save that name");
}

void ShardEditor::showPatternMenu()
{
    PopupMenu m;
    const auto names = ShardProcessor::starterPatternNames();
    m.addSectionHeader ("Measured from the SRA tracks");
    for (int i = 0; i < names.size(); ++i) m.addItem (1 + i, names[i]);
    m.addSeparator();
    m.addItem (100, "Copy bar 1 to the other bars");
    m.addItem (1 + names.size() + 1, "Random");
    m.addItem (1 + names.size(), "Clear");
    Component::SafePointer<ShardEditor> safe (this);
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&seqPatternBtn), [safe] (int r) { if (safe != nullptr) safe->handlePatternMenu (r); });
}

void ShardEditor::handlePatternMenu (int r)
{
    if (r == 0) return;
    proc.noteUserActivity();
    if (r == 100)
    {
        auto p = proc.getPattern();
        for (int k = 16; k < sf::kMaxSteps; ++k) p.steps[(size_t) k] = p.steps[(size_t) (k % 16)];
        proc.setPattern (p);
        flash ("Bar 1 copied to bars 2-4");
        return;
    }
    proc.loadStarterPattern (r - 1);
    const auto names = ShardProcessor::starterPatternNames();
    flash (r - 1 < names.size() ? "Pattern: " + names[r - 1] + " (turn the sequencer on and press play)" : "Pattern changed");
}
