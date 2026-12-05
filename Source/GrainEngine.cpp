#include "GrainEngine.h"

namespace gs
{
    // Trigger offsets: a Repeats hit inside a cell is stored as -(offset + 1)
    static inline int trigOffset (int t) noexcept { return t >= 0 ? t : -t - 1; }

    juce::StringArray scanModeNames() { return { "Freeze", "Forward", "Backward", "Ping-Pong" }; }
    juce::StringArray windowNames()   { return { "Smooth", "Tukey", "Triangle", "Hard" }; }
    juce::StringArray filterNames()   { return { "Off", "Low-pass", "High-pass", "Band-pass" }; }
    juce::StringArray engineModeNames() { return { "Granular", "Sampler" }; }
    juce::StringArray scrubModeNames()  { return { "Tape Scrub", "Keep Pitch", "Jump & Blend" }; }

    GrainEngine::GrainEngine()
    {
        for (auto& d : dots) d.store (0.0f);
    }

    void GrainEngine::prepare (double sampleRate, int maxBlock)
    {
        hostRate = sampleRate > 0 ? sampleRate : 44100.0;
        for (auto& v : voices)
        {
            v.env.setSampleRate (hostRate);
            v.active = false;
            for (auto& g : v.grains) g.active = false;
        }

        juce::dsp::ProcessSpec spec { hostRate, (juce::uint32) std::max (1, maxBlock), 2 };
        filter.prepare (spec);
        filter.reset();
        scratch.setSize (2, std::max (1, maxBlock), false, false, true);
    }

    void GrainEngine::setSample (SamplePtr s)
    {
        sample = std::move (s);
        allNotesOff();
        for (auto& v : voices) { v.active = false; for (auto& g : v.grains) g.active = false; }
    }

    void GrainEngine::ghostify (Voice& v)
    {
        // Copy the sounding voice into a spare slot and let the copy fade out over ~5 ms,
        // so the retriggered / stolen voice can restart without a click.
        for (auto& g : voices)
            if (! g.active && &g != &v)
            {
                g = v;
                g.ghostLen = g.ghostLeft = std::max (16, (int) (hostRate * 0.005));
                return;
            }
    }

    float GrainEngine::ghostGain (Voice& v) noexcept
    {
        if (v.ghostLen == 0) return 1.0f;
        if (v.ghostLeft <= 0) return 0.0f;
        const float g = (float) v.ghostLeft / (float) v.ghostLen;
        --v.ghostLeft;
        return g * g;
    }

    void GrainEngine::noteOn (int note, float velocity)
    {
        Voice* same = nullptr;
        int playing = 0;
        for (auto& v : voices)
            if (v.active && v.ghostLen == 0)
            {
                ++playing;
                if (v.note == note) same = &v;
            }

        Voice* target = nullptr;
        if (same != nullptr) { ghostify (*same); target = same; }                  // same note again
        else if (playing < kMaxVoices) for (auto& v : voices) if (! v.active) { target = &v; break; }
        if (target == nullptr)                                                     // steal the oldest
        {
            for (auto& v : voices)
                if (v.active && v.ghostLen == 0 && (target == nullptr || v.order < target->order)) target = &v;
            if (target != nullptr) ghostify (*target);
            else target = &voices[0];
        }

        auto& v = *target;
        v.active = true;
        v.ghostLen = v.ghostLeft = 0;
        v.note = note;
        v.velocity = juce::jlimit (0.05f, 1.0f, velocity);
        v.order = ++noteCounter;
        v.scanPos = -1.0;        // set from Position on the first render
        v.playA = -1.0;          // Sampler mode: start from Position on the first render
        v.fadeLeft = 0;
        v.finished = false;
        v.panInit = false;
        v.scanDir = 1.0;
        v.age = 0.0;
        v.untilNextGrain = 0.0;  // first grain right away
        for (auto& g : v.grains) g.active = false;
        v.env.reset();
        v.env.noteOn();
    }

    void GrainEngine::noteOff (int note)
    {
        for (auto& v : voices)
            if (v.active && v.ghostLen == 0 && v.note == note)
                v.env.noteOff();
    }

    void GrainEngine::allNotesOff()
    {
        for (auto& v : voices)
            if (v.active)
                v.env.noteOff();
    }

    int GrainEngine::activeVoices() const noexcept
    {
        int n = 0;
        for (auto& v : voices) n += v.active ? 1 : 0;
        return n;
    }

