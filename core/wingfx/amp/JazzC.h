// JAZZC - Jazz Clean Amp (manual de la WING, 11.10)
// Processador propi (AmpCore.h), calibrat amb el Waves GTR Amp Mono, tipus "Clean" (FxProbe, novembre de 2026).
// Un amplificador net i molt brillant: els aguts pugen abans de saturar (+20 dB a 8 kHz sense caixa) i són el primer
// que distorsiona. VOLUME no canvia el guany amb poc senyal (1,8 dB): mou on comença a saturar (2,5 dB per pas).
// Error que queda (DRIVE 1 i 5, sense caixa): guany a 1 kHz < 0,5 dB fins a -6 dBFS (a 0 dBFS, 1,4 dB de més
// compressió amb VOLUME 1); THD dins d'un factor 1,5 (5,2 % contra 3,4 % a -6 dBFS amb VOLUME 5); resposta < 0,5 dB.
// La caixa (2x12 oberta, la del GTR amb aquest amplificador): 1,8 dB rms.
// SUPOSICIÓ: BRI (no és al GTR) = +6 dB d'aguts (prestatge a 2,5 kHz) abans de saturar.
#pragma once
#include "AmpCore.h"

namespace wing::fx {

inline const AmpVoice& jazzcVoice()
{
    static const AmpVoice v {
        { { kAHs, 2229, 11.42f, 0.850f }, { kAPk, 13237, 12.04f, 0.421f } },
        { { kAHp2, 36, 0.00f, 0.464f }, { kALs, 737, -3.27f, 1.099f }, { kAPk, 2753, -1.93f, 2.271f },
          { kAHs, 12227, 6.55f, 0.975f } },
        { { kAHp2, 48, 0.00f, 1.273f }, { kAPk, 86, 8.68f, 1.926f }, { kAPk, 305, 7.68f, 0.777f },
          { kALp2, 4773, 0.00f, 1.029f }, { kAPk, 9565, -18.00f, 1.108f }, { kAPk, 1244, -1.51f, 0.896f } },
        -3.18,
        6.57, 2.460,
        -4.50, -2.452,
        0.194, 0.033 };
    return v;
}

inline bool jazzcNative (const FxRead& r, NativeCfg& n)
{
    ampSetup (n, jazzcVoice(), r.num ("vol", 5), r.flag ("cab", true), ampLevelDb (r.num ("out", 5), 5));
    if (r.flag ("bri", false)) ampPre (n, kAHs, 2500, 6.0, 0.7);
    ampBass (n, r.num ("bass", 5));
    ampMid (n, r.num ("mid", 5));
    ampTreble (n, r.num ("treb", 5));
    return true;
}

inline FxModel jazzc()
{
    return nativeModel ("JAZZC", "Jazz Clean Amp", "AMP", {
        P ("vol", "VOLUME", 0, 10, 5, false, "", none),
        P ("bass", "BASS", 0, 10, 5, false, "", none),
        P ("mid", "MIDDLE", 0, 10, 5, false, "", none),
        P ("treb", "TREBLE", 0, 10, 5, false, "", none),
        P ("out", "OUTPUT GAIN", 0, 10, 5, false, "", none),
        B ("bri", "BRI", false, none),
        B ("cab", "CABINET", true, none) }, jazzcNative);
}

} // namespace wing::fx
