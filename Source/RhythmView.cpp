#include "PluginEditor.h"

using namespace juce;
using namespace gsui;
namespace R = gs::rhythm;

//==============================================================================
LaneTab::LaneTab (GrainShaperProcessor& p, int l) : proc (p), lane (l)
{
    setTooltip ("Click to edit this lane. Click it again (or click its dot) to turn the lane on/off.");
    setMouseCursor (MouseCursor::PointingHandCursor);
}

Rectangle<float> LaneTab::led() const { return getLocalBounds().toFloat().removeFromLeft (24.0f).withSizeKeepingCentre (10.0f, 10.0f); }

void LaneTab::toggleLane()
{
    const bool on = proc.apvts.getRawParameterValue (PID::laneOn (lane))->load() > 0.5f;
    proc.setParam (PID::laneOn (lane), on ? 0.0f : 1.0f);
    repaint();
}

void LaneTab::mouseDown (const MouseEvent& e)
{
    if (e.getNumberOfClicks() > 1) return;               // the second click of a double-click: handled below
    wasSelectedOnPress = selected;
    if (led().expanded (6.0f).contains (e.position)) { toggleLane(); return; }
    if (selected) toggleLane();                           // clicking the lane you are on switches it on/off
    else if (onSelect) onSelect (lane);                   // otherwise show this lane for editing
}

void LaneTab::mouseDoubleClick (const MouseEvent& e)
{
    // double-clicking a lane you were not on: select it (first click) and switch it on/off (here)
    if (! wasSelectedOnPress && ! led().expanded (6.0f).contains (e.position)) toggleLane();
}

void LaneTab::paint (Graphics& g)
{
    const bool on = proc.apvts.getRawParameterValue (PID::laneOn (lane))->load() > 0.5f;
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (selected ? Pal::panelHi.brighter (0.12f) : Pal::panelHi);
    g.fillRoundedRectangle (r, 5.0f);
    g.setColour (selected ? Pal::accent : Pal::outline);
    g.drawRoundedRectangle (r, 5.0f, selected ? 1.6f : 1.0f);
    if (selected)
    {
        g.setColour (Pal::accent);
        g.fillRect (r.removeFromBottom (3.0f).reduced (8.0f, 0.0f));
    }
    auto l = led();
    if (on)
    {
        g.setColour (Pal::accent.withAlpha (0.35f));
        g.fillEllipse (l.expanded (3.0f));
        g.setColour (Pal::accent);
        g.fillEllipse (l);
    }
    else
    {
        g.setColour (Pal::dim.withAlpha (0.6f));
        g.drawEllipse (l, 1.5f);
    }
    g.setColour (on ? Pal::text : Pal::dim);
    g.setFont (FontOptions (12.5f, Font::bold));
    g.drawText (R::laneName (lane).toUpperCase(), getLocalBounds().withTrimmedLeft (22), Justification::centred);
}

//==============================================================================
CurveEditor::CurveEditor (GrainShaperProcessor& p) : proc (p) {}

Rectangle<float> CurveEditor::plot() const { return getLocalBounds().toFloat().withTrimmedLeft (48.0f).reduced (6.0f, 8.0f); }
float CurveEditor::toX (float nx) const { auto r = plot(); return r.getX() + nx * r.getWidth(); }
float CurveEditor::toY (float ny) const { auto r = plot(); return r.getBottom() - ny * r.getHeight(); }
float CurveEditor::fromX (float px) const { auto r = plot(); return jlimit (0.0f, 1.0f, (px - r.getX()) / r.getWidth()); }
float CurveEditor::fromY (float py) const { auto r = plot(); return jlimit (0.0f, 1.0f, (r.getBottom() - py) / r.getHeight()); }

int CurveEditor::steps() const
{
    const int rate = (int) proc.apvts.getRawParameterValue (PID::laneRate (lane))->load();
    return R::gridSteps (rate, proc.getLaneGrid (lane));
}

float CurveEditor::snapX (float nx, bool free) const
{
    if (free) return nx;
    const float n = (float) steps();
    return std::round (nx * n) / n;
}

float CurveEditor::snapY (float ny) const
{
    if (lane == R::Pitch && proc.apvts.getRawParameterValue (PID::pitchSnap)->load() > 0.5f)
    {
        const float depth = proc.apvts.getRawParameterValue (PID::laneDepth (lane))->load();
        if (depth > 0.0f)
            return jlimit (0.0f, 1.0f, 0.5f + std::round ((ny - 0.5f) * 2.0f * depth) / (2.0f * depth));
    }
    return ny;
}