    float GrainEngine::windowAt (float x, WindowType w) const noexcept
    {
        x = juce::jlimit (0.0f, 1.0f, x);
        switch (w)
        {
            case WindowType::Hann:     return 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * x);
            case WindowType::Tukey:
            {
                const float edge = 0.2f; // 20% fades each side
                if (x < edge)        return 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * x / edge);
                if (x > 1.0f - edge) return 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * (1.0f - x) / edge);
                return 1.0f;
            }
            case WindowType::Triangle: return 1.0f - std::abs (2.0f * x - 1.0f);
            case WindowType::Hard:
            {
                // tiny 1% fades to avoid clicks
                const float edge = 0.01f;
                return std::min ({ 1.0f, x / edge, (1.0f - x) / edge });
            }
        }
        return 0.0f;
    }

    void GrainEngine::startGrain (Voice& v, const GrainParams& p, const Modulation& mod, double lo, double hi)
    {
        Grain* g = nullptr;
        for (auto& c : v.grains) if (! c.active) { g = &c; break; }
        if (g == nullptr) return; // voice is full: skip this grain

        const double regionLen = std::max (1.0, hi - lo);
        const double sprayFrames = (double) (uni (rng) * 2.0f - 1.0f) * p.spray * regionLen * 0.5;
        double centre = v.scanPos + (double) mod.position * regionLen + sprayFrames;
        // keep inside the region (wrap)
        while (centre < lo) centre += regionLen;
        while (centre >= hi) centre -= regionLen;

        const float semis = p.originalPitch ? 0.0f
                          : p.pitch + p.fine * 0.01f + mod.pitch
                          + (p.keyTrack ? (float) (v.note - 60) : 0.0f)
                          + (uni (rng) * 2.0f - 1.0f) * p.pitchRandom
                          + (v.detuneFlip ? 0.5f : -0.5f) * p.detune * 0.01f;
        v.detuneFlip = ! v.detuneFlip;
        const double ratio = std::pow (2.0, semis / 12.0) * (sample->sampleRate / hostRate);

        const bool reversed = uni (rng) < p.reverse;
        const int length = std::max (16, (int) (p.sizeMs * 0.001 * hostRate));

        if (p.detune > 0.01f && ! p.originalPitch)
        {
            // Unison / Reese: each detuned layer reads the sample continuously at its own speed
            // (looping a short window around the read point), so the layers stay phase-coherent
            // and drift against each other: the classic slow beating of two detuned oscillators.
            const double window = juce::jlimit (64.0, regionLen, 8.0 * length * ratio);
            const double travel = std::fmod (ratio * v.age, window);
            centre += travel - window * 0.5;
            while (centre < lo) centre += regionLen;
            while (centre >= hi) centre -= regionLen;
        }

        if (p.live)
        {
            // never read input that hasn't arrived yet: the whole grain must stay behind the newest frame
            const double newest = liveNow - std::abs (ratio) * length * 0.5 - std::max (0.0, std::abs (ratio) - 1.0) * length - 2.0;
            if (centre > newest) centre = newest;
        }

        g->active = true;
        g->length = length;
        g->age = 0;
        g->inc = reversed ? -ratio : ratio;
        g->pos = centre - g->inc * length * 0.5; // the grain is centred on the read point

        const float pan = juce::jlimit (-1.0f, 1.0f, (uni (rng) * 2.0f - 1.0f) * p.panSpread + mod.pan);
        const float angle = (pan + 1.0f) * juce::MathConstants<float>::pi * 0.25f;
        g->cut = sincGrain().cutoffIndexFor (std::abs (g->inc));
        g->gainL = std::cos (angle) * juce::MathConstants<float>::sqrt2;
        g->gainR = std::sin (angle) * juce::MathConstants<float>::sqrt2;
        ++grainsStarted;
    }

    //==============================================================================
    double GrainEngine::snapToZero (double frame, double range) const noexcept
    {
        const int len = sample->length();
        const float* L = sample->audio.getReadPointer (0);
        const float* R = sample->audio.getReadPointer (1);
        const int c = (int) std::round (frame);
        const int r = std::max (1, (int) range);
        int best = c;
        float bestScore = 1.0e9f;
        for (int i = std::max (1, c - r); i <= std::min (len - 1, c + r); ++i)
        {
            const float m0 = L[i - 1] + R[i - 1], m1 = L[i] + R[i];
            const bool crosses = (m0 <= 0.0f && m1 >= 0.0f) || (m0 >= 0.0f && m1 <= 0.0f);
            // both channels near zero, a real crossing preferred, then the closest one
            const float score = std::abs (L[i]) + std::abs (R[i]) + (crosses ? 0.0f : 1.0f) + 0.0001f * (float) std::abs (i - c) / (float) r;
            if (score < bestScore) { bestScore = score; best = i; }
        }
        return (double) best;
    }

    // Sampler mode: plain sample playback, pitched by the keys. The rhythm lanes still act on it:
    // Volume / Pan / Filter as usual, Pitch bends the playback rate, Position moves the read point
    // (see ScrubMode), Trigger hits restart the sample. Detune plays two copies slightly apart.
    void GrainEngine::renderSamplerVoice (Voice& v, const GrainParams& p, const Modulation& mod,
                                          const std::vector<int>* triggers, int numSamples, double loIn, double hiIn)
    {
        const int sampleLen = sample->length();
        const StereoReader rd { sample->audio.getReadPointer (0), sample->audio.getReadPointer (1), sampleLen };

        // whole-frame region and start points (no averaging of neighbours at the original pitch),
        // optionally moved to the nearest zero crossing of both channels
        const double snapRange = sample->sampleRate * 0.005;
        double lo = std::round (loIn), hi = std::round (hiIn);
        if (p.zeroSnap) { lo = snapToZero (lo, snapRange); hi = snapToZero (hi, snapRange); }
        if (hi - lo < 16.0) hi = std::min ((double) sampleLen, lo + 16.0);
        const double regionLen = hi - lo;
        const bool reversed = p.reverse >= 0.5f;
        const double dir = reversed ? -1.0 : 1.0;
        double startFrame = std::round (lo + juce::jlimit (0.0, 1.0, (double) p.position) * regionLen);
        if (reversed && startFrame <= lo) startFrame = hi - 1.0;   // backwards from the very start: begin at the end
        if (p.zeroSnap) startFrame = snapToZero (startFrame, snapRange);
        const int jumpFade = std::max (16, (int) (hostRate * 0.005));

        if (v.playA < 0.0)
        {
            v.playA = v.playB = startFrame;
            v.lastOffset = (double) mod.position * regionLen;
            v.noteSemis = (uni (rng) * 2.0f - 1.0f) * p.pitchRandom;
            v.finished = false;
            v.fadeLeft = 0;
        }

        const float semis = p.originalPitch ? 0.0f
                          : p.pitch + p.fine * 0.01f + mod.pitch + v.noteSemis
                          + (p.keyTrack ? (float) (v.note - 60) : 0.0f);
        const double base = std::pow (2.0, semis / 12.0) * sample->sampleRate / hostRate;
        const bool two = p.detune > 0.01f && ! p.originalPitch;
        // Original Pitch: Position moves never bend the pitch either
        const ScrubMode scrub = p.originalPitch ? ScrubMode::KeepPitch : p.scrub;
        const double rA = base * (two ? std::pow (2.0, p.detune / 2400.0) : 1.0);
        const double rB = base * std::pow (2.0, -p.detune / 2400.0);
        const int cut = sincBest().cutoffIndexFor (std::max (rA, rB));

        auto read = [&rd, &p, cut] (double pos, float& l, float& r)
        {
            switch (p.quality)
            {
                case Quality::Normal: rd.linear (pos, l, r); break;
                case Quality::High:   rd.lagrange6 (pos, l, r); break;
                case Quality::Best:   rd.sinc (sincBest(), cut, pos, l, r); break;
            }
        };

        // pan (rhythm Pan lane) slew-limited per sample; detune layers spread by Pan Spread
        const float declickSamples = std::max (1.0f, p.declickMs * 0.001f * (float) hostRate);
        if (! v.panInit) { v.panSm = mod.pan; v.panInit = true; }
        const float panStep = 2.0f / declickSamples;
        float aL = 1, aR = 1, bL = 1, bR = 1;
        auto updatePan = [&]
        {
            auto gains = [] (float pan, float& gl, float& gr)
            {
                const float a = (juce::jlimit (-1.0f, 1.0f, pan) + 1.0f) * juce::MathConstants<float>::pi * 0.25f;
                gl = std::cos (a) * juce::MathConstants<float>::sqrt2;
                gr = std::sin (a) * juce::MathConstants<float>::sqrt2;
            };
            gains (v.panSm - (two ? p.panSpread * 0.5f : 0.0f), aL, aR);
            gains (v.panSm + p.panSpread * 0.5f, bL, bR);
        };
        updatePan();
        const float layerGain = two ? 0.7071f : 1.0f;

        auto wrapRegion = [lo, hi, regionLen] (double x) { while (x >= hi) x -= regionLen; while (x < lo) x += regionLen; return x; };
        auto beginFade = [&v] (double fromA, double fromB, int length, bool oldSilent)
        {
            v.fadeA = fromA; v.fadeB = fromB;
            v.fadeLen = std::max (1, length); v.fadeLeft = v.fadeLen;
            v.fadeOldSilent = oldSilent;
        };

        // Position lane (Position switch)
        const double target = (double) mod.position * regionLen;
        const double delta = target - v.lastOffset;
        const double glideFrom = v.lastOffset;
        bool glide = false;
        v.sinceJump += numSamples;
        if (std::abs (delta) > 0.5)
        {
            const double bigJump = sample->sampleRate * 0.03 + std::abs (rA) * numSamples * 2.0;
            if (scrub == ScrubMode::Tape && std::abs (delta) < bigJump)
            {
                glide = true;
                v.lastOffset = target;
            }
            else if (scrub != ScrubMode::KeepPitch || v.sinceJump >= (int) (hostRate * 0.03) || std::abs (delta) >= bigJump)
            {
                beginFade (v.playA + v.lastOffset, v.playB + v.lastOffset, jumpFade, v.finished);
                v.lastOffset = target;
                v.sinceJump = 0;
            }
        }
        const double held = v.lastOffset;
        double offset = held;

        // loop crossfade: the next pass fades in from the loop start while the current one plays out to the end
        const double loopFrames = juce::jlimit (std::abs (rA) * 16.0, regionLen * 0.45,
                                                p.loopXfadeMs * 0.001 * hostRate * std::abs (rA));
        const int loopFadeSamples = std::max (16, (int) std::round (loopFrames / std::abs (rA)));
        const double endFadeFrames = std::max (1.0, 0.002 * hostRate * std::abs (rA));   // one-shot: 2 ms fade at the end

        size_t ti = 0;
        for (int i = 0; i < numSamples; ++i)
        {
            if (glide) offset = glideFrom + (held - glideFrom) * (double) (i + 1) / (double) numSamples;

            // Trigger lane: restart the sample on each hit (crossfaded, or faded in after a finished one-shot)
            if (mod.triggerMode && triggers != nullptr)
                while (ti < triggers->size() && trigOffset ((*triggers)[ti]) <= i)
                {
                    if (trigOffset ((*triggers)[ti]) == i)
                    {
                        beginFade (v.playA + offset, v.playB + offset, jumpFade, v.finished);
                        v.playA = v.playB = startFrame;
                        v.finished = false;
                        ++grainsStarted;
                    }
                    ++ti;
                }

            if (std::abs (v.panSm - mod.pan) > 1.0e-6f)
            {
                v.panSm += juce::jlimit (-panStep, panStep, mod.pan - v.panSm);
                updatePan();
            }

            const float env = v.env.getNextSample() * v.velocity * ghostGain (v);
            float l = 0.0f, r = 0.0f;
            if (! v.finished)
            {
                float endGain = 1.0f;
                if (! p.loop)
                    endGain = (float) juce::jlimit (0.0, 1.0, (reversed ? v.playA - lo : hi - v.playA) / endFadeFrames);
                float sl, sr;
                read (wrapRegion (v.playA + offset), sl, sr);
                l += sl * aL * layerGain * endGain; r += sr * aR * layerGain * endGain;
                if (two)
                {
                    read (wrapRegion (v.playB + offset), sl, sr);
                    l += sl * bL * layerGain * endGain; r += sr * bR * layerGain * endGain;
                }
            }
            if (v.fadeLeft > 0)
            {
                // equal-power crossfade: old read point out, new one in
                const float w = (float) v.fadeLeft / (float) v.fadeLen;
                const float gOld = v.fadeOldSilent ? 0.0f : std::sin (juce::MathConstants<float>::halfPi * w);
                const float gNew = std::cos (juce::MathConstants<float>::halfPi * w);
                float fl = 0, fr = 0;
                if (gOld > 0.0f)
                {
                    float sl, sr;
                    read (v.fadeA, sl, sr);
                    fl = sl * aL * layerGain; fr = sr * aR * layerGain;
                    if (two) { read (v.fadeB, sl, sr); fl += sl * bL * layerGain; fr += sr * bR * layerGain; }
                }
                l = l * gNew + fl * gOld;
                r = r * gNew + fr * gOld;
                v.fadeA += rA * dir; v.fadeB += rB * dir;
                --v.fadeLeft;
            }
            scratch.addSample (0, i, l * env);
            scratch.addSample (1, i, r * env);

            if (v.finished) continue;
            v.playA += rA * dir;
            v.playB += rB * dir;

            if (p.loop)
            {
                const bool atLoop = reversed ? v.playA <= lo + loopFrames : v.playA >= hi - loopFrames;
                if (atLoop)
                {
                    const double over = reversed ? (lo + loopFrames) - v.playA : v.playA - (hi - loopFrames);
                    beginFade (v.playA + offset, v.playB + offset, loopFadeSamples, false);
                    const double jumpTo = reversed ? hi - over : lo + over;
                    const double d = jumpTo - v.playA;
                    v.playA += d;
                    v.playB += d;
                }
            }
            else if (reversed ? v.playA <= lo : v.playA >= hi)
                v.finished = true;   // already faded to silence by endGain
        }
        v.displayPos = wrapRegion (v.playA + offset);
    }

    //==============================================================================
    // Live input (FX), Sampler mode: the track's audio passes through, shaped by the lanes.
    //  Position = delay (0 = no delay); the Position lane jumps back in time; Pitch shifts like a
    //  delay-line pitch shifter (crossfaded jumps keep the read point behind the input); Trigger
    //  Repeats stutter: each repeat replays the audio from the start of its cell; Hold loops the frozen buffer.
    void GrainEngine::renderLiveSamplerVoice (Voice& v, const GrainParams& p, const Modulation& mod,
                                              const std::vector<int>* triggers, int numSamples, double lo, double hi)
    {
        const int ringLen = sample->length();
        const StereoReader rd { sample->audio.getReadPointer (0), sample->audio.getReadPointer (1), ringLen };
        const double window = hi - lo;
        const double delay = juce::jlimit (0.0, 1.0, (double) p.position) * window;
        const double maxHistory = ringLen - numSamples - hostRate * 0.1;

        const float semis = p.originalPitch ? 0.0f : p.pitch + p.fine * 0.01f + mod.pitch;
        const double base = std::pow (2.0, semis / 12.0);
        const bool two = p.detune > 0.01f && ! p.originalPitch;
        const double rA = base * (two ? std::pow (2.0, p.detune / 2400.0) : 1.0);
        const double rB = base * std::pow (2.0, -p.detune / 2400.0);
        const bool reversed = p.reverse >= 0.5f;
        const double dir = reversed ? -1.0 : 1.0;
        const int cut = sincBest().cutoffIndexFor (std::max (rA, rB));
        auto read = [&rd, &p, cut] (double pos, float& l, float& r)
        {
            switch (p.quality)
            {
                case Quality::Normal: rd.linear (pos, l, r); break;
                case Quality::High:   rd.lagrange6 (pos, l, r); break;
                case Quality::Best:   rd.sinc (sincBest(), cut, pos, l, r); break;
            }
        };

        const double startHead = p.liveHead;
        if (v.playA < 0.0)
        {
            v.playA = v.playB = startHead - delay;
            v.repeatStart = v.playA;
            v.inRepeat = false;
            v.fadeLeft = 0;
            v.lastOffset = (double) mod.position * window;
        }

        // pan (slew-limited) and layer gains
        const float declickSamples = std::max (1.0f, p.declickMs * 0.001f * (float) hostRate);
        if (! v.panInit) { v.panSm = mod.pan; v.panInit = true; }
        const float panStep = 2.0f / declickSamples;
        float aL = 1, aR = 1, bL = 1, bR = 1;
        auto updatePan = [&]
        {
            auto gains = [] (float pan, float& gl, float& gr)
            {
                const float a = (juce::jlimit (-1.0f, 1.0f, pan) + 1.0f) * juce::MathConstants<float>::pi * 0.25f;
                gl = std::cos (a) * juce::MathConstants<float>::sqrt2;
                gr = std::sin (a) * juce::MathConstants<float>::sqrt2;
            };
            gains (v.panSm - (two ? p.panSpread * 0.5f : 0.0f), aL, aR);
            gains (v.panSm + p.panSpread * 0.5f, bL, bR);
        };
        updatePan();
        const float layerGain = two ? 0.7071f : 1.0f;

        auto beginFade = [&v] (double fromA, double fromB, int length)
        {
            v.fadeA = fromA; v.fadeB = fromB;
            v.fadeLen = std::max (1, length); v.fadeLeft = v.fadeLen;
            v.fadeOldSilent = false;
        };
        const int jumpFade = std::max (16, (int) (hostRate * 0.005));
        const double shiftWindow = hostRate * 0.08 * std::max (1.0, std::max (std::abs (rA), std::abs (rB)));
        const int shiftFade = std::max (16, (int) (hostRate * 0.02));
        const double holdLoop = std::max (delay, hostRate * 0.25);

        // Position lane: an extra delay (values below the centre go further back in time)
        const double offTarget = (double) mod.position * window;
        if (std::abs (offTarget - v.lastOffset) > 0.5)
        {
            const double now0 = startHead;
            beginFade (std::min (v.playA + v.lastOffset, now0), std::min (v.playB + v.lastOffset, now0), jumpFade);
            v.lastOffset = offTarget;
        }
        const double offset = v.lastOffset;

        size_t ti = 0;
        for (int i = 0; i < numSamples; ++i)
        {
            const double now = p.liveHold ? startHead : startHead + i;   // newest readable frame

            if (mod.triggerMode && triggers != nullptr)
                while (ti < triggers->size() && trigOffset ((*triggers)[ti]) <= i)
                {
                    const int t = (*triggers)[ti];
                    if (trigOffset (t) == i)
                    {
                        if (t >= 0)                                                          // a new cell begins here
                        {
                            if (v.inRepeat)                                                  // back to the live input
                            {
                                beginFade (std::min (v.playA + offset, now), std::min (v.playB + offset, now), jumpFade);
                                v.playA = v.playB = now - delay;
                            }
                            v.repeatStart = v.playA;
                            v.inRepeat = false;
                        }
                        else
                        {
                            beginFade (std::min (v.playA + offset, now), std::min (v.playB + offset, now), jumpFade);
                            v.playA = v.playB = v.repeatStart;                                 // replay the cell's start
                            v.inRepeat = true;
                        }
                        ++grainsStarted;
                    }
                    ++ti;
                }

            if (std::abs (v.panSm - mod.pan) > 1.0e-6f)
            {
                v.panSm += juce::jlimit (-panStep, panStep, mod.pan - v.panSm);
                updatePan();
            }

            const float env = v.env.getNextSample() * v.velocity * ghostGain (v);
            float l = 0.0f, r = 0.0f, sl, sr;
            read (std::min (v.playA + offset, now), sl, sr);
            l += sl * aL * layerGain; r += sr * aR * layerGain;
            if (two)
            {
                read (std::min (v.playB + offset, now), sl, sr);
                l += sl * bL * layerGain; r += sr * bR * layerGain;
            }
            if (v.fadeLeft > 0)
            {
                const float w = (float) v.fadeLeft / (float) v.fadeLen;
                const float gOld = std::sin (juce::MathConstants<float>::halfPi * w);
                const float gNew = std::cos (juce::MathConstants<float>::halfPi * w);
                float fl, fr;
                read (std::min (v.fadeA, now), sl, sr);
                fl = sl * aL * layerGain; fr = sr * aR * layerGain;
                if (two) { read (std::min (v.fadeB, now), sl, sr); fl += sl * bL * layerGain; fr += sr * bR * layerGain; }
                l = l * gNew + fl * gOld;
                r = r * gNew + fr * gOld;
                v.fadeA += rA * dir; v.fadeB += rB * dir;
                --v.fadeLeft;
            }
            scratch.addSample (0, i, l * env);
            scratch.addSample (1, i, r * env);

            v.playA += rA * dir;
            v.playB += rB * dir;

            // keep the read point inside the available history (crossfaded jumps, like a delay-line pitch shifter)
            const double next = p.liveHold ? startHead : now + 1.0;
            const double ahead = v.playA - next;                       // > 0: would read input that hasn't arrived
            const double behind = (next - v.playA) - delay;            // how far it has fallen behind the target delay
            const double jumpBack = p.liveHold ? holdLoop : shiftWindow;
            if (ahead > 0.0)
            {
                beginFade (v.playA + offset, v.playB + offset, shiftFade);
                v.playA -= jumpBack;
                v.playB = v.playA;
            }
            else if ((! v.inRepeat && ! p.liveHold && behind > shiftWindow) || (next - v.playA) > maxHistory
                     || (p.liveHold && (next - v.playA) > holdLoop + shiftWindow))
            {
                beginFade (v.playA + offset, v.playB + offset, shiftFade);
                v.playA += p.liveHold ? holdLoop : shiftWindow;
                v.playB = v.playA;
            }
        }
        v.displayPos = std::min (v.playA + offset, p.liveHold ? startHead : startHead + numSamples);
    }

    void GrainEngine::render (juce::AudioBuffer<float>& out, int start, int numSamples, const GrainParams& p,
                              const Modulation& mod, const std::vector<int>* triggers)
    {
        if (sample == nullptr || sample->length() < 16)
            return;

        if (scratch.getNumSamples() < numSamples)
            scratch.setSize (2, numSamples, false, false, true);
        scratch.clear (0, numSamples);

        const auto& data = sample->audio;
        const int sampleLen = sample->length();
        const float* srcL = data.getReadPointer (0);
        const float* srcR = data.getReadPointer (1);
        const StereoReader reader { srcL, srcR, sampleLen };

        // Live input: the region is the last `liveWindow` frames before the newest input frame
        const double lo = p.live ? p.liveHead - p.liveWindow
                                 : juce::jlimit (0.0, 1.0, (double) std::min (p.regionStart, p.regionEnd)) * (sampleLen - 1);
        const double hi = p.live ? p.liveHead
                                 : std::max (lo + 16.0, juce::jlimit (0.0, 1.0, (double) std::max (p.regionStart, p.regionEnd)) * (sampleLen - 1));
        const double regionLen = hi - lo;

        const double density = std::max (0.2, (double) p.density * mod.density);
        const double interval = hostRate / density;
        // Overlapping grains add up: keep the level roughly constant.
        const float overlap = (float) std::max (1.0, density * p.sizeMs * 0.001);
        const float grainGain = 1.0f / std::sqrt (overlap);

        const double fileStep = sample->sampleRate / hostRate; // scan moves in file frames per output sample
        // Live: Position = how far back in time (0 = now)
        const double posFrames = p.live ? hi - juce::jlimit (0.0, 1.0, (double) p.position) * regionLen
                                        : lo + juce::jlimit (0.0, 1.0, (double) p.position) * regionLen;

        juce::ADSR::Parameters envParams { std::max (0.001f, p.attack), std::max (0.001f, p.decay), p.sustain, std::max (0.005f, p.release) };

        size_t triggerIndex = 0;
        int newestVoiceOrder = -1;
        float newestPlayhead = -1.0f;

        for (auto& v : voices)
        {
            if (! v.active)
                continue;

            v.env.setParameters (envParams);
            if (v.scanPos < 0.0)
                v.scanPos = posFrames;

            triggerIndex = 0;
            if (p.mode == EngineMode::Sampler && p.live)
            {
                renderLiveSamplerVoice (v, p, mod, triggers, numSamples, lo, hi);
            }
            else if (p.mode == EngineMode::Sampler)
            {
                renderSamplerVoice (v, p, mod, triggers, numSamples, lo, hi);
            }
            else
            for (int i = 0; i < numSamples; ++i)
            {
                // --- scanning playhead
                liveNow = p.liveHold ? p.liveHead : p.liveHead + i;
                switch (p.scanMode)
                {
                    case ScanMode::Freeze:   v.scanPos = posFrames + (p.live && ! p.liveHold ? (double) i : 0.0); break;
                    case ScanMode::Forward:  v.scanPos += fileStep * p.scanSpeed; break;
                    case ScanMode::Backward: v.scanPos -= fileStep * p.scanSpeed; break;
                    case ScanMode::PingPong: v.scanPos += fileStep * p.scanSpeed * v.scanDir; break;
                }
                if (p.scanMode == ScanMode::PingPong)
                {
                    if (v.scanPos >= hi) { v.scanPos = hi - (v.scanPos - hi); v.scanDir = -1.0; }
                    if (v.scanPos < lo)  { v.scanPos = lo + (lo - v.scanPos); v.scanDir = 1.0; }
                }
                else
                {
                    while (v.scanPos >= hi) v.scanPos -= regionLen;
                    while (v.scanPos < lo)  v.scanPos += regionLen;
                }

                // --- spawn grains (free-running, or on rhythm trigger hits)
                if (mod.triggerMode)
                {
                    while (triggers != nullptr && triggerIndex < triggers->size() && trigOffset ((*triggers)[triggerIndex]) <= i)
                    {
                        if (trigOffset ((*triggers)[triggerIndex]) == i)
                            startGrain (v, p, mod, lo, hi);
                        ++triggerIndex;
                    }
                }
                else
                {
                    v.untilNextGrain -= 1.0;
                    if (v.untilNextGrain <= 0.0)
                    {
                        startGrain (v, p, mod, lo, hi);
                        // a little timing jitter keeps dense clouds from sounding buzzy
                        v.untilNextGrain += interval * (0.85 + 0.3 * uni (rng));
                    }
                }

                // --- play grains
                v.age += 1.0;
                const float env = v.env.getNextSample() * v.velocity * ghostGain (v);
                float l = 0.0f, r = 0.0f;
                for (auto& g : v.grains)
                {
                    if (! g.active) continue;

                    const float w = windowAt ((float) g.age / (float) g.length, p.window) * grainGain;
                    // read at the chosen quality, wrapping around the whole sample
                    float sl, sr;
                    switch (p.quality)
                    {
                        case Quality::Normal: reader.linear (g.pos, sl, sr); break;
                        case Quality::High:   reader.lagrange6 (g.pos, sl, sr); break;
                        case Quality::Best:   reader.sinc (sincGrain(), g.cut, g.pos, sl, sr); break;
                    }
                    l += sl * w * g.gainL;
                    r += sr * w * g.gainR;

                    g.pos += g.inc;
                    if (++g.age >= g.length)
                        g.active = false;
                }

                scratch.addSample (0, i, l * env);
                scratch.addSample (1, i, r * env);
            }

            if (! v.env.isActive() || (v.ghostLen > 0 && v.ghostLeft <= 0))
            {
                v.active = false;
                v.ghostLen = v.ghostLeft = 0;
                for (auto& g : v.grains) g.active = false;
            }
            else if (v.ghostLen == 0 && (int) v.order > newestVoiceOrder)
            {
                newestVoiceOrder = (int) v.order;
                double ph = p.mode == EngineMode::Sampler ? v.displayPos : v.scanPos + (double) mod.position * regionLen;
                if (p.live)
                    newestPlayhead = (float) juce::jlimit (0.0, 1.0, (ph - lo) / regionLen);
                else
                {
                    while (ph >= hi) ph -= regionLen;
                    while (ph < lo)  ph += regionLen;
                    newestPlayhead = (float) (ph / sampleLen);
                }
            }
        }

        // --- stereo width (mid/side)
        if (std::abs (p.width - 1.0f) > 0.001f)
        {
            auto* L = scratch.getWritePointer (0);
            auto* R = scratch.getWritePointer (1);
            for (int i = 0; i < numSamples; ++i)
            {
                const float m = 0.5f * (L[i] + R[i]), s = 0.5f * (L[i] - R[i]) * p.width;
                L[i] = m + s; R[i] = m - s;
            }
        }

        const float declickSamples = std::max (1.0f, p.declickMs * 0.001f * (float) hostRate);

        // --- filter (cutoff smoothed sample by sample so stepped Filter lanes don't zipper)
        if (p.filter != FilterType::Off)
        {
            if (p.filter != lastFilter)
            {
                filter.setType (p.filter == FilterType::LowPass  ? juce::dsp::StateVariableTPTFilterType::lowpass
                              : p.filter == FilterType::HighPass ? juce::dsp::StateVariableTPTFilterType::highpass
                                                                 : juce::dsp::StateVariableTPTFilterType::bandpass);
                filter.reset();
            }
            filter.setResonance (juce::jmap (p.resonance, 0.0f, 1.0f, 0.5f, 8.0f));
            const float target = std::log2 (juce::jlimit (20.0f, (float) (hostRate * 0.45), p.cutoff * std::pow (2.0f, mod.cutoff)));
            if (cutoffLogSm < -50.0f || p.filter != lastFilter) cutoffLogSm = target;
            // a resonant filter needs a little longer than volume to sweep without zipper noise
            const float coef = std::exp (-1.0f / (2.5f * declickSamples));
            auto* L = scratch.getWritePointer (0);
            auto* R = scratch.getWritePointer (1);
            for (int i = 0; i < numSamples; ++i)
            {
                cutoffLogSm = target + (cutoffLogSm - target) * coef;
                if (std::abs (cutoffLogSm - lastCutoffSet) > 0.002f)
                {
                    lastCutoffSet = cutoffLogSm;
                    filter.setCutoffFrequency (std::exp2 (cutoffLogSm));
                }
                L[i] = filter.processSample (0, L[i]);
                R[i] = filter.processSample (1, R[i]);
            }
            filter.snapToZero();
        }
        lastFilter = p.filter;

        // --- output: Volume knob ramps per block; the Volume lane is slew-limited per sample
        //     so even the hardest gate takes at least the De-click time (no clicks)
        const float knobGain = juce::Decibels::decibelsToGain (p.volumeDb);
        const float startGain = lastGain < 0.0f ? knobGain : lastGain;
        lastGain = knobGain;
        const float volTarget = juce::jlimit (0.0f, 1.0f, mod.volume);
        if (volSm < 0.0f) volSm = volTarget;
        const float maxStep = 1.0f / declickSamples;
        const auto* L = scratch.getReadPointer (0);
        const auto* R = scratch.getReadPointer (1);
        for (int i = 0; i < numSamples; ++i)
        {
            volSm += juce::jlimit (-maxStep, maxStep, volTarget - volSm);
            const float g = (startGain + (knobGain - startGain) * (float) (i + 1) / (float) numSamples) * volSm;
            if (out.getNumChannels() >= 2)
            {
                out.addSample (0, start + i, L[i] * g);
                out.addSample (1, start + i, R[i] * g);
            }
            else if (out.getNumChannels() == 1)
                out.addSample (0, start + i, 0.5f * (L[i] + R[i]) * g);
        }

        // --- display snapshot
        int n = 0;
        for (auto& v : voices)
        {
            if (! v.active) continue;
            for (auto& g : v.grains)
            {
                if (! g.active || n >= kDots) continue;
                double norm;
                if (p.live) norm = juce::jlimit (0.0, 1.0, (g.pos - lo) / regionLen);   // oldest left .. now right
                else
                {
                    double rp = g.pos;
                    while (rp < 0.0) rp += sampleLen;
                    while (rp >= sampleLen) rp -= sampleLen;
                    norm = rp / sampleLen;
                }
                dots[(size_t) n * 3 + 0].store ((float) norm, std::memory_order_relaxed);
                dots[(size_t) n * 3 + 1].store ((float) g.age / (float) g.length, std::memory_order_relaxed);
                dots[(size_t) n * 3 + 2].store ((g.gainR - g.gainL) / juce::MathConstants<float>::sqrt2, std::memory_order_relaxed);
                ++n;
            }
        }
        dotCount.store (n, std::memory_order_release);
        playhead.store (newestPlayhead);
    }

    int GrainEngine::getGrainDots (GrainDot* dest, int maxDots) const
    {
        const int n = std::min (maxDots, dotCount.load (std::memory_order_acquire));
        for (int i = 0; i < n; ++i)
            dest[i] = { dots[(size_t) i * 3].load (std::memory_order_relaxed),
                        dots[(size_t) i * 3 + 1].load (std::memory_order_relaxed),
                        dots[(size_t) i * 3 + 2].load (std::memory_order_relaxed) };
        return n;
    }
}
