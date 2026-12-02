// mixer/MonitorStream.h - El so del monitor d'un control, a l'altra banda de la xarxa: el fil de la xarxa hi deixa el que
// arriba del motor (a la freqüència del motor, a trossos i quan arriba) i la targeta del control l'en treu al seu ritme.
// Entremig hi ha un coixí (el retard que es vol) i un remostrejador: el filtre sinc del pont de la xarxa d'àudio
// (xarxa/XarxaPont.h: SincTable) llegeix a posicions fraccionàries i la posició avança ratio mostres del motor per cada
// mostra de la targeta. La ratio és la relació entre les dues freqüències (si no són la mateixa) corregida per un llaç
// PI sobre el so que hi ha al coixí: així segueix la diferència entre els dos rellotges.
//
// Per UDP es poden perdre trossos, i arribar tard o repetits. Un forat (el tros següent comença més enllà) s'amaga: hi
// va el so d'abans del forat al revés (sense salt a l'entrada), sencer kHold mostres i després apagant-se en kFade (un
// forat llarg acaba en silenci), i el tros que arriba hi entra amb una fosa de kXfade mostres. Un tros que arriba tard
// (el seu lloc ja s'ha amagat) o repetit es llença (lateCount).
//
// El coixí s'adapta sol. Si es queda sense so (la xarxa s'ha encallat més del que hi cabia): un tall (es compta), el
// coixí es fa kStepMs més gran i es torna a començar quan hi ha arribat el coixí sencer. Cada kShrinkS segons mira el
// mínim que hi ha quedat després de cada lectura: si sobra més de kMarginMs, el coixí es fa una mica més petit (fins a
// kMinMs), sense arribar a fer cap tall.
//
// Fils: un escriptor (el de la xarxa) i un lector (el de la targeta), sense bloquejar ni reservar memòria. Sense JUCE
// (es prova amb mixer_tests).
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>
#include "../../xarxa/XarxaPont.h"                    // xarxa::SincTable

namespace mixer {

class MonitorStream
{
public:
    static constexpr int64_t kFifo = 1 << 16;          // mostres per canal (1,4 s a 48 kHz; potència de 2)
    static constexpr int kTaps = xarxa::SincTable::kTaps;
    static constexpr double kStartMs = 20.0, kMinMs = 4.0, kMaxMs = 250.0, kStepMs = 8.0;
    static constexpr double kShrinkS = 10.0, kMarginMs = 3.0;
    static constexpr int kHold = 256, kFade = 256, kXfade = 64;   // (amagar un forat)

    MonitorStream() : fifo ((size_t) 2 * (size_t) kFifo, 0.0f) {}

    // ---- L'escriptor (el fil de la xarxa) ----
    // n mostres (L, R) que comencen a la mostra 'index' del motor, que va a 'rate' Hz. Si n'hi falten (un salt endavant
    // de menys d'un segon: s'ha perdut un tros, o el motor n'ha llençat perquè la xarxa no hi arribava), s'amaguen; si
    // arriba tard o repetit (menys d'un segon enrere), es llença el que ja hi era; si torna més enrere (un motor nou, o
    // s'hi ha tornat a connectar), continua.
    void write (int64_t index, double rate, const float* L, const float* R, int n)
    {
        if (rate <= 0.0 || n <= 0) return;
        if (rate != srcRate.load (std::memory_order_relaxed)) srcRate.store (rate, std::memory_order_relaxed);
        int64_t w = written.load (std::memory_order_relaxed);
        int64_t base = -1, hole = 0;                   // (un forat amagat: on comença i quant fa)
        if (haveNext)
        {
            const int64_t d = index - next;
            if (d < 0 && -d < (int64_t) rate)
            {
                if (-d >= n) { lates.fetch_add (1, std::memory_order_relaxed); return; }
                L += -d; R += -d; n -= (int) -d; index = next;      // (només el que passa del que ja hi ha)
            }
            else if (d > 0 && d < (int64_t) rate)
            {
                base = w;
                hole = std::min<int64_t> (d, kFifo / 2);
                for (int64_t i = 0; i < hole; ++i) { at (0, w + i) = conceal (0, base, i); at (1, w + i) = conceal (1, base, i); }
                w += hole;
                gaps.fetch_add (1, std::memory_order_relaxed);
            }
        }
        for (int i = 0; i < n; ++i)
        {
            float l = L[i], r = R[i];
            if (base >= 0 && i < kXfade)
            {
                const float a = (float) (i + 1) / (float) (kXfade + 1);
                l = a * l + (1.0f - a) * conceal (0, base, hole + i);
                r = a * r + (1.0f - a) * conceal (1, base, hole + i);
            }
            at (0, w + i) = l; at (1, w + i) = r;
        }
        written.store (w + n, std::memory_order_release);
        next = index + n;
        haveNext = true;
        blocks.fetch_add (1, std::memory_order_relaxed);
    }

