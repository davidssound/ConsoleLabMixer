// PITCH - Stereo Pitch (manual de la WING, 11.7)
// Motor: FX_PIT de la M32 (Stereo Pitch). LO CUT i HI CUT encara no s'emulen.
#pragma once
#include "../Common.h"

namespace wing::fx {

inline FxModel pitch()
{
    return model ("PITCH", "Stereo Pitch", "PITCH", m32::FX_PIT, {
        P ("semi", "SEMITONES", -12, 12, 0, false, "st", "Semitone"),
        P ("cent", "CENTS", -50, 50, 0, false, "ct", "Cent"),
        P ("dly", "DELAY", 1, 500, 20, true, "ms", "Delay"),
        P ("lc", "LO CUT", 10, 500, 20, true, "Hz", none),
        P ("hc", "HI CUT", 2000, 20000, 20000, true, "Hz", none),
        P ("mix", "MIX", 0, 100, 100, false, "%", "Mix") });
}

} // namespace wing::fx
