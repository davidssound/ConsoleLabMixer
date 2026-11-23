// *MASTER* - Mastering (manual de la WING, capítol 11)
// Processador propi: l'EQ de la MACH4 (eq/Mach4.h) i el limitador (sempre engegat).
#pragma once
#include "../Common.h"
#include "../eq/Mach4.h"

namespace wing::fx {

inline bool masterNative (const FxRead& r, NativeCfg& n)
{
    n.eqOn = r.flag ("eq_on", false); machEq (r, n);
    n.limOn = true; n.lIn = (float) r.num ("l_gin", 0); n.lCeil = (float) r.num ("l_gout", -0.5); n.lRel = (float) r.num ("l_rel", 500);
    return true;
}

inline FxModel mastering()
{
    return withExtra (nativeModel ("*MASTER*", "Mastering", "STRIP", {
        B ("eq_on", "EQ", false, none), P ("sub", "SUB", -12, 12, 0, false, "dB", none), P ("40", "40", -12, 12, 0, false, "dB", none),
        P ("160", "160", -12, 12, 0, false, "dB", none), P ("650", "650", -12, 12, 0, false, "dB", none), P ("2k5", "2K5", -12, 12, 0, false, "dB", none),
        P ("air", "AIR", 0, 12, 0, false, "dB", none), P ("l_gin", "LIM IN", 0, 18, 0, false, "dB", none),
        P ("l_gout", "LIM OUT", -18, 0, -0.5, false, "dB", none), P ("l_rel", "LIM REL", 20, 2000, 502, true, "ms", none) },
        masterNative),
        // Extra: els paràmetres dels models que formen l'strip (manual, 11.3) que no són a la llista. Rangs i noms
        // d'aquests models; els que porten direct els llegeix el processador d'aquí.
        {
        P ("t_drv", "TAPE DRIVE", 0, 100, 0, false, "", none),
        P ("t_spd", "TAPE SPEED", 7.5, 30, 15, false, "ips", none),
        B ("t_low", "TAPE LOW BUMP", false, none),
        B ("t_hi", "TAPE HIGH SHELV", false, none),
        B ("t_on", "TAPE", false, none),
        direct (E ("airm", "AIR FREQ", "2k5|5k|10k|20k|40k", 4, none)),
        P ("e_stlvl", "ENH LEVEL (STEREO)", -12, 12, 0, false, "dB", none),
        P ("e_lmf", "ENH LMF SPREAD", 0, 100, 0, false, "", none),
        P ("e_mlvl", "ENH LEVEL (MONO)", -12, 12, 0, false, "dB", none),
        X ("e_st", "ENH PAN (STEREO)", "", 0),
        X ("e_m", "ENH PAN (MONO)", "", 0),
        P ("e_bass", "ENH GAIN (BASS)", 0, 100, 0, false, "", none),
        P ("e_mid", "ENH GAIN (MID)", 0, 100, 0, false, "", none),
        P ("e_high", "ENH GAIN (HIGH)", 0, 100, 0, false, "", none),
        P ("e_bassf", "ENH FREQ (BASS)", 1, 50, 15, false, "", none),
        P ("e_midq", "ENH Q (MID)", 1, 50, 15, false, "", none),
        P ("e_highf", "ENH FREQ (HIGH)", 1, 50, 25, false, "", none),
        B ("e_on", "ENHANCER", false, none),
        P ("l_sqz", "LIM SQUEEZE", 0, 100, 0, false, "", none),
        P ("l_knee", "LIM KNEE", 0, 10, 3, false, "", none),
        B ("l_again", "LIM AUTO GAIN", true, none),
        P ("l_att", "LIM ATTACK", 0.05, 1, 0.05, true, "ms", none) });
}

} // namespace wing::fx
