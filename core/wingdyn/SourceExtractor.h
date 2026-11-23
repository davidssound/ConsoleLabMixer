// PSE - Source Extractor (manual de la WING, 11.2). Codi i claus de la memòria real (models_seccions_dinamiques.snap).
// Porta; DEPTH és l'atenuació. FAST i PEAK trien els temps (taula 11.33 del manual). També la fa servir el PSE/LA Combo.
#pragma once
#include "Common.h"

namespace wing::dyn {

inline void sourceExtractorGate (const FxRead& r, NativeCfg& n)
{
    n.gateOn = true; n.gMode = 3;
    n.gThr = (float) r.num ("thr", 0); n.gRange = (float) r.num ("depth", 12); n.gHold = 0.0f;
    const bool fast = r.flag ("fast", false), peak = r.flag ("peak", false);
    n.gAtt = peak ? 20.0f : (fast ? 100.0f : 200.0f);
    n.gRel = peak ? (fast ? 200.0f : 1000.0f) : (fast ? 100.0f : 200.0f);
}

inline bool sourceExtractorMake (const FxRead& r, NativeCfg& n)
{
    sourceExtractorGate (r, n);
    mixGain (r, n);
    return true;
}

inline DynModel sourceExtractor()
{
    return model ("PSE", "Source Extractor", "GATE", true, withMixGain ({
        P ("thr", "THRESHOLD", -80, 0, 0, false, "dB", none), P ("depth", "DEPTH", 0, 80, 12, false, "dB", none),
        B ("fast", "FAST", false, none), B ("peak", "PEAK", false, none) }), sourceExtractorMake);
}

} // namespace wing::dyn
