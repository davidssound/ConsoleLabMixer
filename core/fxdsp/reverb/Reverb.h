// Reverb.h - Reverbs: Hall, Ambience, Rich Plate, Room, Chamber, Plate, Vintage Reverb, Vintage Room
// Tipus de la M32: HALL (FX_HALL), AMBI (FX_AMBI), RPLT (FX_RPLT), ROOM (FX_ROOM), CHAM (FX_CHAM), PLAT (FX_PLAT), VREV (FX_VREV), VRM (FX_VRM).
// Models de la WING que el fan servir: AMBI, BPLATE, CHAMBER, CONCERT, HALL, PLATE, ROOM, SHIMMER, SPRING, V-PLATE, V-REV, V-ROOM, VSS3.
// Totes fan servir el motor de reverb de fxdsp/ReverbCore.h; aquí es tradueixen els paràmetres de cada tipus.
//
// Una part de FxProcessor (FxDsp.h): l'estat (filtres, envolupants, línies de retard...) és a la classe i
// es comparteix entre tots els tipus; render() hi crida segons el tipus.
#pragma once
#include "../../FxDsp.h"

namespace m32 {

// Valors interns que només posa la WING (fx.real[48..]; la M32 els deixa a 0). Els posa el model de la WING
// (wingfx/reverb/Hall.h, on hi ha la calibració): 49 = DECAY sense el límit de 5 s de la M32, 50 = creuament dels greus
// (BASS MULT), 51 = durada dels aguts per sobre del DAMPING (x DECAY), 52 i 53 = primeres reflexions L i R (ms després
// del pre-delay, amb el SIZE per defecte; creixen amb el SIZE com a la HALL de la M32).
inline void FxProcessor::wingHall (fxd::ReverbParams& p)
{
    p.rt60 = fxd::clampf (P (kWingX + 1), 0.2f, 10.0f);
    p.xoverHz = P (kWingX + 2);
    p.hiRtMult = P (kWingX + 3);
    p.erLms = std::max (0.5f, P (kWingX + 4) + 0.2f * (P (2) - 51.0f));
    p.erRms = std::max (1.0f, P (kWingX + 5) + 0.25f * (P (2) - 51.0f));
}

inline void FxProcessor::reverbType (int t, float* L, float* R, int n)
{
    RP p;
    p.preDelayMs = P (0);
    p.levelDb = P (5);
    switch (t)
    {
        case FX_HALL:
            p.rt60 = P (1); p.size = sizeScale (P (2), 2, 100, 0.5f, 1.8f); p.dampHz = P (3); p.diffuse = (P (4) - 1) / 29;
            p.loCut = P (6); p.hiCut = P (7); p.bassMult = P (8); p.width = 0.5f + P (9) / 50.0f;
            p.erLevel = 0.15f + P (10) / 250.0f * 0.4f; p.erLms = 9 + P (2) * 0.2f; p.erRms = 13 + P (2) * 0.25f;
            p.modRate = 0.05f + P (11) / 100.0f * 2.0f; p.modDepth = 0.3f;
            if (P (kWingX) > 0.5f) wingHall (p);
            break;
        case FX_AMBI:
            p.rt60 = P (1); p.size = sizeScale (P (2), 2, 100, 0.25f, 0.9f); p.dampHz = P (3); p.diffuse = (P (4) - 1) / 29;
            p.loCut = P (6); p.hiCut = P (7); p.modDepth = P (8) / 100.0f; p.tail = P (9) / 100.0f;
            p.erLevel = 0.8f; p.erLms = 3 + P (2) * 0.15f; p.erRms = 5 + P (2) * 0.18f; break;
        case FX_RPLT: case FX_ROOM: case FX_CHAM:
        {
            const float hi = t == FX_RPLT ? 39.0f : (t == FX_ROOM ? 76.0f : 72.0f);
            p.rt60 = P (1); p.size = sizeScale (P (2), 4, hi, t == FX_ROOM ? 0.3f : 0.4f, t == FX_RPLT ? 1.3f : 1.4f);
            p.dampHz = P (3); p.diffuse = P (4) / 100.0f; p.loCut = P (6); p.hiCut = P (7); p.bassMult = P (8);
            p.width = 0.5f + P (9) / 50.0f; p.modDepth = 0.1f + P (11) / 100.0f * 0.6f; p.modRate = 0.3f + P (11) / 100.0f;
            if (t == FX_CHAM)
            {
                p.erLms = P (12); p.erRms = P (13); p.erLevel = 0.5f * (P (14) + P (15)) / 100.0f;
            }
            else
            {
                p.echoLms = P (12); p.echoRms = P (13); p.echoFbL = P (14) / 100.0f * 0.9f; p.echoFbR = P (15) / 100.0f * 0.9f;
                p.erLevel = t == FX_ROOM ? 0.3f + P (10) / 250.0f * 0.4f : 0.1f + P (10) / 100.0f * 0.3f;
                p.erLms = 4 + P (2) * 0.2f; p.erRms = 6 + P (2) * 0.22f;
            }
            break;
        }
        case FX_PLAT:
            p.rt60 = P (1); p.size = sizeScale (P (2), 2, 100, 0.4f, 1.4f); p.dampHz = P (3); p.diffuse = 0.4f + 0.6f * (P (4) - 1) / 29;
            p.loCut = P (6); p.hiCut = P (7); p.bassMult = P (8); p.xoverHz = P (9);
            p.modDepth = P (10) / 50.0f; p.modRate = 0.1f + P (11) / 100.0f * 2.5f; break;
        case FX_VREV:
            p.preDelayMs = P (0) + (E (4) == 1 ? 12.0f : 0.0f); p.rt60 = P (1); p.modDepth = P (2) / 100.0f;
            p.dampHz = (E (3) == 1 ? 3000.0f : 5000.0f) + 12000.0f * (P (9) - 0.25f) / 0.75f;
            p.diffuse = E (4) == 1 ? 1.0f : 0.7f; p.size = E (4) == 1 ? 1.2f : 0.9f;
            p.loCut = P (6); p.hiCut = P (7); p.bassMult = P (8); break;
        case FX_VRM:
            p.preDelayMs = P (0); p.rt60 = P (1); p.size = sizeScale (P (2), 2, 100, 0.3f, 1.5f); p.diffuse = (P (3) - 1) / 29;
            p.erLevel = P (4) / 100.0f; p.bassMult = P (6); p.dampHz = fxd::clampf (2500.0f * P (7) + 1500.0f, 1000, 20000);
            p.loCut = P (8); p.hiCut = P (9); p.erLms = P (10); p.erRms = P (11); p.freeze = E (12) == 1; break;
        default: break;
    }
    reverb.process (L, R, L, R, n, p, &longLine[0], &longLine[1]);
    if (t == FX_VREV && E (3) == 1)                       // "Vintage": una mica de color
        for (int i = 0; i < n; ++i) { L[i] = std::tanh (L[i] * 1.2f) / 1.2f; R[i] = std::tanh (R[i] * 1.2f) / 1.2f; }
}

} // namespace m32
