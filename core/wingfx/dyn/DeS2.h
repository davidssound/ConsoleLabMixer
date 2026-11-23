// DE-S2 - BDX902 De-Esser (manual de la WING, capítol 11)
// Motor: FX_DES de la M32 (Stereo De-Esser): LO/HI BAND van al canal L i R/S al canal R.
#pragma once
#include "../Common.h"

namespace wing::fx {

inline FxModel des2()
{
    return model ("DE-S2", "BDX902 De-Esser", "DYN", m32::FX_DES, {
        P ("lo", "LO BAND", 0, 50, 0, false, "", "Lo Band L"),
        P ("hi", "HI BAND", 0, 50, 0, false, "", "Hi Band L"),
        P ("los", "LO BAND R/S", 0, 50, 0, false, "", "Lo Band R"),
        P ("his", "HI BAND R/S", 0, 50, 0, false, "", "Hi Band R"),
        E ("gdr", "VOICE", "f|m", 0, "Voice"),
        E ("mode", "MODE", "st|ms", 0, "Mode") });
}

} // namespace wing::fx