int CurveEditor::hitPoint (Point<float> p) const
{
    int best = -1; float bestD = 9.0f;
    for (int i = 0; i < (int) pts.size(); ++i)
    {
        const float d = p.getDistanceFrom ({ toX (pts[(size_t) i].x), toY (pts[(size_t) i].y) });
        if (d < bestD) { bestD = d; best = i; }
    }
    return best;
}

int CurveEditor::segmentAt (float nx) const
{
    for (int i = (int) pts.size() - 2; i >= 0; --i)
        if (pts[(size_t) i].x <= nx) return i;
    return 0;
}

void CurveEditor::commit()
{
    proc.setLanePoints (lane, pts);
    repaint();
}

void CurveEditor::paintCell (float nx, float ny)
{
    const int n = steps();
    const int cell = jlimit (0, n - 1, (int) (nx * (float) n));
    R::paintBlock (pts, (float) cell / (float) n, (float) (cell + 1) / (float) n, snapY (ny));
    commit();
}

void CurveEditor::toggleCell (float nx, bool firstClick)
{
    const int n = steps();
    const int cell = jlimit (0, n - 1, (int) (nx * (float) n));
    const float x0 = (float) cell / (float) n, x1 = (float) (cell + 1) / (float) n;
    if (firstClick)
        paintLevel = R::evaluate (pts, (x0 + x1) * 0.5f) > 0.5f ? 0.0f : 1.0f;
    if ((R::evaluate (pts, (x0 + x1) * 0.5f) > 0.5f) == (paintLevel > 0.5f)) return;
    R::paintBlock (pts, x0, x1, paintLevel);
    commit();
}

void CurveEditor::mouseMove (const MouseEvent& e)
{
    if (lane == R::Trigger) { setMouseCursor (MouseCursor::PointingHandCursor); return; }
    if (tool != Tool::Point) { setMouseCursor (MouseCursor::CrosshairCursor); return; }
    pts = proc.getLanePoints (lane);
    const int h = hitPoint (e.position);
    if (h != hover) { hover = h; repaint(); }
    setMouseCursor (h >= 0 ? MouseCursor::DraggingHandCursor : MouseCursor::CrosshairCursor);
}

void CurveEditor::mouseDown (const MouseEvent& e)
{
    pts = proc.getLanePoints (lane);
    const float nx = fromX (e.position.x), ny = fromY (e.position.y);

    if (lane == R::Trigger)
    {
        drag = Drag::Paint;
        toggleCell (nx, true);
        return;
    }

    if (tool == Tool::Draw && ! e.mods.isPopupMenu())
    {
        drag = Drag::Paint;
        paintCell (nx, ny);
        return;
    }

    const int hit = hitPoint (e.position);
    if (e.mods.isPopupMenu() && hit >= 0)
    {
        if (hit > 0 && hit < (int) pts.size() - 1) { pts.erase (pts.begin() + hit); commit(); }
        drag = Drag::None;
        return;
    }
    if (e.mods.isPopupMenu() || e.mods.isAltDown())
    {
        drag = Drag::Bend;
        dragIndex = segmentAt (nx);
        bendStart = pts[(size_t) dragIndex].curve;
        bendStartY = e.position.y;
        return;
    }
    if (hit >= 0)
    {
        drag = Drag::Point;
        dragIndex = hit;
        return;
    }
    // add a point
    const float x = snapX (nx, e.mods.isShiftDown());
    R::Point np { x, snapY (ny), 0.0f };
    size_t at = 0;
    while (at < pts.size() && pts[at].x <= x) ++at;
    if (at == 0) at = 1;
    if (at >= pts.size()) at = pts.size() - 1;
    pts.insert (pts.begin() + (long) at, np);
    drag = Drag::Point;
    dragIndex = (int) at;
    commit();
}

void CurveEditor::mouseDrag (const MouseEvent& e)
{
    const float nx = fromX (e.position.x), ny = fromY (e.position.y);
    if (drag == Drag::Paint) { if (lane == R::Trigger) toggleCell (nx, false); else paintCell (nx, ny); return; }
    if (drag == Drag::Bend && isPositiveAndBelow (dragIndex, (int) pts.size() - 1))
    {
        const auto& a = pts[(size_t) dragIndex];
        const auto& b = pts[(size_t) dragIndex + 1];
        const float up = (bendStartY - e.position.y) / 120.0f;
        pts[(size_t) dragIndex].curve = jlimit (-1.0f, 1.0f, bendStart + up * (b.y > a.y ? -1.0f : 1.0f));
        commit();
        return;
    }
    if (drag == Drag::Point && isPositiveAndBelow (dragIndex, (int) pts.size()))
    {
        auto& p = pts[(size_t) dragIndex];
        const bool endpoint = dragIndex == 0 || dragIndex == (int) pts.size() - 1;
        if (! endpoint)
        {
            const float lo = pts[(size_t) dragIndex - 1].x, hi = pts[(size_t) dragIndex + 1].x;
            p.x = jlimit (lo, hi, snapX (nx, e.mods.isShiftDown()));
        }
        p.y = snapY (ny);
        // keep the curve's start and end level joined so the loop is seamless
        if (dragIndex == 0 && pts.size() > 1 && e.mods.isCommandDown()) pts.back().y = p.y;
        proc.setLanePoints (lane, pts);  // no normalise of our working copy while dragging
        repaint();
    }
}

