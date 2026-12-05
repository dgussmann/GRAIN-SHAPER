#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include "SampleData.h"
#include "Interp.h"
#include <array>
#include <atomic>
#include <random>

namespace gs
{
    enum class ScanMode   { Freeze = 0, Forward, Backward, PingPong };
    enum class WindowType { Hann = 0, Tukey, Triangle, Hard };
    enum class FilterType { Off = 0, LowPass, HighPass, BandPass };
    enum class EngineMode { Granular = 0, Sampler };
    enum class ScrubMode  { Tape = 0, KeepPitch, Blend };   // how the Position lane moves Sampler playback

    juce::StringArray scanModeNames();
    juce::StringArray windowNames();
    juce::StringArray filterNames();
    juce::StringArray engineModeNames();
    juce::StringArray scrubModeNames();

    /** Every sound setting, as plain values (filled from the parameters once per block). */
    struct GrainParams
    {
        EngineMode mode = EngineMode::Granular;
        bool loop = true;             // Sampler mode: loop the region while the note is held
        ScrubMode scrub = ScrubMode::Tape;
        float position = 0.0f;        // 0..1 within the region
        ScanMode scanMode = ScanMode::Freeze;
        float scanSpeed = 1.0f;       // x real time
        float spray = 0.0f;           // 0..1 of the region
        float sizeMs = 120.0f;
        float density = 20.0f;        // grains per second
        float pitch = 0.0f;           // semitones
        float fine = 0.0f;            // cents
        float pitchRandom = 0.0f;     // +/- semitones
        float detune = 0.0f;          // cents between two alternating grain layers (unison / Reese)
        bool keyTrack = true;
        WindowType window = WindowType::Hann;
        float reverse = 0.0f;         // 0..1 chance
        float panSpread = 0.3f;       // 0..1
        float width = 1.0f;           // 0..2
        float regionStart = 0.0f, regionEnd = 1.0f;
        float attack = 0.01f, decay = 0.2f, sustain = 1.0f, release = 0.4f;
        FilterType filter = FilterType::Off;
        float cutoff = 8000.0f, resonance = 0.2f;
        float volumeDb = -6.0f;
        Quality quality = Quality::High;
        float declickMs = 2.0f;       // shortest volume / pan / filter change (rhythm lanes)
        float loopXfadeMs = 10.0f;    // Sampler mode loop crossfade
        bool zeroSnap = false;        // Sampler mode: snap start and loop points to zero crossings
        bool originalPitch = false;   // always play at the sample's own pitch (keys, Pitch knobs, Detune, Pitch lane ignored)

        // --- Live input (Grain Shaper FX): the "sample" is a ring buffer of the track's audio
        bool live = false;
        double liveHead = 0.0;        // absolute frame number of this block's first input frame (already written)
        double liveWindow = 0.0;      // frames of history that Position and Spray span
        bool liveHold = false;        // Hold: the buffer is frozen at liveHead
    };

    /** Modulation from the rhythm lanes (checkpoint 2+). Neutral values = no change. */
    struct Modulation
    {
        float volume = 1.0f;      // 0..1 multiplier
        float position = 0.0f;    // offset of the grain read point, in region fractions (wraps)
        float pitch = 0.0f;       // added semitones
        float density = 1.0f;     // multiplier
        float cutoff = 0.0f;      // added octaves
        float pan = 0.0f;         // -1..1
        bool triggerMode = false; // grains only fire on trigger hits
    };

    /** One grain in flight, for the display: where it reads in the sample (0..1) and how far through it is. */
    struct GrainDot { float samplePos, life, pan; };

    class GrainEngine
    {
    public:
        static constexpr int kMaxVoices = 16;
        static constexpr int kMaxGrainsPerVoice = 96;
        static constexpr int kGhostSlots = 8;            // voices fading out after a retrigger / steal
        static constexpr int kTotalSlots = kMaxVoices + kGhostSlots;

        GrainEngine();

        void prepare (double sampleRate, int maxBlock);
        void setSample (SamplePtr s);                 // audio thread hands over via the processor
        const SampleData* getSample() const noexcept { return sample.get(); }

