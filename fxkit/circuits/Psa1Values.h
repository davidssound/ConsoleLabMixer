// Psa1Values.h - Els valors del circuit de la PSA-1 (Psa1Circuit.h). N'hi ha dos jocs:
//   schematic()  els de l'esquema, tal com són a psa1/sansamp_psa1.py: la PSA-1 (circuit) (PSA1-C)
//   rackAmp()    els ajustats amb l'AP SansAmp Rack (Tech 21, mode PSA-1): el RACKAMP (RackAmpValues.h, generat)
// Al joc de l'esquema, les zones que no es veien són l'esbós del traçador, com al fitxer de Python: CRUNCH (U9a),
// DRIVE (U9b), la caixa (U10a, U10b), els condensadors del BUZZ (C1 i C2, "ESTIMAT") i el de l'U4b ("100n?").
#pragma once
#include <algorithm>
#include <array>
#include <cmath>

namespace fxkit::circuit {

struct Psa1Values
{
    // Escala: la tensió de pic que fa 0 dBFS a l'entrada i a la sortida
    double inVolts = 1.0, outVolts = 4.0;
    double cabGain = 1.0;                                 // després de la caixa (1: res)
    // BUZZ (U2b)
    double buzzC1 = 22e-9, buzzC2 = 22e-9;
    // PUNCH (U3a)
    double puC1 = 22e-9, puC2 = 22e-9, puR = 1e3;
    // CRUNCH (U9a)
    double crCin = 2.2e-6, crRa = 100e3, crRb = 10e3, crCb = 10e-9, crRf = 330e3, crCf = 220e-12, crCg = 10e-9, crRg = 3.3e3, crPot = 100e3;
    // DRIVE (U9b)
    double drCin = 47e-9, drRa = 100e3, drRf = 330e3, drCf = 220e-12, drRg = 3.3e3, drPot = 100e3;
    // caixa (U10a: Sallen-Key i xarxa 10K/47n; U10b: Sallen-Key)
    double c1R1 = 22e3, c1R2 = 10e3, c1C2 = 47e-9, c1R3 = 22e3, c1C3 = 560e-12, c1Cf = 10e-9;
    double c2R1 = 33e3, c2R2 = 33e3, c2C1 = 1e-9, c2C2 = 2.2e-9;
    // LOW / HIGH (U3b)
    double tLr = 10e3, tLc1 = 22e-9, tLc2 = 22e-9, tL1 = 10e3, tLw = 10e3, tHc = 10e-9, tHc1 = 10e-9, tHw = 1e3;
    // U4b
    double u4bCap = 100e-9;
    // La corba de cada control (el botó -> la posició del potenciòmetre): (e^(a·k/10) - 1) / (e^a - 1); a = 0: lineal
    double aPre = 0, aBuzz = 0, aCrunch = 0, aDrive = 0, aLow = 0, aHigh = 0, aLevel = 0;
    // el PUNCH: una taula (de 0 a 10 a passos d'1); punchTable = false: lineal (amb aPunch)
    bool punchTable = false;
    double aPunch = 0;
    std::array<double, 11> punch {};

    // (DS1267: 256 posicions)
    static double quantize (double p) { return std::round (std::clamp (p, 0.0, 1.0) * 255.0) / 255.0; }
    static double knobPos (double knob, double a)
    {
        const double k = std::clamp (knob, 0.0, 10.0) / 10.0;
        return quantize (std::abs (a) < 1e-6 ? k : (std::exp (a * k) - 1.0) / (std::exp (a) - 1.0));
    }
    double punchPos (double knob) const
    {
        if (! punchTable) return knobPos (knob, aPunch);
        const double k = std::clamp (knob, 0.0, 10.0);
        const int i = std::min (9, (int) k);
        return quantize (punch[(size_t) i] + (punch[(size_t) i + 1] - punch[(size_t) i]) * (k - i));
    }
};

namespace psa1 {
inline constexpr double kTlcRail = 4.9, kTl072Rail = 13.5;    // TLC2272 a ±5 V (rail a rail), TL072 a ±15 V
// Els díodes de la realimentació (PRE-AMP, BUZZ, PUNCH): zeners de 3,3 V en sèrie i oposats ("zener3v3":
// Vclip a 1 mA = 3,3 + 0,65 V, Vk = 0,09): i = 2·I0·sinh (v / Vk), I0 = 1 mA · e^(-Vclip / Vk)
inline constexpr double kDiodeVk = 0.09;
inline const double kDiodeI0 = 1e-3 * std::exp (-(3.3 + 0.65) / kDiodeVk);

// Els de l'esquema (com SansAmpPSA1: in_volts = 1, out_volts = 4; els controls, lineals)
inline const Psa1Values& schematic() { static const Psa1Values v; return v; }
} // namespace psa1

} // namespace fxkit::circuit

#include "RackAmpValues.h"
