// CHORUS - Stereo Chorus (manual de la WING, 11.6)
// Motor: FX_CRS de la M32 (Stereo Chorus).
#pragma once
#include "../Common.h"

namespace wing::fx {

inline FxModel chorus()
{
    return model ("CHORUS", "Stereo Chorus", "MOD", m32::FX_CRS, {
        P ("spd", "SPEED", 0.05, 5, 0.48, true, "Hz", "Speed"),
        P ("depl", "DEPTH L", 0, 100, 20, false, "%", "Depth L"),
        P ("depr", "DEPTH R", 0, 100, 20, false, "%", "Depth R"),
        P ("dlyl", "DELAY L", 0.5, 50, 15.2, true, "ms", "Delay L"),
        P ("dlyr", "DELAY R", 0.5, 50, 16.6, true, "ms", "Delay R"),
        P ("phase", "PHASE", 0, 180, 120, false, "deg", "Phase"),
        P ("wave", "WAVE", 0, 100, 100, false, "", "Wave"),
        P ("sprd", "SPREAD", 0, 100, 100, false, "", "Spread"),
        P ("mix", "MIX", 0, 100, 50, false, "%", "Mix"),
        P ("lc", "LO CUT", 10, 500, 75, true, "Hz", "Lo Cut"),
        P ("hc", "HI CUT", 200, 20000, 11500, true, "Hz", "Hi Cut") });
}

} // namespace wing::fx