        void noteOn (int note, float velocity);
        void noteOff (int note);
        void allNotesOff();

        /** Render `numSamples` into `out` (stereo, added). `triggers` = sample offsets of rhythm hits (trigger mode). */
        void render (juce::AudioBuffer<float>& out, int start, int numSamples, const GrainParams& p,
                     const Modulation& mod, const std::vector<int>* triggers = nullptr);

        /** Display feed: copy of grains currently sounding (lock-free snapshot, may be slightly torn). */
        int getGrainDots (GrainDot* dest, int maxDots) const;
        /** Current playhead (0..1 of the sample) of the most recent voice, or -1. */
        float getPlayhead() const noexcept { return playhead.load(); }
        int activeVoices() const noexcept;
        int grainsStartedTotal() const noexcept { return grainsStarted; } // for tests

    private:
        struct Grain
        {
            bool active = false;
            double pos = 0.0, inc = 1.0;   // read position in sample frames, step per output sample
            int length = 0, age = 0;
            float gainL = 0.0f, gainR = 0.0f;
            int cut = 0;                   // sinc cutoff table (Best quality, pitched-up grains)
        };

        struct Voice
        {
            bool active = false;
            int note = 60;
            float velocity = 1.0f;
            juce::ADSR env;
            double scanPos = 0.0;          // sample frames
            double scanDir = 1.0;
            double untilNextGrain = 0.0;   // output samples
            juce::uint32 order = 0;
            bool detuneFlip = false;
            double age = 0.0;              // output samples since note-on
            // --- Sampler mode
            double playA = -1.0, playB = 0.0;  // read positions (file frames, before the Position-lane offset)
            double fadeA = 0.0, fadeB = 0.0;   // old read positions while crossfading after a jump
            int fadeLeft = 0, fadeLen = 1;
            bool fadeOldSilent = false;
            float panSm = 0.0f;
            bool panInit = false;
            int ghostLeft = 0, ghostLen = 0;   // > 0: fading out after being retriggered or stolen
            double lastOffset = 0.0;
            int sinceJump = 0;                 // output samples since the last Position jump (Keep Pitch)
            float noteSemis = 0.0f;            // random pitch picked once per note
            bool finished = false;             // one-shot reached the end of the region
            double displayPos = -1.0;
            double repeatStart = 0.0;          // FX: where the current Trigger cell began (stutter)
            bool inRepeat = false;
            std::array<Grain, kMaxGrainsPerVoice> grains;
        };

        void renderLiveSamplerVoice (Voice&, const GrainParams&, const Modulation&, const std::vector<int>*, int numSamples, double lo, double hi);
        void renderSamplerVoice (Voice&, const GrainParams&, const Modulation&, const std::vector<int>*, int numSamples, double lo, double hi);
        void ghostify (Voice& v);
        float ghostGain (Voice& v) noexcept;
        double snapToZero (double frame, double range) const noexcept;
        void startGrain (Voice& v, const GrainParams& p, const Modulation& mod, double regionLo, double regionHi);
        float windowAt (float phase, WindowType w) const noexcept;

        SamplePtr sample;
        double hostRate = 44100.0;
        std::array<Voice, kTotalSlots> voices;
        juce::uint32 noteCounter = 0;
        std::mt19937 rng { 1234567u };
        std::uniform_real_distribution<float> uni { 0.0f, 1.0f };

        juce::dsp::StateVariableTPTFilter<float> filter;
        FilterType lastFilter = FilterType::Off;
        float lastGain = -1.0f;
        double liveNow = 0.0;         // FX: newest readable input frame for the sample being rendered
        float volSm = -1.0f;          // smoothed Volume-lane gain
        float cutoffLogSm = -100.0f;  // smoothed filter cutoff (log2 Hz)
        float lastCutoffSet = -100.0f;
        juce::AudioBuffer<float> scratch;

        // display
        static constexpr int kDots = 256;
        std::array<std::atomic<float>, kDots * 3> dots;
        std::atomic<int> dotCount { 0 };
        std::atomic<float> playhead { -1.0f };
        int grainsStarted = 0;
    };
}
