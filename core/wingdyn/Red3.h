// RED3 - RED3 Compressor (manual de la WING, 11.2). Codi i claus de la memòria real (models_seccions_dinamiques.snap).
// VCA transparent; AUTO: alliberament en dues etapes.
#pragma once
#include "Common.h"

namespace wing::dyn {

inline bool red3Make (const FxRead& r, NativeCfg& n)
{
    n.compOn = true;
    n.cThr = (float) r.num ("thr", -12); n.cRatio = (float) std::max (1.0, r.num ("ratio", 3)); n.cKnee = 3.0f; n.cRms = true;
    n.cAtt = (float) std::max (0.05, r.num ("att", 20)); n.cRel = (float) r.num ("rel", 399);
    if (r.flag ("auto", false)) { n.cSplit = 0.5f; n.cRel2 = n.cRel * 3.0f; }
    mixGain (r, n);
    return true;
}

inline DynModel red3()
{
    return model ("RED3", "RED3 Compressor", "COMP", true, withMixGain ({
        P ("thr", "THRESHOLD", -40, 0, -12, false, "dB", none), P ("ratio", "RATIO", 1, 20, 3, true, ":1", none),
        P ("att", "ATTACK", 0.1, 100, 20, true, "ms", none), P ("rel", "RELEASE", 20, 4000, 399, true, "ms", none),
        B ("auto", "AUTO", false, none) }), red3Make);
}

} // namespace wing::dyn
