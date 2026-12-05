#pragma once

#include "PluginProcessor.h"

namespace gsui
{
    namespace Pal
    {
        const juce::Colour bg       { 0xff141518 };
        const juce::Colour panel    { 0xff1d1f24 };
        const juce::Colour panelHi  { 0xff262930 };
        const juce::Colour outline  { 0xff30343c };
        const juce::Colour text     { 0xffe6e6e6 };
        const juce::Colour dim      { 0xff8a8f99 };
        const juce::Colour accent   { 0xffff8a3d };
        const juce::Colour accent2  { 0xffffc46b };
    }

    class GsLookAndFeel : public juce::LookAndFeel_V4
    {
    public:
        GsLookAndFeel();
        void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos,
                               float start, float end, juce::Slider&) override;
        void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
        void drawComboBox (juce::Graphics&, int w, int h, bool down, int, int, int, int, juce::ComboBox&) override;
        juce::Font getComboBoxFont (juce::ComboBox&) override { return juce::FontOptions (13.0f); }
        juce::Font getTextButtonFont (juce::TextButton&, int) override { return juce::FontOptions (13.0f, juce::Font::bold); }
    };

    /** Knob + caption + value readout bound to a parameter. */
    class Knob : public juce::Component
    {
    public:
        Knob (juce::AudioProcessorValueTreeState&, const juce::String& paramId, const juce::String& caption);
        void resized() override;
        void paint (juce::Graphics&) override;
        juce::Slider slider;
    private:
        juce::String caption;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    /** Choice dropdown + caption bound to a parameter. */
    class Choice : public juce::Component
    {
    public:
        Choice (juce::AudioProcessorValueTreeState&, const juce::String& paramId, const juce::String& caption);
        void resized() override;
        void paint (juce::Graphics&) override;
        juce::ComboBox box;
    private:
        juce::String caption;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> attachment;
    };

    /** Waveform with grain cloud, position marker and draggable region handles. Accepts dropped files. */
    class WaveformView : public juce::Component,
                         public juce::FileDragAndDropTarget,
                         private juce::Timer
    {
    public:
        explicit WaveformView (GrainShaperProcessor&);
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseMove (const juce::MouseEvent&) override;
        bool isInterestedInFileDrag (const juce::StringArray&) override;
        void fileDragEnter (const juce::StringArray&, int, int) override { dragHover = true; repaint(); }
        void fileDragExit (const juce::StringArray&) override { dragHover = false; repaint(); }
        void filesDropped (const juce::StringArray&, int, int) override;

        std::function<void (const juce::String&)> onMessage;
        std::function<void (const juce::File&)> onFileDropped;
        void setDragHover (bool h) { if (dragHover != h) { dragHover = h; repaint(); } }

    private:
        void timerCallback() override;
        void paintLive (juce::Graphics&, juce::Rectangle<float> area);
        std::vector<std::pair<float, float>> livePeaks;
        float xToNorm (float x) const;
        float normToX (float n) const;
        juce::Rectangle<float> waveArea() const;
        enum class Drag { None, Start, End, Position };
        Drag hitDrag (float x) const;
        void setParam (const char* id, float v);
        void beginGesture (const char* id);
        void endGesture (const char* id);

        GrainShaperProcessor& proc;
        Drag dragging = Drag::None;
        bool dragHover = false;
        std::vector<gs::GrainDot> dots;
        int numDots = 0;
        float playhead = -1.0f;
    };

    /** A lane tab: click to edit the lane, click the dot or double-click to switch the lane on/off. */
    class LaneTab : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        LaneTab (GrainShaperProcessor&, int lane);
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;
        bool selected = false;
        bool wasSelectedOnPress = false;
        std::function<void (int)> onSelect;
    private:
        juce::Rectangle<float> led() const;
        void toggleLane();
        GrainShaperProcessor& proc;
        int lane;
    };

    /** The drawing area of one rhythm lane. */
    class CurveEditor : public juce::Component
    {
    public:
        enum class Tool { Point, Draw };
        explicit CurveEditor (GrainShaperProcessor&);
        void setLane (int l) { lane = l; repaint(); }
        int getLane() const noexcept { return lane; }
        Tool tool = Tool::Point;

        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;
        void mouseMove (const juce::MouseEvent&) override;

    private:
        juce::Rectangle<float> plot() const;
        float toX (float nx) const; float toY (float ny) const;
        float fromX (float px) const; float fromY (float py) const;
        int steps() const;
        float snapX (float nx, bool free) const;
        float snapY (float ny) const;
        int hitPoint (juce::Point<float> p) const;
        int segmentAt (float nx) const;
        void commit();
        void paintCell (float nx, float ny);
        void toggleCell (float nx, bool firstClick);
        float paintLevel = 1.0f;

        GrainShaperProcessor& proc;
        int lane = 0;
        gs::rhythm::Points pts;
        enum class Drag { None, Point, Bend, Paint } drag = Drag::None;
        int dragIndex = -1;
        float bendStart = 0.0f, bendStartY = 0.0f;
        int hover = -1;
    };

    /** ShaperBox / HALion-style rhythm section: lane tabs, timing, tools, shapes and presets. */
    class RhythmView : public juce::Component, private juce::Timer
    {
    public:
        explicit RhythmView (GrainShaperProcessor&);
        void paint (juce::Graphics&) override;
        void resized() override;
        void selectLane (int l);
        void refresh();

    private:
        void timerCallback() override;
        void showShapesMenu();
        void showPresetsMenu();
        void saveUserRhythm();

        GrainShaperProcessor& proc;
        int lane = 0;

        void showEditMenu();
        void updateLaneControls();
        juce::OwnedArray<LaneTab> tabs;
        juce::ComboBox slopeBox;
        juce::Slider hzSlider, slopeAmtSlider;
        juce::Label hzLabel, slopeLabel;
        juce::TextButton editButton { "Edit" };
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> slopeAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> hzAtt, slopeAmtAtt;
        juce::ToggleButton onToggle { "On" };
        juce::ComboBox rateBox, gridBox, modeBox;
        juce::Slider depthSlider, smoothSlider, swingSlider, declickSlider;
        juce::Label declickLabel;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> declickAtt;
        juce::Label rateLabel, gridLabel, depthLabel, smoothLabel, swingLabel, modeLabel;
        juce::TextButton pointTool { "Point" }, drawTool { "Draw" }, shapesButton { "Shapes" },
                         clearButton { "Clear" }, presetsButton { "Presets" }, saveButton { "Save" };
        juce::ToggleButton snapToggle { "Pitch Snap" };
        juce::ToggleButton autoSmoothToggle { "Smooth" };
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> autoSmoothAtt;
        CurveEditor curve;

        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> onAtt, snapAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> rateAtt, modeAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> depthAtt, smoothAtt, swingAtt;
        std::unique_ptr<juce::FileChooser> chooser;
        juce::String presetName { "Presets" };
    };
}

