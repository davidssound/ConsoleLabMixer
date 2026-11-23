// AMBI - Ambience Reverb (manual de la WING, 11.4)
// Motor: FX_AMBI de la M32 (Ambience).
#pragma once
#include "../Common.h"

namespace wing::fx {

inline FxModel ambi()
{
    return model ("AMBI", "Ambience Reverb", "REVERB", m32::FX_AMBI, {
        P ("pdel", "PRE DLY", 0, 200, 4, false, "ms", "Pre Delay"),
        P ("size", "SIZE", 0, 100, 60, false, "", "Size", 0.98, 2),
        P ("dcy", "DECAY", 0.2, 7.3, 0.84, true, "s", "Decay"),
        P ("tail", "TAIL GAIN", 0, 100, 70, false, "%", "Tail Gain"),
        P ("damp", "DAMPING", 1000, 20000, 5040, true, "Hz", "Damping"),
        P ("diff", "DIFFUSION", 0, 100, 30, false, "", "Diffuse", 0.29, 1),
        P ("mod", "MOD SPD", 0, 100, 20, false, "", "Modulate"),
        P ("lc", "LO CUT", 10, 500, 70, true, "Hz", "Lo Cut"),
        P ("hc", "HI CUT", 200, 20000, 7960, true, "Hz", "Hi Cut") });
}

} // namespace wing::fx
