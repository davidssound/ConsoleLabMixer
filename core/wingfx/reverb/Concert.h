// CONCERT - Concert Reverb (manual de la WING, 11.4)
// Motor: FX_CHAM de la M32 (Chamber Reverb), amb les reflexions com a reflexions primeres.
#pragma once
#include "../Common.h"
#include "ReverbBase.h"

namespace wing::fx {

inline FxModel concert()
{
    auto p = reverbBase (50, 0.68, 4, true);
    p.push_back (P ("shp", "SHAPE", 0, 100, 15, false, "", none));
    p.push_back (P ("sprd", "SPREAD", 0, 50, 25, false, "", "Spread"));
    p.push_back (P ("depth", "DEPTH", 0, 100, 12, false, "", none));
    p.push_back (P ("spin", "SPIN", 0, 100, 30, false, "", "Spin"));
    p.push_back (P ("crs", "CHORUS", 0, 100, 10, false, "", none));
    p.push_back (P ("rfl", "REFL L", 0, 500, 270, false, "ms", "Reflection L"));
    p.push_back (P ("rfr", "REFL R", 0, 500, 330, false, "ms", "Reflection R"));
    p.push_back (P ("rfll", "REFL LVL L", -40, 0, -20, false, "dB", "Refl Gain L", 1, 0, CV_DB2PCT));
    p.push_back (P ("rflr", "REFL LVL R", -40, 0, -20, false, "dB", "Refl Gain R", 1, 0, CV_DB2PCT));
    return model ("CONCERT", "Concert Reverb", "REVERB", m32::FX_CHAM, p);
}

} // namespace wing::fx
