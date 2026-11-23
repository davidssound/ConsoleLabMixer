// VSS3 - VSS3 Reverb (manual de la WING, 11.4)
// Motor: FX_HALL de la M32. REV LVL fa de guany de sortida (@out); Size i Lo Cut fixos.
#pragma once
#include "../Common.h"

namespace wing::fx {

inline FxModel vss3()
{
    return withExtra (model ("VSS3", "VSS3 Reverb", "REVERB", m32::FX_HALL, {
        P ("dcy", "DECAY", 0.2, 10, 2.9, true, "s", "Decay"),
        P ("rvpdly", "REV PDLY", 0, 200, 0, false, "ms", "Pre Delay"),
        P ("hcut", "HI CUT", 200, 20000, 6500, true, "Hz", "Hi Cut|Damping"),
        P ("ldcy", "LO DCY", 0.5, 2, 1, true, "x", "Bass Multi"),
        P ("diff", "DIFFUSE", 0, 10, 6, false, "", "Diffuse", 2.9, 1),
        P ("rvlvl", "REV LVL", -24, 6, -6, false, "dB", "@out", 1, 6),
        P ("erlvl", "ER LVL", -24, 6, -6, false, "dB", none),
        P ("erpdly", "ER PDLY", 0, 200, 11, false, "ms", none) },
        { { "Size", 60.0f }, { "Lo Cut", 30.0f } }),
        // Extra: la resta de capes del manual (MAIN, ER, TAIL i MOD) i el PRESET. Encara no s'emulen. El manual no en dona els rangs:
        // SUPOSICIÓ, LOMID/HIMID/HI DCY com LO DCY (0,5-2). De les opcions (ER TYPE, ER SIZE, ER POS, REV TYPE, REV WID, MOD
        // TYPE) només se sap el valor que hi ha a la memòria. VIEW i LOAD són de la pantalla.
        {
        E ("preset", "PRESET", "Medium Vocal Hall", 0, none),
        B ("load", "LOAD", false, none),
        E ("ertype", "ER TYPE", "CHURCH", 0, none),
        E ("ersize", "ER SIZE", "LRG", 0, none),
        E ("erpos", "ER POS", "NEAR", 0, none),
        X ("erbal", "ER BAL", "", 0),
        X ("erlc", "ER LCUT", "Hz", 20),
        X ("ercol", "ER COL", "", 40),
        E ("rvtype", "REV TYPE", "SMOOTH", 0, none),
        E ("rvwid", "REV WID", "X-WIDE", 0, none),
        X ("rvbal", "REV BAL", "", 0),
        P ("lmdcy", "LOMID DCY", 0.5, 2, 1, true, "x", none),
        P ("hmdcy", "HIMID DCY", 0.5, 2, 1, true, "x", none),
        P ("hdcy", "HI DCY", 0.5, 2, 1, true, "x", none),
        X ("hsoft", "HI SOFT", "", -50),
        X ("lxo", "LO X/O", "Hz", 91.7),
        X ("mxo", "MID X/O", "Hz", 774),
        X ("hxo", "HI X/O", "Hz", 3776),
        X ("lshv", "LO SHV", "Hz", 178),
        X ("lsdmp", "LO DAMP", "dB", 0),
        E ("mtype", "MOD TYPE", "C", 0, none),
        X ("mrate", "MOD RATE", "", -30),
        X ("mwid", "MOD WID", "", 156),
        B ("view", "VIEW", false, none) });
}

} // namespace wing::fx
