// B560 - BDX 560 Easy (manual de la WING, 11.2). Codi i claus de la memòria real (models_seccions_dinamiques.snap).
// EASY = colze tou. RATIO negatiu: com més fort, més fluix.
#pragma once
#include "Common.h"

namespace wing::dyn {

inline bool bdx560Make (const FxRead& r, NativeCfg& n)
{
    n.compOn = true;
    const double ratio = r.num ("ratio", 3);
    n.cThr = (float) r.num ("thr", 0); n.cRatio = (float) (ratio < 0.0 ? std::min (-0.05, ratio) : std::max (1.0, ratio));
    n.cKnee = r.flag ("easy", true) ? 12.0f : 0.0f; n.cAtt = 5.0f; n.cRel = 130.0f; n.cRms = true;
    mixGain (r, n);
    return true;
}

inline DynModel bdx560()
{
    return model ("B560", "BDX 560 Easy", "COMP", true, withMixGain ({
        B ("easy", "EASY", true, none), P ("thr", "THRESHOLD", -40, 20, 0, false, "dB", none),
        P ("ratio", "RATIO", -10, 20, 3, false, ":1", none) }), bdx560Make);
}

} // namespace wing::dyn
