// ModDelay.h - Modulation Delay
// Tipus de la M32: MODD (FX_MODD).
// Models de la WING que el fan servir: DEL/REV.
//
// Una part de FxProcessor (FxDsp.h): l'estat (filtres, envolupants, línies de retard...) és a la classe i
// es comparteix entre tots els tipus; render() hi crida segons el tipus.
#pragma once
#include "../../FxDsp.h"

namespace m32 {

inline void FxProcessor::modDelay (float* L, float* R, int n)
{
    static const float df[4] = { 1.0f, 0.5f, 2.0f / 3.0f, 1.5f };
    auto& dL = tmp[0]; auto& dR = tmp[1]; auto& rL = tmp[2]; auto& rR = tmp[3];
    const bool serial = E (7) == 1;
    // Retard amb modulació (la modulació mou el temps de lectura)
    auto& a = longLine[0]; auto& b = longLine[1];
    const float tL = ms (P (0)), tR = ms (P (0) * df[std::max (0, std::min (3, E (1)))]);
    const float fbk = P (2) / 100.0f, amp = ms (4.0f) * P (5) / 100.0f;
    bq[0].setPass (true, fs, P (3), 0.707); bq[1].setPass (true, fs, P (3), 0.707);
    bq[2].setPass (false, fs, std::min (P (4), (float) fs * 0.45f), 0.707); bq[3].setPass (false, fs, std::min (P (4), (float) fs * 0.45f), 0.707);
    for (int i = 0; i < n; ++i)
    {
        const float m = lfo[0].next (P (6), fs, 0) * amp;
        const float yl = a.read (fxd::clampf (tL + m, 1.0f, a.maxDelay())), yr = b.read (fxd::clampf (tR - m, 1.0f, b.maxDelay()));
        a.push (L[i] + bq[2].process (bq[0].process (yl)) * fbk);
        b.push (R[i] + bq[3].process (bq[1].process (yr)) * fbk);
        dL[(size_t) i] = yl; dR[(size_t) i] = yr;
        rL[(size_t) i] = serial ? yl : L[i]; rR[(size_t) i] = serial ? yr : R[i];
    }
    RP p;
    static const float sizes[3] = { 0.4f, 0.8f, 1.4f };
    p.size = sizes[std::max (0, std::min (2, E (8)))]; p.rt60 = P (9) * 0.35f; p.dampHz = P (10); p.diffuse = 0.7f;
    reverb.process (rL.data(), rR.data(), rL.data(), rR.data(), n, p);
    const float bal = P (11) / 100.0f, mix = P (12) / 100.0f;
    const float gd = std::min (1.0f, 1.0f - bal), gr = std::min (1.0f, 1.0f + bal);
    for (int i = 0; i < n; ++i)
    {
        L[i] = L[i] * (1.0f - mix) + (dL[(size_t) i] * gd + rL[(size_t) i] * gr) * mix;
        R[i] = R[i] * (1.0f - mix) + (dR[(size_t) i] * gd + rR[(size_t) i] * gr) * mix;
    }
}

} // namespace m32
