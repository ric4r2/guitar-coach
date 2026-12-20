#include "Chroma.h"
#include <algorithm>
#include <cmath>
#include <complex>

namespace chroma
{
    static void fft (std::vector<std::complex<double>>& a)
    {
        const size_t n = a.size();
        for (size_t i = 1, j = 0; i < n; ++i)
        {
            size_t bit = n >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) std::swap (a[i], a[j]);
        }
        for (size_t len = 2; len <= n; len <<= 1)
        {
            const double ang = -2.0 * 3.14159265358979323846 / (double) len;
            const std::complex<double> wl (std::cos (ang), std::sin (ang));
            for (size_t i = 0; i < n; i += len)
            {
                std::complex<double> w (1.0, 0.0);
                for (size_t k = 0; k < len / 2; ++k)
                {
                    const auto u = a[i + k], v = a[i + k + len / 2] * w;
                    a[i + k] = u + v;
                    a[i + k + len / 2] = u - v;
                    w *= wl;
                }
            }
        }
    }

    Profile compute (const float* x, int n, double sr)
    {
        Profile p {};
        if (n < 256 || (n & (n - 1)) != 0)
            return p;
        // zero-padded to 4x for finer peak positions
        const int m = n * 4;
        std::vector<std::complex<double>> a ((size_t) m);
        for (int i = 0; i < n; ++i)
        {
            const double w = 0.5 - 0.5 * std::cos (2.0 * 3.14159265358979323846 * i / (n - 1));
            a[(size_t) i] = x[i] * w;
        }
        fft (a);
        std::vector<double> mag ((size_t) m / 2);
        for (int k = 0; k < m / 2; ++k)
            mag[(size_t) k] = std::abs (a[(size_t) k]);

        const int lo = (int) std::ceil (70.0 * m / sr), hi = std::min (m / 2 - 2, (int) (1600.0 * m / sr));
        double biggest = 0.0;
        for (int k = lo; k <= hi; ++k)
            biggest = std::max (biggest, mag[(size_t) k]);
        if (biggest <= 1.0e-9)
            return p;
        struct Peak { double f, v; };
        std::vector<Peak> peaks;
        for (int k = std::max (lo, 1); k <= hi; ++k)
        {
            const double v = mag[(size_t) k];
            if (v < 0.04 * biggest || v < mag[(size_t) k - 1] || v < mag[(size_t) k + 1])
                continue;
            // parabolic interpolation of the peak
            const double l = mag[(size_t) k - 1], r = mag[(size_t) k + 1];
            const double d = 0.5 * (l - r) / (l - 2.0 * v + r + 1.0e-12);
            peaks.push_back ({ (k + d) * sr / m, v });
        }
        for (size_t i = 0; i < peaks.size(); ++i)
        {
            const double f = peaks[i].f, v = peaks[i].v;
            const double midi = 69.0 + 12.0 * std::log2 (f / 440.0);
            const double near = std::round (midi);
            if (std::abs (midi - near) > 0.35)
                continue;
            // the 3rd, 5th, 6th and 7th harmonics of a lower note land on other pitch classes (a 5th, a 3rd, a 7th
            // above): a peak that sits there over a stronger lower peak is that note's overtone, not a note
            double weight = f < 500.0 ? 1.0 : std::sqrt (500.0 / f);
            for (size_t j = 0; j < i; ++j)
            {
                const double ratio = f / peaks[j].f;
                for (int h : { 3, 5, 6, 7 })
                    if (std::abs (ratio - h) / h < 0.02 && v < peaks[j].v * 1.5)
                        weight *= 0.15;
            }
            p[(size_t) (((int) near % 12 + 12) % 12)] += (float) (v * weight);
        }
        float sum = 0.0f;
        for (auto v : p) sum += v;
        if (sum > 0.0f)
            for (auto& v : p) v /= sum;
        return p;
    }

    Match match (const Profile& p, const std::vector<int>& expected)
    {
        Match m;
        if (expected.empty())
            return m;
        bool in[12] = {};
        for (int pc : expected) in[((pc % 12) + 12) % 12] = true;
        int count = 0;
        float share = 0.0f, extraBest = 0.0f;
        for (int pc = 0; pc < 12; ++pc)
        {
            if (in[pc]) { share += p[(size_t) pc]; ++count; }
            else if (p[(size_t) pc] > extraBest) { extraBest = p[(size_t) pc]; m.extraPc = pc; }
        }
        m.inChord = share;
        const float avg = count > 0 ? share / (float) count : 0.0f;
        float weakest = 1.0e9f;
        for (int pc = 0; pc < 12; ++pc)
            if (in[pc] && p[(size_t) pc] < weakest) { weakest = p[(size_t) pc]; m.missingPc = pc; }
        m.weakest = avg > 0.0f ? weakest / avg : 0.0f;
        // most of the sound in the chord, every chord note clearly there, and nothing else as loud as a chord note
        m.ok = share >= 0.72f && m.weakest >= 0.22f && extraBest < 0.8f * avg;
        if (m.ok) { m.missingPc = -1; m.extraPc = -1; }
        return m;
    }
}
