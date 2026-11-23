// ST-DL - Stereo Delay (manual de la WING, 11.5)
// Motor: FX_DLY de la M32 (Stereo Delay), amb Mix al 100 %.
#pragma once
#include "../Common.h"

namespace wing::fx {

inline FxModel stdl()
{
    return model ("ST-DL", "Stereo Delay", "DELAY", m32::FX_DLY, {
        P ("time", "TIME", 1, 3000, 333, false, "ms", "Time"),
        E ("mode", "MODE", "ST|X|M", 0, "Mode"),
        E ("fact", "FACTOR", "1/4|3/8|1/2|2/3|1|4/3|3/2|2|3", 4, none),
        E ("pat", "PATTERN", "1:1|1:2|2:1|1:3|3:1|2:3|3:2", 0, none),
        P ("offs", "OFFSET", -100, 100, 0, false, "", "Offset L/R"),
        P ("feed", "FEEDBACK", 0, 100, 35, false, "%", "Feed Left|Feed Right"),
        P ("flc", "FB LOCUT", 10, 500, 100, true, "Hz", "Feed Lo Cut"),
        P ("fhc", "FB HICUT", 200, 20000, 7960, true, "Hz", "Feed Hi Cut"),
        P ("lc", "LOW CUT", 10, 500, 100, true, "Hz", "Lo Cut"),
        P ("hc", "HIGH CUT", 200, 20000, 9570, true, "Hz", "Hi Cut") },
        { { "Mix", 100.0f } });
}

} // namespace wing::fx
