// L100 - LTA100 Leveler (manual de la WING, 11.2). Codi i claus de la memòria real (models_seccions_dinamiques.snap).
// Aproximació: GAIN REDUCTION (0-10) baixa el llindar i puja la relació; ATTACK i RELEASE de tres posicions
// (l'alliberament s'allarga amb la reducció: dues etapes); GAIN (ingain) és el guany de sortida, en dB.
#pragma once
#include "Common.h"

namespace wing::dyn {

inline bool lta100Make (const FxRead& r, NativeCfg& n)
{
    const double gr = std::clamp (r.num ("gr", 3), 0.0, 10.0);
    const std::string a = r.text ("att"), l = r.text ("rel");
    n.compOn = true;
    n.cThr = (float) (-6.0 - 4.0 * gr); n.cRatio = (float) (2.0 + 0.6 * gr); n.cKnee = 8.0f; n.cRms = true;
    n.cAtt = a == "FAST" ? 2.0f : a == "SLOW" ? 40.0f : 10.0f;
    n.cRel = l == "FAST" ? 100.0f : l == "SLOW" ? 1000.0f : 300.0f; n.cSplit = 0.5f; n.cRel2 = n.cRel * 4.0f;
    n.cGain = (float) r.num ("ingain", 3);
    mixGain (r, n);
    return true;
}

inline DynModel lta100()
{
    return model ("L100", "LTA100 Leveler", "COMP", true, withMixGain ({
        P ("gr", "GAIN REDUCTION", 0, 10, 3, false, "", none), P ("ingain", "GAIN", 0, 20, 3, false, "dB", none),
        E ("att", "ATTACK", "FAST|MED|SLOW", 1, none), E ("rel", "RELEASE", "FAST|MED|SLOW", 1, none) }), lta100Make);
}

} // namespace wing::dyn
