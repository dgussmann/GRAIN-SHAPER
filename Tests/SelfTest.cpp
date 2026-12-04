// Command-line self-test for the Grain Shaper engine. Exit code 0 = all passed.
#include "../Source/GrainEngine.h"
#include "../Source/SampleData.h"
#include <cstdio>

using namespace juce;

static int failures = 0;
static void check (bool ok, const String& what)
{
    std::printf ("%s  %s\n", ok ? "PASS" : "FAIL", what.toRawUTF8());
    if (! ok) ++failures;
}

static gs::SamplePtr makeSine (double freq, double sr, double seconds)
{
    auto s = std::make_shared<gs::SampleData>();
    s->sampleRate = sr;
    s->name = "sine";
    const int n = (int) (sr * seconds);
    s->audio.setSize (2, n);
    for (int i = 0; i < n; ++i)
    {
        const float v = 0.8f * (float) std::sin (MathConstants<double>::twoPi * freq * i / sr);
        s->audio.setSample (0, i, v);
        s->audio.setSample (1, i, v);
    }
    s->computePeaks();
    return s;
}

struct RenderResult { AudioBuffer<float> audio; int grains = 0; };

static RenderResult render (gs::SamplePtr sample, const gs::GrainParams& p, int note, double seconds,
                            double hostRate = 48000.0, gs::GrainEngine* keep = nullptr)
{
    gs::GrainEngine local;
    auto& e = keep ? *keep : local;
    e.prepare (hostRate, 512);
    e.setSample (sample);
    e.noteOn (note, 1.0f);
    RenderResult r;
    const int total = (int) (hostRate * seconds);
    r.audio.setSize (2, total);
    r.audio.clear();
    const gs::Modulation mod;
    for (int pos = 0; pos < total; pos += 512)
        e.render (r.audio, pos, jmin (512, total - pos), p, mod);
    r.grains = e.grainsStartedTotal();
    return r;
}

static double estimateFreq (const AudioBuffer<float>& b, double sr, int skip)
{
    const float* d = b.getReadPointer (0);
    int crossings = 0;
    for (int i = skip + 1; i < b.getNumSamples(); ++i)
        if (d[i - 1] < 0.0f && d[i] >= 0.0f) ++crossings;
    return crossings / ((b.getNumSamples() - skip - 1) / sr);
}

