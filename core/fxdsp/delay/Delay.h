// Delay.h - Stereo Delay
// Tipus de la M32: DLY (FX_DLY).
// Models de la WING que el fan servir: BBD-DL, OILCAN, ST-DL, TAPE-DL.
// delayCommon() també el fan servir els combinats (delay/Combo.h).
//
// Una part de FxProcessor (FxDsp.h): l'estat (filtres, envolupants, línies de retard...) és a la classe i
// es comparteix entre tots els tipus; render() hi crida segons el tipus.
#pragma once
#include "../../FxDsp.h"

namespace m32 {

inline void FxProcessor::stereoDelay (float* L, float* R, int n)
{
    const float mix = P (0) / 100.0f;
    const int mode = E (2);
    float dL = ms (P (1) * factorOf (E (3))), dR = ms (P (1) * factorOf (E (4)));
    if (P (5) > 0) dR += ms (P (5)); else dL += ms (-P (5));
    delayCommon (L, R, n, dL, dR, mode, P (9) / 100.0f, P (10) / 100.0f, P (8), P (11), P (6), P (7), mix);
}

// mode: 0 ST, 1 X (realimentació creuada), 2 M (entrada mono)
inline void FxProcessor::delayCommon (float* L, float* R, int n, float dL, float dR, int mode, float fbL, float fbR,
                  float fbLoHz, float fbHiHz, float loCut, float hiCut, float mix)
{
    auto& a = longLine[0]; auto& b = longLine[1];
    dL = fxd::clampf (dL, 1.0f, a.maxDelay()); dR = fxd::clampf (dR, 1.0f, b.maxDelay());
    bq[0].setPass (true, fs, fbLoHz, 0.707); bq[1].setPass (true, fs, fbLoHz, 0.707);
    bq[2].setPass (false, fs, std::min (fbHiHz, (float) fs * 0.45f), 0.707); bq[3].setPass (false, fs, std::min (fbHiHz, (float) fs * 0.45f), 0.707);
    bq[4].setPass (true, fs, loCut, 0.707); bq[5].setPass (true, fs, loCut, 0.707);
    bq[6].setPass (false, fs, std::min (hiCut, (float) fs * 0.45f), 0.707); bq[7].setPass (false, fs, std::min (hiCut, (float) fs * 0.45f), 0.707);
    for (int i = 0; i < n; ++i)
    {
        float inL = L[i], inR = R[i];
        if (mode == 2) inL = inR = 0.5f * (inL + inR);
        const float yl = a.read (dL), yr = b.read (dR);
        const float fl = bq[2].process (bq[0].process (mode == 1 ? yr : yl)) * fbL;
        const float fr = bq[3].process (bq[1].process (mode == 1 ? yl : yr)) * fbR;
        a.push (inL + fl);
        b.push ((mode == 1 ? 0.0f : inR) + fr);
        const float wl = bq[6].process (bq[4].process (yl)), wr = bq[7].process (bq[5].process (yr));
        L[i] = L[i] * (1.0f - mix) + wl * mix;
        R[i] = R[i] * (1.0f - mix) + wr * mix;
    }
}

} // namespace m32
