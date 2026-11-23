// wingdyn/Common.h - Els models de dinàmica dels canals, busos, mains i matrius de la WING (manual, 11.2): el que
// es pot triar als llocs GATE i COMP (a tots dos hi ha els mateixos models). Un fitxer per model a wingdyn/; la
// llista, a wingdyn/All.h.
//
// Cada model diu el codi de la memòria ("mdl" de gate/ o dyn/), el nom del manual, la mena (COMP, GATE...), els
// paràmetres (clau a la memòria, nom, rang, unitats, per defecte) i la conversió al processador propi
// (NativeCfg: gate/expansor/ducker, compressor, segon compressor, limitador, banda dinàmica, guany, mix).
// El WING Compressor (COMP) al lloc COMP i el WING Gate (GATE) al lloc GATE fan servir el camí de sempre
// (WingModel.h: dynOf, gateOf); tots els altres, i aquests dos a l'altre lloc, el processador propi.
//
// verified = el codi i les claus s'han vist en memòries reals. Els altres són una proposta (com a la resta de la
// WING) fins que tinguem una memòria amb tots els models: es poden triar i sonen, però una memòria real amb un
// d'aquests models pot portar uns altres noms (llavors el model surt com a desconegut i el so passa sense tocar).
#pragma once
#include <cmath>
#include <algorithm>
#include "../wingfx/Common.h"

namespace wing {

struct DynModel
{
    const char* code;
    const char* name;
    const char* kind;                                         // "COMP", "GATE", "DE-ESSER", "ALTRES"
    bool verified;
    std::vector<FxP> params;
    bool (*make) (const FxRead&, NativeCfg&) = nullptr;     // nullptr = encara no s'emula (el so passa sense tocar)
    const char* source = nullptr;
    const char* wing = nullptr;                               // (circuits de Console Lab) el model de la WING que es desa a la memòria
};

inline std::string dynSourceName (const DynModel& m)
{
    std::string f = m.source != nullptr ? m.source : "";
    for (auto& c : f) if (c == '\\') c = '/';
    const size_t k = f.rfind ("wingdyn/");
    return k == std::string::npos ? f : f.substr (k);
}

namespace dyn {
using fx::P; using fx::E; using fx::B; using fx::H; using fx::none;

inline DynModel model (const char* code, const char* name, const char* kind, bool verified, std::vector<FxP> params,
                       bool (*make) (const FxRead&, NativeCfg&), const char* file = __builtin_FILE())
{
    DynModel m { code, name, kind, verified, std::move (params), make, file };
    return m;
}
// MIX i GAIN de dalt de la pantalla (els tenen els compressors)
inline std::vector<FxP> withMixGain (std::vector<FxP> p)
{
    p.insert (p.begin(), P ("gain", "GAIN", -6, 24, 0, false, "dB", none));
    p.insert (p.begin(), P ("mix", "MIX", 0, 100, 100, false, "%", none));
    return p;
}
inline void mixGain (const FxRead& r, NativeCfg& n)
{
    n.mix = (float) (r.num ("mix", 100) / 100.0);
    n.outDb += (float) r.num ("gain", 0);
}
// Relació de text ("1:3", "3", "GATE") -> número (0 = gate)
inline double ratioOf (const FxRead& r, const char* key, double def)
{
    const JValue* c = r.get (key);
    if (c == nullptr) return def;
    if (c->type == JValue::Number) return c->number (def);
    const std::string t = c->str();
    if (t == "GATE") return 0.0;
    const size_t k = t.find (':');
    const double v = std::atof (t.c_str() + (k == std::string::npos ? 0 : k + 1));
    return v > 0.0 ? v : def;
}
// La corba estàtica (sortida en dB per a una entrada en dB, sense temps) d'un processador propi: per als gràfics
inline float curveDb (const NativeCfg& c, float in)
{
    auto comp = [] (float lvl, float thr, float ratio, float knee)
    {
        const float over = lvl - thr, slope = 1.0f / (ratio < 0.0f ? std::min (-0.05f, ratio) : std::max (1.0f, ratio)) - 1.0f;
        if (knee > 0 && 2 * std::abs (over) <= knee) return slope * (over + knee / 2) * (over + knee / 2) / (2 * knee);
        return over > 0 ? slope * over : 0.0f;
    };
    float x = in;
    if (c.gateOn)
    {
        if (c.gMode == 3) { if (x < c.gThr) x -= c.gRange; }
        else if (c.gMode == 4) { if (x >= c.gThr) x -= c.gRange; }
        else if (x < c.gThr) x += std::max (-c.gRange, (x - c.gThr) * (std::max (1.0f, c.gRatio) - 1.0f));
    }
    if (c.compOn) x += comp (x, c.cThr, c.cRatio, c.cKnee) + c.cGain;
    if (c.comp2On) x += comp (x, c.c2Thr, c.c2Ratio, c.c2Knee) + c.c2Gain;
    if (c.la2a.on) x = La2aCircuit::staticDb (c.la2a, x);           // circuits: la corba simulada
    if (c.fet.on) x = Fet1176Circuit::staticDb (c.fet, x);
    if (c.limOn) x = std::min (x + c.lIn, c.lCeil);
    x += c.outDb;
    if (c.mix < 0.999f)
    {
        const double wet = std::pow (10.0, x / 20.0), dry = std::pow (10.0, in / 20.0);
        x = (float) (20.0 * std::log10 (std::max (1e-9, c.mix * wet + (1.0 - c.mix) * dry)));
    }
    return x;
}
// El llindar que es dibuixa
inline float thresholdDb (const NativeCfg& c)
{
    if (c.compOn) return c.cThr;
    if (c.comp2On) return c.c2Thr;
    if (c.gateOn) return c.gThr;
    if (c.limOn) return c.lCeil - c.lIn;
    if (c.la2a.on || c.fet.on)                                       // circuits: on la corba baixa 1 dB
    {
        NativeCfg k = c; k.outDb = 0.0f; k.mix = 1.0f;
        const float g0 = curveDb (k, -60.0f) + 60.0f;
        for (float in = -60.0f; in <= 12.0f; in += 0.5f) if (curveDb (k, in) - in < g0 - 1.0f) return in;
    }
    return -20.0f;
}



} // namespace dyn
} // namespace wing