void CurveEditor::mouseUp (const MouseEvent&)
{
    if (drag != Drag::None)
    {
        R::normalise (pts);
        proc.setLanePoints (lane, pts);
    }
    drag = Drag::None;
    dragIndex = -1;
    repaint();
}

void CurveEditor::mouseDoubleClick (const MouseEvent& e)
{
    if (tool != Tool::Point || lane == R::Trigger) return;
    pts = proc.getLanePoints (lane);
    const int hit = hitPoint (e.position);
    if (hit > 0 && hit < (int) pts.size() - 1)
        pts.erase (pts.begin() + hit);
    else if (hit < 0)
        pts[(size_t) segmentAt (fromX (e.position.x))].curve = 0.0f;
    commit();
}

void CurveEditor::paint (Graphics& g)
{
    auto r = plot();
    g.setColour (Pal::bg);
    g.fillRoundedRectangle (r.expanded (4.0f), 6.0f);

    const bool on = proc.apvts.getRawParameterValue (PID::laneOn (lane))->load() > 0.5f;
    const float depth = proc.apvts.getRawParameterValue (PID::laneDepth (lane))->load();
    const int n = steps();
    const int rate = (int) proc.apvts.getRawParameterValue (PID::laneRate (lane))->load();
    const double cycle = R::rateBeats (rate);

    // grid: cells, beats, bars
    for (int i = 0; i <= n; ++i)
    {
        const float x = toX ((float) i / (float) n);
        const double beat = cycle * i / n;
        const bool bar = std::abs (std::fmod (beat, 4.0)) < 1e-6 || std::abs (std::fmod (beat, 4.0) - 4.0) < 1e-6;
        const bool isBeat = std::abs (beat - std::round (beat)) < 1e-6;
        g.setColour (bar ? Pal::dim.withAlpha (0.55f) : isBeat ? Pal::outline.brighter (0.25f) : Pal::outline.withAlpha (0.7f));
        g.drawVerticalLine (roundToInt (x), r.getY(), r.getBottom());
    }
    if (R::isBipolar (lane))
    {
        g.setColour (Pal::dim.withAlpha (0.4f));
        g.drawHorizontalLine (roundToInt (toY (0.5f)), r.getX(), r.getRight());
    }
    if (lane == R::Pitch && depth > 0 && depth <= 24 && proc.apvts.getRawParameterValue (PID::pitchSnap)->load() > 0.5f)
    {
        g.setColour (Pal::outline.withAlpha (0.35f));
        for (int s = -(int) depth; s <= (int) depth; ++s)
            g.drawHorizontalLine (roundToInt (toY (0.5f + (float) s / (2.0f * depth))), r.getX(), r.getRight());
    }

    // y labels
    String top, mid, bottom;
    switch (lane)
    {
        case R::Volume:   top = "100%"; bottom = String (roundToInt ((1.0f - depth) * 100)) + "%"; break;
        case R::Position: top = "+" + String (roundToInt (depth * 50)) + "%"; mid = "0"; bottom = "-" + String (roundToInt (depth * 50)) + "%"; break;
        case R::Pitch:    top = "+" + String (roundToInt (depth)) + " st"; mid = "0"; bottom = "-" + String (roundToInt (depth)) + " st"; break;
        case R::Filter:   top = "open"; bottom = "-" + String (depth, 1) + " oct"; break;
        case R::Pan:      top = "R"; mid = "C"; bottom = "L"; break;
        case R::Density:  top = "x" + String (std::pow (2.0f, depth), 1); mid = "x1"; bottom = "/" + String (std::pow (2.0f, depth), 1); break;
        default: break;
    }
    g.setColour (Pal::dim);
    g.setFont (FontOptions (11.0f));
    auto lab = getLocalBounds().toFloat().withWidth (46.0f);
    g.drawText (top, lab.withY (r.getY() - 2).withHeight (14), Justification::centredRight);
    if (mid.isNotEmpty()) g.drawText (mid, lab.withY (toY (0.5f) - 7).withHeight (14), Justification::centredRight);
    g.drawText (bottom, lab.withY (r.getBottom() - 12).withHeight (14), Justification::centredRight);

    const auto p = drag != Drag::None ? pts : proc.getLanePoints (lane);
    const auto col = on ? Pal::accent : Pal::dim;

    if (lane == R::Trigger)
    {
        const int repeats = jlimit (1, 8, roundToInt (depth));
        for (int i = 0; i < n; ++i)
        {
            const float x0 = toX ((float) i / (float) n), x1 = toX ((float) (i + 1) / (float) n);
            const bool hit = R::evaluate (p, ((float) i + 0.5f) / (float) n) > 0.5f;
            auto cell = Rectangle<float> (x0, r.getY(), x1 - x0, r.getHeight() - 20.0f).reduced (jmin (3.0f, (x1 - x0) * 0.15f), 6.0f);
            if (hit)
            {
                g.setColour (col.withAlpha (0.8f));
                g.fillRoundedRectangle (cell, 3.0f);
                g.setColour (Pal::bg.withAlpha (0.7f));
                for (int k = 1; k < repeats; ++k)
                    g.drawVerticalLine (roundToInt (cell.getX() + cell.getWidth() * (float) k / (float) repeats), cell.getY() + 4, cell.getBottom() - 4);
            }
            else
            {
                g.setColour (Pal::outline.withAlpha (0.5f));
                g.drawRoundedRectangle (cell, 3.0f, 1.0f);
            }
        }
        const float ph = proc.getModulator().getPhase (lane);
        g.setColour (Pal::text.withAlpha (0.7f));
        g.drawVerticalLine (roundToInt (toX (ph)), r.getY(), r.getBottom());
        if (! on)
        {
            g.setColour (Pal::dim);
            g.setFont (FontOptions (13.0f));
            g.drawText ("Lane off - double-click the TRIGGER tab or press On", r.reduced (8), Justification::topRight);
        }
        g.setColour (Pal::dim);
        g.setFont (FontOptions (12.0f));
        g.drawText ("Click cells to add or remove grain hits. While Trigger is on, grains only start on hits.",
                    r.withTrimmedLeft (4).removeFromBottom (16), Justification::centredLeft);
        return;
    }

    // curve (as played: with the lane's Slope)
    const int slopeMode = (int) proc.apvts.getRawParameterValue (PID::laneSlope (lane))->load();
    const float slopeAmt = proc.apvts.getRawParameterValue (PID::laneSlopeAmt (lane))->load();
    const auto eff = R::applySlope (p, n, slopeMode, slopeAmt);
    Path line, fill;
    const float baseY = R::isBipolar (lane) ? toY (0.5f) : r.getBottom();
    line.startNewSubPath (toX (eff.front().x), toY (eff.front().y));
    fill.startNewSubPath (toX (0.0f), baseY);
    fill.lineTo (toX (eff.front().x), toY (eff.front().y));
    for (size_t i = 0; i + 1 < eff.size(); ++i)
    {
        const auto& pa = eff[i];
        const auto& pb = eff[i + 1];
        if (std::abs (pa.curve) > 0.001f && pb.x > pa.x)
            for (int k = 1; k < 24; ++k)
            {
                const float t = (float) k / 24.0f;
                const float x = toX (pa.x + (pb.x - pa.x) * t), y = toY (pa.y + (pb.y - pa.y) * R::bend (t, pa.curve));
                line.lineTo (x, y); fill.lineTo (x, y);
            }
        line.lineTo (toX (pb.x), toY (pb.y));
        fill.lineTo (toX (pb.x), toY (pb.y));
    }
    fill.lineTo (r.getRight(), baseY);
    fill.closeSubPath();
    g.setColour (col.withAlpha (0.16f));
    g.fillPath (fill);
    g.setColour (col);
    g.strokePath (line, PathStrokeType (2.0f));

    // points
    if (tool == Tool::Point)
        for (int i = 0; i < (int) p.size(); ++i)
        {
            const float x = toX (p[(size_t) i].x), y = toY (p[(size_t) i].y);
            const float rad = (i == hover || i == dragIndex) ? 5.5f : 4.0f;
            g.setColour (Pal::bg);
            g.fillEllipse (x - rad, y - rad, rad * 2, rad * 2);
            g.setColour (col.brighter (0.3f));
            g.drawEllipse (x - rad, y - rad, rad * 2, rad * 2, 1.6f);
        }

    // playhead + live value
    const float ph = proc.getModulator().getPhase (lane);
    const float phx = toX (ph);
    g.setColour (Pal::text.withAlpha (0.7f));
    g.drawVerticalLine (roundToInt (phx), r.getY(), r.getBottom());
    if (on)
    {
        const float vy = toY (proc.getModulator().getValue (lane));
        g.setColour (Pal::accent2);
        g.fillEllipse (phx - 4, vy - 4, 8, 8);
    }

    if (! on)
    {
        g.setColour (Pal::dim);
        g.setFont (FontOptions (13.0f));
        g.drawText ("Lane off - draw on it, press On, or double-click its tab", r.reduced (8), Justification::topRight);
    }
    else if (lane == R::Pitch && proc.apvts.getRawParameterValue (PID::originalPitch)->load() > 0.5f)
    {
        g.setColour (Pal::accent2);
        g.setFont (FontOptions (13.0f));
        g.drawText ("Original Pitch is on - this lane is ignored", r.reduced (8), Justification::topRight);
    }
}