class GrainShaperEditor : public juce::AudioProcessorEditor,
                          public juce::FileDragAndDropTarget,
                          public juce::TextDragAndDropTarget,
                          private juce::ChangeListener
{
public:
    // the whole window accepts dropped samples (files from Finder or Ableton's browser, or file links)
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { waveform.setDragHover (true); }
    void fileDragExit (const juce::StringArray&) override { waveform.setDragHover (false); }
    void filesDropped (const juce::StringArray&, int, int) override;
    bool isInterestedInTextDrag (const juce::String&) override;
    void textDragEnter (const juce::String&, int, int) override { waveform.setDragHover (true); }
    void textDragExit (const juce::String&) override { waveform.setDragHover (false); }
    void textDropped (const juce::String&, int, int) override;
    void loadDroppedFile (const juce::File&);
    explicit GrainShaperEditor (GrainShaperProcessor&);
    ~GrainShaperEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void openLoadDialog();
    void updateSampleLabel();
    gsui::Knob& knob (const char* id, const char* caption);
    gsui::Choice& choice (const char* id, const char* caption);

    GrainShaperProcessor& proc;
    gsui::GsLookAndFeel lnf;

    gsui::WaveformView waveform;
    juce::TextButton loadButton { "Load Sample" };
    juce::TextButton presetButton { "Init" }, savePresetButton { "Save Preset" };
    juce::ComboBox modeBox;
    juce::ToggleButton loopToggle { "Loop" };
    juce::ComboBox scrubBox, qualityBox;
    juce::Slider xfadeSlider;
    juce::ToggleButton snapToggle { "Zero Snap" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> qualityAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> xfadeAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> snapAttachment;
    int lastModeIndex = -1;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> scrubAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> modeAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> loopAttachment;
    void updateModeControls();
    void showPresetMenu();
    void savePreset();
    juce::Label sampleLabel, statusLabel;
    juce::ToggleButton keyTrack { "Key Track" }, originalPitchToggle { "Original Pitch" }, holdToggle { "Hold" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> holdAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> originalPitchAttachment;
    void updatePitchControls();
    juce::TooltipWindow tooltips { this, 600 };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> keyTrackAttachment;
    gsui::RhythmView rhythm;
    juce::MidiKeyboardComponent keyboard;
    std::unique_ptr<juce::FileChooser> chooser;

    std::vector<std::unique_ptr<gsui::Knob>> knobs;
    std::vector<std::unique_ptr<gsui::Choice>> choices;
    std::map<juce::String, juce::Component*> byId;
    std::vector<std::pair<juce::String, juce::Rectangle<int>>> sectionRects;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GrainShaperEditor)
};