    // ---- El lector (el fil de la targeta) ----
    // n mostres a L i R (R nullptr: una targeta d'un sol canal, (L + R) / 2), a la freqüència de la targeta fsOut
    void read (float* L, float* R, int n, double fsOut)
    {
        const int64_t w = written.load (std::memory_order_acquire);
        const double rate = srcRate.load (std::memory_order_relaxed);
        if (rate <= 0.0 || fsOut <= 0.0 || n <= 0) { silence (L, R, n); return; }
        if (rate != runRate || fsOut != runOut) { running = false; runRate = rate; runOut = fsOut; }
        const double expected = rate / fsOut;
        // (com a mínim, el que es llegeix de cop i el filtre, amb marge)
        const double floorMs = 1000.0 * (n * expected + kTaps) / rate + kMarginMs;
        wantMs = std::clamp (std::max (wantMs, floorMs), kMinMs, kMaxMs);
        const double want = wantMs * rate / 1000.0;
        if (! running)
        {
            // es comença quan, des de l'últim tall, hi ha arribat el coixí sencer
            const double p = (double) w - want;
            if ((double) (w - stopAt) < want + kTaps || p - kTaps / 2 < 0.0) { silence (L, R, n); publish (want, rate); return; }
            pos = p;
            el = integ = 0.0;
            minSpare = 1.0e18;
            quiet = 0.0;
            running = true;
        }
        // el llaç: el so que hi ha al coixí menys el que es vol
        const double backlog = (double) w - pos;
        const double e = backlog - want, tc = n / fsOut;
        el += (e - el) * std::min (1.0, tc / kSmooth);
        integ = std::clamp (integ + el * tc, -kMaxIntegral, kMaxIntegral);
        const double corr = std::clamp (kp / rate * el + ki / rate * integ, -kMaxCorr, kMaxCorr);
        const double ratio = expected * (1.0 + corr);
        ratioNow.store (ratio, std::memory_order_relaxed);
        // sense prou so (la xarxa s'ha encallat), o l'escriptor ja l'ha trepitjat: un tall i un coixí més gran
        const double last = pos + ratio * n;
        const double spare = (double) w - (std::floor (last) + kTaps / 2);
        if (spare <= 0.0 || (double) w - (std::floor (pos) - kTaps / 2 + 1) > (double) (kFifo - 4096))
        {
            running = false;
            stopAt = w;
            drops.fetch_add (1, std::memory_order_relaxed);
            wantMs = std::min (kMaxMs, wantMs + kStepMs);
            silence (L, R, n);
            publish (want, rate);
            return;
        }
        // cada kShrinkS, si sempre n'ha sobrat més del marge, una mica més petit
        minSpare = std::min (minSpare, spare);
        quiet += tc;
        if (quiet >= kShrinkS)
        {
            const double extraMs = 1000.0 * minSpare / rate - kMarginMs;
            if (extraMs > 0.5) wantMs = std::max (kMinMs, wantMs - std::min (extraMs * 0.5, 2.0));
            quiet = 0.0;
            minSpare = 1.0e18;
        }
        const auto& t = xarxa::SincTable::get();
        for (int i = 0; i < n; ++i)
        {
            const double ip = std::floor (pos);
            const double ph = (pos - ip) * xarxa::SincTable::kPhases;
            const int p0 = std::min ((int) ph, xarxa::SincTable::kPhases - 1);
            const float a = (float) (ph - p0);
            float k[kTaps];
            for (int j = 0; j < kTaps; ++j) k[j] = t.h[p0][j] + a * (t.h[p0 + 1][j] - t.h[p0][j]);
            const int64_t first = (int64_t) ip - (kTaps / 2 - 1);
            float acc[2] = { 0.0f, 0.0f };
            for (int c = 0; c < 2; ++c)
            {
                const float* d = fifo.data() + (size_t) c * (size_t) kFifo;
                if ((first & (kFifo - 1)) + kTaps <= kFifo)
                {
                    const float* x = d + (first & (kFifo - 1));
                    for (int j = 0; j < kTaps; ++j) acc[c] += x[j] * k[j];
                }
                else
                    for (int j = 0; j < kTaps; ++j) acc[c] += d[(first + j) & (kFifo - 1)] * k[j];
            }
            if (R != nullptr) { L[i] = acc[0]; R[i] = acc[1]; }
            else L[i] = 0.5f * (acc[0] + acc[1]);
            pos += ratio;
        }
        publish (want, rate);
    }
    // (el lector, quan la targeta no corre: abans d'engegar-la) torna a començar
    void restart() { running = false; stopAt = written.load (std::memory_order_acquire); }

