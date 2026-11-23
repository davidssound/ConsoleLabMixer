// TAP-DL - Ultratap Delay (manual de la WING, 11.5)
// Motor: FX_4TAP de la M32 (4-Tap Delay), sense senyal directe. REPEATS -> Feedback (x8).
#pragma once
#include "../Common.h"

namespace wing::fx {

inline FxModel tapdl()
{
    return model ("TAP-DL", "Ultratap Delay", "DELAY", m32::FX_4TAP, {
        P ("time", "TIME", 1, 3000, 300, false, "ms", "Time"),
        P ("rep", "REPEATS", 1, 10, 4, false, "", "Feedback", 8),
        P ("slp", "SLOPE", -12, 12, -3, false, "dB", none),
        E ("fact", "FACTOR", "1/4|3/8|1/2|2/3|1|4/3|3/2|2|3", 4, none),
        P ("pdel", "PRE DELAY", 0, 500, 0, false, "ms", none),
        E ("mode", "MODE", "MOVE|JUMP|FOCUS|SPREAD", 0, none),
        P ("wid", "WIDTH", 0, 100, 70, false, "%", "Spread", 0.06),
        P ("diff", "DIFFUSION", 0, 100, 0, false, "", none),
        P ("lc", "LO CUT", 10, 500, 20, true, "Hz", "Lo Cut"),
        P ("hc", "HI CUT", 200, 20000, 20000, true, "Hz", "Hi Cut") },
        { { "Dry", 0.0f } });
}

} // namespace wing::fx
