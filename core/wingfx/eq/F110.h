// F110 - Fortissimo 110 (EQ) (manual de la WING, capítol 11)
// Processador propi: prestatges (LF/HF, menús) i dos mitjos paramètrics; shv i peq engeguen cada secció.
#pragma once
#include "../Common.h"

namespace wing::fx {

inline bool f110Native (const FxRead& r, NativeCfg& n)
{
    n.eqOn = true;
    n.eqMix = (float) (r.num ("mix", 100) / 100.0);
    n.outDb = (float) r.num ("g", 0);
    if (r.flag ("shv", true)) addBand (n, kLShv, parseHz (r.text ("lf").empty() ? "56" : r.text ("lf")), r.num ("lg", 0), 0.7);
    if (r.flag ("peq", true))
    {
        addBand (n, kPEQ, knobHz (r.num ("lmf", 7), 40, 4000), r.num ("lmg", 0), knobQ (r.num ("lmq", 5)));
        addBand (n, kPEQ, knobHz (r.num ("hmf", 3), 600, 18000), r.num ("hmg", 0), knobQ (r.num ("hmq", 5)));
    }
    if (r.flag ("shv", true)) addBand (n, kHShv, parseHz (r.text ("hf").empty() ? "10k" : r.text ("hf")), r.num ("hg", 0), 0.7);
    return true;
}

inline FxModel f110()
{
    return withExtra (nativeModel ("F110", "Fortissimo 110 (EQ)", "EQ", {
        E ("lf", "LF FREQ", "33|56|95|160|270|460", 1, none), P ("lg", "LF GAIN", -18, 18, 0, false, "dB", none),
        P ("lmg", "LMF GAIN", -18, 18, 0, false, "dB", none), P ("lmf", "LMF FREQ", 0, 10, 7, false, "", none), P ("lmq", "LMF Q", 0, 10, 5, false, "", none),
        P ("hmg", "HMF GAIN", -18, 18, 0, false, "dB", none), P ("hmf", "HMF FREQ", 0, 10, 3, false, "", none), P ("hmq", "HMF Q", 0, 10, 5, false, "", none),
        E ("hf", "HF FREQ", "3k3|4k7|6k8|10k|15k", 3, none), P ("hg", "HF GAIN", -18, 18, 0, false, "dB", none),
        P ("g", "GAIN", -12, 12, 0, false, "dB", none), P ("mix", "MIX", 0, 200, 100, false, "%", none) }, f110Native),
        // Extra (noms del manual): PEQ IN i SHEQ IN (es llegeixen), i els x3 de les campanes (encara no s'emulen).
        {
        direct (B ("peq", "PEQ IN", true, none)),
        direct (B ("shv", "SHEQ IN", true, none)),
        B ("lmf3", "LMF x3", false, none),
        B ("hmf3", "HMF x3", false, none) });
}

} // namespace wing::fx
