#include "PluginEditor.h"

using namespace juce;
using namespace gsui;

//==============================================================================
GsLookAndFeel::GsLookAndFeel()
{
    setColour (ResizableWindow::backgroundColourId, Pal::bg);
    setColour (Slider::textBoxTextColourId, Pal::text);
    setColour (Label::textColourId, Pal::text);
    setColour (ComboBox::backgroundColourId, Pal::panelHi);
    setColour (ComboBox::textColourId, Pal::text);
    setColour (ComboBox::outlineColourId, Pal::outline);
    setColour (ComboBox::arrowColourId, Pal::accent);
    setColour (PopupMenu::backgroundColourId, Pal::panel);
    setColour (PopupMenu::textColourId, Pal::text);
    setColour (PopupMenu::highlightedBackgroundColourId, Pal::accent.withAlpha (0.35f));
    setColour (TextButton::buttonColourId, Pal::panelHi);
    setColour (TextButton::textColourOffId, Pal::text);
    setColour (ToggleButton::textColourId, Pal::text);
    setColour (ToggleButton::tickColourId, Pal::accent);
    setColour (ToggleButton::tickDisabledColourId, Pal::dim);
    setColour (MidiKeyboardComponent::keyDownOverlayColourId, Pal::accent.withAlpha (0.7f));
    setColour (MidiKeyboardComponent::mouseOverKeyOverlayColourId, Pal::accent.withAlpha (0.3f));
}

void GsLookAndFeel::drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos,
                                    float start, float end, Slider&)
{
    auto r = Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (4.0f);
    const float size = jmin (r.getWidth(), r.getHeight());
    r = r.withSizeKeepingCentre (size, size);
    const auto c = r.getCentre();
    const float radius = size * 0.5f;
    const float angle = start + pos * (end - start);

    Path track;
    track.addCentredArc (c.x, c.y, radius - 3, radius - 3, 0, start, end, true);
    g.setColour (Pal::outline);
    g.strokePath (track, PathStrokeType (3.5f, PathStrokeType::curved, PathStrokeType::rounded));

    Path value;
    value.addCentredArc (c.x, c.y, radius - 3, radius - 3, 0, start, angle, true);
    g.setColour (Pal::accent);
    g.strokePath (value, PathStrokeType (3.5f, PathStrokeType::curved, PathStrokeType::rounded));

    g.setColour (Pal::panelHi);
    g.fillEllipse (r.reduced (8.0f));
    g.setColour (Pal::text);
    const Point<float> tip (c.x + std::sin (angle) * (radius - 11), c.y - std::cos (angle) * (radius - 11));
    const Point<float> base (c.x + std::sin (angle) * (radius * 0.25f), c.y - std::cos (angle) * (radius * 0.25f));
    g.drawLine ({ base, tip }, 2.2f);
}

void GsLookAndFeel::drawButtonBackground (Graphics& g, Button& b, const Colour&, bool over, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    const bool on = b.getToggleState();
    g.setColour (down ? Pal::accent.withAlpha (0.5f) : on ? Pal::accent.withAlpha (0.28f)
                 : over ? Pal::panelHi.brighter (0.15f) : Pal::panelHi);
    g.fillRoundedRectangle (r, 5.0f);
    g.setColour (on ? Pal::accent : Pal::accent.withAlpha (0.55f));
    g.drawRoundedRectangle (r, 5.0f, on ? 1.5f : 1.0f);
}

void GsLookAndFeel::drawComboBox (Graphics& g, int w, int h, bool, int, int, int, int, ComboBox&)
{
    auto r = Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
    g.setColour (Pal::panelHi);
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (Pal::outline);
    g.drawRoundedRectangle (r, 4.0f, 1.0f);
    Path arrow;
    const float ax = (float) w - 14.0f, ay = (float) h * 0.5f;
    arrow.addTriangle (ax - 4, ay - 2, ax + 4, ay - 2, ax, ay + 3);
    g.setColour (Pal::accent);
    g.fillPath (arrow);
}

//==============================================================================
Knob::Knob (AudioProcessorValueTreeState& s, const String& id, const String& cap) : caption (cap)
{
    slider.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (Slider::TextBoxBelow, false, 80, 16);
    slider.setColour (Slider::textBoxOutlineColourId, Pal::bg.withAlpha (0.0f));
    slider.setColour (Slider::textBoxBackgroundColourId, Pal::bg.withAlpha (0.0f));
    addAndMakeVisible (slider);
    attachment = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (s, id, slider);
    if (auto* p = s.getParameter (id))
        slider.setDoubleClickReturnValue (true, p->convertFrom0to1 (p->getDefaultValue()));
}

void Knob::resized() { slider.setBounds (getLocalBounds().withTrimmedTop (16)); }

void Knob::paint (Graphics& g)
{
    g.setColour (Pal::dim);
    g.setFont (FontOptions (11.5f, Font::bold));
    g.drawText (caption.toUpperCase(), getLocalBounds().removeFromTop (16), Justification::centred);
}

