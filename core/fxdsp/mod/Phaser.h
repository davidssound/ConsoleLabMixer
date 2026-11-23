// Phaser.h - Stereo Phaser
// Tipus de la M32: PHAS (FX_PHAS).
// Models de la WING que el fan servir: PHASER.
//
// Una part de FxProcessor (FxDsp.h): l'estat (filtres, envolupants, línies de retard...) és a la classe i
// es comparteix entre tots els tipus; render() hi crida segons el tipus.
#pragma once
#include "../../FxDsp.h"

namespace m32 {

inline void FxProcessor::phaser (float* L, float* R, int n)
{
    const float speed = P (0), depth = P (1) / 100.0f, reso = P (2) / 100.0f, mix = P (5) / 100.0f;
    const int stages = std::max (2, std::min (12, (int) std::lround (P (4) / 2.0f) * 2));
    const float baseHz = 80.0f * std::pow (2.0f, P (3) / 10.0f);
    const float skew = P (6) / 100.0f, off = P (7) / 360.0f, envMod = P (8) / 100.0f;
    const float att = fxd::coefMs (P (9), fs), rel = fxd::coefMs (P (11), fs);
    for (int i = 0; i < n; ++i)
    {
        const float e = env[0].processHold (0.5f * (L[i] + R[i]), att, rel, (int) ms (P (10)));
        const float eo = envMod * std::min (1.0f, e * 4.0f) * 3.0f;
        float l = lfo[0].next (speed, fs, 1);
        float r = lfo[0].at (lfo[0].ph + off, 1);
        l += skew * l * l; r += skew * r * r;
        for (int s = 0; s < 2; ++s)
        {
            const float m = s == 0 ? l : r;
            const float f = fxd::clampf (baseHz * std::pow (2.0f, depth * 4.0f * (m * 0.5f + 0.5f) + eo), 20.0f, (float) fs * 0.45f);
            const float tn = std::tan (fxd::kPi * f / (float) fs);
            const float c = (tn - 1.0f) / (tn + 1.0f);
            float x = (s == 0 ? L[i] : R[i]) + fb[(size_t) s] * reso * 0.9f;
            for (int k = 0; k < stages; ++k)
            {
                float& z = ap[(size_t) (s * 12 + k)];
                const float y = c * x + z;
                z = x - c * y;
                x = y;
            }
            fb[(size_t) s] = x;
            if (s == 0) L[i] = L[i] * (1.0f - mix * 0.5f) + x * mix * 0.5f;
            else        R[i] = R[i] * (1.0f - mix * 0.5f) + x * mix * 0.5f;
        }
    }
}

} // namespace m32