    // ---- El que es veu (qualsevol fil) ----
    double latencyMs() const { return shownMs.load (std::memory_order_relaxed); }   // el coixí d'ara
    double ratio() const { return ratioNow.load (std::memory_order_relaxed); }
    int dropouts() const { return drops.load (std::memory_order_relaxed); }
    int gapCount() const { return gaps.load (std::memory_order_relaxed); }                   // forats amagats
    int lateCount() const { return lates.load (std::memory_order_relaxed); }                 // trossos tard o repetits
    uint64_t blockCount() const { return blocks.load (std::memory_order_relaxed); }   // els trossos que han arribat
    bool playing() const { return shownRunning.load (std::memory_order_relaxed); }
    double sourceRate() const { return srcRate.load (std::memory_order_relaxed); }

private:
    static constexpr double kSmooth = 0.5;             // s: el filtre de l'error
    static constexpr double kp = 0.4, ki = 0.0625;     // (com el pont de la xarxa: sobre la freqüència del motor)
    static constexpr double kMaxCorr = 0.002, kMaxIntegral = 1.0e5;

    std::vector<float> fifo;                           // canal per canal
    float& at (int c, int64_t i) { return fifo[(size_t) c * (size_t) kFifo + (size_t) (i & (kFifo - 1))]; }
    std::atomic<int64_t> written { 0 };
    std::atomic<double> srcRate { 0.0 };
    // (l'escriptor)
    int64_t next = 0;
    bool haveNext = false;
    // (el lector)
    bool running = false;
    double pos = 0, el = 0, integ = 0, wantMs = kStartMs, runRate = 0, runOut = 0, minSpare = 1.0e18, quiet = 0;
    int64_t stopAt = 0;
    // (es veuen)
    std::atomic<double> ratioNow { 1.0 }, shownMs { 0.0 };
    std::atomic<bool> shownRunning { false };
    std::atomic<int> drops { 0 }, gaps { 0 }, lates { 0 };
    std::atomic<uint64_t> blocks { 0 };

    // (l'escriptor) la mostra i d'un forat que comença a base: la base - 1 - i (el so d'abans, al revés), sencera kHold
    // mostres i després apagant-se en kFade
    float conceal (int c, int64_t base, int64_t i)
    {
        if (i >= kHold + kFade || base - 1 - i < 0) return 0.0f;
        const float g = i < kHold ? 1.0f : 1.0f - (float) (i - kHold) / (float) kFade;
        return g * at (c, base - 1 - i);
    }
    void publish (double want, double rate)
    {
        shownMs.store (1000.0 * want / rate, std::memory_order_relaxed);
        shownRunning.store (running, std::memory_order_relaxed);
    }
    static void silence (float* L, float* R, int n)
    {
        if (n <= 0) return;
        std::fill (L, L + n, 0.0f);
        if (R != nullptr) std::fill (R, R + n, 0.0f);
    }
};

} // namespace mixer
