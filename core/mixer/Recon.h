// Recon.h - Reconèixer què entra per cada canal (la prova de so). Un classificador de sons (el d'Apple, SoundAnalysis:
// src/Escolta.mm) diu, cada tros d'1,5 s, quant s'assembla el so a cadascuna de les seves etiquetes ("singing",
// "electric_guitar", "drum_kit"...); aquí se'n treu quin instrument és i la proposta per a la tira: un nom curt, el
// color de la seva família i un LO CUT de partida. Sense JUCE ni Apple: es prova amb mixer_tests.
//
// El classificador no distingeix les peces de la bateria (d'un bombo, una caixa o un tom en diu "drum" o "drum_kit"):
// ho decideix l'espectre (on és l'energia: per sota de 100 Hz, 100-400, 400-2k, 2k-6k, per sobre de 6k).
//
// Amb tota la banda tocant, cada micro sent també els altres instruments (la sang). Per això només compten els moments
// en què el canal sona fort (fins a kRangeDb per sota del seu màxim): el seu instrument hi és el que sona més.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <utility>
#include <vector>
#include "ProEq.h"

namespace mixer::recon
{

enum class Family { Drums, Perc, Bass, Guitar, Keys, Vocal, Wind, Strings, Ambient };

// El color de cada família (els de la paleta de les tires: src/MixerMain.cpp, stripColours)
inline const char* familyColour (Family f)
{
    switch (f)
    {
        case Family::Drums:   return "E0412B";        // vermell
        case Family::Perc:    return "E060B0";        // rosa
        case Family::Bass:    return "A0704A";        // marró
        case Family::Guitar:  return "E8862A";        // taronja
        case Family::Keys:    return "3FBF6A";        // verd
        case Family::Vocal:   return "4FB3E8";        // cel
        case Family::Wind:    return "E8C547";        // groc
        case Family::Strings: return "8F6BD8";        // lila
        case Family::Ambient: return "B0B4BA";        // gris
    }
    return "B0B4BA";
}

// Un instrument: la clau, com es diu (UTF-8), el nom curt de la tira, la família i el LO CUT de partida (Hz)
struct Source { const char* key; const char* label; const char* name; Family fam; int lc; };

inline const std::vector<Source>& sources()
{
    static const std::vector<Source> v = {
        { "kick", "Bombo", "BOMBO", Family::Drums, 30 },
        { "snare", "Caixa", "CAIXA", Family::Drums, 80 },
        { "tom", "Tom", "TOM", Family::Drums, 60 },
        { "hihat", "Charles", "CHARLES", Family::Drums, 250 },
        { "oh", "Aeris (OH)", "OH", Family::Drums, 120 },
        { "perc", "Percussió", "PERC", Family::Perc, 100 },
        { "tamb", "Pandereta", "PANDERETA", Family::Perc, 250 },
        { "shaker", "Shaker", "SHAKER", Family::Perc, 300 },
        { "timpani", "Timbals", "TIMBALS", Family::Perc, 30 },
        { "marimba", "Marimba", "MARIMBA", Family::Perc, 80 },
        { "vibes", "Vibràfon", "VIBRÀFON", Family::Perc, 100 },
        { "glock", "Glockenspiel", "GLOCKEN", Family::Perc, 300 },
        { "bass", "Baix elèctric", "BAIX", Family::Bass, 30 },
        { "dbass", "Contrabaix", "CONTRABAIX", Family::Bass, 35 },
        { "synthbass", "Baix (sintetitzador)", "BAIX SINT", Family::Bass, 25 },
        { "gtr", "Guitarra", "GTR", Family::Guitar, 80 },
        { "egtr", "Guitarra elèctrica", "GTR ELÈC", Family::Guitar, 90 },
        { "agtr", "Guitarra acústica", "GTR ACÚS", Family::Guitar, 90 },
        { "banjo", "Banjo", "BANJO", Family::Guitar, 120 },
        { "mandolin", "Mandolina", "MANDOLINA", Family::Guitar, 150 },
        { "ukulele", "Ukelele", "UKELELE", Family::Guitar, 120 },
        { "sitar", "Sitar", "SITAR", Family::Guitar, 100 },
        { "zither", "Cítara", "CÍTARA", Family::Guitar, 100 },
        { "piano", "Piano", "PIANO", Family::Keys, 50 },
        { "epiano", "Piano elèctric", "PIANO ELÈC", Family::Keys, 60 },
        { "organ", "Orgue", "ORGUE", Family::Keys, 50 },
        { "synth", "Sintetitzador", "SINTE", Family::Keys, 40 },
        { "harpsi", "Clavicèmbal", "CLAVICÈMBAL", Family::Keys, 80 },
        { "keys", "Teclat", "TECLAT", Family::Keys, 60 },
        { "accordion", "Acordió", "ACORDIÓ", Family::Keys, 80 },
        { "vox", "Veu principal", "VEU", Family::Vocal, 100 },              // (la que canta: ha de quedar per sobre de les altres)
        { "choir", "Veus de cor", "COR", Family::Vocal, 120 },               // (els cors, o un cor: per sota de la principal)
        { "speech", "Veu parlada", "VEU", Family::Vocal, 100 },
        { "tpt", "Trompeta", "TROMPETA", Family::Wind, 120 },
        { "tbn", "Trombó", "TROMBÓ", Family::Wind, 70 },
        { "horn", "Trompa", "TROMPA", Family::Wind, 70 },
        { "brass", "Metalls", "METALLS", Family::Wind, 80 },
        { "sax", "Saxo", "SAXO", Family::Wind, 80 },
        { "flute", "Flauta", "FLAUTA", Family::Wind, 200 },
        { "clar", "Clarinet", "CLARINET", Family::Wind, 120 },
        { "oboe", "Oboè", "OBOÈ", Family::Wind, 150 },
        { "bassoon", "Fagot", "FAGOT", Family::Wind, 50 },
        { "wind", "Vent", "VENT", Family::Wind, 100 },
        { "harmonica", "Harmònica", "HARMÒNICA", Family::Wind, 120 },
        { "bagpipes", "Sac de gemecs", "SAC GEMECS", Family::Wind, 150 },
        { "violin", "Violí", "VIOLÍ", Family::Strings, 150 },
        { "cello", "Violoncel", "VIOLONCEL", Family::Strings, 50 },
        { "strings", "Cordes", "CORDES", Family::Strings, 80 },
        { "harp", "Arpa", "ARPA", Family::Strings, 60 },
        { "crowd", "Públic (ambient)", "AMBIENT", Family::Ambient, 100 } };
    return v;
}
inline const Source* source (const std::string& key)
{
    for (const auto& s : sources()) if (key == s.key) return &s;
    return nullptr;
}
// L'instrument pel nom d'una tira (els que posa Reconeix les entrades: BOMBO, TOM 2, GTR ELÈC; o com es diu: Caixa),
// sense el número del final ni majúscules (també les accentuades); "": cap
inline std::string keyFromName (const std::string& name)
{
    auto upper = [] (std::string s)
    {
        for (size_t i = 0; i < s.size(); ++i)
        {
            const unsigned char c = (unsigned char) s[i];
            if (c >= 'a' && c <= 'z') s[i] = (char) (c - 32);
            else if (c == 0xC3 && i + 1 < s.size())      // (à..þ -> À..Þ, menys ÷)
            {
                const unsigned char d = (unsigned char) s[i + 1];
                if (d >= 0xA0 && d <= 0xBE && d != 0xB7) s[i + 1] = (char) (d - 0x20);
                ++i;
            }
        }
        return s;
    };
    std::string n = name;
    while (! n.empty() && (n.back() == ' ' || (n.back() >= '0' && n.back() <= '9'))) n.pop_back();
    while (! n.empty() && n.front() == ' ') n.erase (n.begin());
    n = upper (n);
    if (n.empty()) return {};
    for (const auto& s : sources()) if (n == s.name || n == upper (s.label)) return s.key;
    // (com se'n diu també, sovint, a la taula)
    static const std::map<std::string, std::string> also = {
        { "VEU PRINCIPAL", "vox" }, { "VOX", "vox" }, { "LEAD", "vox" }, { "LEAD VOX", "vox" }, { "VOCAL", "vox" },
        { "CORS", "choir" }, { "CORO", "choir" }, { "COROS", "choir" }, { "VEU COR", "choir" }, { "VEU DE COR", "choir" },
        { "BV", "choir" }, { "BVOX", "choir" }, { "BACKING", "choir" }, { "BACKING VOX", "choir" }, { "CHOIR", "choir" } };
    if (auto it = also.find (n); it != also.end()) return it->second;
    return {};
}
// Les famílies, en l'ordre del desplegable de l'instrument (Bateria > Caixa...), i com es diuen (UTF-8)
inline constexpr Family kFamilies[] = { Family::Vocal, Family::Drums, Family::Perc, Family::Bass, Family::Guitar,
                                        Family::Keys, Family::Wind, Family::Strings, Family::Ambient };
inline const char* familyLabel (Family f)
{
    switch (f)
    {
        case Family::Drums:   return "Bateria";
        case Family::Perc:    return "Percussió";
        case Family::Bass:    return "Baixos";
        case Family::Guitar:  return "Guitarres";
        case Family::Keys:    return "Teclats";
        case Family::Vocal:   return "Veus";
        case Family::Wind:    return "Vents";
        case Family::Strings: return "Cordes";
        case Family::Ambient: return "Ambient";
    }
    return "";
}

// Les etiquetes del classificador que ens diuen alguna cosa: a quin instrument porten i si són concretes (tier 2) o
// d'una família (tier 1: "plucked_string_instrument", "keyboard_musical"...). "drums": la bateria, que decideix
// l'espectre (bombo, caixa, tom, aeris).
struct LabelMap { const char* label; const char* key; int tier; };
inline const std::vector<LabelMap>& labelMap()
{
    static const std::vector<LabelMap> v = {
        { "bass_drum", "drums", 2 }, { "snare_drum", "drums", 2 }, { "hi_hat", "hihat", 2 }, { "cymbal", "oh", 2 },
        { "timpani", "timpani", 2 }, { "tabla", "perc", 2 }, { "tambourine", "tamb", 2 }, { "rattle_instrument", "shaker", 2 },
        { "cowbell", "perc", 2 }, { "gong", "perc", 2 }, { "steelpan", "perc", 2 }, { "marimba_xylophone", "marimba", 2 },
        { "vibraphone", "vibes", 2 }, { "glockenspiel", "glock", 2 },
        { "bass_guitar", "bass", 2 }, { "double_bass", "dbass", 2 },
        { "electric_guitar", "egtr", 2 }, { "steel_guitar_slide_guitar", "egtr", 2 }, { "acoustic_guitar", "agtr", 2 },
        { "banjo", "banjo", 2 }, { "mandolin", "mandolin", 2 }, { "ukulele", "ukulele", 2 }, { "sitar", "sitar", 2 },
        { "zither", "zither", 2 }, { "harp", "harp", 2 },
        { "piano", "piano", 2 }, { "electric_piano", "epiano", 2 }, { "organ", "organ", 2 }, { "hammond_organ", "organ", 2 },
        { "electronic_organ", "organ", 2 }, { "synthesizer", "synth", 2 }, { "harpsichord", "harpsi", 2 },
        { "accordion", "accordion", 2 },
        { "singing", "vox", 2 }, { "rapping", "vox", 2 }, { "humming", "vox", 2 }, { "yodeling", "vox", 2 },
        { "choir_singing", "choir", 2 }, { "speech", "speech", 2 }, { "shout", "speech", 2 }, { "yell", "speech", 2 },
        { "whispering", "speech", 2 },
        { "trumpet", "tpt", 2 }, { "trombone", "tbn", 2 }, { "french_horn", "horn", 2 }, { "saxophone", "sax", 2 },
        { "flute", "flute", 2 }, { "clarinet", "clar", 2 }, { "oboe", "oboe", 2 }, { "bassoon", "bassoon", 2 },
        { "harmonica", "harmonica", 2 }, { "bagpipes", "bagpipes", 2 },
        { "violin_fiddle", "violin", 2 }, { "cello", "cello", 2 },
        { "applause", "crowd", 2 }, { "cheering", "crowd", 2 }, { "crowd", "crowd", 2 }, { "babble", "crowd", 2 },
        { "chatter", "crowd", 2 },
        { "drum_kit", "drums", 1 }, { "drum", "drums", 1 }, { "percussion", "drums", 1 },
        { "plucked_string_instrument", "gtr", 1 }, { "guitar", "gtr", 1 }, { "guitar_strum", "gtr", 1 },
        { "guitar_tapping", "gtr", 1 }, { "keyboard_musical", "keys", 1 }, { "mallet_percussion", "marimba", 1 },
        { "brass_instrument", "brass", 1 }, { "wind_instrument", "wind", 1 }, { "bowed_string_instrument", "strings", 1 },
        { "orchestra", "strings", 1 } };
    return v;
}

// On és l'energia: per sota de 100 Hz, 100-400, 400-2k, 2k-6k i per sobre de 6k (fraccions; sumen 1)
enum Band { Sub = 0, Low, Mid, High, Air, kBands };
using Bands = std::array<float, kBands>;

// El que se sap d'un canal: la confiança mitjana de cada etiqueta (0..1) i l'espectre, als moments forts; quant ha
// sonat (s) i el nivell més alt (dBFS)
// L'espectre fi (per a l'EQ de partida): a sisens d'octava, de 25 Hz a 20 kHz (58 bandes), en dB
constexpr int kSpecBands = 58;
// El nivell que veu el compressor (per al COMP de partida): l'RMS de 10 ms (com el detector RMS de la WING), cada
// mil·lisegon, en un histograma de mig dB en mig dB de -90 a +6 dBFS
constexpr int kEnvBins = 192;
inline double envDb (int bin) { return -90.0 + 0.5 * bin; }

// La reducció (dB, positiva) del compressor a un nivell x (dB): llindar t, ràtio r, knee de w dB (la corba de sempre)
inline double compGr (double x, double t, double r, double w)
{
    const double d = x - t, k = 1.0 - 1.0 / r;
    if (2.0 * d <= -w) return 0.0;
    if (w > 0.0 && 2.0 * d < w) return k * (d + w / 2.0) * (d + w / 2.0) / (2.0 * w);
    return k * d;
}
inline double specFreq (double i) { return 25.0 * std::pow (2.0, (i + 0.5) / 6.0); }      // el centre de la banda i

struct Evidence
{
    std::map<std::string, float> conf;
    Bands bands {};
    float secs = 0.0f, peakDb = -120.0f;
    std::vector<float> spec;                          // l'espectre fi dels moments forts (buit: encara no)
    float c (const char* l) const { auto it = conf.find (l); return it != conf.end() ? it->second : 0.0f; }
};

// El que es proposa per a un canal. key buida: no se sap (poc so, o res que s'assembli a un instrument)
struct Guess
{
    std::string key;
    float conf = 0.0f;            // 0..1: la confiança del classificador en l'etiqueta que ho ha decidit
    std::string why;              // l'etiqueta del classificador (o "espectre" per a la bateria)
    bool kit = false;             // una peça de la bateria (assign la torna a decidir amb les altres)
};

constexpr float kMinConf = 0.30f;                     // una etiqueta compta a partir d'aquí
constexpr float kMinSecs = 1.0f;                      // i un canal, si ha sonat com a mínim tant

// Un canal sol: les etiquetes i l'espectre -> l'instrument
inline Guess decide (const Evidence& e)
{
    if (e.secs < kMinSecs) return {};
    const Bands& b = e.bands;
    auto c = [&] (const char* l) { return e.c (l); };
    // la millor de cada nivell
    const LabelMap* best[3] = {};
    float bestC[3] = {};
    for (const auto& m : labelMap())
        if (const float v = c (m.label); v >= kMinConf && v > bestC[m.tier]) { best[m.tier] = &m; bestC[m.tier] = v; }
    const int tier = best[2] != nullptr ? 2 : best[1] != nullptr ? 1 : 0;
    if (tier == 0) return {};
    Guess g { best[tier]->key, bestC[tier], best[tier]->label };

    // Una pandereta o un shaker amb greus: els cables de la caixa (el micro de la caixa també sent el bombo i els toms)
    const float lows = b[Sub] + b[Low];
    if ((g.key == "tamb" || g.key == "shaker") && lows >= 0.3f) g.key = "drums";
    // La bateria (o un cop de percussió que el classificador no sap què és): l'espectre
    const bool drumLike = g.key == "drums" || ((g.key == "oh" || g.key == "hihat") && c ("drum_kit") + c ("snare_drum") + c ("bass_drum") >= kMinConf);
    if (drumLike)
    {
        g.why = "espectre";
        g.kit = true;
        if (b[Air] >= 0.5f && lows < 0.25f) { g.key = "hihat"; if (c ("hi_hat") >= kMinConf) { g.conf = c ("hi_hat"); g.why = "hi_hat"; } }
        else if (b[Sub] >= 0.45f) g.key = "kick";
        else if (c ("snare_drum") >= 0.6f && c ("snare_drum") - c ("bass_drum") >= 0.1f) { g.key = "snare"; g.conf = c ("snare_drum"); g.why = "snare_drum"; }
        else if (b[High] + b[Air] >= 0.10f || c ("cymbal") >= 0.5f) g.key = "oh";
        else g.key = "tom";
        return g;
    }
    // Un sintetitzador o una guitarra amb l'energia per sota de 100 Hz: un baix (la caixa d'una acústica, 100-250 Hz, no)
    if (g.key == "synth" && b[Sub] >= 0.4f) g.key = "synthbass";
    if ((g.key == "gtr" || g.key == "egtr" || g.key == "agtr") && c ("bass_guitar") >= kMinConf && b[Sub] >= 0.4f) { g.key = "bass"; g.conf = c ("bass_guitar"); g.why = "bass_guitar"; }
    return g;
}

// Tots els canals alhora. Amb tota la banda tocant, cada micro de la bateria sent tot el kit i, sol, s'assembla massa
// als altres; comparats entre ells (si n'hi ha 3 o més), sí que es distingeixen:
//   - el bombo, el que té més energia per sota de 100 Hz (i els que en tenen gairebé tanta: dins i fora);
//   - el charles, el que té més per sobre de 6 kHz (si en té molta i pocs greus);
//   - la caixa, el que el classificador troba més "caixa" que "bombo";
//   - la resta, aeris si tenen aguts (2 kHz amunt, un 10 % o més) i, si no, toms.
// (Mesurat amb el multipista d'un concert: bombo, caixa, charles, dos toms i dos aeris, a quatre trossos de 3 minuts.)
// I les veus: si n'hi ha més d'una que canta, la principal és la que ha cantat més (els segons que ha sonat fort; si
// no, la confiança) i les altres, veus de cor (why "cors"; el classificador no ho distingeix: totes "canten").
inline void leadVoice (std::vector<Guess>& g, const std::vector<Evidence>& ev, bool hasLead = false)
{
    std::vector<size_t> v;
    for (size_t i = 0; i < g.size(); ++i) if (g[i].key == "vox") v.push_back (i);
    if (v.empty() || (v.size() < 2 && ! hasLead)) return;
    size_t lead = SIZE_MAX;
    if (! hasLead)
        for (size_t i : v)
            if (lead == SIZE_MAX || ev[i].secs > ev[lead].secs + 0.5f || (std::abs (ev[i].secs - ev[lead].secs) <= 0.5f && g[i].conf > g[lead].conf)) lead = i;
    for (size_t i : v) if (i != lead) { g[i].key = "choir"; g[i].why = "cors"; }
}
inline std::vector<Guess> assign (const std::vector<Evidence>& ev)
{
    std::vector<Guess> g;
    for (const auto& e : ev) g.push_back (decide (e));
    leadVoice (g, ev);
    std::vector<size_t> kit;
    for (size_t i = 0; i < g.size(); ++i) if (g[i].kit) kit.push_back (i);
    if (kit.size() < 3) return g;
    auto set = [&] (size_t i, const char* key, const char* why, float conf) { g[i].key = key; g[i].why = why; g[i].conf = conf; };
    std::vector<size_t> rest;
    // el bombo
    float maxSub = 0.0f;
    for (size_t i : kit) maxSub = std::max (maxSub, ev[i].bands[Sub]);
    for (size_t i : kit)
        if (maxSub >= 0.45f && ev[i].bands[Sub] >= std::max (0.45f, maxSub - 0.15f)) set (i, "kick", "espectre", g[i].conf);
        else rest.push_back (i);
    // el charles
    size_t hh = SIZE_MAX;
    for (size_t i : rest)
        if (ev[i].bands[Air] >= 0.4f && ev[i].bands[Sub] + ev[i].bands[Low] < 0.35f && (hh == SIZE_MAX || ev[i].bands[Air] > ev[hh].bands[Air])) hh = i;
    if (hh != SIZE_MAX) { set (hh, "hihat", ev[hh].c ("hi_hat") >= kMinConf ? "hi_hat" : "espectre", std::max (g[hh].conf, ev[hh].c ("hi_hat"))); rest.erase (std::find (rest.begin(), rest.end(), hh)); }
    // la caixa
    size_t sn = SIZE_MAX;
    for (size_t i : rest)
        if (ev[i].c ("snare_drum") >= kMinConf && (sn == SIZE_MAX || ev[i].c ("snare_drum") - ev[i].c ("bass_drum") > ev[sn].c ("snare_drum") - ev[sn].c ("bass_drum"))) sn = i;
    if (sn != SIZE_MAX) { set (sn, "snare", "snare_drum", ev[sn].c ("snare_drum")); rest.erase (std::find (rest.begin(), rest.end(), sn)); }
    // aeris i toms
    for (size_t i : rest) set (i, ev[i].bands[High] + ev[i].bands[Air] >= 0.10f ? "oh" : "tom", "espectre", g[i].conf);
    return g;
}
// Amb els que s'han triat a mà (fixed[i]: la clau de l'instrument; "": el que se sent): aquests ja ho són (why
// "triat"), també si no sonen, i la resta es decideix com sempre, sense ells (la bateria, entre les peces que queden)
inline std::vector<Guess> assign (const std::vector<Evidence>& ev, const std::vector<std::string>& fixed)
{
    auto isFixed = [&] (size_t i) { return i < fixed.size() && source (fixed[i]) != nullptr; };
    std::vector<Evidence> free;
    std::vector<size_t> at;
    for (size_t i = 0; i < ev.size(); ++i) if (! isFixed (i)) { free.push_back (ev[i]); at.push_back (i); }
    auto r = assign (free);
    // (si ja n'hi ha una de principal triada, les que canten de les altres són de cor)
    bool lead = false;
    for (size_t i = 0; i < ev.size(); ++i) lead |= isFixed (i) && fixed[i] == "vox";
    if (lead) leadVoice (r, free, true);
    std::vector<Guess> g (ev.size());
    for (size_t k = 0; k < at.size(); ++k) g[at[k]] = r[k];
    for (size_t i = 0; i < ev.size(); ++i) if (isFixed (i)) { g[i].key = fixed[i]; g[i].conf = 1.0f; g[i].why = "triat"; }
    return g;
}

// ---- Un canal: el so (l'espectre i el nivell, a blocs de 0,25 s) i el que diu el classificador (finestres) ----------
class Listener
{
public:
    static constexpr float kFloorDb = -60.0f;         // per sota, no sona (soroll del previ)
    static constexpr float kRangeDb = 12.0f;          // només compta fins a tant per sota del màxim del canal
    static constexpr float kBlockSec = 0.25f;
    static constexpr size_t kMaxBlocks = 1200;        // (5 minuts: el que ha sonat abans s'oblida)
    static constexpr double kRecentSecs = 60.0;       // el que s'ha sentit fa poc (els pics, la sang, el compressor)

