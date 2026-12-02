// XarxaRing.h - Els anells de la xarxa: canal per canal, indexats per l'hora de la xarxa (en mostres). Hi escriu un sol
// fil i el poden llegir alhora els d'altres (al Mac, els d'E/S del coreaudiod: XarxaDriver.cpp; a Windows, els d'altres
// processos, a la memòria compartida: XarxaComu.h), sense bloquejar. El que no s'ha escrit (abans de començar, després
// d'aturar-se, un forat) es llegeix com a silenci: si el programa s'atura, a l'altra banda no es repeteix l'últim tros
// de l'anell.
//
// RingMarks i RingOps no tenen punters (només les marques i el que s'hi fa): així poden viure a la memòria compartida,
// on cada procés la veu a una adreça diferent. TxRing és un anell amb la seva memòria (el del Mac i el del servei).
#pragma once
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdlib>

namespace xarxa {

// El tros escrit seguit: [start, end)
struct RingMarks
{
    static constexpr int64_t kNever = INT64_MIN / 4;
    std::atomic<int64_t> start { kNever }, end { kNever };
};

// Un anell de Size mostres per canal (potència de 2); Guard: el que l'escriptor pot estar trepitjant (el buffer més
// gran). data: canal per canal, Size mostres cada un
template <int64_t Size, int64_t Guard>
struct RingOps
{
    static_assert ((Size & (Size - 1)) == 0, "Size ha de ser una potència de 2");
    static constexpr int64_t kSize = Size, kGuard = Guard;

    // n mostres des de l'hora t0, a tots els canals; get (c, i): la mostra i del canal c
    template <typename Get>
    static void write (RingMarks& m, float* data, int channels, int64_t t0, int n, Get&& get)
    {
        const int64_t e = m.end.load (std::memory_order_relaxed);
        if (e == RingMarks::kNever || t0 - e >= Size - Guard) m.start.store (t0, std::memory_order_release);   // tot nou
        else if (t0 > e) zero (data, channels, e, t0);                                                          // un forat: silenci
        for (int c = 0; c < channels; ++c)
        {
            float* d = data + (size_t) c * (size_t) Size;
            for (int i = 0; i < n; ++i) d[(t0 + i) & (Size - 1)] = get (c, i);
        }
        m.end.store (std::max (e, t0 + n), std::memory_order_release);
    }

    // n mostres del canal ch, des de l'hora t0, a out (cada stride). add: les suma al que hi ha
    static void read (const RingMarks& m, const float* data, int ch, int64_t t0, int n, float* out, int stride, bool add = false)
    {
        const int64_t e = m.end.load (std::memory_order_acquire);         // (primer el final: vegeu write)
        const int64_t s = std::max (m.start.load (std::memory_order_acquire), e - (Size - Guard));
        const float* d = data + (size_t) ch * (size_t) Size;
        for (int i = 0; i < n; ++i)
        {
            const int64_t t = t0 + i;
            const float v = t >= s && t < e ? d[t & (Size - 1)] : 0.0f;
            float& o = out[(size_t) i * (size_t) stride];
            o = add ? o + v : v;
        }
    }

    // Tot oblidat (es llegeix silenci fins que s'hi torni a escriure)
    static void clear (RingMarks& m)
    {
        m.end.store (RingMarks::kNever, std::memory_order_release);
        m.start.store (RingMarks::kNever, std::memory_order_release);
    }

private:
    static void zero (float* data, int channels, int64_t from, int64_t to)
    {
        for (int c = 0; c < channels; ++c)
        {
            float* d = data + (size_t) c * (size_t) Size;
            for (int64_t t = from; t < to; ++t) d[t & (Size - 1)] = 0.0f;
        }
    }
};

// Un anell amb la seva memòria
struct TxRing
{
    static constexpr int64_t kSize = 32768;             // mostres per canal (potència de 2)
    static constexpr int64_t kGuard = 8192;             // el que l'escriptor pot estar trepitjant (el buffer més gran)
    static constexpr int64_t kNever = RingMarks::kNever;
    using Ops = RingOps<kSize, kGuard>;

    const int channels;
    float* const data;
    RingMarks marks;

    explicit TxRing (int ch) : channels (ch), data ((float*) std::calloc ((size_t) ch * kSize, sizeof (float))) {}
    ~TxRing() { std::free (data); }
    TxRing (const TxRing&) = delete;
    TxRing& operator= (const TxRing&) = delete;

    // n mostres intercalades (stride: els canals de cada mostra), des de l'hora t0. Els canals de més, en silenci
    void write (int64_t t0, int n, const float* in, int stride)
    {
        Ops::write (marks, data, channels, t0, n, [&] (int c, int i) { return c < stride ? in[(size_t) i * (size_t) stride + (size_t) c] : 0.0f; });
    }

    // n mostres del canal ch, des de l'hora t0, a out (cada stride). add: les suma al que hi ha
    void read (int ch, int64_t t0, int n, float* out, int stride, bool add = false) const
    {
        Ops::read (marks, data, ch, t0, n, out, stride, add);
    }
};

} // namespace xarxa