//==============================================================================
RhythmView::RhythmView (GrainShaperProcessor& p) : proc (p), curve (p)
{
    for (int l = 0; l < R::NumLanes; ++l)
    {
        auto* t = tabs.add (new LaneTab (proc, l));
        t->onSelect = [this] (int lane2) { selectLane (lane2); };
        addAndMakeVisible (t);
    }

    auto setupLabel = [this] (Label& lab, const String& text)
    {
        lab.setText (text, dontSendNotification);
        lab.setFont (FontOptions (11.5f, Font::bold));
        lab.setColour (Label::textColourId, Pal::dim);
        lab.setJustificationType (Justification::centredRight);
        addAndMakeVisible (lab);
    };
    setupLabel (rateLabel, "RATE");
    setupLabel (gridLabel, "GRID");
    setupLabel (depthLabel, "DEPTH");
    setupLabel (smoothLabel, "GLIDE");
    smoothSlider.setTooltip ("Glide: smooths every change in this lane over a fixed time");
    autoSmoothToggle.setTooltip ("Smooth: big jumps in this lane glide over a soft S-curve (up to ~40 ms) so they don't click; small moves stay quick");
    addAndMakeVisible (autoSmoothToggle);
    setupLabel (swingLabel, "SWING");
    setupLabel (modeLabel, "MODE");
    setupLabel (hzLabel, "HZ");
    setupLabel (declickLabel, "DE-CLICK");
    declickSlider.setTooltip ("Shortest volume / pan change a rhythm lane can make. Higher = softer gate edges, lower = snappier (may click)");
    setupLabel (slopeLabel, "SLOPE");
    slopeBox.addItemList (R::slopeNames(), 1);
    slopeBox.setTooltip ("HALion-style slope: turn hard steps into ramps on rising edges, falling edges or all edges");
    rateBox.onChange = [this] { updateLaneControls(); curve.repaint(); };
    editButton.onClick = [this] { showEditMenu(); };
    editButton.setTooltip ("Copy, paste, invert, reverse, shift or randomize this lane");

    rateBox.addItemList (R::rateNames(), 1);
    gridBox.addItemList (R::gridNames(), 1);
    modeBox.addItemList ({ "Sync", "Retrigger" }, 1);
    gridBox.onChange = [this] { proc.setLaneGrid (lane, gridBox.getSelectedItemIndex()); curve.repaint(); };
    rateBox.setTooltip ("How long one cycle of the drawn rhythm lasts (D = dotted, T = triplet)");
    gridBox.setTooltip ("Snap grid for points and the Draw tool");
    modeBox.setTooltip ("Sync: follows Ableton's transport. Retrigger: restarts with each new note");

    for (auto* s : { &depthSlider, &smoothSlider, &swingSlider, &hzSlider, &slopeAmtSlider, &declickSlider })
    {
        s->setSliderStyle (Slider::LinearBar);
        s->setColour (Slider::trackColourId, Pal::accent.withAlpha (0.45f));
        s->setColour (Slider::backgroundColourId, Pal::panelHi);
        s->setColour (Slider::textBoxOutlineColourId, Pal::outline);
        s->setColour (Slider::textBoxTextColourId, Pal::text);
        addAndMakeVisible (s);
    }

    pointTool.setClickingTogglesState (true);
    drawTool.setClickingTogglesState (true);
    pointTool.setRadioGroupId (4712);
    drawTool.setRadioGroupId (4712);
    pointTool.setToggleState (true, dontSendNotification);
    pointTool.setTooltip ("Click to add points, drag to move, double-click to delete. Alt-drag or right-drag a segment to bend it. Shift = no snap");
    drawTool.setTooltip ("Paint step blocks on the grid");
    pointTool.onClick = [this] { curve.tool = CurveEditor::Tool::Point; curve.repaint(); };
    drawTool.onClick  = [this] { curve.tool = CurveEditor::Tool::Draw; curve.repaint(); };
    shapesButton.onClick = [this] { showShapesMenu(); };
    presetsButton.onClick = [this] { showPresetsMenu(); };
    saveButton.onClick = [this] { saveUserRhythm(); };
    clearButton.onClick = [this] { proc.setLanePoints (lane, R::flat (R::neutralY (lane)), false); curve.repaint(); };

    for (auto* c : std::initializer_list<Component*> { &onToggle, &rateBox, &gridBox, &modeBox, &pointTool, &drawTool,
                                                       &shapesButton, &clearButton, &presetsButton, &saveButton, &snapToggle, &curve,
                                                       &slopeBox, &editButton })
        addAndMakeVisible (c);

    modeAtt  = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, PID::rhythmMode, modeBox);
    swingAtt = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, PID::swing, swingSlider);
    declickAtt = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, PID::declick, declickSlider);
    snapAtt  = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, PID::pitchSnap, snapToggle);
    snapToggle.onClick = [this] { curve.repaint(); };

    selectLane (0);
    startTimerHz (30);
}

