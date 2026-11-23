// PLATE - Plate Reverb (manual de la WING, 11.4)
// Motor: FX_RPLT de la M32 (Rich Plate).
#pragma once
#include "../Common.h"
#include "ReverbBase.h"

namespace wing::fx {

inline FxModel plate()
{
    auto p = reverbBase (20, 0.35, 4, true);
    p.push_back (P ("att", "ATTACK", 0, 100, 60, false, "", "Attack"));
    p.push_back (P ("sprd", "SPREAD", 0, 50, 40, false, "", "Spread"));
    p.push_back (P ("spin", "SPIN", 0, 100, 30, false, "", "Spin"));
    p.push_back (P ("ecl", "ECHO L", 0, 1200, 230, false, "ms", "Echo L"));
    p.push_back (P ("ecr", "ECHO R", 0, 1200, 200, false, "ms", "Echo R"));
    p.push_back (P ("efl", "FEED L", -100, 100, 15, false, "%", "Echo Feed L"));
    p.push_back (P ("efr", "FEED R", -100, 100, 15, false, "%", "Echo Feed R"));
    return model ("PLATE", "Plate Reverb", "REVERB", m32::FX_RPLT, p);
}

} // namespace wing::fx
