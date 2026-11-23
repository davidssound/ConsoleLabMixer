// Leisure.h - Leisure Compressor (estèreo i doble)
// Tipus de la M32: LEC (FX_LEC), LEC2 (FX_LEC2).
// Models de la WING que el fan servir: cap.
//
// Una part de FxProcessor (FxDsp.h): l'estat (filtres, envolupants, línies de retard...) és a la classe i
// es comparteix entre tots els tipus; render() hi crida segons el tipus.
#pragma once
#include "../../FxDsp.h"

namespace m32 {

inline void FxProcessor::leisure (float* L, float* R, int n, int b, int ci)
{
    if (E (b) == 0) return;
    const float makeup = fxd::dbg (P (b + 1) * 0.4f - 20.0f), thr = -P (b + 2) * 0.4f, ratio = E (b + 3) == 1 ? 10.0f : 3.0f;
    const float out = fxd::dbg (P (b + 4));
    const float att = fxd::coefMs (10.0f, fs), rel = fxd::coefMs (300.0f, fs);
    for (int i = 0; i < n; ++i)
    {
        const float lvl = R ? std::max (std::abs (L[i]), std::abs (R[i])) : std::abs (L[i]);
        const float g = comps[(size_t) ci].gainFor (lvl, thr, ratio, 10.0f, att, rel) * makeup * out;
        L[i] *= g;
        if (R) R[i] *= g;
    }
    grMeter = comps[(size_t) ci].grDb;
}

} // namespace m32
