// REVERSE - Reverse Reverb (manual de la WING, 11.4)
// Motor: FX_RVRS de la M32 (Reverse Reverb). DECAY (s) -> Decay (ms).
#pragma once
#include "../Common.h"

namespace wing::fx {

inline FxModel reverse()
{
    return model ("REVERSE", "Reverse Reverb", "REVERB", m32::FX_RVRS, {
        P ("pdel", "PRE DELAY", 0, 200, 30, false, "ms", "Pre Delay"),
        P ("dcy", "DECAY", 0.14, 1, 0.6, false, "s", "Decay", 1000),
        P ("rise", "RISE", 0, 50, 40, false, "", "Rise"),
        P ("sprd", "SPREAD", 0, 100, 78, false, "", "Spread"),
        P ("diff", "DIFFUSE", 1, 30, 24, false, "", "Diffuse"),
        P ("lc", "LO CUT", 10, 500, 100, true, "Hz", "Lo Cut"),
        P ("hsf", "FREQ", 200, 20000, 7960, true, "Hz", "Hi Shv Freq"),
        P ("hsg", "GAIN", -30, 0, -12, false, "dB", "Hi Shv Gain") });
}

} // namespace wing::fx
