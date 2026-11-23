// E88 - Even 88 Gate (manual de la WING, 11.2). Codi i claus de la memòria real (models_seccions_dinamiques.snap).
// -40: el llindar 40 dB més avall; FAST: atac de 50 µs (si no, 500 µs). (La histèresi encara no.)
#pragma once
#include "Common.h"

namespace wing::dyn {

inline bool even88GateMake (const FxRead& r, NativeCfg& n)
{
    n.gateOn = true; n.gMode = 3;
    n.gThr = (float) (r.num ("thr", -35) - (r.flag ("m40", false) ? 40.0 : 0.0)); n.gRange = (float) r.num ("range", 60);
    n.gRel = (float) r.num ("rel", 355); n.gAtt = r.flag ("fast", false) ? 0.05f : 0.5f; n.gHold = 10.0f;
    mixGain (r, n);
    return true;
}

inline DynModel even88Gate()
{
    return model ("E88", "Even 88 Gate", "GATE", true, withMixGain ({
        P ("thr", "THRESHOLD", -40, 0, -35, false, "dB", none), B ("m40", "-40", false, none),
        P ("hyst", "HYSTERESIS", 0, 20, 6, false, "dB", none), P ("range", "RANGE", 0, 80, 60, false, "dB", none),
        P ("rel", "RELEASE", 10, 4000, 355, true, "ms", none), B ("fast", "FAST", false, none) }), even88GateMake);
}

} // namespace wing::dyn