void RhythmView::selectLane (int l)
{
    lane = jlimit (0, R::NumLanes - 1, l);
    for (int i = 0; i < tabs.size(); ++i) { tabs[i]->selected = i == lane; tabs[i]->repaint(); }

    onAtt.reset(); rateAtt.reset(); depthAtt.reset(); smoothAtt.reset(); hzAtt.reset(); slopeAtt.reset(); slopeAmtAtt.reset();
    autoSmoothAtt.reset();
    autoSmoothAtt = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, PID::laneAutoSmooth (lane), autoSmoothToggle);
    hzAtt       = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, PID::laneHz (lane), hzSlider);
    slopeAtt    = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, PID::laneSlope (lane), slopeBox);
    slopeAmtAtt = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, PID::laneSlopeAmt (lane), slopeAmtSlider);
    onAtt     = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, PID::laneOn (lane), onToggle);
    rateAtt   = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, PID::laneRate (lane), rateBox);
    depthAtt  = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, PID::laneDepth (lane), depthSlider);
    smoothAtt = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, PID::laneSmooth (lane), smoothSlider);
    gridBox.setSelectedItemIndex (proc.getLaneGrid (lane), dontSendNotification);
    curve.setLane (lane);
    updateLaneControls();
    repaint();
}

void RhythmView::updateLaneControls()
{
    const bool trig = lane == R::Trigger;
    const bool free = R::isFreeRate (rateBox.getSelectedItemIndex());
    snapToggle.setVisible (lane == R::Pitch);
    hzSlider.setEnabled (free);
    hzSlider.setAlpha (free ? 1.0f : 0.35f);
    hzLabel.setAlpha (free ? 1.0f : 0.35f);
    for (auto* c : std::initializer_list<Component*> { &smoothLabel, &smoothSlider, &slopeLabel, &slopeBox, &slopeAmtSlider, &autoSmoothToggle,
                                                       &pointTool, &drawTool })
        c->setVisible (! trig);
    shapesButton.setVisible (true);
    depthLabel.setText (trig ? "REPEATS" : "DEPTH", dontSendNotification);
}

