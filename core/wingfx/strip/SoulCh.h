// *SOUL* - SOUL Channel (manual de la WING, capítol 11)
// Processador propi: gate, l'EQ de la SOUL (eq/Soul.h) i compressor.
#pragma once
#include "../Common.h"
#include "../eq/Soul.h"

namespace wing::fx {

inline bool soulChNative (const FxRead& r, NativeCfg& n)
{
    n.gateOn = r.flag ("g_on", false); n.gThr = (float) r.num ("g_thr", -35); n.gRange = (float) r.num ("g_range", 40);
    n.gHold = (float) r.num ("g_hld", 50); n.gRel = (float) r.num ("g_rel", 800);
    n.eqOn = r.flag ("eq_on", false); n.eqMix = (float) (r.num ("mix", 100) / 100.0); soulEq (r, n);
    n.compOn = r.flag ("d_on", false); n.cThr = (float) r.num ("d_thr", -10); n.cRatio = (float) r.num ("d_ratio", 2.8);
    n.cAtt = r.flag ("d_fast", false) ? 1.0f : 10.0f; n.cRel = (float) r.num ("d_rel", 400);
    return true;
}

inline FxModel soulChannel()
{
    return withExtra (nativeModel ("*SOUL*", "SOUL Channel", "STRIP", join ({
        B ("g_on", "GATE", false, none), P ("g_thr", "GATE THR", -80, 0, -35, false, "dB", none), P ("g_range", "GATE RANGE", 0, 80, 40, false, "dB", none),
        P ("g_hld", "GATE HOLD", 0, 4000, 51, true, "ms", none), P ("g_rel", "GATE REL", 10, 4000, 806, true, "ms", none), B ("eq_on", "EQ", false, none),
        P ("lg", "LF GAIN", -15, 15, 0, false, "dB", none), P ("lmg", "LMF GAIN", -15, 15, 0, false, "dB", none),
        P ("hmg", "HMF GAIN", -15, 15, 0, false, "dB", none), P ("hg", "HF GAIN", -15, 15, 0, false, "dB", none) }, {
        B ("d_on", "COMP", false, none), P ("d_thr", "COMP THR", -40, 10, -10, false, "dB", none), P ("d_ratio", "RATIO", 1, 20, 2.8, true, ":1", none),
        P ("d_rel", "RELEASE", 10, 4000, 400, true, "ms", none) }),
        soulChNative),
        // Extra: els paràmetres dels models que formen l'strip (manual, 11.3) que no són a la llista. Rangs i noms
        // d'aquests models; els que porten direct els llegeix el processador d'aquí.
        {
        B ("g_fast", "GATE FAST", false, none),
        E ("g_mode", "GATE MODE", "GATE|EXP", 0, none),
        direct (P ("lf", "LF FREQ", 0, 10, 2, false, "", none)),
        direct (P ("lmf", "LMF FREQ", 0, 10, 6, false, "", none)),
        direct (B ("lmf3", "LMF /3", true, none)),
        direct (P ("lmq", "LMF Q", 0, 10, 5, false, "", none)),
        direct (P ("hmf", "HMF FREQ", 0, 10, 3, false, "", none)),
        direct (B ("hmf3", "HMF x3", false, none)),
        direct (P ("hmq", "HMF Q", 0, 10, 5, false, "", none)),
        direct (P ("hf", "HF FREQ", 0, 10, 8, false, "", none)),
        direct (P ("mix", "EQ MIX", 0, 200, 100, false, "%", none)),
        direct (B ("d_fast", "COMP FAST", false, none)),
        B ("d_peak", "COMP PEAK", false, none) });
}

} // namespace wing::fx
