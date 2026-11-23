// RIDE - Auto Rider (manual de la WING, 11.2). Codi i claus de la memòria real (models_seccions_dinamiques.snap).
// Encara no s'emula (el so passa sense tocar).
#pragma once
#include "Common.h"

namespace wing::dyn {


inline DynModel autoRider()
{
    return model ("RIDE", "Auto Rider", "ALTRES", true, withMixGain ({
        P ("thr", "THRESHOLD", -80, 0, -40, false, "dB", none), P ("tgt", "TARGET", -40, 0, -18, false, "dB", none),
        P ("spd", "SPEED", 0, 100, 10, false, "", none), P ("ratio", "RATIO", 1, 10, 4, false, "", none),
        P ("hld", "HOLD", 0, 10, 1.5, false, "s", none), P ("range", "RANGE", 0, 20, 6, false, "dB", none) }), nullptr);
}

} // namespace wing::dyn
