// Tremolo.h - Tremolo / Panner
// Tipus de la M32: PAN (FX_PAN).
// Models de la WING que el fan servir: PANNER.
//
// Una part de FxProcessor (FxDsp.h): l'estat (filtres, envolupants, línies de retard...) és a la classe i
// es comparteix entre tots els tipus; render() hi crida segons el tipus.
#pragma once
#include "../../FxDsp.h"

namespace m32 {

inline void FxProcessor::tremolo (float* L, float* R, int n)
{
    const float speed = P (0), off = P (1) / 360.0f, shape = P (2) / 50.0f, depth = P (3) / 100.0f;
    const float envSpeed = P (4) / 100.0f, envDepth = P (5) / 100.0f;
    const float att = fxd::coefMs (P (6), fs), rel = fxd::coefMs (P (8), fs);
    for (int i = 0; i < n; ++i)
    {
        const float e = std::min (1.0f, env[0].processHold (0.5f * (L[i] + R[i]), att, rel, (int) ms (P (7))) * 4.0f);
        const float sp = speed * (1.0f + envSpeed * e * 3.0f), dp = fxd::clampf (depth + envDepth * e, 0.0f, 1.0f);
        float l = lfo[0].next (sp, fs, 0), r = lfo[0].at (lfo[0].ph + off, 0);
        if (shape > 0.0f) { l = std::tanh (l * (1.0f + shape * 6.0f)) ; r = std::tanh (r * (1.0f + shape * 6.0f)); }
        else if (shape < 0.0f) { l = l * (1.0f + shape * 0.8f * (1.0f - std::abs (l))); r = r * (1.0f + shape * 0.8f * (1.0f - std::abs (r))); }
        L[i] *= 1.0f - dp * (0.5f - 0.5f * l);
        R[i] *= 1.0f - dp * (0.5f - 0.5f * r);
    }
}

} // namespace m32
