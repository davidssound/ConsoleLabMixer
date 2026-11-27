// mixer/Shown.h - Quins models es poden triar als menús del mesclador, i amb quin nom. Sense JUCE.
//
// Només els bàsics de la WING i els que ja tenim fets bé (els circuits, les reverbs). Els altres hi continuen sent
// (una escena que en té un, sona igual), però no surten als menús fins que els fem:
//   lloc GATE      Gate/Expander, Expander, Source Extractor
//   lloc COMP      Compressor
//   tots dos       els circuits (LA-2A, 1176, Transient Designer) i el Wave Designer (calibrat amb el Smack Attack)
//   + EFECTE       les reverbs, els circuits (PSA-1, LA-2A, 1176, Transient Designer) i el RACKAMP (la PSA-1 ajustada)
// Els noms, sense "WING " al davant ("WING Compressor" -> "Compressor").
#pragma once
#include <string>
#include "../../fxkit/FxUnit.h"
#include "../wingdyn/All.h"

namespace mixer::shown {

inline bool dyn (const std::string& code, const std::string& slot)
{
    if (code == "LA2A-C" || code == "1176-C" || code == "SPLTD-C" || code == "WAVE") return true;
    if (slot == "gate") return code == "GATE" || code == "EXP" || code == "PSE";
    return code == "COMP";
}

inline bool fx (const fxkit::Info& i) { return i.family == "REVERB" || i.circuit != 0 || i.code == "RACKAMP"; }

inline std::string name (const char* n)
{
    std::string s = n != nullptr ? n : "";
    return s.rfind ("WING ", 0) == 0 ? s.substr (5) : s;
}

} // namespace mixer::shown
