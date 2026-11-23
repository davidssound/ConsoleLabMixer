// wingfx/Common.h - El que comparteixen tots els efectes de la WING (un fitxer per model a les carpetes de
// wingfx/; la llista sencera, a wingfx/All.h).
//
// Cada model diu:
//   - el codi de la memòria (.snap, "mdl"), el nom del manual i la família;
//   - quin motor el fa sonar:
//       * un motor d'efectes de la M32 (FxDefs/FxDsp: m32::FX_HALL, ...): cada paràmetre de la WING va a un
//         paràmetre del motor (FxP::m32), amb una conversió si cal (scale/offset/conv), i hi pot haver
//         paràmetres del motor amb un valor fix (fixed);
//       * kNativeFx: el processador propi (filtres, gate, EQ, bandes dinàmiques, compressors, limitador): el
//         model porta una funció native() que passa els valors de la memòria a NativeCfg;
//       * una conversió especial (custom): GEQ, C5-Combinator;
//       * -1: no s'emula (passa el so).
//   - els paràmetres: clau a la memòria, nom i rang del manual, unitats i valor per defecte (els mateixos que
//     mostra l'emulador a la pàgina d'efectes).
#pragma once
#include "../ChannelStrip.h"
#include "../FxDefs.h"
#include "../M32Map.h"
#include "../WingSnap.h"
#include "../WingCombinator.h"
#include "../wingdyn/La2aCircuit.h"
#include "../wingdyn/Fet1176Circuit.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