    // (un fil) El so del canal, mono, a fs
    void audio (const float* x, int n, double fs)
    {
        if (std::abs (fs - rate) > 0.5) { clear(); rate = fs; design(); }                        // (una altra freqüència: de nou)
        const int blockLen = std::max (1, (int) std::lround (fs * kBlockSec));
        for (int i = 0; i < n; ++i)
        {
            ring[(size_t) (ringPos++ & (kFft - 1))] = x[i];
            double r = x[i];
            accSq += r * r;
            ms = r * r + (ms - r * r) * msCoeff;               // (l'RMS de 10 ms, com el detector del compressor)
            pk = std::max (pk, std::abs (r));                  // (el pic de cada mil·lisegon)
            if (++envN >= envStep)
            {
                envN = 0;
                curEnv.push_back ((uint8_t) std::clamp ((int) std::lround ((10.0 * std::log10 (ms + 1e-20) + 90.0) * 2.0), 0, kEnvBins - 1));
                curPk.push_back ((uint8_t) std::clamp ((int) std::lround ((20.0 * std::log10 (pk + 1e-10) + 90.0) * 2.0), 0, kEnvBins - 1));
                pk = 0.0;
            }
            for (int k = 0; k < kBands - 1; ++k)
            {
                const double lo = lp[k].tick (r);    // la banda k: el que queda, per sota del tall k
                r = hp[k].tick (r);                    // i el que queda, per sobre
                acc[(size_t) k] += lo * lo;
            }
            acc[Air] += r * r;
            if (++accN == blockLen)
            {
                Block bl;
                bl.t = (double) frames / fs;
                bl.db = (float) (10.0 * std::log10 (accSq / accN + 1e-20));
                for (int k = 0; k < kBands; ++k) bl.e[(size_t) k] = (float) (acc[(size_t) k] / accN);
                blocks.push_back (bl);
                if (blocks.size() > kMaxBlocks) blocks.erase (blocks.begin(), blocks.begin() + kMaxBlocks / 5);   // (els últims 5 minuts)
                frames += accN;
                acc = {}; accSq = 0.0; accN = 0;
                if (bl.db >= kFloorDb && frames >= kFft) addSpectrum (bl.db);
                blocks.back().env.swap (curEnv);
                blocks.back().pk.swap (curPk);
                curEnv.clear(); curEnv.reserve ((size_t) (kBlockSec * 1000.0f) + 8);
        curPk.clear(); curPk.reserve ((size_t) (kBlockSec * 1000.0f) + 8); pk = 0.0;
                curPk.clear(); curPk.reserve ((size_t) (kBlockSec * 1000.0f) + 8);
            }
        }
    }
    // (un fil) El classificador: de t0 a t1 (segons, des del començament del so), les etiquetes i la confiança
    void window (double t0, double t1, std::vector<std::pair<std::string, float>> labels)
    {
        windows.push_back ({ t0, t1, std::move (labels) });
        if (windows.size() > kMaxBlocks / 2) windows.erase (windows.begin(), windows.begin() + kMaxBlocks / 10);
    }
    void clear() { *this = Listener(); }

    // Quant ha sonat (segons per sobre de kFloorDb) i el nivell més alt (dBFS, RMS de 0,25 s)
    // Els segons que guarda (de l'inici del primer bloc al final de l'últim; com a molt, els últims 5 minuts)
    double spanSecs() const { return blocks.empty() ? 0.0 : blocks.back().t - blocks.front().t + kBlockSec; }
    float heardSecs() const { int n = 0; for (const auto& bl : blocks) n += bl.db >= kFloorDb ? 1 : 0; return (float) n * kBlockSec; }
    float peakDb() const { float m = -120.0f; for (const auto& bl : blocks) m = std::max (m, bl.db); return m; }
    // L'espectre dels moments forts
    Bands bands() const
    {
        const float floor = std::max (kFloorDb, peakDb() - kRangeDb);
        std::array<double, kBands> e {};
        for (const auto& bl : blocks) if (bl.db >= floor) for (int k = 0; k < kBands; ++k) e[(size_t) k] += bl.e[(size_t) k];
        double sum = 0.0;
        for (double v : e) sum += v;
        Bands b {};
        if (sum > 0.0) for (int k = 0; k < kBands; ++k) b[(size_t) k] = (float) (e[(size_t) k] / sum);
        return b;
    }
    // La confiança mitjana de cada etiqueta, a les finestres dels moments forts
    std::map<std::string, float> labels() const
    {
        const float floor = std::max (kFloorDb, peakDb() - kRangeDb);
        std::map<std::string, float> sum;
        int n = 0;
        for (const auto& w : windows)
        {
            float db = -120.0f;
            auto it = std::lower_bound (blocks.begin(), blocks.end(), w.t0 - 1e-6, [] (const Block& bl, double t) { return bl.t < t; });
            for (; it != blocks.end() && it->t < w.t1; ++it) db = std::max (db, it->db);
            if (db < floor) continue;
            ++n;
            for (const auto& [l, v] : w.labels) sum[l] += v;
        }
        if (n > 0) for (auto& [l, v] : sum) v /= (float) n;
        return sum;
    }
    // L'espectre fi dels moments forts (dB a cada sisè d'octava; buit: encara no n'hi ha)
    std::vector<float> spectrum() const
    {
        if (spec.empty()) return {};
        const float floor = std::max (kFloorDb, peakDb() - kRangeDb);
        std::vector<double> p ((size_t) kSpecBands, 0.0);
        double n = 0.0;
        for (int l = 0; l < kLevels; ++l)
        {
            if ((float) (l - kLevels + 1) < std::floor (floor) || specN[(size_t) l] <= 0.0) continue;
            n += specN[(size_t) l];
            for (int b = 0; b < kSpecBands; ++b) p[(size_t) b] += spec[(size_t) (l * kSpecBands + b)];
        }
        if (n <= 0.0) return {};
        std::vector<float> db;
        for (double v : p) db.push_back ((float) (10.0 * std::log10 (v / n + 1e-20)));
        return db;
    }
    // El nivell que veu un detector RMS de 10 ms als moments forts: l'histograma (kEnvBins; buit: encara no)
    std::vector<double> envelope() const
    {
        const float floor = std::max (kFloorDb, peakDb() - kRangeDb);
        std::vector<double> h ((size_t) kEnvBins, 0.0);
        double n = 0.0;
        for (const auto& bl : blocks) if (bl.db >= floor) for (uint8_t b : bl.env) { h[b] += 1.0; n += 1.0; }
        if (n <= 0.0) return {};
        return h;
    }
    // Tot el que se'n sap (per a assign i l'EQ)
    Evidence evidence() const { return { labels(), bands(), heardSecs(), peakDb(), spectrum() }; }

