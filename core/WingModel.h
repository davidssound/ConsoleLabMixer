// WingModel.h - La WING com a taula: llegeix una memòria (.snap) i en treu el que cal per fer sonar la
// mescla (Mix: dades simples, per passar al fil d'àudio), i permet canviar-ne valors des de la interfície.
//
// Del .snap (ae_data) es fa servir:
//   ch/1-40, aux/1-8 (entrades): font (in/conn) i si és estèreo (io/in/<grup>/<n>/mode = ST), guany del
//     preamp (io/in/../g) + trim, inversió, filtres LC/HC, EQ previ (peq), gate, EQ, dinàmica, inserts PRE/POST,
//     mute, fader (dB, -144 = -inf), pan (-100..100), assignació als 4 mains, 16 envios (mode PRE/POST/GRP
//     propi si "ind", si no el del bus), etiquetes (#D1 = DCA 1, #M2 = grup de mute 2)
//   bus/1-16, main/1-4, mtx/1-8: mono/estèreo, trim, EQ de 6 bandes + prestatges, dinàmica, inserts, mute, fader,
//     pan, envios als mains (busos) i a les matrius (MX1-8), mode dels envios del bus (busmode)
//   dca/1-16 (mute, fader), mgrp/1-8 (mute), fx/1-16 (model i paràmetres)
// Els efectes de la WING es fan amb els de l'emulació de la M32 (FxDsp) quan hi ha un equivalent; si no, passen
// el so sense tocar-lo (i la interfície ho diu).
#pragma once
#include "WingSnap.h"
#include "FxDefs.h"
#include "WingFx.h"
#include "wingdyn/All.h"
#include "WingCombinator.h"
#include "M32Map.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace wing {

constexpr int kCh = 40, kAux = 8, kIn = kCh + kAux, kBus = 16, kMain = 4, kMtx = 8, kDca = 16, kMgrp = 8, kFx = 16;
enum Tap { TapPre = 0, TapPost = 1, TapGrp = 2 };

// Grups de fonts (entrades de la WING i senyals interns que es poden fer servir com a font)
enum SrcGroup { G_LCL = 0, G_AUX, G_A, G_B, G_C, G_SC, G_USB, G_CRD, G_MOD, G_PLAY, G_AES, G_USR, G_OSC,
                G_BUS, G_MAIN, G_MTX, G_MON, kNumSrcGroups };
constexpr int kNumInGroups = G_OSC + 1;                // grups que són entrades físiques (els que van a la targeta)
inline const char* srcGroupName (int g)
{
    static const char* n[kNumSrcGroups] = { "LCL", "AUX", "A", "B", "C", "SC", "USB", "CRD", "MOD", "PLAY", "AES", "USR", "OSC",
                                            "BUS", "MAIN", "MTX", "MON" };
    return g >= 0 && g < kNumSrcGroups ? n[g] : "OFF";
}
inline int srcGroupOf (const std::string& s)
{
    for (int g = 0; g < kNumSrcGroups; ++g) if (s == srcGroupName (g)) return g;
    return -1;
}

// Grups de sortides de la WING (io/out)
enum OutGroup { O_LCL = 0, O_AUX, O_A, O_B, O_C, O_SC, O_USB, O_CRD, O_MOD, O_REC, O_AES, kNumOutGroups };
constexpr int kMaxOutPerGroup = 64;
inline const char* outGroupName (int g)
{
    static const char* n[kNumOutGroups] = { "LCL", "AUX", "A", "B", "C", "SC", "USB", "CRD", "MOD", "REC", "AES" };
    return g >= 0 && g < kNumOutGroups ? n[g] : "?";
}
inline int outGroupSize (int g)
{
    static const int n[kNumOutGroups] = { 8, 8, 48, 48, 48, 32, 48, 64, 64, 4, 2 };
    return g >= 0 && g < kNumOutGroups ? n[g] : 0;
}
struct OutRoute { int8_t grp = -1; int16_t n = 0; };    // font d'una sortida: grup (SrcGroup) i número 1..; -1 = OFF

struct Band   { int type = -1; float f = 1000.0f, g = 0.0f, q = 1.0f; };       // type: m32::map::EqType (-1 = res)
struct Eq     { bool on = false; float mix = 1.0f; int n = 0; std::array<Band, 10> b {}; };
struct Gate   { bool on = false; float thr = -40, range = 40, att = 10, hld = 10, rel = 200; float ratio = 0; };   // ratio 0 = porta; > 1 = expansor
// Un lloc GATE o COMP amb un model que no és el de sempre (wingdyn/): el processador propi
struct DynSlot { bool native = false, on = false, emulated = false; NativeCfg cfg; const char* name = ""; };   // on: el botó; emulated: té so
struct Dyn    { bool on = false; float thr = -10, ratio = 3, knee = 3, att = 50, hld = 20, rel = 150, gainDb = 0, mix = 1;
                bool rms = true, logEnv = true; };
