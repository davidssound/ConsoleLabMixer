// LIMITER - Precision Limiter (manual de la WING, capítol 11)
// Motor: FX_LIM de la M32 (Stereo Limiter). AUTO GAIN posa a l'entrada el guany que es treu a OUTPUT GAIN (OUTPUT -6 dB
// -> +6 dB abans de limitar): el nivell de sortida no canvia i el sostre baixa. Comprovat a la M32 pel David; a la WING
// se suposa igual.
#pragma once
#include "../Common.h"

namespace wing::fx {

inline FxModel limiter()
{
    return model ("LIMITER", "Precision Limiter", "DYN", m32::FX_LIM, {
        P ("gin", "INPUT GAIN", 0, 18, 0, false, "dB", "Input Gain"),
        P ("gout", "OUTPUT GAIN", -18, 0, -0.5, false, "dB", "Out Gain"),
        P ("sqz", "SQUEEZE", 0, 100, 0, false, "", "Squeeze"),
        P ("knee", "KNEE", 0, 10, 3, false, "", "Knee"),
        P ("att", "ATTACK", 0.05, 1, 0.05, true, "ms", "Attack"),
        P ("rel", "RELEASE", 20, 2000, 502, true, "ms", "Release"),
        B ("again", "AUTO GAIN", true, "Auto Gain") });
}

} // namespace wing::fx
