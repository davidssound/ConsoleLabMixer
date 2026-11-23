// Els 8 paràmetres que comparteixen les reverbs algorísmiques de la WING (HALL, ROOM, CHAMBER, PLATE, CONCERT).
// sizeDef: SIZE per defecte; sizeScale/sizeOff: SIZE de la WING (0..100) -> Size del motor de la M32;
// richDiff: DIFFUSION va directe (si no, es comprimeix: 0..100 -> 1..30).
#pragma once
#include "../Common.h"

namespace wing::fx {

inline std::vector<FxP> reverbBase (double sizeDef, double sizeScale, double sizeOff, bool richDiff)
{
    return {
        P ("pdel", "PRE DLY", 0, 200, 40, false, "ms", "Pre Delay"),
        P ("size", "SIZE", 0, 100, sizeDef, false, "", "Size", sizeScale, sizeOff),
        P ("dcy", "DECAY", 0.2, 10, 1.6, true, "s", "Decay"),
        P ("mult", "BASS MULT", 0.5, 2, 1.2, true, "x", "Bass Multi"),
        P ("damp", "DAMPING", 1000, 20000, 5680, true, "Hz", "Damping"),
        P ("diff", "DIFFUSION", 0, 100, 25, false, "", "Diffuse", richDiff ? 1.0 : 0.29, richDiff ? 0.0 : 1.0),
        P ("lc", "LO CUT", 10, 500, 84, true, "Hz", "Lo Cut"),
        P ("hc", "HI CUT", 200, 20000, 7260, true, "Hz", "Hi Cut") };
}

} // namespace wing::fx
