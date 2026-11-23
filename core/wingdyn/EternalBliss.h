// BLISS - Eternal Bliss (manual de la WING, 11.2). Codi i claus de la memòria real (models_seccions_dinamiques.snap).
// RATIO negatiu: com més fort, més fluix. ANTI LOG: alliberament lineal. (AUTO FAST i GR LIMIT encara no.)
#pragma once
#include "Common.h"

namespace wing::dyn {

inline bool eternalBlissMake (const FxRead& r, NativeCfg& n)
{
    n.compOn = true;
    const double ratio = r.num ("ratio", 3);
    n.cThr = (float) r.num ("thr", -15); n.cRatio = (float) (ratio < 0.0 ? std::min (-0.05, ratio) : std::max (1.0, ratio)); n.cKnee = 4.0f;
    n.cAtt = (float) std::max (0.05, r.num ("att", 9.9)); n.cRel = (float) r.num ("rel", 102);
    n.cLog = ! r.flag ("alog", false);
    mixGain (r, n);
    return true;
}

inline DynModel eternalBliss()
{
    return model ("BLISS", "Eternal Bliss", "COMP", true, withMixGain ({
        P ("thr", "THRESHOLD", -40, 0, -15, false, "dB", none), P ("ratio", "RATIO", -20, 20, 3, false, ":1", none),
        P ("att", "ATTACK", 0.1, 100, 9.9, true, "ms", none), P ("rel", "RELEASE", 10, 4000, 102, true, "ms", none),
        B ("afast", "AUTO FAST", false, none), B ("alog", "ANTI LOG", false, none),
        B ("glon", "GR LIMIT ON", false, none), P ("glim", "GR LIMIT", -40, 0, -12, false, "dB", none) }), eternalBlissMake);
}

} // namespace wing::dyn
