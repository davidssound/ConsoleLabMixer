// GatedReverse.h - Gated Reverb i Reverse Reverb
// Tipus de la M32: GATE (FX_GATE), RVRS (FX_RVRS).
// Models de la WING que el fan servir: GATED, REVERSE.
//
// Una part de FxProcessor (FxDsp.h): l'estat (filtres, envolupants, línies de retard...) és a la classe i
// es comparteix entre tots els tipus; render() hi crida segons el tipus.
#pragma once
#include "../../FxDsp.h"

namespace m32 {

// Gated i Reverse: la reverb passa per una envolupant que s'obre amb cada cop d'entrada
inline void FxProcessor::gatedReverse (int t, float* L, float* R, int n)
{
    RP p;
    p.preDelayMs = P (0); p.levelDb = P (5); p.loCut = P (6);
    p.rt60 = 2.5f; p.size = 0.9f;
    const float decayMs = P (1);
    if (t == FX_GATE) { p.diffuse = (P (9) - 1) / 29; p.width = P (4) / 50.0f; p.erLevel = P (3) / 50.0f; p.erLms = 5; p.erRms = 8; }
    else              { p.diffuse = (P (3) - 1) / 29; p.width = P (4) / 50.0f; }
    auto& tmpL = tmp[0]; auto& tmpR = tmp[1];
    for (int i = 0; i < n; ++i) { tmpL[(size_t) i] = L[i]; tmpR[(size_t) i] = R[i]; }
    reverb.process (L, R, L, R, n, p);
    auto& hs0 = eqs[0][0]; auto& hs1 = eqs[1][0];
    hs0.set (4, false, fs, P (7), P (8), 0.7); hs1.set (4, false, fs, P (7), P (8), 0.7);
    const int holdSamples = (int) ms (decayMs);
    const float attC = 1.0f / std::max (1.0f, ms (t == FX_GATE ? std::max (0.5f, P (2)) : 1.0f));
    const float relC = 1.0f / std::max (1.0f, ms (8.0f));
    const float rise = t == FX_RVRS ? 1.0f + P (2) / 10.0f : 1.0f;
    for (int i = 0; i < n; ++i)
    {
        const float lvl = env[0].process (std::max (std::abs (tmpL[(size_t) i]), std::abs (tmpR[(size_t) i])), fxd::coefMs (0.5f, fs), fxd::coefMs (60.0f, fs));
        if (lvl > 0.03f && gateArmed) { gateTimer = holdSamples; gateArmed = false; gateEnv = 0.0f; }
        if (lvl < 0.01f) gateArmed = true;
        float target = 0.0f;
        if (gateTimer > 0)
        {
            --gateTimer;
            if (t == FX_GATE) target = 1.0f;
            else target = std::pow (1.0f - (float) gateTimer / (float) std::max (1, holdSamples), rise);   // pujada (reverse)
        }
        gateEnv += (target - gateEnv) * (target > gateEnv ? (t == FX_GATE ? attC : 0.2f) : relC);
        L[i] = hs0.process (L[i]) * gateEnv;
        R[i] = hs1.process (R[i]) * gateEnv;
    }
}

} // namespace m32
