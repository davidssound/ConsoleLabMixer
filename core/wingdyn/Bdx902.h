// DS902 - BDX902 De-Esser (manual de la WING, 11.2). Codi i claus de la memòria real (models_seccions_dinamiques.snap).
// Aproximació: una banda dinàmica a FREQUENCY que baixa fins a RANGE. (L'original compara els aguts amb el senyal
// sencer: no depèn del nivell. Aquí sí.) MODE: HF = HF ONLY; FULL = tot el senyal.
#pragma once
#include "Common.h"

namespace wing::dyn {

inline bool bdx902Make (const FxRead& r, NativeCfg& n)
{
    n.nd = 1;
    NDyn& d = n.d[0];
    d.f = (float) r.num ("f", 5030); d.q = r.text ("mode") != "FULL" ? 0.9f : 0.5f; d.g = 0.0f;
    d.thr = -35.0f; d.ratio = (float) (1.0 + std::clamp (r.num ("range", 4), 0.0, 20.0) / 4.0); d.att = 2.0f; d.rel = 80.0f; d.above = true;
    mixGain (r, n);
    return true;
}

inline DynModel bdx902()
{
    return model ("DS902", "BDX902 De-Esser", "DE-ESSER", true, withMixGain ({
        P ("f", "FREQUENCY", 800, 8000, 5030, true, "Hz", none), P ("range", "RANGE", 0, 20, 4, false, "dB", none),
        E ("mode", "MODE", "HF|FULL", 0, none) }), bdx902Make);
}

} // namespace wing::dyn
