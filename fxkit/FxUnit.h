// fxkit/FxUnit.h - Un efecte de Console Lab com si fos un plugin (sense ser-ho): la descripció (què és i quins
// paràmetres té), l'estat (JSON), el so i els mesuradors. Sense JUCE. La part visual és a fxkit/ui/.
//
// És compartit entre M32Emu (Console Lab) i el Console Lab Mixer: el mateix codi fa sonar i dibuixa cada efecte als dos
// llocs. Vegeu fxkit/README.md (com es connecta a un mesclador) i fxkit/PER_A_M32EMU.md.
//
// Com un plugin:
//   descripció      fxkit::catalog() / fxkit::find (codi): codi, nom, família, paràmetres (Param)
//   estat           JSON, com a la memòria de la WING: { "mdl": "HALL", "fxmix": 100, ...les claus del model }
//                   fxkit::defaultState (codi): l'estat d'un efecte nou, amb els valors per defecte
//   preparar        Unit (freqüència de mostreig): tota la memòria es reserva aquí
//   so              Unit::process (L, R, n) al fil d'àudio, en el lloc (insert); R = nullptr: mono
//   paràmetres      Unit::setState (json) o Unit::setConfig (wing::Fx), al fil de missatges; el fil d'àudio ho
//                   copia a l'inici del bloc sense esperar mai
//   latència        Unit::latency() (ara, 0 a tots)
//   mesuradors      Unit::meters: entrada, sortida (100 % processat), reducció de guany i les 5 bandes del Combinator
//
// Els models, el seu so i les seves claus són a core/ (wingfx/, fxdsp/, WingEngine.h: NativeChain, WingCombinator.h);
// aquí només hi ha l'embolcall que els fa servir igual des de qualsevol mesclador.
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <memory>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>
#include "../core/WingModel.h"                      // wing::detail::fxOf, findFxModel, fxLibrary, JValue
#include "../core/WingEngine.h"                     // wing::Engine::NativeChain (l'única cosa que en fa servir; vegeu
                                                    // PER_A_M32EMU.md: allà ha d'anar a un fitxer propi, NativeChain.h)
#include "../core/FxDsp.h"                          // m32::FxProcessor (els motors de la M32)
#include "../core/WingCombinator.h"
#include "circuits/Psa1Circuit.h"                   // la SansAmp PSA-1 (PSA1-C i el RACKAMP), del seu esquema
#include "dyn/DynKit.h"                             // el Transient Designer (circuit), com a insert

