// GraphicEq.h - GEQ i TrueEQ (estèreo i dobles)
// Tipus de la M32: GEQ2 (FX_GEQ2), GEQ (FX_GEQ), TEQ2 (FX_TEQ2), TEQ (FX_TEQ).
// Models de la WING que el fan servir: GEQ.
//
// Una part de FxProcessor (FxDsp.h): l'estat (filtres, envolupants, línies de retard...) és a la classe i
// es comparteix entre tots els tipus; render() hi crida segons el tipus.
#pragma once
#include "../../FxDsp.h"

namespace m32 {

inline void FxProcessor::graphicEq (float* L, float* R, int n, bool dual)
{
    static const float f[31] = { 20, 25, 31.5f, 40, 50, 63, 80, 100, 125, 160, 200, 250, 315, 400, 500, 630, 800, 1000,
                                 1250, 1600, 2000, 2500, 3150, 4000, 5000, 6300, 8000, 10000, 12500, 16000, 20000 };
    for (int s = 0; s < 2; ++s)
    {
        const int b = (dual && s == 1) ? 32 : 0;
        float* x = s == 0 ? L : R;
        int active[31], na = 0;
        for (int k = 0; k < 31; ++k)
        {
            if (std::abs (P (b + k)) < 0.05f) continue;
            eqs[(size_t) s][(size_t) k].set (2, false, fs, std::min (f[k], (float) fs * 0.45f), P (b + k), 4.3);
            active[na++] = k;
        }
        const float master = fxd::dbg (P (b + 31));
        for (int i = 0; i < n; ++i)
        {
            float y = x[i];
            for (int a = 0; a < na; ++a) y = eqs[(size_t) s][(size_t) active[a]].process (y);
            x[i] = y * master;
        }
    }
}

} // namespace m32
