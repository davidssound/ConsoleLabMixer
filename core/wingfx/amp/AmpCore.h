// AmpCore.h - El que comparteixen els amplificadors de guitarra de la WING (JAZZC, DELUXE, UKROCK, ANGEL, RACKAMP).
//
// Processador propi (NativeCfg::amp, a WingEngine.h): filtres abans de saturar -> compressió ("sag") -> guany ->
// saturació (tanh <-> retall dur, amb asimetria) -> guany -> veu de l'amplificador -> caixa -> controls de to.
//
// Calibrat amb el Waves GTR Amp Mono (FxProbe, novembre de 2026). Un tipus d'amplificador del GTR per a cada model:
//   JAZZC = Clean, DELUXE = Punchy, UKROCK = Edgy, ANGEL = Inferno, RACKAMP = Modern.
// No són els amplificadors de la WING: en donen el caràcter (quanta distorsió, on comença, quina forma, la veu i la
// caixa). Per a cada model s'ha mesurat:
//   - sense caixa, amb DRIVE 1 i 5 (to al mig, PRESENCE 5, LEVEL 5): la resposta per terços d'octava a -30, -18 i
//     -6 dBFS i la corba estàtica a 1 kHz (guany i THD de -66 a +6 dBFS);
//   - amb caixa i DRIVE 1: la mateixa resposta (la caixa = la diferència).
// Com s'ha separat la veu d'abans i la de després de saturar:
//   - amb molta saturació, la resposta és la del filtre de després (el de davant només canvia on retalla);
//   - on el senyal no arriba a retallar (els greus d'un amplificador amb un passa-alts al davant), la resposta
//     relativa és la dels dos filtres més la compressió de 1 kHz: d'aquí surt el filtre de davant.
// Els scripts de l'ajust: tools/fxmatch/ampcmp.py (comparar) i el càlcul que hi ha explicat al README de wingfx.
//
// Els controls de to (BASS, MID, TREBLE, PRESENCE) són els del GTR, mesurats amb l'amplificador Clean (exploració
// d'11 valors per control): una campana a 210 Hz, una a 1 kHz, un prestatge a 3,5 kHz i una campana a 10,6 kHz.
// El GTR els té de -5 a +5; a la WING van de 0 a 10 (5 = pla). Van després de la saturació (al GTR, una mica abans:
// amb molta distorsió els greus i els aguts del to fan una mica menys que aquí).
//
// SUPOSICIONS (el GTR no en té l'equivalent): MASTER, SAG (llevat del de l'UKROCK, que és la compressió mesurada),
// BRI, MID BOOST, BOTTOM, i els controls propis del RACKAMP (PRE AMP, BUZZ, PUNCH, CRUNCH). Vegeu cada model.
#pragma once
#include "../Common.h"

