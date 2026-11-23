// ECL33 - Even Comp/Lim (manual de la WING, 11.2). Codi i claus de la memòria real (models_seccions_dinamiques.snap).
// Compressor i limitador. RECOVERY A1: de 40 a 800 ms; A2: de 150 a 1500 ms (aquí, alliberament en dues etapes);
// ATTACK FAST/SLOW: 3/6 ms (compressor), 2/4 ms (limitador). RECOVERY a la memòria:
// "A1", "A2" o els ms com a text ("200", "1500").
#pragma once
#include "Common.h"

namespace wing::dyn {

inline bool evenCompLimMake (const FxRead& r, NativeCfg& n)
{
    auto rec = [&] (const std::string& t, float& rel, float& split, float& rel2)
    {
        if (t == "A2") { rel = 150.0f; split = 0.5f; rel2 = 1500.0f; }
        else if (t.empty() || t == "A1") { rel = 40.0f; split = 0.5f; rel2 = 800.0f; }
        else { rel = (float) std::max (20.0, std::atof (t.c_str())); split = 0.0f; rel2 = 0.0f; }
    };
    if (r.flag ("con", true))
    {
        n.compOn = true;
        n.cThr = (float) r.num ("cthr", -15); n.cRatio = (float) std::max (1.0, r.num ("ratio", 3)); n.cKnee = 4.0f;
        n.cAtt = r.flag ("cfast", false) ? 3.0f : 6.0f; n.cGain = (float) r.num ("cgain", 0);
        rec (r.text ("crec"), n.cRel, n.cSplit, n.cRel2);
    }
    if (r.flag ("lon", false))
    {
        n.limOn = true; n.lCeil = (float) r.num ("lthr", -5);
        float s = 0, r2 = 0; rec (r.text ("lrec"), n.lRel, s, r2);
    }
    mixGain (r, n);
    return true;
}

inline DynModel evenCompLim()
{
    return model ("ECL33", "Even Comp/Lim", "COMP", true, withMixGain ({
        B ("con", "COMP ON", true, none), P ("cthr", "COMP THR", -40, 0, -15, false, "dB", none),
        P ("ratio", "RATIO", 1.5, 6, 3, true, ":1", none), H ("crec", "COMP REC", 40, 1600, 400, true, "ms", "A1|A2", 0, none),
        B ("cfast", "COMP FAST", false, none), P ("cgain", "COMP GAIN", 0, 20, 0, false, "dB", none),
        B ("lon", "LIM ON", false, none), P ("lthr", "LIM THR", -20, 0, -5, false, "dB", none),
        H ("lrec", "LIM REC", 40, 1600, 400, true, "ms", "A1|A2", 0, none), B ("lfast", "LIM FAST", false, none) }), evenCompLimMake);
}

} // namespace wing::dyn
