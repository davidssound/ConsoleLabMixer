// Imager.h - Stereo Imager
// Tipus de la M32: IMG (FX_IMG).
// Models de la WING que el fan servir: V-IMG.
//
// Una part de FxProcessor (FxDsp.h): l'estat (filtres, envolupants, línies de retard...) és a la classe i
// es comparteix entre tots els tipus; render() hi crida segons el tipus.
#pragma once
#include "../../FxDsp.h"

namespace m32 {

inline void FxProcessor::imager (float* L, float* R, int n)
{
    const float bal = P (0) / 100.0f, monoPan = P (1) / 100.0f, stPan = P (2) / 100.0f, out = fxd::dbg (P (6));
    eqs[0][0].set (1, false, fs, P (4), P (3), P (5) * 0.3);
    const float thM = (monoPan + 1.0f) * 0.25f * fxd::kPi;
    const float mL = std::cos (thM) * 1.41421f, mR = std::sin (thM) * 1.41421f;
    const float gl = std::min (1.0f, 1.0f - bal), gr = std::min (1.0f, 1.0f + bal);
    for (int i = 0; i < n; ++i)
    {
        const float m = 0.5f * (L[i] + R[i]);
        float s = eqs[0][0].process (0.5f * (L[i] - R[i]));
        const float l = m * mL + s * (1.0f - stPan), r = m * mR - s * (1.0f + stPan);
        L[i] = l * gl * out; R[i] = r * gr * out;
    }
}

} // namespace m32
