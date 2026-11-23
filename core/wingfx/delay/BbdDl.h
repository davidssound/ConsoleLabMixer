// BBD-DL - BBD Delay (manual de la WING, 11.5)
// Motor: FX_DLY de la M32 amb els aguts tallats (com un delay analògic de "bucket brigade").
#pragma once
#include "../Common.h"

namespace wing::fx {

inline FxModel bbddl()
{
    return model ("BBD-DL", "BBD Delay", "DELAY", m32::FX_DLY, {
        P ("dly", "DELAY", 10, 600, 65, false, "ms", "Time"),
        P ("fb", "FEEDBACK", 0, 100, 30, false, "%", "Feed Left|Feed Right") },
        { { "Mix", 100.0f }, { "Hi Cut", 4000.0f }, { "Feed Hi Cut", 3000.0f } });
}

} // namespace wing::fx
