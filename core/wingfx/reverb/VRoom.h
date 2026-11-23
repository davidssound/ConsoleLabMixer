// V-ROOM - Vintage Room (manual de la WING, 11.4)
// Motor: FX_VRM de la M32 (Vintage Room).
#pragma once
#include "../Common.h"

namespace wing::fx {

inline FxModel vroom()
{
    return model ("V-ROOM", "Vintage Room", "REVERB", m32::FX_VRM, {
        P ("pdel", "REV DELAY", 0, 200, 20, false, "ms", "Reverb Delay"),
        P ("dcy", "DECAY", 0.1, 20, 1.14, true, "s", "Decay"),
        P ("size", "ROOM SIZE", 2, 100, 15, false, "", "Size"),
        P ("dens", "DENSITY", 1, 30, 30, false, "", "Density"),
        P ("lmult", "LOW MULTIPLY", 0.1, 10, 1.1, true, "x", "Lo Multiply"),
        P ("hmult", "HIGH MULTIPLY", 0.1, 10, 0.69, true, "x", "Hi Multiply"),
        P ("erl", "ER DELAY L", 0, 200, 28, false, "ms", "ER Left"),
        P ("err", "ER DELAY R", 0, 200, 34, false, "ms", "ER Right"),
        P ("lc", "LOW CUT", 10, 500, 79, true, "Hz", "Lo Cut"),
        P ("hc", "HIGH CUT", 200, 20000, 9570, true, "Hz", "Hi Cut"),
        P ("erlvl", "ER LEVEL", 0, 100, 30, false, "%", "ER Level"),
        B ("frz", "FREEZE", false, "Freeze"),
        B ("add", "ADD", false, none) });
}

} // namespace wing::fx
