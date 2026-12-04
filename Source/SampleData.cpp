#include "SampleData.h"

namespace gs
{
    static constexpr double kMaxSeconds = 600.0;

    void SampleData::computePeaks (int buckets)
    {
        peaks.assign ((size_t) buckets, { 0.0f, 0.0f });
        const int n = length();
        if (n == 0) return;

        for (int b = 0; b < buckets; ++b)
        {
            const int s0 = (int) ((juce::int64) b * n / buckets);
            const int s1 = std::max (s0 + 1, (int) ((juce::int64) (b + 1) * n / buckets));
            float lo = 0.0f, hi = 0.0f;
            for (int i = s0; i < std::min (s1, n); ++i)
            {
                const float v = 0.5f * (audio.getSample (0, i) + audio.getSample (1, i));
                lo = std::min (lo, v);
                hi = std::max (hi, v);
            }
            peaks[(size_t) b] = { lo, hi };
        }
    }

    bool isAudioFile (const juce::String& path)
    {
        return juce::File (path).hasFileExtension ("wav;wave;bwf;aif;aiff;aifc;flac;ogg;oga;mp3;m4a;aac;mp4;caf;w64;rf64");
    }

    juce::File audioFileFromDragText (const juce::String& text)
    {
        for (auto line : juce::StringArray::fromLines (text))
        {
            line = line.trim().unquoted();
            juce::File f;
            if (line.startsWithIgnoreCase ("file:"))
                f = juce::URL (line).getLocalFile();
            else if (juce::File::isAbsolutePath (line))
                f = juce::File (line);
            if (f.existsAsFile() && isAudioFile (f.getFullPathName()))
                return f;
        }
        return {};
    }

    static juce::Result fromReader (juce::AudioFormatReader& reader, const juce::String& name, const juce::File& source, SamplePtr& out)
    {
        const auto maxLen = (juce::int64) (kMaxSeconds * reader.sampleRate);
        const int len = (int) std::min (reader.lengthInSamples, maxLen);
        if (len <= 16)
            return juce::Result::fail ("\"" + name + "\" is empty or too short.");

        auto s = std::make_shared<SampleData>();
        s->audio.setSize (2, len);
        s->audio.clear();
        reader.read (&s->audio, 0, len, 0, true, true);
        if (reader.numChannels == 1)
            s->audio.copyFrom (1, 0, s->audio, 0, 0, len);

        s->sampleRate = reader.sampleRate > 0 ? reader.sampleRate : 44100.0;
        s->name = name;
        s->sourceFile = source;
        s->computePeaks();
        out = s;
        return juce::Result::ok();
    }

    juce::Result loadSample (const juce::File& file, SamplePtr& out)
    {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (file));
        if (reader == nullptr)
            return juce::Result::fail ("Couldn't read \"" + file.getFileName() + "\". Use WAV, AIFF, FLAC, OGG or MP3.");
        return fromReader (*reader, file.getFileNameWithoutExtension(), file, out);
    }

    juce::MemoryBlock encodeSample (const SampleData& s)
    {
        juce::MemoryBlock mb;
        juce::FlacAudioFormat flac;
        auto* stream = new juce::MemoryOutputStream (mb, false);

        // FLAC supports up to 655350 Hz but only certain rates are common; fall back to 48k metadata if exotic.
        std::unique_ptr<juce::AudioFormatWriter> writer (flac.createWriterFor (stream, s.sampleRate, 2, 24, {}, 0));
        if (writer == nullptr)
        {
            delete stream;
            return {};
        }
        writer->writeFromAudioSampleBuffer (s.audio, 0, s.length());
        writer.reset(); // flushes into mb
        return mb;
    }

    juce::Result decodeSample (const juce::MemoryBlock& data, const juce::String& name, const juce::File& source, SamplePtr& out)
    {
        juce::FlacAudioFormat flac;
        std::unique_ptr<juce::AudioFormatReader> reader (flac.createReaderFor (new juce::MemoryInputStream (data, false), true));
        if (reader == nullptr)
            return juce::Result::fail ("The sample saved in this project couldn't be read.");
        return fromReader (*reader, name, source, out);
    }
}
