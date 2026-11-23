// Tube.h - Tube Stage (estèreo i doble)
// Tipus de la M32: DRV (FX_DRV), DRV2 (FX_DRV2).
// Models de la WING que el fan servir: TAPE.
//
// Una part de FxProcessor (FxDsp.h): l'estat (filtres, envolupants, línies de retard...) és a la classe i
// es comparteix entre tots els tipus; render() hi crida segons el tipus.
#pragma once
#include "../../FxDsp.h"

namespace m32 {

inline void FxProcessor::tube (float* x, int b, int n, int s)
{
    auto& e = eqs[(size_t) s];
    const float d = fxd::dbg (P (b) * 0.3f), even = P (b + 1) / 50.0f, odd = P (b + 2) / 50.0f, g = fxd::dbg (P (b + 3));
    bq[s * 2].setPass (true, fs, P (b + 4), 0.707);
    bq[s * 2 + 1].setPass (false, fs, std::min (P (b + 5), (float) fs * 0.45f), 0.707);
    e[0].set (1, false, fs, P (b + 7), P (b + 6), 0.7);
    e[1].set (4, false, fs, std::min (P (b + 9), (float) fs * 0.45f), P (b + 8), 0.7);
    op[s].set (8.0f, fs);
    const float norm = 1.0f / (1.0f + 0.5f * P (b) / 30.0f);
    for (int i = 0; i < n; ++i)
    {
        const float v = x[i] * d;
        // saturació suau (limitada): a poc drive és lineal; els harmònics parells i senars s'hi afegeixen
        const float sat = std::tanh (v);
        float y = sat * (1.0f - 0.3f * odd) + std::tanh (2.0f * v) * 0.3f * odd + sat * sat * even * 0.25f;
        y = op[s].hp (y);                                                        // treu la continua
        y = bq[s * 2 + 1].process (bq[s * 2].process (y));
        x[i] = e[1].process (e[0].process (y)) * g * norm;
    }
}

} // namespace m32
