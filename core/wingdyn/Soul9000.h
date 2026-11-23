// 9000C - SOUL 9000 (manual de la WING, 11.2). Codi i claus de la memòria real (models_seccions_dinamiques.snap).
// Corba i atac mesurats amb l'UADx SSL E Channel Strip (vegeu soul9000Make).
#pragma once
#include "Common.h"

namespace wing::dyn {

inline bool soul9000Make (const FxRead& r, NativeCfg& n)
{
    // Corba mesurada amb l'UADx SSL E Channel Strip (compressor del 4000 E; ajust de corba amb error < 0,15 dB):
    // colze molt ample que s'estreny com més RATIO (36 dB a 1,6:1, 18 dB a Inf), una relació efectiva més baixa que la
    // nominal (5:1 fa 3,5:1; Inf fa 15:1) i el centre del colze que baixa amb la relació. THR = centre del colze a 5:1.
    // (L'SSL té guany de compensació automàtic; la WING no en diu res i no es fa.) PEAK: colze dur, relació nominal.
    const double ratio = std::max (1.0, r.num ("ratio", 2.8));
    const bool peak = r.flag ("peak", false);
    n.compOn = true;
    if (peak) { n.cRatio = (float) ratio; n.cKnee = 0.0f; n.cThr = (float) r.num ("thr", -10); }
    else
    {
        n.cRatio = (float) lerpTable ({ { 1.0, 1.0 }, { 1.6, 1.5 }, { 2.2, 2.0 }, { 2.8, 2.5 }, { 3.8, 3.0 }, { 5.0, 3.5 }, { 6.8, 4.0 },
                                        { 10.4, 5.0 }, { 17.6, 5.5 }, { 52.0, 8.0 }, { 100.0, 15.0 } }, ratio);
        n.cKnee = (float) lerpTable ({ { 1.0, 36.0 }, { 2.2, 36.0 }, { 2.8, 30.0 }, { 3.8, 26.0 }, { 5.0, 26.0 }, { 6.8, 22.0 }, { 10.4, 22.0 }, { 17.6, 18.0 } }, ratio);
        n.cThr = (float) (r.num ("thr", -10) + lerpTable ({ { 1.6, 10.0 }, { 2.2, 7.0 }, { 2.8, 3.5 }, { 3.8, 1.5 }, { 5.0, 0.0 }, { 6.8, -1.0 },
                                                             { 10.4, -1.5 }, { 17.6, -3.0 }, { 100.0, -4.0 } }, ratio));
    }
    n.cRel = (float) r.num ("rel", 399);
    // atac: depèn del programa, de 3 a 30 ms (l'SSL mesura 35-60 ms al 63 %); FAST: 3 ms (l'SSL: 2,3 ms)
    n.cAtt = r.flag ("fast", false) ? 3.0f : 30.0f;
    mixGain (r, n);
    return true;
}

inline DynModel soul9000()
{
    return model ("9000C", "SOUL 9000", "COMP", true, withMixGain ({
        P ("thr", "THR", -40, 10, -10, false, "dB", none), P ("ratio", "RATIO", 1, 20, 2.8, true, ":1", none),
        B ("fast", "FAST", false, none), P ("rel", "RELEASE", 10, 4000, 399, true, "ms", none), B ("peak", "PEAK", false, none) }), soul9000Make);
}

} // namespace wing::dyn
