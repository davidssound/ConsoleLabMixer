// PANNER - Tremolo/Panner (manual de la WING, 11.6)
// Motor: FX_PAN de la M32 (Tremolo/Panner).
#pragma once
#include "../Common.h"

namespace wing::fx {

inline FxModel panner()
{
    return model ("PANNER", "Tremolo/Panner", "MOD", m32::FX_PAN, {
        P ("spd", "SPEED", 0.05, 5, 1.44, true, "Hz", "Speed"),
        P ("depth", "DEPTH", 0, 100, 100, false, "%", "Depth"),
        P ("phase", "PHASE L/R", 0, 180, 180, false, "deg", "Phase"),
        P ("wave", "SHAPE", -50, 50, 0, false, "", "Wave"),
        P ("espd", "SPEED (ENV MOD)", 0, 100, 0, false, "", "Env Speed"),
        P ("edep", "DEPTH (ENV MOD)", 0, 100, 0, false, "", "Env Depth"),
        P ("att", "ATTACK", 10, 1000, 20, true, "ms", "Attack"),
        P ("hld", "HOLD", 1, 2000, 50, true, "ms", "Hold"),
        P ("rel", "RELEASE", 10, 1000, 200, true, "ms", "Release") });
}

} // namespace wing::fx
