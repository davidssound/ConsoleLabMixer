// SOUL - SOUL Analog (EQ) (manual de la WING, capítol 11)
// Processador propi: 4 bandes (prestatge de greus, dos mitjos paramètrics, prestatge d'aguts).
// Les freqüències i la Q són potenciòmetres de 0 a 10 (knobHz, knobQ). soulEq() també la fa servir *SOUL* (strip/SoulCh.h).
#pragma once
#include "../Common.h"

namespace wing::fx {

inline void soulEq (const FxRead& r, NativeCfg& n)
{
    // Prestatges mesurats amb l'UADx SSL E Channel Strip (error < 0,4 dB): el de greus "a 200 Hz" és un prestatge a 1,2
    // vegades la freqüència amb Q 0,45; el d'aguts "a 8 kHz" és molt ample: a 0,28 vegades la freqüència, Q 0,5.
    // (Els mitjos no: amb les mesures per octaves, el guany i la Q d'una campana estreta no es poden separar.)
    addBand (n, kLShv, 1.2 * knobHz (r.num ("lf", 2), 30, 450), r.num ("lg", 0), 0.45);
    addBand (n, kPEQ, knobHz (r.num ("lmf", 6), 200, 2500) / (r.flag ("lmf3", false) ? 3.0f : 1.0f), r.num ("lmg", 0), knobQ (r.num ("lmq", 5)));
    addBand (n, kPEQ, knobHz (r.num ("hmf", 3), 600, 7000) * (r.flag ("hmf3", false) ? 3.0f : 1.0f), r.num ("hmg", 0), knobQ (r.num ("hmq", 5)));
    addBand (n, kHShv, 0.28 * knobHz (r.num ("hf", 8), 1500, 16000), r.num ("hg", 0), 0.5);
}

inline bool soulNative (const FxRead& r, NativeCfg& n)
{
    n.eqOn = true;
    n.eqMix = (float) (r.num ("mix", 100) / 100.0);
    soulEq (r, n);
    return true;
}

inline FxModel soul()
{
    return nativeModel ("SOUL", "SOUL Analog (EQ)", "EQ", {
        P ("lg", "LF GAIN", -15, 15, 0, false, "dB", none), P ("lf", "LF FREQ", 0, 10, 2, false, "", none),
        P ("lmg", "LMF GAIN", -15, 15, 0, false, "dB", none), P ("lmf", "LMF FREQ", 0, 10, 6, false, "", none), P ("lmq", "LMF Q", 0, 10, 5, false, "", none),
        B ("lmf3", "LMF /3", true, none),
        P ("hmg", "HMF GAIN", -15, 15, 0, false, "dB", none), P ("hmf", "HMF FREQ", 0, 10, 3, false, "", none), P ("hmq", "HMF Q", 0, 10, 5, false, "", none),
        B ("hmf3", "HMF x3", false, none),
        P ("hg", "HF GAIN", -15, 15, 0, false, "dB", none), P ("hf", "HF FREQ", 0, 10, 8, false, "", none),
        P ("mix", "MIX", 0, 200, 100, false, "%", none) }, soulNative);
}

} // namespace wing::fx
