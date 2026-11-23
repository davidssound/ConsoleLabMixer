// DEQ - Dynamic EQ (manual de la WING, 11.2). Codi i claus de la memòria real (models_seccions_dinamiques.snap).
// Una banda d'EQ dinàmica (com la Triple DEQ): GAIN negatiu + ABOVE (mode "high") = compressor de banda; "low" = per sota del llindar.
// FILTER (manual): BP = campana; LP6/LP12 = prestatge de greus (6 o 12 dB/oct); HP6/HP12 = d'aguts; OFF = plana (tot el senyal).
#pragma once
#include "Common.h"

namespace wing::dyn {

// FILTER: "BP", "LP6", "LP12", "HP6", "HP12", "OFF"
inline void deqFilter (const std::string& t, NDyn& d)
{
    d.type = t.rfind ("LP", 0) == 0 ? 1 : t.rfind ("HP", 0) == 0 ? 2 : t == "OFF" ? 3 : 0;
    d.slope = t.find ("12") != std::string::npos ? 12 : 6;
}

inline bool dynEqMake (const FxRead& r, NativeCfg& n)
{
    n.nd = 1;
    NDyn& d = n.d[0];
    d.thr = (float) r.num ("thr", -20); d.ratio = (float) std::max (1.0, r.num ("ratio", 2));
    d.att = (float) r.num ("att", 50); d.rel = (float) r.num ("rel", 300);
    d.g = (float) r.num ("g", 0); d.f = (float) r.num ("f", 1000); d.q = (float) r.num ("q", 1);
    d.above = r.text ("mode") != "low";
    deqFilter (r.text ("filt"), d);
    mixGain (r, n);
    return true;
}

inline DynModel dynEq()
{
    return model ("DEQ", "Dynamic EQ", "EQ", true, withMixGain ({
        P ("thr", "THR", -60, 0, -20, false, "dB", none), P ("ratio", "RATIO", 1, 10, 2, true, "", none),
        P ("att", "ATTACK", 0.5, 200, 50, true, "ms", none), P ("rel", "RELEASE", 4, 4000, 300, true, "ms", none),
        P ("g", "GAIN", -15, 15, 0, false, "dB", none), P ("f", "FREQ", 20, 20000, 1000, true, "Hz", none),
        P ("q", "Q", 0.3, 10, 1, true, "", none), E ("filt", "FILTER", "BP|LP6|LP12|HP6|HP12|OFF", 0, none), E ("mode", "MODE", "high|low", 0, none) }), dynEqMake);
}

} // namespace wing::dyn
