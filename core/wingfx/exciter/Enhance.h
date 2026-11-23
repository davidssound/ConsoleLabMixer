// ENHANCE - Ultra Enhancer (manual de la WING, 11.8)
// Motor: FX_ENH de la M32 (Enhancer).
#pragma once
#include "../Common.h"

namespace wing::fx {

inline FxModel enhance()
{
    return withExtra (model ("ENHANCE", "Ultra Enhancer", "EXCITER", m32::FX_ENH, {
        P ("bass", "GAIN (BASS)", 0, 100, 0, false, "", "Bass Gain"),
        P ("bassf", "FREQ (BASS)", 1, 50, 15, false, "", "Bass Freq"),
        P ("mid", "GAIN (MID)", 0, 100, 0, false, "", "Mid Gain"),
        P ("midq", "Q (MID)", 1, 50, 15, false, "", "Mid Q"),
        P ("high", "GAIN (HIGH)", 0, 100, 0, false, "", "Hi Gain"),
        P ("highf", "FREQ (HIGH)", 1, 50, 25, false, "", "Hi Freq"),
        P ("lmf", "LMF SPREAD", 0, 100, 0, false, "", "Spread"),
        P ("stlvl", "LEVEL (STEREO)", -12, 12, 0, false, "dB", none),
        P ("mlvl", "LEVEL (MONO)", -12, 12, 0, false, "dB", none),
        P ("g", "GAIN", -12, 12, 0, false, "dB", "Out Gain"),
        B ("solo", "SOLO", false, "Solo") }),
        // Extra (manual): PAN (STEREO) i PAN (MONO). No s'emulen; el rang no surt al manual.
        {
        X ("st", "PAN (STEREO)", "", 0),
        X ("m", "PAN (MONO)", "", 0) });
}

} // namespace wing::fx
