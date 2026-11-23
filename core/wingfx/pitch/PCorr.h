// PCORR - Pitch Fix (manual de la WING, 11.7)
// No s'emula (passa el so sense tocar-lo).
#pragma once
#include "../Common.h"

namespace wing::fx {

inline FxModel pcorr()
{
    return withExtra (model ("PCORR", "Pitch Fix", "PITCH", -1, {
        P ("spd", "SPEED", 0, 100, 50, false, "", none),
        P ("amnt", "AMOUNT", 0, 100, 25, false, "%", none),
        P ("a4", "A4", 430, 450, 440, false, "Hz", none) }),
        // Extra: les 12 tecles del piano (el manual: cada nota es pot desactivar). No se sap si true vol dir desactivada.
        {
        B ("sw_c", "NOTA C", false, none),
        B ("sw_db", "NOTA Db", false, none),
        B ("sw_d", "NOTA D", false, none),
        B ("sw_eb", "NOTA Eb", false, none),
        B ("sw_e", "NOTA E", false, none),
        B ("sw_f", "NOTA F", false, none),
        B ("sw_gb", "NOTA Gb", false, none),
        B ("sw_g", "NOTA G", false, none),
        B ("sw_ab", "NOTA Ab", false, none),
        B ("sw_a", "NOTA A", false, none),
        B ("sw_bb", "NOTA Bb", false, none),
        B ("sw_b", "NOTA B", false, none) });
}

} // namespace wing::fx
