// Ultimo.h - Ultimo Compressor (estèreo i doble)
// Tipus de la M32: ULC (FX_ULC), ULC2 (FX_ULC2).
// Models de la WING que el fan servir: cap.
//
// Una part de FxProcessor (FxDsp.h): l'estat (filtres, envolupants, línies de retard...) és a la classe i
// es comparteix entre tots els tipus; render() hi crida segons el tipus.
#pragma once
#include "../../FxDsp.h"

namespace m32 {

inline void FxProcessor::ultimo (float* L, float* R, int n, int b, int ci)
{
    if (E (b) == 0) return;
    static const float ratios[5] = { 4, 8, 12, 20, 30 };
    const float in = fxd::dbg (P (b + 1) + 24.0f), out = fxd::dbg (P (b + 2) + 24.0f);
    const float attMs = 0.8f * std::pow (0.02f / 0.8f, (P (b + 3) - 1.0f) / 6.0f);
    const float relMs = 1100.0f * std::pow (50.0f / 1100.0f, (P (b + 4) - 1.0f) / 6.0f);
    const float ratio = ratios[std::max (0, std::min (4, E (b + 5)))];
    const float att = fxd::coefMs (attMs, fs), rel = fxd::coefMs (relMs, fs);
    for (int i = 0; i < n; ++i)
    {
        const float l = L[i] * in, r = R ? R[i] * in : 0.0f;
        const float g = comps[(size_t) ci].gainFor (std::max (std::abs (l), std::abs (r)), -10.0f, ratio, E (b + 5) == 4 ? 0.0f : 2.0f, att, rel) * out;
        L[i] = l * g;
        if (R) R[i] = r * g;
    }
    grMeter = comps[(size_t) ci].grDb;
}

} // namespace m32