struct Send   { bool on = false; float lvl = -144.0f; int tap = TapPre; float pan = 0.0f; bool plink = false; };
struct Assign { bool on = false; float lvl = 0.0f; bool pre = false; };
struct Insert { bool on = false; int fx = -1; };

struct Input
{
    bool stereo = false;
    int  srcGrp = -1;                 // SrcGroup de la font, -1 = cap (OFF)
    int  srcIn = 0;                   // número de la font dins del grup (0..); en estèreo, el de l'esquerra
    char order[5] = { 'G', 'E', 'D', 'I', 0 };   // ordre del processat ("proc": G gate, E EQ, D dinàmica, I insert 1); l'insert 2 és després del fader
    float gainDb = 0.0f, bal = 0.0f;
    bool inv = false;
    bool lc = false, hc = false;
    float lcf = 100.0f, hcf = 10000.0f;
    Eq peq, eq;
    Gate gate;
    Dyn dyn;
    DynSlot gateX, dynX;              // si el model del lloc no és el de sempre (WING Gate / WING Compressor)
    Insert pre, post;
    bool mute = false;
    float fdr = -144.0f, pan = 0.0f;
    std::array<Assign, kMain> main {};
    std::array<Send, kBus> send {};
    uint32_t dca = 0, mgrp = 0;
};

struct Strip                          // bus, main o matriu
{
    bool mono = false;
    float trim = 0.0f;
    Eq eq;
    Dyn dyn;
    DynSlot dynX;
    Insert pre, post;
    bool mute = false;
    float fdr = -144.0f, pan = 0.0f;
    std::array<Assign, kMain> main {};     // busos -> mains
    std::array<Assign, kMtx> mtx {};       // busos i mains -> matrius
    int busTap = TapPre;                   // busos: mode dels envios dels canals que no en tenen de propi
    uint32_t dca = 0, mgrp = 0;
};

struct Dca { bool mute = false; float fdr = -144.0f; };
// (NBand, NDyn, NativeCfg i Fx, els efectes: wingfx/Common.h)

struct Mix
{
    std::array<Input, kIn> in {};
    std::array<Strip, kBus> bus {};
    std::array<Strip, kMain> main {};
    std::array<Strip, kMtx> mtx {};
    std::array<Dca, kDca> dca {};
    std::array<bool, kMgrp> mgrpMute {};
    std::array<Fx, kFx> fx {};
    std::array<std::array<OutRoute, kMaxOutPerGroup>, kNumOutGroups> out {};
};

inline std::string inputPath (int i) { return i < kCh ? "ch/" + std::to_string (i + 1) : "aux/" + std::to_string (i - kCh + 1); }
inline std::string busPath (int b)   { return "bus/" + std::to_string (b + 1); }
inline std::string mainPath (int m)  { return "main/" + std::to_string (m + 1); }
inline std::string mtxPath (int m)   { return "mtx/" + std::to_string (m + 1); }