Choice::Choice (AudioProcessorValueTreeState& s, const String& id, const String& cap) : caption (cap)
{
    if (auto* p = dynamic_cast<AudioParameterChoice*> (s.getParameter (id)))
        box.addItemList (p->choices, 1);
    addAndMakeVisible (box);
    attachment = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (s, id, box);
}

void Choice::resized()
{
    auto r = getLocalBounds().withTrimmedTop (16);
    box.setBounds (r.withSizeKeepingCentre (jmin (r.getWidth() - 6, 104), 24));
}

void Choice::paint (Graphics& g)
{
    g.setColour (Pal::dim);
    g.setFont (FontOptions (11.5f, Font::bold));
    g.drawText (caption.toUpperCase(), getLocalBounds().removeFromTop (16), Justification::centred);
}

//==============================================================================
WaveformView::WaveformView (GrainShaperProcessor& p) : proc (p)
{
    dots.resize (256);
    startTimerHz (30);
}

Rectangle<float> WaveformView::waveArea() const { return getLocalBounds().toFloat().reduced (10.0f, 8.0f); }
float WaveformView::xToNorm (float x) const { auto a = waveArea(); return jlimit (0.0f, 1.0f, (x - a.getX()) / a.getWidth()); }
float WaveformView::normToX (float n) const { auto a = waveArea(); return a.getX() + n * a.getWidth(); }

void WaveformView::timerCallback()
{
    numDots = proc.getEngine().getGrainDots (dots.data(), (int) dots.size());
    playhead = proc.getEngine().getPlayhead();
    repaint();
}

void WaveformView::paint (Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    g.setColour (Pal::panel);
    g.fillRoundedRectangle (bounds, 8.0f);
    g.setColour (dragHover ? Pal::accent : Pal::outline);
    g.drawRoundedRectangle (bounds.reduced (0.5f), 8.0f, dragHover ? 2.0f : 1.0f);

    auto area = waveArea();
    if (GrainShaperProcessor::isFX()) { paintLive (g, area); return; }
    auto sample = proc.getSample();
    if (sample == nullptr || sample->peaks.empty())
    {
        g.setColour (Pal::dim);
        g.setFont (FontOptions (17.0f));
        g.drawText ("Drag a sample here  (WAV, AIFF, FLAC, OGG, MP3)  or click Load Sample",
                    area, Justification::centred);
        return;
    }

    auto* a = proc.apvts.getRawParameterValue (PID::regionStart);
    auto* b = proc.apvts.getRawParameterValue (PID::regionEnd);
    float rs = a->load(), re = b->load();
    if (re < rs) std::swap (rs, re);
    const float pos = proc.apvts.getRawParameterValue (PID::position)->load();
    const float spray = proc.apvts.getRawParameterValue (PID::spray)->load();

    // dim outside region
    const float x0 = normToX (rs), x1 = normToX (re);

    // waveform
    const auto& peaks = sample->peaks;
    const float mid = area.getCentreY(), half = area.getHeight() * 0.48f;
    const int w = (int) area.getWidth();
    for (int px = 0; px < w; ++px)
    {
        const float n0 = (float) px / (float) w, n1 = (float) (px + 1) / (float) w;
        const size_t i0 = (size_t) (n0 * (float) peaks.size());
        const size_t i1 = jmax (i0 + 1, (size_t) (n1 * (float) peaks.size()));
        float lo = 0, hi = 0;
        for (size_t i = i0; i < jmin (i1, peaks.size()); ++i) { lo = jmin (lo, peaks[i].first); hi = jmax (hi, peaks[i].second); }
        const float x = area.getX() + (float) px;
        const bool inside = x >= x0 && x <= x1;
        g.setColour (inside ? Pal::accent2.withAlpha (0.75f) : Pal::dim.withAlpha (0.35f));
        g.drawVerticalLine ((int) x, mid - hi * half, mid - lo * half + 1.0f);
    }

    g.setColour (Pal::bg.withAlpha (0.45f));
    g.fillRect (Rectangle<float> (area.getX(), area.getY(), x0 - area.getX(), area.getHeight()));
    g.fillRect (Rectangle<float> (x1, area.getY(), area.getRight() - x1, area.getHeight()));

    // spray zone around position
    const float px = normToX (rs + pos * (re - rs));
    const bool samplerMode = proc.apvts.getRawParameterValue (PID::engineMode)->load() > 0.5f;
    const float sprayW = samplerMode ? 0.0f : spray * (x1 - x0);
    g.setColour (Pal::accent.withAlpha (0.10f));
    g.fillRect (Rectangle<float> (px - sprayW * 0.5f, area.getY(), sprayW, area.getHeight()));

    // region handles
    for (float hx : { x0, x1 })
    {
        g.setColour (Pal::text.withAlpha (0.85f));
        g.drawLine (hx, area.getY(), hx, area.getBottom(), 1.5f);
        Path tab;
        tab.addTriangle (hx - 6, area.getY() - 6, hx + 6, area.getY() - 6, hx, area.getY() + 4);
        g.fillPath (tab);
    }

    // position marker
    g.setColour (Pal::accent);
    g.drawLine (px, area.getY(), px, area.getBottom(), 2.0f);

    // grain cloud
    for (int i = 0; i < numDots; ++i)
    {
        const auto& d = dots[(size_t) i];
        const float gx = normToX (d.samplePos);
        const float gy = mid - d.pan * half * 0.85f;
        const float env = std::sin (MathConstants<float>::pi * jlimit (0.0f, 1.0f, d.life));
        const float r = 2.5f + 4.5f * env;
        g.setColour (Pal::accent.withAlpha (0.25f + 0.65f * env));
        g.fillEllipse (gx - r, gy - r, r * 2, r * 2);
    }

    // scanning playhead
    if (playhead >= 0.0f)
    {
        g.setColour (Pal::text.withAlpha (0.6f));
        const float hx = normToX (playhead);
        g.drawLine (hx, area.getY(), hx, area.getBottom(), 1.0f);
    }

    g.setColour (Pal::dim);
    g.setFont (FontOptions (12.0f));
    g.drawText (String (sample->seconds(), 2) + " s", area.removeFromBottom (14), Justification::bottomRight);
}

