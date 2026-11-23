// TapDelay.h - 3-Tap Delay i 4-Tap Delay
// Tipus de la M32: 3TAP (FX_3TAP), 4TAP (FX_4TAP).
// Models de la WING que el fan servir: TAP-DL.
//
// Una part de FxProcessor (FxDsp.h): l'estat (filtres, envolupants, línies de retard...) és a la classe i
// es comparteix entre tots els tipus; render() hi crida segons el tipus.
#pragma once
#include "../../FxDsp.h"

namespace m32 {

// 3-Tap / 4-Tap (Rhythm): una línia mono amb diverses lectures panoramitzades
inline void FxProcessor::tapDelay (float* L, float* R, int n, int taps)
{
    auto& d = longLine[0];
    const float time = P (0);
    struct Tap { float delay, gain, pan; } tp[4];
    int nt = 0;
    float feedback, loCut, hiCut;
    bool cross, mono, dry;
    if (taps == 3)
    {
        tp[nt++] = { ms (time), P (1) / 100.0f, P (2) / 100.0f };
        tp[nt++] = { ms (time * factorOf (E (6))), P (7) / 100.0f, P (8) / 100.0f };
        tp[nt++] = { ms (time * factorOf (E (9))), P (10) / 100.0f, P (11) / 100.0f };
        feedback = P (3) / 100.0f; loCut = P (4); hiCut = P (5); cross = E (12) == 1; mono = E (13) == 1; dry = E (14) == 1;
    }
    else
    {
        const float sp = P (5) / 6.0f;
        tp[nt++] = { ms (time), P (1) / 100.0f, 0.0f };
        tp[nt++] = { ms (time * factorOf (E (6))), P (7) / 100.0f, -sp };
        tp[nt++] = { ms (time * factorOf (E (8))), P (9) / 100.0f, sp };
        tp[nt++] = { ms (time * factorOf (E (10))), P (11) / 100.0f, -sp * 0.5f };
        feedback = P (2) / 100.0f; loCut = P (3); hiCut = P (4); cross = E (12) == 1; mono = E (13) == 1; dry = E (14) == 1;
    }
    bq[0].setPass (true, fs, loCut, 0.707); bq[1].setPass (false, fs, std::min (hiCut, (float) fs * 0.45f), 0.707);
    float gl[4], gr[4];
    for (int k = 0; k < nt; ++k)
    {
        float pan = fxd::clampf (tp[k].pan, -1.0f, 1.0f);
        if (cross && k > 0) pan = -pan;
        const float th = (pan + 1.0f) * 0.25f * fxd::kPi;
        gl[k] = tp[k].gain * std::cos (th) * 1.41421f; gr[k] = tp[k].gain * std::sin (th) * 1.41421f;
        tp[k].delay = fxd::clampf (tp[k].delay, 1.0f, d.maxDelay());
    }
    for (int i = 0; i < n; ++i)
    {
        const float in = 0.5f * (L[i] + R[i]);
        float wl = 0.0f, wr = 0.0f;
        for (int k = 0; k < nt; ++k) { const float y = d.read (tp[k].delay); wl += y * gl[k]; wr += y * gr[k]; }
        const float f = bq[1].process (bq[0].process (d.read (tp[0].delay))) * feedback;
        d.push (in + f);
        if (mono) wl = wr = 0.5f * (wl + wr);
        L[i] = (dry ? L[i] : 0.0f) + wl;
        R[i] = (dry ? R[i] : 0.0f) + wr;
    }
}

} // namespace m32