// ---- Traducció de la memòria --------------------------------------------------------------------------
namespace detail {

inline double num (const JValue* base, const char* key, double def)
{
    const JValue* v = base ? base->child (key) : nullptr;
    return v ? v->number (def) : def;
}
inline bool flag (const JValue* base, const char* key, bool def = false)
{
    const JValue* v = base ? base->child (key) : nullptr;
    return v ? v->boolean (def) : def;
}
inline std::string text (const JValue* base, const char* key)
{
    const JValue* v = base ? base->child (key) : nullptr;
    return v ? v->str() : std::string();
}

inline int tapOf (const std::string& s) { return s == "POST" ? TapPost : (s == "GRP" ? TapGrp : TapPre); }

// "#D1,#M2" -> DCA 1, grup de mute 2
inline void parseTags (const std::string& tags, uint32_t& dca, uint32_t& mgrp)
{
    dca = mgrp = 0;
    size_t i = 0;
    while ((i = tags.find ('#', i)) != std::string::npos && i + 2 <= tags.size())
    {
        const char kind = tags[i + 1];
        const int n = std::atoi (tags.c_str() + i + 2);
        if (kind == 'D' && n >= 1 && n <= kDca)  dca  |= 1u << (n - 1);
        if (kind == 'M' && n >= 1 && n <= kMgrp) mgrp |= 1u << (n - 1);
        i += 2;
    }
}

inline Insert insertOf (const JValue* v)
{
    Insert r;
    if (v == nullptr) return r;
    r.on = flag (v, "on");
    const std::string s = text (v, "ins");
    if (s.size() > 2 && s.compare (0, 2, "FX") == 0) { const int k = std::atoi (s.c_str() + 2); if (k >= 1 && k <= kFx) r.fx = k - 1; }
    if (r.fx < 0) r.on = false;
    return r;
}

// EQ de la WING (model STD): prestatge/tall baix "l", bandes "1".."bands", prestatge/tall alt "h"
inline Eq eqOf (const JValue* v, int bands, bool shelves)
{
    namespace mp = m32::map;
    Eq e;
    if (v == nullptr) return e;
    e.on = flag (v, "on");
    e.mix = (float) num (v, "mix", 100.0) / 100.0f;
    auto add = [&e] (int type, double f, double g, double q)
    {
        if (e.n >= (int) e.b.size()) return;
        const bool cut = type == mp::LCut || type == mp::HCut;
        if (! cut && std::abs (g) < 0.05) return;                   // banda plana: no cal
        e.b[(size_t) e.n++] = Band { type, (float) f, (float) g, (float) std::max (0.1, q) };
    };
    if (shelves && v->child ("lf") != nullptr)
        add (text (v, "leq") == "CUT" ? mp::LCut : mp::LShv, num (v, "lf", 80), num (v, "lg", 0), num (v, "lq", 1));
    for (int k = 1; k <= bands; ++k)
    {
        const std::string sk = std::to_string (k);
        if (v->child (sk + "f") == nullptr) continue;
        add (mp::PEQ, num (v, (sk + "f").c_str(), 1000), num (v, (sk + "g").c_str(), 0), num (v, (sk + "q").c_str(), 1));
    }
    if (shelves && v->child ("hf") != nullptr)
        add (text (v, "heq") == "CUT" ? mp::HCut : mp::HShv, num (v, "hf", 12000), num (v, "hg", 0), num (v, "hq", 1));
    if (e.n == 0) e.on = false;
    return e;
}

inline Dyn dynOf (const JValue* v)
{
    Dyn d;
    if (v == nullptr || v->child ("thr") == nullptr) return d;      // models sense llindar: no s'emulen
    d.on = flag (v, "on");
    d.thr = (float) num (v, "thr", -10);
    const JValue* r = v->child ("ratio");
    if (r == nullptr) d.ratio = 3.0f;
    else if (r->type == JValue::Number) d.ratio = (float) r->number();
    else { const std::string t = r->str(); const size_t c = t.find (':'); d.ratio = (float) std::atof (t.c_str() + (c == std::string::npos ? 0 : c + 1)); }
    if (d.ratio < 1.0f) d.ratio = 3.0f;
    d.knee = (float) num (v, "knee", 3);
    d.att = (float) num (v, "att", 30);
    d.hld = (float) num (v, "hld", 10);
    d.rel = (float) num (v, "rel", 150);
    d.gainDb = (float) num (v, "gain", 0);
    d.mix = (float) num (v, "mix", 100) / 100.0f;
    d.rms = text (v, "det") != "PEAK";
    d.logEnv = text (v, "env") != "LIN";
    return d;
}

inline Gate gateOf (const JValue* v)
{
    Gate g;
    if (v == nullptr || v->child ("thr") == nullptr) return g;
    g.on = flag (v, "on");
    g.thr = (float) num (v, "thr", -40);
    g.range = (float) num (v, "range", 40);
    g.att = (float) num (v, "att", 10);
    g.hld = (float) num (v, "hld", 10);
    g.rel = (float) num (v, "rel", 200);
    g.ratio = (float) dyn::ratioOf (FxRead { v }, "ratio", 0);     // "GATE" o res: porta; "1:3": expansor 1:3
    return g;
}

// El model d'un lloc de dinàmica: el de sempre (COMP al lloc COMP, GATE al lloc GATE) o un de wingdyn/ (processador
// propi). Un model desconegut o que encara no s'emula: el so passa sense tocar.
inline bool isDefaultDyn (const JValue* v, bool gateSlot)
{
    const std::string m = text (v, "mdl");
    if (! (m.empty() || m == (gateSlot ? "GATE" : "COMP"))) return false;
    // el WING Gate pel camí de sempre no fa MIX ni GAIN: si en té, va pel processador propi
    if (gateSlot && (num (v, "mix", 100) < 99.95 || std::abs (num (v, "gain", 0)) > 0.01)) return false;
    return true;
}
inline DynSlot dynSlotOf (const JValue* v, bool gateSlot)
{
    DynSlot x;
    if (v == nullptr || isDefaultDyn (v, gateSlot)) return x;
    x.native = true;
    x.on = flag (v, "on");
    const DynModel* m = findDynModel (text (v, "mdl"));
    if (m != nullptr) x.name = m->name;
    x.emulated = m != nullptr && m->make != nullptr && m->make (FxRead { v }, x.cfg);
    return x;
}

// Models amb el processador propi: de la memòria a NativeCfg (la conversió és al fitxer de cada model, wingfx/)
inline bool nativeOf (const std::string& mdl, const JValue* v, NativeCfg& n)
{
    const FxModel* fm = findFxModel (mdl);
    return fm != nullptr && fm->native != nullptr && fm->native (FxRead { v }, n);
}

// Efectes: el model de la WING -> el motor que el fa sonar, amb els paràmetres equivalents
inline Fx fxOf (const JValue* v)
{
    Fx fx;
    if (v == nullptr) return fx;
    fx.mix = (float) num (v, "fxmix", 100) / 100.0f;
    const FxModel* fm = findFxModel (text (v, "mdl"));
    if (fm == nullptr) return fx;
    const FxRead r { v };
    if (fm->custom != nullptr) { fm->custom (*fm, r, fx); return fx; }                    // GEQ, C5-Combinator
    if (fm->native != nullptr) { if (fm->native (r, fx.nat)) fx.type = kNativeFx; return fx; }   // processador propi
    if (fm->engine < 0 || fm->engine >= kNativeFx) return fx;                             // no s'emula: passa el so
    // Un motor de la M32: cada paràmetre de la taula va al seu (FxP::m32)
    fxStart (fx, fm->engine);
    for (const auto& kv : fm->fixed) setReal (fx, kv.first, kv.second);
    for (const auto& p : fm->params)
    {
        if (p.m32 == nullptr || *p.m32 == 0) continue;
        const double val = fxConvert (p, r.value (p));
        if (std::strcmp (p.m32, "@out") == 0) { fx.outDb = (float) val; continue; }     // guany de sortida de l'efecte
        std::string names = p.m32;
        size_t a = 0;
        while (a <= names.size())
        {
            const size_t bar = names.find ('|', a);
            setReal (fx, names.substr (a, bar == std::string::npos ? std::string::npos : bar - a).c_str(), val);
            if (bar == std::string::npos) break;
            a = bar + 1;
        }
    }
    if (fx.type == m32::FX_HALL || fx.type == m32::FX_ROOM || fx.type == m32::FX_CHAM || fx.type == m32::FX_RPLT || fx.type == m32::FX_AMBI)
        setReal (fx, "Level", 0);
    return fx;
}

inline bool fxEmulated (const Fx& fx) { return fx.type >= 0; }

} // namespace detail

