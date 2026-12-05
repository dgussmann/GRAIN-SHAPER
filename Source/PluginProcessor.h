#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "GrainEngine.h"
#include "Rhythm.h"

namespace PID
{
    inline constexpr const char* engineMode  = "engineMode";
    inline constexpr const char* loop        = "loop";
    inline constexpr const char* scrubMode   = "scrubMode";
    inline constexpr const char* quality     = "quality";
    inline constexpr const char* declick     = "declick";
    inline constexpr const char* loopXfade   = "loopXfade";
    inline constexpr const char* zeroSnap    = "zeroSnap";
    inline constexpr const char* originalPitch = "originalPitch";
    inline constexpr const char* mix         = "mix";
    inline constexpr const char* hold        = "hold";
    inline constexpr const char* position    = "position";
    inline constexpr const char* scanMode    = "scanMode";
    inline constexpr const char* scanSpeed   = "scanSpeed";
    inline constexpr const char* spray       = "spray";
    inline constexpr const char* size        = "size";
    inline constexpr const char* density     = "density";
    inline constexpr const char* pitch       = "pitch";
    inline constexpr const char* fine        = "fine";
    inline constexpr const char* pitchRandom = "pitchRandom";
    inline constexpr const char* detune      = "detune";
    inline constexpr const char* keyTrack    = "keyTrack";
    inline constexpr const char* window      = "window";
    inline constexpr const char* reverse     = "reverse";
    inline constexpr const char* panSpread   = "panSpread";
    inline constexpr const char* width       = "width";
    inline constexpr const char* regionStart = "regionStart";
    inline constexpr const char* regionEnd   = "regionEnd";
    inline constexpr const char* attack      = "attack";
    inline constexpr const char* decay       = "decay";
    inline constexpr const char* sustain     = "sustain";
    inline constexpr const char* release     = "release";
    inline constexpr const char* filterType  = "filterType";
    inline constexpr const char* cutoff      = "cutoff";
    inline constexpr const char* resonance   = "resonance";
    inline constexpr const char* volume      = "volume";
    inline constexpr const char* rhythmMode  = "rhythmMode";
    inline constexpr const char* swing       = "swing";
    inline constexpr const char* pitchSnap   = "pitchSnap";
    inline juce::String laneOn (int l)     { return gs::rhythm::laneId (l) + "On"; }
    inline juce::String laneRate (int l)   { return gs::rhythm::laneId (l) + "Rate"; }
    inline juce::String laneDepth (int l)  { return gs::rhythm::laneId (l) + "Depth"; }
    inline juce::String laneSmooth (int l) { return gs::rhythm::laneId (l) + "Smooth"; }
    inline juce::String laneHz (int l)     { return gs::rhythm::laneId (l) + "Hz"; }
    inline juce::String laneAutoSmooth (int l) { return gs::rhythm::laneId (l) + "AutoSmooth"; }
    inline juce::String laneSlope (int l)  { return gs::rhythm::laneId (l) + "Slope"; }
    inline juce::String laneSlopeAmt (int l) { return gs::rhythm::laneId (l) + "SlopeAmt"; }
}

