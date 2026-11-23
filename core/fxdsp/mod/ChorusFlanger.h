// ChorusFlanger.h - Stereo Chorus i Stereo Flanger
// Tipus de la M32: CRS (FX_CRS), FLNG (FX_FLNG).
// Models de la WING que el fan servir: CHORUS, FLANGER.
// Els paràmetres de cada un es passen des de render() (FxDsp.h).
//
// Una part de FxProcessor (FxDsp.h): l'estat (filtres, envolupants, línies de retard...) és a la classe i
// es comparteix entre tots els tipus; render() hi crida segons el tipus.
#pragma once
#include "../../FxDsp.h"

namespace m32 {

inline void FxProcessor::chorusFlanger (float* L, float* R, int n, bool flanger, float speed, float depthL, float depthR, float delayL, float delayR,
                    float mixPct, float loCut, float hiCut, float phaseDeg, float wave, float spread, float feedPct,
                    float fbLoHz, float fbHiHz)
{
    const float mix = mixPct / 100.0f;
    const float width = spread / 50.0f;
    const float fb = flanger ? feedPct / 100.0f : 0.0f;
    for (int s = 0; s < 2; ++s)
    {
        mod[s].fbLo.setPass (true, fs, fbLoHz, 0.707);
        mod[s].fbHi.setPass (false, fs, std::min (fbHiHz, (float) fs * 0.45f), 0.707);
    }
    bq[0].setPass (true, fs, loCut, 0.707); bq[1].setPass (true, fs, loCut, 0.707);
    bq[2].setPass (false, fs, std::min (hiCut, (float) fs * 0.45f), 0.707); bq[3].setPass (false, fs, std::min (hiCut, (float) fs * 0.45f), 0.707);
    const float baseL = ms (delayL), baseR = ms (delayR);
    const float ampL = baseL * 0.9f * depthL / 100.0f, ampR = baseR * 0.9f * depthR / 100.0f;
    const float wv = wave / 100.0f, off = phaseDeg / 360.0f;
    for (int i = 0; i < n; ++i)
    {
        const float sL = lfo[0].next (speed, fs, 0), tL = lfo[0].at (lfo[0].ph, 1);
        const float sR = lfo[0].at (lfo[0].ph + off, 0), tR = lfo[0].at (lfo[0].ph + off, 1);
        const float mL = sL * (1.0f - wv) + tL * wv, mR = sR * (1.0f - wv) + tR * wv;
        float wl = mod[0].process (L[i], baseL + ampL * mL, fb);
        float wr = mod[1].process (R[i], baseR + ampR * mR, fb);
        wl = bq[2].process (bq[0].process (wl)); wr = bq[3].process (bq[1].process (wr));
        const float mid = 0.5f * (wl + wr), side = 0.5f * (wl - wr) * width;
        wl = mid + side; wr = mid - side;
        L[i] = L[i] * (1.0f - mix) + wl * mix;
        R[i] = R[i] * (1.0f - mix) + wr * mix;
    }
}

} // namespace m32
