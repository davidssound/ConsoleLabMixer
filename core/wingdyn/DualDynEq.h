// DEQ2 - Dual Dynamic EQ (manual de la WING, 11.2). Codi i claus de la memòria real (models_seccions_dinamiques.snap).
// Dues bandes d'EQ dinàmica (com la Triple DEQ): GAIN negatiu + ABOVE (mode "high") = compressor de banda; "low" = per sota del llindar.
// FILTER (manual): BP = campana; LP6/LP12 = prestatge de greus (6 o 12 dB/oct); HP6/HP12 = d'aguts; OFF = plana (tot el senyal).
#pragma once
#include "Common.h"
#include "DynEq.h"

namespace wing::dyn {

inline bool dualDynEqMake (const FxRead& r, NativeCfg& n)
{
    n.nd = 2;
    for (int k = 0; k < 2; ++k)
    {
        const std::string p = std::to_string (k + 1) + "-";
        NDyn& d = n.d[(size_t) k];
        d.thr = (float) r.num (p + "thr", -20); d.ratio = (float) std::max (1.0, r.num (p + "ratio", 2));
        d.att = (float) r.num (p + "att", 50); d.rel = (float) r.num (p + "rel", 300);
        d.g = (float) r.num (p + "g", 0); d.f = (float) r.num (p + "f", k == 0 ? 200 : 3000); d.q = (float) r.num (p + "q", 1);
        d.above = r.text (p + "mode") != "low";
        deqFilter (r.text (p + "filt"), d);
    }
    mixGain (r, n);
    return true;
}

inline DynModel dualDynEq()
{
    return model ("DEQ2", "Dual Dynamic EQ", "EQ", true, withMixGain ({
        P ("1-thr", "1 THR", -60, 0, -20, false, "dB", none), P ("1-ratio", "1 RATIO", 1, 10, 2, true, "", none),
        P ("1-att", "1 ATTACK", 0.5, 200, 50, true, "ms", none), P ("1-rel", "1 RELEASE", 4, 4000, 300, true, "ms", none),
        P ("1-g", "1 GAIN", -15, 15, 0, false, "dB", none), P ("1-f", "1 FREQ", 20, 20000, 200, true, "Hz", none),
        P ("1-q", "1 Q", 0.3, 10, 1, true, "", none), E ("1-filt", "1 FILTER", "BP|LP6|LP12|HP6|HP12|OFF", 0, none), E ("1-mode", "1 MODE", "high|low", 0, none),
        P ("2-thr", "2 THR", -60, 0, -20, false, "dB", none), P ("2-ratio", "2 RATIO", 1, 10, 2, true, "", none),
        P ("2-att", "2 ATTACK", 0.5, 200, 50, true, "ms", none), P ("2-rel", "2 RELEASE", 4, 4000, 300, true, "ms", none),
        P ("2-g", "2 GAIN", -15, 15, 0, false, "dB", none), P ("2-f", "2 FREQ", 20, 20000, 3000, true, "Hz", none),
        P ("2-q", "2 Q", 0.3, 10, 1, true, "", none), E ("2-filt", "2 FILTER", "BP|LP6|LP12|HP6|HP12|OFF", 0, none), E ("2-mode", "2 MODE", "high|low", 0, none) }), dualDynEqMake);
}

} // namespace wing::dyn
