// V-REV - Vintage Reverb (manual de la WING, 11.4)
// Motor: FX_VREV de la M32 (Vintage Reverb).
#pragma once
#include "../Common.h"

namespace wing::fx {

inline FxModel vrev()
{
    return model ("V-REV", "Vintage Reverb", "REVERB", m32::FX_VREV, {
        P ("pdel", "PREDELAY", 0, 120, 20, false, "ms", "Pre Delay"),
        P ("dcy", "DECAY", 0.4, 4.5, 1.5, false, "s", "Decay"),
        P ("lmult", "LO MULTI", 0.5, 2, 1, true, "x", "Lo Multiply"),
        P ("hmult", "HI MULTI", 0.25, 1, 0.67, true, "x", "Hi Multiply"),
        P ("mod", "MODULATE", 0, 100, 100, false, "", "Modulate"),
        P ("lc", "LO CUT", 10, 500, 75, true, "Hz", "Lo Cut"),
        P ("hc", "HI CUT", 10000, 20000, 12000, true, "Hz", "Hi Cut"),
        E ("out", "OUTPUT", "FRONT|REAR", 0, "Position"),
        B ("trans", "TRANSFORMER", false, "Vintage") });
}

} // namespace wing::fx