void RhythmView::showEditMenu()
{
    static R::Points clipboard;
    static bool haveClip = false;
    PopupMenu m;
    m.addItem (1, "Copy lane");
    m.addItem (2, "Paste lane", haveClip);
    m.addSeparator();
    m.addItem (3, "Invert (flip up/down)");
    m.addItem (4, "Reverse (flip left/right)");
    m.addItem (5, "Shift left one grid step");
    m.addItem (6, "Shift right one grid step");
    m.addSeparator();
    m.addItem (7, "Randomize steps on the grid");
    m.addItem (8, "Randomize steps with slope");
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (editButton), [this] (int r)
    {
        if (r <= 0) return;
        auto pts = proc.getLanePoints (lane);
        const int n = proc.laneSteps (lane);
        auto& rnd = Random::getSystemRandom();
        auto randomLevels = [&]
        {
            std::vector<float> v;
            for (int i = 0; i < n; ++i)
                v.push_back (lane == R::Trigger ? (rnd.nextFloat() < 0.45f ? 1.0f : 0.0f)
                             : lane == R::Pitch ? 0.5f + (float) (rnd.nextInt (5) - 2) * 0.125f
                             : rnd.nextFloat());
            return v;
        };
        switch (r)
        {
            case 1: clipboard = pts; haveClip = true; return;
            case 2: pts = clipboard; break;
            case 3: pts = R::inverted (pts); break;
            case 4: pts = R::reversed (pts); break;
            case 5: pts = R::shifted (pts, -1.0f / (float) n); break;
            case 6: pts = R::shifted (pts, 1.0f / (float) n); break;
            case 7: pts = R::steps (randomLevels()); break;
            case 8: pts = R::steps (randomLevels(), 0.5f); break;
            default: return;
        }
        proc.setLanePoints (lane, pts);
        curve.repaint();
    });
}

