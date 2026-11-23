// TAPE - Tape Machine (manual de la WING, 11.8)
// Motor: FX_DRV de la M32 (Wave Designer / saturació), amb harmònics parells i senars fixos.
#pragma once
#include "../Common.h"

namespace wing::fx {

inline FxModel tape()
{
    return model ("TAPE", "Tape Machine", "EXCITER", m32::FX_DRV, {
        P ("drv", "DRIVE", 0, 100, 0, false, "", "Drive"),
        P ("spd", "SPEED", 7.5, 30, 15, false, "ips", none),
        B ("low", "LOW BUMP", false, "Lo Gain"),
        B ("hi", "HIGH SHELV", false, "Hi Gain"),
        P ("out", "OUT GAIN", -12, 12, 0, false, "dB", "Gain") },
        { { "Lo Freq", 80.0f }, { "Hi Freq", 8000.0f }, { "Even Har", 25.0f }, { "Odd Har", 10.0f } });
}

} // namespace wing::fx
