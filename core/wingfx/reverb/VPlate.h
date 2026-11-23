// V-PLATE - Vintage Plate (manual de la WING, 11.4)
// Motor: FX_PLAT de la M32 (Plate). COLOUR (0..10) -> Damping i Hi Cut (1500 Hz per punt + 2000).
#pragma once
#include "../Common.h"

namespace wing::fx {

inline FxModel vplate()
{
    return model ("V-PLATE", "Vintage Plate", "REVERB", m32::FX_PLAT, {
        P ("pdel", "PRE DELAY", 0, 200, 20, false, "ms", "Pre Delay"),
        P ("dcy", "DECAY", 0.5, 10, 2, true, "s", "Decay"),
        P ("lc", "FILTER", 10, 500, 79, true, "Hz", "Lo Cut"),
        P ("col", "COLOUR", 0, 10, 8, false, "", "Damping|Hi Cut", 1500, 2000) });
}

} // namespace wing::fx
