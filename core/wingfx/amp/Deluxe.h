// DELUXE - Deluxe Amp (manual de la WING, 11.10)
// Processador propi (AmpCore.h), calibrat amb el Waves GTR Amp Mono, tipus "Punchy" (FxProbe, novembre de 2026).
// Del tot net (THD < 0,01 %) fins que retalla de cop (retall dur). Tota la veu va abans del retall: greus retallats
// (-14 dB a 63 Hz) i aguts amunt (+13 dB a 8 kHz). VOLUME no canvia el guany amb poc senyal (3,8 dB): mou on retalla
// (2,4 dB per pas; amb 1, a -4 dBFS; amb 5, a -14 dBFS).
// Error que queda (VOLUME 1 i 5, sense caixa): guany a 1 kHz < 0,6 dB a tots els nivells; THD saturat 10-15 % per sota
// (35 % contra 40 %); resposta 0,6 dB rms. La caixa (2x12 oberta): 3 dB rms (ressonàncies estretes).
// SUPOSICIÓ: SAG (no és al GTR, que no comprimeix). Fins al valor per defecte no fa res; per sobre, comprimeix.
#pragma once
#include "AmpCore.h"

namespace wing::fx {

inline const AmpVoice& deluxeVoice()
{
    static const AmpVoice v {
        { { kAHp2, 63, 0.00f, 0.467f }, { kALs, 314, -6.90f, 0.233f }, { kAHs, 2302, 13.72f, 0.566f },
          { kAPk, 6844, -1.88f, 7.506f } },
        {},
        ampCab2x12(),
        -1.87,
        13.40, 2.438,
        -9.66, -2.454,
        0.996, 0.040 };
    return v;
}

inline bool deluxeNative (const FxRead& r, NativeCfg& n)
{
    ampSetup (n, deluxeVoice(), r.num ("vol", 5.5), r.flag ("cab", true), ampLevelDb (r.num ("out", 5.5), 5.5));
    ampSag (n, deluxeVoice(), r.num ("sag", 5.5), 5.5);
    ampBass (n, r.num ("bass", 5.5));
    ampTreble (n, r.num ("treb", 5.5));
    return true;
}

inline FxModel deluxe()
{
    return nativeModel ("DELUXE", "Deluxe Amp", "AMP", {
        P ("vol", "VOLUME", 0, 10, 5.5, false, "", none),
        P ("bass", "BASS", 0, 10, 5.5, false, "", none),
        P ("treb", "TREBLE", 0, 10, 5.5, false, "", none),
        P ("out", "OUTPUT GAIN", 0, 10, 5.5, false, "", none),
        P ("sag", "SAG", 0, 10, 5.5, false, "", none),
        B ("cab", "CABINET", true, none) }, deluxeNative);
}

} // namespace wing::fx
