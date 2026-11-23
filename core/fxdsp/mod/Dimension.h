// Dimension.h - Dimensional Chorus
// Tipus de la M32: DIMC (FX_DIMC).
// Models de la WING que el fan servir: DIMCRS.
//
// Una part de FxProcessor (FxDsp.h): l'estat (filtres, envolupants, línies de retard...) és a la classe i
// es comparteix entre tots els tipus; render() hi crida segons el tipus.
#pragma once
#include "../../FxDsp.h"

namespace m32 {

inline void FxProcessor::dimension (float* L, float* R, int n)
{
    if (E (0) == 0) return;
    // Mesurat amb l'UADx Studio D (Roland Dimension D): la profunditat és gairebé la mateixa als quatre modes (una
    // mica menys al 4), i la velocitat, 0,27 Hz als modes 1 i 2 i 0,56 Hz als 3 i 4 (combinats: la més ràpida)
    const bool m1 = E (3) != 0, m2 = E (4) != 0, m3 = E (5) != 0, m4 = E (6) != 0;
    const float depth = (m1 || m2 || m3) ? 0.55f : (m4 ? 0.35f : 0.0f);
    const float rate = (m3 || m4) ? 0.56f : 0.27f;
    const bool mono = E (1) == 0, dry = E (2) == 1;
    const float base = ms (7.0f), amp = ms (2.0f) * depth;
    for (int i = 0; i < n; ++i)
    {
        float a = L[i], b = R[i];
        if (mono) a = b = 0.5f * (a + b);
        const float m = lfo[0].next (rate, fs, 1);
        const float wl = mod[0].process (a, base + amp * m, 0.0f);
        const float wr = mod[1].process (b, base - amp * m, 0.0f);
        L[i] = (dry ? a : 0.0f) + wl * 0.7f - wr * 0.2f;
        R[i] = (dry ? b : 0.0f) + wr * 0.7f - wl * 0.2f;
    }
}

} // namespace m32