// ---- Models d'efecte que es poden triar des de l'emulador (amb els valors per defecte de la WING) -------
struct FxKey { const char* key; const char* label; double lo, hi, def; bool log; const char* unit; const char* opts = nullptr; bool isBool = false; const char* specials = nullptr; };

inline const std::vector<std::string>& fxModels()
{
    static const std::vector<std::string> m = []
    {
        std::vector<std::string> r { "NONE" };
        for (const auto& fm : fxLibrary()) r.push_back (fm.code);
        return r;
    }();
    return m;
}

inline std::vector<FxKey> fxKeys (const std::string& mdl)
{
    std::vector<FxKey> k;
    if (mdl == "GEQ")
    {
        static const char* bands[31] = { "20", "25", "31", "40", "50", "63", "80", "100", "125", "160", "200", "250", "315", "400", "500", "630",
                                         "800", "1k", "1k25", "1k6", "2k", "2k5", "3k15", "4k", "5k", "6k3", "8k", "10k", "12k5", "16k", "20k" };
        for (auto* b : bands) k.push_back ({ b, b, -15, 15, 0, false, "dB" });
        return k;
    }
    if (const FxModel* fm = findFxModel (mdl))
        for (const auto& p : fm->params) k.push_back ({ p.key, p.label, p.lo, p.hi, p.def, p.log, p.unit, p.opts, p.isBool });
    return k;
}

// Els paràmetres d'un model de dinàmica (llocs GATE i COMP), com fxKeys
inline std::vector<FxKey> dynKeys (const std::string& mdl)
{
    std::vector<FxKey> k;
    const DynModel* m = findDynModel (mdl);
    if (m == nullptr) m = findCircuit (mdl);                  // (els models de circuit de Console Lab)
    if (m != nullptr)
        for (const auto& p : m->params) k.push_back ({ p.key, p.label, p.lo, p.hi, p.def, p.log, p.unit, p.opts, p.isBool, p.specials });
    return k;
}

// ---- La taula: la memòria, la mescla que se'n treu i els canvis des de la interfície -----------------
class Model
{
public:
    bool load (const std::string& text)
    {
        Snapshot s;
        if (! s.load (text)) { error = s.error; return false; }
        snap = std::move (s);
        error.clear();
        rebuild();
        return true;
    }
    std::string save() const { return snap.save(); }
    bool loaded() const { return snap.root.isObject(); }

