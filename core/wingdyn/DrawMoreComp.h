// D241C - DRAW MORE Comp (manual de la WING, 11.2). Codi i claus de la memòria real (models_seccions_dinamiques.snap).
// Compressor de colze tou (la relació plena 10 dB per sobre del llindar) i un limitador de pic després
// (LIMIT: el seu llindar, LIM REL: el seu alliberament).
#pragma once
#include "Common.h"

namespace wing::dyn {

inline bool drawMoreMake (const FxRead& r, NativeCfg& n)
{
    n.compOn = true;
    n.cThr = (float) r.num ("thr", -20); n.cRatio = (float) ratioOf (r, "ratio", 3); n.cKnee = 20.0f;
    n.cAtt = (float) std::max (0.05, r.num ("att", 10)); n.cRel = (float) r.num ("rel", 397);
    if (r.flag ("auto", false)) { n.cSplit = 0.4f; n.cRel2 = n.cRel * 4.0f; }      // AUTO: alliberament que s'allarga
    n.limOn = true; n.lCeil = (float) r.num ("lim", 0); n.lRel = (float) r.num ("lrel", 397);
    mixGain (r, n);
    return true;
}

inline DynModel drawMore()
{
    return model ("D241C", "DRAW MORE Comp", "COMP", true, withMixGain ({
        P ("thr", "THRESHOLD", -60, 0, -20, false, "dB", none), P ("ratio", "RATIO", 1.1, 20, 3, true, ":1", none),
        P ("att", "ATTACK", 0.1, 100, 10, true, "ms", none), P ("rel", "RELEASE", 20, 4000, 397, true, "ms", none),
        P ("lim", "LIMIT", -20, 0, 0, false, "dB", none), P ("lrel", "LIM REL", 20, 4000, 397, true, "ms", none),
        B ("auto", "AUTO", true, none) }), drawMoreMake);
}

} // namespace wing::dyn
