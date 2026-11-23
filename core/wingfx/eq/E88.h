// E88 - Even 88-Formant (EQ) (manual de la WING, capítol 11)
// Processador propi: 4 bandes; els extrems poden ser prestatge o campana (LF TYPE, HF TYPE).
// e88Eq() també la fa servir *EVEN* (strip/Even.h).
#pragma once
#include "../Common.h"

namespace wing::fx {

inline void e88Eq (const FxRead& r, NativeCfg& n)
{
    addBand (n, r.text ("lt") == "BELL" ? kPEQ : kLShv, knobHz (r.num ("lf", 2), 33, 440), r.num ("lg", 0), r.text ("lq") == "HIGH" ? 1.4 : 0.7);
    addBand (n, kPEQ, knobHz (r.num ("lmf", 3), 120, 2000), r.num ("lmg", 0), knobQ (r.num ("lmq", 5)));
    addBand (n, kPEQ, knobHz (r.num ("hmf", 5), 800, 10000), r.num ("hmg", 0), knobQ (r.num ("hmq", 5)));
    addBand (n, r.text ("ht") == "BELL" ? kPEQ : kHShv, knobHz (r.num ("hf", 7), 3000, 16000), r.num ("hg", 0), r.text ("hq") == "HIGH" ? 1.4 : 0.7);
}

inline bool e88Native (const FxRead& r, NativeCfg& n)
{
    n.eqOn = true;
    n.eqMix = (float) (r.num ("mix", 100) / 100.0);
    e88Eq (r, n);
    return true;
}

inline FxModel e88()
{
    return withExtra (nativeModel ("E88", "Even 88-Formant (EQ)", "EQ", {
        P ("lg", "LF GAIN", -15, 15, 0, false, "dB", none), P ("lf", "LF FREQ", 0, 10, 2, false, "", none), E ("lt", "LF TYPE", "SHELV|BELL", 0, none),
        P ("lmg", "LMF GAIN", -15, 15, 0, false, "dB", none), P ("lmf", "LMF FREQ", 0, 10, 3, false, "", none), P ("lmq", "LMF Q", 0, 10, 5, false, "", none),
        P ("hmg", "HMF GAIN", -15, 15, 0, false, "dB", none), P ("hmf", "HMF FREQ", 0, 10, 5, false, "", none), P ("hmq", "HMF Q", 0, 10, 5, false, "", none),
        P ("hg", "HF GAIN", -15, 15, 0, false, "dB", none), P ("hf", "HF FREQ", 0, 10, 7, false, "", none), E ("ht", "HF TYPE", "SHELV|BELL", 0, none),
        P ("mix", "MIX", 0, 200, 100, false, "%", none) }, e88Native),
        // Extra: lq i hq (HI-Q al manual: Q 0,7 o 2,0; aquí 0,7 i 1,4). A la memòria només s'hi ha vist LOW; HIGH és el que llegeix el codi.
        {
        direct (E ("lq", "LF Q", "LOW|HIGH", 0, none)),
        direct (E ("hq", "HF Q", "LOW|HIGH", 0, none)) });
}

} // namespace wing::fx
