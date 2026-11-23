// SPRING - Spring Reverb (manual de la WING, 11.4)
// Motor: FX_VREV de la M32 (Vintage Reverb) amb Vintage engegat.
#pragma once
#include "../Common.h"

namespace wing::fx {

inline FxModel spring()
{
    return model ("SPRING", "Spring Reverb", "REVERB", m32::FX_VREV, {
        P ("dcy", "DECAY", 0.4, 4.5, 3, false, "s", "Decay"),
        P ("dens", "DENSITY", 0, 100, 20, false, "", "Modulate"),
        P ("low", "BASS", 0, 100, 15, false, "", "Lo Multiply", 0.015, 0.5),
        P ("high", "TREBLE", 0, 100, 35, false, "", "Hi Multiply", 0.0075, 0.25) },
        { { "Vintage", 1.0f } });
}

} // namespace wing::fx
