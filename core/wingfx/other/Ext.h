// EXT - Insert extern (manual de la WING, capítol 11)
// No s'emula: el so passa tal com entra (a la WING va a un equip extern).
#pragma once
#include "../Common.h"

namespace wing::fx {

inline FxModel ext()
{
    return withExtra (model ("EXT", "Insert extern", "ALTRES", -1, {}),
        // Extra (manual: SEND, TRIM, FX MODE, RETURN, LATENCY). SUPOSICIÓ: quina clau és quin control (egrp = SEND, ein = RETURN).
        // De SEND i FX MODE només s'han vist OFF i ST; el manual diu que FX MODE pot ser MONO, STEREO o MID/SIDE.
        {
        E ("egrp", "SEND", "OFF", 0, none),
        X ("ein", "RETURN", "", 1),
        E ("emode", "FX MODE", "ST", 0, none),
        X ("lat", "LATENCY", "ms", 45),
        X ("trim", "TRIM", "dB", 0) });
}

} // namespace wing::fx
