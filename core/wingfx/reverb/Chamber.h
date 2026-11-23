// CHAMBER - Chamber Reverb (manual de la WING, 11.4)
// Motor: FX_CHAM de la M32 (Chamber Reverb). ECHO LVL (dB) -> Refl Gain (%).
#pragma once
#include "../Common.h"
#include "ReverbBase.h"

namespace wing::fx {

inline FxModel chamber()
{
    auto p = reverbBase (25, 0.68, 4, true);
    p.push_back (P ("shp", "SHAPE", 0, 100, 100, false, "", none));
    p.push_back (P ("sprd", "SPREAD", 0, 50, 10, false, "", "Spread"));
    p.push_back (P ("spin", "SPIN", 0, 100, 30, false, "", "Spin"));
    p.push_back (P ("ecl", "ECHO L", 0, 500, 91, false, "ms", "Reflection L"));
    p.push_back (P ("ecr", "ECHO R", 0, 500, 115, false, "ms", "Reflection R"));
    p.push_back (P ("ell", "ECHO LVL L", -40, 0, -25, false, "dB", "Refl Gain L", 1, 0, CV_DB2PCT));
    p.push_back (P ("elr", "ECHO LVL R", -40, 0, -25, false, "dB", "Refl Gain R", 1, 0, CV_DB2PCT));
    return model ("CHAMBER", "Chamber Reverb", "REVERB", m32::FX_CHAM, p);
}

} // namespace wing::fx
