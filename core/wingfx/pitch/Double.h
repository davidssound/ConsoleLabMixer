// DOUBLE - Double Vocal (manual de la WING, 11.7)
// Motor: FX_PIT2 de la M32 (Dual Pitch): dues veus a +9 i -9 cents, una mica retardades i obertes.
#pragma once
#include "../Common.h"

namespace wing::fx {

inline FxModel doubleVocal()
{
    return model ("DOUBLE", "Double Vocal", "PITCH", m32::FX_PIT2, {
        E ("mode", "MODE", "SINGLE|GROUP|WIDE", 1, none),
        P ("mix", "MIX", 0, 100, 50, false, "%", "Gain 1|Gain 2"),
        P ("sprd", "SPREAD", 0, 100, 50, false, "", "Pan 2", 1.0) },
        { { "Cent 1", 9.0f }, { "Cent 2", -9.0f }, { "Delay 1", 14.0f }, { "Delay 2", 23.0f }, { "Pan 1", -50.0f }, { "Mix 1", 100.0f }, { "Mix 2", 100.0f } });
}

} // namespace wing::fx