    // El pic dels moments forts (dBFS) dels últims lastSecs segons: el de cada bloc de 0,25 s, i d'aquests el 95è
    // percentil (el pic típic d'un moment fort: un cop solt més fort no el decideix)
    static double p95 (std::vector<double>& v)
    {
        if (v.empty()) return -120.0;
        const size_t k = std::min (v.size() - 1, (size_t) std::floor (0.95 * (double) (v.size() - 1) + 0.5));
        std::nth_element (v.begin(), v.begin() + (long) k, v.end());
        return v[k];
    }
    // La sang (el que sent el micro quan el seu instrument calla): el pic de cada mil·lisegon dels moments fluixos (els
    // que no són forts), el 95è percentil. -120: no n'hi ha prou (menys de 5 s fluixos).
    double quietPeak (double lastSecs = kRecentSecs) const
    {
        if (blocks.empty()) return -120.0;
        const float floor = std::max (kFloorDb, peakDb() - kRangeDb);
        const double from = blocks.back().t - lastSecs;
        std::vector<double> v;
        int n = 0;
        for (const auto& bl : blocks)
            if (bl.t >= from && bl.db < floor && ! bl.pk.empty()) { ++n; for (uint8_t b : bl.pk) v.push_back (envDb (b)); }
        return (float) n * kBlockSec >= 5.0f ? p95 (v) : -120.0;
    }
    double peakLevel (double lastSecs = kRecentSecs) const
    {
        if (blocks.empty()) return -120.0;
        const float floor = std::max (kFloorDb, peakDb() - kRangeDb);
        const double from = blocks.back().t - lastSecs;
        std::vector<double> v;
        for (const auto& bl : blocks)
            if (bl.t >= from && bl.db >= floor && ! bl.pk.empty()) v.push_back (envDb (*std::max_element (bl.pk.begin(), bl.pk.end())));
        return p95 (v);
    }

    // El compressor de la WING (COMP: el detector RMS de 10 ms, escalat a pic de sinus; la corba amb el knee; l'atac,
    // el hold i l'alliberament sobre la reducció en dB, com DynProc a ChannelStrip.h) fet anar, mil·lisegon a
    // mil·lisegon, sobre el que s'ha sentit els últims lastSecs segons, amb el so shift dB més fort (el LO CUT i l'EQ).
    // Torna el volum (dBFS RMS) dels moments forts abans (in) i després (out) del compressor, sense el GAIN; el seu pic
    // (com peakLevel: el 95è percentil del pic de cada bloc) a l'entrada del compressor i a la sortida; i quant baixa el
    // pic de cada moment fort (grPk: la mediana, bloc a bloc). Per al GAIN, grPk: els cops ràpids (una "t", una "p")
    // passen sencers abans que el compressor ataqui, i a la sortida en sobresurten uns quants blocs; amb pocs segons, el
    // 95è percentil de la sortida salta segons quants n'hi caiguin.
    struct Sim { double in = -120.0, out = -120.0, inPk = -120.0, outPk = -120.0, grPk = 0.0; };
    Sim simulate (double shift, double thr, double ratio, double kneeW, double attMs, double relMs, double holdMs = 20.0, double lastSecs = kRecentSecs) const
    {
        static const auto table = []
        {
            std::array<double, 1601> t {};                                // 10^(g/10) per a g de 0 a -80 dB, de 0,05 en 0,05
            for (size_t i = 0; i < t.size(); ++i) t[i] = std::pow (10.0, -0.005 * (double) i);
            return t;
        }();
        Sim o;
        if (blocks.empty()) return o;
        const float floor = std::max (kFloorDb, peakDb() - kRangeDb);
        const double from = blocks.back().t - lastSecs, a = attMs > 0.0 ? std::exp (-1.0 / attMs) : 0.0, r = relMs > 0.0 ? std::exp (-1.0 / relMs) : 0.0;
        const int holdN = (int) std::lround (holdMs);
        // per a cada nivell de l'histograma: la potència i la reducció que vol la corba (el detector, +3 dB: pic de sinus)
        std::array<double, kEnvBins> pw {}, want {};
        for (int b = 0; b < kEnvBins; ++b)
        {
            const double x = envDb (b) + shift, lvl = x + 3.0103;
            pw[(size_t) b] = std::pow (10.0, x / 10.0);
            want[(size_t) b] = -compGr (lvl, thr, ratio, kneeW);
        }
        double gr = 0.0, eIn = 0.0, eOut = 0.0;
        int hold = 0;
        long n = 0;
        std::vector<double> pkIn, pkOut, drop;
        for (const auto& bl : blocks)
        {
            if (bl.t < from) continue;
            const bool loud = bl.db >= floor;
            double bIn = -200.0, bOut = -200.0;
            for (size_t j = 0; j < bl.env.size(); ++j)
            {
                const uint8_t b = bl.env[j];
                const double target = want[b];
                if (target < gr) { gr = target + (gr - target) * a; hold = holdN; }
                else if (hold > 0) --hold;
                else gr = target + (gr - target) * r;
                if (! loud) continue;
                eIn += pw[b];
                eOut += pw[b] * table[std::min (table.size() - 1, (size_t) (-gr * 20.0 + 0.5))];
                ++n;
                if (j < bl.pk.size())
                {
                    const double p = envDb (bl.pk[j]) + shift;
                    bIn = std::max (bIn, p); bOut = std::max (bOut, p + gr);
                }
            }
            if (loud && bIn > -200.0) { pkIn.push_back (bIn); pkOut.push_back (bOut); drop.push_back (bIn - bOut); }
        }
        if (n > 0) { o.in = 10.0 * std::log10 (eIn / (double) n); o.out = 10.0 * std::log10 (eOut / (double) n); }
        if (! drop.empty())
        {
            std::nth_element (drop.begin(), drop.begin() + (long) (drop.size() / 2), drop.end());
            o.grPk = drop[drop.size() / 2];
        }
        o.inPk = p95 (pkIn); o.outPk = p95 (pkOut);
        return o;
    }

private:
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        double tick (double x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
        void set (bool high, double f, double fs)
        {
            const double w = 6.283185307179586 * std::min (f, 0.45 * fs) / fs, cw = std::cos (w), al = std::sin (w) / (2.0 * 0.7071), a0 = 1.0 + al;
            b0 = (high ? (1.0 + cw) : (1.0 - cw)) / 2.0 / a0;
            b1 = (high ? -(1.0 + cw) : (1.0 - cw)) / a0;
            b2 = b0;
            a1 = -2.0 * cw / a0; a2 = (1.0 - al) / a0;
            z1 = z2 = 0.0;
        }
    };
    void design()
    {
        static constexpr double cuts[kBands - 1] = { 100.0, 400.0, 2000.0, 6000.0 };
        for (int k = 0; k < kBands - 1; ++k) { lp[k].set (false, cuts[k], rate); hp[k].set (true, cuts[k], rate); }
        ring.assign (kFft, 0.0f); ringPos = 0;
        msCoeff = std::exp (-1.0 / (0.010 * rate)); ms = 0.0;
        envStep = std::max (1, (int) std::lround (rate / 1000.0)); envN = 0;
        curEnv.clear(); curEnv.reserve ((size_t) (kBlockSec * 1000.0f) + 8);
        spec.assign ((size_t) (kLevels * kSpecBands), 0.0); specN.assign ((size_t) kLevels, 0.0);
        hann.resize (kFft);
        for (int i = 0; i < kFft; ++i) hann[(size_t) i] = 0.5 - 0.5 * std::cos (6.283185307179586 * i / (kFft - 1));
        // les bandes: quins punts de l'FFT hi cauen (la que és més estreta que un punt: el del centre)
        const double binHz = rate / kFft;
        for (int b = 0; b < kSpecBands; ++b)
        {
            const double f0 = 25.0 * std::pow (2.0, b / 6.0), f1 = 25.0 * std::pow (2.0, (b + 1) / 6.0);
            int k0 = (int) std::ceil (f0 / binHz), k1 = (int) std::floor (f1 / binHz);
            if (k1 < k0) k0 = k1 = (int) std::lround (specFreq (b) / binHz);
            binLo[(size_t) b] = std::clamp (k0, 1, kFft / 2 - 1); binHi[(size_t) b] = std::clamp (k1, 1, kFft / 2 - 1);
        }
    }
    // L'espectre dels últims kFft punts (finestra de Hann), sumat al nivell del bloc (kLevels: de dB en dB, -60..0)
    void addSpectrum (float db)
    {
        fftBuf.resize (kFft);
        for (int i = 0; i < kFft; ++i) fftBuf[(size_t) i] = { (double) ring[(size_t) ((ringPos + (uint64_t) i) & (kFft - 1))] * hann[(size_t) i], 0.0 };
        fft (fftBuf);
        const int l = std::clamp ((int) std::floor (db) + kLevels - 1, 0, kLevels - 1);
        for (int b = 0; b < kSpecBands; ++b)
        {
            double p = 0.0;
            for (int k = binLo[(size_t) b]; k <= binHi[(size_t) b]; ++k) p += std::norm (fftBuf[(size_t) k]);
            spec[(size_t) (l * kSpecBands + b)] += p / (binHi[(size_t) b] - binLo[(size_t) b] + 1);
        }
        specN[(size_t) l] += 1.0;
    }
    static void fft (std::vector<std::complex<double>>& a)
    {
        const size_t n = a.size();
        for (size_t i = 1, j = 0; i < n; ++i)
        {
            size_t bit = n >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) std::swap (a[i], a[j]);
        }
        for (size_t len = 2; len <= n; len <<= 1)
        {
            const double ang = -6.283185307179586 / (double) len;
            const std::complex<double> wl (std::cos (ang), std::sin (ang));
            for (size_t i = 0; i < n; i += len)
            {
                std::complex<double> w (1.0, 0.0);
                for (size_t k = 0; k < len / 2; ++k)
                {
                    const auto u = a[i + k], v = a[i + k + len / 2] * w;
                    a[i + k] = u + v; a[i + k + len / 2] = u - v;
                    w *= wl;
                }
            }
        }
    }
    static constexpr int kFft = 8192, kLevels = 61;
    // env: l'RMS de 10 ms, cada ms; pk: el pic de cada ms (els dos, a l'escala de kEnvBins)
    struct Block { double t = 0; float db = -120.0f; std::array<float, kBands> e {}; std::vector<uint8_t> env, pk; };
    struct Window { double t0, t1; std::vector<std::pair<std::string, float>> labels; };
    double rate = 0.0;
    Biquad lp[kBands - 1], hp[kBands - 1];
    std::array<double, kBands> acc {};
    double accSq = 0.0;
    int accN = 0;
    int64_t frames = 0;
    std::vector<Block> blocks;
    std::vector<Window> windows;
    std::vector<float> ring;                           // (els últims kFft punts, per a l'espectre fi)
    uint64_t ringPos = 0;
    std::vector<double> hann, spec, specN;             // spec: [nivell][banda], la potència sumada; specN: quants blocs
    std::vector<std::complex<double>> fftBuf;
    std::array<int, kSpecBands> binLo {}, binHi {};
    std::vector<uint8_t> curEnv, curPk;                // (l'envolupant i el pic del bloc d'ara, cada ms: Block::env, pk)
    double pk = 0.0;
    double ms = 0.0, msCoeff = 0.0;
    int envStep = 48, envN = 0;
};