void WaveformView::paintLive (Graphics& g, Rectangle<float> area)
{
    // the last few seconds of the track's audio, scrolling: oldest on the left, "now" on the right
    const int w = std::max (1, (int) area.getWidth());
    proc.getLivePeaks (livePeaks, w);
    const float mid = area.getCentreY(), half = area.getHeight() * 0.46f;
    float peak = 0.0f;
    for (int px = 0; px < w; ++px)
    {
        const auto [lo, hi] = livePeaks[(size_t) px];
        peak = std::max (peak, std::max (-lo, hi));
        g.setColour (Pal::accent2.withAlpha (0.65f));
        g.drawVerticalLine ((int) area.getX() + px, mid - hi * half, mid - lo * half + 1.0f);
    }
    const bool holding = proc.apvts.getRawParameterValue (PID::hold)->load() > 0.5f;
    if (peak < 0.0005f)
    {
        g.setColour (Pal::dim);
        g.setFont (FontOptions (16.0f));
        g.drawText ("Waiting for audio from this track... (put Grain Shaper FX after the sound you want to shape)",
                    area, Justification::centred);
    }

    // Position = how far back (0 = now, at the right edge)
    const float pos = proc.apvts.getRawParameterValue (PID::position)->load();
    const float spray = proc.apvts.getRawParameterValue (PID::spray)->load();
    const bool sampler = proc.apvts.getRawParameterValue (PID::engineMode)->load() > 0.5f;
    const float px = normToX (1.0f - pos);
    if (! sampler)
    {
        g.setColour (Pal::accent.withAlpha (0.10f));
        const float sw = spray * area.getWidth();
        g.fillRect (Rectangle<float> (px - sw * 0.5f, area.getY(), sw, area.getHeight()));
    }
    g.setColour (Pal::accent);
    g.drawLine (px, area.getY(), px, area.getBottom(), 2.0f);

    for (int i = 0; i < numDots; ++i)
    {
        const auto& d = dots[(size_t) i];
        const float gx = normToX (d.samplePos);
        const float gy = mid - d.pan * half * 0.85f;
        const float env = std::sin (MathConstants<float>::pi * jlimit (0.0f, 1.0f, d.life));
        const float r = 2.5f + 4.5f * env;
        g.setColour (Pal::accent.withAlpha (0.25f + 0.65f * env));
        g.fillEllipse (gx - r, gy - r, r * 2, r * 2);
    }
    if (sampler && playhead >= 0.0f)
    {
        g.setColour (Pal::text.withAlpha (0.6f));
        const float hx = normToX (playhead);
        g.drawLine (hx, area.getY(), hx, area.getBottom(), 1.0f);
    }

    g.setColour (Pal::dim);
    g.setFont (FontOptions (12.0f));
    auto labels = area.removeFromBottom (14);
    g.drawText (String (GrainShaperProcessor::kLiveWindowSeconds, 0) + " s ago", labels, Justification::bottomLeft);
    g.setColour (holding ? Pal::accent2 : Pal::dim);
    g.drawText (holding ? "HOLD" : "now", labels, Justification::bottomRight);
}

WaveformView::Drag WaveformView::hitDrag (float x) const
{
    if (GrainShaperProcessor::isFX()) return Drag::Position;
    float rs = proc.apvts.getRawParameterValue (PID::regionStart)->load();
    float re = proc.apvts.getRawParameterValue (PID::regionEnd)->load();
    if (std::abs (x - normToX (rs)) < 8) return Drag::Start;
    if (std::abs (x - normToX (re)) < 8) return Drag::End;
    return Drag::Position;
}

