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
        { "vox", "Veu (cant)", "VEU", Family::Vocal, 100 },
        { "speech", "Veu parlada", "VEU", Family::Vocal, 100 },
        { "choir", "Cor", "COR", Family::Vocal, 100 },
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
inline std::vector<Guess> assign (const std::vector<Evidence>& ev)
{
    std::vector<Guess> g;
    for (const auto& e : ev) g.push_back (decide (e));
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

// ---- Un canal: el so (l'espectre i el nivell, a blocs de 0,25 s) i el que diu el classificador (finestres) ----------
class Listener
{
public:
    static constexpr float kFloorDb = -60.0f;         // per sota, no sona (soroll del previ)
    static constexpr float kRangeDb = 12.0f;          // només compta fins a tant per sota del màxim del canal
    static constexpr float kBlockSec = 0.25f;
    static constexpr size_t kMaxBlocks = 1200;        // (5 minuts: el que ha sonat abans s'oblida)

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
    // Tot el que se'n sap (per a assign i l'EQ)
    Evidence evidence() const { return { labels(), bands(), heardSecs(), peakDb(), spectrum() }; }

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
    struct Block { double t = 0; float db = -120.0f; std::array<float, kBands> e {}; };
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
};

// ---- L'EQ de partida -------------------------------------------------------------------------------------------
// Una recepta per instrument: on es busquen els talls i quins realços suaus s'hi fan. Cada moviment:
//   'c' un tall on l'espectre sobresurt més, entre lo i hi Hz (fins a g dB, amb aquesta q). Només si sobresurt.
//   'b' un realç a lo Hz (g dB, q). No si allà ja sobresurt, ni si hi ha un tall a prop.
//   'h' una prestatgeria d'aguts a lo Hz (g dB). No si els aguts ja sobresurten.
//   'x' un tall d'aguts (High Cut, 12 dB/oct) a lo Hz.
struct Move { char t; float lo, hi, g, q; };
inline const std::vector<Move>& recipe (const std::string& key)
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
        { "choir",     { { 'c', 200, 500, -3, 1.5f }, { 'h', 8000, 0, 2, 1 } } },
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
        { "crowd",     { { 'c', 200, 500, -3, 1 } } } };
    static const std::vector<Move> none;
    auto it = r.find (key);
    return it != r.end() ? it->second : none;
}

// Quant sobresurt l'espectre a cada banda (dB): la mitjana de mitja octava menys la de dues octaves, dins del que val
// (per sobre del LO CUT i per sota de 16 kHz). Un bony (una ressonància, el fang) surt positiu; la inclinació general
// de l'instrument, no.
inline std::vector<float> excess (const std::vector<float>& spec, float lcHz, std::vector<bool>& valid)
{
    const int n = kSpecBands;
    valid.assign ((size_t) n, false);
    std::vector<float> ex ((size_t) n, 0.0f);
    if ((int) spec.size() != n) return ex;
    for (int i = 0; i < n; ++i) valid[(size_t) i] = specFreq (i) >= 1.4 * lcHz && specFreq (i) <= 16000.0 && spec[(size_t) i] > -110.0f;
    auto mean = [&] (int i, int w)
    {
        double s = 0.0; int k = 0;
        for (int j = std::max (0, i - w); j <= std::min (n - 1, i + w); ++j) if (valid[(size_t) j]) { s += spec[(size_t) j]; ++k; }
        return k > 0 ? s / k : 0.0;
    };
    for (int i = 0; i < n; ++i) if (valid[(size_t) i]) ex[(size_t) i] = (float) (mean (i, 1) - mean (i, 6));
    return ex;
}

// Una freqüència arrodonida com la diria un tècnic: 418 -> 420, 3370 -> 3400
inline float niceFreq (double f) { const double step = f < 100 ? 1 : f < 1000 ? 10 : 100; return (float) (std::round (f / step) * step); }

// L'EQ de partida d'un instrument amb el que se n'ha sentit (spec buit: només els realços de la recepta). lcHz: el LO
// CUT que es proposa (per sota, no es busca res). Bandes de la Pro-Q (ProEq.h), ordenades per freqüència.
inline std::vector<pq::Band> eqFor (const std::string& key, const std::vector<float>& spec, float lcHz)
{
    constexpr float kMinExcess = 2.0f;                // un bony, a partir d'aquí
    std::vector<bool> valid;
    const auto ex = excess (spec, lcHz, valid);
    const bool measured = (int) spec.size() == kSpecBands;
    auto bandOf = [] (double f) { return std::clamp ((int) std::lround (6.0 * std::log2 (f / 25.0) - 0.5), 0, kSpecBands - 1); };
    std::vector<pq::Band> cuts, out;
    for (const auto& m : recipe (key))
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
        b.g = -std::clamp (std::round (2.5 * ex[(size_t) best]) / 2.0, 2.0, (double) -m.g);   // (1,25 vegades el bony, a mig dB)
        b.q = m.q;
        // dos talls a menys d'un terç d'octava: el més fort
        bool merged = false;
        for (auto& o : cuts)
            if (std::abs (std::log2 (o.f / b.f)) < 1.0 / 3.0) { if (b.g < o.g) o = b; merged = true; }
        if (! merged) cuts.push_back (b);
    }
    out = cuts;
    for (const auto& m : recipe (key))
    {
        pq::Band b;
        if (m.t == 'b')
        {
            const int i = bandOf (m.lo);
            if (measured && valid[(size_t) i] && ex[(size_t) i] >= kMinExcess) continue;          // (ja sobresurt)
            bool near = false;
            for (const auto& c : cuts) near |= std::abs (std::log2 (c.f / m.lo)) < 0.5;
            if (near) continue;
            b.shape = pq::Bell; b.f = m.lo; b.g = m.g; b.q = m.q;
        }
        else if (m.t == 'h')
        {
            double s = 0.0; int k = 0;
            for (int i = bandOf (m.lo); i < kSpecBands; ++i) if (measured && valid[(size_t) i]) { s += ex[(size_t) i]; ++k; }
            if (k > 0 && s / k >= kMinExcess) continue;                                             // (ja n'hi ha prou)
            b.shape = pq::HighShelf; b.f = m.lo; b.g = m.g; b.q = 1.0;
        }
        else if (m.t == 'x') { b.shape = pq::HighCut; b.f = m.lo; b.g = 0.0; b.q = 1.0; b.slope = 12; }
        else continue;
        out.push_back (b);
    }
    std::sort (out.begin(), out.end(), [] (const pq::Band& a, const pq::Band& b) { return a.f < b.f; });
    return out;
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