// ---- L'EQ de partida -------------------------------------------------------------------------------------------
// Una recepta per instrument: on es busquen els talls i quins realços suaus s'hi fan. Cada moviment:
//   'c' un tall on l'espectre sobresurt més, entre lo i hi Hz (fins a g dB, amb aquesta q). Només si sobresurt.
//   'b' una campana a lo Hz (g dB, q): un realç (g > 0) o un buidat de l'estil (g < 0). No si hi ha un tall a prop.
//   'h' una prestatgeria d'aguts a lo Hz (g dB).
//   'l' una prestatgeria de greus a lo Hz (g dB; per sobre del LO CUT).
//   'x' un tall d'aguts (High Cut, 12 dB/oct) a lo Hz.
// 'b', 'h' i 'l' s'adapten al que se sent (adaptGain): hi posen més si a la zona hi falta, menys si ja n'hi ha una mica,
// i res si ja n'hi ha prou (un realç on ja sobresurt, un buidat on ja hi ha un clot).
struct Move { char t; float lo, hi, g, q; };
inline const std::vector<Move>& baseRecipe (const std::string& key)
{
    static const std::map<std::string, std::vector<Move>> r = {
        { "kick",      { { 'c', 250, 600, -6, 2 }, { 'b', 60, 0, 2, 1.4f }, { 'b', 4000, 0, 3, 1.4f } } },
        { "snare",     { { 'c', 400, 900, -5, 3 }, { 'b', 200, 0, 2, 1.5f }, { 'b', 5000, 0, 2, 1 } } },
        { "tom",       { { 'c', 300, 700, -6, 2 }, { 'b', 4000, 0, 2, 1.4f } } },
        { "hihat",     { { 'c', 400, 1200, -4, 2 }, { 'c', 2000, 5000, -3, 3 }, { 'h', 10000, 0, 2, 1 } } },
        { "oh",        { { 'c', 250, 600, -4, 1.5f }, { 'c', 2000, 5000, -3, 3 }, { 'h', 10000, 0, 2, 1 } } },
        { "perc",      { { 'c', 300, 700, -4, 2 }, { 'b', 5000, 0, 2, 1.4f } } },
        { "tamb",      { { 'c', 2000, 6000, -3, 3 } } },
        { "shaker",    { { 'c', 2000, 6000, -3, 3 } } },
        { "timpani",   { { 'c', 200, 500, -4, 2 } } },
        { "marimba",   { { 'c', 300, 800, -4, 2 }, { 'h', 8000, 0, 1.5f, 1 } } },
        { "vibes",     { { 'c', 300, 800, -4, 2 }, { 'h', 8000, 0, 1.5f, 1 } } },
        { "glock",     { { 'c', 1500, 4000, -3, 3 } } },
        { "bass",      { { 'c', 180, 450, -5, 1.5f }, { 'b', 80, 0, 2, 1 }, { 'b', 800, 0, 1.5f, 1.4f } } },
        { "dbass",     { { 'c', 150, 350, -4, 1.5f } } },
        { "synthbass", { { 'c', 180, 450, -4, 1.5f } } },
        { "gtr",       { { 'c', 200, 500, -4, 1.5f }, { 'c', 2000, 4500, -3, 3 } } },
        { "egtr",      { { 'c', 200, 500, -4, 1.5f }, { 'c', 2000, 4500, -3, 3 }, { 'x', 10000, 0, 0, 1 } } },
        { "agtr",      { { 'c', 150, 350, -5, 2 }, { 'c', 700, 1200, -3, 2 }, { 'h', 10000, 0, 2, 1 } } },
        { "banjo",     { { 'c', 500, 1200, -3, 2 }, { 'h', 10000, 0, 1.5f, 1 } } },
        { "mandolin",  { { 'c', 500, 1200, -3, 2 }, { 'h', 10000, 0, 1.5f, 1 } } },
        { "ukulele",   { { 'c', 500, 1200, -3, 2 }, { 'h', 10000, 0, 1.5f, 1 } } },
        { "sitar",     { { 'c', 300, 800, -3, 2 } } },
        { "zither",    { { 'c', 300, 800, -3, 2 } } },
        { "harp",      { { 'c', 200, 500, -3, 1.5f } } },
        { "piano",     { { 'c', 200, 500, -4, 1.5f }, { 'c', 2000, 5000, -3, 3 }, { 'h', 10000, 0, 1.5f, 1 } } },
        { "epiano",    { { 'c', 200, 500, -3, 1.5f } } },
        { "organ",     { { 'c', 200, 500, -3, 1.5f }, { 'c', 2000, 4000, -3, 3 } } },
        { "synth",     { { 'c', 200, 500, -3, 1.5f } } },
        { "harpsi",    { { 'c', 200, 500, -3, 1.5f } } },
        { "keys",      { { 'c', 200, 500, -3, 1.5f } } },
        { "accordion", { { 'c', 300, 700, -3, 2 }, { 'c', 1500, 3500, -3, 3 } } },
        { "vox",       { { 'c', 200, 500, -4, 1.5f }, { 'c', 800, 1500, -3, 3 }, { 'c', 2500, 6000, -3, 4 }, { 'b', 3500, 0, 2, 1 }, { 'h', 10000, 0, 2, 1 } } },
        { "speech",    { { 'c', 200, 500, -4, 1.5f }, { 'c', 2500, 6000, -3, 4 }, { 'b', 3000, 0, 2, 1 } } },
        { "choir",     { { 'c', 200, 500, -3.5f, 1.5f }, { 'c', 2500, 6000, -3, 4 }, { 'h', 10000, 0, 1.5f, 1 } } },   // (sense la presència de la principal)
        { "tpt",       { { 'c', 1500, 4000, -3, 3 } } },
        { "tbn",       { { 'c', 200, 500, -3, 1.5f }, { 'c', 1500, 3500, -3, 3 } } },
        { "horn",      { { 'c', 200, 500, -3, 1.5f }, { 'c', 1500, 3500, -3, 3 } } },
        { "brass",     { { 'c', 200, 500, -3, 1.5f }, { 'c', 1500, 4000, -3, 3 } } },
        { "sax",       { { 'c', 400, 900, -4, 2 }, { 'c', 2000, 4000, -3, 3 } } },
        { "flute",     { { 'c', 600, 1500, -3, 2 }, { 'c', 2000, 5000, -3, 3 } } },
        { "clar",      { { 'c', 1000, 3000, -3, 3 } } },
        { "oboe",      { { 'c', 1000, 3000, -3, 3 } } },
        { "bassoon",   { { 'c', 200, 500, -3, 1.5f } } },
        { "wind",      { { 'c', 1000, 3000, -3, 3 } } },
        { "harmonica", { { 'c', 1000, 3000, -3, 3 } } },
        { "bagpipes",  { { 'c', 1000, 3000, -4, 3 } } },
        { "violin",    { { 'c', 400, 900, -3, 2 }, { 'c', 2000, 5000, -3, 3 } } },
        { "cello",     { { 'c', 200, 400, -3, 1.5f }, { 'c', 2000, 4000, -3, 3 } } },
        { "strings",   { { 'c', 200, 500, -3, 1.5f }, { 'c', 2000, 5000, -3, 3 } } },
        { "crowd",     { { 'c', 200, 500, -3, 1 } } },
        { "",          { { 'c', 200, 500, -3, 1.5f }, { 'c', 2000, 5000, -3, 3 } } } };   // (no se sap què és: el fang i la duresa)
    static const std::vector<Move> none;
    auto it = r.find (key);
    return it != r.end() ? it->second : none;
}