void WaveformView::mouseMove (const MouseEvent& e)
{
    if (GrainShaperProcessor::isFX()) { setMouseCursor (MouseCursor::PointingHandCursor); return; }
    const auto d = proc.getSample() ? hitDrag (e.position.x) : Drag::None;
    setMouseCursor (d == Drag::Start || d == Drag::End ? MouseCursor::LeftRightResizeCursor
                    : d == Drag::Position ? MouseCursor::PointingHandCursor : MouseCursor::NormalCursor);
}

static const char* dragParam (int d)
{
    return d == 1 ? PID::regionStart : d == 2 ? PID::regionEnd : PID::position;
}

void WaveformView::setParam (const char* id, float v)
{
    if (auto* p = proc.apvts.getParameter (id))
        p->setValueNotifyingHost (p->convertTo0to1 (v));
}
void WaveformView::beginGesture (const char* id) { if (auto* p = proc.apvts.getParameter (id)) p->beginChangeGesture(); }
void WaveformView::endGesture (const char* id)   { if (auto* p = proc.apvts.getParameter (id)) p->endChangeGesture(); }

void WaveformView::mouseDown (const MouseEvent& e)
{
    if (GrainShaperProcessor::isFX())
    {
        dragging = Drag::Position;
        beginGesture (PID::position);
        mouseDrag (e);
        return;
    }
    if (proc.getSample() == nullptr) return;
    dragging = hitDrag (e.position.x);
    beginGesture (dragParam ((int) dragging));
    mouseDrag (e);
}

void WaveformView::mouseDrag (const MouseEvent& e)
{
    if (dragging == Drag::None) return;
    const float n = xToNorm (e.position.x);
    if (GrainShaperProcessor::isFX()) { setParam (PID::position, 1.0f - n); return; }   // right edge = now
    const float rs = proc.apvts.getRawParameterValue (PID::regionStart)->load();
    const float re = proc.apvts.getRawParameterValue (PID::regionEnd)->load();
    if (dragging == Drag::Start)      setParam (PID::regionStart, jmin (n, re - 0.002f));
    else if (dragging == Drag::End)   setParam (PID::regionEnd, jmax (n, rs + 0.002f));
    else if (re > rs)                 setParam (PID::position, jlimit (0.0f, 1.0f, (n - rs) / (re - rs)));
}

void WaveformView::mouseUp (const MouseEvent&)
{
    if (dragging != Drag::None) endGesture (dragParam ((int) dragging));
    dragging = Drag::None;
}

bool WaveformView::isInterestedInFileDrag (const StringArray& files)
{
    for (auto& f : files) if (gs::isAudioFile (f)) return true;
    return false;
}

void WaveformView::filesDropped (const StringArray& files, int, int)
{
    dragHover = false;
    for (auto& f : files)
        if (gs::isAudioFile (f))
        {
            if (onFileDropped) onFileDropped (File (f));
            break;
        }
    repaint();
}

