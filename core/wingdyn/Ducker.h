// DUCK - Ducker (manual de la WING, 11.2). Codi i claus de la memòria real (models_seccions_dinamiques.snap).
// Atenua RANGE quan el senyal passa del llindar. (Sense KEY SOURCE de moment: respon al mateix senyal.)
#pragma once
#include "Common.h"

namespace wing::dyn {

inline bool duckerMake (const FxRead& r, NativeCfg& n)
{
    n.gateOn = true; n.gMode = 4;
    n.gThr = (float) r.num ("thr", -19.5); n.gRange = (float) r.num ("range", 20);
    n.gAtt = (float) std::max (0.05, r.num ("att", 100)); n.gHold = (float) r.num ("hld", 100); n.gRel = (float) r.num ("rel", 504);
    mixGain (r, n);
    return true;
}

inline DynModel ducker()
{
    return model ("DUCK", "Ducker", "GATE", true, withMixGain ({
        P ("thr", "THR", -60, 0, -19.5, false, "dB", none), P ("range", "RANGE", 3, 60, 20, false, "dB", none),
        P ("att", "ATTACK", 0, 120, 100, false, "ms", none), P ("hld", "HOLD", 0, 2000, 100, true, "ms", none),
        P ("rel", "RELEASE", 4, 4000, 504, true, "ms", none) }), duckerMake);
}

} // namespace wing::dyn
