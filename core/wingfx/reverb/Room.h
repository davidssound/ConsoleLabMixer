// ROOM - Room Reverb (manual de la WING, 11.4)
// Motor: FX_ROOM de la M32 (Room Reverb).
#pragma once
#include "../Common.h"
#include "ReverbBase.h"

namespace wing::fx {

inline FxModel room()
{
    auto p = reverbBase (50, 0.72, 4, true);
    p.push_back (P ("shp", "SHAPE", 0, 100, 0, false, "", "Shape", 2.5));
    p.push_back (P ("sprd", "SPREAD", 0, 50, 25, false, "", "Spread"));
    p.push_back (P ("spin", "SPIN", 0, 100, 30, false, "", "Spin"));
    p.push_back (P ("ecl", "ECHO L", 0, 1200, 250, false, "ms", "Echo L"));
    p.push_back (P ("ecr", "ECHO R", 0, 1200, 350, false, "ms", "Echo R"));
    p.push_back (P ("efl", "FEED L", -100, 100, 20, false, "%", "Echo Feed L"));
    p.push_back (P ("efr", "FEED R", -100, 100, 20, false, "%", "Echo Feed R"));
    return model ("ROOM", "Room Reverb", "REVERB", m32::FX_ROOM, p);
}

} // namespace wing::fx
