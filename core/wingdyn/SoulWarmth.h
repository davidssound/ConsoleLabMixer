// WARM - SOUL Warmth Pre (manual de la WING, 11.2). Codi i claus de la memòria real (models_seccions_dinamiques.snap).
// Pre de consola britànica (saturació): encara no s'emula al lloc de dinàmica (el so passa sense tocar).
#pragma once
#include "Common.h"

namespace wing::dyn {


inline DynModel soulWarmth()
{
    return model ("WARM", "SOUL Warmth Pre", "ALTRES", true, withMixGain ({
        P ("drv", "DRIVE", 0, 100, 33, false, "", none), P ("hrm", "HARMONICS", -100, 100, 0, false, "", none),
        P ("col", "COLOR", -100, 100, 0, false, "", none), P ("trim", "TRIM", -18, 18, 0, false, "dB", none),
        P ("wmix", "W MIX", 0, 100, 100, false, "%", none) }), nullptr);
}

} // namespace wing::dyn
