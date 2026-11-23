// Rta.h - Analitzador d'espectre (RTA) per a la vista de canal del plugin.
// El fil d'àudio hi posa mostres (push) i la interfície en calcula l'espectre (compute) quan vol.
#pragma once
#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstdint>
#include <mutex>
#include <vector>

namespace m32 {

class Rta
{
public:
    static constexpr int kFft = 4096;
    static constexpr int kRing = 8192;   // potència de 2

    Rta()
    {
        window.resize (kFft);
        double sum = 0;
        for (int i = 0; i < kFft; ++i)
        {
            window[(size_t) i] = 0.5f - 0.5f * (float) std::cos (2.0 * 3.14159265358979323846 * i / (kFft - 1));
            sum += window[(size_t) i];
        }
        scale = (float) (2.0 / sum);     // un sinus a 0 dBFS es llegeix a 0 dB
        work.resize (kFft);
    }

    // Fil d'àudio (un sol escriptor)
    void push (const float* x, int n)
    {
        uint32_t w = writePos.load (std::memory_order_relaxed);
        for (int i = 0; i < n; ++i) ring[(size_t) ((w + (uint32_t) i) & (kRing - 1))] = x[i];
        writePos.store (w + (uint32_t) n, std::memory_order_release);
    }

    // Fil de la interfície: 'numBands' bandes logarítmiques de 20 Hz a 20 kHz, en dBFS
    void compute (std::vector<float>& outDb, int numBands, double fs)
    {
        std::lock_guard<std::mutex> lk (computeLock);   // la interfície i el servidor el poden demanar alhora
        const uint32_t end = writePos.load (std::memory_order_acquire);
        for (int i = 0; i < kFft; ++i)
            work[(size_t) i] = std::complex<float> (ring[(size_t) ((end - kFft + (uint32_t) i) & (kRing - 1))] * window[(size_t) i], 0.0f);
        fft (work);

        outDb.assign ((size_t) numBands, -120.0f);
        const double binHz = fs / kFft;
        for (int b = 0; b < numBands; ++b)
        {
            const double f0 = 20.0 * std::pow (1000.0, (double) b / numBands);
            const double f1 = 20.0 * std::pow (1000.0, (double) (b + 1) / numBands);
            int k0 = (int) std::floor (f0 / binHz), k1 = (int) std::ceil (f1 / binHz);
            k0 = std::max (1, k0); k1 = std::min (kFft / 2 - 1, std::max (k0, k1));
            float m = 0;
            for (int k = k0; k <= k1; ++k) m = std::max (m, std::abs (work[(size_t) k]));
            outDb[(size_t) b] = 20.0f * std::log10 (std::max (1e-7f, m * scale));
        }
    }

private:
    static void fft (std::vector<std::complex<float>>& a)
    {
        const size_t n = a.size();
        for (size_t i = 1, j = 0; i < n; ++i)          // reordenació per inversió de bits
        {
            size_t bit = n >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) std::swap (a[i], a[j]);
        }
        for (size_t len = 2; len <= n; len <<= 1)
        {
            const double ang = -2.0 * 3.14159265358979323846 / (double) len;
            const std::complex<float> wl ((float) std::cos (ang), (float) std::sin (ang));
            for (size_t i = 0; i < n; i += len)
            {
                std::complex<float> w (1.0f, 0.0f);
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

    std::array<float, kRing> ring {};
    std::atomic<uint32_t> writePos { 0 };
    std::vector<float> window;
    std::vector<std::complex<float>> work;
    float scale = 1.0f;
    std::mutex computeLock;
};

} // namespace m32