int main (int argc, char** argv)
{
    const File tmp = argc > 1 ? File (argv[1]) : File::getSpecialLocation (File::tempDirectory);

    auto sine = makeSine (440.0, 44100.0, 2.0);

    gs::GrainParams p;
    p.position = 0.5f; p.spray = 0; p.panSpread = 0; p.pitchRandom = 0; p.sizeMs = 100; p.density = 40;
    p.volumeDb = 0;

    // 1. non-silent, finite
    {
        auto r = render (sine, p, 60, 1.0);
        bool finite = true; float peak = 0;
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < r.audio.getNumSamples(); ++i)
            {
                const float v = r.audio.getSample (c, i);
                if (! std::isfinite (v)) finite = false;
                peak = jmax (peak, std::abs (v));
            }
        check (finite, "output has no NaN/inf");
        check (peak > 0.05f && peak < 4.0f, "output is audible and sane (peak " + String (peak, 3) + ")");
    }

    // 2. pitch: note 60 = original pitch, note 72 = one octave up (host rate differs from sample rate)
    {
        const double f60 = estimateFreq (render (sine, p, 60, 1.0).audio, 48000.0, 4800);
        const double f72 = estimateFreq (render (sine, p, 72, 1.0).audio, 48000.0, 4800);
        check (std::abs (f60 - 440.0) < 22.0, "note 60 plays at 440 Hz (got " + String (f60, 1) + ")");
        check (std::abs (f72 - 880.0) < 44.0, "note 72 plays at 880 Hz (got " + String (f72, 1) + ")");
        auto q = p; q.pitch = -12;
        const double fDown = estimateFreq (render (sine, q, 60, 1.0).audio, 48000.0, 4800);
        check (std::abs (fDown - 220.0) < 15.0, "pitch -12 st plays at 220 Hz (got " + String (fDown, 1) + ")");
    }

    // 3. density: ~N grains per second
    {
        auto q = p; q.density = 20;
        auto r = render (sine, q, 60, 2.0);
        check (r.grains >= 32 && r.grains <= 48, "density 20/s gives ~40 grains in 2 s (got " + String (r.grains) + ")");
        q.density = 100;
        r = render (sine, q, 60, 1.0);
        check (r.grains >= 85 && r.grains <= 115, "density 100/s gives ~100 grains in 1 s (got " + String (r.grains) + ")");
    }

    // 4. freeze holds the position; grain dots sit around it
    {
        gs::GrainEngine e;
        auto q = p; q.position = 0.25f;
        render (sine, q, 60, 0.5, 48000.0, &e);
        gs::GrainDot dots[256];
        const int n = e.getGrainDots (dots, 256);
        bool near = n > 0;
        for (int i = 0; i < n; ++i) near = near && std::abs (dots[i].samplePos - 0.25f) < 0.06f;
        check (near, "freeze keeps grains at the position (" + String (n) + " grains shown)");
    }

    // 5. forward scan moves the playhead
    {
        gs::GrainEngine e;
        auto q = p; q.position = 0.1f; q.scanMode = gs::ScanMode::Forward; q.scanSpeed = 1.0f;
        render (sine, q, 60, 0.5, 48000.0, &e);
        const float ph = e.getPlayhead();
        check (ph > 0.3f && ph < 0.4f, "forward scan at 1x moves 0.5 s through a 2 s sample (playhead " + String (ph, 3) + ")");
    }

    // 6. every mode renders without blowing up (windows, filters, reverse, ping-pong, tiny/huge grains)
    {
        bool ok = true;
        for (int w = 0; w < 4; ++w)
            for (int f = 0; f < 4; ++f)
            {
                auto q = p;
                q.window = (gs::WindowType) w; q.filter = (gs::FilterType) f; q.reverse = 0.5f;
                q.scanMode = gs::ScanMode::PingPong; q.scanSpeed = 3.0f; q.spray = 1.0f;
                q.sizeMs = (w % 2) ? 5.0f : 1000.0f; q.density = 200; q.pitchRandom = 12; q.resonance = 1.0f;
                auto r = render (sine, q, 40 + w * 10, 0.4);
                for (int i = 0; i < r.audio.getNumSamples(); ++i)
                    if (! std::isfinite (r.audio.getSample (0, i)) || std::abs (r.audio.getSample (0, i)) > 20.0f) ok = false;
            }
        check (ok, "all window/filter/scan combinations stay finite and bounded");
    }

    // 7. note off releases to silence
    {
        gs::GrainEngine e;
        auto q = p; q.release = 0.05f;
        render (sine, q, 60, 0.3, 48000.0, &e);
        e.noteOff (60);
        AudioBuffer<float> tail (2, 48000); tail.clear();
        const gs::Modulation mod;
        for (int pos = 0; pos < 48000; pos += 512) e.render (tail, pos, jmin (512, 48000 - pos), q, mod);
        check (tail.getMagnitude (24000, 24000) < 1e-4f && e.activeVoices() == 0, "note off fades to silence");
    }

    // 8. FLAC embed round trip (sample stored inside the Ableton project)
    {
        auto block = gs::encodeSample (*sine);
        gs::SamplePtr back;
        auto r = gs::decodeSample (block, "sine", {}, back);
        bool ok = r.wasOk() && back && back->length() == sine->length();
        float err = 0;
        if (ok)
            for (int i = 0; i < sine->length(); ++i)
                err = jmax (err, std::abs (back->audio.getSample (0, i) - sine->audio.getSample (0, i)));
        check (ok && err < 1e-4f, "embedded FLAC round trip (" + String (block.getSize() / 1024) + " KB, max error " + String (err, 7) + ")");
    }

    // 9. load from a WAV file on disk
    {
        auto f = tmp.getChildFile ("gs_selftest.wav");
        f.deleteFile();
        {
            WavAudioFormat wav;
            std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (f), 44100.0, 1, 16, {}, 0));
            AudioBuffer<float> mono (1, 22050);
            for (int i = 0; i < 22050; ++i) mono.setSample (0, i, 0.5f * (float) std::sin (i * 0.05));
            w->writeFromAudioSampleBuffer (mono, 0, 22050);
        }
        gs::SamplePtr s;
        auto r = gs::loadSample (f, s);
        check (r.wasOk() && s && s->length() == 22050 && s->audio.getNumChannels() == 2 && ! s->peaks.empty(),
               "loads a mono WAV file (" + r.getErrorMessage() + ")");
        check (gs::isAudioFile ("x.FLAC") && gs::isAudioFile ("a.mp3") && ! gs::isAudioFile ("a.txt"), "recognises audio file types");
        f.deleteFile();
    }

    std::printf ("\n%s (%d failure%s)\n", failures == 0 ? "ALL TESTS PASSED" : "TESTS FAILED", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
