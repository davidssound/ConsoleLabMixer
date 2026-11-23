// 9000G - SOUL 9000 Gate (manual de la WING, 11.2). Codi i claus de la memòria real (models_seccions_dinamiques.snap).
// MODE: GATE = porta; EXP = expansor 2:1 (el botó 2:1). FAST: atac 0,1 ms (si no, 1,5 ms).
#pragma once
#include "Common.h"

namespace wing::dyn {

inline bool soul9000GateMake (const FxRead& r, NativeCfg& n)
{
    n.gateOn = true; n.gMode = r.text ("mode") == "GATE" || r.text ("mode").empty() ? 3 : 0; n.gRatio = 2.0f;
    n.gThr = (float) r.num ("thr", -35); n.gRange = (float) r.num ("range", 40); n.gHold = (float) r.num ("hld", 51);
    n.gRel = (float) r.num ("rel", 806); n.gAtt = r.flag ("fast", false) ? 0.1f : 1.5f;
    mixGain (r, n);
    return true;
}

inline DynModel soul9000Gate()
{
    return model ("9000G", "SOUL 9000 Gate", "GATE", true, withMixGain ({
        P ("thr", "THRESHOLD", -80, 0, -35, false, "dB", none), P ("range", "RANGE", 0, 80, 40, false, "dB", none),
        E ("mode", "MODE", "GATE|EXP", 0, none), P ("hld", "HOLD", 0, 4000, 51, true, "ms", none),
        P ("rel", "RELEASE", 10, 4000, 806, true, "ms", none), B ("fast", "FAST", false, none) }), soul9000GateMake);
}

} // namespace wing::dyn
