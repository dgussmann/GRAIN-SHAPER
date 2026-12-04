#pragma once

#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>
#include <array>
#include <atomic>
#include "GrainEngine.h"

namespace gs::rhythm
{
    enum Lane { Volume, Position, Pitch, Filter, Pan, Density, NumLanes };

    juce::String laneName (int lane);      // "Volume"
    juce::String laneId (int lane);        // "vol" (parameter id prefix)
    bool isBipolar (int lane);             // centre line = no change
    float neutralY (int lane);             // value that leaves the sound unchanged

    // ---- drawn curve: points in 0..1 x 0..1. Two points may share an x (a vertical step).
    struct Point { float x = 0, y = 0, curve = 0; };   // curve bends the segment that starts here (-1..1)
    using Points = std::vector<Point>;

    float evaluate (const Points&, float x);           // right-continuous
    float bend (float t, float curve);
    void normalise (Points&);                          // sort, clamp, endpoints at x=0 and x=1, drop redundant points
    juce::String toString (const Points&);
    Points fromString (const juce::String&);
    Points flat (float y);
    /** Replace [x0, x1] with a flat block at y (the Draw tool / step blocks). */
    void paintBlock (Points&, float x0, float x1, float y);

    // ---- timing
    juce::StringArray rateNames();        // "8 bars" ... "1/4", "1/4 D", "1/4 T" ... "1/32 T"
    double rateBeats (int index);         // length of one cycle in quarter notes
    int rateIndex (const juce::String& name);
    juce::StringArray gridNames();
    double gridBeats (int index);
    int gridIndex (const juce::String& name);
    int gridSteps (int rateIdx, int gridIdx);
    float applySwing (float phase, int steps, float swing);

    // ---- depth ranges per lane
    juce::NormalisableRange<float> depthRange (int lane);
    float defaultDepth (int lane);
    juce::String depthText (int lane, float depth);

    // ---- a whole rhythm (all lanes)
    struct LaneSettings
    {
        bool on = false;
        int rate = 3;          // "1 bar"
        int grid = 5;          // "1/16"
        float depth = 1.0f;
        float smooth = 0.0f;   // ms
        Points points;
    };

    struct Pattern
    {
        std::array<LaneSettings, NumLanes> lanes;
        float swing = 0.0f;
        Pattern();
    };

    juce::ValueTree patternToTree (const Pattern&);
    Pattern patternFromTree (const juce::ValueTree&);

    struct PresetDef { juce::String group, name; Pattern pattern; };
    const std::vector<PresetDef>& factoryPresets();

    struct ShapeDef { juce::String group, name; };
    const std::vector<ShapeDef>& shapes();
    Points makeShape (int index);

    // ---- helpers used by shapes and presets
    Points steps (const std::vector<float>& levels, float slide = 0.0f);
    Points gate (const std::vector<float>& levels, float duty);
    Points semitoneSteps (const std::vector<int>& semis, float depth, float slide = 0.0f);

    // ---- audio-thread side: turns lane tables + host position into engine Modulation
    struct LaneRuntime
    {
        bool on = false;
        double cycleBeats = 4.0;
        int gridSteps = 16;
        float depth = 1.0f;
        float smoothMs = 0.0f;
    };

    class Modulator
    {
    public:
        static constexpr int kTable = 4096;

        Modulator();
        void prepare (double sampleRate);
        void reset();
        /** Any thread: bake the curve into the lookup table the audio thread reads. */
        void setTable (int lane, const Points& pts);
        /** Audio thread. beat = position in quarter notes; samples = length of the slice this applies to. */
        Modulation compute (double beat, const std::array<LaneRuntime, NumLanes>& lanes,
                            float swing, bool pitchSnap, int samples);

        float getPhase (int lane) const noexcept { return phase[(size_t) lane].load (std::memory_order_relaxed); }
        float getValue (int lane) const noexcept { return value[(size_t) lane].load (std::memory_order_relaxed); }

    private:
        float lookup (int lane, float x) const noexcept;

        double sampleRate = 44100.0;
        std::array<std::array<std::atomic<float>, kTable + 1>, NumLanes> tables;
        std::array<float, NumLanes> smoothed {};
        std::array<bool, NumLanes> primed {};
        std::array<std::atomic<float>, NumLanes> phase, value;
    };
}
