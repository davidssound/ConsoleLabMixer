// SBUS - SOUL Bus Comp (manual de la WING, 11.2). Codi i claus de la memòria real (models_seccions_dinamiques.snap).
// Compressor de bus (SSL G). Colze gairebé dur i relació nominal, com l'UADx SSL G Bus Compressor mesurat.
// RELEASE a la memòria: "AUTO" o els segons com a text ("0.1", "1.6").
#pragma once
#include "Common.h"

namespace wing::dyn {

inline bool soulBusMake (const FxRead& r, NativeCfg& n)
{
    n.compOn = true;
    n.cThr = (float) r.num ("thr", -12); n.cRatio = (float) std::max (1.0, r.num ("ratio", 3)); n.cKnee = 2.0f;
    n.cAtt = (float) std::max (0.05, r.num ("att", 10));
    // RELEASE mesurat amb l'UADx SSL G Bus Compressor: el temps al 63 % és molt més curt que el valor (0,1 s -> 80 ms,
    // 0,6 s -> 225 ms, 1,2 s -> 413 ms). AUTO: amb un to sostingut torna a poc a poc (1,2 s al 63 %, 2,3 s al 90 %);
    // la reducció curta (transitoris) torna de pressa.
    const std::string rel = r.text ("rel");
    if (rel.empty() || rel == "AUTO") { n.cRel = 80.0f; n.cSplit = 0.9f; n.cRel2 = 1500.0f; }     // (split: la part lenta)
    else n.cRel = (float) lerpTable ({ { 0.1, 80.0 }, { 0.3, 117.0 }, { 0.6, 225.0 }, { 1.2, 413.0 }, { 1.6, 540.0 } }, std::max (0.05, std::atof (rel.c_str())));
    mixGain (r, n);
    return true;
}

inline DynModel soulBus()
{
    return model ("SBUS", "SOUL Bus Comp", "COMP", true, withMixGain ({
        P ("thr", "THRESHOLD", -40, 0, -12, false, "dB", none), P ("ratio", "RATIO", 1.5, 10, 3, true, ":1", none),
        P ("att", "ATTACK", 0.1, 30, 10, true, "ms", none), H ("rel", "RELEASE", 0.1, 1.6, 0.6, true, "s", "AUTO", 0, none) }), soulBusMake);
}

} // namespace wing::dyn