// ---- L'EQ de partida segons l'estil (el perfil de la mescla: mixProfiles) --------------------------------------------
// Cada perfil té el seu so. Per als instruments que hi canvien, la recepta i el LO CUT propis (lc 0: el de
// l'instrument; moves buit: la recepta de sempre); per a la resta, la de sempre amb els talls i els realços per cut i
// boost, i air dB de més a les prestatgeries d'aguts que realcen. El primer perfil, "Per defecte (pop-rock)": les
// receptes tal com són. (Més endavant: corbes objectiu calibrades amb multipistes de cada estil.)
struct StyleRecipe { const char* key; int lc; std::vector<Move> moves; };
struct EqStyle { const char* profile; const char* desc; float cut, boost, air; std::vector<StyleRecipe> r; };
inline const std::vector<EqStyle>& eqStyles()
{
    static const std::vector<EqStyle> v = {
        { "Per defecte (pop-rock)", "talls on sobra i realços suaus: el bombo amb cop i clic, la veu amb presència i aire.", 1, 1, 0, {} },
        { "Rock", "bombo i caixa amb cop (clic a 3,5 kHz, cos a 220 Hz), guitarres amb mitjos i sense duresa, baix amb grunyit.", 1, 1, 0, {
            { "kick", 0, { { 'c', 250, 600, -6, 2 }, { 'b', 65, 0, 2, 1.4f }, { 'b', 3500, 0, 3, 1.4f } } },
            { "snare", 0, { { 'c', 400, 900, -5, 3 }, { 'b', 220, 0, 2.5f, 1.5f }, { 'b', 5000, 0, 2, 1 } } },
            { "oh", 0, { { 'c', 250, 600, -4, 1.5f }, { 'c', 2000, 5000, -3, 3 }, { 'h', 10000, 0, 1.5f, 1 } } },
            { "bass", 0, { { 'c', 180, 450, -5, 1.5f }, { 'b', 80, 0, 2, 1 }, { 'b', 900, 0, 2, 1.4f } } },
            { "egtr", 0, { { 'c', 200, 500, -4, 1.5f }, { 'b', 1500, 0, 1.5f, 1 }, { 'c', 2500, 5000, -3, 3 }, { 'x', 9500, 0, 0, 1 } } },
            { "vox", 0, { { 'c', 200, 500, -4, 1.5f }, { 'c', 800, 1500, -3, 3 }, { 'c', 2500, 6000, -3, 4 }, { 'b', 3000, 0, 2, 1 }, { 'h', 10000, 0, 1.5f, 1 } } } } },
        { "Pop", "modern i net: bombo amb subgreus (55 Hz) i clic, buidat a 350 Hz; veus brillants i a prop; teclats i sintetitzadors oberts.", 1, 1, 1, {
            { "kick", 35, { { 'c', 250, 600, -6, 2 }, { 'b', 55, 0, 2.5f, 1.6f }, { 'b', 350, 0, -2, 1.4f }, { 'b', 4500, 0, 3, 1.4f } } },
            { "snare", 0, { { 'c', 400, 900, -5, 3 }, { 'b', 200, 0, 2, 1.5f }, { 'b', 5500, 0, 2.5f, 1 }, { 'h', 12000, 0, 1.5f, 1 } } },
            { "bass", 0, { { 'c', 180, 450, -5, 1.5f }, { 'b', 70, 0, 2, 1.4f }, { 'b', 800, 0, 1.5f, 1.4f } } },
            { "synthbass", 30, { { 'c', 180, 450, -4, 1.5f }, { 'b', 55, 0, 2, 1.4f } } },
            { "agtr", 110, { { 'c', 150, 350, -5, 2 }, { 'c', 700, 1200, -3, 2 }, { 'h', 11000, 0, 2.5f, 1 } } },
            { "piano", 0, { { 'c', 200, 500, -4, 1.5f }, { 'c', 2000, 5000, -3, 3 }, { 'h', 10000, 0, 2, 1 } } },
            { "synth", 0, { { 'c', 200, 500, -3, 1.5f }, { 'h', 10000, 0, 1.5f, 1 } } },
            { "keys", 0, { { 'c', 200, 500, -3.5f, 1.5f }, { 'h', 10000, 0, 1.5f, 1 } } },
            { "vox", 110, { { 'c', 200, 500, -4, 1.5f }, { 'c', 800, 1500, -3, 3 }, { 'c', 2500, 6000, -3, 4 }, { 'b', 4000, 0, 2, 1 }, { 'h', 12000, 0, 2.5f, 1 } } },
            { "choir", 130, { { 'c', 200, 500, -3.5f, 1.5f }, { 'c', 2500, 6000, -2.5f, 4 }, { 'h', 12000, 0, 2, 1 } } } } },
        { "Metal", "bombo amb molt de clic (4,5 kHz) i buidat profund, caixa seca; guitarres sense greus de sobres ni crespor; baix amb grunyit.", 1.1f, 1, 0, {
            { "kick", 40, { { 'c', 250, 600, -8, 1.5f }, { 'b', 60, 0, 2, 1.4f }, { 'b', 4500, 0, 4.5f, 1.4f } } },
            { "snare", 0, { { 'c', 400, 900, -5, 3 }, { 'b', 200, 0, 2.5f, 1.5f }, { 'b', 5000, 0, 3, 1 } } },
            { "tom", 0, { { 'c', 300, 700, -7, 2 }, { 'b', 4000, 0, 3, 1.4f } } },
            { "oh", 200, { { 'c', 250, 600, -4, 1.5f }, { 'c', 2000, 5000, -3.5f, 3 }, { 'h', 10000, 0, 1.5f, 1 } } },
            { "bass", 35, { { 'c', 180, 450, -5, 1.5f }, { 'b', 80, 0, 2, 1 }, { 'b', 1000, 0, 3, 1.4f } } },
            { "egtr", 110, { { 'c', 200, 500, -4, 1.5f }, { 'b', 1200, 0, 1, 1 }, { 'c', 2500, 5000, -4, 3 }, { 'x', 9000, 0, 0, 1 } } },
            { "vox", 110, { { 'c', 200, 500, -4, 1.5f }, { 'c', 800, 1500, -3, 3 }, { 'c', 2500, 6000, -3.5f, 4 }, { 'b', 3000, 0, 2, 1 }, { 'h', 10000, 0, 1.5f, 1 } } } } },
        { "Jazz", "natural: bombo rodó (90 Hz) sense clic ni buidat, la bateria pels aeris (amb cos), contrabaix amb definició, piano i vents sense duresa.", 0.75f, 0.6f, 0, {
            { "kick", 35, { { 'c', 250, 600, -3, 2 }, { 'b', 90, 0, 2, 1 } } },
            { "snare", 0, { { 'c', 400, 900, -3, 3 }, { 'b', 200, 0, 1.5f, 1.5f } } },
            { "tom", 0, { { 'c', 300, 700, -3, 2 } } },
            { "hihat", 0, { { 'c', 400, 1200, -3, 2 }, { 'c', 2000, 5000, -2, 3 } } },
            { "oh", 70, { { 'c', 250, 600, -2, 1.5f }, { 'c', 2000, 5000, -2.5f, 3 }, { 'h', 10000, 0, 1.5f, 1 } } },
            { "bass", 0, { { 'c', 180, 450, -4, 1.5f }, { 'b', 80, 0, 1.5f, 1 } } },
            { "dbass", 40, { { 'c', 150, 350, -4, 1.5f }, { 'b', 700, 0, 2, 1.4f } } },
            { "egtr", 0, { { 'c', 200, 500, -3, 1.5f }, { 'h', 5000, 0, -2, 1 } } },
            { "piano", 40, { { 'c', 200, 500, -3, 1.5f }, { 'c', 2000, 5000, -2.5f, 3 }, { 'h', 10000, 0, 1.5f, 1 } } },
            { "vibes", 0, { { 'c', 300, 800, -3, 2 }, { 'h', 8000, 0, 1, 1 } } },
            { "sax", 0, { { 'c', 400, 900, -3, 2 }, { 'c', 2000, 4000, -2.5f, 3 } } },
            { "tpt", 0, { { 'c', 1500, 4000, -3, 3 } } },
            { "vox", 90, { { 'c', 200, 500, -3, 1.5f }, { 'c', 2500, 6000, -2.5f, 4 }, { 'b', 3000, 0, 1.5f, 1 }, { 'h', 10000, 0, 1.5f, 1 } } } } },
        { "Big band", "com el jazz però amb més cop: vents de secció sense duresa, bombo i caixa una mica més presents.", 0.85f, 0.75f, 0, {
            { "kick", 35, { { 'c', 250, 600, -4, 2 }, { 'b', 80, 0, 2, 1.2f }, { 'b', 3000, 0, 1, 1.4f } } },
            { "snare", 0, { { 'c', 400, 900, -3.5f, 3 }, { 'b', 200, 0, 2, 1.5f }, { 'b', 5000, 0, 1, 1 } } },
            { "oh", 80, { { 'c', 250, 600, -2.5f, 1.5f }, { 'c', 2000, 5000, -2.5f, 3 }, { 'h', 10000, 0, 1.5f, 1 } } },
            { "dbass", 40, { { 'c', 150, 350, -4, 1.5f }, { 'b', 700, 0, 2, 1.4f } } },
            { "piano", 40, { { 'c', 200, 500, -3, 1.5f }, { 'c', 2000, 5000, -2.5f, 3 }, { 'h', 10000, 0, 1.5f, 1 } } },
            { "tpt", 0, { { 'c', 1500, 4000, -3.5f, 3 }, { 'h', 10000, 0, 1, 1 } } },
            { "tbn", 0, { { 'c', 200, 500, -3, 1.5f }, { 'b', 800, 0, 1, 1.4f }, { 'c', 1500, 3500, -3, 3 } } },
            { "sax", 0, { { 'c', 400, 900, -3, 2 }, { 'c', 2000, 4000, -3, 3 } } },
            { "brass", 0, { { 'c', 200, 500, -3, 1.5f }, { 'c', 1500, 4000, -3.5f, 3 } } },
            { "vox", 90, { { 'c', 200, 500, -3, 1.5f }, { 'c', 2500, 6000, -2.5f, 4 }, { 'b', 3000, 0, 1.5f, 1 }, { 'h', 10000, 0, 1.5f, 1 } } } } },
        { "Acústic / cantautor", "íntim i càlid: l'acústica sense ressonància de caixa i amb brillantor, la veu propera amb cos, la percussió suau.", 0.9f, 0.8f, 0, {
            { "agtr", 90, { { 'c', 150, 350, -5, 2 }, { 'c', 700, 1200, -3.5f, 2 }, { 'b', 5000, 0, 1, 1 }, { 'h', 11000, 0, 2.5f, 1 } } },
            { "ukulele", 0, { { 'c', 500, 1200, -3, 2 }, { 'h', 10000, 0, 2, 1 } } },
            { "piano", 45, { { 'c', 200, 500, -3, 1.5f }, { 'c', 2000, 5000, -2.5f, 3 }, { 'h', 10000, 0, 1.5f, 1 } } },
            { "perc", 50, { { 'b', 80, 0, 2, 1.4f }, { 'c', 300, 700, -4, 2 }, { 'b', 5000, 0, 2, 1.4f } } },
            { "dbass", 40, { { 'c', 150, 350, -4, 1.5f }, { 'b', 700, 0, 1.5f, 1.4f } } },
            { "cello", 50, { { 'c', 200, 400, -3, 1.5f }, { 'c', 2000, 4000, -3, 3 } } },
            { "harmonica", 0, { { 'c', 1000, 3000, -4, 3 } } },
            { "vox", 90, { { 'c', 200, 500, -3, 1.5f }, { 'c', 2500, 6000, -3, 4 }, { 'b', 3000, 0, 1.5f, 1 }, { 'h', 10000, 0, 2, 1 } } } } },
        { "Folk / tradicional", "els melòdics sense estridència: el violí sense rasposa, l'acordió i el sac de gemecs sense nasalitat ni duresa, la flauta amb aire.", 0.9f, 0.8f, 0, {
            { "violin", 180, { { 'c', 400, 900, -3, 2 }, { 'c', 2000, 5000, -3.5f, 3 }, { 'h', 10000, 0, 1, 1 } } },
            { "accordion", 100, { { 'c', 300, 700, -3, 2 }, { 'c', 1500, 3500, -4, 3 } } },
            { "bagpipes", 180, { { 'c', 1000, 3000, -5, 3 }, { 'c', 3500, 7000, -3, 3 } } },
            { "flute", 250, { { 'c', 600, 1500, -3, 2 }, { 'c', 2000, 5000, -3, 3 }, { 'h', 10000, 0, 1.5f, 1 } } },
            { "mandolin", 150, { { 'c', 500, 1200, -3, 2 }, { 'c', 2000, 4000, -2.5f, 3 }, { 'h', 10000, 0, 1.5f, 1 } } },
            { "banjo", 130, { { 'c', 500, 1200, -3, 2 }, { 'c', 2000, 4000, -3, 3 }, { 'h', 10000, 0, 1, 1 } } },
            { "agtr", 0, { { 'c', 150, 350, -5, 2 }, { 'c', 700, 1200, -3, 2 }, { 'h', 10000, 0, 2, 1 } } },
            { "dbass", 40, { { 'c', 150, 350, -4, 1.5f }, { 'b', 700, 0, 1.5f, 1.4f } } },
            { "perc", 60, { { 'b', 90, 0, 1.5f, 1.4f }, { 'c', 300, 700, -4, 2 }, { 'b', 5000, 0, 1.5f, 1.4f } } } } },
        { "Funk / soul", "bombo i baix amb cop, caixa i charles molt nets; la guitarra rítmica prima i brillant; vents amb pegada.", 1, 1, 0, {
            { "kick", 0, { { 'c', 250, 600, -6, 2 }, { 'b', 60, 0, 2.5f, 1.4f }, { 'b', 3000, 0, 2.5f, 1.4f } } },
            { "snare", 0, { { 'c', 400, 900, -4.5f, 3 }, { 'b', 200, 0, 2, 1.5f }, { 'b', 5000, 0, 3, 1 }, { 'h', 10000, 0, 1, 1 } } },
            { "hihat", 0, { { 'c', 400, 1200, -4, 2 }, { 'c', 2000, 5000, -2.5f, 3 }, { 'h', 10000, 0, 2.5f, 1 } } },
            { "bass", 35, { { 'c', 180, 450, -4.5f, 1.5f }, { 'b', 80, 0, 2.5f, 1 }, { 'b', 800, 0, 2, 1.4f }, { 'b', 2500, 0, 2, 1.4f } } },
            { "egtr", 130, { { 'l', 250, 0, -2, 1 }, { 'c', 2000, 4500, -2.5f, 3 }, { 'h', 8000, 0, 1.5f, 1 } } },
            { "epiano", 0, { { 'c', 200, 500, -3, 1.5f }, { 'b', 1500, 0, 1, 1 } } },
            { "organ", 0, { { 'c', 200, 500, -3, 1.5f }, { 'c', 2000, 4000, -2.5f, 3 } } },
            { "brass", 0, { { 'c', 200, 500, -3, 1.5f }, { 'b', 1000, 0, 1, 1.4f }, { 'c', 1500, 4000, -3, 3 } } } } },
        { "Llatí (salsa, cúmbia)", "percussió amb cos i pell (200 Hz i 5 kHz), el piano del montuno brillant i percussiu, metalls brillants però sense duresa.", 1, 1, 0, {
            { "perc", 70, { { 'b', 200, 0, 1.5f, 1.5f }, { 'c', 400, 800, -3.5f, 2 }, { 'b', 5000, 0, 2.5f, 1.4f } } },
            { "piano", 60, { { 'c', 200, 500, -4, 1.5f }, { 'b', 3000, 0, 2, 1.4f }, { 'h', 10000, 0, 2, 1 } } },
            { "tpt", 150, { { 'c', 1500, 4000, -3, 3 }, { 'h', 10000, 0, 1.5f, 1 } } },
            { "tbn", 0, { { 'c', 200, 500, -3, 1.5f }, { 'b', 1000, 0, 1, 1.4f }, { 'c', 1500, 3500, -3, 3 } } },
            { "brass", 0, { { 'c', 200, 500, -3, 1.5f }, { 'c', 1500, 4000, -3, 3 }, { 'h', 10000, 0, 1, 1 } } },
            { "bass", 0, { { 'c', 180, 450, -5, 1.5f }, { 'b', 80, 0, 2, 1 }, { 'b', 700, 0, 1.5f, 1.4f } } },
            { "dbass", 35, { { 'c', 150, 350, -4, 1.5f }, { 'b', 80, 0, 1.5f, 1 }, { 'b', 700, 0, 1.5f, 1.4f } } },
            { "choir", 140, { { 'c', 200, 500, -3.5f, 1.5f }, { 'c', 2500, 6000, -3, 4 }, { 'h', 10000, 0, 2, 1 } } } } },
        { "Reggae", "baix rodó i fosc (molt de greu, sense grunyit), bombo profund sense clic, caixa de cèrcol seca, guitarra del contratemps prima.", 1, 1, 0, {
            { "bass", 30, { { 'b', 70, 0, 3, 1 }, { 'c', 180, 450, -4, 1.5f }, { 'x', 3500, 0, 0, 1 } } },
            { "synthbass", 25, { { 'b', 60, 0, 3, 1 }, { 'c', 180, 450, -4, 1.5f }, { 'x', 3500, 0, 0, 1 } } },
            { "kick", 35, { { 'c', 250, 600, -6, 2 }, { 'b', 60, 0, 2.5f, 1.4f }, { 'b', 2500, 0, 1, 1.4f } } },
            { "snare", 0, { { 'c', 400, 900, -4, 3 }, { 'b', 250, 0, 1, 1.5f }, { 'b', 5000, 0, 3, 1 } } },
            { "hihat", 0, { { 'c', 400, 1200, -4, 2 }, { 'h', 10000, 0, 2, 1 } } },
            { "egtr", 200, { { 'b', 1800, 0, 2, 1.4f }, { 'c', 2000, 4500, -2.5f, 3 } } },
            { "organ", 150, { { 'c', 200, 500, -4, 1.5f }, { 'c', 2000, 4000, -3, 3 } } },
            { "keys", 150, { { 'c', 200, 500, -3.5f, 1.5f } } } } },
        { "Electrònica", "subgreus amples i nets (bombo i baix a 50 Hz, buidat a 300-400), sintetitzadors oberts, la veu moderna i brillant.", 1, 1, 1, {
            { "kick", 30, { { 'c', 250, 600, -7, 2 }, { 'b', 50, 0, 3, 1.6f }, { 'b', 5000, 0, 2, 1.4f } } },
            { "synthbass", 25, { { 'c', 180, 450, -5, 1.5f }, { 'b', 50, 0, 3, 1.4f } } },
            { "bass", 30, { { 'c', 180, 450, -5, 1.5f }, { 'b', 60, 0, 2.5f, 1.4f }, { 'b', 800, 0, 1, 1.4f } } },
            { "snare", 0, { { 'c', 400, 900, -4, 3 }, { 'b', 200, 0, 1.5f, 1.5f }, { 'b', 6000, 0, 2, 1 }, { 'h', 12000, 0, 1.5f, 1 } } },
            { "hihat", 0, { { 'c', 400, 1200, -4, 2 }, { 'h', 12000, 0, 2.5f, 1 } } },
            { "synth", 60, { { 'c', 200, 500, -4, 1.5f }, { 'h', 10000, 0, 2, 1 } } },
            { "keys", 70, { { 'c', 200, 500, -4, 1.5f }, { 'h', 10000, 0, 2, 1 } } },
            { "vox", 120, { { 'c', 200, 500, -4, 1.5f }, { 'c', 800, 1500, -3, 3 }, { 'c', 2500, 6000, -3, 4 }, { 'b', 4000, 0, 2, 1 }, { 'h', 12000, 0, 3, 1 } } } } },
        { "Clàssica (cor i orquestra)", "transparent: només treure ressonàncies, amb talls suaus; els greus de l'orquestra es respecten (LO CUT baixos).", 0.6f, 0.4f, 0, {
            { "choir", 80, { { 'c', 200, 500, -2.5f, 1.5f }, { 'c', 2500, 5000, -2, 4 }, { 'h', 10000, 0, 1, 1 } } },
            { "vox", 80, { { 'c', 200, 500, -2.5f, 1.5f }, { 'c', 2500, 6000, -2, 4 }, { 'h', 10000, 0, 1, 1 } } },
            { "strings", 50, { { 'c', 200, 500, -2, 1.5f }, { 'c', 2000, 5000, -2.5f, 3 } } },
            { "violin", 150, { { 'c', 400, 900, -2, 2 }, { 'c', 2000, 5000, -2.5f, 3 } } },
            { "cello", 40, { { 'c', 200, 400, -2.5f, 1.5f }, { 'c', 2000, 4000, -2, 3 } } },
            { "dbass", 30, { { 'c', 150, 350, -3, 1.5f } } },
            { "bassoon", 35, { { 'c', 200, 500, -2, 1.5f } } },
            { "horn", 50, { { 'c', 200, 500, -2, 1.5f }, { 'c', 1500, 3500, -2, 3 } } },
            { "timpani", 25, { { 'c', 200, 500, -3, 2 } } },
            { "harp", 40, { { 'c', 200, 500, -2, 1.5f } } },
            { "piano", 30, { { 'c', 200, 500, -2.5f, 1.5f }, { 'c', 2000, 5000, -2, 3 } } } } },
        { "Gospel", "un cor gran i obert sense duresa, l'orgue amb cos, baix i bombo amb pes, el solista al davant.", 1, 1, 0, {
            { "choir", 120, { { 'c', 200, 500, -3, 1.5f }, { 'c', 2500, 5000, -3, 4 }, { 'h', 10000, 0, 2.5f, 1 } } },
            { "vox", 100, { { 'c', 200, 500, -4, 1.5f }, { 'c', 800, 1500, -3, 3 }, { 'c', 2500, 6000, -3, 4 }, { 'b', 3500, 0, 2.5f, 1 }, { 'h', 10000, 0, 2, 1 } } },
            { "organ", 50, { { 'c', 200, 500, -3, 1.5f }, { 'c', 2000, 4000, -3, 3 } } },
            { "bass", 0, { { 'c', 180, 450, -5, 1.5f }, { 'b', 70, 0, 2.5f, 1 }, { 'b', 800, 0, 1.5f, 1.4f } } },
            { "kick", 0, { { 'c', 250, 600, -6, 2 }, { 'b', 60, 0, 2.5f, 1.4f }, { 'b', 3500, 0, 2, 1.4f } } },
            { "piano", 0, { { 'c', 200, 500, -4, 1.5f }, { 'c', 2000, 5000, -3, 3 }, { 'h', 10000, 0, 2, 1 } } } } },
        { "Orquestra de ball (festa major)", "per a l'aire lliure i molt volum: la veu molt intel·ligible, els vents sense estridència, bombo i caixa amb cop.", 1, 1, 0, {
            { "vox", 120, { { 'c', 200, 500, -4, 1.5f }, { 'c', 800, 1500, -3, 3 }, { 'c', 2500, 6000, -3.5f, 4 }, { 'b', 3000, 0, 2.5f, 1 }, { 'h', 10000, 0, 1.5f, 1 } } },
            { "choir", 130, { { 'c', 200, 500, -3.5f, 1.5f }, { 'c', 2500, 6000, -3, 4 }, { 'h', 10000, 0, 1.5f, 1 } } },
            { "kick", 0, { { 'c', 250, 600, -6, 2 }, { 'b', 60, 0, 2, 1.4f }, { 'b', 3500, 0, 3, 1.4f } } },
            { "snare", 0, { { 'c', 400, 900, -5, 3 }, { 'b', 200, 0, 2, 1.5f }, { 'b', 5000, 0, 2, 1 } } },
            { "tpt", 150, { { 'c', 1500, 4000, -4, 3 } } },
            { "tbn", 0, { { 'c', 200, 500, -3, 1.5f }, { 'c', 1500, 3500, -3.5f, 3 } } },
            { "sax", 0, { { 'c', 400, 900, -4, 2 }, { 'c', 2000, 4000, -3.5f, 3 } } },
            { "brass", 0, { { 'c', 200, 500, -3, 1.5f }, { 'c', 1500, 4000, -4, 3 } } },
            { "synth", 0, { { 'c', 200, 500, -4, 1.5f } } },
            { "keys", 0, { { 'c', 200, 500, -4, 1.5f } } } } },
        { "Teatre / musical", "la veu de micro de diadema, sense el ressò del pit, amb claredat i aire; la banda li deixa lloc (un buidat suau a 2,5 kHz).", 1, 0.8f, 0, {
            { "vox", 130, { { 'c', 200, 500, -4, 1.5f }, { 'c', 600, 1000, -3, 2 }, { 'c', 2500, 6000, -3, 4 }, { 'b', 3000, 0, 2, 1 }, { 'h', 10000, 0, 2, 1 } } },
            { "speech", 130, { { 'c', 200, 500, -4, 1.5f }, { 'c', 600, 1000, -3, 2 }, { 'c', 2500, 6000, -3, 4 }, { 'b', 3000, 0, 2, 1 }, { 'h', 10000, 0, 1.5f, 1 } } },
            { "choir", 130, { { 'c', 200, 500, -3, 1.5f }, { 'c', 2500, 6000, -3, 4 }, { 'h', 10000, 0, 1.5f, 1 } } },
            { "piano", 0, { { 'c', 200, 500, -4, 1.5f }, { 'b', 2500, 0, -1.5f, 1 }, { 'h', 10000, 0, 1, 1 } } },
            { "synth", 0, { { 'c', 200, 500, -3.5f, 1.5f }, { 'b', 2500, 0, -1.5f, 1 } } },
            { "keys", 0, { { 'c', 200, 500, -3.5f, 1.5f }, { 'b', 2500, 0, -1.5f, 1 } } },
            { "strings", 0, { { 'c', 200, 500, -3, 1.5f }, { 'c', 2000, 5000, -3, 3 } } },
            { "egtr", 0, { { 'c', 200, 500, -4, 1.5f }, { 'c', 2000, 4500, -3.5f, 3 }, { 'x', 9000, 0, 0, 1 } } } } },
        { "Xerrada / conferència", "la paraula intel·ligible i sense el ressò del pit (micros de solapa i de diadema), sense greus que s'acumulin a la sala.", 1, 1, 0, {
            { "speech", 130, { { 'c', 200, 500, -4.5f, 1.5f }, { 'c', 600, 1000, -2.5f, 2 }, { 'c', 2500, 6000, -3, 4 }, { 'b', 3000, 0, 2.5f, 1 }, { 'h', 10000, 0, 1, 1 } } },
            { "vox", 120, { { 'c', 200, 500, -4, 1.5f }, { 'c', 2500, 6000, -3, 4 }, { 'b', 3000, 0, 2, 1 }, { 'h', 10000, 0, 1, 1 } } },
            { "crowd", 150, { { 'c', 200, 500, -3, 1 }, { 'b', 3000, 0, 2, 1 } } } } },
        { "Missa / celebració", "sales que ressonen (esglésies): la paraula sense greus que s'acumulin i amb claredat; el cant i l'orgue, sense fang.", 1, 1, 0, {
            { "speech", 150, { { 'c', 200, 500, -5, 1.5f }, { 'c', 2500, 6000, -3, 4 }, { 'b', 3000, 0, 2.5f, 1 }, { 'h', 10000, 0, 1, 1 } } },
            { "vox", 120, { { 'c', 200, 500, -4.5f, 1.5f }, { 'c', 2500, 6000, -3, 4 }, { 'b', 3500, 0, 2, 1 }, { 'h', 10000, 0, 1.5f, 1 } } },
            { "choir", 120, { { 'c', 200, 500, -4, 1.5f }, { 'c', 2500, 6000, -2.5f, 4 }, { 'h', 10000, 0, 1.5f, 1 } } },
            { "organ", 40, { { 'c', 200, 500, -4, 1.5f }, { 'c', 2000, 4000, -2.5f, 3 } } },
            { "agtr", 100, { { 'c', 150, 350, -5, 2 }, { 'c', 700, 1200, -3, 2 }, { 'h', 10000, 0, 2, 1 } } },
            { "piano", 0, { { 'c', 200, 500, -4, 1.5f }, { 'c', 2000, 5000, -3, 3 }, { 'h', 10000, 0, 1.5f, 1 } } } } } };
    return v;
}
// L'estil d'un perfil (un dels de fàbrica; si no, cap: les receptes tal com són)
inline const EqStyle* eqStyle (const std::string& profile)
{
    for (const auto& s : eqStyles()) if (profile == s.profile) return &s;
    return nullptr;
}
inline const StyleRecipe* styleRecipe (const std::string& key, const std::string& profile)
{
    if (const auto* st = eqStyle (profile)) for (const auto& r : st->r) if (key == r.key) return &r;
    return nullptr;
}
// La recepta d'un instrument amb un estil, i si és la seva (si no, la de sempre: l'estil la fa més suau o més forta)
inline const std::vector<Move>& recipe (const std::string& key, const std::string& profile = {})
{
    if (const auto* r = styleRecipe (key, profile); r != nullptr && ! r->moves.empty()) return r->moves;
    return baseRecipe (key);
}
// El LO CUT de partida d'un instrument amb un estil (Hz; 0: no se sap què és): el de l'estil (si no, el de l'instrument,
// Source::lc), un terç d'octava més amunt (kLcPush: en directe, el greu que no és de l'instrument és sang i retorn de
// l'escenari), menys al bombo, als baixos i als timbals, que viuen del greu (el seu, tal com és). Arrodonit a 5 Hz (per
// sota de 200 Hz) o a 10
inline constexpr double kLcPush = 1.26;
inline int lcFor (const std::string& key, const std::string& profile = {})
{
    const auto* s = source (key);
    int lc = s != nullptr ? s->lc : 0;
    if (const auto* r = styleRecipe (key, profile); r != nullptr && r->lc > 0) lc = r->lc;
    if (lc <= 0 || key == "kick" || key == "timpani" || (s != nullptr && s->fam == Family::Bass)) return lc;
    const double f = lc * kLcPush, step = f < 200.0 ? 5.0 : 10.0;
    return (int) (std::round (f / step) * step);
}

