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
    const wing::FxModel* model = nullptr;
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

// Tots els efectes, en l'ordre de la pàgina d'efectes de la WING (per famílies)
inline const std::vector<Info>& catalog()
{
    static const std::vector<Info> c = []
    {
        std::vector<Info> v;
        for (const auto& m : wing::fxLibrary()) v.push_back (detail::infoOf (m));
        return v;
    }();
    return c;
}

// Un efecte pel codi (també els àlies de les memòries: "ST-DL" = "STDL"); nullptr si no hi és
inline const Info* find (const std::string& code)
{
    const wing::FxModel* m = wing::findFxModel (code);
    if (m == nullptr) return nullptr;
    for (const auto& i : catalog()) if (i.model == m) return &i;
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

// Amb què sona (per explicar-ho a la finestra; UTF-8)
inline std::string soundNote (const std::string& code, const wing::Fx& fx)
{
    if (code.empty() || code == "NONE") return "Sense efecte.";
    if (find (code) == nullptr) return "Model desconegut: el so passa sense tocar i els seus paràmetres es conserven.";
    if (fx.type < 0) return "No s'emula: el so passa sense tocar. Els controls es conserven.";
    if (fx.type == wing::kNativeFx) return "So: processador propi (filtres, gate, EQ, bandes dinàmiques, compressor, limitador). S'hi assembla, no és idèntic.";
    if (fx.type == wing::kCombinatorFx) return "So: compressor de 5 bandes propi (crossovers Linkwitz-Riley, un compressor per banda, SBC). S'hi assembla, no és idèntic.";
    if (fx.type < m32::FX_NUM_TYPES) return "So: " + m32::fxTypes()[(size_t) fx.type].name + " de l'emulació, amb els paràmetres convertits. S'hi assembla, no és idèntic.";
    return {};
}

// La configuració del motor per a un estat (la que dibuixa la pantalla i la que sona)
inline wing::Fx configOf (const wing::JValue& state) { return wing::detail::fxOf (&state); }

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
    int latency() const { return 0; }

    // ---- Fil de missatges ---------------------------------------------------------------------------------
    void setState (const wing::JValue& state) { setConfig (configOf (state)); }
    void setConfig (const wing::Fx& f)
    {
        while (busy.exchange (true, std::memory_order_acquire)) std::this_thread::yield();
        shared = f;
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
    void applyNow (const wing::Fx& f) { cfg = f; configure(); }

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
    void configure()
    {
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
        if (cfg.type == wing::kNativeFx) { nat.process (L, R, n); gr = nat.grDb; }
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

    double fs;
    std::unique_ptr<m32::FxProcessor> proc;
    wing::Engine::NativeChain nat;
    wing::Combinator5 cmb;
    wing::Fx cfg, shared;
    std::atomic<bool> busy { false }, dirty { false };
    std::atomic<int> solo { 0 };
    std::array<float, kBlock> tmpL {}, tmpR {};
};

} // namespace fxkit
