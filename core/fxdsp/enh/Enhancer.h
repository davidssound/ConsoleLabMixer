// Enhancer.h - Enhancer (estèreo i doble)
// Tipus de la M32: ENH (FX_ENH), ENH2 (FX_ENH2).
// Models de la WING que el fan servir: ENHANCE.
//
// Una part de FxProcessor (FxDsp.h): l'estat (filtres, envolupants, línies de retard...) és a la classe i
// es comparteix entre tots els tipus; render() hi crida segons el tipus.
#pragma once
#include "../../FxDsp.h"

namespace m32 {

inline void FxProcessor::enhancer (float* L, float* R, int n, bool stereo, int b, int s)
{
    // Estèreo: 0 out, 1 spread, 2.. bass gain, freq, mid gain, Q, hi gain, freq, solo. Dual: sense spread.
    const int o = stereo ? 1 : 0;
    const float out = fxd::dbg (P (b));
    const float spread = stereo ? P (1) / 100.0f : 0.0f;
    const float bassG = P (b + o + 1) / 100.0f, bassF = 40.0f + P (b + o + 2) * 4.2f;
    const float midG = P (b + o + 3) / 100.0f, midQ = 0.3f + P (b + o + 4) * 0.08f;
    const float hiG = P (b + o + 5) / 100.0f, hiF = 2000.0f + P (b + o + 6) * 160.0f;
    const bool solo = E (b + o + 7) == 1;
    for (int c = 0; c < (stereo ? 2 : 1); ++c)
    {
        const int k = s + c;
        float* x = c == 0 ? L : R;
        op[k].set (bassF, fs);
        bq[k * 2].setPass (true, fs, std::min (hiF, (float) fs * 0.45f), 0.707);
        eqs[(size_t) k][0].set (2, false, fs, 1000.0, 12.0, midQ);
        for (int i = 0; i < n; ++i)
        {
            const float lo = op[k].lp (x[i]);
            const float hi = bq[k * 2].process (x[i]);
            const float add = std::tanh (lo * 2.0f) * bassG * 0.8f + std::tanh (hi * 3.0f) * hiG * 0.6f
                            + (eqs[(size_t) k][0].process (x[i]) - x[i]) * midG * 0.12f;
            x[i] = ((solo ? 0.0f : x[i]) + add) * out;
        }
    }
    if (stereo && spread > 0.0f)
        for (int i = 0; i < n; ++i)
        {
            const float m = 0.5f * (L[i] + R[i]), sd = 0.5f * (L[i] - R[i]) * (1.0f + spread);
            L[i] = m + sd; R[i] = m - sd;
        }
}

} // namespace m32
