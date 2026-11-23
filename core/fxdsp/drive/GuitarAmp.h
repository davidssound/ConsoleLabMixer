// GuitarAmp.h - Guitar Amp (estèreo i doble)
// Tipus de la M32: AMP (FX_AMP), AMP2 (FX_AMP2).
// Models de la WING que el fan servir: cap.
//
// Una part de FxProcessor (FxDsp.h): l'estat (filtres, envolupants, línies de retard...) és a la classe i
// es comparteix entre tots els tipus; render() hi crida segons el tipus.
#pragma once
#include "../../FxDsp.h"

namespace m32 {

inline void FxProcessor::guitarAmp (float* x, int b, int n, int s)
{
    auto& e = eqs[(size_t) s];
    const float pre = fxd::dbg (P (b) * 3.6f), drive = 1.0f + P (b + 4) * 0.8f, crunch = P (b + 3) / 10.0f;
    e[0].set (2, false, fs, 2500.0, (P (b + 1) - 5.0f) * 1.6f, 1.0);    // buzz
    e[1].set (2, false, fs, 150.0, (P (b + 2) - 5.0f) * 1.6f, 0.8);      // punch
    e[2].set (1, false, fs, 200.0, (P (b + 6) - 5.0f) * 2.0f, 0.7);      // low
    e[3].set (4, false, fs, 3000.0, (P (b + 7) - 5.0f) * 2.0f, 0.7);     // high
    const bool cab = E (b + 8) == 1;
    bq[s * 2].setPass (false, fs, std::min (4500.0f, (float) fs * 0.45f), 0.8);
    bq[s * 2 + 1].setPass (true, fs, 90.0, 0.7);
    const float level = fxd::dbg ((P (b + 5) - 5.0f) * 4.0f) / std::sqrt (pre * drive);
    for (int i = 0; i < n; ++i)
    {
        float y = e[1].process (e[0].process (x[i])) * pre;
        const float t = std::tanh (y);                                      // (y*y es replegava amb molt senyal)
        y = std::tanh (y + crunch * 0.3f * t * t);
        y = std::tanh (y * drive);
        y = e[3].process (e[2].process (y));
        if (cab) y = bq[s * 2 + 1].process (bq[s * 2].process (y));
        x[i] = y * level;
    }
}

} // namespace m32