// Quant sobresurt l'espectre a cada banda (dB): la mitjana de mitja octava menys la de dues octaves (a les vores, la
// recta), dins del que val (per sobre del LO CUT i per sota de 16 kHz). Un bony (una ressonància, el fang) surt
// positiu; la inclinació general de l'instrument, no.
inline std::vector<float> excess (const std::vector<float>& spec, float lcHz, std::vector<bool>& valid)
{
    const int n = kSpecBands;
    valid.assign ((size_t) n, false);
    std::vector<float> ex ((size_t) n, 0.0f);
    if ((int) spec.size() != n) return ex;
    for (int i = 0; i < n; ++i) valid[(size_t) i] = specFreq (i) >= 1.4 * lcHz && specFreq (i) <= 16000.0 && spec[(size_t) i] > -110.0f;
    // (el valor a i de la recta que passa pel mig de les bandes del voltant: al mig, la mitjana; a les vores, on el
    // voltant només és d'un costat, sense el biaix de la inclinació)
    auto at = [&] (int i, int w)
    {
        double sx = 0.0, sy = 0.0, sxx = 0.0, sxy = 0.0; int k = 0;
        for (int j = std::max (0, i - w); j <= std::min (n - 1, i + w); ++j)
            if (valid[(size_t) j]) { const double x = j - i, y = spec[(size_t) j]; sx += x; sy += y; sxx += x * x; sxy += x * y; ++k; }
        if (k == 0) return 0.0;
        const double den = k * sxx - sx * sx;
        if (k < 2 || std::abs (den) < 1e-9) return sy / k;
        return (sy - (k * sxy - sx * sy) / den * sx) / k;
    };
    for (int i = 0; i < n; ++i) if (valid[(size_t) i]) ex[(size_t) i] = (float) (at (i, 1) - at (i, 6));
    return ex;
}

// Una freqüència arrodonida com la diria un tècnic: 418 -> 420, 3370 -> 3400
inline float niceFreq (double f) { const double step = f < 100 ? 1 : f < 1000 ? 10 : 100; return (float) (std::round (f / step) * step); }

// Com de fort és l'EQ de partida: els talls i els realços de les receptes, per kEqBite (1: els de les receptes tal
// com són; 1,3: una mica més, el que es va triar a la prova de so). Un bony compta a partir de kMinExcess dB.
constexpr float kEqBite = 1.3f, kMinExcess = 1.5f;
inline float round05 (double v) { return (float) (std::round (2.0 * v) / 2.0); }

// Una campana o una prestatgeria de la recepta (A dB, ja per kEqBite) amb el que sobresurt allà (e, dB; 0 si no s'ha
// mesurat): si ja n'hi ha prou (un realç on ja sobresurt kMinExcess, un buidat on ja hi ha un clot), res; si no, la
// meitat del que sobresurt menys (o del clot, més), fins a 1,5 vegades la recepta. A mig dB.
inline float adaptGain (double a, double e)
{
    if (a > 0.0 ? e >= kMinExcess : e <= -kMinExcess) return 0.0f;
    const double v = a - 0.5 * e;
    return round05 (a > 0.0 ? std::clamp (v, 0.0, 1.5 * a) : std::clamp (v, 1.5 * a, 0.0));
}

// L'EQ de partida d'un instrument amb el que se n'ha sentit (spec buit: només la recepta). lcHz: el LO CUT que es
// proposa (per sota, no es busca res). profile: l'estil (el perfil de la mescla; "": les receptes tal com són). Bandes
// de la Pro-Q (ProEq.h), ordenades per freqüència.
inline std::vector<pq::Band> eqFor (const std::string& key, const std::vector<float>& spec, float lcHz, const std::string& profile = {})
{
    std::vector<bool> valid;
    const auto ex = excess (spec, lcHz, valid);
    const bool measured = (int) spec.size() == kSpecBands;
    auto bandOf = [] (double f) { return std::clamp ((int) std::lround (6.0 * std::log2 (f / 25.0) - 0.5), 0, kSpecBands - 1); };
    // (amb la recepta pròpia de l'estil, tal com és; amb la de sempre, la força i l'aire de l'estil)
    const auto* st = eqStyle (profile);
    const bool own = styleRecipe (key, profile) != nullptr && ! styleRecipe (key, profile)->moves.empty();
    const float cutK = kEqBite * (st != nullptr && ! own ? st->cut : 1.0f), boostK = kEqBite * (st != nullptr && ! own ? st->boost : 1.0f);
    const float air = st != nullptr && ! own ? st->air : 0.0f;
    std::vector<pq::Band> cuts, out;
    for (const auto& m : recipe (key, profile))
    {
        if (m.t != 'c' || ! measured) continue;
        int best = -1;
        for (int i = bandOf (m.lo); i <= bandOf (m.hi); ++i)
            if (valid[(size_t) i] && (best < 0 || ex[(size_t) i] > ex[(size_t) best])) best = i;
        if (best < 0 || ex[(size_t) best] < kMinExcess) continue;
        // un cim de debò (a la vora del rang, el bony pot ser a fora: llavors no és d'aquest tall)
        if ((best > 0 && valid[(size_t) best - 1] && ex[(size_t) best - 1] > ex[(size_t) best])
            || (best < kSpecBands - 1 && valid[(size_t) best + 1] && ex[(size_t) best + 1] > ex[(size_t) best])) continue;
        // la freqüència: el cim del bony (paràbola entre les tres bandes)
        double d = 0.0;
        if (best > 0 && best < kSpecBands - 1 && valid[(size_t) best - 1] && valid[(size_t) best + 1])
        {
            const double a = ex[(size_t) best - 1], b = ex[(size_t) best], c = ex[(size_t) best + 1], den = a - 2.0 * b + c;
            if (den < 0.0) d = std::clamp (0.5 * (a - c) / den, -0.5, 0.5);
        }
        pq::Band b;
        b.shape = pq::Bell;
        b.f = niceFreq (std::clamp (specFreq (best + d), (double) m.lo, (double) m.hi));
        // (1,25 vegades el bony, per kEqBite, fins al de la recepta per kEqBite; a mig dB)
        b.g = -std::clamp ((double) round05 (1.25 * cutK * ex[(size_t) best]), 2.0, std::max (2.0, (double) round05 (-m.g * cutK)));
        b.q = m.q;
        // dos talls a menys d'un terç d'octava: el més fort
        bool merged = false;
        for (auto& o : cuts)
            if (std::abs (std::log2 (o.f / b.f)) < 1.0 / 3.0) { if (b.g < o.g) o = b; merged = true; }
        if (! merged) cuts.push_back (b);
    }
    out = cuts;
    auto mean = [&] (int from, int to)                     // el que sobresurt de mitjana entre dues bandes (0: no s'ha mesurat)
    {
        double s = 0.0; int k = 0;
        for (int i = std::max (0, from); i <= std::min (kSpecBands - 1, to); ++i) if (measured && valid[(size_t) i]) { s += ex[(size_t) i]; ++k; }
        return k > 0 ? s / k : 0.0;
    };
    for (const auto& m : recipe (key, profile))
    {
        pq::Band b;
        auto amount = [&] (double g) { return g > 0.0 ? g * boostK : g * cutK; };
        if (m.t == 'b')
        {
            const int i = bandOf (m.lo);
            bool near = false;
            for (const auto& c : cuts) near |= std::abs (std::log2 (c.f / m.lo)) < 0.5;
            if (near) continue;
            b.shape = pq::Bell; b.f = m.lo; b.q = m.q;
            b.g = adaptGain (amount (m.g), measured && valid[(size_t) i] ? ex[(size_t) i] : 0.0);
        }
        else if (m.t == 'h')
        {
            b.shape = pq::HighShelf; b.f = m.lo; b.q = 1.0;
            b.g = adaptGain (amount (m.g) + (m.g > 0 ? air : 0.0f), mean (bandOf (m.lo), kSpecBands - 1));
        }
        else if (m.t == 'l')
        {
            if (m.lo <= 1.4f * lcHz) continue;                                                     // (el LO CUT ja hi és)
            b.shape = pq::LowShelf; b.f = m.lo; b.q = 1.0;
            b.g = adaptGain (amount (m.g), mean (0, bandOf (m.lo)));
        }
        else if (m.t == 'x') { b.shape = pq::HighCut; b.f = m.lo; b.g = 0.0; b.q = 1.0; b.slope = 12; }
        else continue;
        if (b.shape != pq::HighCut && std::abs (b.g) < 0.5) continue;                              // (res a fer)
        out.push_back (b);
    }
    std::sort (out.begin(), out.end(), [] (const pq::Band& a, const pq::Band& b) { return a.f < b.f; });
    return out;
}

