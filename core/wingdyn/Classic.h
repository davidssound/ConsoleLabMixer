// wingdyn/Classic.h - El 76 Limiter Amp (1176) i el LA Leveler (LA-2A): els fan servir el model de dinàmica de
// canal (wingdyn/Fet76.h, wingdyn/LaLeveler.h) i el *VINTAGE* del rack (wingfx/strip/Vintage.h).
// Ajustats amb mesures dels UADx 1176LN Rev E (Headroom 16 dB) i LA-2A Gray (fxprobe, novembre de 2026), suposant
// que els controls de la WING van en la mateixa escala que els dels plugins.
#pragma once
#include "../wingfx/Common.h"

namespace wing {

// 76 Limiter Amp: compressor (comp) del processador propi.
//   in, out: INPUT i OUTPUT (-48..0 dB); att, rel: 1..7 (7 = el més ràpid); ratio: "4", "8", "12", "20", "ALL"
// El llindar (dBFS, RATIO 4) i el guany sense compressió (dB) de l'UADx 1176LN per a cada INPUT i OUTPUT de la WING
// (també els fa servir el 1176 (circuit), wingdyn/Circuits.h)
inline void fet76Levels (double in, double out, double& thrDb, double& gainDb)
{
    // INPUT puja el nivell abans del compressor (llindar fix): més INPUT = més guany i més compressió.
    // OUTPUT és el guany de sortida. Taules: guany (a nivell baix) i llindar mesurats per a cada valor d'INPUT,
    // amb OUTPUT a -17,96 dB; i el guany per a cada valor d'OUTPUT, amb INPUT a -40,57 dB.
    const double gIn = lerpTable ({ { -50.29, -7.54 }, { -40.57, -2.33 }, { -33.6, 5.42 }, { -28.8, 10.55 }, { -24.0, 17.95 },
                                    { -19.2, 22.68 }, { -14.4, 25.19 }, { -9.6, 29.79 }, { -4.8, 30.71 }, { 0.0, 30.78 } }, in);
    const double thr = lerpTable ({ { -50.29, -9.0 }, { -40.57, -14.0 }, { -33.6, -22.0 }, { -28.8, -27.0 }, { -24.0, -34.5 },
                                    { -19.2, -39.0 }, { -14.4, -42.0 }, { -9.6, -47.5 }, { -4.8, -48.0 }, { 0.0, -48.0 } }, in);
    const double gOut = lerpTable ({ { -50.29, -65.91 }, { -40.57, -44.50 }, { -33.6, -31.01 }, { -28.8, -20.26 }, { -24.0, -11.29 },
                                     { -19.2, -3.96 }, { -14.4, 1.92 }, { -9.6, 6.51 }, { -4.8, 9.54 }, { 0.0, 10.52 } }, out);
    thrDb = thr;
    gainDb = gIn + gOut + 2.44;
}

inline void fet76 (double in, double out, double att, double rel, const std::string& ratio, NativeCfg& n)
{
    double thr = 0.0, gain = 0.0;
    fet76Levels (in, out, thr, gain);
    // RATIO: relació, amplada del colze i desplaçament del llindar mesurats
    const int ri = ratio == "4" ? 0 : ratio == "12" ? 2 : ratio == "20" ? 3 : ratio == "ALL" ? 4 : 1;
    static const float ratios[5] = { 6, 10, 15, 30, 50 }, knees[5] = { 8, 4, 4, 2, 0 }, shift[5] = { 0, 2, 3.5f, 5.5f, 2.5f };
    n.compOn = true;
    n.cRatio = ratios[ri]; n.cKnee = knees[ri];
    n.cThr = (float) (thr + shift[ri]);
    n.cGain = (float) gain;
    // ATTACK i RELEASE: les constants del nostre compressor que donen els temps mesurats (fx_calib)
    // (atac 63 %: de 10 ms a 0,75 ms; alliberament 63 %: d'1,05 s a 60 ms)
    n.cAtt = (float) lerpTable ({ { 1, 9.5 }, { 1.56, 8.0 }, { 2.17, 6.25 }, { 2.78, 5.25 }, { 3.39, 4.25 }, { 4.0, 3.5 }, { 4.6, 2.75 },
                                  { 5.21, 2.25 }, { 5.81, 1.5 }, { 6.4, 0.9 }, { 7, 0.25 } }, att)
             // l'atac depèn del programa: com més INPUT (més reducció), més ràpid. La taula és a INPUT -40 dB (3,6 dB de
             // reducció); a INPUT 0 dB (24 dB de reducció) l'UADx 1176 fa ~1 ms a totes les posicions
             * (float) lerpTable ({ { -48, 1.0 }, { -40, 1.0 }, { -30, 0.5 }, { -20, 0.25 }, { -10, 0.15 }, { 0, 0.1 } }, in);
    n.cRel = (float) lerpTable ({ { 1, 1290 }, { 1.6, 1290 }, { 2.2, 1150 }, { 2.8, 990 }, { 3.4, 820 }, { 4.0, 660 }, { 4.6, 500 },
                                  { 5.2, 328 }, { 5.8, 160 }, { 6.4, 75 }, { 7, 57 } }, rel);
}

// LA Leveler: el segon compressor (comp2) del processador propi.
//   peak: PEAK REDUCTION (0..100), gain: GAIN (0..100), limit: LIMIT (si no, COMPRESS)
inline void laLeveler (double peak, double gain, bool limit, NativeCfg& n)
{
    // PEAK RED. = llindar (i, amb molta reducció, menys relació i colze més dur); GAIN = guany de sortida
    n.comp2On = true;
    n.c2Thr = (float) (lerpTable ({ { 0, 0.0 }, { 5, 0.0 }, { 16, -9.5 }, { 28, -18.0 }, { 39, -24.5 }, { 50, -28.5 }, { 61, -31.0 },
                                    { 72, -39.0 }, { 84, -44.0 }, { 95, -50.0 }, { 100, -51.0 } }, peak) + (limit ? 0.5 : 0.0));
    n.c2Ratio = (float) (lerpTable ({ { 0, 5.0 }, { 39, 5.0 }, { 50, 4.5 }, { 61, 4.5 }, { 72, 4.0 }, { 84, 4.0 }, { 95, 3.5 }, { 100, 3.5 } }, peak)
                         * (limit ? 1.6 : 1.0));
    n.c2Knee = (float) (lerpTable ({ { 0, 10.0 }, { 61, 8.0 }, { 72, 4.0 }, { 84, 4.0 }, { 95, 1.0 }, { 100, 1.0 } }, peak) + (limit ? 2.0 : 0.0));
    n.c2Gain = (float) lerpTable ({ { 0, -90.0 }, { 5, -20.55 }, { 16, -1.42 }, { 28, 6.10 }, { 39, 13.09 }, { 50, 17.85 }, { 61, 21.31 },
                                    { 72, 26.27 }, { 84, 31.24 }, { 95, 38.01 }, { 100, 39.15 } }, gain);
    // Temps: atac ràpid (detector de pic) i alliberament en dues etapes: el 58 % de la reducció torna en uns 60 ms
    // i el 42 %, lenta (més ràpida com més reducció)
    n.c2Rms = false; n.c2Att = 2.5f; n.c2Rel = 60.0f; n.c2Split = 0.42f;
    n.c2Rel2 = (float) lerpTable ({ { 16, 700 }, { 28, 628 }, { 39, 544 }, { 50, 488 }, { 61, 468 }, { 72, 352 }, { 84, 140 }, { 95, 68 }, { 100, 64 } }, peak);
}

} // namespace wing