    // Lectura i escriptura de qualsevol valor (camí dins ae_data, p. ex. "ch/1/fdr")
    double getNum (const std::string& path, double def = 0.0) const { const auto* v = val (path); return v ? v->number (def) : def; }
    bool   getFlag (const std::string& path) const               { const auto* v = val (path); return v && v->boolean(); }
    std::string getText (const std::string& path) const          { const auto* v = val (path); return v ? v->str() : std::string(); }
    bool has (const std::string& path) const                  { return val (path) != nullptr; }

    void setNumber (const std::string& path, double v) { if (auto* j = val (path)) { j->setNumber (v); rebuild(); } }
    void setFlag (const std::string& path, bool b)     { if (auto* j = val (path)) { j->setBool (b); rebuild(); } }
    void setText (const std::string& path, const std::string& s) { if (auto* j = val (path)) { j->setString (s); rebuild(); } }
    // Com els set*, però si el valor no hi és el crea (p. ex. els paràmetres d'un efecte nou)
    void putNumber (const std::string& path, double v, bool update = true)  { if (auto* j = valMake (path)) { j->setNumber (v); if (update) rebuild(); } }
    void putText (const std::string& path, const std::string& s, bool update = true) { if (auto* j = valMake (path)) { j->setString (s); if (update) rebuild(); } }
    void putFlag (const std::string& path, bool b, bool update = true) { if (auto* j = valMake (path)) { j->setBool (b); if (update) rebuild(); } }

    // ---- Circuits de Console Lab als llocs de dinàmica (wingdyn/Circuits.h) ----
    // A la memòria, el lloc (p. ex. "ch/1/dyn") té el model de la WING del circuit (LA Leveler, 76 Limiter Amp) amb els
    // seus valors, i la marca "consolelab": { "ch": { "1": { "dyn": "LA2A-C" } } }, fora d'ae_data, diu que sona amb el
    // circuit. La WING i WING Edit no la fan servir (suposem que no els molesta; si WING Edit desa la memòria, la perd i
    // el lloc torna a sonar amb el model de la WING).
    static constexpr const char* kLabKey = "consolelab";
    // El circuit que sona en un lloc ("" = el model de la memòria). Només si el lloc encara té el model del circuit.
    std::string labModel (const std::string& base) const
    {
        const JValue* v = snap.root.at (std::string (kLabKey) + "/" + base);
        const DynModel* m = v != nullptr ? findCircuit (v->str()) : nullptr;
        return m != nullptr && getText (base + "/mdl") == m->wing ? std::string (m->code) : std::string();
    }
    // Posa un circuit en un lloc ("" = el treu: torna a sonar el model de la WING). Si el lloc no té el model de la WING
    // del circuit, el canvia (valors per defecte); si ja el té, en conserva els valors.
    void setLabModel (const std::string& base, const std::string& code, bool update = true)
    {
        const DynModel* m = findCircuit (code);
        if (m == nullptr) { if (removeLab (base) && update) rebuild(); return; }
        if (snap.ae (base) == nullptr) return;
        if (getText (base + "/mdl") != m->wing) setDynModel (base, m->wing);
        snap.root.make (std::string (kLabKey) + "/" + base)->setString (code);
        if (update) rebuild();
    }
    // Un número com a text, per als valors que la memòria desa com a text ("1.6", "200")
    static std::string numberText (double v)
    {
        char b[32];
        std::snprintf (b, sizeof (b), "%.3g", v);
        return b;
    }
    // Opció k de "A|B|C"
    static std::string optionAt (const char* opts, int k)
    {
        std::string o = opts, cur;
        int i = 0;
        for (size_t a = 0; a <= o.size(); ++i)
        {
            const size_t b = o.find ('|', a);
            cur = o.substr (a, b == std::string::npos ? std::string::npos : b - a);
            if (i == k || b == std::string::npos) return cur;
            a = b + 1;
        }
        return cur;
    }
    // Treu un valor (p. ex. els paràmetres de l'efecte anterior)
    void remove (const std::string& path)
    {
        const size_t sl = path.rfind ('/');
        JValue* parent = sl == std::string::npos ? snap.root.child ("ae_data") : snap.ae (path.substr (0, sl));
        if (parent == nullptr) return;
        const std::string key = sl == std::string::npos ? path : path.substr (sl + 1);
        for (size_t k = 0; k < parent->members.size(); ++k)
            if (parent->members[k].first == key) { parent->members.erase (parent->members.begin() + (long) k); break; }
    }

    const Mix& mix() const { return cur; }
    uint64_t version() const { return ver; }
    const Snapshot& snapshot() const { return snap; }
    std::string error;

