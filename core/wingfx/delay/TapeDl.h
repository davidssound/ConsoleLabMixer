// TAPE-DL - Tape Delay (manual de la WING, 11.5)
// Motor: FX_DLY de la M32 amb filtres fixos que l'enfosqueixen (DRIVE i FLUTTER encara no s'emulen).
#pragma once
#include "../Common.h"

namespace wing::fx {

inline FxModel tapedl()
{
    return model ("TAPE-DL", "Tape Delay", "DELAY", m32::FX_DLY, {
        P ("time", "TIME", 1, 3000, 300, false, "ms", "Time"),
        P ("sust", "SUSTAIN", 0, 100, 20, false, "%", "Feed Left|Feed Right"),
        P ("drv", "DRIVE", 0, 100, 0, false, "", none),
        P ("wf", "FLUTTER", 0, 100, 0, false, "", none) },
        { { "Mix", 100.0f }, { "Hi Cut", 6000.0f }, { "Feed Hi Cut", 4000.0f }, { "Feed Lo Cut", 80.0f } });
}

} // namespace wing::fx
