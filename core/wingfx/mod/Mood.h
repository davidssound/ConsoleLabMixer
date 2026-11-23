// MOOD - Mood Filter (manual de la WING, 11.6)
// Motor: FX_FILT de la M32 (Mood Filter).
#pragma once
#include "../Common.h"

namespace wing::fx {

inline FxModel mood()
{
    return model ("MOOD", "Mood Filter", "MOD", m32::FX_FILT, {
        P ("fbase", "BASE FREQ", 20, 15000, 98, true, "Hz", "Base"),
        E ("filt", "TYPE", "LP|HP|BP|NO", 0, "Mode"),
        E ("slope", "SLOPE", "12|24", 1, "4 Pole"),
        P ("reso", "RESONANCE", 0, 100, 0, false, "%", "Resonance"),
        P ("drv", "DRIVE", 0, 100, 0, false, "%", "Drive"),
        P ("mix", "MIX", 0, 100, 100, false, "%", "Mix"),
        P ("lfo", "DEPTH (LFO)", 0, 100, 100, false, "%", "Depth"),
        P ("spd", "SPEED", 0.05, 20, 1, true, "Hz", "Speed"),
        P ("phase", "PHASE", 0, 180, 0, false, "deg", "Phase"),
        E ("wave", "WAVE", "TRI|SIN|SAW|SAW-|RMP|SQU|RND", 1, "Wave"),
        P ("env", "DEPTH (ENV)", -100, 100, 0, false, "%", "Env Modulation"),
        P ("att", "ATTACK", 10, 250, 20, true, "ms", "Attack"),
        P ("hld", "HOLD", 1, 2000, 20, true, "ms", none),
        P ("rel", "RELEASE", 10, 500, 100, true, "ms", "Release") });
}

} // namespace wing::fx
