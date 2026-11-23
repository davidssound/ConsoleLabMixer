// ONEC - One Knob Compressor (manual de la WING, 11.2). Codi i claus de la memòria real (models_seccions_dinamiques.snap).
// Aproximació: GR (0-10) baixa el llindar i puja la relació; temps automàtics (aquí fixos, amb alliberament en dues etapes);
// AUTO GAIN compensa una part de la reducció.
#pragma once
#include "Common.h"

namespace wing::dyn {

inline bool oneKnobMake (const FxRead& r, NativeCfg& n)
{
    const double gr = std::clamp (r.num ("gr", 3), 0.0, 10.0);
    n.compOn = true;
    n.cThr = (float) (-8.0 - 3.0 * gr); n.cRatio = (float) (1.5 + 0.35 * gr); n.cKnee = 12.0f; n.cRms = true;
    n.cAtt = 15.0f; n.cRel = 150.0f; n.cSplit = 0.5f; n.cRel2 = 800.0f;
    if (r.flag ("dag", true)) n.cGain = (float) (gr * 0.8);
    mixGain (r, n);
    return true;
}

inline DynModel oneKnob()
{
    return model ("ONEC", "One Knob Compressor", "COMP", true, withMixGain ({
        P ("gr", "GR", 0, 10, 3, false, "", none), B ("dag", "AUTO GAIN", true, none) }), oneKnobMake);
}

} // namespace wing::dyn
