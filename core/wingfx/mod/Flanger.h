// FLANGER - Stereo Flanger (manual de la WING, 11.6)
// Motor: FX_FLNG de la M32 (Stereo Flanger).
#pragma once
#include "../Common.h"

namespace wing::fx {

inline FxModel flanger()
{
    return model ("FLANGER", "Stereo Flanger", "MOD", m32::FX_FLNG, {
        P ("spd", "SPEED", 0.05, 5, 0.32, true, "Hz", "Speed"),
        P ("depl", "DEPTH L", 0, 100, 80, false, "%", "Depth L"),
        P ("depr", "DEPTH R", 0, 100, 80, false, "%", "Depth R"),
        P ("dlyl", "DELAY L", 0.5, 20, 4.2, true, "ms", "Delay L"),
        P ("dlyr", "DELAY R", 0.5, 20, 4.2, true, "ms", "Delay R"),
        P ("feed", "FEEDBACK", -90, 90, 70, false, "%", "Feed"),
        P ("flc", "FEED LC", 10, 500, 120, true, "Hz", "Feed Lo Cut"),
        P ("fhc", "FEED HC", 200, 20000, 11500, true, "Hz", "Feed Hi Cut"),
        P ("phase", "PHASE", 0, 180, 180, false, "deg", "Phase"),
        P ("mix", "MIX", 0, 100, 50, false, "%", "Mix"),
        P ("lc", "LO CUT", 10, 500, 79, true, "Hz", "Lo Cut"),
        P ("hc", "HI CUT", 200, 20000, 15200, true, "Hz", "Hi Cut") });
}

} // namespace wing::fx
