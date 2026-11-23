// BPLATE - Blue Plate (manual de la WING, 11.4)
// Motor: FX_PLAT de la M32 (Plate).
#pragma once
#include "../Common.h"

namespace wing::fx {

inline FxModel bplate()
{
    return model ("BPLATE", "Blue Plate", "REVERB", m32::FX_PLAT, {
        P ("pdel", "PREDELAY", 0, 200, 32, false, "ms", "Pre Delay"),
        P ("size", "SIZE", 2, 100, 40, false, "", "Size"),
        P ("dcy", "DECAY", 0.5, 10, 1.6, true, "s", "Decay"),
        P ("diff", "DIFF", 1, 30, 25, false, "", "Diffuse"),
        P ("damp", "DAMPING", 1000, 20000, 6400, true, "Hz", "Damping"),
        P ("mult", "BASSMULT", 0.5, 2, 1.09, true, "x", "Bass Multi"),
        P ("xover", "XOVER", 10, 500, 216, true, "Hz", "Xover"),
        P ("lc", "LOCUT", 10, 500, 59, true, "Hz", "Lo Cut"),
        P ("hc", "HICUT", 200, 20000, 7260, true, "Hz", "Hi Cut"),
        P ("mdep", "MOD", 1, 50, 20, false, "", "Mod Depth"),
        P ("mspd", "SPD", 0, 100, 20, false, "", "Mod Speed") });
}

} // namespace wing::fx
