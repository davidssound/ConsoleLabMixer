// ROTARY - Rotary Speaker (manual de la WING, 11.6)
// Motor: FX_ROTA de la M32 (Rotary Speaker).
#pragma once
#include "../Common.h"

namespace wing::fx {

inline FxModel rotary()
{
    return model ("ROTARY", "Rotary Speaker", "MOD", m32::FX_ROTA, {
        E ("sw", "FAST/SLOW", "SLOW|FAST|STOP", 0, "Slow"),
        P ("lo", "SLOW RATE", 0.1, 4, 0.68, true, "Hz", "Lo Speed"),
        P ("hi", "FAST RATE", 2, 10, 5, true, "Hz", "Hi Speed"),
        P ("bal", "BALANCE", -100, 100, -10, false, "", "Balance"),
        P ("dist", "DISTANCE", 0, 100, 20, false, "", "Distance"),
        P ("mix", "MIX", 0, 100, 80, false, "%", "Mix"),
        P ("dac", "BASS ACCEL", 0, 100, 80, false, "", "Accelerate"),
        P ("hac", "HORN ACCEL", 0, 100, 70, false, "", none) });
}

} // namespace wing::fx
