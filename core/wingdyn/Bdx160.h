// B160 - BDX 160 Comp (manual de la WING, 11.2). Codi i claus de la memòria real (models_seccions_dinamiques.snap).
// VCA de colze dur; l'atac i l'alliberament de l'original depenen del senyal (aquí fixos).
#pragma once
#include "Common.h"

namespace wing::dyn {

inline bool bdx160Make (const FxRead& r, NativeCfg& n)
{
    n.compOn = true;
    n.cThr = (float) r.num ("thr", 0.5); n.cRatio = (float) std::max (1.0, r.num ("comp", 3)); n.cKnee = 0.0f;
    n.cAtt = 5.0f; n.cRel = 130.0f; n.cRms = true;
    mixGain (r, n);
    return true;
}

inline DynModel bdx160()
{
    return model ("B160", "BDX 160 Comp", "COMP", true, withMixGain ({
        P ("thr", "THRESHOLD", -40, 20, 0.5, false, "dB", none), P ("comp", "COMPRESSION", 1, 20, 3, true, ":1", none) }), bdx160Make);
}

} // namespace wing::dyn
