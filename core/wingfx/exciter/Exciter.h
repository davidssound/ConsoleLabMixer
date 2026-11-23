// EXCITER - Exciter (manual de la WING, 11.8)
// Motor: FX_EXC de la M32 (Exciter).
#pragma once
#include "../Common.h"

namespace wing::fx {

inline FxModel exciter()
{
    return model ("EXCITER", "Exciter", "EXCITER", m32::FX_EXC, {
        P ("tune", "TUNE", 1000, 10000, 3470, true, "Hz", "Tune"),
        P ("peak", "PEAK", 0, 100, 28, false, "", "Peak"),
        P ("zero", "ZERO FILL", 0, 100, 24, false, "", "Zero Fill"),
        P ("tmb", "TIMBRE", -50, 50, 14, false, "", "Timbre"),
        P ("hrm", "HARMONICS", 0, 100, 30, false, "", "Harmonics"),
        P ("mix", "MIX", 0, 100, 30, false, "%", "Mix"),
        B ("solo", "SOLO", false, "Solo") });
}

} // namespace wing::fx
