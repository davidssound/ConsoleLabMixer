// DIMCRS - Dimension CRS (manual de la WING, 11.6)
// Motor: FX_DIMC de la M32 (Dimension Chorus).
#pragma once
#include "../Common.h"

namespace wing::fx {

inline FxModel dimcrs()
{
    return model ("DIMCRS", "Dimension CRS", "MOD", m32::FX_DIMC, {
        B ("sw1", "1", true, "Mode 1"), B ("sw2", "2", false, "Mode 2"), B ("sw3", "3", true, "Mode 3"), B ("sw4", "4", false, "Mode 4"),
        E ("in", "INPUT", "MONO|STEREO", 1, "Mode"),
        B ("drysw", "DRY", true, "Dry") },
        { { "Active", 1.0f } });
}

} // namespace wing::fx
