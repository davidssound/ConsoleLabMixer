// E84 - Even 84 (EQ) (manual de la WING, capítol 11)
// Processador propi: 3 bandes amb freqüències fixes (menús). e84Eq() també la fa servir *BUS* (strip/Bus.h).
#pragma once
#include "../Common.h"

namespace wing::fx {

inline void e84Eq (const FxRead& r, NativeCfg& n)
{
    // Formes mesurades amb el Waves Scheps 73 (Neve 1073, els mateixos circuits que el 1084; error < 0,5 dB): el prestatge
    // de greus "a 110 Hz" fa la meitat del guany a 2,4 vegades la freqüència i té el sobrepic contrari (Q 0,9); el
    // d'aguts "a 12 kHz" és molt ample (centre a un quart de la freqüència, Q 0,6); la campana de mitjos, molt ampla (Q 0,4).
    // (MF Q HIGH no s'ha mesurat.)
    addBand (n, kLShv, 2.4 * parseHz (r.text ("lf").empty() ? "35" : r.text ("lf")), 0.94 * r.num ("lg", 0), 0.9);
    addBand (n, kPEQ, parseHz (r.text ("mf").empty() ? "1k6" : r.text ("mf")), r.num ("mg", 0), r.text ("mq") == "HIGH" ? 2.0 : 0.4);
    addBand (n, kHShv, 0.25 * parseHz (r.text ("hf").empty() ? "16k" : r.text ("hf")), 0.94 * r.num ("hg", 0), 0.6);
}

inline bool e84Native (const FxRead& r, NativeCfg& n)
{
    n.eqOn = true;
    n.eqMix = (float) (r.num ("mix", 100) / 100.0);
    e84Eq (r, n);
    n.outDb = (float) r.num ("g", 0);
    return true;
}

inline FxModel e84()
{
    return nativeModel ("E84", "Even 84 (EQ)", "EQ", {
        P ("lg", "LF GAIN", -16, 16, 0, false, "dB", none), E ("lf", "LF FREQ", "35|60|110|220", 0, none),
        P ("mg", "MF GAIN", -18, 18, 0, false, "dB", none), E ("mf", "MF FREQ", "360|700|1k6|3k2|4k8|7k2", 2, none), E ("mq", "MF Q", "LOW|HIGH", 0, none),
        P ("hg", "HF GAIN", -16, 16, 0, false, "dB", none), E ("hf", "HF FREQ", "10k|12k|16k", 2, none),
        P ("g", "GAIN", -12, 12, 0, false, "dB", none), P ("mix", "MIX", 0, 200, 100, false, "%", none) }, e84Native);
}

} // namespace wing::fx