void RhythmView::refresh() { selectLane (lane); }

void RhythmView::timerCallback()
{
    curve.repaint();
    for (auto* t : tabs) t->repaint();
    if (gridBox.getSelectedItemIndex() != proc.getLaneGrid (lane))
        gridBox.setSelectedItemIndex (proc.getLaneGrid (lane), dontSendNotification);
}

void RhythmView::showShapesMenu()
{
    // groups may be nested with "/", e.g. "ShaperBox Pitch/Extreme"
    PopupMenu menu;
    std::map<String, PopupMenu> groups;
    StringArray order;
    std::map<String, StringArray> childOrder;
    const auto& list = R::shapes();
    for (int i = 0; i < (int) list.size(); ++i)
    {
        const auto& g = list[(size_t) i].group;
        const auto top = g.upToFirstOccurrenceOf ("/", false, false);
        if (! order.contains (top)) order.add (top);
        if (g.contains ("/") && ! childOrder[top].contains (g)) childOrder[top].add (g);
        groups[g].addItem (i + 1, list[(size_t) i].name);
    }
    for (auto& top : order)
    {
        if (childOrder.count (top) > 0)
        {
            PopupMenu sub;
            for (auto& g : childOrder[top]) sub.addSubMenu (g.fromFirstOccurrenceOf ("/", false, false), groups[g]);
            menu.addSubMenu (top, sub);
        }
        else
            menu.addSubMenu (top, groups[top]);
    }
    menu.showMenuAsync (PopupMenu::Options().withTargetComponent (shapesButton), [this] (int r)
    {
        if (r <= 0) return;
        proc.setLanePoints (lane, R::makeShape (r - 1));
        curve.repaint();
    });
}

void RhythmView::showPresetsMenu()
{
    PopupMenu menu;
    std::map<String, PopupMenu> groups;
    StringArray order;
    const auto& list = R::factoryPresets();
    for (int i = 0; i < (int) list.size(); ++i)
    {
        if (! order.contains (list[(size_t) i].group)) order.add (list[(size_t) i].group);
        groups[list[(size_t) i].group].addItem (i + 1, list[(size_t) i].name);
    }
    for (auto& gname : order) menu.addSubMenu (gname, groups[gname]);

    auto files = GrainShaperProcessor::userRhythmFolder().findChildFiles (File::findFiles, false, "*.gsrhythm");
    files.sort();
    PopupMenu user;
    for (int i = 0; i < files.size(); ++i) user.addItem (10000 + i, files[i].getFileNameWithoutExtension());
    if (files.isEmpty()) user.addItem (-1, "(none saved yet)", false);
    menu.addSeparator();
    menu.addSubMenu ("My Rhythms", user);
    menu.addSeparator();
    menu.addItem (9999, "Reset all lanes");

    menu.showMenuAsync (PopupMenu::Options().withTargetComponent (presetsButton), [this, files] (int r)
    {
        R::Pattern pat;
        String name;
        if (r <= 0) return;
        if (r == 9999) name = "Presets";
        else if (r >= 10000)
        {
            auto f = files[r - 10000];
            auto xml = parseXML (f);
            if (xml == nullptr) return;
            pat = R::patternFromTree (ValueTree::fromXml (*xml));
            name = f.getFileNameWithoutExtension();
        }
        else
        {
            const auto& d = R::factoryPresets()[(size_t) (r - 1)];
            pat = d.pattern;
            name = d.name;
            for (auto& [id, value] : d.sound)
                proc.setParam (id, value);
        }
        proc.applyPattern (pat);
        presetName = name;
        presetsButton.setButtonText (name == "Presets" ? name : name + "  ");
        for (int l = 0; l < R::NumLanes; ++l)
            if (pat.lanes[(size_t) l].on) { selectLane (l); return; }
        selectLane (lane);
    });
}

void RhythmView::saveUserRhythm()
{
    auto* w = new AlertWindow ("Save Rhythm", "Name for this rhythm (all lanes are saved):", MessageBoxIconType::NoIcon, this);
    w->addTextEditor ("name", presetName == "Presets" ? String ("My Rhythm") : presetName);
    w->addButton ("Save", 1, KeyPress (KeyPress::returnKey));
    w->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
    w->enterModalState (true, ModalCallbackFunction::create ([this, w] (int result)
    {
        if (result == 1)
        {
            auto name = File::createLegalFileName (w->getTextEditorContents ("name").trim());
            if (name.isNotEmpty())
            {
                auto folder = GrainShaperProcessor::userRhythmFolder();
                folder.createDirectory();
                if (auto xml = R::patternToTree (proc.currentPattern()).createXml())
                    xml->writeTo (folder.getChildFile (name + ".gsrhythm"));
                presetName = name;
                presetsButton.setButtonText (name + "  ");
            }
        }
    }), true);
}

