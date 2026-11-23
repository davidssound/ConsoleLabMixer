// Combo.h - Combinats: Delay + Chamber, Chorus + Chamber, Flanger + Chamber, Delay + Chorus, Delay + Flanger
// Tipus de la M32: D/RV (FX_DRV_CHAM), CR/R (FX_CR_R), FL/R (FX_FL_R), D/CR (FX_D_CR), D/FL (FX_D_FL).
// Models de la WING que el fan servir: cap.
// Fan servir delayCommon() (delay/Delay.h), chorusFlanger() (mod/ChorusFlanger.h) i el motor de reverb.
//
// Una part de FxProcessor (FxDsp.h): l'estat (filtres, envolupants, línies de retard...) és a la classe i
// es comparteix entre tots els tipus; render() hi crida segons el tipus.
#pragma once
#include "../../FxDsp.h"

namespace m32 {

inline void FxProcessor::combo (int t, float* L, float* R, int n)
{
    auto& aL = tmp[0]; auto& aR = tmp[1]; auto& bL = tmp[2]; auto& bR = tmp[3];
    for (int i = 0; i < n; ++i) { aL[(size_t) i] = bL[(size_t) i] = L[i]; aR[(size_t) i] = bR[(size_t) i] = R[i]; }
    const bool hasDelay = t == FX_DRV_CHAM || t == FX_D_CR || t == FX_D_FL;
    if (hasDelay)
    {
        const float time = P (0);
        const int pat = E (1);
        const float dL = ms (time), dR = ms (time * patternOf (pat));
        const float fbk = P (3) / 100.0f, xf = P (4) / 100.0f;
        delayCommon (aL.data(), aR.data(), n, dL, dR, (pat >= 7 || xf > 0.5f) ? 1 : 0, fbk, fbk, 20.0f, P (2), 20.0f, 20000.0f, 1.0f);
    }
    else if (t == FX_CR_R)
        chorusFlanger (aL.data(), aR.data(), n, false, P (0), P (1), P (1), P (2), P (2) * 1.1f, 100, 20, 20000, P (3), P (4), 50, 0, 20, 20000);
    else
        chorusFlanger (aL.data(), aR.data(), n, true, P (0), P (1), P (1), P (2), P (2) * 1.1f, 100, 20, 20000, P (3), 0, 50, P (4), 20, 20000);

    if (t == FX_D_CR)
        chorusFlanger (bL.data(), bR.data(), n, false, P (6), P (7), P (7), P (8), P (8) * 1.1f, 100, 20, 20000, P (9), P (10), 50, 0, 20, 20000);
    else if (t == FX_D_FL)
        chorusFlanger (bL.data(), bR.data(), n, true, P (6), P (7), P (7), P (8), P (8) * 1.1f, 100, 20, 20000, P (9), 0, 50, P (10), 20, 20000);
    else
    {
        RP p;
        p.preDelayMs = P (6); p.rt60 = P (7); p.size = sizeScale (P (8), 2, 100, 0.4f, 1.3f); p.dampHz = P (9); p.loCut = P (10);
        p.diffuse = 0.7f; p.erLevel = 0.3f; p.erLms = 7; p.erRms = 11;
        reverb.process (bL.data(), bR.data(), bL.data(), bR.data(), n, p);
    }
    const float bal = P (5) / 100.0f, mix = P (11) / 100.0f;
    const float ga = std::min (1.0f, 1.0f - bal), gb = std::min (1.0f, 1.0f + bal);
    for (int i = 0; i < n; ++i)
    {
        L[i] = L[i] * (1.0f - mix) + (aL[(size_t) i] * ga + bL[(size_t) i] * gb) * mix;
        R[i] = R[i] * (1.0f - mix) + (aR[(size_t) i] * ga + bR[(size_t) i] * gb) * mix;
    }
}

} // namespace m32
