// ANGEL - ANGEL Amp (manual de la WING, 11.10)
// Processador propi (AmpCore.h), calibrat amb el Waves GTR Amp Mono, tipus "Inferno" (FxProbe, novembre de 2026).
// Els paràmetres de l'UKROCK (UkRock.h) + MID BOOST, BRIGHT i BOTTOM.
// Alt guany: retall dur i simètric (només harmònics senars) amb 36 dB de guany amb poc senyal (GAIN 5): ja retalla a
// -54 dBFS i la sortida es queda a -19 dBFS. Abans de retallar, un passa-alts (6 dB/oct a 950 Hz) i els aguts fora
// (-23 dB per sobre de 7 kHz); després, la veu en "V" (greus a 90 Hz i aguts a 4 kHz amunt, mitjos a 435 Hz avall).
// GAIN: 2,5 dB per pas.
// Error que queda (GAIN 1 i 5, sense caixa): guany a 1 kHz < 1 dB; THD 62 % contra 62-64 %; resposta 0,4 dB rms. El
// filtre d'abans de retallar només es veu als extrems (per sota de 160 Hz i per sobre de 10 kHz): al mig és pla.
// La caixa (4x12 "Inferno" amb un condensador fora de l'eix): 1,6 dB rms.
// SUPOSICIONS (el GTR no els té): MID BOOST = +6 dB a 750 Hz abans de retallar; BRIGHT = +6 dB d'aguts (prestatge a
// 3 kHz) abans de retallar; BOTTOM = +6 dB de greus (prestatge a 100 Hz) després. SAG: vegeu ampSag (no comprimeix al
// valor per defecte, com el GTR). MASTER: com a l'UKROCK.
#pragma once
#include "UkRock.h"

namespace wing::fx {

inline const AmpVoice& angelVoice()
{
    static const AmpVoice v {
        { { kAHp1, 928, 0.00f, 1.000f }, { kAHs, 6776, -23.19f, 1.305f } },
        { { kAPk, 90, 5.34f, 0.526f }, { kAPk, 436, -3.40f, 1.043f }, { kAPk, 4124, 5.42f, 0.292f },
          { kALp2, 20000, 0.00f, 0.414f }, { kAPk, 1470, -2.25f, 0.665f } },
        { { kAHp2, 20, 0.00f, 0.347f }, { kAPk, 237, 12.67f, 0.311f }, { kAPk, 1675, -16.76f, 1.326f },
          { kAPk, 1929, 13.52f, 3.000f }, { kALp2, 5475, 0.00f, 1.000f }, { kAPk, 9049, -18.00f, 1.482f },
          { kAPk, 20000, -1.99f, 3.000f } },
        -0.91,
        56.00, 2.500,
        -20.93, -0.070,
        1.000, 0.000 };
    return v;
}

inline bool angelNative (const FxRead& r, NativeCfg& n)
{
    ukRockCommon (r, n, angelVoice());
    if (r.flag ("midb", false)) ampPre (n, kAPk, 750, 6.0, 0.8);
    if (r.flag ("bri", false))  ampPre (n, kAHs, 3000, 6.0, 0.7);
    if (r.flag ("bot", false))  ampTone (n, kALs, 100, 6.0, 0.7);
    return true;
}

inline FxModel angel()
{
    auto p = ukRockParams();
    p.push_back (B ("midb", "MID BOOST", false, none));
    p.push_back (B ("bri", "BRIGHT", false, none));
    p.push_back (B ("bot", "BOTTOM", false, none));
    return nativeModel ("ANGEL", "ANGEL Amp", "AMP", p, angelNative);
}

} // namespace wing::fx
