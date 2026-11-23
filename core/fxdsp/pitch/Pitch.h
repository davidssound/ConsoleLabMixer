// Pitch.h - Stereo Pitch i Dual Pitch
// Tipus de la M32: PIT (FX_PIT), PIT2 (FX_PIT2).
// Models de la WING que el fan servir: DOUBLE, PITCH.
//
// Una part de FxProcessor (FxDsp.h): l'estat (filtres, envolupants, línies de retard...) és a la classe i
// es comparteix entre tots els tipus; render() hi crida segons el tipus.
#pragma once
#include "../../FxDsp.h"

namespace m32 {

inline void FxProcessor::pitchShift (float* L, float* R, int n, bool dual)
{
    const float window = ms (50.0f);
    const int voices = dual ? 2 : 1;
    float ratio[2], delay[2], gain[2], gl[2], gr[2], mix[2];
    for (int v = 0; v < voices; ++v)
    {
        const int b = v * 6;
        ratio[v] = std::pow (2.0f, (P (b) + P (b + 1) / 100.0f) / 12.0f);
        delay[v] = ms (P (b + 2));
        gain[v] = P (b + 3) / 100.0f;
        const float th = (P (b + 4) / 100.0f + 1.0f) * 0.25f * fxd::kPi;
        gl[v] = std::cos (th) * 1.41421f; gr[v] = std::sin (th) * 1.41421f;
        mix[v] = P (b + 5) / 100.0f;
    }
    if (dual) { bq[0].setPass (false, fs, std::min (P (12), (float) fs * 0.45f), 0.707); bq[1].setPass (false, fs, std::min (P (12), (float) fs * 0.45f), 0.707); }
    for (int i = 0; i < n; ++i)
    {
        float wl = 0.0f, wr = 0.0f;
        if (! dual)
        {
            wl = pitch[0].process (L[i], ratio[0], delay[0], window) * gain[0] * gl[0];
            wr = pitch[1].process (R[i], ratio[0], delay[0], window) * gain[0] * gr[0];
            L[i] = L[i] * (1.0f - mix[0]) + wl * mix[0];
            R[i] = R[i] * (1.0f - mix[0]) + wr * mix[0];
        }
        else
        {
            const float in = 0.5f * (L[i] + R[i]);
            const float a = pitch[0].process (in, ratio[0], delay[0], window) * gain[0] * mix[0];
            const float c = pitch[1].process (in, ratio[1], delay[1], window) * gain[1] * mix[1];
            wl = bq[0].process (a * gl[0] + c * gl[1]);
            wr = bq[1].process (a * gr[0] + c * gr[1]);
            const float dry = 1.0f - 0.5f * (mix[0] + mix[1]);
            L[i] = L[i] * dry + wl;
            R[i] = R[i] * dry + wr;
        }
    }
}

} // namespace m32
