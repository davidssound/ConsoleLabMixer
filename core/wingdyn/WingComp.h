// COMP - WING Compressor (manual de la WING, 11.2). Codi i claus de la memòria real (models_seccions_dinamiques.snap).
// Al lloc COMP fa servir el camí de sempre (WingModel.h, dynOf); al lloc GATE, aquesta conversió.
#pragma once
#include "Common.h"

namespace wing::dyn {

inline bool wingCompMake (const FxRead& r, NativeCfg& n)
{
    n.compOn = true;
    n.cThr = (float) r.num ("thr", -10); n.cRatio = (float) ratioOf (r, "ratio", 3); n.cKnee = (float) r.num ("knee", 3) * 6.0f;
    n.cAtt = (float) std::max (0.05, r.num ("att", 50)); n.cHold = (float) r.num ("hld", 20); n.cRel = (float) r.num ("rel", 150);
    n.cRms = r.text ("det") != "PEAK"; n.cLog = r.text ("env") != "LIN";
    mixGain (r, n);
    return true;
}

inline DynModel wingComp()
{
    return model ("COMP", "WING Compressor", "COMP", true, withMixGain ({
        P ("thr", "THR", -60, 0, -10, false, "dB", none), P ("ratio", "RATIO", 1.1, 20, 3, true, ":1", none),
        P ("knee", "KNEE", 0, 5, 3, false, "", none), E ("det", "DETECTOR", "PEAK|RMS", 1, none),
        P ("att", "ATTACK", 0, 120, 50, false, "ms", none), P ("hld", "HOLD", 1, 200, 20, true, "ms", none),
        P ("rel", "RELEASE", 4, 4000, 150, true, "ms", none), E ("env", "ENVELOPE", "LIN|LOG", 1, none),
        B ("auto", "AUTO", true, none) }), wingCompMake);
}

} // namespace wing::dyn
