// Command-line self-test for the Grain Shaper engine. Exit code 0 = all passed.
#include "../Source/GrainEngine.h"
#include "../Source/SampleData.h"
#include "../Source/Rhythm.h"
#include <cstdio>

using namespace juce;

static int failures = 0;
static void check (bool ok, const String& what)
{
    std::printf ("%s  %s\n", ok ? "PASS" : "FAIL", what.toRawUTF8());
    if (! ok) ++failures;
}

static std::vector<float> pattern (const char* p)
{
    std::vector<float> v;
    for (const char* c = p; *c; ++c) v.push_back (*c == 'x' ? 1.0f : 0.0f);
    return v;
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


    // ---------------- rhythm section ----------------
    namespace R = gs::rhythm;

    // 10. curve evaluation: steps are sharp, ramps are linear, curves bend
    {
        auto st = R::steps ({ 0.0f, 1.0f, 0.25f, 0.75f });
        const bool stepsOk = std::abs (R::evaluate (st, 0.1f) - 0.0f) < 1e-4f && std::abs (R::evaluate (st, 0.3f) - 1.0f) < 1e-4f
                          && std::abs (R::evaluate (st, 0.25f) - 1.0f) < 1e-4f && std::abs (R::evaluate (st, 0.9f) - 0.75f) < 1e-4f;
        check (stepsOk, "step shapes jump exactly on the step boundaries");
        R::Points ramp { { 0, 0, 0 }, { 1, 1, 0 } };
        check (std::abs (R::evaluate (ramp, 0.3f) - 0.3f) < 1e-4f, "straight ramps are linear");
        ramp[0].curve = 0.8f;
        check (R::evaluate (ramp, 0.5f) < 0.2f, "positive curve bends a ramp (slow start)");
        auto sl = R::steps ({ 0.0f, 1.0f }, 0.5f);
        check (std::abs (R::evaluate (sl, 0.375f) - 0.5f) < 0.02f, "HALion-style slope glides between steps");
    }

    // 11. timing: straight, dotted and triplet rates
    {
        check (std::abs (R::rateBeats (R::rateIndex ("1/4")) - 1.0) < 1e-9
            && std::abs (R::rateBeats (R::rateIndex ("1/8 D")) - 0.75) < 1e-9
            && std::abs (R::rateBeats (R::rateIndex ("1/8 T")) - 1.0 / 3.0) < 1e-9
            && std::abs (R::rateBeats (R::rateIndex ("2 bars")) - 8.0) < 1e-9, "rates: 1/4 = 1 beat, 1/8 D = 0.75, 1/8 T = 1/3, 2 bars = 8");
        check (R::gridSteps (R::rateIndex ("1 bar"), R::gridIndex ("1/16")) == 16
            && R::gridSteps (R::rateIndex ("1 bar"), R::gridIndex ("1/8 T")) == 12, "1 bar holds 16 sixteenths or 12 eighth-triplets");
        const float sw = R::applySwing (0.0625f * 1.2f, 16, 0.3f);
        check (sw < 0.0625f && std::abs (R::applySwing (0.125f, 16, 0.3f) - 0.125f) < 1e-5f, "swing delays every second step and keeps pairs aligned");
    }

    // 12. paint tool and serialisation
    {
        auto p = R::flat (1.0f);
        R::paintBlock (p, 0.25f, 0.5f, 0.0f);
        check (R::evaluate (p, 0.1f) > 0.99f && R::evaluate (p, 0.3f) < 0.01f && R::evaluate (p, 0.6f) > 0.99f, "Draw tool paints a step block");
        auto back = R::fromString (R::toString (p));
        bool same = back.size() == p.size();
        for (float x = 0; x < 1.0f && same; x += 0.01f) same = std::abs (R::evaluate (back, x) - R::evaluate (p, x)) < 1e-3f;
        check (same, "lane curves survive saving and loading");
        const auto& pr = R::factoryPresets();
        auto t = R::patternToTree (pr[0].pattern);
        auto pb = R::patternFromTree (t);
        check (pb.lanes[R::Position].on && pb.lanes[R::Position].rate == pr[0].pattern.lanes[R::Position].rate, "rhythm presets survive saving and loading");
    }

    // 13. every preset and shape is valid
    {
        bool ok = true;
        int lanesUsed = 0, playhead = 0, filter = 0, pitch = 0;
        for (auto& d : R::factoryPresets())
            for (int l = 0; l < R::NumLanes; ++l)
            {
                const auto& s = d.pattern.lanes[(size_t) l];
                if (s.points.size() < 2 || s.points.front().x != 0.0f || s.points.back().x != 1.0f) ok = false;
                for (size_t i = 1; i < s.points.size(); ++i) if (s.points[i].x < s.points[i - 1].x) ok = false;
                if (s.on) { ++lanesUsed; playhead += l == R::Position; filter += l == R::Filter; pitch += l == R::Pitch; }
            }
        for (int i = 0; i < (int) R::shapes().size(); ++i)
        {
            auto pts = R::makeShape (i);
            if (pts.size() < 2 || pts.front().x != 0.0f || pts.back().x != 1.0f) ok = false;
        }
        check (ok, String ((int) R::factoryPresets().size()) + " presets and " + String ((int) R::shapes().size()) + " shapes are well formed");
        check (playhead >= 5 && filter >= 5 && pitch >= 5, "presets move the playhead (" + String (playhead) + "), filter (" + String (filter)
                                                            + ") and pitch (" + String (pitch) + ")");
    }

    // 14. tempo-synced volume gate really chops the audio on the beat
    {
        R::Modulator m;
        m.prepare (48000.0);
        m.setTable (R::Volume, R::gate ({ 1, 1, 1, 1 }, 0.5f)); // quarter notes, on for the first half
        std::array<R::LaneRuntime, R::NumLanes> lanes;
        lanes[R::Volume].on = true; lanes[R::Volume].cycleBeats = 4.0; lanes[R::Volume].gridSteps = 16; lanes[R::Volume].depth = 1.0f;

        gs::GrainEngine e;
        e.prepare (48000.0, 512);
        e.setSample (sine);
        e.noteOn (60, 1.0f);
        auto q = p; q.density = 80; q.sizeMs = 60;
        const double bpm = 120.0, beatsPerSample = bpm / 60.0 / 48000.0;
        const int total = 48000 * 2; // 4 beats at 120 BPM
        AudioBuffer<float> out (2, total); out.clear();
        for (int pos = 0; pos < total; pos += 32)
        {
            const auto mod = m.compute (pos * beatsPerSample, lanes, 0.0f, true, 32);
            e.render (out, pos, 32, q, mod);
        }
        // beat 2 (samples 24000..36000): first half on, second half off
        const float onRms  = out.getRMSLevel (0, 24000 + 1000, 10000);
        const float offRms = out.getRMSLevel (0, 36000 + 1000, 10000);
        check (onRms > 0.05f && offRms < onRms * 0.02f, "volume lane gates in time with 120 BPM (on " + String (onRms, 3) + ", off " + String (offRms, 5) + ")");

        // pitch lane: +12 semitones on the 2nd half
        R::Modulator mp;
        mp.prepare (48000.0);
        mp.setTable (R::Pitch, R::semitoneSteps ({ 0, 12 }, 12.0f));
        std::array<R::LaneRuntime, R::NumLanes> pl;
        pl[R::Pitch].on = true; pl[R::Pitch].cycleBeats = 4.0; pl[R::Pitch].depth = 12.0f;
        const auto m1 = mp.compute (0.5, pl, 0.0f, true, 32);
        const auto m2 = mp.compute (2.5, pl, 0.0f, true, 32);
        check (std::abs (m1.pitch) < 0.01f && std::abs (m2.pitch - 12.0f) < 0.01f, "pitch lane steps 0 -> +12 semitones");

        // filter lane closes the filter by the depth in octaves
        R::Modulator mf;
        mf.prepare (48000.0);
        mf.setTable (R::Filter, R::steps ({ 1.0f, 0.0f }));
        std::array<R::LaneRuntime, R::NumLanes> fl;
        fl[R::Filter].on = true; fl[R::Filter].cycleBeats = 1.0; fl[R::Filter].depth = 5.0f;
        check (std::abs (mf.compute (0.25, fl, 0, true, 32).cutoff) < 0.01f && std::abs (mf.compute (0.75, fl, 0, true, 32).cutoff + 5.0f) < 0.01f,
               "filter lane sweeps the cutoff down 5 octaves at 1/4 rate");

        // position lane moves the read point
        R::Modulator mpos;
        mpos.prepare (48000.0);
        mpos.setTable (R::Position, R::steps ({ 0.5f, 1.0f }));
        std::array<R::LaneRuntime, R::NumLanes> ppl;
        ppl[R::Position].on = true; ppl[R::Position].cycleBeats = 0.5; ppl[R::Position].depth = 0.5f;
        gs::GrainEngine e2;
        e2.prepare (48000.0, 512);
        e2.setSample (sine);
        e2.noteOn (60, 1.0f);
        auto q2 = p; q2.position = 0.2f;
        AudioBuffer<float> o2 (2, 32);
        float before = -1, after = -1;
        for (int pos = 0; pos < 12000; pos += 32)
        {
            o2.clear();
            e2.render (o2, 0, 32, q2, mpos.compute (pos * beatsPerSample, ppl, 0, true, 32));
            if (pos == 2880) before = e2.getPlayhead();
            if (pos == 8960) after = e2.getPlayhead();
        }
        check (std::abs (before - 0.2f) < 0.01f && std::abs (after - 0.45f) < 0.01f,
               "position lane jumps the playhead on the 1/16 beat (" + String (before, 3) + " -> " + String (after, 3) + ")");
    }

    // 15. grain trigger lane: hits fire grains exactly on the drawn 16ths
    {
        R::Modulator m;
        m.prepare (48000.0);
        m.setTable (R::Trigger, R::steps (pattern ("x...x...x.x.xxxx")));
        R::LaneRuntime t; t.on = true; t.cycleBeats = 4.0; t.gridSteps = 16; t.depth = 1.0f;
        const double bps = 120.0 / 60.0 / 48000.0;   // beats per sample
        std::vector<int> all;
        std::vector<int> tmp;
        for (int pos = 0; pos < 96000; pos += 32)
        {
            tmp.clear();
            m.collectTriggers (pos * bps, bps, 32, t, 0.0f, tmp);
            for (int o : tmp) all.push_back (pos + o);
        }
        // a 16th at 120 BPM = 6000 samples; hits at steps 0,4,8,10,12,13,14,15
        const std::vector<int> expect { 0, 24000, 48000, 60000, 72000, 78000, 84000, 90000 };
        bool ok = all.size() == expect.size();
        for (size_t i = 0; ok && i < all.size(); ++i) ok = std::abs (all[i] - expect[i]) <= 1;
        check (ok, "trigger lane fires on the drawn 16th steps (" + String ((int) all.size()) + " hits)");

        t.depth = 3.0f; all.clear(); m.reset();
        for (int pos = 0; pos < 96000; pos += 32)
        {
            tmp.clear();
            m.collectTriggers (pos * bps, bps, 32, t, 0.0f, tmp);
            for (int o : tmp) all.push_back (pos + o);
        }
        check (all.size() == 24, "Repeats = 3 ratchets each hit into 3 grains (" + String ((int) all.size()) + ")");

        // engine in trigger mode starts grains only on hits
        gs::GrainEngine e;
        e.prepare (48000.0, 512);
        e.setSample (sine);
        e.noteOn (60, 1.0f);
        gs::Modulation mod; mod.triggerMode = true;
        AudioBuffer<float> o (2, 32);
        t.depth = 1.0f; m.reset();
        for (int pos = 0; pos < 96000; pos += 32)
        {
            tmp.clear();
            m.collectTriggers (pos * bps, bps, 32, t, 0.0f, tmp);
            o.clear();
            e.render (o, 0, 32, p, mod, &tmp);
        }
        check (e.grainsStartedTotal() == 8, "trigger mode: one grain per hit (" + String (e.grainsStartedTotal()) + ")");
    }

    // 16. HALion-style slope, free Hz, edit actions
    {
        auto st = R::steps ({ 0.0f, 1.0f, 0.0f, 1.0f });
        auto rising = R::applySlope (st, 4, R::SlopeRising, 1.0f);
        auto falling = R::applySlope (st, 4, R::SlopeFalling, 1.0f);
        check (std::abs (R::evaluate (rising, 0.375f) - 0.5f) < 0.02f && R::evaluate (rising, 0.55f) < 0.01f,
               "slope on rising edges ramps up, keeps falling edges hard");
        check (R::evaluate (falling, 0.375f) > 0.99f && std::abs (R::evaluate (falling, 0.625f) - 0.5f) < 0.02f,
               "slope on falling edges ramps down, keeps rising edges hard");
        check (R::isFreeRate (R::rateIndex ("Free (Hz)")) && ! R::isFreeRate (R::rateIndex ("1/4")), "Free (Hz) rate is available");

        auto saw = R::Points { { 0, 0, 0 }, { 1, 1, 0 } };
        check (std::abs (R::evaluate (R::inverted (saw), 0.25f) - 0.75f) < 1e-3f
            && std::abs (R::evaluate (R::reversed (saw), 0.25f) - 0.75f) < 1e-3f, "invert and reverse");
        auto sq = R::steps ({ 1, 0, 0, 0 });
        auto sh = R::shifted (sq, 0.25f);
        check (R::evaluate (sh, 0.1f) < 0.01f && R::evaluate (sh, 0.3f) > 0.99f && R::evaluate (sh, 0.6f) < 0.01f, "shift moves the pattern one step right");
        auto e516 = R::euclid (5, 16);
        int hits = 0; for (float v : e516) hits += v > 0.5f;
        check (hits == 5 && e516[0] > 0.5f, "euclidean 5/16 has 5 evenly spread hits");
    }

    // 17. Reese Maker: detuned grain layers beat against each other
    {
        // strength of the amplitude envelope at the expected beat frequency (two layers 24 cents apart at 440 Hz)
        auto beatStrength = [&] (float detune)
        {
            auto q = p; q.detune = detune; q.density = 120; q.sizeMs = 85; q.panSpread = 0;
            auto r = render (sine, q, 60, 3.0);
            std::vector<double> env;
            for (int i = 24000; i + 480 <= r.audio.getNumSamples(); i += 480) env.push_back (r.audio.getRMSLevel (0, i, 480));
            double mean = 0; for (double e : env) mean += e; mean /= (double) env.size();
            const double fBeat = 440.0 * (std::pow (2.0, 12.0 / 1200.0) - std::pow (2.0, -12.0 / 1200.0)); // ~6.1 Hz
            double re = 0, im = 0;
            for (size_t i = 0; i < env.size(); ++i)
            {
                const double t = (double) i / 100.0; // envelope sampled at 100 Hz
                re += (env[i] - mean) * std::cos (MathConstants<double>::twoPi * fBeat * t);
                im += (env[i] - mean) * std::sin (MathConstants<double>::twoPi * fBeat * t);
            }
            return std::sqrt (re * re + im * im) / (double) env.size() / std::max (1e-9, mean);
        };
        const double plain = beatStrength (0.0f), reese = beatStrength (24.0f);
        check (reese > 0.15 && reese > plain * 3.0, "Detune makes the Reese beating at ~6 Hz (" + String (plain, 3) + " -> " + String (reese, 3) + ")");
        const R::PresetDef* found = nullptr;
        for (auto& d : R::factoryPresets()) if (d.name == "Reese Maker") found = &d;
        bool ok = found != nullptr && found->pattern.lanes[R::Filter].on && ! found->sound.empty();
        if (ok) { bool hasDetune = false; for (auto& [id, v] : found->sound) if (id == "detune" && v > 10.0f) hasDetune = true; ok = hasDetune; }
        check (ok, "Reese Maker preset sets the sound (detune, filter, envelope) and a moving filter lane");
    }

    // 18. Sampler mode: plain playback, pitched by the keys, loop / one-shot, and the rhythm lanes still apply
    {
        auto sp = p; sp.mode = gs::EngineMode::Sampler; sp.position = 0.0f;
        const double f60 = estimateFreq (render (sine, sp, 60, 1.0).audio, 48000.0, 4800);
        const double f72 = estimateFreq (render (sine, sp, 72, 1.0).audio, 48000.0, 4800);
        check (std::abs (f60 - 440.0) < 3.0 && std::abs (f72 - 880.0) < 6.0,
               "Sampler mode plays the sample at its pitch, an octave up at C4 (" + String (f60, 1) + " / " + String (f72, 1) + " Hz)");

        auto looped = render (sine, sp, 60, 3.0);          // 2 s sample, loop on
        sp.loop = false;
        auto oneShot = render (sine, sp, 60, 3.0);
        check (looped.audio.getRMSLevel (0, 48000 * 2 + 4800, 24000) > 0.1f, "Sampler loop keeps playing past the end of the sample");
        check (oneShot.audio.getRMSLevel (0, 48000 * 2 + 4800, 24000) < 1e-4f, "Sampler one-shot stops at the end of the region");

        // volume lane gates the sampler in time
        R::Modulator m; m.prepare (48000.0);
        m.setTable (R::Volume, R::gate ({ 1, 1, 1, 1 }, 0.5f));
        std::array<R::LaneRuntime, R::NumLanes> lanes;
        lanes[R::Volume].on = true; lanes[R::Volume].cycleBeats = 4.0; lanes[R::Volume].gridSteps = 16; lanes[R::Volume].depth = 1.0f;
        gs::GrainEngine e; e.prepare (48000.0, 512); e.setSample (sine); e.noteOn (60, 1.0f);
        sp.loop = true;
        const double bps = 120.0 / 60.0 / 48000.0;
        AudioBuffer<float> out (2, 96000); out.clear();
        for (int pos = 0; pos < 96000; pos += 32) e.render (out, pos, 32, sp, m.compute (pos * bps, lanes, 0, true, 32));
        const float on = out.getRMSLevel (0, 25000, 10000), off = out.getRMSLevel (0, 37000, 10000);
        check (on > 0.1f && off < on * 0.02f, "Volume lane gates Sampler mode (on " + String (on, 3) + ", off " + String (off, 5) + ")");

        // trigger lane restarts the sample; position lane offsets the playhead
        gs::GrainEngine e2; e2.prepare (48000.0, 512); e2.setSample (sine); e2.noteOn (60, 1.0f);
        gs::Modulation mod;
        AudioBuffer<float> o (2, 32);
        for (int pos = 0; pos < 24000; pos += 32) { o.clear(); e2.render (o, 0, 32, sp, mod); }
        const float before = e2.getPlayhead();
        mod.triggerMode = true;
        std::vector<int> hit { 0 };
        o.clear(); e2.render (o, 0, 32, sp, mod, &hit);
        const float after = e2.getPlayhead();
        mod.triggerMode = false; mod.position = 0.25f;
        o.clear(); e2.render (o, 0, 32, sp, mod);
        const float shifted = e2.getPlayhead();
        check (before > 0.2f && after < 0.01f && std::abs (shifted - 0.25f) < 0.01f,
               "Trigger restarts the sample, Position lane jumps the playhead (" + String (before, 3) + " -> " + String (after, 3) + " -> " + String (shifted, 3) + ")");

        // Detune in Sampler mode: two copies beat against each other
        auto d = sp; d.detune = 24.0f; d.panSpread = 0.0f;
        auto rr = render (sine, d, 60, 2.0);
        float lo = 1e9f, hi = 0;
        for (int i = 24000; i + 480 <= rr.audio.getNumSamples(); i += 480) { const float v = rr.audio.getRMSLevel (0, i, 480); lo = jmin (lo, v); hi = jmax (hi, v); }
        check (hi > 0.3f && lo < hi * 0.2f, "Detune in Sampler mode makes deep beating (min " + String (lo, 3) + ", max " + String (hi, 3) + ")");
    }

    // 19. Sampler Position switch: Tape Scrub bends pitch with a moving Position lane, Keep Pitch does not
    {
        auto freqWithRamp = [&] (gs::ScrubMode mode)
        {
            auto sp = p; sp.mode = gs::EngineMode::Sampler; sp.position = 0.0f; sp.scrub = mode;
            gs::GrainEngine e; e.prepare (48000.0, 512); e.setSample (sine); e.noteOn (60, 1.0f);
            AudioBuffer<float> out (2, 48000); out.clear();
            gs::Modulation mod;
            for (int pos = 0; pos < 48000; pos += 32)
            {
                mod.position = 0.25f * (float) pos / 48000.0f;  // +25 % of a 2 s region per second = 1.5x speed
                e.render (out, pos, 32, sp, mod);
            }
            return estimateFreq (out, 48000.0, 4800);
        };
        const double tape = freqWithRamp (gs::ScrubMode::Tape), keep = freqWithRamp (gs::ScrubMode::KeepPitch);
        freqWithRamp (gs::ScrubMode::Blend);
        check (std::abs (tape - 660.0) < 25.0, "Tape Scrub: a rising Position lane speeds playback up 1.5x (" + String (tape, 1) + " Hz)");
        check (std::abs (keep - 440.0) < 25.0, "Keep Pitch: the same Position lane leaves the pitch at 440 Hz (" + String (keep, 1) + " Hz)");
    }

    // ---------------- playback quality and click-free behaviour ----------------
    {
        auto sp0 = p; sp0.mode = gs::EngineMode::Sampler; sp0.volumeDb = 0; sp0.attack = 0.001f; sp0.panSpread = 0; sp0.position = 0.25f;
        auto noise = std::make_shared<gs::SampleData>();
        noise->sampleRate = 48000.0; noise->name = "noise"; noise->audio.setSize (2, 96000);
        Random rnd (42);
        for (int i = 0; i < 96000; ++i) { const float x = rnd.nextFloat() * 1.6f - 0.8f; noise->audio.setSample (0, i, x); noise->audio.setSample (1, i, x); }
        noise->computePeaks();

        // 20. null test: at the original pitch with matching rates, playback is the source, sample for sample
        for (int q = 0; q < 3; ++q)
        {
            auto sp = sp0; sp.quality = (gs::Quality) q;
            auto r = render (noise, sp, 60, 0.5);
            const int startFrame = (int) std::round (0.25 * (96000 - 1));
            float maxErr = 0;
            for (int i = 200; i < 20000; ++i) maxErr = jmax (maxErr, std::abs (r.audio.getSample (0, i) - noise->audio.getSample (0, startFrame + i)));
            check (maxErr < 1.0e-5f, "null test (" + gs::qualityNames()[q] + "): original pitch plays the exact source samples (max error " + String (maxErr, 8) + ")");
        }

        // 21. 44.1 kHz sample in a 48 kHz project: converted once at load, flat to 18 kHz
        {
            bool ok = true; String report;
            for (double f : { 1000.0, 5000.0, 10000.0, 15000.0, 18000.0 })
            {
                auto src = makeSine (f, 44100.0, 1.0);
                auto conv = std::make_shared<gs::SampleData>();
                conv->audio = gs::resampleBuffer (src->audio, 44100.0, 48000.0);
                conv->sampleRate = 48000.0;
                auto sp = sp0; sp.position = 0.0f;
                auto r = render (conv, sp, 60, 0.6);
                const float db = Decibels::gainToDecibels (r.audio.getRMSLevel (0, 4800, 19200) / (0.8f / std::sqrt (2.0f)));
                report << String (roundToInt (f / 1000)) << "k " << String (db, 2) << "  ";
                ok = ok && std::abs (db) < 0.1f;
            }
            check (ok, "44.1 kHz sample in a 48 kHz project: within 0.1 dB up to 18 kHz (" + report.trim() + ")");
        }

        // 22. interpolation noise, 5 kHz tone played an octave down
        auto residualDb = [] (const AudioBuffer<float>& b, double f)
        {
            const float* d = b.getReadPointer (0);
            double ss = 0, cc = 0, sx = 0, cx = 0;
            for (int i = 9600; i < 38400; ++i) { const double ph = MathConstants<double>::twoPi * f * i / 48000.0;
                ss += std::sin (ph) * std::sin (ph); cc += std::cos (ph) * std::cos (ph); sx += std::sin (ph) * d[i]; cx += std::cos (ph) * d[i]; }
            const double a = sx / ss, c = cx / cc; double res = 0, tot = 0;
            for (int i = 9600; i < 38400; ++i) { const double ph = MathConstants<double>::twoPi * f * i / 48000.0;
                const double e = d[i] - (a * std::sin (ph) + c * std::cos (ph)); res += e * e; tot += (double) d[i] * d[i]; }
            return 10.0 * std::log10 (res / tot);
        };
        double noiseDb[3];
        for (int q = 0; q < 3; ++q)
        {
            auto sp = sp0; sp.quality = (gs::Quality) q; sp.position = 0.0f;
            noiseDb[q] = residualDb (render (makeSine (5000.0, 48000.0, 2.0), sp, 48, 1.0).audio, 2500.0);
        }
        check (noiseDb[1] < -60.0 && noiseDb[2] < -90.0 && noiseDb[1] < noiseDb[0] - 20.0,
               "interpolation noise an octave down: Normal " + String (noiseDb[0], 1) + " dB, High " + String (noiseDb[1], 1)
               + " dB, Best " + String (noiseDb[2], 1) + " dB");

        // 23. aliasing: an 18 kHz tone pitched up an octave (36 kHz) must disappear in Best, not fold back
        {
            auto sp = sp0; sp.position = 0.0f;
            sp.quality = gs::Quality::Best;
            const float best = render (makeSine (18000.0, 48000.0, 2.0), sp, 72, 1.0).audio.getRMSLevel (0, 9600, 28800);
            sp.quality = gs::Quality::Normal;
            const float normal = render (makeSine (18000.0, 48000.0, 2.0), sp, 72, 1.0).audio.getRMSLevel (0, 9600, 28800);
            const float ref = 0.8f / std::sqrt (2.0f);
            check (Decibels::gainToDecibels (best / ref) < -60.0f,
                   "Best removes aliasing: 18 kHz up an octave is " + String (Decibels::gainToDecibels (best / ref), 1)
                   + " dB (Normal folds back at " + String (Decibels::gainToDecibels (normal / ref), 1) + " dB)");
        }

        auto maxStepIn = [] (const AudioBuffer<float>& b, int from, int to)
        {
            float m = 0;
            for (int i = jmax (1, from); i < jmin (b.getNumSamples(), to); ++i)
                m = jmax (m, std::abs (b.getSample (0, i) - b.getSample (0, i - 1)), std::abs (b.getSample (1, i) - b.getSample (1, i - 1)));
            return m;
        };
        auto low = makeSine (100.0, 48000.0, 2.0);
        const float normalStep = 0.8f * (float) (MathConstants<double>::twoPi * 100.0 / 48000.0);

        // 24. hard Volume gate: the edge takes about the De-click time, not a click
        {
            R::Modulator m; m.prepare (48000.0);
            m.setTable (R::Volume, R::gate ({ 1, 1, 1, 1 }, 0.5f));
            std::array<R::LaneRuntime, R::NumLanes> lanes;
            lanes[R::Volume].on = true; lanes[R::Volume].cycleBeats = 4.0; lanes[R::Volume].gridSteps = 16; lanes[R::Volume].depth = 1.0f;
            gs::GrainEngine e; e.prepare (48000.0, 512); e.setSample (low); e.noteOn (60, 1.0f);
            AudioBuffer<float> out (2, 96000); out.clear();
            const double bps = 120.0 / 60.0 / 48000.0;
            for (int pos = 0; pos < 96000; pos += 32) e.render (out, pos, 32, sp0, m.compute (pos * bps, lanes, 0, true, 32));
            int fall = 0; const float lvl = out.getMagnitude (0, 34000, 1000);
            for (int i = 36000 - 64; i < 36000 + 2000; ++i) if (std::abs (out.getSample (0, i)) > lvl * 0.1f) fall = i - 36000;
            check (fall / 48.0 >= 1.4 && fall / 48.0 <= 3.0, "Volume gate edge is de-clicked: falls to 10% in " + String (fall / 48.0, 2) + " ms");
        }

        // 25. same-note retrigger fades the old note out instead of cutting it
        {
            gs::GrainEngine e; e.prepare (48000.0, 512); e.setSample (low);
            e.noteOn (60, 1.0f);
            AudioBuffer<float> out (2, 9600); out.clear();
            const gs::Modulation mod;
            for (int pos = 0; pos < 4800 + 128; pos += 32) e.render (out, pos, 32, sp0, mod);
            e.noteOn (60, 1.0f);
            for (int pos = 4800 + 128; pos < 9600; pos += 32) e.render (out, pos, 32, sp0, mod);
            const float step = maxStepIn (out, 4900, 5600);
            check (step < normalStep * 3.0f, "retriggering a note is click-free (biggest step " + String (step / normalStep, 1) + "x a normal step)");
        }

        // 26. loop seam at an awkward point is crossfaded
        {
            auto sp = sp0; sp.position = 0.0f; sp.regionStart = 0.0f; sp.regionEnd = 0.0617f; sp.loop = true; // 123 ms, mid-cycle
            auto r = render (low, sp, 60, 1.0);
            const float step = maxStepIn (r.audio, 200, 48000);
            check (step < normalStep * 3.0f, "loop seam is click-free (biggest step " + String (step / normalStep, 1) + "x a normal step)");
        }

        // 27. restarting a finished one-shot fades in
        {
            auto sp = sp0; sp.loop = false; sp.position = 0.3f; sp.regionEnd = 0.1f; sp.regionStart = 0.0f;
            gs::GrainEngine e; e.prepare (48000.0, 512); e.setSample (low); e.noteOn (60, 1.0f);
            AudioBuffer<float> out (2, 48000); out.clear();
            gs::Modulation mod; mod.triggerMode = true;
            std::vector<int> none, hit { 0 };
            for (int pos = 0; pos < 48000; pos += 32) e.render (out, pos, 32, sp, mod, pos == 24000 ? &hit : &none);
            const float step = maxStepIn (out, 100, 48000);
            check (step < normalStep * 3.0f, "one-shot end and restart are click-free (biggest step " + String (step / normalStep, 1) + "x a normal step)");
        }

        // 28. zero snap starts playback at a zero crossing
        {
            auto sp = sp0; sp.position = 0.2531f; sp.zeroSnap = true; sp.attack = 0.001f;
            gs::GrainEngine e; e.prepare (48000.0, 512); e.setSample (low); e.noteOn (60, 1.0f);
            AudioBuffer<float> out (2, 64); out.clear();
            const gs::Modulation mod;
            e.render (out, 0, 64, sp, mod);
            const float startFrame = (float) (e.getPlayhead() * 96000.0f) - 64.0f; // where it began
            const float v0 = std::abs (low->audio.getSample (0, jlimit (0, 95999, (int) std::round (startFrame))));
            check (v0 < 0.02f, "Zero Snap starts on a zero crossing (sample value " + String (v0, 4) + ")");
        }

        // 29. a stepped Filter lane doesn't zipper
        {
            auto sp = sp0; sp.position = 0.0f; sp.filter = gs::FilterType::LowPass; sp.cutoff = 8000.0f; sp.resonance = 0.6f;
            R::Modulator m; m.prepare (48000.0);
            m.setTable (R::Filter, R::steps ({ 1.0f, 0.0f, 1.0f, 0.2f, 0.9f, 0.1f, 1.0f, 0.0f }));
            std::array<R::LaneRuntime, R::NumLanes> lanes;
            lanes[R::Filter].on = true; lanes[R::Filter].cycleBeats = 2.0; lanes[R::Filter].gridSteps = 8; lanes[R::Filter].depth = 6.0f;
            gs::GrainEngine e; e.prepare (48000.0, 512); e.setSample (low); e.noteOn (60, 1.0f);
            AudioBuffer<float> out (2, 96000); out.clear();
            const double bps = 120.0 / 60.0 / 48000.0;
            for (int pos = 0; pos < 96000; pos += 32) e.render (out, pos, 32, sp, m.compute (pos * bps, lanes, 0, true, 32));
            // compare each step with the local level: a click is a step far bigger than the waveform at that moment allows
            float worst = 0;
            const float perSample = (float) (MathConstants<double>::twoPi * 100.0 / 48000.0);
            for (int i = 2000; i < 96000; i += 240)
            {
                const float lvl = jmax (1.0e-3f, out.getMagnitude (0, jmax (0, i - 480), 960));
                worst = jmax (worst, maxStepIn (out, i, i + 240) / (lvl * perSample));
            }
            check (worst < 3.0f, "stepped Filter lane is smooth (biggest step " + String (worst, 1) + "x what the signal level allows)");
        }
    }

    // 30. dropped file links (as text) and broader file types
    {
        auto f = tmp.getChildFile ("gs drop test.wav");
        {
            WavAudioFormat wav;
            std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (f), 44100.0, 1, 16, {}, 0));
            AudioBuffer<float> mono (1, 4410); mono.clear();
            w->writeFromAudioSampleBuffer (mono, 0, 4410);
        }
        const auto url = URL (f).toString (false);
        check (gs::audioFileFromDragText (url) == f, "a dropped file:// link is recognised (" + url + ")");
        check (gs::audioFileFromDragText ("\"" + f.getFullPathName() + "\"\n") == f, "a dropped quoted path is recognised");
        check (gs::audioFileFromDragText ("hello") == File() && gs::isAudioFile ("Kick.AIFC") && gs::isAudioFile ("loop.wave"),
               "non-audio text is ignored; .aifc / .wave are accepted");
        f.deleteFile();
    }

    // 31. Smooth (per lane): big jumps glide over an S-curve; Original Pitch ignores every pitch change
    {
        R::Modulator m; m.prepare (48000.0);
        m.setTable (R::Volume, R::steps ({ 1.0f, 0.0f }));
        std::array<R::LaneRuntime, R::NumLanes> lanes;
        lanes[R::Volume].on = true; lanes[R::Volume].cycleBeats = 4.0; lanes[R::Volume].gridSteps = 2; lanes[R::Volume].depth = 1.0f;
        auto valueAfter = [&] (bool smooth, double ms)
        {
            lanes[R::Volume].autoSmooth = smooth;
            m.reset();
            const double bps = 120.0 / 60.0 / 48000.0;
            float v = 1.0f;
            const int stepAt = 48000;                       // beat 2 at 120 BPM: the 1 -> 0 step
            for (int pos = stepAt - 4800; pos < stepAt + (int) (ms * 48.0); pos += 32)
                v = m.compute (pos * bps, lanes, 0, true, 32).volume;
            return v;
        };
        const float hard1 = valueAfter (false, 1.0), soft1 = valueAfter (true, 1.0), soft2 = valueAfter (true, 2.0);
        const float soft40 = valueAfter (true, 40.0), soft60 = valueAfter (true, 60.0);
        check (hard1 < 0.01f && soft1 > 0.9f && soft2 > 0.75f && soft40 < 0.15f && soft60 < 0.03f,
               "Smooth turns a hard step into a ~40 ms S-curve (1 ms: " + String (soft1, 2) + ", 40 ms: " + String (soft40, 2)
               + ", 60 ms: " + String (soft60, 3) + "; off: " + String (hard1, 2) + ")");
        // small moves stay quick
        m.setTable (R::Volume, R::steps ({ 1.0f, 0.9f }));
        const float small = valueAfter (true, 15.0);
        check (std::abs (small - 0.9f) < 0.01f, "Smooth leaves small moves quick (" + String (small, 3) + " after 15 ms)");

        for (int mode = 0; mode < 2; ++mode)
        {
            auto sp = p; sp.mode = (gs::EngineMode) mode; sp.position = 0.0f; sp.pitch = 5; sp.fine = 30; sp.detune = 20; sp.pitchRandom = 3;
            sp.originalPitch = true;
            gs::GrainEngine e; e.prepare (48000.0, 512); e.setSample (sine); e.noteOn (72, 1.0f);
            AudioBuffer<float> out (2, 48000); out.clear();
            gs::Modulation mod; mod.pitch = 7.0f;
            for (int pos = 0; pos < 48000; pos += 32) e.render (out, pos, 32, sp, mod);
            const double f = estimateFreq (out, 48000.0, 4800);
            check (std::abs (f - 440.0) < 8.0, String (mode ? "Sampler" : "Granular") + ": Original Pitch plays 440 Hz on C4 with Pitch, Fine, Random, Detune and the Pitch lane all set ("
                   + String (f, 1) + " Hz)");
        }
    }

    // ---------------- Grain Shaper FX: live input ----------------
    {
        // emulate the FX processor: write each 32-sample slice of input into a ring buffer, then render from it
        struct LiveRig
        {
            std::shared_ptr<gs::SampleData> ring = std::make_shared<gs::SampleData>();
            gs::GrainEngine e;
            double head = 0;
            LiveRig()
            {
                ring->sampleRate = 48000.0; ring->audio.setSize (2, 48000 * 12); ring->audio.clear();
                e.prepare (48000.0, 512); e.setSample (ring); e.noteOn (60, 1.0f);
            }
            AudioBuffer<float> run (const AudioBuffer<float>& in, gs::GrainParams p, std::function<gs::Modulation (int)> modAt = {},
                                    std::function<std::vector<int> (int)> trigAt = {}, int holdFrom = -1)
            {
                p.live = true; p.liveWindow = 4.0 * 48000.0; p.attack = 0.001f; p.sustain = 1.0f;
                AudioBuffer<float> out (2, in.getNumSamples()); out.clear();
                const int len = ring->length();
                double holdHead = -1;
                for (int pos = 0; pos < in.getNumSamples(); pos += 32)
                {
                    const int n = jmin (32, in.getNumSamples() - pos);
                    const bool hold = holdFrom >= 0 && pos >= holdFrom;
                    if (! hold)
                    {
                        for (int i = 0; i < n; ++i)
                            for (int c = 0; c < 2; ++c)
                                ring->audio.setSample (c, (int) ((long long) (head + i) % len), in.getSample (jmin (c, in.getNumChannels() - 1), pos + i));
                        p.liveHead = head; p.liveHold = false;
                        head += n;
                    }
                    else
                    {
                        if (holdHead < 0) holdHead = head - 1;
                        p.liveHead = holdHead; p.liveHold = true;
                    }
                    const auto mod = modAt ? modAt (pos) : gs::Modulation();
                    std::vector<int> tr = trigAt ? trigAt (pos) : std::vector<int>();
                    e.render (out, pos, n, p, mod, tr.empty() ? nullptr : &tr);
                }
                return out;
            }
        };
        auto tone = [] (double f, int n) { AudioBuffer<float> b (2, n);
            for (int i = 0; i < n; ++i) { const float v = 0.5f * (float) std::sin (MathConstants<double>::twoPi * f * i / 48000.0); b.setSample (0, i, v); b.setSample (1, i, v); }
            return b; };
        auto base = p; base.mode = gs::EngineMode::Sampler; base.position = 0.0f; base.volumeDb = 0.0f; base.panSpread = 0.0f;

        // 32. pass-through: Sampler mode, no delay, no pitch -> the output is the track's audio, sample for sample
        {
            Random rnd (7);
            AudioBuffer<float> in (2, 48000);
            for (int i = 0; i < 48000; ++i) { const float x = rnd.nextFloat() - 0.5f; in.setSample (0, i, x); in.setSample (1, i, -x); }
            LiveRig rig;
            auto out = rig.run (in, base);
            float err = 0;
            for (int i = 200; i < 48000; ++i) err = jmax (err, std::abs (out.getSample (0, i) - in.getSample (0, i)), std::abs (out.getSample (1, i) - in.getSample (1, i)));
            check (err < 1.0e-5f, "FX pass-through: Sampler mode passes the track's audio through untouched (max error " + String (err, 8) + ")");
        }
        // 33. Position = delay
        {
            Random rnd (8);
            AudioBuffer<float> in (2, 96000);
            for (int i = 0; i < 96000; ++i) { const float x = rnd.nextFloat() - 0.5f; in.setSample (0, i, x); in.setSample (1, i, x); }
            LiveRig rig; auto q = base; q.position = 0.125f;   // 1/8 of 4 s = 0.5 s
            auto out = rig.run (in, q);
            float err = 0;
            for (int i = 30000; i < 96000; ++i) err = jmax (err, std::abs (out.getSample (0, i) - in.getSample (0, i - 24000)));
            check (err < 1.0e-5f, "FX Position delays the input (0.5 s, max error " + String (err, 8) + ")");
        }
        // 34. live pitch shift up an octave
        {
            LiveRig rig; auto q = base; q.pitch = 12.0f;
            auto out = rig.run (tone (440.0, 96000), q);
            const double f = estimateFreq (out, 48000.0, 9600);
            check (std::abs (f - 880.0) < 30.0, "FX Pitch shifts the live input up an octave (" + String (f, 1) + " Hz)");
        }
        // 35. live granular
        {
            LiveRig rig; auto q = base; q.mode = gs::EngineMode::Granular; q.position = 0.05f; q.density = 40; q.sizeMs = 100; q.spray = 0;
            auto out = rig.run (tone (440.0, 96000), q);
            const double f = estimateFreq (out, 48000.0, 24000);
            check (out.getRMSLevel (0, 24000, 72000) > 0.1f && std::abs (f - 440.0) < 15.0,
                   "FX Granular makes a grain cloud from the live input (" + String (f, 1) + " Hz, level " + String (out.getRMSLevel (0, 24000, 72000), 2) + ")");
        }
        // 36. stutter: Trigger hits with Repeats 2 replay the first half of each cell
        {
            Random rnd (9);
            AudioBuffer<float> in (2, 96000);
            for (int i = 0; i < 96000; ++i) { const float x = rnd.nextFloat() - 0.5f; in.setSample (0, i, x); in.setSample (1, i, x); }
            R::Modulator m; m.prepare (48000.0);
            m.setTable (R::Trigger, R::flat (1.0f));
            R::LaneRuntime tr; tr.on = true; tr.cycleBeats = 4.0; tr.gridSteps = 4; tr.depth = 2.0f;   // quarter-note cells, 2 repeats
            const double bps = 120.0 / 60.0 / 48000.0;
            LiveRig rig;
            gs::Modulation mod; mod.triggerMode = true;
            auto out = rig.run (in, base, [&] (int) { return mod; },
                                [&] (int pos) { std::vector<int> v; m.collectTriggers (pos * bps, bps, 32, tr, 0.0f, v); return v; });
            // cell = 24000 samples; the second half (12000..24000 of each cell) replays the first half
            double se = 0, sx = 0;
            for (int c = 1; c < 3; ++c)
                for (int i = 12000 + 600; i < 24000; ++i)
                {
                    const int t = c * 24000 + i;
                    const double e2 = out.getSample (0, t) - in.getSample (0, t - 12000);
                    se += e2 * e2; sx += (double) in.getSample (0, t) * in.getSample (0, t);
                }
            check (10.0 * std::log10 (se / sx) < -60.0, "FX Trigger Repeats stutter: each repeat replays the start of its cell ("
                   + String (10.0 * std::log10 (se / sx), 1) + " dB residual)");
        }
        // 37. Hold keeps playing the captured audio after the input stops
        {
            AudioBuffer<float> in = tone (440.0, 96000);
            for (int i = 48000; i < 96000; ++i) { in.setSample (0, i, 0.0f); in.setSample (1, i, 0.0f); }
            LiveRig rig;
            auto out = rig.run (in, base, {}, {}, 47000);
            check (out.getRMSLevel (0, 60000, 30000) > 0.2f, "FX Hold keeps playing the captured audio after the input goes silent (level "
                   + String (out.getRMSLevel (0, 60000, 30000), 2) + ")");
        }
    }

    std::printf ("\n%s (%d failure%s)\n", failures == 0 ? "ALL TESTS PASSED" : "TESTS FAILED", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