    // Noms (per a la interfície)
    std::string inputName (int i) const { return getText (inputPath (i) + "/name"); }
    // La font d'una entrada en text: "A 14", "LCL 5 ST", "OFF"
    std::string sourceText (int i) const
    {
        const std::string g = getText (inputPath (i) + "/in/conn/grp");
        if (g.empty() || g == "OFF") return "OFF";
        const auto& in = cur.in[(size_t) i];
        if (in.stereo) return g + " " + std::to_string (in.srcIn + 1) + "-" + std::to_string (in.srcIn + 2);   // parella: "LCL 5-6"
        return g + " " + std::to_string ((int) getNum (inputPath (i) + "/in/conn/in", 1));
    }
    std::string fxModel (int f) const { return getText ("fx/" + std::to_string (f + 1) + "/mdl"); }
    // Solo d'una banda del Combinator (0 = cap, 1..5): com a la WING, no es desa a la memòria
    int fxSolo (int f) const { return f >= 0 && f < kFx ? fxSoloBand[(size_t) f] : 0; }
    void setFxSolo (int f, int band) { if (f >= 0 && f < kFx) { fxSoloBand[(size_t) f] = band; rebuild(); } }
    // Canvia el model d'un efecte: treu els paràmetres de l'anterior i hi posa els del nou (valors per defecte)
    void setFxModel (int f, const std::string& mdl)
    {
        const std::string base = "fx/" + std::to_string (f + 1);
        JValue* v = snap.ae (base);
        if (v == nullptr || ! v->isObject()) return;
        if (getText (base + "/mdl") == mdl) return;
        std::vector<std::pair<std::string, JValue>> keep;
        for (auto& kv : v->members) if (kv.first == "mdl" || kv.first == "fxmix") keep.push_back (kv);
        v->members = keep;
        putText (base + "/mdl", mdl, false);
        if (mdl == "GEQ") putText (base + "/type", "TRU", false);
        for (const auto& k : fxKeys (mdl))
        {
            const std::string path = base + "/" + k.key;
            if (k.isBool) putFlag (path, k.def > 0.5, false);
            else if (k.opts != nullptr) putText (path, optionAt (k.opts, (int) k.def), false);
            else putNumber (path, k.def, false);
        }
        rebuild();
    }

    // Canvia el model d'un lloc de dinàmica (base: "ch/1/gate", "bus/3/dyn"...): es queda ON (i MIX i GAIN, si el
    // model nou els té) i la resta de claus són les del model nou, amb els valors per defecte
    void setDynModel (const std::string& base, const std::string& mdl)
    {
        const bool hadLab = removeLab (base);                  // (un model de la WING treu el circuit de Console Lab)
        JValue* v = snap.ae (base);
        if (v == nullptr || ! v->isObject() || getText (base + "/mdl") == mdl) { if (hadLab) rebuild(); return; }
        const DynModel* dm = findDynModel (mdl);
        auto hasKey = [&] (const char* k) { if (dm) for (const auto& p : dm->params) if (std::strcmp (p.key, k) == 0) return true; return false; };
        std::vector<std::pair<std::string, JValue>> keep;
        for (auto& kv : v->members)
            if (kv.first == "on" || kv.first == "mdl" || ((kv.first == "mix" || kv.first == "gain") && hasKey (kv.first.c_str()))) keep.push_back (kv);
        v->members = keep;
        putText (base + "/mdl", mdl, false);
        if (dm != nullptr)
            for (const auto& p : dm->params)
            {
                const std::string path = base + "/" + p.key;
                if (has (path)) continue;
                if (p.isBool) putFlag (path, p.def > 0.5, false);
                else if (p.opts != nullptr) putText (path, optionAt (p.opts, (int) p.def), false);
                else if (p.specials != nullptr) putText (path, p.defSpecial >= 0 ? optionAt (p.specials, p.defSpecial) : numberText (p.def), false);
                else putNumber (path, p.def, false);
            }
        rebuild();
    }

