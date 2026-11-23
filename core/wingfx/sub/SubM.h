// SUB-M - Sub Monster (manual de la WING, 11.9)
// Motor: FX_SUB de la M32; de moment només MIX (FREQ i les 5 bandes no s'emulen).
#pragma once
#include "../Common.h"

namespace wing::fx {

inline FxModel subMonster()
{
    return model ("SUB-M", "Sub Monster", "SUB", m32::FX_SUB, {
        P ("mix", "MIX", 0, 100, 50, false, "%", "Octave -1 A|Octave -1 B"),
        P ("freq", "FREQ", 0, 100, 50, false, "", none),
        P ("bd1", "BAND 1", 0, 100, 60, false, "", none),
        P ("bd2", "BAND 2", 0, 100, 80, false, "", none),
        P ("bd3", "BAND 3", 0, 100, 100, false, "", none),
        P ("bd4", "BAND 4", 0, 100, 80, false, "", none),
        P ("bd5", "BAND 5", 0, 100, 60, false, "", none) },
        { { "Dry A", 100.0f }, { "Dry B", 100.0f } });
}

} // namespace wing::fx
