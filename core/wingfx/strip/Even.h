// *EVEN* - EVEN Channel (manual de la WING, capítol 11)
// Processador propi: gate, l'EQ de l'E88 (eq/E88.h), compressor i limitador.
#pragma once
#include "../Common.h"
#include "../eq/E88.h"

namespace wing::fx {

inline bool evenNative (const FxRead& r, NativeCfg& n)
{
    n.gateOn = r.flag ("g_on", false); n.gThr = (float) r.num ("g_thr", -35); n.gRange = (float) r.num ("g_range", 60); n.gRel = (float) r.num ("g_rel", 350);
    n.eqOn = r.flag ("eq_on", false); n.eqMix = (float) (r.num ("mix", 100) / 100.0); e88Eq (r, n);
    n.compOn = r.flag ("d_con", false); n.cThr = (float) r.num ("d_cthr", -15); n.cRatio = (float) r.num ("d_ratio", 3);
    n.cAtt = r.flag ("d_cfast", false) ? 1.0f : 15.0f; n.cRel = 400; n.cGain = (float) r.num ("d_gain", 0);
    n.limOn = r.flag ("d_lon", false); n.lCeil = (float) r.num ("d_lthr", -5); n.lRel = 100;
    return true;
}

inline FxModel even()
{
    return withExtra (nativeModel ("*EVEN*", "EVEN Channel", "STRIP", join ({
        B ("g_on", "GATE", false, none), P ("g_thr", "GATE THR", -80, 0, -35, false, "dB", none), P ("g_range", "GATE RANGE", 0, 80, 60, false, "dB", none),
        P ("g_rel", "GATE REL", 10, 4000, 355, true, "ms", none), B ("eq_on", "EQ", false, none),
        P ("lg", "LF GAIN", -15, 15, 0, false, "dB", none), P ("lmg", "LMF GAIN", -15, 15, 0, false, "dB", none),
        P ("hmg", "HMF GAIN", -15, 15, 0, false, "dB", none), P ("hg", "HF GAIN", -15, 15, 0, false, "dB", none) }, {
        B ("d_con", "COMP", false, none), P ("d_cthr", "COMP THR", -40, 0, -15, false, "dB", none), P ("d_ratio", "RATIO", 1, 20, 3, true, ":1", none),
        B ("d_lon", "LIMIT", false, none), P ("d_lthr", "LIMIT THR", -20, 0, -5, false, "dB", none), P ("d_gain", "GAIN", -10, 20, 0, false, "dB", none) }),
        evenNative),
        // Extra: els paràmetres dels models que formen l'strip (manual, 11.3) que no són a la llista. Rangs i noms
        // d'aquests models; els que porten direct els llegeix el processador d'aquí.
        {
        P ("g_hyst", "GATE HYSTERESIS", 0, 20, 6, false, "dB", none),
        B ("g_fast", "GATE FAST", false, none),
        B ("g_m40", "GATE -40", false, none),
        direct (P ("lf", "LF FREQ", 0, 10, 2, false, "", none)),
        direct (E ("lq", "LF Q", "LOW|HIGH", 0, none)),
        direct (E ("lt", "LF TYPE", "SHELV|BELL", 0, none)),
        direct (P ("lmf", "LMF FREQ", 0, 10, 3, false, "", none)),
        direct (P ("lmq", "LMF Q", 0, 10, 5, false, "", none)),
        direct (P ("hmf", "HMF FREQ", 0, 10, 5, false, "", none)),
        direct (P ("hmq", "HMF Q", 0, 10, 5, false, "", none)),
        direct (P ("hf", "HF FREQ", 0, 10, 7, false, "", none)),
        direct (E ("hq", "HF Q", "LOW|HIGH", 0, none)),
        direct (E ("ht", "HF TYPE", "SHELV|BELL", 0, none)),
        direct (P ("mix", "EQ MIX", 0, 200, 100, false, "%", none)),
        H ("d_lrec", "LIM REC", 40, 1600, 400, true, "ms", "A1|A2", 0, none),
        B ("d_lfast", "LIM FAST", false, none),
        H ("d_crec", "COMP REC", 40, 1600, 400, true, "ms", "A1|A2", 0, none),
        direct (B ("d_cfast", "COMP FAST", false, none)) });
}

} // namespace wing::fx
