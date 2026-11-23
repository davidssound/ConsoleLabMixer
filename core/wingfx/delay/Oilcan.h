// OILCAN - Oilcan Delay (manual de la WING, 11.5)
// Motor: FX_DLY de la M32. TIME (0..10) -> 30..630 ms; TONE (0..10) -> Hi Cut 1000..10000 Hz.
#pragma once
#include "../Common.h"

namespace wing::fx {

inline FxModel oilcan()
{
    return model ("OILCAN", "Oilcan Delay", "DELAY", m32::FX_DLY, {
        P ("time", "TIME", 0, 10, 6.5, false, "", "Time", 60, 30),
        P ("sust", "SUSTAIN", 0, 10, 4, false, "", "Feed Left|Feed Right", 9),
        P ("wb", "WOBBLE", 0, 10, 0, false, "", none),
        P ("tone", "TONE", 0, 10, 5, false, "", "Hi Cut|Feed Hi Cut", 900, 1000) },
        { { "Mix", 100.0f } });
}

} // namespace wing::fx
