// PIA - PIA 560 GEQ (manual de la WING, capítol 11)
// Processador propi: 10 campanes d'una octava (31 Hz ... 16 kHz) amb "Q proporcional", com l'API 560: com més
// guany, més estreta. Mesurada amb el Waves API-560 (novembre de 2026): Q 0,25 fins a ~3 dB de guany, 0,3 a 5 dB i
// 0,6 a 12 dB (igual realçant que retallant; error de l'ajust < 0,25 dB). Abans feia servir el GEQ de 31 bandes de la
// M32, amb bandes d'un terç d'octava: molt més estretes.
// (El Waves fa un guany més baix que el que diu el control, fora dels extrems: +9,6 al control fa +5 dB. Aquí, el
// valor és el guany al centre de la banda.)
#pragma once
#include "../Common.h"

namespace wing::fx {

inline bool piaNative (const FxRead& r, NativeCfg& n)
{
    static const char* bands[10] = { "31", "63", "125", "250", "500", "1k", "2k", "4k", "8k", "16k" };
    static const double freqs[10] = { 31.0, 63.0, 125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0, 16000.0 };
    n.eqOn = true;
    n.eqMix = (float) (r.num ("mix", 100) / 100.0);
    for (int k = 0; k < 10; ++k)
    {
        const double g = std::clamp (r.num (bands[k], 0), -12.0, 12.0);
        if (std::abs (g) < 0.01) continue;
        addBand (n, kPEQ, freqs[k], g, lerpTable ({ { 0.0, 0.25 }, { 3.0, 0.25 }, { 5.0, 0.3 }, { 12.0, 0.6 } }, std::abs (g)));
    }
    n.outDb = (float) r.num ("g", 0);
    return true;
}

inline FxModel pia()
{
    std::vector<FxP> p { P ("mix", "MIX", 0, 200, 100, false, "%", none), P ("g", "GAIN", -12, 12, 0, false, "dB", none) };
    static const char* bands[10] = { "31", "63", "125", "250", "500", "1k", "2k", "4k", "8k", "16k" };
    for (int k = 0; k < 10; ++k) p.push_back (P (bands[k], bands[k], -12, 12, 0, false, "dB", none));
    return nativeModel ("PIA", "PIA 560 GEQ", "EQ", std::move (p), piaNative);
}

} // namespace wing::fx
