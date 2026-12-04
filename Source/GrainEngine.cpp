#include "GrainEngine.h"

namespace gs
{
    juce::StringArray scanModeNames() { return { "Freeze", "Forward", "Backward", "Ping-Pong" }; }
    juce::StringArray windowNames()   { return { "Smooth", "Tukey", "Triangle", "Hard" }; }
    juce::StringArray filterNames()   { return { "Off", "Low-pass", "High-pass", "Band-pass" }; }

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

    void GrainEngine::noteOn (int note, float velocity)
    {
        // Reuse a voice playing this note, else a free one, else the oldest.
        Voice* target = nullptr;
        for (auto& v : voices) if (v.active && v.note == note) { target = &v; break; }
        if (target == nullptr) for (auto& v : voices) if (! v.active) { target = &v; break; }
        if (target == nullptr)
        {
            target = &voices[0];
            for (auto& v : voices) if (v.order < target->order) target = &v;
        }

        auto& v = *target;
        v.active = true;
        v.note = note;
        v.velocity = juce::jlimit (0.05f, 1.0f, velocity);
        v.order = ++noteCounter;
        v.scanPos = -1.0;        // set from Position on the first render
        v.scanDir = 1.0;
        v.age = 0.0;
        v.untilNextGrain = 0.0;  // first grain right away
        v.env.reset();
        v.env.noteOn();
    }

