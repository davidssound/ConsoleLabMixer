// Limiter.h - Precision Limiter
// Tipus de la M32: LIM (FX_LIM).
// Models de la WING que el fan servir: LIMITER.
//
// Una part de FxProcessor (FxDsp.h): l'estat (filtres, envolupants, línies de retard...) és a la classe i
// es comparteix entre tots els tipus; render() hi crida segons el tipus.
#pragma once
#include "../../FxDsp.h"

namespace m32 {

inline float FxProcessor::ceilingClip (float x)
{
    constexpr float ceil = 0.94406f, knee = 0.6683f;          // -0,5 dBFS i 3 dB per sota
    const float a = std::abs (x);
    if (a <= knee) return x;
    const float y = knee + (ceil - knee) * std::tanh ((a - knee) / (ceil - knee));
    return x < 0 ? -y : y;
}

inline void FxProcessor::limiter (float* L, float* R, int n)
{
    const float inGain = fxd::dbg (P (0)), out = fxd::dbg (P (1));
    const float ratio = 10.0f + P (2) * 0.9f, knee = P (3);
    const float att = fxd::coefMs (P (4), fs), rel = fxd::coefMs (P (5), fs);
    const bool link = E (6) == 1, autoGain = E (7) == 1;
    // AUTO GAIN: el guany que es treu a OUT GAIN es posa a l'entrada (OUT -6 dB -> +6 dB abans de limitar), com a la
    // taula: el nivell de sortida no canvia i el sostre baixa (més limitació)
    const float in = inGain * (autoGain ? fxd::dbg (-P (1)) : 1.0f);
    float gr = 0.0f;
    for (int i = 0; i < n; ++i)
    {
        const float l = L[i] * in, r = R[i] * in;
        if (link)
        {
            const float g = comps[0].gainFor (std::max (std::abs (l), std::abs (r)), -0.5f, ratio, knee, att, rel);
            L[i] = l * g; R[i] = r * g;
        }
        else
        {
            L[i] = l * comps[0].gainFor (std::abs (l), -0.5f, ratio, knee, att, rel);
            R[i] = r * comps[1].gainFor (std::abs (r), -0.5f, ratio, knee, att, rel);
        }
        // "precision": cap pic per sobre del sostre (-0,5 dBFS); per sota de -3 dB del sostre no toca res
        L[i] = ceilingClip (L[i]) * out;
        R[i] = ceilingClip (R[i]) * out;
        gr = std::min (gr, comps[0].grDb);
    }
    grMeter = gr;
}

} // namespace m32
