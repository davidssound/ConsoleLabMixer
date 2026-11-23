// NSTR - No-Stressor (manual de la WING, 11.2). Codi i claus de la memòria real (models_seccions_dinamiques.snap).
// Aproximació. Escales relatives (0-10): INPUT baixa el llindar; ATTACK de 50 µs a 30 ms; RELEASE de 50 ms a 3,5 s;
// OUTPUT, el guany de sortida. 10:1: temps d'òptic; 20:1 i NUKE: colze dur. (La saturació encara no.)
#pragma once
#include "Common.h"

namespace wing::dyn {

inline bool noStressorMake (const FxRead& r, NativeCfg& n)
{
    const std::string rt = r.text ("ratio");
    const double ratio = rt == "NUKE" ? 40.0 : std::max (1.0, std::atof (rt.empty() ? "3" : rt.c_str()));
    n.compOn = true;
    n.cThr = (float) (-4.0 * std::clamp (r.num ("in", 4), 0.0, 10.0) - 2.0); n.cRatio = (float) ratio;
    n.cKnee = (rt == "20:1" || rt == "NUKE") ? 0.0f : 8.0f;
    n.cAtt = (float) (0.05 * std::pow (600.0, std::clamp (r.num ("att", 4), 0.0, 10.0) / 10.0));
    n.cRel = (float) (50.0 * std::pow (70.0, std::clamp (r.num ("rel", 5), 0.0, 10.0) / 10.0));
    if (rt == "10:1") { n.cAtt = std::max (n.cAtt, 10.0f); n.cSplit = 0.4f; n.cRel2 = n.cRel * 4.0f; }
    n.cGain = (float) (3.0 * (r.num ("out", 3) - 3.0));
    mixGain (r, n);
    return true;
}

inline DynModel noStressor()
{
    return model ("NSTR", "No-Stressor", "COMP", true, withMixGain ({
        P ("in", "INPUT", 0, 10, 4, false, "", none), P ("att", "ATTACK", 0, 10, 4, false, "", none),
        P ("rel", "RELEASE", 0, 10, 5, false, "", none), P ("out", "OUTPUT", 0, 10, 3, false, "", none),
        E ("ratio", "RATIO", "1:1|2:1|3:1|4:1|6:1|10:1|20:1|NUKE", 2, none) }), noStressorMake);
}

} // namespace wing::dyn
