#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <vector>

namespace gs
{
    /** Playback interpolation quality (like a sampler's interpolation setting). */
    enum class Quality { Normal = 0, High, Best };
    juce::StringArray qualityNames();

    /**
        A bank of Kaiser-windowed sinc kernels, tabulated at `phases` fractional positions and at
        several cutoffs (quarter-octave steps down from `baseCutoff`), so pitching up can use a
        lower cutoff and stay alias-free.
    */
    class SincBank
    {
    public:
        SincBank (int taps, int phases, int numCutoffs, float baseCutoff, float beta);

        int taps() const noexcept { return numTaps; }
        int half() const noexcept { return numTaps / 2; }
        /** Cutoff table for a playback ratio (source frames per output sample). */
        int cutoffIndexFor (double ratio) const noexcept;

        /** Interpolated kernel for fractional position `frac` (0..1) into `dest` (taps values).
            dest[k] multiplies source frame (i0 - half() + 1 + k). */
        void kernel (int cutoffIdx, double frac, float* dest) const noexcept;

    private:
        int numTaps, numPhases, numCutoffs;
        std::vector<float> table; // [cutoff][phase 0..phases][tap]
    };

    const SincBank& sincBest();    // 32 taps: Sampler mode, Best
    const SincBank& sincGrain();   // 12 taps: Granular mode, Best (many grains at once)

    /** Read one stereo frame at fractional `pos` (wrapped into 0..len). */
    struct StereoReader
    {
        const float* L;
        const float* R;
        int len;

        inline int wrap (long long i) const noexcept
        {
            i %= (long long) len;
            return (int) (i < 0 ? i + len : i);
        }

        inline void linear (double pos, float& l, float& r) const noexcept
        {
            const double fl = std::floor (pos);
            const int i0 = wrap ((long long) fl), i1 = wrap ((long long) fl + 1);
            const float f = (float) (pos - fl);
            l = L[i0] + f * (L[i1] - L[i0]);
            r = R[i0] + f * (R[i1] - R[i0]);
        }

        /** 6-point, 5th-order Lagrange: a big step up from linear at modest cost. */
        inline void lagrange6 (double pos, float& l, float& r) const noexcept
        {
            const double fl = std::floor (pos);
            const long long i = (long long) fl;
            const float x = (float) (pos - fl);
            if (x == 0.0f) { const int j = wrap (i); l = L[j]; r = R[j]; return; }
            // weights for points at -2..3
            const float xm2 = x + 2.0f, xm1 = x + 1.0f, x0 = x, x1 = x - 1.0f, x2 = x - 2.0f, x3 = x - 3.0f;
            float w[6];
            w[0] = -(xm1 * x0 * x1 * x2 * x3) / 120.0f;
            w[1] =  (xm2 * x0 * x1 * x2 * x3) / 24.0f;
            w[2] = -(xm2 * xm1 * x1 * x2 * x3) / 12.0f;
            w[3] =  (xm2 * xm1 * x0 * x2 * x3) / 12.0f;
            w[4] = -(xm2 * xm1 * x0 * x1 * x3) / 24.0f;
            w[5] =  (xm2 * xm1 * x0 * x1 * x2) / 120.0f;
            float sl = 0, sr = 0;
            for (int k = 0; k < 6; ++k)
            {
                const int j = wrap (i - 2 + k);
                sl += w[k] * L[j];
                sr += w[k] * R[j];
            }
            l = sl; r = sr;
        }

        inline void sinc (const SincBank& bank, int cutoffIdx, double pos, float& l, float& r) const noexcept
        {
            const double fl = std::floor (pos);
            const long long i = (long long) fl;
            const double frac = pos - fl;
            if (frac == 0.0 && cutoffIdx == 0) { const int j = wrap (i); l = L[j]; r = R[j]; return; }
            float k[64];
            bank.kernel (cutoffIdx, frac, k);
            const int n = bank.taps();
            const long long first = i - bank.half() + 1;
            float sl = 0, sr = 0;
            if (first >= 0 && first + n <= len)
                for (int t = 0; t < n; ++t) { sl += k[t] * L[(int) first + t]; sr += k[t] * R[(int) first + t]; }
            else
                for (int t = 0; t < n; ++t) { const int j = wrap (first + t); sl += k[t] * L[j]; sr += k[t] * R[j]; }
            l = sl; r = sr;
        }
    };

    /** High-quality offline sample-rate conversion (128-tap windowed sinc). */
    juce::AudioBuffer<float> resampleBuffer (const juce::AudioBuffer<float>& in, double fromRate, double toRate);
}
