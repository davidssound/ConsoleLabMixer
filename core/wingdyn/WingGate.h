// GATE - WING Gate/Expander (manual de la WING, 11.2). Codi i claus de la memòria real (models_seccions_dinamiques.snap).
// Al lloc GATE fa servir el camí de sempre (WingModel.h, gateOf), si MIX és 100 i GAIN 0; si no, aquesta conversió.
// RATIO: "GATE" = porta (atenua RANGE de cop); "1:2", "1:3"... = expansor amb aquesta relació (fins a RANGE).
#pragma once
#include "Common.h"

namespace wing::dyn {

inline bool wingGateMake (const FxRead& r, NativeCfg& n)
{
    n.gateOn = true;
    n.gThr = (float) r.num ("thr", -40); n.gRange = (float) r.num ("range", 40);
    n.gAtt = (float) std::max (0.05, r.num ("att", 10)); n.gHold = (float) r.num ("hld", 10); n.gRel = (float) r.num ("rel", 200);
    const double ratio = ratioOf (r, "ratio", 3);
    n.gMode = ratio <= 0.0 ? 3 : 0; n.gRatio = (float) std::max (1.0, ratio);
    mixGain (r, n);
    return true;
}

inline DynModel wingGate()
{
    return model ("GATE", "WING Gate/Expander", "GATE", true, withMixGain ({
        P ("thr", "THR", -80, 0, -40, false, "dB", none), P ("range", "RANGE", 3, 60, 40, false, "dB", none),
        E ("ratio", "RATIO", "GATE|1:1.5|1:2|1:3|1:4", 3, none),
        P ("att", "ATTACK", 0, 120, 10, false, "ms", none), P ("hld", "HOLD", 0, 2000, 10, true, "ms", none),
        P ("rel", "RELEASE", 4, 4000, 200, true, "ms", none), P ("acc", "ACCENT", 0, 100, 0, false, "", none) }), wingGateMake);
}

} // namespace wing::dyn
