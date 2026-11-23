// F670 - Fair Kid (manual de la WING, 11.2). Codi i claus de la memòria real (models_seccions_dinamiques.snap).
// Variable-mu: colze molt ample (DC BIAS més baix, encara més), INPUT GAIN abans de la vàlvula (unitat a -10 dB),
// THRESHOLD de 0 a 10 (escala relativa: aquí de 0 a -40 dBFS) i els sis TIME CONSTANT del manual.
#pragma once
#include "Common.h"

namespace wing::dyn {

inline bool fairKidMake (const FxRead& r, NativeCfg& n)
{
    const double in = r.num ("in", -10) + 10.0;                  // dB per sobre de la unitat
    n.compOn = true;
    n.cThr = (float) (-4.0 * std::clamp (r.num ("thr", 5), 0.0, 10.0) - in);
    n.cRatio = 6.0f; n.cKnee = (float) (16.0 + 14.0 * (1.0 - std::clamp (r.num ("bias", 1), 0.0, 1.0)));
    n.cGain = (float) in;
    static const float att[6] = { 0.2f, 0.2f, 0.4f, 0.8f, 0.2f, 0.4f }, rel[6] = { 300, 800, 2000, 5000, 2000, 300 };
    const int tc = std::clamp ((int) std::lround (r.num ("time", 2)) - 1, 0, 5);
    n.cAtt = att[tc]; n.cRel = rel[tc];
    if (tc == 4) { n.cSplit = 0.5f; n.cRel2 = 10000.0f; }       // posició 5: 2 s per als transitoris, 10 s per a la resta
    mixGain (r, n);
    return true;
}

inline DynModel fairKid()
{
    return model ("F670", "Fair Kid", "COMP", true, withMixGain ({
        P ("in", "INPUT GAIN", -20, 10, -10, false, "dB", none), P ("thr", "THRESHOLD", 0, 10, 5, false, "", none),
        P ("time", "TIME CONSTANT", 1, 6, 2, false, "", none), P ("bias", "DC BIAS", 0, 1, 1, false, "", none) }), fairKidMake);
}

} // namespace wing::dyn
