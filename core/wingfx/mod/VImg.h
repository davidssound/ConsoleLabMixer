// V-IMG - Velvet Imager (manual de la WING, 11.6)
// Motor: FX_IMG de la M32 (Stereo Imager); de moment només el guany (MS-WIDTH, STEREOIZE, MODE i DEEP no s'emulen).
#pragma once
#include "../Common.h"

namespace wing::fx {

inline FxModel vimg()
{
    return model ("V-IMG", "Velvet Imager", "MOD", m32::FX_IMG, {
        P ("wid", "MS-WIDTH", -1, 1, 0, false, "", none),
        P ("st", "STEREOIZE", 0, 100, 75, false, "%", none),
        P ("g", "GAIN", -12, 12, 0, false, "dB", "Out Gain"),
        E ("mode", "MODE", "K-STEREO|WIDE|MONO", 0, none),
        B ("deep", "DEEP", false, none) });
}

} // namespace wing::fx
