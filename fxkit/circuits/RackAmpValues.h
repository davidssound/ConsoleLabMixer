// RackAmpValues.h - Els valors de la PSA-1 (Psa1Circuit.h) per al RACKAMP: ajustats amb l'AP SansAmp Rack (Audiopunks
// amb Tech 21, mode PSA-1), mesurat amb fxprobe (M32Emu: "FxProbe mesures/AP SansAmp Rack").
// GENERAT per rackamp/genrack.py (l'ajust: rackamp/fit.py i nl.py; vegeu fxkit/circuits/README.md). No el toquis a mà.
//
// S'han ajustat: els valors de les zones de l'esquema que no es veien (i, amb més fre, els del LOW / HIGH i el PUNCH),
// la corba de cada control, les escales d'entrada i sortida i el guany de la caixa. Cada component: el de l'esquema
// multiplicat per (x n).
//
// Error que queda (model menys plugin, en dB, mitjana quadràtica; entre parèntesis, el pitjor):
//   resposta neta, cada control sol (64 mesures, 20 Hz - 16 kHz): 1.7 (9.7)
//   resposta saturada (a les 12, LOW / HIGH): 2.6 (14.6)
//   guany en petit senyal de cada valor de cada control (174 mesures): 0.8 (3.4)
//   corba a 1 kHz, net (DRIVE i CRUNCH a 0, LEVEL al 10): 0.2 dB (0.3); THD model / plugin a -18 i 0 dBFS: 0 / 0 %, 48 / 52 %
//   corba a 1 kHz, a les 12: 0.2 dB (0.2); THD model / plugin a -18 i 0 dBFS: 55 / 58 %, 55 / 59 %
#pragma once

namespace fxkit::circuit::psa1 {

inline const Psa1Values& rackAmp()
{
    static const Psa1Values v = []
    {
        Psa1Values r;
        r.inVolts = 1.54254; r.outVolts = 7.15584; r.cabGain = 0.2;
        r.buzzC1 = 1.18125e-08;    // 2.2e-08 x 0.54 (esbós)
        r.buzzC2 = 1.7288e-07;    // 2.2e-08 x 7.86 (esbós)
        r.crCin = 2.22294e-06;    // 2.2e-06 x 1.01 (esbós)
        r.crRa = 101216;    // 1e+05 x 1.01 (esbós)
        r.crRb = 4210.86;    // 1e+04 x 0.42 (esbós)
        r.crCb = 4.21802e-09;    // 1e-08 x 0.42 (esbós)
        r.crRf = 3.3e+06;    // 3.3e+05 x 10.00 (esbós)
        r.crCf = 2.19998e-09;    // 2.2e-10 x 10.00 (esbós)
        r.crCg = 8.03873e-08;    // 1e-08 x 8.04 (esbós)
        r.crRg = 2354.48;    // 3.3e+03 x 0.71 (esbós)
        r.crPot = 46959;    // 1e+05 x 0.47 (esbós)
        r.drCin = 1.15757e-08;    // 4.7e-08 x 0.25 (esbós)
        r.drRa = 24629.1;    // 1e+05 x 0.25 (esbós)
        r.drRf = 496024;    // 3.3e+05 x 1.50 (esbós)
        r.drCf = 3.49855e-11;    // 2.2e-10 x 0.16 (esbós)
        r.drRg = 1001.83;    // 3.3e+03 x 0.30 (esbós)
        r.drPot = 62120.9;    // 1e+05 x 0.62 (esbós)
        r.c1R1 = 20613.7;    // 2.2e+04 x 0.94 (esbós)
        r.c1R2 = 8966.9;    // 1e+04 x 0.90 (esbós)
        r.c1C2 = 2.46507e-08;    // 4.7e-08 x 0.52 (esbós)
        r.c1R3 = 16780.2;    // 2.2e+04 x 0.76 (esbós)
        r.c1C3 = 2.75958e-10;    // 5.6e-10 x 0.49 (esbós)
        r.c1Cf = 2.48012e-08;    // 1e-08 x 2.48 (esbós)
        r.c2R1 = 38998.4;    // 3.3e+04 x 1.18 (esbós)
        r.c2R2 = 38998.4;    // 3.3e+04 x 1.18 (esbós)
        r.c2C1 = 1.20819e-09;    // 1e-09 x 1.21 (esbós)
        r.c2C2 = 2.54304e-09;    // 2.2e-09 x 1.16 (esbós)
        r.u4bCap = 6.79188e-08;    // 1e-07 x 0.68 (esbós)
        r.tLr = 9032.13;    // 1e+04 x 0.90 (esquema)
        r.tLc1 = 1.72208e-07;    // 2.2e-08 x 7.83 (esquema)
        r.tLc2 = 2.66815e-08;    // 2.2e-08 x 1.21 (esquema)
        r.tL1 = 1000;    // 1e+04 x 0.10 (esquema)
        r.tLw = 14846;    // 1e+04 x 1.48 (esquema)
        r.tHc = 1.15098e-08;    // 1e-08 x 1.15 (esquema)
        r.tHc1 = 1.65037e-08;    // 1e-08 x 1.65 (esquema)
        r.tHw = 3098.11;    // 1e+03 x 3.10 (esquema)
        r.puC1 = 1.67838e-08;    // 2.2e-08 x 0.76 (esquema)
        r.puC2 = 3.22911e-08;    // 2.2e-08 x 1.47 (esquema)
        r.puR = 1015.88;    // 1e+03 x 1.02 (esquema)
        r.aPre = -2.83481;
        r.aBuzz = -2.64685;
        r.aCrunch = -4.57878;
        r.aDrive = -4.0644;
        r.aLow = 4.98752;
        r.aHigh = -4.54692;
        r.aLevel = -3.57229;
        r.punchTable = true;
        r.punch = { 0, 0.00372074, 0.0343125, 0.0930968, 0.207915, 0.393768, 0.601081, 0.790789, 0.893903, 0.951535, 1 };
        return r;
    }();
    return v;
}

} // namespace fxkit::circuit::psa1
