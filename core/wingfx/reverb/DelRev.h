// DEL/REV - Delay/Reverb (manual de la WING, 11.4)
// Motor: FX_MODD de la M32 (Mod Delay/Reverb), amb Setup, Type i Depth fixos.
#pragma once
#include "../Common.h"

namespace wing::fx {

inline FxModel delrev()
{
    return model ("DEL/REV", "Delay/Reverb", "REVERB", m32::FX_MODD, {
        P ("time", "TIME", 1, 3000, 240, false, "ms", "Time"),
        P ("feed", "FEEDBACK", 0, 100, 40, false, "%", "Feed"),
        P ("fhc", "HICUT", 200, 20000, 7260, true, "Hz", "Hi Cut"),
        P ("dly", "DELAY", 0, 100, 40, false, "%", none),
        P ("d2r", "DELAY > REV", 0, 100, 70, false, "%", none),
        P ("pdel", "PREDEL", 0, 200, 24, false, "ms", none),
        P ("size", "SIZE", 0, 100, 52, false, "", none),
        P ("dcy", "DECAY", 1, 10, 1.55, false, "s", "Decay"),
        P ("damp", "DAMP", 1000, 20000, 5680, true, "Hz", "Damping"),
        P ("rlc", "LOCUT", 10, 500, 89, true, "Hz", "Lo Cut"),
        P ("i2r", "DIRECT", 0, 100, 0, false, "%", none) },
        { { "Setup", 1.0f }, { "Type", 2.0f }, { "Depth", 0.0f } });
}

} // namespace wing::fx
