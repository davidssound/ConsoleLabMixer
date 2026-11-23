// SUB - Sub Octaver (manual de la WING, 11.9)
// Motor: FX_SUB de la M32 (Sub Octaver), els dos canals iguals.
#pragma once
#include "../Common.h"

namespace wing::fx {

inline FxModel subOctaver()
{
    return model ("SUB", "Sub Octaver", "SUB", m32::FX_SUB, {
        E ("rng", "RANGE", "LOW|MID|HIGH", 0, "Range A|Range B"),
        P ("oct1", "OCTAVE 1", 0, 100, 50, false, "%", "Octave -1 A|Octave -1 B"),
        P ("oct2", "OCTAVE 2", 0, 100, 0, false, "%", "Octave -2 A|Octave -2 B") },
        { { "Dry A", 100.0f }, { "Dry B", 100.0f } });
}

} // namespace wing::fx
