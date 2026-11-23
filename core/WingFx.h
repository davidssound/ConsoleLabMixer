// WingFx.h - Els efectes del rack de la WING (manual de la WING, capítol 11) i com es fan sonar amb els motors
// d'efectes de l'emulació (FxDsp: els de la M32) o amb el processador propi.
//
// Cada model és en un fitxer propi a wingfx/ (wingfx/All.h en té la llista; wingfx/Common.h, el que comparteixen):
// el codi que fa servir la memòria (.snap, "mdl"), el nom del manual, la família, el motor que el fa sonar i els
// paràmetres (la clau a la memòria, el nom i el rang del manual i a quin paràmetre del motor va).
//
// Els codis i les claus són els de memòries reals de WING Edit 1.3 amb tots els models posats (fx1-fx5.snap).
// Els paràmetres que no surten a la taula es conserven tal com són a la memòria.
#pragma once
#include "wingfx/All.h"
#include <cctype>
#include <cmath>
#include <string>
#include <vector>

namespace wing {

// Normalitza un codi per comparar-lo ("ST-DL" = "stdl")
inline std::string fxNorm (const std::string& s)
{
    std::string o;
    for (char c : s) if (std::isalnum ((unsigned char) c)) o += (char) std::toupper ((unsigned char) c);
    return o;
}

inline const FxModel* findFxModel (const std::string& code)
{
    if (code.empty() || code == "NONE") return nullptr;
    for (const auto& m : fxLibrary()) if (code == m.code) return &m;      // primer, el codi exacte (*SOUL* no és SOUL)
    const std::string n = fxNorm (code);
    for (const auto& m : fxLibrary())
    {
        if (fxNorm (m.code) == n) return &m;
        for (auto* a : m.aliases) if (fxNorm (a) == n) return &m;
    }
    return nullptr;
}

// Valor d'un paràmetre de la WING convertit a les unitats del paràmetre del motor
inline double fxConvert (const FxP& p, double v)
{
    switch (p.conv)
    {
        case CV_DB2PCT: return 100.0 * std::pow (10.0, v / 20.0);
        case CV_PCT2DB: return v <= 0 ? -60.0 : 20.0 * std::log10 (v / 100.0);
        case CV_RATIO_CMB:                   // relació -> índex de la llista del Combinator
        {
            static const double r[13] = { 1.1, 1.2, 1.3, 1.5, 1.7, 2, 2.5, 3, 3.5, 4, 5, 7, 10 };
            int best = 0;
            for (int k = 1; k < 13; ++k) if (std::abs (r[k] - v) < std::abs (r[best] - v)) best = k;
            return v > 15 ? 13.0 : (double) best;
        }
        default: return v * p.scale + p.offset;
    }
}

} // namespace wing