//==============================================================================
GrainShaperEditor::GrainShaperEditor (GrainShaperProcessor& p)
    : AudioProcessorEditor (p), proc (p), waveform (p), rhythm (p),
      keyboard (p.keyboardState, MidiKeyboardComponent::horizontalKeyboard)
{
    setLookAndFeel (&lnf);

    addAndMakeVisible (waveform);
    waveform.onMessage = [this] (const String& m) { statusLabel.setText (m, dontSendNotification); };
    waveform.onFileDropped = [this] (const File& f) { loadDroppedFile (f); };

    addAndMakeVisible (loadButton);
    loadButton.onClick = [this] { openLoadDialog(); };
    modeBox.addItemList (gs::engineModeNames(), 1);
    modeBox.setTooltip ("Granular: play the sample as a cloud of grains. Sampler: plain sample playback, pitched by the keys. The Rhythm lanes work in both");
    loopToggle.setTooltip ("Sampler mode: loop the region while the note is held (off = play once)");
    addAndMakeVisible (modeBox);
    addAndMakeVisible (loopToggle);
    scrubBox.addItemList (gs::scrubModeNames(), 1);
    scrubBox.setTooltip ("Sampler mode - how the Position rhythm lane moves playback. Tape Scrub: smooth moves bend speed and pitch like tape. "
                         "Keep Pitch: moves become small jumps, pitch never changes. Jump & Blend: every move is a crossfaded jump");
    addAndMakeVisible (scrubBox);
    qualityBox.addItemList (gs::qualityNames(), 1);
    qualityBox.setTooltip ("Playback quality when the sample is pitched. Normal: lowest CPU. High: clean, low CPU (default). "
                           "Best: band-limited, no aliasing even when pitched far up");
    addAndMakeVisible (qualityBox);
    qualityAttachment = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, PID::quality, qualityBox);
    xfadeSlider.setSliderStyle (Slider::LinearBar);
    xfadeSlider.setColour (Slider::trackColourId, Pal::accent.withAlpha (0.45f));
    xfadeSlider.setColour (Slider::backgroundColourId, Pal::panelHi);
    xfadeSlider.setColour (Slider::textBoxOutlineColourId, Pal::outline);
    xfadeSlider.setColour (Slider::textBoxTextColourId, Pal::text);
    xfadeSlider.setTooltip ("Sampler mode: loop crossfade length - longer smooths loop points in any material");
    xfadeSlider.setTextValueSuffix ("");
    addAndMakeVisible (xfadeSlider);
    xfadeAttachment = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, PID::loopXfade, xfadeSlider);
    snapToggle.setTooltip ("Sampler mode: move the start and loop points to the nearest zero crossing of both channels");
    addAndMakeVisible (snapToggle);
    snapAttachment = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, PID::zeroSnap, snapToggle);
    scrubAttachment = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, PID::scrubMode, scrubBox);
    modeAttachment = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, PID::engineMode, modeBox);
    loopAttachment = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, PID::loop, loopToggle);
    modeBox.onChange = [this] { updateModeControls(); };
    addAndMakeVisible (presetButton);
    addAndMakeVisible (savePresetButton);
    presetButton.onClick = [this] { showPresetMenu(); };
    savePresetButton.onClick = [this] { savePreset(); };
    presetButton.setTooltip ("Instrument presets: the sample, every knob and the whole rhythm");
    savePresetButton.setTooltip ("Save the sample, every knob and the whole rhythm as a preset");

    sampleLabel.setFont (FontOptions (14.0f));
    sampleLabel.setColour (Label::textColourId, Pal::text);
    addAndMakeVisible (sampleLabel);
    statusLabel.setFont (FontOptions (13.0f));
    statusLabel.setColour (Label::textColourId, Colour (0xffff6b6b));
    statusLabel.setJustificationType (Justification::centredRight);
    addAndMakeVisible (statusLabel);
    sampleLabel.setInterceptsMouseClicks (false, false);   // drops on the name strip still reach the waveform
    statusLabel.setInterceptsMouseClicks (false, false);

    // GRAIN
    knob (PID::position, "Position");
    choice (PID::scanMode, "Scan");
    knob (PID::scanSpeed, "Scan Speed");
    knob (PID::spray, "Spray");
    knob (PID::size, "Size");
    knob (PID::density, "Density");
    choice (PID::window, "Window");
    knob (PID::reverse, "Reverse");
    // PITCH / SPACE
    knob (PID::pitch, "Pitch");
    knob (PID::fine, "Fine");
    knob (PID::pitchRandom, "Random");
    knob (PID::detune, "Detune");
    knob (PID::panSpread, "Pan Spread");
    knob (PID::width, "Width");
    // ENVELOPE / FILTER / OUTPUT
    knob (PID::attack, "Attack");
    knob (PID::decay, "Decay");
    knob (PID::sustain, "Sustain");
    knob (PID::release, "Release");
    choice (PID::filterType, "Filter");
    knob (PID::cutoff, "Cutoff");
    knob (PID::resonance, "Resonance");
    knob (PID::volume, "Volume");

    addAndMakeVisible (keyTrack);
    keyTrackAttachment = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, PID::keyTrack, keyTrack);
    addAndMakeVisible (originalPitchToggle);
    holdToggle.setTooltip ("Hold: freeze the last few seconds of the track's audio and keep playing it");
    holdAttachment = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, PID::hold, holdToggle);
    knob (PID::mix, "Mix");
    if (GrainShaperProcessor::isFX())
    {
        addAndMakeVisible (holdToggle);
        loadButton.setVisible (false);
        keyboard.setVisible (false);
        keyTrack.setVisible (false);
        for (auto* id : { PID::attack, PID::decay, PID::sustain, PID::release })
            if (auto* c = byId[id]) c->setVisible (false);
    }
    else if (auto* c = byId[PID::mix]) c->setVisible (false);
    originalPitchToggle.setTooltip ("Always play the sample at its original pitch: keys, Pitch, Fine, Random, Detune and the Pitch lane are ignored");
    originalPitchAttachment = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, PID::originalPitch, originalPitchToggle);
    originalPitchToggle.onClick = [this] { updatePitchControls(); };

    addAndMakeVisible (rhythm);

    keyboard.setAvailableRange (24, 108);
    keyboard.setLowestVisibleKey (36);
    keyboard.setKeyWidth (18.0f);
    keyboard.setColour (MidiKeyboardComponent::whiteNoteColourId, Colour (0xffe8e4dc));
    keyboard.setColour (MidiKeyboardComponent::blackNoteColourId, Colour (0xff1a1a1a));
    addAndMakeVisible (keyboard);

    proc.addChangeListener (this);
    updateSampleLabel();
    updateModeControls();
    setSize (1120, 880);
}

GrainShaperEditor::~GrainShaperEditor()
{
    proc.removeChangeListener (this);
    setLookAndFeel (nullptr);
}

