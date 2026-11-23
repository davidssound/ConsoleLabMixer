// E88C - Even 88 Comp (manual de la WING, 11.2). Codi i claus de la memòria real (models_seccions_dinamiques.snap).
// -20 (THRPULL): el llindar 20 dB més avall; KNEE SOFT/HARD; ATTACK FAST/SLOW.
#pragma once
#include "Common.h"

namespace wing::dyn {

inline bool even88CompMake (const FxRead& r, NativeCfg& n)
{
    n.compOn = true;
    n.cThr = (float) (r.num ("thr", 0) - (r.flag ("thrpull", false) ? 20.0 : 0.0));
    n.cRatio = (float) std::max (1.0, r.num ("ratio", 3)); n.cKnee = r.text ("knee") == "HARD" ? 0.0f : 6.0f;
    n.cAtt = r.text ("att") == "FAST" ? 1.0f : 3.0f; n.cRel = (float) r.num ("rel", 353);
    mixGain (r, n);
    return true;
}

inline DynModel even88Comp()
{
    return model ("E88C", "Even 88 Comp", "COMP", true, withMixGain ({
        E ("knee", "KNEE", "SOFT|HARD", 0, none), P ("thr", "THRESHOLD", -20, 10, 0, false, "dB", none),
        B ("thrpull", "-20", false, none), P ("ratio", "RATIO", 1, 20, 3, true, ":1", none),
        E ("att", "ATTACK", "FAST|SLOW", 1, none), P ("rel", "RELEASE", 50, 4000, 353, true, "ms", none) }), even88CompMake);
}

} // namespace wing::dyn
