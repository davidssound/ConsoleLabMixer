// 76LA - 76 Limiter Amp (manual de la WING, 11.2). Codi i claus de la memòria real (models_seccions_dinamiques.snap).
// So: wingdyn/Classic.h (mesurat amb l'UADx 1176LN), el mateix que la secció 76 del *VINTAGE*.
#pragma once
#include "Common.h"
#include "Classic.h"

namespace wing::dyn {

inline bool limiter76Make (const FxRead& r, NativeCfg& n)
{
    fet76 (r.num ("in", -30), r.num ("out", -27), r.num ("att", 2), r.num ("rel", 2), r.text ("ratio").empty() ? "8" : r.text ("ratio"), n);
    mixGain (r, n);
    return true;
}

inline DynModel limiter76()
{
    return model ("76LA", "76 Limiter Amp", "COMP", true, withMixGain ({
        P ("in", "INPUT", -48, 0, -30, false, "dB", none), P ("out", "OUTPUT", -48, 0, -27, false, "dB", none),
        P ("att", "ATTACK", 1, 7, 2, false, "", none), P ("rel", "RELEASE", 1, 7, 2, false, "", none),
        E ("ratio", "RATIO", "4|8|12|20|ALL", 1, none) }), limiter76Make);
}

} // namespace wing::dyn
