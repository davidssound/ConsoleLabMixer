// SHIMMER - Shimmer Reverb (manual de la WING, 11.4)
// Motor: FX_HALL de la M32 (encara sense el "shimmer": SHIMMER i SHINE no s'emulen).
#pragma once
#include "../Common.h"

namespace wing::fx {

inline FxModel shimmer()
{
    return model ("SHIMMER", "Shimmer Reverb", "REVERB", m32::FX_HALL, {
        P ("pdel", "PRE DELAY", 0, 200, 100, false, "ms", "Pre Delay"),
        P ("size", "SIZE", 0, 100, 25, false, "", "Size", 0.98, 2),
        P ("dcy", "DECAY", 0.2, 10, 3, true, "s", "Decay"),
        P ("lc", "LO CUT", 10, 500, 79, true, "Hz", "Lo Cut"),
        P ("hc", "HI CUT", 200, 20000, 5100, true, "Hz", "Hi Cut"),
        P ("damp", "DAMPING", 0, 100, 50, false, "%", "Damping", -150, 18000),
        P ("shim", "SHIMMER", 0, 100, 50, false, "%", none),
        P ("shine", "SHINE", 0, 100, 50, false, "%", none) });
}

} // namespace wing::fx