Knob& GrainShaperEditor::knob (const char* id, const char* caption)
{
    knobs.push_back (std::make_unique<Knob> (proc.apvts, id, caption));
    addAndMakeVisible (*knobs.back());
    byId[id] = knobs.back().get();
    return *knobs.back();
}

Choice& GrainShaperEditor::choice (const char* id, const char* caption)
{
    choices.push_back (std::make_unique<Choice> (proc.apvts, id, caption));
    addAndMakeVisible (*choices.back());
    byId[id] = choices.back().get();
    return *choices.back();
}

void GrainShaperEditor::updatePitchControls()
{
    const bool locked = originalPitchToggle.getToggleState();
    for (auto* id : { PID::pitch, PID::fine, PID::pitchRandom, PID::detune })
        if (auto* c = byId[id]) { c->setEnabled (! locked); c->setAlpha (locked ? 0.3f : 1.0f); }
    keyTrack.setEnabled (! locked);
    keyTrack.setAlpha (locked ? 0.3f : 1.0f);
}

void GrainShaperEditor::updateModeControls()
{
    updatePitchControls();
    const bool sampler = modeBox.getSelectedItemIndex() == 1;
    const bool fx = GrainShaperProcessor::isFX();
    loopToggle.setVisible (sampler && ! fx);
    scrubBox.setVisible (sampler && ! fx);
    xfadeSlider.setVisible (sampler && ! fx);
    snapToggle.setVisible (sampler && ! fx);
    // switching to Sampler by hand: if the level and attack are still at their defaults,
    // make playback transparent (0 dB, 1 ms attack keeps transients)
    const int idx = modeBox.getSelectedItemIndex();
    if (lastModeIndex >= 0 && idx == 1 && lastModeIndex != 1)
    {
        const float vol = proc.apvts.getRawParameterValue (PID::volume)->load();
        const float att = proc.apvts.getRawParameterValue (PID::attack)->load();
        if (std::abs (vol + 6.0f) < 0.01f && std::abs (att - 0.01f) < 0.0001f)
        {
            proc.setParam (PID::volume, 0.0f);
            proc.setParam (PID::attack, 0.001f);
        }
    }
    lastModeIndex = idx;
    // grain-only controls do nothing in Sampler mode
    for (auto* id : { PID::scanMode, PID::scanSpeed, PID::spray, PID::size, PID::density, PID::window })
        if (auto* c = byId[id]) { c->setEnabled (! sampler); c->setAlpha (sampler ? 0.3f : 1.0f); }
    if (auto* k = dynamic_cast<gsui::Knob*> (byId[PID::position]))
        k->slider.setTooltip (sampler ? "Sampler mode: where playback starts in the region" : "Where in the region the grains read from");
    if (auto* k = dynamic_cast<gsui::Knob*> (byId[PID::reverse]))
        k->slider.setTooltip (sampler ? "Sampler mode: 50 % or more plays the sample backwards" : "Chance that a grain plays backwards");
    repaint();
}

void GrainShaperEditor::changeListenerCallback (ChangeBroadcaster*)
{
    updateSampleLabel();
    updateModeControls();
    rhythm.refresh();
    waveform.repaint();
}

bool GrainShaperEditor::isInterestedInFileDrag (const StringArray& files)
{
    for (auto& f : files) if (gs::isAudioFile (f)) return true;
    return false;
}

void GrainShaperEditor::filesDropped (const StringArray& files, int, int)
{
    waveform.setDragHover (false);
    for (auto& f : files)
        if (gs::isAudioFile (f)) { loadDroppedFile (File (f)); return; }
}

bool GrainShaperEditor::isInterestedInTextDrag (const String& text)
{
    return gs::audioFileFromDragText (text) != File();
}

void GrainShaperEditor::textDropped (const String& text, int, int)
{
    waveform.setDragHover (false);
    auto f = gs::audioFileFromDragText (text);
    if (f != File()) loadDroppedFile (f);
}

void GrainShaperEditor::loadDroppedFile (const File& f)
{
    statusLabel.setColour (Label::textColourId, Pal::accent2);
    statusLabel.setText ("Loading " + f.getFileName() + "...", dontSendNotification);
    Component::SafePointer<GrainShaperEditor> safe (this);
    proc.loadSampleFileAsync (f, [safe] (Result r)
    {
        if (safe == nullptr) return;
        safe->statusLabel.setColour (Label::textColourId, Colour (0xffff6b6b));
        safe->statusLabel.setText (r.wasOk() ? String() : r.getErrorMessage(), dontSendNotification);
    });
}

