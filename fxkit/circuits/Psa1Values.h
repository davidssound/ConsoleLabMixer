// Psa1Values.h - Els valors de la PSA-1 (Psa1Circuit.h): els de l'esquema, tal com són a psa1/sansamp_psa1.py.
//
// Sense cap ajust amb mesures. Els que l'esquema no deixava veure són els de l'esbós del traçador, com al fitxer de
// Python: CRUNCH (U9a), DRIVE (U9b), la caixa (U10a, U10b), els condensadors del BUZZ (C1 i C2, "ESTIMAT") i el de
// l'U4b ("100n?").
#pragma once
#include <algorithm>
#include <cmath>

namespace fxkit::circuit::psa1 {

// Escala (com SansAmpPSA1: in_volts = 1, out_volts = 4): la tensió de pic que fa 0 dBFS a l'entrada (un instrument,
// ~1 V) i a la sortida
inline constexpr double kInVolts = 1.0, kOutVolts = 4.0;
inline constexpr double kTlcRail = 4.9, kTl072Rail = 13.5;    // TLC2272 a ±5 V (rail a rail), TL072 a ±15 V
// Els díodes de la realimentació (PRE-AMP, BUZZ, PUNCH): zeners de 3,3 V en sèrie i oposats ("zener3v3":
// Vclip a 1 mA = 3,3 + 0,65 V, Vk = 0,09): i = 2·I0·sinh (v / Vk), I0 = 1 mA · e^(-Vclip / Vk)
inline constexpr double kDiodeVk = 0.09;
inline const double kDiodeI0 = 1e-3 * std::exp (-(3.3 + 0.65) / kDiodeVk);

// BUZZ (U2b): C1 i C2 no tenen valor a l'esquema (ESTIMAT)
inline constexpr double buzzC1 = 22e-9, buzzC2 = 22e-9;
// PUNCH (U3a)
inline constexpr double puC1 = 22e-9, puC2 = 22e-9, puR = 1e3;
// CRUNCH (U9a): zona tapada, l'esbós del traçador
inline constexpr double crCin = 2.2e-6, crRa = 100e3, crRb = 10e3, crCb = 10e-9, crRf = 330e3, crCf = 220e-12, crCg = 10e-9, crRg = 3.3e3, crPot = 100e3;
// DRIVE (U9b): zona tapada, l'esbós
inline constexpr double drCin = 47e-9, drRa = 100e3, drRf = 330e3, drCf = 220e-12, drRg = 3.3e3, drPot = 100e3;
// caixa (U10a: Sallen-Key i xarxa 10K/47n; U10b: Sallen-Key): l'esbós
inline constexpr double c1R1 = 22e3, c1R2 = 10e3, c1C2 = 47e-9, c1R3 = 22e3, c1C3 = 560e-12, c1Cf = 10e-9;
inline constexpr double c2R1 = 33e3, c2R2 = 33e3, c2C1 = 1e-9, c2C2 = 2.2e-9;
// LOW / HIGH (U3b)
inline constexpr double tLr = 10e3, tLc1 = 22e-9, tLc2 = 22e-9, tL1 = 10e3, tLw = 10e3, tHc = 10e-9, tHc1 = 10e-9, tHw = 1e3;
// U4b: "100n?" a l'esquema
inline constexpr double u4bCap = 100e-9;

// Un control (0-10, 5 = a les 12) -> la posició del DS1267 (lineal, 256 passos)
inline double knobPos (double knob) { return std::round (std::clamp (knob, 0.0, 10.0) / 10.0 * 255.0) / 255.0; }

} // namespace fxkit::circuit::psa1