namespace fxkit {

// ============================================================================================================
// Descripció
// ============================================================================================================
struct Param
{
    enum Type { Number, Bool, Choice, Hybrid };
    std::string key, label, unit;                   // clau a l'estat, nom (el del manual) i unitats
    double lo = 0.0, hi = 1.0, def = 0.0;
    bool log = false;
    Type type = Number;
    std::vector<std::string> opts;                  // Choice: les opcions (el valor és el text, "ST" / "M")
    std::vector<std::string> specials;              // Hybrid: un número o una d'aquestes opcions, desat com a text
    int defSpecial = -1;                            // Hybrid: per defecte, aquesta opció (si no, el número def)
};

struct Info
{
    std::string code, name, family;                 // "HALL", "Hall Reverb", "REVERB"
    std::vector<Param> params;                      // (sense el MIX, "fxmix", que tenen tots)
    bool emulated = false;                          // false: el so passa sense tocar (però l'estat es conserva)
    const wing::FxModel* model = nullptr;           // (un circuit de fxkit: el model de la WING del mateix aparell)
    int circuit = 0;                                // un circuit de fxkit (kCircuitPsa1...); 0: un model de la WING
};

namespace detail
{
    inline std::vector<std::string> split (const char* s)
    {
        std::vector<std::string> v;
        if (s == nullptr) return v;
        std::string all = s;
        for (size_t a = 0; a <= all.size();)
        {
            const size_t b = all.find ('|', a);
            v.push_back (all.substr (a, b == std::string::npos ? std::string::npos : b - a));
            if (b == std::string::npos) break;
            a = b + 1;
        }
        return v;
    }
    inline Param paramOf (const wing::FxP& p)
    {
        Param q;
        q.key = p.key; q.label = p.label; q.unit = p.unit != nullptr ? p.unit : "";
        q.lo = p.lo; q.hi = p.hi; q.def = p.def; q.log = p.log;
        if (p.isBool) q.type = Param::Bool;
        else if (p.opts != nullptr) { q.type = Param::Choice; q.opts = split (p.opts); }
        else if (p.specials != nullptr) { q.type = Param::Hybrid; q.specials = split (p.specials); q.defSpecial = p.defSpecial; }
        return q;
    }
    inline Info infoOf (const wing::FxModel& m)
    {
        Info i;
        i.code = m.code; i.name = m.name; i.family = m.family; i.model = &m;
        i.emulated = m.engine >= 0 || m.native != nullptr || m.custom != nullptr;
        if (i.code == "GEQ")                        // les 31 bandes no són a params (la WING no les mostra a la pàgina)
        {
            for (const auto& p : m.extra) if (p.direct && p.key != std::string ("type")) i.params.push_back (paramOf (p));
        }
        else for (const auto& p : m.params) i.params.push_back (paramOf (p));
        return i;
    }
}

// ---- Circuits de fxkit: efectes a part, fets a partir de l'esquema de l'aparell ---------------------------------------
// Tenen les claus del model de la WING del mateix aparell (perquè una memòria de la WING el pugui desar com aquell
// model). A la llista van just després d'aquell model (la PSA-1) o al final de la seva família (els de dinàmica).
inline constexpr int kCircuitPsa1 = 1;                    // PSA1-C: la SansAmp PSA-1 de l'esquema (circuits/Psa1Circuit.h); claus del RACKAMP
inline constexpr int kCircuitRackAmp = 2;                 // (el RACKAMP: la mateixa PSA-1 amb els valors ajustats al plugin)
inline constexpr int kCircuitDyn = 3;                     // LA2A-C, 1176-C: els circuits dels llocs de dinàmica (NativeChain), com a insert
inline constexpr int kCircuitSplTd = 4;                   // SPLTD-C: el Transient Designer (circuit) (dyn/), com a insert
inline constexpr const char* kPsa1Code = "PSA1-C";

// Tots els efectes, en l'ordre de la pàgina d'efectes de la WING (per famílies), i els circuits de fxkit
inline const std::vector<Info>& catalog()
{
    static const std::vector<Info> c = []
    {
        std::vector<Info> v;
        for (const auto& m : wing::fxLibrary())
        {
            v.push_back (detail::infoOf (m));
            if (v.back().code == "RACKAMP")
            {
                Info i = v.back();                          // la PSA-1 (circuit): els controls de la PSA-1, sense CABINET
                i.code = kPsa1Code; i.name = "PSA-1 (circuit)"; i.circuit = kCircuitPsa1; i.emulated = true;
                i.params.erase (std::remove_if (i.params.begin(), i.params.end(), [] (const Param& p) { return p.key == "cab"; }), i.params.end());
                v.push_back (i);
            }
        }
        // Els circuits dels llocs de dinàmica (LA-2A, 1176, Transient Designer), també com a efectes: al final de la
        // família DYN. Les claus del lloc de dinàmica, sense "mix" (el MIX és el de l'efecte, "fxmix"). La pantalla és
        // la de dinàmica (amb el Precision Limiter de la WING com a model: la família i la barra de reducció).
        const wing::FxModel* look = wing::findFxModel ("LIMITER");
        int at = 0;
        for (int k = 0; k < (int) v.size(); ++k) if (v[(size_t) k].family == "DYN") at = k + 1;
        auto add = [&] (const wing::DynModel& dm, int kind)
        {
            Info i;
            i.code = dm.code; i.name = dm.name; i.family = "DYN"; i.model = look; i.circuit = kind; i.emulated = true;
            for (const auto& p : dm.params) if (std::string (p.key) != "mix") i.params.push_back (detail::paramOf (p));
            v.insert (v.begin() + at++, i);
        };
        for (const auto& dm : wing::circuitLibrary()) add (dm, kCircuitDyn);
        for (const auto& dm : dyn::circuits()) add (dm, kCircuitSplTd);
        return v;
    }();
    return c;
}

// Un efecte pel codi (també els àlies de les memòries: "ST-DL" = "STDL"); nullptr si no hi és
inline const Info* find (const std::string& code)
{
    for (const auto& i : catalog()) if (i.circuit != 0 && i.code == code) return &i;
    const wing::FxModel* m = wing::findFxModel (code);
    if (m == nullptr) return nullptr;
    for (const auto& i : catalog()) if (i.model == m && i.circuit == 0) return &i;
    return nullptr;
}

// El nom de la família, per mostrar-lo (UTF-8)
inline std::string familyName (const std::string& f)
{
    if (f == "REVERB") return "REVERB";
    if (f == "DELAY") return "DELAY";
    if (f == "MOD") return "MODULACIÓ";
    if (f == "PITCH") return "PITCH";
    if (f == "EXCITER") return "EXCITADORS";
    if (f == "SUB") return "SUBHARMÒNICS";
    if (f == "AMP") return "AMPLIFICADORS";
    if (f == "EQ") return "EQ";
    if (f == "DYN") return "DINÀMICA";
    if (f == "STRIP") return "CHANNEL STRIPS";
    return "ALTRES";
}

// L'estat d'un efecte nou: { "mdl", "fxmix": 100, i cada paràmetre amb el valor per defecte } (objecte buit si el
// codi no existeix). Les opcions es desen amb el text ("ST"), els Hybrid com a text ("AUTO", "1.6").
inline void fillDefaults (wing::JValue& v, const Info& i)
{
    for (const auto& p : i.params)
    {
        if (v.child (p.key) != nullptr) continue;
        wing::JValue* j = v.make (p.key);
        switch (p.type)
        {
            case Param::Bool:   j->setBool (p.def > 0.5); break;
            case Param::Choice: j->setString (p.opts.empty() ? std::string() : p.opts[(size_t) std::clamp ((int) p.def, 0, (int) p.opts.size() - 1)]); break;
            case Param::Hybrid: j->setString (p.defSpecial >= 0 && p.defSpecial < (int) p.specials.size() ? p.specials[(size_t) p.defSpecial]
                                                                                                           : wing::Model::numberText (p.def)); break;
            default:            j->setNumber (p.def); break;
        }
    }
}
inline wing::JValue defaultState (const std::string& code)
{
    wing::JValue v; v.type = wing::JValue::Object;
    const Info* i = find (code);
    if (i == nullptr) return v;
    v.make ("mdl")->setString (i->code);
    v.make ("fxmix")->setNumber (100);
    fillDefaults (v, *i);
    return v;
}

// ---- La configuració d'un circuit de fxkit ----------------------------------------------------------------------------
// wing::Fx (del nucli) no en sap res: configOf hi posa el processador propi del model de la WING del mateix aparell
// (per a la pantalla) i, a la taula real (que el processador propi no fa servir), la marca del circuit:
//   real[kCircuitTagAt] = kCircuitTag, real[kCircuitTagAt + 1] = el circuit (kCircuitPsa1), real[0..7] = els controls.
inline constexpr int kCircuitTagAt = 60;
inline constexpr float kCircuitTag = 7771.0f;
inline int circuitOf (const wing::Fx& f)
{
    return f.type == wing::kNativeFx && f.real[(size_t) kCircuitTagAt] == kCircuitTag ? (int) f.real[(size_t) kCircuitTagAt + 1] : 0;
}
inline circuit::Psa1Circuit::Knobs psa1Knobs (const wing::Fx& f)
{
    circuit::Psa1Circuit::Knobs k;
    const auto& r = f.real;
    k.pre = r[0]; k.drive = r[1]; k.buzz = r[2]; k.punch = r[3]; k.crunch = r[4]; k.high = r[5]; k.low = r[6]; k.level = r[7]; k.cab = r[8] > 0.5f;
    return k;
}
inline dyn::Cfg splTdCfg (const wing::Fx& f)
{
    dyn::Cfg c;
    c.kind = dyn::kSplTd; c.att = f.real[0]; c.sust = f.real[1]; c.outDb = f.real[2]; c.mix = 1.0f;   // (el MIX: el de l'efecte)
    return c;
}
// Amb què sona (per explicar-ho a la finestra; UTF-8)
inline std::string soundNote (const std::string& code, const wing::Fx& fx)
{
    if (code.empty() || code == "NONE") return "Sense efecte.";
    if (find (code) == nullptr) return "Model desconegut: el so passa sense tocar i els seus paràmetres es conserven.";
    if (fx.type < 0) return "No s'emula: el so passa sense tocar. Els controls es conserven.";
    if (circuitOf (fx) == kCircuitPsa1)
        return "So: el circuit de la SansAmp PSA-1 (Tech 21), de l'esquema: cada etapa amb els seus components, els díodes i els rails. Els valors de les zones tapades de l'esquema són l'esbós del traçador.";
    if (circuitOf (fx) == kCircuitRackAmp)
        return "So: el circuit de la SansAmp PSA-1 (Tech 21), ajustat amb l'AP SansAmp Rack (el plugin de Tech 21). S'hi assembla molt.";
    if (circuitOf (fx) == kCircuitSplTd)
        return "So: el circuit de l'SPL Transient Designer, de l'esquema (el mateix que al lloc de dinàmica).";
    if (fx.type == wing::kNativeFx && (fx.nat.la2a.on || fx.nat.fet.on))
        return std::string ("So: el circuit del ") + (fx.nat.la2a.on ? "LA-2A" : "1176") + ", de l'esquema (el mateix que al lloc de dinàmica).";
    if (fx.type == wing::kNativeFx) return "So: processador propi (filtres, gate, EQ, bandes dinàmiques, compressor, limitador). S'hi assembla, no és idèntic.";
    if (fx.type == wing::kCombinatorFx) return "So: compressor de 5 bandes propi (crossovers Linkwitz-Riley, un compressor per banda, SBC). S'hi assembla, no és idèntic.";
    if (fx.type < m32::FX_NUM_TYPES) return "So: " + m32::fxTypes()[(size_t) fx.type].name + " de l'emulació, amb els paràmetres convertits. S'hi assembla, no és idèntic.";
    return {};
}

// La configuració del motor per a un estat (la que dibuixa la pantalla i la que sona)
inline wing::Fx configOf (const wing::JValue& state)
{
    const wing::JValue* m = state.child ("mdl");
    const Info* inf = m != nullptr ? find (m->str()) : nullptr;
    const wing::FxRead r { &state };
    if (inf != nullptr && inf->circuit == 0 && inf->code == "RACKAMP")
    {
        // el RACKAMP: la PSA-1 amb els valors ajustats a l'AP SansAmp Rack (el processador propi, només per a la pantalla)
        wing::Fx fx = wing::detail::fxOf (&state);
        fx.type = wing::kNativeFx;
        const char* keys[] = { "pre", "drive", "buzz", "punch", "crunch", "heq", "leq", "out" };
        for (int i = 0; i < 8; ++i) fx.real[(size_t) i] = (float) r.num (keys[i], 5);
        fx.real[8] = r.flag ("cab", true) ? 1.0f : 0.0f;
        fx.real[(size_t) kCircuitTagAt] = kCircuitTag;
        fx.real[(size_t) kCircuitTagAt + 1] = (float) kCircuitRackAmp;
        return fx;
    }
    if (inf == nullptr || inf->circuit == 0) return wing::detail::fxOf (&state);
    if (inf->circuit == kCircuitDyn)
    {
        // LA-2A (circuit), 1176 (circuit): el NativeChain, amb la conversió del lloc de dinàmica
        wing::Fx fx;
        fx.mix = (float) r.num ("fxmix", 100) / 100.0f;
        if (const wing::DynModel* dm = wing::findCircuit (inf->code); dm != nullptr && dm->make != nullptr && dm->make (r, fx.nat)) fx.type = wing::kNativeFx;
        return fx;
    }
    if (inf->circuit == kCircuitSplTd)
    {
        wing::Fx fx;
        fx.type = wing::kNativeFx;
        fx.mix = (float) r.num ("fxmix", 100) / 100.0f;
        fx.real[0] = (float) r.num ("att", 0); fx.real[1] = (float) r.num ("sust", 0); fx.real[2] = (float) (r.num ("g", 0) + r.num ("gain", 0));
        fx.real[(size_t) kCircuitTagAt] = kCircuitTag;
        fx.real[(size_t) kCircuitTagAt + 1] = (float) kCircuitSplTd;
        return fx;
    }
    // un circuit: el processador propi del model de la WING (per a la pantalla) i la marca
    wing::JValue as = state;
    as.make ("mdl")->setString (inf->model != nullptr ? inf->model->code : "");
    wing::Fx fx = wing::detail::fxOf (&as);
    fx.type = wing::kNativeFx;
    if (inf->circuit == kCircuitPsa1)
    {
        const char* keys[] = { "pre", "drive", "buzz", "punch", "crunch", "heq", "leq", "out" };
        for (int i = 0; i < 8; ++i) fx.real[(size_t) i] = (float) r.num (keys[i], 5);
        fx.real[8] = 1.0f;                                           // (la PSA-1 no té CABINET: sempre la caixa)
    }
    fx.real[(size_t) kCircuitTagAt] = kCircuitTag;
    fx.real[(size_t) kCircuitTagAt + 1] = (float) inf->circuit;
    return fx;
}

// ============================================================================================================
// Mesuradors (el fil d'àudio hi posa el pic; la interfície el llegeix i el posa a zero: take)
// ============================================================================================================
struct Meters
{
    std::atomic<float> inL { 0 }, inR { 0 }, outL { 0 }, outR { 0 };    // entrada i sortida (100 % processat), lineal
    std::atomic<float> gr { 0 };                                         // reducció de guany (dB, positiva)
    std::array<std::atomic<float>, 5> bandLvl {}, bandGr {};             // Combinator: nivell i reducció de cada banda

