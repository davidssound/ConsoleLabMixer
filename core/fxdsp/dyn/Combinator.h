// Combinator.h - Combinator (estèreo i doble)
// Tipus de la M32: CMB (FX_CMB), CMB2 (FX_CMB2).
// Models de la WING que el fan servir: cap.
//
// Una part de FxProcessor (FxDsp.h): l'estat (filtres, envolupants, línies de retard...) és a la classe i
// es comparteix entre tots els tipus; render() hi crida segons el tipus.
#pragma once
#include "../../FxDsp.h"

namespace m32 {

inline void FxProcessor::combinator (float* L, float* R, int n, int b, bool stereo, int ci)
{
    if (E (b) == 0) return;
    static const float ratios[14] = { 1.1f, 1.2f, 1.3f, 1.5f, 1.7f, 2, 2.5f, 3, 3.5f, 4, 5, 7, 10, 50 };
    const float mix = P (b + 2) / 100.0f;
    const float att = fxd::coefMs (0.1f * std::pow (2.0f, P (b + 3) / 3.0f), fs), rel = fxd::coefMs (P (b + 4), fs);
    const float ratio = ratios[std::max (0, std::min (13, E (b + 10)))], thr = P (b + 11), g = fxd::dbg (P (b + 12));
    for (int i = 0; i < n; ++i)
    {
        const float lvl = stereo ? std::max (std::abs (L[i]), std::abs (R[i])) : std::abs (L[i]);
        const float gc = comps[(size_t) ci].gainFor (lvl, thr, ratio, 6.0f, att, rel);
        L[i] = L[i] * (1.0f - mix) + L[i] * gc * g * mix;
        if (stereo) R[i] = R[i] * (1.0f - mix) + R[i] * gc * g * mix;
    }
    grMeter = comps[(size_t) ci].grDb;
}

} // namespace m32