// ---- El TRIM i el COMP de partida -------------------------------------------------------------------------------
// Primer el TRIM: els pics dels moments forts (peakLevel) al NIVELL (dBFS de pic). Després el compressor de la WING (el
// model "COMP": WingComp.h) amb una recepta per instrument: la ràtio, l'atac, l'alliberament, el KNEE (0..5, com a la
// WING: 6 dB cada un) i quanta reducció es vol als moments forts (dB, de mitjana; 0: no comprimeix). El llindar el posa
// compFor perquè la reducció sigui aquesta, i el GAIN del compressor, perquè els pics en surtin com hi entren (amb el
// LO CUT i l'EQ: el que hi treuen, el GAIN ho torna).
struct CompRecipe { float ratio, att, rel, knee, gr; };
inline CompRecipe compRecipe (const std::string& key)
{
    static const std::map<std::string, CompRecipe> r = {
        { "kick", { 4, 20, 100, 1, 4 } }, { "snare", { 4, 10, 120, 1, 4 } }, { "tom", { 4, 15, 150, 1, 3 } },
        { "hihat", { 2, 10, 100, 2, 0 } }, { "oh", { 2, 30, 200, 2, 1 } }, { "perc", { 3, 15, 150, 2, 2 } },
        { "tamb", { 2, 10, 100, 2, 0 } }, { "shaker", { 2, 10, 100, 2, 0 } }, { "timpani", { 3, 30, 300, 2, 2 } },
        { "marimba", { 2.5f, 20, 200, 2, 2 } }, { "vibes", { 2.5f, 20, 200, 2, 2 } }, { "glock", { 2.5f, 20, 200, 2, 1 } },
        { "bass", { 4, 20, 200, 2, 5 } }, { "dbass", { 3, 20, 250, 2, 4 } }, { "synthbass", { 4, 10, 150, 2, 3 } },
        { "gtr", { 3, 20, 200, 2, 3 } }, { "egtr", { 3, 20, 200, 2, 2 } }, { "agtr", { 3, 15, 200, 2, 4 } },
        { "banjo", { 3, 15, 150, 2, 3 } }, { "mandolin", { 3, 15, 150, 2, 3 } }, { "ukulele", { 3, 15, 150, 2, 3 } },
        { "sitar", { 3, 15, 150, 2, 3 } }, { "zither", { 3, 15, 150, 2, 3 } }, { "harp", { 2.5f, 20, 250, 2, 2 } },
        { "piano", { 2.5f, 30, 250, 2, 3 } }, { "epiano", { 2.5f, 20, 200, 2, 2 } }, { "organ", { 2, 30, 300, 3, 2 } },
        { "synth", { 2, 30, 300, 3, 2 } }, { "harpsi", { 2.5f, 20, 200, 2, 2 } }, { "keys", { 2.5f, 20, 200, 2, 2 } },
        { "accordion", { 3, 20, 200, 2, 3 } },
        { "vox", { 3, 10, 150, 2, 5 } }, { "speech", { 3, 10, 200, 2, 6 } }, { "choir", { 2.5f, 20, 200, 2, 3 } },
        { "tpt", { 3, 15, 150, 2, 3 } }, { "tbn", { 3, 15, 150, 2, 3 } }, { "horn", { 3, 15, 150, 2, 3 } },
        { "brass", { 3, 15, 150, 2, 3 } }, { "sax", { 3, 15, 150, 2, 4 } }, { "flute", { 2.5f, 20, 200, 2, 3 } },
        { "clar", { 2.5f, 20, 200, 2, 3 } }, { "oboe", { 2.5f, 20, 200, 2, 3 } }, { "bassoon", { 2.5f, 20, 200, 2, 3 } },
        { "wind", { 2.5f, 20, 200, 2, 3 } }, { "harmonica", { 3, 10, 150, 2, 4 } }, { "bagpipes", { 2, 20, 200, 2, 2 } },
        { "violin", { 2.5f, 20, 250, 2, 3 } }, { "cello", { 2.5f, 20, 250, 2, 3 } }, { "strings", { 2.5f, 20, 250, 2, 3 } },
        { "crowd", { 2, 30, 300, 2, 0 } } };
    auto it = r.find (key);
    return it != r.end() ? it->second : CompRecipe { 3, 20, 200, 2, 3 };       // (no se sap què és)
}

// La ponderació K (ITU-R BS.1770, la dels loudness meters: la prestatgeria de +4 dB d'aguts i el passa-alts de greus;
// els coeficients de 48 kHz): quant hi pesa la freqüència f (dB)
inline double kWeightDb (double f)
{
    static const double c[2][5] = { { 1.53512485958697, -2.69169618940638, 1.19839281085285, -1.69065929318241, 0.73248077421585 },
                                     { 1.0, -2.0, 1.0, -1.99004745483398, 0.99007225036621 } };
    const double w = 2.0 * 3.14159265358979323846 * std::min (f, 23900.0) / 48000.0;
    const std::complex<double> z1 = std::polar (1.0, -w), z2 = std::polar (1.0, -2.0 * w);
    double db = 0.0;
    for (const auto& k : c) db += 20.0 * std::log10 (std::abs ((k[0] + k[1] * z1 + k[2] * z2) / (1.0 + k[3] * z1 + k[4] * z2)));
    return db;
}

// Quant canvia el nivell (dB) l'espectre que s'ha sentit si hi passen el LO CUT (12 dB/oct) i l'EQ. kw: el del so
// filtrat ponderat K respecte del filtrat sense ponderar (el que hi afegeix la ponderació: el volum que se sent)
inline double filterChange (const std::vector<float>& spec, float lcHz, const std::vector<pq::Band>& eq, double fs = 48000.0, bool kw = false)
{
    if ((int) spec.size() != kSpecBands) return 0.0;
    std::vector<std::pair<std::array<pq::Sos, pq::kMaxSos>, int>> sos;
    for (const auto& b : eq) { std::array<pq::Sos, pq::kMaxSos> x {}; const int n = pq::design (b, fs, x.data()); sos.push_back ({ x, n }); }
    double before = 0.0, after = 0.0;
    for (int i = 0; i < kSpecBands; ++i)
    {
        const double f = specFreq (i), p = std::pow (10.0, spec[(size_t) i] / 10.0) * f;      // (la potència: densitat per amplada)
        double g = 0.0;
        if (lcHz > 0.0f) { const double u = std::pow (f / lcHz, 4.0); g += 10.0 * std::log10 (u / (1.0 + u)); }
        for (const auto& [x, n] : sos) g += pq::magDb (x.data(), n, f, fs);                  // (20·log|H| = dB de potència)
        const double pf = p * std::pow (10.0, g / 10.0);
        if (kw) { before += pf; after += pf * std::pow (10.0, kWeightDb (f) / 10.0); }
        else    { before += p;  after += pf; }
    }
    return before > 0.0 ? 10.0 * std::log10 (after / before) : 0.0;
}

// El TRIM i el COMP de partida d'un canal (amb el TRIM d'ara: el nou el posa compApply)
struct CompPlan
{
    bool ok = false;
    float thr = 0, ratio = 2, att = 20, rel = 200, knee = 2;      // thr: amb el TRIM d'ara (sense límits: compApply)
    float gr = 0;                 // la reducció mitjana dels moments forts (dB)
    float peak = -120;            // el pic dels moments forts a l'entrada del canal (dBFS; peakLevel)
    float gain = 0;               // el GAIN del compressor: els pics en surten com hi han entrat (-6..+24, a mig dB)
    // (per a la mescla) el volum dels moments forts (dBFS RMS, la mitjana de l'energia dels últims kRecentSecs segons) amb
    // el LO CUT i l'EQ, abans del compressor (in) i després (out, sense el GAIN), i el que hi canvien el LO CUT i l'EQ (shift)
    float in = -120, out = -120, shift = 0;
    // el mateix, de tota l'escolta (el que guarda el Listener: com a molt, els últims 5 minuts)
    float inAll = -120, outAll = -120;
};
// Quin nivell té (dBFS, l'energia mitjana) un histograma del detector desplaçat 'shift' dB, i a la sortida del compressor
inline double histLevel (const std::vector<double>& h, double shift, double t = 1e9, double r = 1.0, double w = 0.0)
{
    double e = 0.0, n = 0.0;
    for (int b = 0; b < (int) h.size(); ++b)
    {
        if (h[(size_t) b] <= 0.0) continue;
        const double x = envDb (b) + shift;
        e += h[(size_t) b] * std::pow (10.0, (x - (t < 1e8 ? compGr (x, t, r, w) : 0.0)) / 10.0);
        n += h[(size_t) b];
    }
    return n > 0.0 ? 10.0 * std::log10 (e / n) : -120.0;
}
// lis: el que s'ha sentit (el compressor s'hi simula: Listener::simulate); shift: el que hi canvien el LO CUT i l'EQ
// (filterChange: una estimació, el nivell mitjà). in: si lis ja és el so que arriba al compressor (passat pel LO CUT i
// l'EQ de debò: l'EQ també canvia la relació entre els pics i l'RMS, i això no ho diu cap desplaçament), el de l'entrada
// del canal: els pics que n'han de sortir (GAIN)
inline CompPlan compFor (const std::string& key, const Listener& lis, double shift = 0.0, const Listener* in = nullptr)
{
    CompPlan p;
    if (! key.empty() && source (key) == nullptr) return p;               // ("": no se sap què és; la recepta genèrica)
    const CompRecipe r = compRecipe (key);
    const double w = 6.0 * r.knee, hold = 20.0;                          // (el HOLD de la WING per defecte)
    auto run = [&] (double t) { return lis.simulate (shift, t, r.ratio, w, r.att, r.rel, hold); };
    const auto none = run (1e3);
    if (none.in <= -119.0) return p;
    p.ok = true; p.ratio = r.ratio; p.att = r.att; p.rel = r.rel; p.knee = r.knee;
    p.peak = (float) (in != nullptr ? *in : lis).peakLevel();
    Listener::Sim at;
    if (r.gr <= 0.0f)
    {
        // sense reducció: el llindar ben amunt (el que passa de 0 dBFS ja no és so)
        p.thr = (float) std::max ((double) none.inPk + 12.0, 0.0);
        at = run (p.thr);
    }
    else
    {
        // el llindar que fa la reducció que es vol (més baix, més reducció): bisecció, sense els límits del compressor
        // (el TRIM el mourà: compApply)
        double lo = none.in - 40.0, hi = none.in + 10.0;
        for (int it = 0; it < 8; ++it)                                     // (50 dB / 2^8: 0,2 dB)
        {
            const double t = 0.5 * (lo + hi);
            (none.in - run (t).out > r.gr ? lo : hi) = t;
        }
        p.thr = (float) (0.5 * (lo + hi));
        at = run (p.thr);
    }
    p.gr = (float) (none.in - at.out);
    p.in = (float) none.in; p.out = (float) at.out; p.shift = (float) shift;
    // (la mescla, amb tota l'escolta: el mateix compressor sobre tot el que guarda; l'entrada no depèn del compressor)
    if (lis.spanSecs() > Listener::kRecentSecs + Listener::kBlockSec)
    {
        const auto all = lis.simulate (shift, p.thr, r.ratio, w, r.att, r.rel, hold, 1e9);
        p.inAll = (float) all.in; p.outAll = (float) all.out;
    }
    else { p.inAll = p.in; p.outAll = p.out; }
    // els pics, com hi han entrat: el que hi canvien el LO CUT i l'EQ (inPk: el 95è percentil, a l'entrada del
    // compressor) i el que en treu el compressor (grPk)
    p.gain = (float) (std::round (2.0 * std::clamp ((double) p.peak - at.inPk + at.grPk, -6.0, 24.0)) / 2.0);
    return p;
}

// ---- El GATE de partida ----------------------------------------------------------------------------------------
// El GATE de la WING (el model "GATE": WingGate.h): porta (RATIO "GATE") o expansor ("1:2"...), RANGE, atac, hold i
// alliberament, segons l'instrument. El llindar, entre la sang (quietPeak: el que sent el micro quan el seu instrument
// calla) i els cops (peakLevel): a una fracció de la distància (una porta, més amunt; un expansor, més avall), com a
// mínim 3 dB per sobre de la sang i 6 per sota dels cops. Amb el TRIM d'ara.
struct GateRecipe { const char* ratio; float range, att, hold, rel, frac; };
inline GateRecipe gateRecipe (const std::string& key)
{
    static const std::map<std::string, GateRecipe> r = {
        { "kick", { "GATE", 40, 1, 50, 150, 0.45f } }, { "snare", { "GATE", 30, 1, 40, 150, 0.45f } },
        { "tom", { "GATE", 40, 1, 80, 300, 0.45f } }, { "perc", { "1:3", 20, 2, 50, 200, 0.35f } },
        { "timpani", { "1:2", 12, 5, 100, 400, 0.3f } },
        { "hihat", { "1:2", 10, 5, 20, 200, 0.25f } }, { "oh", { "1:2", 10, 5, 20, 200, 0.25f } },
        { "vox", { "1:2", 10, 5, 50, 250, 0.25f } }, { "speech", { "1:2", 12, 5, 50, 250, 0.25f } },
        { "choir", { "1:2", 8, 5, 50, 300, 0.25f } },
        { "gtr", { "1:2", 10, 5, 50, 300, 0.25f } }, { "egtr", { "1:2", 10, 5, 50, 300, 0.25f } },
        { "bass", { "1:2", 8, 5, 50, 300, 0.25f } } };
    auto it = r.find (key);
    return it != r.end() ? it->second : GateRecipe { "1:2", 6, 10, 50, 300, 0.25f };   // (la resta: un expansor suau)
}
struct GatePlan
{
    bool ok = false;
    std::string ratio = "1:2";
    float thr = -40, range = 10, att = 5, hold = 50, rel = 250;
    float hits = -120, bleed = -120;     // els pics dels cops i de la sang (dBFS; -120: sense sang mesurada)
    bool tight = false;                  // poca distància entre la sang i els cops (menys de 9 dB): el llindar, just sobre la sang
};
inline GatePlan gateFor (const std::string& key, const Listener& lis)
{
    GatePlan g;
    const GateRecipe r = gateRecipe (key);
    g.hits = (float) lis.peakLevel();
    if (g.hits <= -119.0f) return g;
    g.ok = true; g.ratio = r.ratio; g.range = r.range; g.att = r.att; g.hold = r.hold; g.rel = r.rel;
    g.bleed = (float) lis.quietPeak();
    // sense prou moments fluixos (toca tota l'estona): la sang, 20 dB per sota dels cops
    const double bleed = g.bleed > -119.0f ? g.bleed : g.hits - 20.0, gap = g.hits - bleed;
    g.tight = gap < 9.0;
    const double thr = g.tight ? bleed + 3.0 : bleed + std::clamp (r.frac * gap, 3.0, gap - 6.0);
    g.thr = (float) (std::round (2.0 * std::clamp (thr, -80.0, 0.0)) / 2.0);
    return g;
}

