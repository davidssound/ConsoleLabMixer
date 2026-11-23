// Exciter.h - Exciter (estèreo i doble)
// Tipus de la M32: EXC (FX_EXC), EXC2 (FX_EXC2).
// Models de la WING que el fan servir: EXCITER.
//
// Una part de FxProcessor (FxDsp.h): l'estat (filtres, envolupants, línies de retard...) és a la classe i
// es comparteix entre tots els tipus; render() hi crida segons el tipus.
#pragma once
#include "../../FxDsp.h"

namespace m32 {

inline void FxProcessor::exciter (float* x, int b, int n, int s)
{
    const float tune = P (b), peakQ = 0.6f + P (b + 1) / 100.0f * 3.0f, zero = P (b + 2) / 100.0f;
    const float timbre = P (b + 3) / 50.0f, drive = 1.0f + P (b + 4) / 100.0f * 10.0f, mix = P (b + 5) / 100.0f;
    const bool solo = E (b + 6) == 1;
    bq[s * 2].setPass (true, fs, std::min (tune * (1.0f - 0.5f * zero), (float) fs * 0.45f), peakQ);
    bq[s * 2 + 1].setPass (true, fs, std::min (tune, (float) fs * 0.45f), 0.707);
    for (int i = 0; i < n; ++i)
    {
        const float h = bq[s * 2].process (x[i]) * drive;
        const float odd = std::tanh (h), even = std::tanh (h + 0.5f * h * h) - std::tanh (0.5f * h * h);
        const float harm = bq[s * 2 + 1].process (odd * (0.5f - 0.5f * timbre) + even * (0.5f + 0.5f * timbre)) / std::sqrt (drive);
        x[i] = (solo ? 0.0f : x[i]) + harm * mix;
    }
}

} // namespace m32