void GrainShaperEditor::showPresetMenu()
{
    PopupMenu menu, factory, user;
    const auto& list = gs::rhythm::factoryPresets();
    for (int i = 0; i < (int) list.size(); ++i)
        if (! list[(size_t) i].sound.empty())
            factory.addItem (1 + i, list[(size_t) i].name);
    auto files = GrainShaperProcessor::userPresetFolder().findChildFiles (File::findFiles, false, "*.gspreset");
    files.sort();
    for (int i = 0; i < files.size(); ++i) user.addItem (1000 + i, files[i].getFileNameWithoutExtension());
    if (files.isEmpty()) user.addItem (-1, "(none saved yet)", false);
    menu.addSectionHeader ("Sound designs (keep your sample)");
    menu.addSubMenu ("Factory", factory);
    menu.addSectionHeader ("Full presets (sample + settings)");
    menu.addSubMenu ("My Presets", user);
    menu.addItem (900, "Open preset file...");
    menu.addItem (901, "Show presets folder");
    menu.addSeparator();
    menu.addItem (902, "Reset to Init (keep sample)");
    if (! GrainShaperProcessor::isFX()) menu.addItem (903, "Reset to Init and clear sample");
    menu.showMenuAsync (PopupMenu::Options().withTargetComponent (presetButton), [this, files] (int r)
    {
        if (r <= 0) return;
        if (r == 902 || r == 903) { proc.resetToInit (r == 903); statusLabel.setText ({}, dontSendNotification); return; }
        if (r == 901) { auto f = GrainShaperProcessor::userPresetFolder(); f.createDirectory(); f.revealToUser(); return; }
        if (r == 900)
        {
            chooser = std::make_unique<FileChooser> ("Open a Grain Shaper preset", GrainShaperProcessor::userPresetFolder(), "*.gspreset");
            chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this] (const FileChooser& fc)
            {
                auto f = fc.getResult();
                if (f == File()) return;
                auto res = proc.loadPresetFile (f);
                statusLabel.setText (res.wasOk() ? String() : res.getErrorMessage(), dontSendNotification);
            });
            return;
        }
        if (r >= 1000)
        {
            auto res = proc.loadPresetFile (files[r - 1000]);
            statusLabel.setText (res.wasOk() ? String() : res.getErrorMessage(), dontSendNotification);
            return;
        }
        proc.applySoundDesign (gs::rhythm::factoryPresets()[(size_t) (r - 1)]);
    });
}

void GrainShaperEditor::savePreset()
{
    auto* w = new AlertWindow ("Save Preset", GrainShaperProcessor::isFX() ? "Saves every knob and the whole rhythm.\nName:"
                                                                           : "Saves the sample, every knob and the whole rhythm.\nName:",
                               MessageBoxIconType::NoIcon, this);
    w->addTextEditor ("name", proc.getPresetName() == "Init" ? String ("My Preset") : proc.getPresetName());
    w->addButton ("Save", 1, KeyPress (KeyPress::returnKey));
    w->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
    w->enterModalState (true, ModalCallbackFunction::create ([this, w] (int result)
    {
        if (result != 1) return;
        const auto name = File::createLegalFileName (w->getTextEditorContents ("name").trim());
        if (name.isEmpty()) return;
        auto res = proc.savePresetFile (GrainShaperProcessor::userPresetFolder().getChildFile (name + ".gspreset"), name);
        statusLabel.setText (res.wasOk() ? String() : res.getErrorMessage(), dontSendNotification);
    }), true);
}

void GrainShaperEditor::updateSampleLabel()
{
    presetButton.setButtonText (proc.getPresetName() + String::fromUTF8 ("  \xe2\x96\xbe"));
    if (GrainShaperProcessor::isFX())
        sampleLabel.setText ("Live input from this track", dontSendNotification);
    else if (auto s = proc.getSample())
        sampleLabel.setText (s->name + "   " + String (s->seconds(), 2) + " s   "
                             + String (roundToInt (s->sampleRate)) + " Hz", dontSendNotification);
    else
        sampleLabel.setText ("No sample loaded", dontSendNotification);
}

void GrainShaperEditor::openLoadDialog()
{
    chooser = std::make_unique<FileChooser> ("Load a sample", File::getSpecialLocation (File::userMusicDirectory),
                                             "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3;*.m4a;*.caf");
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                          [this] (const FileChooser& fc)
                          {
                              auto f = fc.getResult();
                              if (f == File()) return;
                              loadDroppedFile (f);
                          });
}

namespace
{
    struct Section { const char* title; std::vector<const char*> ids; float weight; };
}

void GrainShaperEditor::paint (Graphics& g)
{
    g.fillAll (Pal::bg);

    auto header = getLocalBounds().removeFromTop (46).reduced (16, 0);
    g.setColour (Pal::accent);
    g.setFont (FontOptions (22.0f, Font::bold));
    g.drawText ("GRAIN", header.removeFromLeft (76), Justification::centredLeft);
    g.setColour (Pal::text);
    g.drawText (GrainShaperProcessor::isFX() ? "SHAPER FX" : "SHAPER", header.removeFromLeft (130), Justification::centredLeft);

    for (auto& [title, r] : sectionRects)
    {
        g.setColour (Pal::panel);
        g.fillRoundedRectangle (r.toFloat(), 8.0f);
        g.setColour (Pal::outline);
        g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 8.0f, 1.0f);
        g.setColour (Pal::accent);
        g.setFont (FontOptions (12.0f, Font::bold));
        g.drawText (title, r.reduced (12, 6).removeFromTop (14), Justification::centredLeft);
    }
}