    void rebuild()
    {
        using namespace detail;
        Mix m;
        if (! loaded()) { cur = m; ++ver; return; }
        // Mode dels envios de cada bus
        std::array<int, kBus> busTap {};
        for (int b = 0; b < kBus; ++b) busTap[(size_t) b] = tapOf (getText (busPath (b) + "/busmode"));

        for (int i = 0; i < kIn; ++i)
        {
            const JValue* c = snap.ae (inputPath (i));
            if (c == nullptr) continue;
            Input& in = m.in[(size_t) i];
            const JValue* conn = c->at ("in/conn");
            const std::string grp = text (conn, "grp");
            int srcN = std::max (1, (int) num (conn, "in", 1));
            in.srcGrp = srcGroupOf (grp);
            const JValue* io = in.srcGrp < 0 ? nullptr : snap.ae ("io/in/" + grp + "/" + std::to_string (srcN));
            in.stereo = io != nullptr && text (io, "mode") == "ST";
            if (in.srcGrp >= G_BUS) in.stereo = true;                      // busos, mains i matrius: L i R
            if (in.stereo && in.srcGrp < G_BUS && (srcN % 2) == 0)          // parella estèreo: la imparella és la L
            {
                const JValue* lo = snap.ae ("io/in/" + grp + "/" + std::to_string (srcN - 1));
                if (lo != nullptr && text (lo, "mode") == "ST") { srcN -= 1; io = lo; }
            }
            if (in.srcGrp >= G_BUS) srcN = 2 * ((srcN - 1) / 2) + 1;         // BUS 3 -> el bus 2 (3 = L, 4 = R)
            in.srcIn = srcN - 1;
            {
                const std::string pr = text (c, "proc");
                if (pr.size() == 4) for (int k = 0; k < 4; ++k) in.order[k] = pr[(size_t) k];
            }
            const JValue* set = c->at ("in/set");
            in.gainDb = (float) (num (io, "g", 0) + num (set, "trim", 0));
            in.inv = flag (set, "inv") != flag (io, "pol");
            in.bal = (float) num (set, "bal", 0);
            const JValue* flt = c->child ("flt");
            in.lc = flag (flt, "lc"); in.lcf = (float) num (flt, "lcf", 100);
            in.hc = flag (flt, "hc"); in.hcf = (float) num (flt, "hcf", 10000);
            in.peq = eqOf (c->child ("peq"), 3, false);
            in.eq = eqOf (c->child ("eq"), 4, true);
            in.gateX = slotAt (inputPath (i) + "/gate", c->child ("gate"), true);
            in.dynX = slotAt (inputPath (i) + "/dyn", c->child ("dyn"), false);
            if (! in.gateX.native) in.gate = gateOf (c->child ("gate")); else in.gate.on = in.gateX.on;   // (on: per als indicadors)
            if (! in.dynX.native) in.dyn = dynOf (c->child ("dyn")); else in.dyn.on = in.dynX.on;
            in.pre = insertOf (c->child ("preins"));
            in.post = insertOf (c->child ("postins"));
            in.mute = flag (c, "mute");
            in.fdr = (float) num (c, "fdr", -144);
            in.pan = (float) num (c, "pan", 0);
            for (int k = 0; k < kMain; ++k)
            {
                const JValue* a = c->at ("main/" + std::to_string (k + 1));
                in.main[(size_t) k] = Assign { flag (a, "on"), (float) num (a, "lvl", 0), flag (a, "pre") };
            }
            for (int b = 0; b < kBus; ++b)
            {
                const JValue* s = c->at ("send/" + std::to_string (b + 1));
                Send& sd = in.send[(size_t) b];
                sd.on = flag (s, "on");
                sd.lvl = (float) num (s, "lvl", -144);
                sd.tap = flag (s, "ind") ? tapOf (text (s, "mode")) : busTap[(size_t) b];
                sd.pan = (float) num (s, "pan", 0);
                sd.plink = flag (s, "plink");
            }
            parseTags (text (c, "tags"), in.dca, in.mgrp);
        }

        auto strip = [&] (Strip& st, const std::string& path, bool isBus, bool isMain)
        {
            const JValue* v = snap.ae (path);
            if (v == nullptr) return;
            st.mono = flag (v, "busmono");
            st.trim = (float) num (v->at ("in/set"), "trim", 0);
            st.eq = eqOf (v->child ("eq"), 6, true);
            st.dynX = slotAt (path + "/dyn", v->child ("dyn"), false);
            if (! st.dynX.native) st.dyn = dynOf (v->child ("dyn")); else st.dyn.on = st.dynX.on;
            st.pre = insertOf (v->child ("preins"));
            st.post = insertOf (v->child ("postins"));
            st.mute = flag (v, "mute");
            st.fdr = (float) num (v, "fdr", -144);
            st.pan = (float) num (v, "pan", 0);
            if (isBus)
            {
                st.busTap = tapOf (text (v, "busmode"));
                for (int k = 0; k < kMain; ++k)
                {
                    const JValue* a = v->at ("main/" + std::to_string (k + 1));
                    st.main[(size_t) k] = Assign { flag (a, "on"), (float) num (a, "lvl", 0), flag (a, "pre") };
                }
            }
            if (isBus || isMain)
                for (int k = 0; k < kMtx; ++k)
                {
                    const JValue* a = v->at ("send/MX" + std::to_string (k + 1));
                    st.mtx[(size_t) k] = Assign { flag (a, "on"), (float) num (a, "lvl", -144), flag (a, "pre") };
                }
            parseTags (text (v, "tags"), st.dca, st.mgrp);
        };
        for (int b = 0; b < kBus; ++b)  strip (m.bus[(size_t) b], busPath (b), true, false);
        for (int k = 0; k < kMain; ++k) strip (m.main[(size_t) k], mainPath (k), false, true);
        for (int k = 0; k < kMtx; ++k)  strip (m.mtx[(size_t) k], mtxPath (k), false, false);
        for (int d = 0; d < kDca; ++d)
        {
            const JValue* v = snap.ae ("dca/" + std::to_string (d + 1));
            m.dca[(size_t) d] = Dca { flag (v, "mute"), (float) num (v, "fdr", -144) };
        }
        for (int g = 0; g < kMgrp; ++g) m.mgrpMute[(size_t) g] = getFlag ("mgrp/" + std::to_string (g + 1) + "/mute");
        for (int f = 0; f < kFx; ++f)
        {
            m.fx[(size_t) f] = fxOf (snap.ae ("fx/" + std::to_string (f + 1)));
            m.fx[(size_t) f].cmb.solo = fxSoloBand[(size_t) f];      // el solo de banda no es desa a la memòria
        }
        for (int g = 0; g < kNumOutGroups; ++g)
            for (int k = 0; k < outGroupSize (g) && k < kMaxOutPerGroup; ++k)
            {
                const JValue* o = snap.ae (std::string ("io/out/") + outGroupName (g) + "/" + std::to_string (k + 1));
                OutRoute r;
                if (o != nullptr) { r.grp = (int8_t) srcGroupOf (text (o, "grp")); r.n = (int16_t) std::max (1.0, num (o, "in", 1)); }
                m.out[(size_t) g][(size_t) k] = r;
            }
        cur = m;
        ++ver;
    }

private:
    // Un lloc de dinàmica: el circuit de Console Lab, si n'hi ha, o el model de la memòria
    DynSlot slotAt (const std::string& base, const JValue* v, bool gateSlot) const
    {
        const DynModel* m = findCircuit (labModel (base));
        if (m == nullptr) return detail::dynSlotOf (v, gateSlot);
        DynSlot x;
        x.native = true;
        x.on = v != nullptr && v->child ("on") != nullptr && v->child ("on")->boolean();
        x.name = m->name;
        x.emulated = m->make (FxRead { v }, x.cfg);                  // (els valors del model de la WING del lloc)
        return x;
    }
    const JValue* val (const std::string& path) const { return snap.ae (path); }
    JValue* val (const std::string& path) { return snap.ae (path); }
    JValue* valMake (const std::string& path) { return aeMake (path); }
    // Treu la marca de circuit d'un lloc (torna true si n'hi havia), i els objectes que quedin buits
    bool removeLab (const std::string& base)
    {
        std::vector<std::string> keys { kLabKey };
        for (size_t a = 0; a <= base.size();)
        {
            const size_t b = base.find ('/', a);
            keys.push_back (base.substr (a, b == std::string::npos ? std::string::npos : b - a));
            if (b == std::string::npos) break;
            a = b + 1;
        }
        std::vector<JValue*> chain { &snap.root };
        for (size_t k = 0; k + 1 < keys.size(); ++k)
        {
            JValue* c = chain.back()->child (keys[k]);
            if (c == nullptr || ! c->isObject()) return false;
            chain.push_back (c);
        }
        bool found = false;
        for (size_t k = keys.size(); k-- > 0;)
        {
            auto& mem = chain[k]->members;
            for (size_t i = 0; i < mem.size(); ++i)
                if (mem[i].first == keys[k] && (k + 1 == keys.size() || mem[i].second.members.empty()))
                { mem.erase (mem.begin() + (long) i); found = found || k + 1 == keys.size(); break; }
            if (! found || ! chain[k]->members.empty()) break;
        }
        return found;
    }

    JValue* aeMake (const std::string& path)
    {
        JValue* ae = snap.root.child ("ae_data");
        return ae != nullptr ? ae->make (path) : nullptr;
    }
    Snapshot snap;
    std::array<int, kFx> fxSoloBand {};
    Mix cur;
    uint64_t ver = 0;
};

// Passa la mescla al fil d'àudio sense aturar-lo: l'àudio en treu una còpia quan hi ha versió nova
struct MixPublisher
{
    void publish (const Mix& m)
    {
        std::lock_guard<std::mutex> lk (mu);
        shared = m;
        version.fetch_add (1, std::memory_order_release);
    }
    bool fetch (Mix& dst, uint64_t& seen)                     // fil d'àudio
    {
        const uint64_t v = version.load (std::memory_order_acquire);
        if (v == seen) return false;
        std::unique_lock<std::mutex> lk (mu, std::try_to_lock);
        if (! lk.owns_lock()) return false;
        dst = shared;
        seen = version.load (std::memory_order_relaxed);
        return true;
    }
    std::mutex mu;
    Mix shared;
    std::atomic<uint64_t> version { 0 };
};

} // namespace wing
