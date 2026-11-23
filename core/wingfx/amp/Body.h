// BODY - BODYREZ (manual de la WING, 11.10)
// Processador propi: dues bandes d'EQ (més cos a 160 Hz, una mica menys a 2,5 kHz).
#pragma once
#include "../Common.h"

namespace wing::fx {

inline bool bodyNative (const FxRead& r, NativeCfg& n)
{
    const double b = r.num ("body", 25);
    n.eqOn = true;
    addBand (n, kPEQ, 160, b * 0.10, 0.8);
    addBand (n, kPEQ, 2500, -b * 0.04, 1.0);
    return true;
}

inline FxModel body()
{
    return nativeModel ("BODY", "BODYREZ", "AMP", { P ("body", "BODY", 0, 100, 25, false, "%", none) }, bodyNative);
}

} // namespace wing::fx
