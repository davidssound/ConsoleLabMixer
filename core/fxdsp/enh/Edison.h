// Edison.h - Edison EX1
// Tipus de la M32: EDI (FX_EDI).
// Models de la WING que el fan servir: cap.
//
// Una part de FxProcessor (FxDsp.h): l'estat (filtres, envolupants, línies de retard...) és a la classe i
// es comparteix entre tots els tipus; render() hi crida segons el tipus.
#pragma once
#include "../../FxDsp.h"

namespace m32 {

inline void FxProcessor::edison (float* L, float* R, int n)
{
    if (E (0) == 0) return;
    const bool msIn = E (1) == 1, msOut = E (2) == 1;
    const float spread = std::pow (2.0f, P (3) / 25.0f), lmf = P (4) / 50.0f * 9.0f;
    const float bal = P (5) / 50.0f, center = fxd::dbg (-P (6) / 5.0f), out = fxd::dbg (P (7));
    eqs[0][0].set (2, false, fs, 300.0, lmf, 0.7);
    for (int i = 0; i < n; ++i)
    {
        float m, s;
        if (msIn) { m = L[i]; s = R[i]; } else { m = 0.5f * (L[i] + R[i]); s = 0.5f * (L[i] - R[i]); }
        s = eqs[0][0].process (s) * spread;
        m *= center;
        float l, r;
        if (msOut) { l = m; r = s; } else { l = m + s; r = m - s; }
        L[i] = l * std::min (1.0f, 1.0f - bal) * out;
        R[i] = r * std::min (1.0f, 1.0f + bal) * out;
    }
}

} // namespace m32
