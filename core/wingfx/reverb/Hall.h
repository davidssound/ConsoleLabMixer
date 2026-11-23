// HALL - Hall Reverb (manual de la WING, 11.4)
// Motor: FX_HALL de la M32 (Hall Reverb), amb valors interns propis de la WING (#48..#53, fxdsp/reverb/Reverb.h).
//
// Calibrat amb l'UADx Lexicon 224 Digital Reverb (FxProbe, 22-11-2026, programa LgHall B, Wet Solo; vincles: PRE DLY =
// Predelay, DECAY = Mid, BASS MULT = Bass / Mid, DAMPING = Treble Decay, DIFFUSION = Diffusion). Comparat pel pic, l'EDT
// i el T30 per octaves (125 Hz - 8 kHz) de l'impuls:
//   - DECAY: arriba a 10 s (la HALL de la M32, a 5). El T30 a 1 kHz és el DECAY, com diu el manual. El Lexicon, amb
//     valors llargs, fa menys del que marca (Mid 5,7 s = 4,5 s de T30); no s'ha copiat.
//   - BASS MULT: creuament a 450 Hz (abans, 250). Error <= 3 % de x1,15 a x1,6; quan treu greus (x0,7-0,9), un 7 % més
//     llarg a 500 Hz-1 kHz.
//   - DAMPING: per sobre, el decaïment és 0,45 x DECAY (abans, 0,35). Error <= 0,1 s des de 2,2 kHz; amb 1,2-1,7 kHz els
//     mitjos (250 Hz-1 kHz) duren un 10-15 % més que al Lexicon.
//   - PRE DLY: les primeres reflexions arriben 1,6 ms (L) i 8,1 ms (R) després del pre-delay (abans, 19 i 25 ms): el
//     pic de l'impuls és PRE DLY + 1,6 ms, com al Lexicon.
//   - Amb l'ajust de partida del Lexicon (24 ms, 2,6 s, x1,31, 4 kHz), el T30 per octaves queda a <= 0,07 s del plugin.
// No s'ha pogut comparar: SIZE, SHAPE, SPREAD, MOD SPD, LO CUT i HI CUT (el Lexicon no en té l'equivalent; Depth i Enh no
// canvien la cua), ni DIFFUSION (al Lexicon només mou el pic). L'EDT creix amb el PRE DLY (la mesura compta des de 0).
#pragma once
#include "../Common.h"
#include "ReverbBase.h"

namespace wing::fx {

inline FxModel hall()
{
    auto p = reverbBase (50, 0.98, 2, false);
    p.push_back (P ("shp", "SHAPE", 0, 100, 50, false, "", "Shape", 2.5));
    p.push_back (P ("sprd", "SPREAD", 0, 50, 25, false, "", "Spread"));
    p.push_back (P ("mspd", "MOD SPD", 0, 100, 30, false, "", "Mod Speed"));
    for (auto& x : p) if (std::string (x.key) == "dcy") x.m32 = "Decay|#49";
    return model ("HALL", "Hall Reverb", "REVERB", m32::FX_HALL, p,
                  { { "#48", 1.0f }, { "#50", 450.0f }, { "#51", 0.45f }, { "#52", 1.6f }, { "#53", 8.1f } });
}

} // namespace wing::fx