class GrainShaperProcessor : public juce::AudioProcessor,
                             public juce::ChangeBroadcaster,
                             private juce::Timer
{
public:
    GrainShaperProcessor();
    ~GrainShaperProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    using AudioProcessor::processBlock;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return JucePlugin_WantsMidiInput != 0; }

    /** Grain Shaper FX (audio effect build): processes the track's own audio instead of a loaded sample. */
    static constexpr bool isFX() noexcept { return JucePlugin_IsSynth == 0; }
    static constexpr double kLiveWindowSeconds = 4.0;   // how far back Position and Spray reach in the FX
    /** FX: min/max peaks of the last few seconds of input, oldest first (for the waveform display). */
    void getLivePeaks (std::vector<std::pair<float, float>>& dest, int buckets) const;
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 2.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    /** Load a sample (message thread). The audio thread picks it up at the next block. */
    juce::Result loadSampleFile (const juce::File& file);
    /** Load on a background thread so a drag-and-drop returns at once. `done` runs on the message
        thread with the result (unless a newer load replaced this one). */
    void loadSampleFileAsync (const juce::File& file, std::function<void (juce::Result)> done);
    gs::SamplePtr getSample() const;

    const gs::GrainEngine& getEngine() const noexcept { return engine; }
    const gs::rhythm::Modulator& getModulator() const noexcept { return modulator; }

    // ---- rhythm lanes (message thread)
    gs::rhythm::Points getLanePoints (int lane) const;
    /** The curve as it is played: the drawn points with the lane's Slope applied. */
    gs::rhythm::Points getEffectivePoints (int lane) const;
    int laneSteps (int lane) const;
    void setLanePoints (int lane, const gs::rhythm::Points& pts, bool switchOn = true);
    int getLaneGrid (int lane) const;
    void setLaneGrid (int lane, int gridIndex);
    gs::rhythm::Pattern currentPattern() const;
    void applyPattern (const gs::rhythm::Pattern& p);
    void setParam (const juce::String& id, float value);
    static juce::File userRhythmFolder();

    // ---- whole-instrument presets: sample + every parameter + rhythm (.gspreset)
    static juce::File userPresetFolder();
    juce::Result savePresetFile (const juce::File& file, const juce::String& name);
    juce::Result loadPresetFile (const juce::File& file);
    void applySoundDesign (const gs::rhythm::PresetDef& d);  // factory sound (keeps the sample)
    /** Every knob back to its default and all rhythm lanes cleared and off. */
    void resetToInit (bool clearSample);
    juce::String getPresetName() const { return presetName; }
    bool hostIsPlaying() const noexcept { return hostPlaying.load(); }
    double currentBpm() const noexcept { return bpm.load(); }
    gs::GrainParams currentParams() const;

    juce::AudioProcessorValueTreeState apvts;
    juce::MidiKeyboardState keyboardState;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    static BusesProperties makeBuses();
    void setSampleInternal (gs::SamplePtr s);
    /** The sample converted once to the project's rate (high-quality offline), so playback at the
        original pitch is a straight copy of the source. */
    static gs::SamplePtr makeEngineSample (const gs::SamplePtr& s, double rate);
    std::atomic<double> preparedRate { 0.0 };
    juce::ThreadPool loader { 1 };
    std::atomic<int> loadGeneration { 0 };

    // ---- FX: live input ring buffer
    std::shared_ptr<gs::SampleData> ring;
    double ringHead = 0.0;                 // absolute frame number of the next input frame
    double holdHead = -1.0;
    std::atomic<double> displayHead { 0.0 };
    juce::AudioBuffer<float> dryBuf, wetBuf;
    float lastMix = -1.0f;
    std::unique_ptr<juce::XmlElement> createStateXml();
    bool applyStateXml (const juce::XmlElement& xml);
    juce::String presetName { "Init" };
    void timerCallback() override;
    void rebake (int lane);

    gs::GrainEngine engine;
    gs::rhythm::Modulator modulator;

    mutable juce::CriticalSection laneLock;
    std::array<gs::rhythm::Points, gs::rhythm::NumLanes> lanePoints;
    std::array<std::atomic<int>, gs::rhythm::NumLanes> laneGrid;

    std::array<juce::int64, gs::rhythm::NumLanes> bakedKey {};
    std::vector<int> triggerOffsets;
    double internalBeat = 0.0;
    int heldNotes = 0;
    std::atomic<bool> hostPlaying { false };
    std::atomic<double> bpm { 120.0 };

    // sample hand-off (message thread -> audio thread)
    juce::SpinLock sampleLock;
    gs::SamplePtr pendingSample, uiSample;
    bool samplePending = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GrainShaperProcessor)
};
