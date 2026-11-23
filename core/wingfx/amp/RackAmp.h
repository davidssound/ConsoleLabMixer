// RACKAMP - Rack Amp (manual de la WING, 11.10)
// Processador propi (AmpCore.h), calibrat amb el Waves GTR Amp Mono, tipus "Modern" (FxProbe, novembre de 2026).
// Alt guany i molt ajustat: un passa-alts de 6 dB/oct a 600 Hz abans de retallar, retall dur i simètric (34 dB de
// guany amb poc senyal amb DRIVE 5; la sortida es queda a -17 dBFS) i, després, els greus molt fora (-22 dB a 63 Hz,
// dos passa-alts a 156 Hz), una punta a 2,1 kHz i els aguts avall. DRIVE: 2,3 dB per pas.
// Error que queda (DRIVE 1 i 5, sense caixa): guany a 1 kHz < 0,8 dB; resposta 1 dB rms. THD: 58 % contra 90 %. El GTR
// fa més harmònics que una ona quadrada (h3 a -2 dB, h5 a -7 dB): deu tenir més d'una etapa de retall amb filtres pel
// mig. Amb una sola etapa no s'hi arriba.
// La caixa: la 2x12 oberta del GTR.
// SUPOSICIONS (el GTR no els té; es fan servir com al motor de la M32): PRE AMP = 1,5 dB per pas més abans de
// retallar; BUZZ = campana a 2,5 kHz abans de retallar (1,6 dB per pas); PUNCH = campana a 150 Hz abans de retallar
// (1,6 dB per pas); CRUNCH: per sota de 5, retall més suau; per sobre, asimètric (harmònics parells). LO EQ i HI EQ
// = BASS i TREBLE del GTR.
#pragma once
#include "AmpCore.h"

namespace wing::fx {

inline const AmpVoice& rackAmpVoice()
{
    static const AmpVoice v {
        { { kAHp1, 601, 0.00f, 1.000f } },
        { { kAHp2, 148, 0.00f, 0.599f }, { kAHp2, 22, 0.00f, 0.200f }, { kAPk, 2154, 12.38f, 8.000f },
          { kAPk, 4363, 6.44f, 0.987f }, { kALp2, 17040, 0.00f, 0.200f } },
        ampCab2x12(),
        -1.87,
        51.99, 2.253,
        -18.90, 0.011,
        0.998, 0.001 };
    return v;
}

inline bool rackAmpNative (const FxRead& r, NativeCfg& n)
{
    ampSetup (n, rackAmpVoice(), r.num ("drive", 5), r.flag ("cab", true), ampLevelDb (r.num ("out", 5), 5), (r.num ("pre", 5) - 5.0) * 1.5);
    ampPre (n, kAPk, 2500, (r.num ("buzz", 5) - 5.0) * 1.6, 1.0);
    ampPre (n, kAPk, 150, (r.num ("punch", 5) - 5.0) * 1.6, 0.8);
    const double c = std::clamp (r.num ("crunch", 5), 0.0, 10.0);
    if (c < 5.0) n.amp.hard = (float) (1.0 - (5.0 - c) * 0.1);
    else         n.amp.asym = (float) ((c - 5.0) * 0.06);
    ampBass (n, r.num ("leq", 5));
    ampTreble (n, r.num ("heq", 5));
    return true;
}

inline FxModel rackamp()
{
    return nativeModel ("RACKAMP", "Rack Amp", "AMP", {
        P ("pre", "PRE AMP", 0, 10, 5, false, "", none),
        P ("drive", "DRIVE", 0, 10, 5, false, "", none),
        P ("buzz", "BUZZ", 0, 10, 5, false, "", none),
        P ("punch", "PUNCH", 0, 10, 5, false, "", none),
        P ("crunch", "CRUNCH", 0, 10, 5, false, "", none),
        P ("heq", "HI EQ", 0, 10, 5, false, "", none),
        P ("leq", "LO EQ", 0, 10, 5, false, "", none),
        P ("out", "OUT GAIN", 0, 10, 5, false, "", none),
        B ("cab", "CABINET", true, none) }, rackAmpNative);
}

} // namespace wing::fx