    static void raise (std::atomic<float>& a, float v)
    {
        float cur = a.load (std::memory_order_relaxed);
        while (v > cur && ! a.compare_exchange_weak (cur, v, std::memory_order_relaxed)) {}
    }
    static float take (std::atomic<float>& a) { return a.exchange (0.0f, std::memory_order_relaxed); }
};

// ============================================================================================================
// La unitat: un efecte que sona
// ============================================================================================================
class Unit
{
public:
    static constexpr int kBlock = 256;              // el processa a trossos d'aquesta mida (qualsevol n va bé)
    static_assert (std::is_trivially_copyable<wing::Fx>::value, "wing::Fx s'ha de poder copiar al fil d'àudio");

    explicit Unit (double sampleRate) : fs (sampleRate > 0 ? sampleRate : 48000.0)
    {
        proc = std::make_unique<m32::FxProcessor>();
        proc->prepare (fs, kBlock);
        cmb.prepare (fs);
    }
    double rate() const { return fs; }
    // El retard (mostres): 0, menys un circuit amb canvi de freqüència (la PSA-1: 31 a 48 kHz). Es pot llegir de
    // qualsevol fil; canvia amb setConfig / applyNow
    int latency() const { return lat.load (std::memory_order_relaxed); }

    // ---- Fil de missatges ---------------------------------------------------------------------------------
    void setState (const wing::JValue& state) { setConfig (configOf (state)); }
    void setConfig (const wing::Fx& f)
    {
        while (busy.exchange (true, std::memory_order_acquire)) std::this_thread::yield();
        shared = f;
        lat.store (latencyOf (f), std::memory_order_relaxed);
        dirty.store (true, std::memory_order_relaxed);
        busy.store (false, std::memory_order_release);
    }
    // SOLO d'una banda del Combinator (0 = cap; 1..5): és per escoltar, no és de l'estat (com a la WING)
    void setSolo (int band) { solo.store (std::clamp (band, 0, 5), std::memory_order_relaxed); }
    int getSolo() const { return solo.load (std::memory_order_relaxed); }

