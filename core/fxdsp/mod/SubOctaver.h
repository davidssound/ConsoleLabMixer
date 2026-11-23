// SubOctaver.h - Sub Octaver
// Tipus de la M32: SUB (FX_SUB).
// Models de la WING que el fan servir: P-BASS, SUB, SUB-M.
//
// Una part de FxProcessor (FxDsp.h): l'estat (filtres, envolupants, línies de retard...) és a la classe i
// es comparteix entre tots els tipus; render() hi crida segons el tipus.
#pragma once
#include "../../FxDsp.h"

namespace m32 {

inline void FxProcessor::subOctaver (float* L, float* R, int n)
{
    for (int s = 0; s < 2; ++s)
    {
        const int b = s * 5;
        float* x = s == 0 ? L : R;
        if (E (b) == 0) continue;
        const float lpf = E (b + 1) == 0 ? 100.0f : (E (b + 1) == 1 ? 200.0f : 400.0f);
        op[s].set (lpf, fs); op[2 + s].set (lpf, fs); op[4 + s].set (lpf * 0.7f, fs);
        const float dry = P (b + 2) / 100.0f, o1 = P (b + 3) / 100.0f, o2 = P (b + 4) / 100.0f;
        for (int i = 0; i < n; ++i)
        {
            const float f = op[2 + s].lp (op[s].lp (x[i]));
            const float e = env[s].process (f, fxd::coefMs (2.0f, fs), fxd::coefMs (40.0f, fs));
            const int sg = f >= 0.0f ? 1 : 0;
            if (sg && ! prevSign[s])
            {
                subState[s] ^= 1;
                if (subState[s]) subState[2 + s] ^= 1;
            }
            prevSign[s] = sg;
            const float sq1 = subState[s] ? 1.0f : -1.0f, sq2 = subState[2 + s] ? 1.0f : -1.0f;
            const float sub = op[4 + s].lp ((sq1 * o1 + sq2 * o2) * e * 1.5f);
            x[i] = x[i] * dry + sub;
        }
    }
}

} // namespace m32
