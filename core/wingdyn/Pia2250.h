// 2250 - PIA 2250 Rack (manual de la WING, 11.2). Codi i claus de la memòria real (models_seccions_dinamiques.snap).
// ATTACK FAST/MED/SLOW (depèn del senyal: aquí 1/5/20 ms); KNEE SOFT/HARD; TYPE OLD (realimentat: més suau) / NEW.
#pragma once
#include "Common.h"

namespace wing::dyn {

inline bool pia2250Make (const FxRead& r, NativeCfg& n)
{
    const std::string a = r.text ("att");
    const bool old = r.text ("type") == "OLD";
    n.compOn = true;
    const double ratio = std::max (1.0, r.num ("ratio", 3));
    n.cThr = (float) r.num ("thr", 2); n.cRatio = (float) (old ? 1.0 + (ratio - 1.0) * 0.6 : ratio);
    n.cKnee = r.text ("knee") == "HARD" ? 0.0f : 8.0f; n.cRms = old;
    n.cAtt = a == "FAST" ? 1.0f : a == "SLOW" ? 20.0f : 5.0f; n.cRel = (float) r.num ("rel", 202);
    mixGain (r, n);
    return true;
}

inline DynModel pia2250()
{
    return model ("2250", "PIA 2250 Rack", "COMP", true, withMixGain ({
        P ("thr", "THRESHOLD", -20, 20, 2, false, "dB", none), P ("ratio", "RATIO", 1, 20, 3, true, ":1", none),
        E ("att", "ATTACK", "FAST|MED|SLOW", 1, none), P ("rel", "RELEASE", 50, 3000, 202, true, "ms", none),
        E ("knee", "KNEE", "SOFT|HARD", 0, none), E ("type", "TYPE", "OLD|NEW", 1, none) }), pia2250Make);
}

} // namespace wing::dyn
