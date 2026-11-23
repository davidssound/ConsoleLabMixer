// UKROCK - UK Rock Amp (manual de la WING, 11.10)
// Processador propi (AmpCore.h), calibrat amb el Waves GTR Amp Mono, tipus "Edgy" (FxProbe, novembre de 2026).
// ANGEL (Angel.h) fa servir els mateixos paràmetres i n'hi afegeix tres.
// Abans de saturar: greus fora (-15 dB a 63 Hz) i aguts amunt (+9 dB a 4-8 kHz); després, un cop de greus a 64 Hz.
// Saturació a mig camí entre tanh i retall, amb harmònics parells (h2 només 10 dB per sota de h3). Té compressió abans
// de saturar (el "sag": a partir de -23 dBFS, 8,5:1): per això, amb GAIN baix la sortida es queda quieta amb poca
// distorsió (8 %). GAIN: +2,6 dB per pas fins a la saturació, -1,1 dB després (amb poc senyal, +1,5 dB per pas).
// Error que queda (GAIN 1 i 5, sense caixa): guany a 1 kHz < 1 dB (a -24 dBFS amb GAIN 1, 1,1 dB); THD 1,5 vegades
// més a -30/-24 dBFS amb GAIN 5 (10 % contra 6 %), la resta < 3 punts; resposta 0,5 dB rms.
// La caixa: la 2x12 oberta del GTR (amb aquest amplificador no se n'ha mesurat cap altra).
// SUPOSICIONS: MASTER = 2,4 dB per pas després de saturar (el GTR no en té); SAG escala la compressió mesurada
// (0 = sense, 5 = la mesurada, 10 = el doble de relació).
#pragma once
#include "AmpCore.h"

namespace wing::fx {

// Els paràmetres que comparteixen UKROCK i ANGEL
inline std::vector<FxP> ukRockParams()
{
    return { P ("gain", "GAIN", 0, 10, 5, false, "", none), P ("bass", "BASS", 0, 10, 5, false, "", none),
             P ("mid", "MIDDLE", 0, 10, 5, false, "", none), P ("treb", "TREBLE", 0, 10, 5, false, "", none),
             P ("pres", "PRESENCE", 0, 10, 5, false, "", none), P ("mstr", "MASTER", 0, 10, 5, false, "", none),
             P ("out", "OUTPUT GAIN", 0, 10, 5, false, "", none), P ("sag", "SAG", 0, 10, 5, false, "", none),
             B ("cab", "CABINET", true, none) };
}

// El que fan igual UKROCK i ANGEL (abans dels interruptors de l'ANGEL)
inline void ukRockCommon (const FxRead& r, NativeCfg& n, const AmpVoice& v)
{
    ampSetup (n, v, r.num ("gain", 5), r.flag ("cab", true), ampLevelDb (r.num ("out", 5), 5), 0.0, ampLevelDb (r.num ("mstr", 5), 5));
    ampSag (n, v, r.num ("sag", 5), 5);
    ampBass (n, r.num ("bass", 5));
    ampMid (n, r.num ("mid", 5));
    ampTreble (n, r.num ("treb", 5));
    ampPresence (n, r.num ("pres", 5));
}

inline const AmpVoice& ukRockVoice()
{
    static const AmpVoice v {
        { { kALs, 148, -16.91f, 0.384f }, { kAHs, 1862, 7.15f, 0.654f }, { kAPk, 5095, 3.99f, 1.606f } },
        { { kAHp2, 43, 0.00f, 0.212f }, { kAPk, 66, 15.35f, 0.545f }, { kAHs, 6841, 4.10f, 0.576f },
          { kAPk, 5539, -9.52f, 8.000f } },
        ampCab2x12(),
        -1.87,
        32.05, 2.578,
        -17.44, -1.077,
        0.347, 0.081,
        -22.65, 8.33 };
    return v;
}

inline bool ukRockNative (const FxRead& r, NativeCfg& n)
{
    ukRockCommon (r, n, ukRockVoice());
    return true;
}

inline FxModel ukrock()
{
    return nativeModel ("UKROCK", "UK Rock Amp", "AMP", ukRockParams(), ukRockNative);
}

} // namespace wing::fx