namespace wing {

enum FxConv { CV_LIN = 0, CV_DB2PCT, CV_RATIO_CMB, CV_PCT2DB };
constexpr int kNativeFx = 1000;          // motor: el processador propi (no és cap tipus de FxDefs)
constexpr int kCombinatorFx = 1001;      // motor: el Combinator de 5 bandes (WingCombinator.h)

// Un paràmetre de la WING
struct FxP
{
    const char* key;        // clau a la memòria (fx/N/<key>)
    const char* label;      // nom al manual / a la pantalla de la WING
    double lo, hi, def;     // rang i valor per defecte (unitats de la WING)
    bool log;
    const char* unit;
    const char* m32;        // paràmetre del motor ("A|B" = tots dos; "@out" = guany de sortida; "" = no s'emula)
    double scale = 1.0, offset = 0.0;     // motor = valor * scale + offset (conv = CV_LIN)
    int conv = CV_LIN;
    const char* opts = nullptr;           // valor de text: opcions "A|B|C" (el motor rep l'índex)
    bool isBool = false;                  // valor true/false (el motor rep 0/1)
    const char* specials = nullptr;       // valor de text que és un número ("1.6", "200") o una d'aquestes opcions ("AUTO", "A1|A2")
    int defSpecial = -1;                  // per defecte, aquesta opció (si no, el número def)
    // (només als paràmetres "extra" de FxModel)
    bool direct = false;                  // el processador propi el llegeix directament de la memòria (s'emula)
    bool noRange = false;                 // no se'n sap el rang (lo = hi = el valor que hi ha a la memòria)
};

// ---- Processador propi (models sense equivalent a la M32: EQ i channel strips, Speaker Manager, EQ dinàmica,
// BODYREZ): polaritat, filtres, gate, EQ paramètrica, bandes dinàmiques, compressor, limitador i guany de sortida
struct NBand { int type = -1; float f = 1000.0f, g = 0.0f, q = 1.0f; };            // type: m32::map::EqType
// Una banda d'EQ dinàmica. type: 0 = campana, 1 = prestatge de greus, 2 = prestatge d'aguts, 3 = plana (sense filtre:
// guany de tota la banda). slope: pendent dels prestatges, 6 o 12 dB/oct.
struct NDyn  { float f = 1000.0f, q = 1.0f, g = 0.0f, thr = -20.0f, ratio = 2.0f, att = 50.0f, rel = 300.0f; bool above = true; int type = 0, slope = 12; };
// Amplificador de guitarra (els models AMP): filtres abans de saturar (pre), compressió ("sag"), saturació, i filtres
// després (voice: la veu de l'amplificador i la caixa; tone: els controls de to). Va al principi de la cadena.
//   ABand.type: kAHp1/kALp1 (passa-alts/baixos de 6 dB/oct), kAHp2/kALp2 (de 12 dB/oct, amb Q), kALs, kAPk, kAHs (RBJ)
enum AmpBandType { kAHp1 = 0, kALp1, kAHp2, kALp2, kALs, kAPk, kAHs };
struct ABand { int type = -1; float f = 1000.0f, g = 0.0f, q = 0.7071f; };
struct AmpCfg
{
    bool on = false;
    int npre = 0, nvoice = 0, ntone = 0;
    std::array<ABand, 8> pre {};
    std::array<ABand, 16> voice {};
    std::array<ABand, 8> tone {};
    float sagThr = 0.0f, sagRatio = 1.0f;   // compressió abans de saturar (mesura l'entrada): llindar (pic d'un sinus, dBFS) i relació
    float inDb = 0.0f;                      // guany fins a la saturació (tot, amb els filtres pre)
    float hard = 0.0f, asym = 0.0f;         // forma: 0 = tanh, 1 = retall dur; asimetria (harmònics parells, 0-0,6)
    float outDb = 0.0f;                     // guany després de la saturació (tot, amb voice; el to va a part)
    bool cab = false; float drive = 5.0f;   // (per al dibuix: CABINET i el control de guany, 0-10)
};
// Un filtre d'ABand en un biquad de la M32
inline void ampBiquad (m32::Biquad& q, const ABand& b, double fs)
{
    switch (b.type)
    {
        case kAHp1: q.setFirstOrder (true, fs, b.f); break;
        case kALp1: q.setFirstOrder (false, fs, b.f); break;
        case kAHp2: q.setPass (true, fs, b.f, b.q); break;
        case kALp2: q.setPass (false, fs, b.f, b.q); break;
        case kALs:  q.set (m32::map::LShv, fs, b.f, b.g, b.q); break;
        case kAHs:  q.set (m32::map::HShv, fs, b.f, b.g, b.q); break;
        case kAPk:  q.set (m32::map::PEQ, fs, b.f, b.g, b.q); break;
        default:    q.bypass = true; break;
    }
}
// Guany d'uns quants filtres a una freqüència (dB)
template <size_t N> inline double ampGainAt (const std::array<ABand, N>& bs, int n, double f, double fs = 48000.0)
{
    double g = 0.0;
    for (int k = 0; k < n; ++k) { m32::Biquad q; ampBiquad (q, bs[(size_t) k], fs); g += q.magnitudeDb (f, fs); }
    return g;
}

struct NativeCfg
{
    bool invert = false;
    int hpOrder = 0, lpOrder = 0;                    // 0 = sense filtre, 2 = 12 dB/oct, 4 = 24 dB/oct
    float hpF = 20.0f, lpF = 20000.0f;
    bool gateOn = false; float gThr = -40.0f, gRange = 40.0f, gHold = 20.0f, gRel = 200.0f;
    int gMode = 3; float gRatio = 2.0f, gAtt = 0.5f;            // gMode: m32::map::GateMode (3 = gate, 4 = ducker, 0-2 = expansor amb gRatio)
    bool eqOn = false; float eqMix = 1.0f; int nb = 0; std::array<NBand, 10> b {};
    int nd = 0; std::array<NDyn, 3> d {};
    bool compOn = false; float cThr = -10.0f, cRatio = 3.0f, cAtt = 10.0f, cRel = 150.0f, cKnee = 3.0f, cGain = 0.0f;
    bool cRms = false, cLog = true; float cHold = 0.0f, cSplit = 0.0f, cRel2 = 0.0f;   // detector RMS, corba LOG/LIN, hold, alliberament en dues etapes
    // (cRatio negatiu: com més fort, més fluix: -4 = 4 dB de pujada a l'entrada baixen 1 dB a la sortida)
    bool comp2On = false; float c2Thr = -10.0f, c2Ratio = 3.0f, c2Att = 10.0f, c2Rel = 500.0f, c2Knee = 6.0f, c2Gain = 0.0f;   // segon, en sèrie
    bool c2Rms = true; float c2Split = 0.0f, c2Rel2 = 0.0f;      // detector RMS; alliberament en dues etapes (c2Split de la reducció, amb c2Rel2)
    bool limOn = false; float lIn = 0.0f, lCeil = -0.5f, lRel = 200.0f;
    float outDb = 0.0f;
    float mix = 1.0f;                                            // sec/processat de tot (compressió en paral·lel)
    AmpCfg amp;                                                  // amplificador de guitarra (models AMP), al principi
    La2aCfg la2a;                                                // LA-2A (circuit): wingdyn/La2aCircuit.h, on va comp2
    Fet1176Cfg fet;                                              // 1176 (circuit): wingdyn/Fet1176Circuit.h, després
};

// Un efecte, a punt per sonar. type: tipus de FxDefs (real[] = els seus paràmetres), kNativeFx (nat),
// kCombinatorFx (cmb) o -1 (passa el so)
struct Fx  { int type = -1; float mix = 1.0f; float outDb = 0.0f; std::array<float, 64> real {}; NativeCfg nat; CmbCfg cmb; };

// Posa un motor de la M32 amb els seus valors per defecte
inline void fxStart (Fx& fx, int type)
{
    fx.type = type;
    const auto& defs = m32::fxTypes()[(size_t) type].params;
    for (size_t i = 0; i < defs.size() && i < 64; ++i) fx.real[i] = defs[i].def;
}
// Un paràmetre del motor de la M32, pel nom (dins del seu rang)
inline void setReal (Fx& fx, const char* name, double value)
{
    if (name[0] == '#') { const int i = std::atoi (name + 1); if (i >= 0 && i < 64) fx.real[(size_t) i] = (float) value; return; }   // valor intern (#48...)
    const auto& defs = m32::fxTypes()[(size_t) fx.type].params;
    for (size_t i = 0; i < defs.size() && i < 64; ++i)
        if (defs[i].name == name)
        {
            const float lo = std::min (defs[i].lo, defs[i].hi), hi = std::max (defs[i].lo, defs[i].hi);
            fx.real[i] = std::min (hi, std::max (lo, (float) value));
            return;
        }
}

// Valor d'un paràmetre de la taula a la memòria: número, true/false o text (opcions -> índex)
inline double fxValue (const JValue* v, const FxP& p)
{
    const JValue* c = v ? v->child (p.key) : nullptr;
    if (c == nullptr) return p.def;
    if (c->type == JValue::Bool) return c->boolean() ? 1.0 : 0.0;
    if (c->type == JValue::String)
    {
        const std::string t = c->str();
        if (p.opts != nullptr)
        {
            int idx = 0;
            const char* a = p.opts;
            while (true)
            {
                const char* b = std::strchr (a, '|');
                const std::string o = b ? std::string (a, (size_t) (b - a)) : std::string (a);
                if (o == t) return idx;
                if (! b) break;
                a = b + 1; ++idx;
            }
            return p.def;
        }
        return std::atof (t.c_str());
    }
    return c->number (p.def);
}

// Lectura dels valors d'un efecte a la memòria (fx/N), per a les conversions pròpies (native, custom)
struct FxRead
{
    const JValue* v = nullptr;
    const JValue* get (const std::string& k) const { return v ? v->child (k) : nullptr; }
    // número (si la clau no hi és o no és un número: d)
    double num (const std::string& k, double d) const { const JValue* c = get (k); return c && c->type == JValue::Number ? c->number (d) : d; }
    // true/false (si no hi és o no és true/false: d)
    bool flag (const std::string& k, bool d) const { const JValue* c = get (k); return c && c->type == JValue::Bool ? c->boolean() : d; }
    // text ("" si no hi és)
    std::string text (const std::string& k) const { const JValue* c = get (k); return c ? c->str() : std::string(); }
    // un paràmetre de la taula (amb les opcions de text convertides a índex)
    double value (const FxP& p) const { return fxValue (v, p); }
};

// Interpolació lineal en una taula de punts (x creixent); fora de la taula, el primer o l'últim valor.
// Per passar d'un valor de la WING a un valor mesurat (p. ex. el llindar del 1176 per a cada valor d'INPUT).
inline double lerpTable (std::initializer_list<std::pair<double, double>> t, double x)
{
    const auto* p = t.begin();
    if (x <= p->first) return p->second;
    for (const auto* q = p + 1; q != t.end(); ++q, ++p)
        if (x <= q->first) return p->second + (q->second - p->second) * (x - p->first) / std::max (1e-12, q->first - p->first);
    return (t.end() - 1)->second;
}

// "1k6" -> 1600, "16k" -> 16000, "35" -> 35
inline double parseHz (const std::string& t)
{
    const size_t k = t.find ('k');
    if (k == std::string::npos) return std::atof (t.c_str());
    const std::string whole = t.substr (0, k), frac = t.substr (k + 1);
    return std::atof (whole.c_str()) * 1000.0 + (frac.empty() ? 0.0 : std::atof (("0." + frac).c_str()) * 1000.0);
}
// Potenciòmetre de 0 a 10 -> freqüència entre lo i hi (escala logarítmica)
inline float knobHz (double knob, double lo, double hi) { return (float) (lo * std::pow (hi / lo, std::clamp (knob, 0.0, 10.0) / 10.0)); }
// Potenciòmetre de 0 a 10 -> Q de 0.5 a 2.5
inline float knobQ (double knob) { return (float) (0.5 * std::pow (5.0, std::clamp (knob, 0.0, 10.0) / 10.0)); }

// Afegeix una banda a l'EQ del processador propi (type: kLShv, kPEQ, kHShv...)
constexpr int kLShv = m32::map::LShv, kPEQ = m32::map::PEQ, kHShv = m32::map::HShv;
inline void addBand (NativeCfg& n, int type, double f, double g, double q)
{
    if (n.nb >= (int) n.b.size()) return;
    n.b[(size_t) n.nb++] = NBand { type, (float) f, (float) g, (float) q };
}

// ---- Un model ----
struct FxModel
{
    const char* code;                       // "mdl" a la memòria
    std::vector<const char*> aliases;       // altres codis possibles (per reconèixer memòries reals)
    const char* name;                       // nom al manual
    const char* family;                     // REVERB, DELAY, MOD, PITCH, EXCITER, SUB, AMP, DYN, EQ, STRIP, ALTRES
    int engine;                             // tipus de FxDefs, kNativeFx, kCombinatorFx (-1 = no s'emula: passa el so)
    bool verified;                          // codi i claus vistos en memòries reals
    std::vector<FxP> params;
    std::vector<std::pair<const char*, float>> fixed;    // paràmetres del motor amb un valor fix
    bool (*native) (const FxRead&, NativeCfg&) = nullptr;                // processador propi: memòria -> NativeCfg
    bool (*custom) (const FxModel&, const FxRead&, Fx&) = nullptr;      // conversió especial (omple tot l'Fx)
    const char* source = nullptr;                                        // el fitxer on és (fxSourceName)
    // Paràmetres que la WING té (són a la memòria) però que no són a params: no surten a la pàgina d'efectes ni van
    // al motor. Hi són perquè la llista sigui completa (FxProbe: vincles amb plugins). Si el processador propi en
    // llegeix algun directament, porta direct = true. Els noms surten del manual; vegeu cada model.
    std::vector<FxP> extra;
};

// El fitxer d'un model, a partir de core/: "wingfx/reverb/Hall.h"
inline std::string fxSourceName (const FxModel& m)
{
    std::string f = m.source != nullptr ? m.source : "";
    for (auto& c : f) if (c == '\\') c = '/';
    const size_t k = f.rfind ("wingfx/");
    return k == std::string::npos ? f : f.substr (k);
}

// ---- Per escriure els models ----
namespace fx {

constexpr const char* none = "";            // paràmetre que no s'emula

// Paràmetre continu: clau, nom, mínim, màxim, per defecte, escala logarítmica, unitats, paràmetre del motor
// (i, si cal, motor = valor * sc + of, o una conversió cv)
inline FxP P (const char* k, const char* l, double lo, double hi, double d, bool lg, const char* u, const char* m,
              double sc = 1.0, double of = 0.0, int cv = CV_LIN)
{
    FxP p { k, l, lo, hi, d, lg, u, m, sc, of, cv };
    return p;
}
// Paràmetre de text amb opcions ("A|B|C"); d = índex de l'opció per defecte
inline FxP E (const char* k, const char* l, const char* opts, int d, const char* m)
{
    int n = 1;
    for (const char* c = opts; *c; ++c) if (*c == '|') ++n;
    FxP p { k, l, 0, (double) (n - 1), (double) d, false, "", m };
    p.opts = opts;
    return p;
}
// Interruptor (true/false)
// Un valor que és un número o una opció especial (SOUL Bus: RELEASE = segons o AUTO; Even Comp/Lim: RECOVERY = ms, A1 o A2).
// A la memòria és un text: "1.6", "AUTO".
inline FxP H (const char* k, const char* l, double lo, double hi, double d, bool lg, const char* u, const char* specials, int defSpecial, const char* m)
{
    FxP p { k, l, lo, hi, d, lg, u, m };
    p.specials = specials;
    p.defSpecial = defSpecial;
    return p;
}

inline FxP B (const char* k, const char* l, bool d, const char* m)
{
    FxP p { k, l, 0, 1, d ? 1.0 : 0.0, false, "", m };
    p.isBool = true;
    return p;
}
// (file: el fitxer que el crida, el posa el compilador)
inline FxModel model (const char* code, const char* name, const char* family, int engine, std::vector<FxP> params,
                      std::vector<std::pair<const char*, float>> fixed = {}, const char* file = __builtin_FILE())
{
    FxModel m { code, {}, name, family, engine, true, std::move (params), std::move (fixed) };
    m.source = file;
    return m;
}
// Model amb el processador propi
inline FxModel nativeModel (const char* code, const char* name, const char* family, std::vector<FxP> params,
                            bool (*fn) (const FxRead&, NativeCfg&), const char* file = __builtin_FILE())
{
    FxModel m = model (code, name, family, kNativeFx, std::move (params), {}, file);
    m.native = fn;
    return m;
}
inline std::vector<FxP> join (std::vector<FxP> a, const std::vector<FxP>& b) { a.insert (a.end(), b.begin(), b.end()); return a; }

// ---- Per als paràmetres "extra" (FxModel::extra) ----
// Que el processador propi llegeix directament
inline FxP direct (FxP p) { p.direct = true; return p; }
// Un número del qual no se'n sap el rang (el manual no el diu): d = el valor de la memòria
inline FxP X (const char* k, const char* l, const char* u, double d)
{
    FxP p { k, l, d, d, d, false, u, none };
    p.noRange = true;
    return p;
}
// Un model amb els paràmetres extra
inline FxModel withExtra (FxModel m, std::vector<FxP> extra) { m.extra = std::move (extra); return m; }

} // namespace fx
} // namespace wing