    // ---- Fil d'àudio --------------------------------------------------------------------------------------
    // Per a un amfitrió que ja porta la configuració al fil d'àudio (el WingEngine de M32Emu, amb el MixState): l'aplica
    // ara mateix. No s'ha de barrejar amb setState / setConfig a la mateixa unitat. El SOLO és el de la unitat (setSolo):
    // el de la configuració no hi compta.
    void applyNow (const wing::Fx& f) { cfg = f; lat.store (latencyOf (f), std::memory_order_relaxed); configure(); }

    // En el lloc: a = L, b = R (nullptr: mono; l'efecte rep el mateix als dos costats i en torna la mitjana).
    // fxmix barreja el sec i el processat.
    void process (float* a, float* b, int n)
    {
        pull();
        for (int off = 0; off < n; off += kBlock) run (a + off, b != nullptr ? b + off : nullptr, std::min (kBlock, n - off));
    }

    Meters meters;

private:
    void pull()
    {
        if (dirty.load (std::memory_order_relaxed) && ! busy.exchange (true, std::memory_order_acquire))
        {
            if (dirty.exchange (false, std::memory_order_relaxed)) { cfg = shared; configure(); }
            busy.store (false, std::memory_order_release);
        }
        if (cfg.type == wing::kCombinatorFx && cfg.cmb.solo != solo.load (std::memory_order_relaxed))
        {
            cfg.cmb.solo = solo.load (std::memory_order_relaxed);
            cmb.configure (cfg.cmb);
        }
    }
    // El retard d'una configuració: el canvi de freqüència de la PSA-1, o el 1176 (circuit) del NativeChain
    int latencyOf (const wing::Fx& f) const
    {
        const int c = circuitOf (f);
        if (c == kCircuitPsa1 || c == kCircuitRackAmp) return circuit::Psa1Circuit::latencyFor (fs);
        if (c == 0 && f.type == wing::kNativeFx && f.nat.fet.on) return wing::Fet1176Circuit::kLatency;
        return 0;
    }
    void configure()
    {
        const int circ = circuitOf (cfg);
        const int was = circuitNow;
        const int newLat = latencyOf (cfg);
        if (newLat != latNow) { latNow = newLat; dryPos = 0; dryL.fill (0.0f); dryR.fill (0.0f); }
        circuitNow = circ;
        if (circ == kCircuitPsa1 || circ == kCircuitRackAmp)
        {
            const auto k = psa1Knobs (cfg);
            const auto& vals = circ == kCircuitRackAmp ? circuit::psa1::rackAmp() : circuit::psa1::schematic();
            if (was != circ) { psa.configure (k, fs, vals); psa.reset(); }
            else if (! (k == psa.current())) psa.configure (k, fs, vals);
            return;
        }
        if (circ == kCircuitSplTd)
        {
            const auto c = splTdCfg (cfg);
            if (was != circ) { td.configure (c, fs); td.reset(); }
            else if (! (c == td.current())) td.configure (c, fs);
            return;
        }
        if (cfg.type == wing::kNativeFx) nat.configure (cfg.nat, fs);
        else if (cfg.type == wing::kCombinatorFx) { cfg.cmb.solo = solo.load (std::memory_order_relaxed); cmb.configure (cfg.cmb); }
    }
    static float dbGain (float db) { return db <= -143.5f ? 0.0f : std::pow (10.0f, db / 20.0f); }
    static float peakOf (const float* x, int n) { float p = 0.0f; for (int i = 0; i < n; ++i) p = std::max (p, std::abs (x[i])); return p; }

