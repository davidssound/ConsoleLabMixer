// CMB - PSE/LA Combo (manual de la WING, 11.2). Codi i claus de la memòria real (models_seccions_dinamiques.snap).
// El Source Extractor (porta) i el LA Leveler, un darrere l'altre.
#pragma once
#include "Common.h"
#include "Classic.h"
#include "SourceExtractor.h"

namespace wing::dyn {

inline bool pseLaMake (const FxRead& r, NativeCfg& n)
{
    sourceExtractorGate (r, n);
    laLeveler (r.num ("cpeak", 0), r.num ("ingain", 40), r.text ("cmode") == "LIMIT", n);
    mixGain (r, n);
    return true;
}

inline DynModel pseLa()
{
    return model ("CMB", "PSE/LA Combo", "COMP", true, withMixGain ({
        P ("thr", "THRESHOLD", -80, 0, -36, false, "dB", none), P ("depth", "DEPTH", 0, 80, 12, false, "dB", none),
        B ("fast", "FAST", false, none), B ("peak", "PEAK", false, none),
        P ("ingain", "LA GAIN", 0, 100, 40, false, "", none), P ("cpeak", "PEAK REDUCTION", 0, 100, 0, false, "", none),
        E ("cmode", "LIMIT/COMPRESS", "COMP|LIMIT", 0, none) }), pseLaMake);
}

} // namespace wing::dyn
