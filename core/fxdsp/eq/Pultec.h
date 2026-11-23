// Pultec.h - Xtec EQ1 (Pultec EQP-1A), estèreo i doble
// Tipus de la M32: P1A (FX_P1A), P1A2 (FX_P1A2).
// Models de la WING que el fan servir: cap.
//
// Una part de FxProcessor (FxDsp.h): l'estat (filtres, envolupants, línies de retard...) és a la classe i
// es comparteix entre tots els tipus; render() hi crida segons el tipus.
#pragma once
#include "../../FxDsp.h"

namespace m32 {

inline void FxProcessor::pultec (float* x, int b, int n, int s)
{
    if (E (b) == 0) return;
    static const float loF[4] = { 20, 30, 60, 100 };
    static const float hiF[7] = { 3000, 4000, 5000, 8000, 10000, 12000, 16000 };
    static const float atF[3] = { 5000, 10000, 20000 };
    auto& e = eqs[(size_t) s];
    const float lf = loF[std::max (0, std::min (3, E (b + 3)))];
    e[0].set (1, false, fs, lf, P (b + 2) * 1.35f, 0.7);                                         // realç de greus
    e[1].set (1, false, fs, lf * 1.6f, -P (b + 4) * 1.75f, 0.7);                                 // atenuació de greus
    e[2].set (2, false, fs, std::min (hiF[std::max (0, std::min (6, E (b + 7)))], (float) fs * 0.45f),
              P (b + 6) * 1.6f, 0.5 + (10.0f - P (b + 5)) * 0.25);                                // realç d'aguts (amplada)
    e[3].set (4, false, fs, std::min (atF[std::max (0, std::min (2, E (b + 9)))], (float) fs * 0.45f), -P (b + 8) * 1.6f, 0.7);
    const float g = fxd::dbg (P (b + 1));
    const bool tr = E (b + 10) == 1;
    for (int i = 0; i < n; ++i)
    {
        float y = e[3].process (e[2].process (e[1].process (e[0].process (x[i]))));
        if (tr) y = std::tanh (y * 1.3f) / 1.3f;
        x[i] = y * g;
    }
}

} // namespace m32