// Què s'aplica, amb el NIVELL (dBFS de pic) i el TRIM d'ara. trim: si es toca el TRIM (-24..+24, a mig dB) perquè els
// pics arribin al NIVELL; el llindar es mou igual (el compressor fa la mateixa feina) i el GAIN no canvia (els pics hi
// surten com hi entren). miss: el que el TRIM no pot (dB; positiu, massa fluix).
struct CompApply { float thr = 0, gain = 0, trim = 0, trimAdd = 0, miss = 0; };
inline CompApply compApply (const CompPlan& p, float targetPeak, float trimNow, bool trim = true)
{
    CompApply a;
    const double need = (double) targetPeak - p.peak;
    a.trim = trim ? (float) (std::round (2.0 * std::clamp ((double) trimNow + need, -24.0, 24.0)) / 2.0) : trimNow;
    a.trimAdd = a.trim - trimNow;
    a.miss = trim ? (float) (need - a.trimAdd) : 0.0f;
    if (std::abs (a.miss) < 0.5f) a.miss = 0.0f;
    a.thr = (float) (std::round (2.0 * std::clamp ((double) p.thr + a.trimAdd, -60.0, 0.0)) / 2.0);
    a.gain = p.gain;
    return a;
}

// ---- La mescla de partida (els faders) ------------------------------------------------------------------------------
// On va cada instrument respecte de la veu principal (LU: el volum que se sent, l'RMS ponderat K dels moments forts):
// el bombo i el baix una mica per sota, les guitarres i els teclats més avall, el charles encara més. Un punt de partida
// per a una banda; després, a l'orella.
inline float mixTarget (const std::string& key)
{
    static const std::map<std::string, float> t = {
        { "vox", 0 }, { "speech", 0 }, { "choir", -6 },
        { "kick", -4 }, { "snare", -5 }, { "tom", -8 }, { "hihat", -14 }, { "oh", -10 }, { "perc", -10 }, { "tamb", -14 },
        { "shaker", -15 }, { "timpani", -8 }, { "marimba", -8 }, { "vibes", -8 }, { "glock", -12 },
        { "bass", -5 }, { "dbass", -5 }, { "synthbass", -5 },
        { "gtr", -7 }, { "egtr", -6 }, { "agtr", -7 }, { "banjo", -8 }, { "mandolin", -8 }, { "ukulele", -8 }, { "sitar", -8 },
        { "zither", -9 }, { "harp", -9 },
        { "piano", -6 }, { "epiano", -7 }, { "organ", -8 }, { "synth", -8 }, { "harpsi", -8 }, { "keys", -7 }, { "accordion", -7 },
        { "tpt", -7 }, { "tbn", -8 }, { "horn", -8 }, { "brass", -7 }, { "sax", -6 }, { "flute", -8 }, { "clar", -8 },
        { "oboe", -8 }, { "bassoon", -9 }, { "wind", -8 }, { "harmonica", -7 }, { "bagpipes", -7 },
        { "violin", -7 }, { "cello", -8 }, { "strings", -8 },
        { "crowd", -18 } };
    auto it = t.find (key);
    return it != t.end() ? it->second : -10.0f;                          // (no se sap què és)
}
// La taula personalitzada (Canal → Prioritats de la mescla...): només els que s'han canviat (la clau de l'instrument;
// "*": quan no se sap què és). Es desa com a text: "kick=-2;vox=0;*=-12".
using MixTargets = std::map<std::string, float>;
inline float mixTarget (const std::string& key, const MixTargets& custom)
{
    const auto it = custom.find (source (key) != nullptr ? key : std::string ("*"));
    return it != custom.end() ? it->second : mixTarget (key);
}
inline std::string mixTargetsText (const MixTargets& m)
{
    std::string s;
    for (const auto& [k, v] : m)
    {
        char num[32];
        std::snprintf (num, sizeof num, "%g", (double) v);
        s += (s.empty() ? "" : ";") + k + "=" + num;
    }
    return s;
}
inline MixTargets parseMixTargets (const std::string& s)
{
    MixTargets m;
    size_t at = 0;
    while (at < s.size())
    {
        const size_t end = std::min (s.find (';', at), s.size()), eq = s.find ('=', at);
        if (eq != std::string::npos && eq < end)
        {
            const std::string k = s.substr (at, eq - at);
            char* stop = nullptr;
            const std::string num = s.substr (eq + 1, end - eq - 1);
            const double v = std::strtod (num.c_str(), &stop);
            if (stop != num.c_str() && (k == "*" || source (k) != nullptr) && std::isfinite (v)) m[k] = (float) std::clamp (v, -40.0, 20.0);
        }
        at = end + 1;
    }
    return m;
}
// Els perfils (estils de música i d'acte): la taula de mixTarget amb els canvis de cada un (com MixTargets, en text). Un
// punt de partida per a cada estil; el control en pot desar més (userProfilesText). El primer, la taula tal com és.
struct MixProfile { const char* name; const char* desc; const char* targets; };
inline const std::vector<MixProfile>& mixProfiles()
{
    static const std::vector<MixProfile> v = {
        { "Per defecte (pop-rock)", "La taula de Console Lab: la veu al davant, el bombo i el baix a prop, les guitarres i els teclats per sota.", "" },
        { "Rock", "Bateria i guitarres elèctriques al davant; els teclats, de farciment.",
          "kick=-3;snare=-3;tom=-6;oh=-9;hihat=-13;bass=-4;egtr=-4;agtr=-8;keys=-8;piano=-8;organ=-8;synth=-9;choir=-7" },
        { "Pop", "La veu i els cors al davant; teclats i sintetitzadors amb pes, la bateria neta.",
          "choir=-5;hihat=-13;synth=-6;keys=-6;synthbass=-4;egtr=-7" },
        { "Metal", "Bombo i caixa molt presents, guitarres a dalt; els teclats, de fons.",
          "kick=-2;snare=-3;tom=-5;oh=-10;bass=-4;egtr=-3;keys=-10;synth=-10;choir=-8" },
        { "Jazz", "La bateria sona pels aeris (els micros de prop, fluixos); contrabaix, piano i vents solistes al davant.",
          "kick=-10;snare=-9;tom=-11;hihat=-12;oh=-6;bass=-4;dbass=-3;piano=-3;epiano=-4;organ=-5;sax=-2;tpt=-3;tbn=-4;brass=-4;clar=-4;flute=-5;egtr=-5;gtr=-5;vibes=-5" },
        { "Big band", "Les seccions de vent al davant; la bateria sosté, el contrabaix i el piano de base.",
          "brass=-2;tpt=-2;tbn=-3;sax=-2;horn=-4;kick=-8;snare=-7;oh=-7;hihat=-12;tom=-9;dbass=-4;bass=-5;piano=-5;egtr=-8;gtr=-8" },
        { "Acústic / cantautor", "La veu i l'instrument que l'acompanya; la percussió, discreta.",
          "agtr=-3;gtr=-3;piano=-4;ukulele=-5;mandolin=-5;banjo=-5;dbass=-6;bass=-7;kick=-9;snare=-10;perc=-8;shaker=-14;cello=-6;violin=-5;harmonica=-5;accordion=-5;choir=-7" },
        { "Folk / tradicional", "Els instruments melòdics al davant (violí, acordió, sac de gemecs, flauta); la percussió, de pols.",
          "violin=-4;accordion=-4;bagpipes=-4;flute=-5;mandolin=-5;banjo=-5;agtr=-5;gtr=-6;dbass=-6;perc=-7;tamb=-10;kick=-8;snare=-9" },
        { "Funk / soul", "Baix i bombo amb molt pes, caixa al davant; els cors i els vents responen.",
          "choir=-4;kick=-3;snare=-3;hihat=-11;bass=-2;egtr=-5;epiano=-5;organ=-5;keys=-6;brass=-4;tpt=-4;tbn=-5;sax=-4;perc=-8" },
        { "Llatí (salsa, cúmbia)", "La percussió i els metalls al davant, el piano i el baix fan el montuno; la bateria, menys.",
          "choir=-4;perc=-4;tamb=-10;shaker=-11;brass=-3;tpt=-3;tbn=-4;sax=-4;piano=-4;bass=-3;dbass=-3;kick=-6;snare=-7;hihat=-14;egtr=-8;agtr=-7" },
        { "Reggae", "Baix i bombo a dalt de tot, la caixa clara; guitarra i orgue fan el contratemps.",
          "choir=-5;kick=-3;snare=-4;hihat=-12;bass=-1;synthbass=-1;organ=-7;keys=-7;egtr=-8;brass=-6;perc=-9" },
        { "Electrònica", "El bombo i els sintetitzadors manen; el baix, sintetitzat i ample.",
          "synth=-2;synthbass=-2;keys=-4;kick=-2;snare=-5;hihat=-10;perc=-8;bass=-3;egtr=-8;choir=-6" },
        { "Clàssica (cor i orquestra)", "El cor i les cordes al davant, els vents per seccions; els solistes, una mica per sobre.",
          "vox=-2;choir=0;strings=-2;violin=-2;cello=-3;dbass=-5;flute=-4;clar=-4;oboe=-4;bassoon=-5;horn=-4;tpt=-5;tbn=-6;brass=-5;timpani=-8;harp=-5;piano=-2;perc=-10" },
        { "Gospel", "El cor gairebé tan amunt com el solista; l'orgue i el piano, de base.",
          "choir=-2;organ=-4;piano=-4;keys=-5;bass=-4;kick=-5;snare=-5;hihat=-14;brass=-6" },
        { "Orquestra de ball (festa major)", "La veu i els vents al davant; bombo i baix que facin ballar.",
          "choir=-4;brass=-4;tpt=-4;tbn=-5;sax=-4;kick=-3;snare=-4;hihat=-13;bass=-4;synth=-5;keys=-5;egtr=-6;perc=-8" },
        { "Teatre / musical", "La veu (cantada i parlada) mana; la banda acompanya, per sota.",
          "choir=-3;piano=-6;strings=-7;keys=-8;synth=-9;brass=-8;kick=-10;snare=-11;oh=-12;hihat=-16;bass=-8;egtr=-10;agtr=-9" },
        { "Xerrada / conferència", "La paraula a dalt; la música, de fons; el públic (les preguntes), audible.",
          "speech=0;vox=-2;choir=-10;crowd=-12;piano=-12;keys=-12;agtr=-12;gtr=-12;synth=-14;egtr=-14;kick=-20;snare=-20;bass=-14;*=-12" },
        { "Missa / celebració", "La paraula i el cant al davant; l'orgue, el piano i les guitarres acompanyen.",
          "choir=-3;organ=-4;piano=-5;agtr=-5;gtr=-5;flute=-6;violin=-6;keys=-6" } };
    return v;
}
inline const MixProfile* mixProfile (const std::string& name)
{
    for (const auto& p : mixProfiles()) if (name == p.name) return &p;
    return nullptr;
}
// La veu per sobre de la banda (la mescla automàtica: AutoMix.h, MixFit::voice): quants dB ha d'estar la veu principal
// (vox, speech) per sobre de la resta del main a 1-4 kHz (on s'entén la lletra) mentre canta. Per perfil (el d'un perfil
// desat, el del perfil de què parteix); NaN: no es mira (la clàssica: el cor i l'orquestra manen). Xifres de partida,
// no mesurades: s'han de calibrar amb multipistes
inline float voiceOverBand (const std::string& profile)
{
    static const std::map<std::string, float> t = {
        { "Rock", 2 }, { "Pop", 4 }, { "Metal", 1 }, { "Jazz", 2 }, { "Big band", 2 }, { "Acústic / cantautor", 5 },
        { "Folk / tradicional", 3 }, { "Funk / soul", 3 }, { "Llatí (salsa, cúmbia)", 3 }, { "Reggae", 3 }, { "Electrònica", 1 },
        { "Clàssica (cor i orquestra)", std::nanf ("") }, { "Gospel", 2 }, { "Orquestra de ball (festa major)", 5 },
        { "Teatre / musical", 7 }, { "Xerrada / conferència", 12 }, { "Missa / celebració", 6 } };
    auto it = t.find (profile);
    return it != t.end() ? it->second : 3.0f;                            // (per defecte, pop-rock)
}
// Sense els que són com a la taula de mixTarget (així dues taules iguals es comparen iguals)
inline MixTargets withoutDefaults (MixTargets m)
{
    for (auto it = m.begin(); it != m.end();)
        it = std::abs (it->second - mixTarget (it->first == "*" ? std::string() : it->first)) < 0.01f ? m.erase (it) : std::next (it);
    return m;
}
// Els perfils desats al control: un per línia, el nom i la taula separats per un tabulador ("Banda X\tkick=-2;bass=-3")
using UserProfiles = std::vector<std::pair<std::string, MixTargets>>;
inline std::string userProfilesText (const UserProfiles& v)
{
    std::string s;
    for (const auto& [name, m] : v) s += (s.empty() ? "" : "\n") + name + "\t" + mixTargetsText (m);
    return s;
}
inline UserProfiles parseUserProfiles (const std::string& s)
{
    UserProfiles v;
    size_t at = 0;
    while (at < s.size())
    {
        const size_t end = std::min (s.find ('\n', at), s.size()), tab = s.find ('\t', at);
        if (tab != std::string::npos && tab < end && tab > at) v.push_back ({ s.substr (at, tab - at), parseMixTargets (s.substr (tab + 1, end - tab - 1)) });
        at = end + 1;
    }
    return v;
}

// El volum (LU relatius) d'un canal a la sortida de la tira, abans del fader, amb el que s'hi aplica: el TRIM (el que
// canvia: trimAdd), el LO CUT i l'EQ (filters; si no, sense el seu canvi) i el COMP (amb el GAIN; si no, sense). kw: el
// que hi afegeix la ponderació K (filterChange amb kw). all: la mitjana de tota l'escolta (si no, dels últims 60 s)
inline double mixLevel (const CompPlan& p, double kw, double trimAdd, bool filters, bool comp, bool all = false)
{
    const double in = all ? p.inAll : p.in, out = all ? p.outAll : p.out;
    return (comp ? out + p.gain : in) - (filters ? 0.0 : (double) p.shift) + trimAdd + kw;
}
// Els faders de la mescla: per a cada canal, el volum que tindrà (mixLevel) i on ha d'anar (mixTarget). El que n'ha de
// pujar més, a 0 dB (cap per sobre: hi queda marge); la resta, a mig dB, fins a -60.
inline std::vector<double> mixFaders (const std::vector<std::pair<double, double>>& levelTarget)
{
    std::vector<double> f;
    double top = -1e9;
    for (const auto& [l, t] : levelTarget) { f.push_back (t - l); top = std::max (top, t - l); }
    for (double& x : f) x = round05 (std::clamp (x - top, -60.0, 0.0));
    return f;
}

// Els noms proposats, numerats quan n'hi ha més d'un d'iguals (TOM 1, TOM 2...), en l'ordre que venen
inline std::vector<std::string> numbered (const std::vector<std::string>& names)
{
    std::map<std::string, int> count, seen;
    for (const auto& n : names) if (! n.empty()) ++count[n];
    std::vector<std::string> v;
    for (const auto& n : names) v.push_back (n.empty() || count[n] < 2 ? n : n + " " + std::to_string (++seen[n]));
    return v;
}

} // namespace mixer::recon
