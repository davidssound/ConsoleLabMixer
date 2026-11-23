// Rotary.h - Rotary Speaker
// Tipus de la M32: ROTA (FX_ROTA).
// Models de la WING que el fan servir: ROTARY.
//
// Una part de FxProcessor (FxDsp.h): l'estat (filtres, envolupants, línies de retard...) és a la classe i
// es comparteix entre tots els tipus; render() hi crida segons el tipus.
#pragma once
#include "../../FxDsp.h"

namespace m32 {

inline void FxProcessor::rotary (float* L, float* R, int n)
{
    const float target = E (6) == 1 ? 0.0f : (E (7) == 1 ? P (1) : P (0));
    const float accel = fxd::coefMs (3000.0f - 27.0f * P (2), fs);
    const float dist = 1.0f - P (3) / 130.0f, bal = P (4) / 100.0f, mix = P (5) / 100.0f;
    op[0].set (800.0f, fs);
    for (int i = 0; i < n; ++i)
    {
        rotSpeed = target + accel * (rotSpeed - target);
        const float in = 0.5f * (L[i] + R[i]);
        const float lo = op[0].lp (in), hi = in - lo;
        const float hornS = (float) std::sin (2.0 * fxd::kPi * lfo[0].ph), hornC = (float) std::cos (2.0 * fxd::kPi * lfo[0].ph);
        lfo[0].next (rotSpeed, fs, 0);
        lfo[1].next (rotSpeed * 0.85f, fs, 0);
        const float drumS = (float) std::sin (2.0 * fxd::kPi * lfo[1].ph);
        // botzina: doppler + amplitud; tambor: amplitud
        const float hl = mod[0].process (hi, ms (1.0f) + ms (0.6f) * hornS * dist, 0.0f) * (1.0f + 0.5f * dist * hornC);
        const float hr = mod[1].process (hi, ms (1.0f) - ms (0.6f) * hornS * dist, 0.0f) * (1.0f - 0.5f * dist * hornC);
        const float dl = lo * (1.0f + 0.3f * dist * drumS), dr = lo * (1.0f - 0.3f * dist * drumS);
        const float gh = 1.0f - std::max (0.0f, bal), gd = 1.0f + std::min (0.0f, bal);
        L[i] = L[i] * (1.0f - mix) + (hl * gh + dl * gd) * mix;
        R[i] = R[i] * (1.0f - mix) + (hr * gh + dr * gd) * mix;
    }
}

} // namespace m32