void RhythmView::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (Pal::panel);
    g.fillRoundedRectangle (r, 8.0f);
    g.setColour (Pal::outline);
    g.drawRoundedRectangle (r.reduced (0.5f), 8.0f, 1.0f);
    g.setColour (Pal::accent);
    g.setFont (FontOptions (13.0f, Font::bold));
    g.drawText ("RHYTHM", Rectangle<float> (14, 8, 80, 22), Justification::centredLeft);

    // live tempo readout
    g.setColour (Pal::dim);
    g.setFont (FontOptions (11.5f));
    g.drawText (String (proc.currentBpm(), 1) + " BPM" + (proc.hostIsPlaying() ? "  \xe2\x96\xb6" : ""),
                Rectangle<float> (14, 30, 80, 16), Justification::centredLeft);
}

void RhythmView::resized()
{
    auto r = getLocalBounds().reduced (10, 8);

    // left column: title, tempo, mode, swing, tools
    auto left = r.removeFromLeft (96);
    left.removeFromTop (44);
    modeLabel.setJustificationType (Justification::centredLeft);
    swingLabel.setJustificationType (Justification::centredLeft);
    modeLabel.setBounds (left.removeFromTop (16).withTrimmedLeft (4));
    modeBox.setBounds (left.removeFromTop (24).reduced (4, 0));
    left.removeFromTop (10);
    swingLabel.setBounds (left.removeFromTop (16).withTrimmedLeft (4));
    swingSlider.setBounds (left.removeFromTop (24).reduced (4, 0));
    left.removeFromTop (10);
    declickLabel.setJustificationType (Justification::centredLeft);
    declickLabel.setBounds (left.removeFromTop (16).withTrimmedLeft (4));
    declickSlider.setBounds (left.removeFromTop (24).reduced (4, 0));
    left.removeFromTop (14);
    pointTool.setBounds (left.removeFromTop (26).reduced (4, 0));
    left.removeFromTop (6);
    drawTool.setBounds (left.removeFromTop (26).reduced (4, 0));
    r.removeFromLeft (6);

    // row 1: lane tabs ........ presets / save
    auto row1 = r.removeFromTop (26);
    saveButton.setBounds (row1.removeFromRight (60));
    row1.removeFromRight (6);
    presetsButton.setBounds (row1.removeFromRight (210));
    row1.removeFromRight (8);
    const int tabW = row1.getWidth() / (int) tabs.size();
    for (auto* t : tabs) t->setBounds (row1.removeFromLeft (tabW).reduced (2, 0));

    r.removeFromTop (6);
    // row 2: lane timing and amount
    auto row2 = r.removeFromTop (24);
    onToggle.setBounds (row2.removeFromLeft (52));
    rateLabel.setBounds (row2.removeFromLeft (40));
    rateBox.setBounds (row2.removeFromLeft (96));
    hzLabel.setBounds (row2.removeFromLeft (30));
    hzSlider.setBounds (row2.removeFromLeft (78));
    gridLabel.setBounds (row2.removeFromLeft (44));
    gridBox.setBounds (row2.removeFromLeft (78));
    depthLabel.setBounds (row2.removeFromLeft (66));
    depthSlider.setBounds (row2.removeFromLeft (120));
    smoothLabel.setBounds (row2.removeFromLeft (62));
    smoothSlider.setBounds (row2.removeFromLeft (80));

    r.removeFromTop (5);
    // row 3: slope, snap, edit tools
    auto row3 = r.removeFromTop (24);
    slopeLabel.setBounds (row3.removeFromLeft (92));
    slopeBox.setBounds (row3.removeFromLeft (96));
    row3.removeFromLeft (6);
    slopeAmtSlider.setBounds (row3.removeFromLeft (90));
    row3.removeFromLeft (14);
    autoSmoothToggle.setBounds (row3.removeFromLeft (84));
    row3.removeFromLeft (16);
    snapToggle.setBounds (row3.removeFromLeft (104));
    clearButton.setBounds (row3.removeFromRight (60));
    row3.removeFromRight (6);
    editButton.setBounds (row3.removeFromRight (70));
    row3.removeFromRight (6);
    shapesButton.setBounds (row3.removeFromRight (90));

    r.removeFromTop (4);
    curve.setBounds (r);
}
