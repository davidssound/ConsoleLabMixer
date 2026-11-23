// LA - LA Leveler (manual de la WING, 11.2). Codi i claus de la memòria real (models_seccions_dinamiques.snap).
// So: wingdyn/Classic.h (mesurat amb l'UADx LA-2A Gray), el mateix que la secció LA del *VINTAGE*.
#pragma once
#include "Common.h"
#include "Classic.h"

namespace wing::dyn {

inline bool laMake (const FxRead& r, NativeCfg& n)
{
    laLeveler (r.num ("peak", 20), r.num ("ingain", 40), r.text ("mode") == "LIMIT", n);
    mixGain (r, n);
    return true;
}

inline DynModel la()
{
    return model ("LA", "LA Leveler", "COMP", true, withMixGain ({
        P ("ingain", "LA GAIN", 0, 100, 40, false, "", none), P ("peak", "PEAK REDUCTION", 0, 100, 20, false, "", none),
        E ("mode", "LIMIT/COMPRESS", "COMP|LIMIT", 0, none) }), laMake);
}

} // namespace wing::dyn