    void run (float* a, float* b, int n)
    {
        if (cfg.type < 0 || n <= 0) return;                             // sense efecte (o no s'emula): passa
        float* L = tmpL.data();
        float* R = tmpR.data();
        std::copy (a, a + n, L);
        std::copy (b != nullptr ? b : a, (b != nullptr ? b : a) + n, R);
        Meters::raise (meters.inL, peakOf (L, n));
        Meters::raise (meters.inR, peakOf (R, n));
        float gr = 0.0f;
        if (circuitNow == kCircuitPsa1 || circuitNow == kCircuitRackAmp)
        {
            psa.process (L, b != nullptr ? R : nullptr, n);
            if (b == nullptr) std::copy (L, L + n, R);
        }
        else if (circuitNow == kCircuitSplTd)
        {
            td.process (L, b != nullptr ? R : nullptr, n);
            if (b == nullptr) std::copy (L, L + n, R);
            gr = td.grDb;
        }
        else if (cfg.type == wing::kNativeFx) { nat.process (L, R, n); gr = nat.grDb; }
        else if (cfg.type == wing::kCombinatorFx)
        {
            cmb.process (L, R, n);
            gr = cmb.grDb;
            for (size_t k = 0; k < 5; ++k) { Meters::raise (meters.bandLvl[k], cmb.bandLevel[k]); Meters::raise (meters.bandGr[k], cmb.bandGr[k]); }
        }
        else
        {
            proc->processReal (cfg.type, cfg.real.data(), L, R, n);
            gr = proc->gainReductionDb();
            if (cfg.outDb != 0.0f) { const float og = dbGain (cfg.outDb); for (int i = 0; i < n; ++i) { L[i] *= og; R[i] *= og; } }
        }
        delayDry (a, b, n, latNow);                                     // (el sec, amb el mateix retard que el processat)
        Meters::raise (meters.gr, std::abs (gr));
        Meters::raise (meters.outL, peakOf (L, n));
        Meters::raise (meters.outR, peakOf (R, n));
        // sec / processat (fxmix)
        const float mx = cfg.mix;
        for (int i = 0; i < n; ++i)
        {
            const float wl = b != nullptr ? L[i] : 0.5f * (L[i] + R[i]);
            a[i] += (wl - a[i]) * mx;
            if (b != nullptr) b[i] += (R[i] - b[i]) * mx;
        }
    }

