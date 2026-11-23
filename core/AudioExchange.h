// AudioExchange.h - Pas d'àudio entre instàncies del plugin dins el mateix procés (Reaper).
// Cada instància en mode Canal hi escriu els punts de presa del seu canal (IN/LC, <-EQ, EQ->, PRE, POST)
// i la instància del Master els llegeix per fer els busos (envios) i el solo.
//
// Sincronització: cada canal té un comptador de mostres escrites. El lector (Master) segueix cada canal
// amb el seu propi comptador i un marge que creix només si li falten dades (p. ex. si Reaper processa el
// Master abans que una pista). Normalment el Master es processa després de les pistes que hi van a parar,
// així que el marge és zero i els busos van alineats amb el Main.
#pragma once
#include "MixerState.h"
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

namespace m32 {

constexpr int kNumTaps = 5;
constexpr int kNumExchange = kNumChannels + kNumAux;   // canals i aux in (els retorns es fan al Master)          // TAP_IN, TAP_PREEQ, TAP_POSTEQ, TAP_PRE, TAP_POST (GRP = POST)

class AudioExchange
{
public:
    static constexpr int kRing = 16384;     // potència de 2 (~340 ms a 48 kHz)

    AudioExchange() : slots (new Slot[kNumExchange]) {}

    // Fil d'àudio d'un canal (un sol escriptor per canal). taps[t] pot ser nullptr (= silenci).
    void write (int c, const float* const* taps, int n)
    {
        if (c < 0 || c >= kNumExchange || n <= 0) return;
        auto& sl = slots[(size_t) c];
        const uint64_t w = sl.writePos.load (std::memory_order_relaxed);
        for (int t = 0; t < kNumTaps; ++t)
        {
            float* ring = sl.ring[t].data();
            for (int i = 0; i < n; ++i)
                ring[(size_t) ((w + (uint64_t) i) & (kRing - 1))] = taps[t] ? taps[t][i] : 0.0f;
        }
        sl.writePos.store (w + (uint64_t) n, std::memory_order_release);
    }

    uint64_t writePos (int c) const { return slots[(size_t) c].writePos.load (std::memory_order_acquire); }

    void read (int c, int tap, uint64_t pos, float* out, int n) const
    {
        const float* ring = slots[(size_t) c].ring[tap].data();
        for (int i = 0; i < n; ++i) out[i] = ring[(size_t) ((pos + (uint64_t) i) & (kRing - 1))];
    }

private:
    struct Slot
    {
        Slot() { for (auto& r : ring) r.assign ((size_t) kRing, 0.0f); }
        std::vector<float> ring[kNumTaps];
        std::atomic<uint64_t> writePos { 0 };
    };
    std::unique_ptr<Slot[]> slots;
};

// Lector d'un canal (el fa servir el Master)
struct ExchangeReader
{
    uint64_t readPos = 0, lastWrite = 0;
    uint64_t margin = 0;
    bool synced = false;

    // Retorna true i la posició on llegir 'n' mostres, o false si aquest canal no té dades (silenci)
    bool next (const AudioExchange& x, int c, int n, uint64_t& pos)
    {
        static constexpr uint64_t kMaxMargin = 4096;
        const uint64_t w = x.writePos (c);
        const bool moved = w != lastWrite;
        lastWrite = w;
        const uint64_t un = (uint64_t) n;
        if (w < un) return false;

        auto resync = [&] { readPos = w - un - std::min (margin, w - un); };
        if (! synced || readPos > w) { resync(); synced = true; }

        uint64_t avail = w - readPos;
        if (avail < un)
        {
            if (! moved) return false;                 // el canal no s'està processant: silenci
            margin = std::min (margin + un, kMaxMargin);  // el Master va per davant: més marge
            resync();
            avail = w - readPos;
        }
        else if (avail > un + margin + std::max<uint64_t> (4 * un, 2048) || avail > (uint64_t) AudioExchange::kRing - un)
        {
            resync();                                  // s'ha quedat enrere: torna al punt
        }
        pos = readPos;
        readPos += un;
        return true;
    }
};

} // namespace m32
