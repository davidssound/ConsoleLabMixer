// AudioBlockLoad.h - Del fil d'àudio al mesurador de CPU (CpuMeter.h): el bloc més lent i els talls que se senten.
// Sense JUCE (les proves del nucli el fan servir).
#pragma once
#include <atomic>
#include <cmath>
#include <cstdint>

// El bloc d'àudio més lent: el callback hi apunta cada bloc (temps que ha trigat / temps que dona el buffer) i el
// mesurador s'emporta el màxim.
//
// I els talls que se senten. El callback diu a cada bloc l'hora de la targeta (la del context de JUCE: quan sonarà la
// primera mostra) i quantes mostres porta (timeline). Si entre dos blocs l'hora avança més (o menys) del que duren les
// mostres, n'hi ha que no han sonat (o s'han repetit): és un tall de tantes mostres. Quan la targeta arriba tard, el
// salt és d'un buffer o més. L'hora també fa salts d'una o dues mostres (la targeta que ajusta el rellotge, sobretot
// en un agregat) que no se senten: van a part (small) i no compten. (Amb l'entrada i la sortida a targetes diferents,
// JUCE les uneix amb un coixí propi i els seus talls no surten a l'hora dels blocs: allà valen els avisos del
// controlador; vegeu CpuMeter.)
//
// Sense l'hora de la targeta (l'ASIO de JUCE, i a Windows els altres tampoc no la donen: timed queda a false), els talls
// són els blocs que han trigat més del que duren (overrun): l'ASIO té dos buffers, i mentre se n'omple un sona l'altre;
// si no s'ha acabat d'omplir quan li toca sonar, és un tall. Un tall que no sigui culpa del motor no es veu.
//
// Si el controlador compta ell mateix els talls (driver: la xarxa CLM a Windows, que sap quan algú ha llegit un bloc
// abans que hi fos), els talls són els seus avisos (warned), i un bloc lent no ho és: la xarxa hi té marge.
struct AudioBlockLoad
{
    static constexpr int kAudible = 3;               // mostres: un tall més curt no se sent
    std::atomic<float> worst { 0.0f };
    std::atomic<int> audible { 0 }, small { 0 };
    std::atomic<int> lastLost { 0 }, maxLost { 0 };  // (mostres) l'últim tall que se sent i el més llarg
    std::atomic<bool> fresh { true };                // (la targeta torna a començar: el primer bloc no es compara)
    std::atomic<bool> timed { false };               // la targeta diu l'hora dels blocs (des que ha començat)
    std::atomic<bool> driver { false };              // el controlador compta els talls (els seus avisos: warned)

    // (fil de missatges) la targeta torna a començar
    void restart() { fresh = true; timed = false; }

    void report (float v)
    {
        float cur = worst.load (std::memory_order_relaxed);
        while (v > cur && ! worst.compare_exchange_weak (cur, v, std::memory_order_relaxed)) {}
    }
    float take() { return worst.exchange (0.0f, std::memory_order_relaxed); }

    // (fil d'àudio, cada bloc) hostNs: l'hora del bloc (nullptr: un tros del mateix buffer, JUCE només la dona al
    // primer); n: les mostres del bloc; fs: la freqüència. Sense memòria ni bloquejos. Torna les mostres del salt (0: cap)
    int timeline (const uint64_t* hostNs, int n, double fs)
    {
        if (hostNs == nullptr) { since += n; return 0; }
        timed.store (true, std::memory_order_relaxed);
        const uint64_t t = *hostNs;
        if (fresh.exchange (false, std::memory_order_relaxed) || lastNs == 0 || t <= lastNs || fs <= 0.0)
        {
            lastNs = t; since = n;
            return 0;
        }
        const long k = std::lround (std::abs ((double) (t - lastNs) * 1.0e-9 * fs - (double) since));   // (mostres)
        lastNs = t; since = n;
        if (k >= kAudible) tall ((int) k);
        else if (k >= 1) small.fetch_add (1, std::memory_order_relaxed);
        return (int) k;
    }
    // (fil d'àudio, cada bloc, després de timeline) late: el bloc ha trigat més del que dura; n: les mostres del bloc. Si
    // la targeta no diu l'hora, és un tall d'un bloc (torna n); si la diu, ja ho ha vist timeline (torna 0)
    int overrun (bool late, int n)
    {
        if (! late || n <= 0 || timed.load (std::memory_order_relaxed) || driver.load (std::memory_order_relaxed)) return 0;
        tall (n);
        return n;
    }
    // (fil d'àudio) n avisos nous del controlador que compta els talls (driver): n talls (no se sap de quantes mostres)
    int warned (int n)
    {
        if (n <= 0) return 0;
        audible.fetch_add (n, std::memory_order_relaxed);
        return n;
    }
    // (fil de missatges) torna a comptar des de zero
    void clearTalls() { audible = 0; small = 0; lastLost = 0; maxLost = 0; }

private:
    void tall (int k)
    {
        audible.fetch_add (1, std::memory_order_relaxed);
        lastLost.store (k, std::memory_order_relaxed);
        if (k > maxLost.load (std::memory_order_relaxed)) maxLost.store (k, std::memory_order_relaxed);
    }
    uint64_t lastNs = 0;                             // (només el fil d'àudio)
    int64_t since = 0;
};
