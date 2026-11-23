// WaveDesigner.h - Wave Designer
// Tipus de la M32: WAVD (FX_WAVD).
// Models de la WING que el fan servir: cap.
//
// Una part de FxProcessor (FxDsp.h): l'estat (filtres, envolupants, línies de retard...) és a la classe i
// es comparteix entre tots els tipus; render() hi crida segons el tipus.
#pragma once
#include "../../FxDsp.h"

namespace m32 {

inline void FxProcessor::transient (float* x, int b, int n, int s)
{
    const float att = P (b) / 100.0f, sus = P (b + 1) / 100.0f, g = fxd::dbg (P (b + 2));
    auto& fast = env[s * 3], &slow = env[s * 3 + 1], &tail = env[s * 3 + 2];
    const float c05 = fxd::coefMs (0.5f, fs), c30 = fxd::coefMs (30.0f, fs), c50 = fxd::coefMs (50.0f, fs), c300 = fxd::coefMs (300.0f, fs);
    for (int i = 0; i < n; ++i)
    {
        const float a = fast.process (x[i], c05, c50), sl = slow.process (x[i], c30, c50), tl = tail.process (x[i], c05, c300);
        const float trans = 20.0f * std::log10 ((a + 1e-6f) / (sl + 1e-6f));
        const float tailDb = 20.0f * std::log10 ((tl + 1e-6f) / (a + 1e-6f));
        const float gd = fxd::clampf (att * trans * 1.5f + sus * tailDb * 1.5f, -24.0f, 24.0f);
        x[i] *= fxd::dbg (gd) * g;
    }
}

} // namespace m32