    void GrainEngine::noteOff (int note)
    {
        for (auto& v : voices)
            if (v.active && v.note == note)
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

        const float semis = p.pitch + p.fine * 0.01f + mod.pitch
                          + (p.keyTrack ? (float) (v.note - 60) : 0.0f)
                          + (uni (rng) * 2.0f - 1.0f) * p.pitchRandom
                          + (v.detuneFlip ? 0.5f : -0.5f) * p.detune * 0.01f;
        v.detuneFlip = ! v.detuneFlip;
        const double ratio = std::pow (2.0, semis / 12.0) * (sample->sampleRate / hostRate);

        const bool reversed = uni (rng) < p.reverse;
        const int length = std::max (16, (int) (p.sizeMs * 0.001 * hostRate));

        if (p.detune > 0.01f)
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

        g->active = true;
        g->length = length;
        g->age = 0;
        g->inc = reversed ? -ratio : ratio;
        g->pos = centre - g->inc * length * 0.5; // the grain is centred on the read point

        const float pan = juce::jlimit (-1.0f, 1.0f, (uni (rng) * 2.0f - 1.0f) * p.panSpread + mod.pan);
        const float angle = (pan + 1.0f) * juce::MathConstants<float>::pi * 0.25f;
        g->gainL = std::cos (angle) * juce::MathConstants<float>::sqrt2;
        g->gainR = std::sin (angle) * juce::MathConstants<float>::sqrt2;
        ++grainsStarted;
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

        const double lo = juce::jlimit (0.0, 1.0, (double) std::min (p.regionStart, p.regionEnd)) * (sampleLen - 1);
        const double hi = std::max (lo + 16.0, juce::jlimit (0.0, 1.0, (double) std::max (p.regionStart, p.regionEnd)) * (sampleLen - 1));
        const double regionLen = hi - lo;

        const double density = std::max (0.2, (double) p.density * mod.density);
        const double interval = hostRate / density;
        // Overlapping grains add up: keep the level roughly constant.
        const float overlap = (float) std::max (1.0, density * p.sizeMs * 0.001);
        const float grainGain = 1.0f / std::sqrt (overlap);

        const double fileStep = sample->sampleRate / hostRate; // scan moves in file frames per output sample
        const double posFrames = lo + juce::jlimit (0.0, 1.0, (double) p.position) * regionLen;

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
            for (int i = 0; i < numSamples; ++i)
            {
                // --- scanning playhead
                switch (p.scanMode)
                {
                    case ScanMode::Freeze:   v.scanPos = posFrames; break;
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
                    while (triggers != nullptr && triggerIndex < triggers->size() && (*triggers)[triggerIndex] <= i)
                    {
                        if ((*triggers)[triggerIndex] == i)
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
                const float env = v.env.getNextSample() * v.velocity;
                float l = 0.0f, r = 0.0f;
                for (auto& g : v.grains)
                {
                    if (! g.active) continue;

                    const float w = windowAt ((float) g.age / (float) g.length, p.window) * grainGain;
                    // read with linear interpolation, wrapping around the whole sample
                    double rp = g.pos;
                    while (rp < 0.0) rp += sampleLen;
                    while (rp >= sampleLen) rp -= sampleLen;
                    const int i0 = (int) rp;
                    const int i1 = i0 + 1 < sampleLen ? i0 + 1 : 0;
                    const float f = (float) (rp - i0);
                    const float sl = srcL[i0] + f * (srcL[i1] - srcL[i0]);
                    const float sr = srcR[i0] + f * (srcR[i1] - srcR[i0]);
                    l += sl * w * g.gainL;
                    r += sr * w * g.gainR;

                    g.pos += g.inc;
                    if (++g.age >= g.length)
                        g.active = false;
                }

                scratch.addSample (0, i, l * env);
                scratch.addSample (1, i, r * env);
            }

            if (! v.env.isActive())
            {
                v.active = false;
                for (auto& g : v.grains) g.active = false;
            }
            else if ((int) v.order > newestVoiceOrder)
            {
                newestVoiceOrder = (int) v.order;
                double ph = v.scanPos + (double) mod.position * regionLen;
                while (ph >= hi) ph -= regionLen;
                while (ph < lo)  ph += regionLen;
                newestPlayhead = (float) (ph / sampleLen);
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

        // --- filter
        if (p.filter != FilterType::Off)
        {
            if (p.filter != lastFilter)
            {
                filter.setType (p.filter == FilterType::LowPass  ? juce::dsp::StateVariableTPTFilterType::lowpass
                              : p.filter == FilterType::HighPass ? juce::dsp::StateVariableTPTFilterType::highpass
                                                                 : juce::dsp::StateVariableTPTFilterType::bandpass);
                filter.reset();
            }
            const float cutoff = juce::jlimit (20.0f, (float) (hostRate * 0.45), p.cutoff * std::pow (2.0f, mod.cutoff));
            filter.setCutoffFrequency (cutoff);
            filter.setResonance (juce::jmap (p.resonance, 0.0f, 1.0f, 0.5f, 8.0f));

            juce::dsp::AudioBlock<float> block (scratch.getArrayOfWritePointers(), 2, (size_t) numSamples);
            juce::dsp::ProcessContextReplacing<float> ctx (block);
            filter.process (ctx);
        }
        lastFilter = p.filter;

        // --- output
        const float gain = juce::Decibels::decibelsToGain (p.volumeDb) * juce::jlimit (0.0f, 1.0f, mod.volume);
        // ramp from the previous block's gain so rhythmic volume changes don't click
        const float startGain = lastGain < 0.0f ? gain : lastGain;
        lastGain = gain;
        for (int ch = 0; ch < std::min (2, out.getNumChannels()); ++ch)
            out.addFromWithRamp (ch, start, scratch.getReadPointer (ch), numSamples, startGain, gain);
        if (out.getNumChannels() == 1)
            out.addFromWithRamp (0, start, scratch.getReadPointer (1), numSamples, startGain, gain);

        // --- display snapshot
        int n = 0;
        for (auto& v : voices)
        {
            if (! v.active) continue;
            for (auto& g : v.grains)
            {
                if (! g.active || n >= kDots) continue;
                double rp = g.pos;
                while (rp < 0.0) rp += sampleLen;
                while (rp >= sampleLen) rp -= sampleLen;
                dots[(size_t) n * 3 + 0].store ((float) (rp / sampleLen), std::memory_order_relaxed);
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