namespace wing::fx {

// La veu d'un amplificador, mesurada
struct AmpVoice
{
    std::vector<ABand> pre;               // abans de saturar (es normalitza a 0 dB a 1 kHz)
    std::vector<ABand> voice;             // després de saturar (es normalitza a 0 dB a 1 kHz)
    std::vector<ABand> cab;               // la caixa (amb la veu, es normalitza a cabDb a 1 kHz)
    double cabDb;                         // guany de la caixa a 1 kHz
    double in5, inStep;                   // guany fins a la saturació amb DRIVE 5, i quant canvia per pas (dB)
    double out5, outStep;                 // guany després de la saturació (a 1 kHz) amb DRIVE 5, i per pas
    double hard, asym;                    // forma de la saturació
    double sagThr = 0.0, sagRatio = 1.0;  // compressió abans de saturar (si se n'ha mesurat)
};

template <size_t N> inline void ampPush (std::array<ABand, N>& arr, int& n, const ABand& b)
{
    if (n < (int) N) arr[(size_t) n++] = b;
}
template <size_t N> inline double ampAt1k (const std::array<ABand, N>& arr, int from, int to)
{
    double g = 0.0;
    for (int k = from; k < to; ++k) { m32::Biquad q; ampBiquad (q, arr[(size_t) k], 48000.0); g += q.magnitudeDb (1000.0, 48000.0); }
    return g;
}

// Omple n.amp: drive = el control de guany (0-10), cab = CABINET; extraIn i extraOut: dB de més abans i després de
// saturar (MASTER, PRE AMP...); outDb: OUTPUT GAIN
inline void ampSetup (NativeCfg& n, const AmpVoice& v, double drive, bool cab, double outDb, double extraIn = 0.0, double extraOut = 0.0)
{
    AmpCfg& a = n.amp;
    a = AmpCfg();
    a.on = true;
    for (const auto& b : v.pre) ampPush (a.pre, a.npre, b);
    const double preAt1k = ampAt1k (a.pre, 0, a.npre);
    for (const auto& b : v.voice) ampPush (a.voice, a.nvoice, b);
    double target = 0.0;
    if (cab) { for (const auto& b : v.cab) ampPush (a.voice, a.nvoice, b); target = v.cabDb; }
    const double voiceAt1k = ampAt1k (a.voice, 0, a.nvoice);
    const double d = std::clamp (drive, 0.0, 10.0) - 5.0;
    a.inDb = (float) (v.in5 + d * v.inStep + extraIn - preAt1k);
    a.outDb = (float) (v.out5 + d * v.outStep + extraOut + target - voiceAt1k);
    a.hard = (float) v.hard; a.asym = (float) v.asym;
    a.cab = cab; a.drive = (float) std::clamp (drive, 0.0, 10.0);
    a.sagThr = (float) v.sagThr; a.sagRatio = (float) v.sagRatio;
    n.outDb = (float) outDb;
    n.mix = 1.0f;
}

// Un filtre de més abans de saturar (interruptors: BRI, MID BOOST, BUZZ...), sense normalitzar. Cal cridar-lo
// després d'ampSetup.
inline void ampPre (NativeCfg& n, int type, double f, double g, double q) { ampPush (n.amp.pre, n.amp.npre, ABand { type, (float) f, (float) g, (float) q }); }
inline void ampTone (NativeCfg& n, int type, double f, double g, double q) { ampPush (n.amp.tone, n.amp.ntone, ABand { type, (float) f, (float) g, (float) q }); }

// SAG: la compressió de l'alimentació. Si el model en té de mesurada (UKROCK), SAG l'escala (0 = sense, el valor per
// defecte = la mesurada). Si no (SUPOSICIÓ), per sobre del valor per defecte comprimeix a partir de 6 dB per sota d'on
// satura, amb una relació que creix amb SAG; per sota, no fa res (és com sona el model mesurat).
inline void ampSag (NativeCfg& n, const AmpVoice& v, double sag, double def)
{
    AmpCfg& a = n.amp;
    if (v.sagRatio > 1.0)
    {
        a.sagRatio = (float) (1.0 + (v.sagRatio - 1.0) * std::clamp (sag, 0.0, 10.0) / def);
        a.sagThr = (float) v.sagThr;
    }
    else if (sag > def)
    {
        a.sagRatio = (float) (1.0 + (sag - def) * 0.8);
        a.sagThr = (float) (-(a.inDb + ampAt1k (a.pre, 0, a.npre)) - 6.0);      // on el sinus de 1 kHz arriba a retallar, -6 dB
    }
}

// ---- Els controls de to del GTR (v = 0..10, 5 = pla) ----
// BASS: campana a 210 Hz, 2,4 dB per pas; més estreta quan treu (Q 2) que quan posa (Q 0,5)
inline void ampBass (NativeCfg& n, double v)
{
    const double b = std::clamp (v, 0.0, 10.0) - 5.0;
    ampTone (n, kAPk, 210.0, 2.4 * b, std::pow (2.0, -b / 5.0));
}
// MID: campana a 1 kHz, 1,6 dB per pas (Q 1,58 quan treu, 0,63 quan posa)
inline void ampMid (NativeCfg& n, double v)
{
    const double b = std::clamp (v, 0.0, 10.0) - 5.0;
    ampTone (n, kAPk, 1000.0, 1.6 * b, std::pow (1.58, -b / 5.0));
}
// TREBLE: prestatge a 3,5 kHz; treu 2,4 dB per pas i en posa 1,6
inline void ampTreble (NativeCfg& n, double v)
{
    const double b = std::clamp (v, 0.0, 10.0) - 5.0;
    ampTone (n, kAHs, 3500.0, b < 0.0 ? 2.4 * b : 1.6 * b, 0.7);
}
// PRESENCE: campana a 10,6 kHz; per sota de 5 gairebé no fa res (-2,2 dB a 0), per sobre 1,65 dB per pas
inline void ampPresence (NativeCfg& n, double v)
{
    const double p = std::clamp (v, 0.0, 10.0) - 5.0;
    ampTone (n, kAPk, 10600.0, p < 0.0 ? 0.436 * p : 1.65 * p, p < 0.0 ? 0.66 : 0.6 - 0.045 * p);
}
// OUTPUT GAIN i MASTER: 2,4 dB per pas (el LEVEL del GTR)
inline double ampLevelDb (double v, double def) { return (std::clamp (v, 0.0, 10.0) - def) * 2.4; }

// Les caixes mesurades (GTR, micròfon de cinta Ribb84 a l'eix, o el condensador 87 fora de l'eix a la 4x12)
// 2x12 oberta: error 3 dB rms (té ressonàncies i forats estrets que les bandes no segueixen del tot)
inline std::vector<ABand> ampCab2x12()
{
    return { { kAHp2, 43, 0.00f, 0.439f }, { kAHp2, 24, 0.00f, 0.300f }, { kAPk, 582, 7.87f, 0.528f },
             { kAPk, 3506, 10.49f, 1.282f }, { kAPk, 838, -7.91f, 1.891f }, { kAPk, 2501, -3.74f, 3.000f },
             { kALp2, 4983, 0.00f, 1.500f }, { kAPk, 7064, -18.00f, 0.688f } };
}

} // namespace wing::fx
