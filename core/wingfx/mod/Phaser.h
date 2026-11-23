// PHASER - Phaser (manual de la WING, 11.6)
// Motor: FX_PHAS de la M32 (Stereo Phaser).
#pragma once
#include "../Common.h"

namespace wing::fx {

inline FxModel phaser()
{
    return model ("PHASER", "Phaser", "MOD", m32::FX_PHAS, {
        P ("spd", "SPEED", 0.05, 5, 0.83, true, "Hz", "Speed"),
        P ("depth", "DEPTH", 0, 100, 50, false, "%", "Depth"),
        P ("reso", "RESONANCE", 0, 80, 20, false, "%", "Resonance"),
        P ("range", "RANGE", 0, 50, 20, false, "", "Base"),
        P ("stg", "STAGES", 2, 12, 6, false, "", "Stages"),
        P ("mix", "MIX", 0, 100, 50, false, "%", "Mix"),
        P ("wave", "SHAPE", -50, 50, -25, false, "", "Wave"),
        P ("phase", "PHASE L/R", 0, 180, 120, false, "deg", "Phase"),
        P ("emod", "ENV. MOD", -100, 100, 0, false, "%", "Env Modulation"),
        P ("att", "ATTACK", 10, 1000, 20, true, "ms", "Attack"),
        P ("hld", "HOLD", 1, 2000, 50, true, "ms", "Hold"),
        P ("rel", "RELEASE", 10, 1000, 200, true, "ms", "Release") });
}

} // namespace wing::fx
