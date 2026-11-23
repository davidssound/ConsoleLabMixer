// GATED - Gated Reverb (manual de la WING, 11.4)
// Motor: FX_GATE de la M32 (Gated Reverb). DECAY (s) -> Decay (ms).
#pragma once
#include "../Common.h"

namespace wing::fx {

inline FxModel gated()
{
    return model ("GATED", "Gated Reverb", "REVERB", m32::FX_GATE, {
        P ("pdel", "PRE DELAY", 0, 200, 8, false, "ms", "Pre Delay"),
        P ("dcy", "DECAY", 0.14, 1, 0.3, false, "s", "Decay", 1000),
        P ("att", "ATTACK", 0, 30, 6, false, "", "Attack"),
        P ("dens", "DENSITY", 1, 50, 22, false, "", "Density"),
        P ("sprd", "SPREAD", 0, 100, 60, false, "", "Spread"),
        P ("diff", "DIFFUSE", 1, 30, 30, false, "", "Diffuse"),
        P ("lc", "LO CUT", 10, 500, 79, true, "Hz", "Lo Cut"),
        P ("hsf", "FREQ", 200, 20000, 5020, true, "Hz", "Hi Shv Freq"),
        P ("hsg", "GAIN", -30, 0, -12, false, "dB", "Hi Shv Gain") });
}

} // namespace wing::fx
