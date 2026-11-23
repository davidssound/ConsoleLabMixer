// GEQ - Graphic EQ (manual de la WING, capítol 11)
// Motor: FX_GEQ de la M32 (GEQ de 31 bandes). Les bandes són a la memòria amb el nom de la freqüència ("1k25"...).
#pragma once
#include "../Common.h"

namespace wing::fx {

inline bool geqConvert (const FxModel&, const FxRead& r, Fx& fx)
{
    static const char* bands[31] = { "20", "25", "31", "40", "50", "63", "80", "100", "125", "160", "200", "250", "315", "400", "500", "630",
                                     "800", "1k", "1k25", "1k6", "2k", "2k5", "3k15", "4k", "5k", "6k3", "8k", "10k", "12k5", "16k", "20k" };
    fxStart (fx, m32::FX_GEQ);
    for (int k = 0; k < 31; ++k)
    {
        const JValue* c = r.get (bands[k]);
        const double g = c ? c->number (0.0) : 0.0;                  // (true/false compta com 1/0)
        fx.real[(size_t) k] = (float) std::max (-15.0, std::min (15.0, g));
    }
    return true;
}

inline FxModel geq()
{
    FxModel m = model ("GEQ", "Graphic EQ", "EQ", m32::FX_GEQ, {});    // les 31 bandes no surten a la pàgina d'efectes
    m.custom = geqConvert;
    // Extra: les 31 bandes (±15 dB, manual) i TYPE (el TRUE CURVE del manual; a la memòria només s'hi ha vist "STD").
    m.extra = {
        E ("type", "TRUE CURVE", "STD", 0, none),
        direct (P ("20", "20 Hz", -15, 15, 0, false, "dB", none)),
        direct (P ("25", "25 Hz", -15, 15, 0, false, "dB", none)),
        direct (P ("31", "31 Hz", -15, 15, 0, false, "dB", none)),
        direct (P ("40", "40 Hz", -15, 15, 0, false, "dB", none)),
        direct (P ("50", "50 Hz", -15, 15, 0, false, "dB", none)),
        direct (P ("63", "63 Hz", -15, 15, 0, false, "dB", none)),
        direct (P ("80", "80 Hz", -15, 15, 0, false, "dB", none)),
        direct (P ("100", "100 Hz", -15, 15, 0, false, "dB", none)),
        direct (P ("125", "125 Hz", -15, 15, 0, false, "dB", none)),
        direct (P ("160", "160 Hz", -15, 15, 0, false, "dB", none)),
        direct (P ("200", "200 Hz", -15, 15, 0, false, "dB", none)),
        direct (P ("250", "250 Hz", -15, 15, 0, false, "dB", none)),
        direct (P ("315", "315 Hz", -15, 15, 0, false, "dB", none)),
        direct (P ("400", "400 Hz", -15, 15, 0, false, "dB", none)),
        direct (P ("500", "500 Hz", -15, 15, 0, false, "dB", none)),
        direct (P ("630", "630 Hz", -15, 15, 0, false, "dB", none)),
        direct (P ("800", "800 Hz", -15, 15, 0, false, "dB", none)),
        direct (P ("1k", "1 kHz", -15, 15, 0, false, "dB", none)),
        direct (P ("1k25", "1.25 kHz", -15, 15, 0, false, "dB", none)),
        direct (P ("1k6", "1.6 kHz", -15, 15, 0, false, "dB", none)),
        direct (P ("2k", "2 kHz", -15, 15, 0, false, "dB", none)),
        direct (P ("2k5", "2.5 kHz", -15, 15, 0, false, "dB", none)),
        direct (P ("3k15", "3.15 kHz", -15, 15, 0, false, "dB", none)),
        direct (P ("4k", "4 kHz", -15, 15, 0, false, "dB", none)),
        direct (P ("5k", "5 kHz", -15, 15, 0, false, "dB", none)),
        direct (P ("6k3", "6.3 kHz", -15, 15, 0, false, "dB", none)),
        direct (P ("8k", "8 kHz", -15, 15, 0, false, "dB", none)),
        direct (P ("10k", "10 kHz", -15, 15, 0, false, "dB", none)),
        direct (P ("12k5", "12.5 kHz", -15, 15, 0, false, "dB", none)),
        direct (P ("16k", "16 kHz", -15, 15, 0, false, "dB", none)),
        direct (P ("20k", "20 kHz", -15, 15, 0, false, "dB", none)) };
    return m;
}

} // namespace wing::fx
