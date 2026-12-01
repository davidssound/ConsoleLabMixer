// XarxaRing.h - L'anell de les sortides d'un client de la xarxa (vegeu XarxaDriver.cpp): canal per canal, indexat per
// l'hora de la xarxa (en mostres). Hi escriu un sol fil (el d'E/S del client) i el poden llegir alhora els dels altres,
// sense bloquejar. El que no s'ha escrit (abans de començar, després d'aturar-se, un forat) es llegeix com a silenci:
// si el programa s'atura, a l'altra banda no es repeteix l'últim tros de l'anell.
#pragma once
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdlib>

namespace xarxa {

struct TxRing
{
    static constexpr int64_t kSize = 32768;             // mostres per canal (potència de 2)
    static constexpr int64_t kGuard = 8192;             // el que l'escriptor pot estar trepitjant (el buffer més gran)
    static constexpr int64_t kNever = INT64_MIN / 4;

    const int channels;
    float* const data;
    std::atomic<int64_t> start { kNever }, end { kNever };  // el tros escrit seguit: [start, end)

    explicit TxRing (int ch) : channels (ch), data ((float*) std::calloc ((size_t) ch * kSize, sizeof (float))) {}
    ~TxRing() { std::free (data); }
    TxRing (const TxRing&) = delete;
    TxRing& operator= (const TxRing&) = delete;

    // n mostres intercalades (stride: els canals de cada mostra), des de l'hora t0
    void write (int64_t t0, int n, const float* in, int stride)
    {
        const int64_t e = end.load (std::memory_order_relaxed);
        if (e == kNever || t0 - e >= kSize - kGuard) start.store (t0, std::memory_order_release);  // tot nou
        else if (t0 > e) zero (e, t0);                                                          // un forat: silenci
        const int nc = std::min (channels, stride);
        for (int c = 0; c < nc; ++c)
        {
            float* d = data + (size_t) c * kSize;
            for (int i = 0; i < n; ++i) d[(t0 + i) & (kSize - 1)] = in[(size_t) i * (size_t) stride + (size_t) c];
        }
        end.store (std::max (e, t0 + n), std::memory_order_release);
    }

    // n mostres del canal ch, des de l'hora t0, a out (cada stride). add: les suma al que hi ha
    void read (int ch, int64_t t0, int n, float* out, int stride, bool add = false) const
    {
        const int64_t e = end.load (std::memory_order_acquire);           // (primer el final: vegeu write)
        const int64_t s = std::max (start.load (std::memory_order_acquire), e - (kSize - kGuard));
        const float* d = data + (size_t) ch * kSize;
        for (int i = 0; i < n; ++i)
        {
            const int64_t t = t0 + i;
            const float v = t >= s && t < e ? d[t & (kSize - 1)] : 0.0f;
            float& o = out[(size_t) i * (size_t) stride];
            o = add ? o + v : v;
        }
    }

private:
    void zero (int64_t from, int64_t to)
    {
        for (int c = 0; c < channels; ++c)
        {
            float* d = data + (size_t) c * kSize;
            for (int64_t t = from; t < to; ++t) d[t & (kSize - 1)] = 0.0f;
        }
    }
};

} // namespace xarxa
