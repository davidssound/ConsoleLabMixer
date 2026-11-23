// DeEsser.h - Dual DeEsser i Stereo DeEsser
// Tipus de la M32: DES2 (FX_DES2), DES (FX_DES).
// Models de la WING que el fan servir: DE-S2.
// Deixa la reducció de cada banda a bandGr (la vista d'efectes de la M32 la dibuixa al costat de cada control).
//
// Una part de FxProcessor (FxDsp.h): l'estat (filtres, envolupants, línies de retard...) és a la classe i
// es comparteix entre tots els tipus; render() hi crida segons el tipus.
#pragma once
#include "../../FxDsp.h"

namespace m32 {

inline void FxProcessor::deEsser (float* L, float* R, int n, bool dual)
{
    const bool ms = ! dual && E (5) == 1;
    for (int s = 0; s < 2; ++s)
    {
        const bool male = dual ? E (4 + s) == 1 : E (4) == 1;
        const float loF = male ? 3500.0f : 4500.0f, hiF = male ? 7000.0f : 9000.0f;
        const float loAmt = P (s * 2), hiAmt = P (s * 2 + 1);
        bq[s * 2].setPass (true, fs, loF, 0.9);
        float sum = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            const float v = ms ? (s == 0 ? 0.5f * (L[i] + R[i]) : 0.5f * (L[i] - R[i])) : (s == 0 ? L[i] : R[i]);
            sum = std::max (sum, env[s].process (bq[s * 2].process (v), fxd::coefMs (1.0f, fs), fxd::coefMs (60.0f, fs)));
        }
        const float over = std::max (0.0f, 20.0f * std::log10 (std::max (sum, 1e-6f)) + 30.0f);
        const float red = std::min (1.0f, over / 20.0f);
        bandGr[s * 2] = -loAmt * 0.5f * red;
        bandGr[s * 2 + 1] = -hiAmt * 0.5f * red;
        eqs[(size_t) s][0].set (2, false, fs, loF, bandGr[s * 2], 1.5);
        eqs[(size_t) s][1].set (4, false, fs, std::min (hiF, (float) fs * 0.45f), bandGr[s * 2 + 1], 0.7);
    }
    grMeter = std::min (std::min (bandGr[0], bandGr[1]), std::min (bandGr[2], bandGr[3]));
    for (int i = 0; i < n; ++i)
    {
        if (ms)
        {
            float m = 0.5f * (L[i] + R[i]), sd = 0.5f * (L[i] - R[i]);
            m = eqs[0][1].process (eqs[0][0].process (m)); sd = eqs[1][1].process (eqs[1][0].process (sd));
            L[i] = m + sd; R[i] = m - sd;
        }
        else
        {
            L[i] = eqs[0][1].process (eqs[0][0].process (L[i]));
            R[i] = eqs[1][1].process (eqs[1][0].process (R[i]));
        }
    }
}

} // namespace m32
