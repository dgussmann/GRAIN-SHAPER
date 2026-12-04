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

    private:
        void timerCallback() override;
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

    /** Placeholder for the ShaperBox-style rhythm editor (checkpoint 2). */
    class RhythmPlaceholder : public juce::Component
    {
    public:
        void paint (juce::Graphics&) override;
    };
}

class GrainShaperEditor : public juce::AudioProcessorEditor,
                          private juce::ChangeListener
{
public:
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
    juce::Label sampleLabel, statusLabel;
    juce::ToggleButton keyTrack { "Key Track" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> keyTrackAttachment;
    gsui::RhythmPlaceholder rhythm;
    juce::MidiKeyboardComponent keyboard;
    std::unique_ptr<juce::FileChooser> chooser;

    std::vector<std::unique_ptr<gsui::Knob>> knobs;
    std::vector<std::unique_ptr<gsui::Choice>> choices;
    std::map<juce::String, juce::Component*> byId;
    std::vector<std::pair<juce::String, juce::Rectangle<int>>> sectionRects;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GrainShaperEditor)
};
