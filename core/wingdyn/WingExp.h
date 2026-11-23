// EXP - WING Expander (manual de la WING, 11.2). Codi i claus de la memòria real (models_seccions_dinamiques.snap).
// Expansor cap avall, amb els controls del WING Compressor (sense RANGE: fins a 80 dB).
#pragma once
#include "Common.h"

namespace wing::dyn {

inline bool wingExpMake (const FxRead& r, NativeCfg& n)
{
    n.gateOn = true; n.gMode = 0;
    n.gThr = (float) r.num ("thr", -40); n.gRatio = (float) std::max (1.0, r.num ("ratio", 3)); n.gRange = 80.0f;
    n.gAtt = (float) std::max (0.05, r.num ("att", 50)); n.gHold = (float) r.num ("hld", 100); n.gRel = (float) r.num ("rel", 150);
    mixGain (r, n);
    return true;
}

inline DynModel wingExp()
{
    return model ("EXP", "WING Expander", "GATE", true, withMixGain ({
        P ("thr", "THR", -80, 0, -40, false, "dB", none), P ("ratio", "RATIO", 1.1, 10, 3, true, ":1", none),
        P ("knee", "KNEE", 0, 5, 1, false, "", none), E ("det", "DETECTOR", "PEAK|RMS", 1, none),
        P ("att", "ATTACK", 0, 120, 50, false, "ms", none), P ("hld", "HOLD", 1, 2000, 100, true, "ms", none),
        P ("rel", "RELEASE", 4, 4000, 150, true, "ms", none), E ("env", "ENVELOPE", "LIN|LOG", 1, none),
        B ("auto", "AUTO", true, none) }), wingExpMake);
}

} // namespace wing::dyn
