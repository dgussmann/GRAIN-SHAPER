#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

namespace gs
{
    /** A loaded sample: always stereo float, at its own sample rate. Immutable once made, shared by pointer. */
    struct SampleData
    {
        juce::AudioBuffer<float> audio;   // 2 channels
        double sampleRate = 44100.0;
        juce::String name;
        juce::File sourceFile;

        int length() const noexcept { return audio.getNumSamples(); }
        double seconds() const noexcept { return sampleRate > 0 ? length() / sampleRate : 0.0; }

        /** Peaks for drawing: min/max per bucket (mono). */
        std::vector<std::pair<float, float>> peaks;
        void computePeaks (int buckets = 2048);
    };

    using SamplePtr = std::shared_ptr<const SampleData>;

    /** Loads WAV / AIFF / FLAC / OGG (and MP3 on macOS). Longer files are cut at 10 minutes. */
    juce::Result loadSample (const juce::File& file, SamplePtr& out);

    /** Embeds a sample in the plugin state (FLAC, 24-bit) so projects still open if the file moves. */
    juce::MemoryBlock encodeSample (const SampleData& s);
    juce::Result decodeSample (const juce::MemoryBlock& data, const juce::String& name, const juce::File& source, SamplePtr& out);

    bool isAudioFile (const juce::String& path);
    /** A dropped text drag (file:// URLs or paths, one per line) -> the first audio file in it. */
    juce::File audioFileFromDragText (const juce::String& text);
}
