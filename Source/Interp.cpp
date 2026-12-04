#include "Interp.h"

namespace gs
{
    juce::StringArray qualityNames() { return { "Normal", "High", "Best" }; }

    namespace
    {
        double besselI0 (double x)
        {
            double sum = 1.0, term = 1.0;
            const double q = x * x / 4.0;
            for (int k = 1; k < 64; ++k)
            {
                term *= q / ((double) k * k);
                sum += term;
                if (term < sum * 1.0e-17) break;
            }
            return sum;
        }

        double kaiser (double x, double halfWidth, double beta, double i0beta)
        {
            const double r = x / halfWidth;
            if (std::abs (r) >= 1.0) return 0.0;
            return besselI0 (beta * std::sqrt (1.0 - r * r)) / i0beta;
        }

        double sincFn (double x)
        {
            if (std::abs (x) < 1.0e-12) return 1.0;
            const double px = juce::MathConstants<double>::pi * x;
            return std::sin (px) / px;
        }
    }

    SincBank::SincBank (int taps, int phases, int cutoffs, float baseCutoff, float beta)
        : numTaps (taps), numPhases (phases), numCutoffs (cutoffs)
    {
        table.resize ((size_t) (numCutoffs * (numPhases + 1) * numTaps));
        const double halfWidth = numTaps / 2.0;
        const double i0b = besselI0 (beta);
        for (int c = 0; c < numCutoffs; ++c)
        {
            const double fc = baseCutoff * std::pow (2.0, -c / 4.0);
            for (int p = 0; p <= numPhases; ++p)
            {
                const double frac = (double) p / numPhases;
                float* row = &table[(size_t) ((c * (numPhases + 1) + p) * numTaps)];
                double sum = 0.0;
                for (int t = 0; t < numTaps; ++t)
                {
                    // tap t multiplies frame i0 - half + 1 + t, i.e. at distance d from the read point
                    const double d = (double) (t - numTaps / 2 + 1) - frac;
                    const double h = fc * sincFn (fc * d) * kaiser (d, halfWidth, beta, i0b);
                    row[t] = (float) h;
                    sum += h;
                }
                for (int t = 0; t < numTaps; ++t) row[t] = (float) (row[t] / sum); // unity gain at DC
            }
        }
    }

    int SincBank::cutoffIndexFor (double ratio) const noexcept
    {
        if (ratio <= 1.0) return 0;
        return juce::jlimit (0, numCutoffs - 1, (int) std::ceil (4.0 * std::log2 (ratio) - 1.0e-9));
    }

    void SincBank::kernel (int c, double frac, float* dest) const noexcept
    {
        const double pos = frac * numPhases;
        const int p0 = juce::jlimit (0, numPhases - 1, (int) pos);
        const float t = (float) (pos - p0);
        const float* a = &table[(size_t) ((c * (numPhases + 1) + p0) * numTaps)];
        const float* b = a + numTaps;
        for (int k = 0; k < numTaps; ++k) dest[k] = a[k] + t * (b[k] - a[k]);
    }

    const SincBank& sincBest()
    {
        static const SincBank bank (32, 1024, 13, 0.94f, 9.0f);   // up to +3 octaves alias-free
        return bank;
    }

    const SincBank& sincGrain()
    {
        static const SincBank bank (12, 512, 13, 0.9f, 6.5f);
        return bank;
    }

    juce::AudioBuffer<float> resampleBuffer (const juce::AudioBuffer<float>& in, double fromRate, double toRate)
    {
        if (fromRate <= 0 || toRate <= 0 || std::abs (fromRate - toRate) < 1.0e-6)
            return in;

        const double step = fromRate / toRate;              // source frames per output frame
        const double fc = 0.97 * std::min (1.0, toRate / fromRate);
        const int taps = (int) std::ceil (128.0 / std::min (1.0, toRate / fromRate) / 2.0) * 2;
        const SincBank bank (std::min (taps, 512), 2048, 1, (float) fc, 10.0f);

        const int inLen = in.getNumSamples();
        const int outLen = std::max (1, (int) std::floor ((inLen - 1) / step) + 1);
        juce::AudioBuffer<float> out (in.getNumChannels(), outLen);
        std::vector<float> k ((size_t) bank.taps());
        const int half = bank.half();

        for (int n = 0; n < outLen; ++n)
        {
            const double pos = n * step;
            const double fl = std::floor (pos);
            const int i = (int) fl;
            bank.kernel (0, pos - fl, k.data());
            const int first = i - half + 1;
            for (int ch = 0; ch < in.getNumChannels(); ++ch)
            {
                const float* src = in.getReadPointer (ch);
                double s = 0.0;
                for (int t = 0; t < bank.taps(); ++t)
                {
                    const int j = first + t;
                    if (j >= 0 && j < inLen) s += k[(size_t) t] * src[j];   // zeros outside the sample
                }
                out.setSample (ch, n, (float) s);
            }
        }
        return out;
    }
}
