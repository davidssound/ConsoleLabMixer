// WAVE - Wave Designer (manual de la WING, 11.2). Codi i claus de la memòria real (models_seccions_dinamiques.snap).
// Modelador de transitoris: encara no s'emula (el so passa sense tocar).
#pragma once
#include "Common.h"

namespace wing::dyn {


inline DynModel waveDesigner()
{
    return model ("WAVE", "Wave Designer", "ALTRES", true, withMixGain ({
        P ("att", "ATTACK", -100, 100, 0, false, "", none), P ("sust", "SUSTAIN", -100, 100, 0, false, "", none),
        P ("g", "OUT GAIN", -24, 24, 0, false, "dB", none) }), nullptr);
}

} // namespace wing::dyn
