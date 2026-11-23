// MoodFilter.h - Mood Filter
// Tipus de la M32: FILT (FX_FILT).
// Models de la WING que el fan servir: MOOD.
//
// Una part de FxProcessor (FxDsp.h): l'estat (filtres, envolupants, línies de retard...) és a la classe i
// es comparteix entre tots els tipus; render() hi crida segons el tipus.
#pragma once
#include "../../FxDsp.h"

namespace m32 {

// Filtre d'estat variable (TPT), 2 o 4 pols
inline float FxProcessor::svfStep (int idx, float x, float g, float k, int mode)
{
    float& s1 = svf[(size_t) idx * 2]; float& s2 = svf[(size_t) idx * 2 + 1];
    const float hp = (x - (2.0f * k + g) * s1 - s2) / (1.0f + 2.0f * k * g + g * g);
    const float bp = g * hp + s1; s1 = g * hp + bp;
    const float lp = g * bp + s2; s2 = g * bp + lp;
    switch (mode) { case 1: return hp; case 2: return bp * 2.0f * k; case 3: return lp + hp; default: return lp; }
}

inline void FxProcessor::moodFilter (float* L, float* R, int n)
{
    const float speed = P (0), depth = P (1) / 100.0f, reso = P (2) / 100.0f, base = P (3), mix = P (5) / 100.0f;
    const int mode = E (4), wave = E (6), poles4 = E (12);
    const float off = P (7) / 360.0f, envMod = P (8) / 100.0f, drive = 1.0f + P (11) / 100.0f * 8.0f;
    const float att = fxd::coefMs (P (9), fs), rel = fxd::coefMs (P (10), fs);
    const float k = 1.0f - 0.97f * reso;           // amortiment (1 = sense ressonància)
    for (int i = 0; i < n; ++i)
    {
        const float e = env[0].process (0.5f * (L[i] + R[i]), att, rel);
        const float m0 = lfo[0].next (speed, fs, wave);
        for (int s = 0; s < 2; ++s)
        {
            const float m = s == 0 ? m0 : lfo[0].at (lfo[0].ph + off, wave);
            const float f = fxd::clampf (base * std::pow (2.0f, depth * 3.0f * m + envMod * 5.0f * std::min (1.0f, e * 3.0f)), 20.0f, (float) fs * 0.45f);
            const float g = std::tan (fxd::kPi * f / (float) fs);
            float& io = (s == 0 ? L[i] : R[i]);
            float x = drive > 1.01f ? std::tanh (io * drive) / std::tanh (drive) : io;
            float y = svfStep (s, x, g, k, mode);
            if (poles4) y = svfStep (2 + s, y, g, k, mode);
            io = io * (1.0f - mix) + y * mix;
        }
    }
}

} // namespace m32
