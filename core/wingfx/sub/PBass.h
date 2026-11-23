// P-BASS - Psycho Bass (manual de la WING, 11.9)
// Motor: FX_SUB de la M32 (Sub Octaver). INTENSITY (dB) -> Octave -1 (%).
#pragma once
#include "../Common.h"

namespace wing::fx {

inline FxModel pbass()
{
    return model ("P-BASS", "Psycho Bass", "SUB", m32::FX_SUB, {
        P ("int", "INTENSITY", -30, 0, -10, false, "dB", "Octave -1 A|Octave -1 B", 1, 0, CV_DB2PCT),
        P ("bass", "BASS GAIN", -12, 12, -3, false, "dB", none),
        P ("xf", "X/O FREQUENCY", 20, 200, 60, true, "Hz", none),
        B ("solo", "SOLO", false, none) },
        { { "Dry A", 100.0f }, { "Dry B", 100.0f }, { "Range A", 0.0f }, { "Range B", 0.0f } });
}

} // namespace wing::fx
