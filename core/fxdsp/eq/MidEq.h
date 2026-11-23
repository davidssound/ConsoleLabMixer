// MidEq.h - Xtec EQ5 (Pultec MEQ-5), estèreo i doble
// Tipus de la M32: PQ5 (FX_PQ5), PQ5S (FX_PQ5S).
// Models de la WING que el fan servir: cap.
//
// Una part de FxProcessor (FxDsp.h): l'estat (filtres, envolupants, línies de retard...) és a la classe i
// es comparteix entre tots els tipus; render() hi crida segons el tipus.
#pragma once
#include "../../FxDsp.h"

namespace m32 {

inline void FxProcessor::midEq (float* x, int b, int n, int s)
{
    if (E (b) == 0) return;
    static const float loF[5] = { 200, 300, 500, 700, 1000 };
    static const float midF[11] = { 200, 300, 500, 700, 1000, 1500, 2000, 3000, 4000, 5000, 7000 };
    static const float hiF[5] = { 1500, 2000, 3000, 4000, 5000 };
    auto& e = eqs[(size_t) s];
    e[0].set (2, false, fs, loF[std::max (0, std::min (4, E (b + 2)))], P (b + 3), 1.0);
    e[1].set (2, false, fs, midF[std::max (0, std::min (10, E (b + 4)))], P (b + 5), 1.2);
    e[2].set (2, false, fs, hiF[std::max (0, std::min (4, E (b + 6)))], P (b + 7), 1.0);
    const float g = fxd::dbg (P (b + 1));
    const bool tr = E (b + 8) == 1;
    for (int i = 0; i < n; ++i)
    {
        float y = e[2].process (e[1].process (e[0].process (x[i])));
        if (tr) y = std::tanh (y * 1.3f) / 1.3f;
        x[i] = y * g;
    }
}

} // namespace m32