    // Retarda el sec (a, b) d mostres, en el lloc (per al MIX d'un circuit amb retard)
    void delayDry (float* a, float* b, int n, int d)
    {
        if (d <= 0) return;
        const int sz = (int) dryL.size();
        for (int i = 0; i < n; ++i)
        {
            const int rd = (dryPos - d + sz) % sz;
            dryL[(size_t) dryPos] = a[i]; a[i] = dryL[(size_t) rd];
            if (b != nullptr) { dryR[(size_t) dryPos] = b[i]; b[i] = dryR[(size_t) rd]; }
            dryPos = (dryPos + 1) % sz;
        }
    }

    double fs;
    std::unique_ptr<m32::FxProcessor> proc;
    wing::Engine::NativeChain nat;
    wing::Combinator5 cmb;
    wing::Fx cfg, shared;
    std::atomic<bool> busy { false }, dirty { false };
    std::atomic<int> solo { 0 };
    std::array<float, kBlock> tmpL {}, tmpR {};
    circuit::Psa1Circuit psa;                                           // PSA1-C i el RACKAMP (circuitOf)
    dyn::Unit td;                                                       // SPLTD-C (com a insert)
    int circuitNow = 0, latNow = 0;
    std::array<float, 128> dryL {}, dryR {};
    int dryPos = 0;
    std::atomic<int> lat { 0 };
};

} // namespace fxkit
