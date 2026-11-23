// wingdyn/Circuits.h - Els models "de circuit" dels llocs GATE i COMP de Console Lab: processadors fets a partir de
// l'esquema de l'aparell.
//   LA2A-C  LA-2A (circuit): Teletronix LA-2A, esquema C-10953 de 1968 (La2aCircuit.h)
//   1176-C  1176 (circuit): FET/RACK D, clon de l'UREI 1176LN Rev D (Fet1176Circuit.h, de Esquemes/fet_rack_d.py)
// Els controls són els del model de la WING que emulen el mateix aparell (LA Leveler i 76 Limiter Amp: els mateixos que
// el plugin), i a la memòria (.snap) s'hi desa aquest model amb els seus valors: la WING i WING Edit hi veuen un LA
// Leveler o un 76 Limiter Amp. Que el lloc sona amb el circuit ho diu una marca nostra a la memòria (fora d'ae_data:
// "consolelab": { "ch": { "1": { "dyn": "LA2A-C" } } }), que només llegeix Console Lab (Model::setLabModel). Si el lloc
// ja no té el model de la WING del circuit (l'han canviat a la taula o a WING Edit), la marca no fa res.
// Els codis LA2A-C i 1176-C són nostres.
#pragma once
#include "Common.h"
#include "Classic.h"
#include "LaLeveler.h"
#include "Fet76.h"

namespace wing {

namespace circuit {
using namespace dyn;

// LA-2A, amb les claus del LA Leveler: LA GAIN (ingain) i PEAK REDUCTION (peak), 0..100 com al panell, LIMIT/COMPRESS
// (mode) i el MIX i el GAIN de dalt de la pantalla de la WING
inline bool la2aMake (const FxRead& r, NativeCfg& n)
{
    const double gain = r.num ("ingain", 40), peak = r.num ("peak", 20);
    n.la2a.on = true;
    n.la2a.limit = r.text ("mode") == "LIMIT";
    // GAIN (R1): guany total sense compressió. PEAK REDUCTION (R2): guany de la cadena lateral (dB). La forma dels dos
    // potenciòmetres no surt a l'esquema: és la que dona el guany i el llindar mesurats a l'UADx LA-2A Gray
    n.la2a.outDb = (float) lerpTable ({ { 0, -90.0 }, { 5, -20.55 }, { 16, -1.42 }, { 28, 6.10 }, { 39, 13.09 }, { 50, 17.85 }, { 61, 21.31 },
                                        { 72, 26.27 }, { 84, 31.24 }, { 95, 38.01 }, { 100, 39.15 } }, gain);
    n.la2a.scDb = (float) lerpTable ({ { 0, -60.0 }, { 5, -1.9 }, { 20, 10.4 }, { 35, 21.25 }, { 50, 26.8 }, { 65, 31.2 }, { 80, 39.7 },
                                       { 100, 47.5 } }, peak);
    mixGain (r, n);                                               // MIX (compressió en paral·lel) i GAIN
    return true;
}

// 1176, amb les claus del 76 Limiter Amp: INPUT i OUTPUT (-48..0 dB, els potenciòmetres de la WING), ATTACK i RELEASE
// (1..7, 7 = el més ràpid), RATIO (4, 8, 12, 20 o ALL: tots els botons premuts), MIX i GAIN.
// El circuit té INPUT i OUTPUT en dB de guany (amb INPUT 0 el llindar del 4:1 és a -24 dBFS i el guany sense compressió és
// INPUT + OUTPUT). La traducció fa que, a cada posició, el llindar i el guany siguin els de l'UADx 1176LN (fet76Levels,
// les mateixes taules que el 76 Limiter Amp): és una tria nostra, l'esquema no diu com és el potenciòmetre d'entrada.
inline bool fet1176Make (const FxRead& r, NativeCfg& n)
{
    double thr = 0.0, gain = 0.0;
    fet76Levels (r.num ("in", -30), r.num ("out", -27), thr, gain);
    n.fet.on = true;
    n.fet.inDb = (float) (-24.0 - thr);
    n.fet.outDb = (float) (gain - n.fet.inDb);
    n.fet.attack = (float) r.num ("att", 2);
    n.fet.release = (float) r.num ("rel", 2);
    const std::string t = r.text ("ratio");
    n.fet.ratio = t == "4" ? 0 : t == "12" ? 2 : t == "20" ? 3 : t == "ALL" ? 4 : 1;
    mixGain (r, n);                                               // MIX (el sec va retardat com el 1176) i GAIN
    return true;
}

} // namespace circuit

inline const std::vector<DynModel>& circuitLibrary()
{
    using namespace circuit;
    static const std::vector<DynModel> lib {
        { "LA2A-C", "LA-2A (circuit)", "COMP", true, dyn::la().params, la2aMake, "wingdyn/La2aCircuit.h", "LA" },
        { "1176-C", "1176 (circuit)", "COMP", true, dyn::limiter76().params, fet1176Make, "wingdyn/Fet1176Circuit.h", "76LA" },
    };
    return lib;
}
inline const DynModel* findCircuit (const std::string& code)
{
    for (const auto& m : circuitLibrary()) if (code == m.code) return &m;
    return nullptr;
}

} // namespace wing
