// Fair.h - Fair Compressor (estèreo, doble i M/S)
// Tipus de la M32: FAC (FX_FAC), FAC2 (FX_FAC2), FAC1M (FX_FAC1M).
// Models de la WING que el fan servir: cap.
//
// Una part de FxProcessor (FxDsp.h): l'estat (filtres, envolupants, línies de retard...) és a la classe i
// es comparteix entre tots els tipus; render() hi crida segons el tipus.
#pragma once
#include "../../FxDsp.h"

namespace m32 {

inline void FxProcessor::fairCore (float* x, float* y, int n, int b, int ci)
{
    if (E (b) == 0) return;
    static const float atts[6] = { 0.2f, 0.2f, 0.4f, 0.4f, 0.4f, 0.2f }, rels[6] = { 300, 800, 2000, 5000, 3000, 2000 };
    const int ti = std::max (0, std::min (5, (int) std::lround (P (b + 3)) - 1));
    const float in = fxd::dbg (P (b + 1) + 10.0f), thr = -P (b + 2) * 3.0f, ratio = 1.5f + P (b + 4) * 0.1f, out = fxd::dbg (P (b + 5));
    const float att = fxd::coefMs (atts[ti], fs), rel = fxd::coefMs (rels[ti], fs);
    const float bal = P (b + 6) / 100.0f, gl = std::min (1.0f, 1.0f - bal), gr = std::min (1.0f, 1.0f + bal);
    for (int i = 0; i < n; ++i)
    {
        const float a = x[i] * in, c = y ? y[i] * in : 0.0f;
        const float g = comps[(size_t) ci].gainFor (std::max (std::abs (a), std::abs (c)), thr, ratio, 8.0f, att, rel) * out;
        x[i] = std::tanh (a * g * 0.9f) / 0.9f * (y ? gl : 1.0f);
        if (y) y[i] = std::tanh (c * g * 0.9f) / 0.9f * gr;
    }
    grMeter = comps[(size_t) ci].grDb;
}

inline void FxProcessor::fair (float* L, float* R, int n, int b, bool, int ci) { fairCore (L, R, n, b, ci); }

inline void FxProcessor::fairMs (float* L, float* R, int n)
{
    auto& m = tmp[0]; auto& s = tmp[1];
    for (int i = 0; i < n; ++i) { m[(size_t) i] = 0.5f * (L[i] + R[i]); s[(size_t) i] = 0.5f * (L[i] - R[i]); }
    fairCore (m.data(), nullptr, n, 0, 0);
    fairCore (s.data(), nullptr, n, 7, 1);
    for (int i = 0; i < n; ++i) { L[i] = m[(size_t) i] + s[(size_t) i]; R[i] = m[(size_t) i] - s[(size_t) i]; }
}

} // namespace m32
