// *VINTAGE* - Vintage Channel (manual de la WING, capítol 11)
// Processador propi: EQ tipus Pultec (EQ1), compressor tipus 1176 i, després, un nivellador tipus LA-2A.
// El 1176 i el LA-2A estan ajustats amb mesures dels UADx 1176LN Rev E i LA-2A Gray (fxprobe, novembre de 2026),
// suposant que els controls de la WING van en la mateixa escala que els dels plugins.
// Cada secció només sona si té l'interruptor engegat (eq1, d_on, l_on): per explorar-ne un paràmetre, engega-la.
#pragma once
#include "../Common.h"
#include "../eq/Pulsar.h"
#include "../../wingdyn/Classic.h"

namespace wing::fx {

inline bool vintageNative (const FxRead& r, NativeCfg& n)
{
    if (r.flag ("eq1", false))                                   // l'EQ1 del Pultec (eq/Pulsar.h)
    {
        n.eqOn = true;
        pultecEq (r, n);
    }
    if (r.flag ("d_on", false))                                  // 1176 (wingdyn/Classic.h: el mateix que el 76 Limiter Amp)
        fet76 (r.num ("d_in", -30), r.num ("d_out", -27), r.num ("d_att", 2), r.num ("d_rel", 2), r.text ("d_ratio"), n);
    if (r.flag ("l_on", false))                                  // LA-2A, després de l'1176 (el mateix que el LA Leveler)
        laLeveler (r.num ("l_peak", 20), r.num ("l_ingain", 40), r.text ("l_mode") == "LIMIT", n);
    return true;
}

inline FxModel vintage()
{
    return withExtra (nativeModel ("*VINTAGE*", "Vintage Channel", "STRIP", {
        B ("d_on", "1176 COMP", false, none), P ("d_in", "INPUT", -48, 0, -30, false, "dB", none), P ("d_out", "OUTPUT", -48, 0, -27, false, "dB", none),
        P ("d_att", "ATTACK", 1, 7, 2, false, "", none), P ("d_rel", "RELEASE", 1, 7, 2, false, "", none), E ("d_ratio", "RATIO", "4|8|12|20|ALL", 1, none),
        B ("eq1", "EQ1", false, none), P ("1lb", "LO BOOST", 0, 10, 0, false, "", none), P ("1latt", "LO ATTEN", 0, 10, 0, false, "", none),
        P ("1hb", "HI BOOST", 0, 10, 0, false, "", none), P ("1hatt", "HI ATTEN", 0, 10, 0, false, "", none),
        B ("l_on", "LA LEVELER", false, none), P ("l_ingain", "LA GAIN", 0, 100, 40, false, "", none), P ("l_peak", "PEAK RED.", 0, 100, 20, false, "", none),
        E ("l_mode", "LA MODE", "COMP|LIMIT", 0, none) },
        vintageNative),
        // Extra: els paràmetres dels models que formen l'strip (manual, 11.3) que no són a la llista. Rangs i noms
        // d'aquests models; els que porten direct els llegeix el processador d'aquí.
        {
        direct (E ("1lf", "LO FREQ", "20|30|60|100", 1, none)),
        direct (P ("1hw", "HI WIDTH", 0, 10, 5, false, "", none)),
        direct (E ("1hf", "HI FREQ", "3k|4k|5k|8k|10k|12k|16k", 4, none)),
        direct (E ("1hattf", "ATTEN FREQ", "5k|10k|20k", 2, none)),
        direct (B ("eq5", "EQ5", true, none)),
        direct (P ("5lb", "LO (EQ5)", 0, 10, 0, false, "", none)),
        direct (E ("5lf", "LO FREQ (EQ5)", "200|300|500|700|1k", 1, none)),
        direct (P ("5md", "MID (EQ5)", 0, 10, 0, false, "", none)),
        direct (E ("5mf", "MID FREQ (EQ5)", "200|300|500|700|1k|1k5|2k|3k|4k|5k|7k", 4, none)),
        direct (P ("5hb", "HI (EQ5)", 0, 10, 0, false, "", none)),
        direct (E ("5hf", "HI FREQ (EQ5)", "1k5|2k|3k|4k|5k", 2, none)) });
}

} // namespace wing::fx
