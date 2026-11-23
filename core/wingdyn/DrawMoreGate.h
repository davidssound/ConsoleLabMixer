// D241G - DRAW MORE 241 (manual de la WING, 11.2). Codi i claus de la memòria real (models_seccions_dinamiques.snap).
// Expansor suau a prop del llindar que es torna porta més avall (aquí: expansor 1:3 fins a 60 dB). SLOW: alliberament llarg.
#pragma once
#include "Common.h"

namespace wing::dyn {

inline bool drawMoreGateMake (const FxRead& r, NativeCfg& n)
{
    n.gateOn = true; n.gMode = 0; n.gRatio = 3.0f; n.gRange = 60.0f;
    n.gThr = (float) r.num ("thr", -40); n.gAtt = 0.5f; n.gHold = 5.0f; n.gRel = r.flag ("slow", false) ? 1500.0f : 150.0f;
    mixGain (r, n);
    return true;
}

inline DynModel drawMoreGate()
{
    return model ("D241G", "DRAW MORE 241", "GATE", true, withMixGain ({
        P ("thr", "THRESHOLD", -80, 0, -40, false, "dB", none), B ("slow", "SLOW", false, none) }), drawMoreGateMake);
}

} // namespace wing::dyn