void GrainShaperEditor::resized()
{
    auto area = getLocalBounds();
    auto header = area.removeFromTop (46).reduced (16, 9);
    const bool fx = GrainShaperProcessor::isFX();
    header.removeFromLeft (fx ? 210 : 180);
    if (! fx)
    {
        loadButton.setBounds (header.removeFromLeft (100));
        header.removeFromLeft (8);
    }
    modeBox.setBounds (header.removeFromLeft (96));
    header.removeFromLeft (6);
    qualityBox.setBounds (header.removeFromLeft (84));
    header.removeFromLeft (10);
    savePresetButton.setBounds (header.removeFromRight (100));
    header.removeFromRight (6);
    presetButton.setBounds (header.removeFromRight (150));
    header.removeFromRight (10);
    // Sampler-only controls
    loopToggle.setBounds (header.removeFromLeft (60));
    scrubBox.setBounds (header.removeFromLeft (112));
    header.removeFromLeft (6);
    xfadeSlider.setBounds (header.removeFromLeft (78).reduced (0, 2));
    header.removeFromLeft (6);
    snapToggle.setBounds (header.removeFromLeft (112));

    area.reduce (12, 0);
    if (! fx)
    {
        keyboard.setBounds (area.removeFromBottom (70).reduced (0, 6));
        keyboard.setKeyWidth ((float) keyboard.getWidth() / 50.0f); // C1..C8 = 50 white keys
    }
    else
        area.removeFromBottom (10);

    waveform.setBounds (area.removeFromTop (160));
    statusLabel.setBounds (waveform.getBounds().reduced (14, 6).removeFromTop (18).removeFromRight (420));
    sampleLabel.setBounds (waveform.getBounds().reduced (12, 4).removeFromTop (18).removeFromLeft (420));
    sampleLabel.setFont (FontOptions (12.5f));
    sampleLabel.setColour (Label::textColourId, Pal::text.withAlpha (0.8f));
    area.removeFromTop (8);

    sectionRects.clear();
    auto layoutRow = [this] (Rectangle<int> row, const std::vector<Section>& sections)
    {
        float total = 0; for (auto& s : sections) total += s.weight;
        const int gap = 8;
        const int usable = row.getWidth() - gap * ((int) sections.size() - 1);
        for (size_t i = 0; i < sections.size(); ++i)
        {
            const auto& s = sections[i];
            const int w = i + 1 == sections.size() ? row.getWidth() : roundToInt (usable * s.weight / total);
            auto r = row.removeFromLeft (w);
            row.removeFromLeft (gap);
            sectionRects.push_back ({ s.title, r });
            auto inner = r.reduced (4, 4).withTrimmedTop (16);
            const int cw = inner.getWidth() / (int) s.ids.size();
            for (auto* id : s.ids)
            {
                auto cell = inner.removeFromLeft (cw);
                if (String (id) == PID::hold)
                    holdToggle.setBounds (cell.withSizeKeepingCentre (cell.getWidth() - 4, 28));
                else if (String (id) == PID::keyTrack && GrainShaperProcessor::isFX())
                    originalPitchToggle.setBounds (cell.withSizeKeepingCentre (cell.getWidth() - 2, 28));
                else if (String (id) == PID::keyTrack)
                {
                    auto both = cell.withSizeKeepingCentre (cell.getWidth() - 2, 56);
                    keyTrack.setBounds (both.removeFromTop (28));
                    originalPitchToggle.setBounds (both);
                }
                else if (auto* c = byId[id])
                    c->setBounds (cell);
            }
        }
    };

    const int rowH = 100;
    layoutRow (area.removeFromTop (rowH), { { "GRAIN", { PID::position, PID::scanMode, PID::scanSpeed, PID::spray,
                                                         PID::size, PID::density, PID::window, PID::reverse }, 8 },
                                            { "SPACE", { PID::panSpread, PID::width }, 2 },
                                            { "OUTPUT", { PID::volume }, 1.1f } });
    area.removeFromTop (8);
    layoutRow (area.removeFromTop (rowH), { { "PITCH", { PID::pitch, PID::fine, PID::pitchRandom, PID::detune, PID::keyTrack }, 5.4f },
                                            fx ? Section { "FX", { PID::mix, PID::hold }, 3 }
                                               : Section { "ENVELOPE", { PID::attack, PID::decay, PID::sustain, PID::release }, 4 },
                                            { "FILTER", { PID::filterType, PID::cutoff, PID::resonance }, 3 } });
    area.removeFromTop (8);
    rhythm.setBounds (area.withTrimmedBottom (2));
    repaint();
}
