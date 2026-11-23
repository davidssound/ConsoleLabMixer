// *BUS* - Bus Channel (manual de la WING, capítol 11)
// Processador propi: l'EQ de l'E84 (eq/E84.h) i un compressor de bus.
#pragma once
#include "../Common.h"
#include "../eq/E84.h"

namespace wing::fx {

inline bool busNative (const FxRead& r, NativeCfg& n)
{
    n.eqOn = r.flag ("eq_on", false); n.eqMix = (float) (r.num ("mix", 100) / 100.0); e84Eq (r, n); n.outDb = (float) r.num ("g", 0);
    n.compOn = r.flag ("d_on", false); n.cThr = (float) r.num ("d_thr", -12); n.cRatio = (float) r.num ("d_ratio", 3);
    n.cAtt = (float) r.num ("d_att", 10); n.cRel = r.text ("d_rel") == "AUTO" ? 300.0f : (float) r.num ("d_rel", 300); n.cGain = (float) r.num ("d_gain", 0);
    return true;
}

inline FxModel busChannel()
{
    return withExtra (nativeModel ("*BUS*", "Bus Channel", "STRIP", {
        B ("eq_on", "EQ", false, none), P ("lg", "LF GAIN", -16, 16, 0, false, "dB", none), P ("mg", "MF GAIN", -18, 18, 0, false, "dB", none),
        P ("hg", "HF GAIN", -16, 16, 0, false, "dB", none), B ("d_on", "COMP", false, none), P ("d_thr", "COMP THR", -40, 0, -12, false, "dB", none),
        P ("d_ratio", "RATIO", 1, 10, 3, true, ":1", none), P ("d_att", "ATTACK", 0.1, 30, 10, true, "ms", none),
        P ("d_gain", "MAKE-UP", -10, 20, 0, false, "dB", none) },
        busNative),
        // Extra: els paràmetres dels models que formen l'strip (manual, 11.3) que no són a la llista. Rangs i noms
        // d'aquests models; els que porten direct els llegeix el processador d'aquí.
        {
        P ("w_drv", "WARMTH DRIVE", 0, 100, 33, false, "", none),
        P ("w_hrm", "WARMTH HARMONICS", -100, 100, 0, false, "", none),
        P ("w_col", "WARMTH COLOR", -100, 100, 0, false, "", none),
        P ("w_trim", "WARMTH TRIM", -18, 18, 0, false, "dB", none),
        P ("w_mix", "WARMTH MIX", 0, 100, 100, false, "%", none),
        B ("w_on", "WARMTH", false, none),
        direct (P ("g", "GAIN", -12, 12, 0, false, "dB", none)),
        direct (E ("lf", "LF FREQ", "35|60|110|220", 0, none)),
        direct (E ("mf", "MF FREQ", "360|700|1k6|3k2|4k8|7k2", 2, none)),
        direct (E ("mq", "MF Q", "LOW|HIGH", 0, none)),
        direct (E ("hf", "HF FREQ", "10k|12k|16k", 2, none)),
        direct (P ("mix", "EQ MIX", 0, 200, 100, false, "%", none)),
        direct (H ("d_rel", "COMP RELEASE", 0.1, 1.6, 0.6, true, "s", "AUTO", 0, none)) });
}

} // namespace wing::fx
