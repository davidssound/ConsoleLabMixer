// DEQ3 - Triple DEQ (manual de la WING, capítol 11)
// Processador propi: 3 bandes d'EQ dinàmica (llindar, relació, guany, freqüència, Q, atac i alliberament).
// Claus: 1-thr, 1-ratio... (banda 1), 2-..., 3-...; <n>-mode = "low" fa que actuï per sota del llindar.
#pragma once
#include "../Common.h"

namespace wing::fx {

inline bool deq3Native (const FxRead& r, NativeCfg& n)
{
    n.nd = 3;
    for (int k = 0; k < 3; ++k)
    {
        const std::string p = std::to_string (k + 1) + "-";
        NDyn& d = n.d[(size_t) k];
        d.thr = (float) r.num (p + "thr", -20); d.ratio = (float) std::max (1.0, r.num (p + "ratio", 2));
        d.att = (float) r.num (p + "att", 50); d.rel = (float) r.num (p + "rel", 300);
        d.g = (float) r.num (p + "g", 0); d.f = (float) r.num (p + "f", 1000); d.q = (float) r.num (p + "q", 1);
        d.above = r.text (p + "mode") != "low";
    }
    return true;
}

inline FxModel deq3()
{
    std::vector<FxP> p;
    static const char* keys[3][6] = { { "1-thr", "1-ratio", "1-g", "1-f", "1-q", "1-rel" }, { "2-thr", "2-ratio", "2-g", "2-f", "2-q", "2-rel" },
                                      { "3-thr", "3-ratio", "3-g", "3-f", "3-q", "3-rel" } };
    const double fdef[3] = { 150, 800, 4000 };
    for (int b = 0; b < 3; ++b)
    {
        p.push_back (P (keys[b][0], "THR", -60, 0, -20, false, "dB", none));
        p.push_back (P (keys[b][1], "RATIO", 1, 10, 2, true, "", none));
        p.push_back (P (keys[b][2], "GAIN", -15, 15, 0, false, "dB", none));
        p.push_back (P (keys[b][3], "FREQ", 20, 20000, fdef[b], true, "Hz", none));
        p.push_back (P (keys[b][4], "Q", 0.3, 10, 1, true, "", none));
        p.push_back (P (keys[b][5], "RELEASE", 4, 4000, 300, true, "ms", none));
    }
    return withExtra (nativeModel ("DEQ3", "Triple DEQ", "EQ", p, deq3Native),
        // Extra: ATTACK, FILTER i MODE (ABOVE/BELOW) de cada banda, amb els rangs i les opcions de la Dynamic EQ dels canals
        // (wingdyn/DynEq.h). Encara no s'emulen.
        {
        P ("1-att", "1 ATTACK", 0.5, 200, 50, true, "ms", none),
        E ("1-filt", "1 FILTER", "BP|LP6|LP12|HP6|HP12|OFF", 0, none),
        E ("1-mode", "1 MODE", "high|low", 0, none),
        P ("2-att", "2 ATTACK", 0.5, 200, 50, true, "ms", none),
        E ("2-filt", "2 FILTER", "BP|LP6|LP12|HP6|HP12|OFF", 0, none),
        E ("2-mode", "2 MODE", "high|low", 0, none),
        P ("3-att", "3 ATTACK", 0.5, 200, 50, true, "ms", none),
        E ("3-filt", "3 FILTER", "BP|LP6|LP12|HP6|HP12|OFF", 0, none),
        E ("3-mode", "3 MODE", "high|low", 0, none) });
}

} // namespace wing::fx
