// SoundMaxer.h - Sound Maxer
// Tipus de la M32: SON (FX_SON).
// Models de la WING que el fan servir: cap.
//
// Una part de FxProcessor (FxDsp.h): l'estat (filtres, envolupants, línies de retard...) és a la classe i
// es comparteix entre tots els tipus; render() hi crida segons el tipus.
#pragma once
#include "../../FxDsp.h"

namespace m32 {

inline void FxProcessor::soundMaxer (float* x, int b, int n, int s)
{
    if (E (b) == 0) return;
    auto& e = eqs[(size_t) s];
    e[0].set (1, false, fs, 120.0, P (b + 1) * 0.8f, 0.7);
    e[1].set (4, false, fs, std::min (4000.0f, (float) fs * 0.45f), P (b + 2) * 0.8f, 0.7);
    const float g = fxd::dbg (P (b + 3));
    for (int i = 0; i < n; ++i) x[i] = e[1].process (e[0].process (x[i])) * g;
}

} // namespace m32
