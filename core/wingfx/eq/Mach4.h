// MACH4 - Mach EQ4 (manual de la WING, capítol 11)
// Processador propi: 6 bandes de freqüència fixa (SUB, 40, 160, 650, 2K5 i AIR). machEq() també la fa servir *MASTER* (strip/Master.h).
#pragma once
#include "../Common.h"

namespace wing::fx {

inline void machEq (const FxRead& r, NativeCfg& n)
{
    addBand (n, kLShv, 30, r.num ("sub", 0), 0.7);
    addBand (n, kPEQ, 40, r.num ("40", 0), 1.0);
    addBand (n, kPEQ, 160, r.num ("160", 0), 1.0);
    addBand (n, kPEQ, 650, r.num ("650", 0), 1.0);
    addBand (n, kPEQ, 2500, r.num ("2k5", 0), 1.0);
    const std::string am = r.text ("airm");
    addBand (n, kHShv, am.empty() ? 16000.0 : std::min (18000.0, parseHz (am)), r.num ("air", 0), 0.7);
}

inline bool mach4Native (const FxRead& r, NativeCfg& n)
{
    n.eqOn = true;
    n.eqMix = (float) (r.num ("mix", 100) / 100.0);
    machEq (r, n);
    return true;
}

inline FxModel mach4()
{
    return withExtra (nativeModel ("MACH4", "Mach EQ4", "EQ", {
        P ("sub", "SUB", -12, 12, 0, false, "dB", none), P ("40", "40", -12, 12, 0, false, "dB", none), P ("160", "160", -12, 12, 0, false, "dB", none),
        P ("650", "650", -12, 12, 0, false, "dB", none), P ("2k5", "2K5", -12, 12, 0, false, "dB", none), P ("air", "AIR", 0, 12, 0, false, "dB", none),
        E ("airm", "AIR FREQ", "2k5|5k|10k|20k|40k", 4, none), P ("mix", "MIX", 0, 200, 100, false, "%", none) }, mach4Native),
        // Extra (manual): AUTO, la compensació automàtica del guany. Encara no s'emula.
        {
        B ("again", "AUTO", true, none) });
}

} // namespace wing::fx
