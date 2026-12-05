// AutoMix.h - La MESCLA AUTOMÀTICA (el botó de dalt de la finestra principal): mentre sona, el motor va movent els
// faders dels canals, a poc a poc, perquè cada instrument quedi al seu volum respecte de la veu (la taula de les
// prioritats de la mescla: Recon.h, mixTarget). Sense JUCE: es prova amb mixer_tests. Al motor: MotorSession.h.
//
// Meter: el volum de cada canal abans del fader (després de l'EQ, el COMP i els inserts: el que el fader rep), ponderat
// K (BS.1770), en moments de 400 ms. Només compten els moments en què el canal sona de debò: els que la porta del canal
// obriria (el pic de l'entrada, després del TRIM, arriba al llindar de la porta: gate/thr, encara que la porta sigui
// apagada). Un micro de veu que només sent la banda (el cantant no canta) no hi arriba: no sona, i no es toca. El
// volum, la mitjana (en energia) d'aquests moments dels últims 20 s.
//
// step: amb el volum de cada canal, on hauria d'anar el seu fader (el que hi falta per arribar a la taula) respecte
// d'una referència comuna (k0: si no se'n dona cap, la que no canvia el volum de la mescla, amb la mitjana dels canvis
// zero; l'app la fixa als primers segons, i després cada canal només es mou pels seus canvis: si el cantant canta més
// fort, baixa la veu, i no puja la resta) i amb els retocs fets a mà (offset). Cada pas, com
// a molt maxMove dB, i res si hi falta menys de deadDb. Cap fader no surt de ±range dB d'on era quan es va engegar o on
// l'han deixat (home): canvis petits, i un micro que només sent sang (el cantant encara no canta) no s'apuja sense fi.
// Un fader que algú ha mogut (rebase) es queda on l'han deixat: el seu retoc passa a ser el que el deixa allà, i després
// només es mou si canvia com sona.
//
// MixFit: com és cada canal dins la mescla. L'entrada del main és la suma del que hi arriba: el so d'abans del fader de
// cada canal, amb el seu guany (el fader, el pan, l'envio, els busos i el que hi facin, p. ex. un compressor de bus).
// Amb el so de cada canal alineat amb el main (el retard que el motor hi posa: Engine::preDelay), es troba el guany de
// tots alhora (mínims quadrats, ponderat K, en blocs de 0,2 s): el que dos canals comparteixen (la sang, dos micros d'un
// mateix bombo) no els confon. Sense el fader, és el camí del canal fins al main (path: 0 dB, directe; -6, per un bus a
// -6; molt avall, no hi arriba). La mescla hi compta el volum de cada canal com sona al main (el seu més el camí).
//
// I la veu dins la banda (voice): als blocs en què la veu principal canta (el pic de la seva entrada arriba al llindar de
// la porta), quanta part del main és la veu (el seu so, amb el guany que s'ha trobat) i quanta la resta, a 1-4 kHz (on
// s'entén la lletra; BandPass, després de la ponderació K). Cada canal pot estar al seu volum respecte de la veu i, amb
// molts, la suma de la banda tapar-la: l'app (MotorSession.h) llavors baixa la banda.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <string>
#include <vector>

namespace mixer::automix
{

// La ponderació K (BS.1770): la prestatgeria d'aguts (+4 dB a partir d'1,5 kHz) i el passa-alt (RLB, 38 Hz), a qualsevol fs
struct KFilter
{
    struct Bq
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        double tick (double x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
    } shelf, hp;
    void design (double fs)
    {
        const double pi = 3.14159265358979323846;
        {
            const double f0 = 1681.974450955533, g = 3.999843853973347, q = 0.7071752369554196;
            const double k = std::tan (pi * f0 / fs), vh = std::pow (10.0, g / 20.0), vb = std::pow (vh, 0.4996667741545416);
            const double a0 = 1.0 + k / q + k * k;
            shelf.b0 = (vh + vb * k / q + k * k) / a0; shelf.b1 = 2.0 * (k * k - vh) / a0; shelf.b2 = (vh - vb * k / q + k * k) / a0;
            shelf.a1 = 2.0 * (k * k - 1.0) / a0; shelf.a2 = (1.0 - k / q + k * k) / a0;
        }
        {
            const double f0 = 38.13547087602444, q = 0.5003270373238773;
            const double k = std::tan (pi * f0 / fs), a0 = 1.0 + k / q + k * k;
            hp.b0 = 1.0; hp.b1 = -2.0; hp.b2 = 1.0;
            hp.a1 = 2.0 * (k * k - 1.0) / a0; hp.a2 = (1.0 - k / q + k * k) / a0;
        }
        shelf.z1 = shelf.z2 = hp.z1 = hp.z2 = 0.0;
    }
    double tick (double x) { return hp.tick (shelf.tick (x)); }
};

class Meter
{
public:
    static constexpr double kBlockSec = 0.1;            // un bloc (el moment: els 4 últims, 400 ms)
    static constexpr int kMomBlocks = 4;
    static constexpr int kRecent = 200;                 // els moments dels últims 20 s (el volum)
    static constexpr float kFloor = -60.0f;             // (LUFS) per sota, no sona

    void reset() { rate = 0.0; mom.clear(); peak.clear(); last.clear(); lastPk.clear(); acc = 0.0; accPk = 0.0f; accN = 0; }
    // (un fil) El so de la tira abans del fader (L, R) i, al mateix temps, la seva entrada (inL, inR: el que veu la
    // porta). R / inR nullptr: mono (l'energia d'un canal; en estèreo, la suma dels dos)
    void feed (const float* L, const float* R, const float* inL, const float* inR, int n, double fs)
    {
        if (fs != rate) { reset(); rate = fs; kL.design (fs); kR.design (fs); blockN = std::max (1, (int) std::lround (kBlockSec * fs)); }
        for (int i = 0; i < n; ++i)
        {
            const double l = kL.tick (L[i]);
            double e = l * l;
            if (R != nullptr) { const double r = kR.tick (R[i]); e += r * r; }
            acc += e;
            accPk = std::max (accPk, std::abs (inL[i]));
            if (inR != nullptr) accPk = std::max (accPk, std::abs (inR[i]));
            if (++accN < blockN) continue;
            last.push_back (acc / accN); lastPk.push_back (accPk);
            acc = 0.0; accPk = 0.0f; accN = 0;
            if ((int) last.size() > kMomBlocks) { last.erase (last.begin()); lastPk.erase (lastPk.begin()); }
            if ((int) last.size() < kMomBlocks) continue;
            double s = 0.0;
            float pk = 0.0f;
            for (size_t k = 0; k < last.size(); ++k) { s += last[k]; pk = std::max (pk, lastPk[k]); }
            mom.push_back ((float) lufs (s / kMomBlocks));
            peak.push_back (pk > 1e-7f ? 20.0f * std::log10 (pk) : -140.0f);
            if ((int) mom.size() > kRecent) { mom.erase (mom.begin()); peak.erase (peak.begin()); }
        }
    }
    // (les proves) L'entrada és el mateix so
    void feed (const float* L, const float* R, int n, double fs) { feed (L, R, L, R, n, fs); }
    struct Level
    {
        float lufs = -120.0f;                           // el volum quan sona (els últims 20 s)
        float playing = 0.0f;                           // la part dels últims 20 s que ha sonat (0..1)
    };
    // Amb el llindar de la porta del canal (dBFS de pic a l'entrada): un moment sona si el pic de l'entrada hi arriba
    Level level (float gateThr) const
    {
        Level v;
        double e = 0.0;
        int n = 0;
        for (size_t i = 0; i < mom.size(); ++i)
            if (peak[i] >= gateThr && mom[i] >= kFloor) { e += std::pow (10.0, (mom[i] + 0.691) / 10.0); ++n; }
        v.playing = (float) n / (float) kRecent;
        if (n > 0) v.lufs = (float) lufs (e / n);
        return v;
    }
    static double lufs (double meanSquare) { return -0.691 + 10.0 * std::log10 (std::max (meanSquare, 1e-14)); }

private:
    double rate = 0.0;
    KFilter kL, kR;
    int blockN = 4800, accN = 0;
    double acc = 0.0;
    float accPk = 0.0f;
    std::vector<double> last;                           // els últims blocs (l'energia mitjana de cadascun)
    std::vector<float> lastPk;                          // i el pic de l'entrada
    std::vector<float> mom, peak;                       // els moments dels últims 20 s (LUFS) i el pic de l'entrada (dBFS)
};

// Un canal per al pas: si es mescla (sona prou, no és en mute ni tancat), el seu volum (LUFS, abans del fader), el fader
// d'ara (dB), on ha d'anar respecte de la veu (dB, mixTarget), el retoc fet a mà (dB: es respecta), on era el fader
// (home: quan es va engegar, o on l'han deixat) i si l'acaben de moure a mà (rebase)
struct Chan { bool use = false; double lufs = 0.0, fader = 0.0, target = 0.0, offset = 0.0, home = 0.0; bool rebase = false; };
// on hauria d'anar cada fader (NaN: no es mescla), on va ara (els que no, on són), els retocs (els que s'han mogut,
// nous) i la referència que s'ha fet servir (NaN: cap canal es mescla)
struct Step { std::vector<double> want, next, offset; double k0 = std::nan (""); };
constexpr double kMinPlaying = 0.25;                     // un canal es mescla si ha sonat una quarta part dels últims 20 s
constexpr double kFaderLo = -60.0, kFaderHi = 10.0;

inline Step step (const std::vector<Chan>& c, double maxMove, double range = 6.0, double deadDb = 0.5, double fixedK = std::nan (""))
{
    Step s;
    s.want.assign (c.size(), std::nan (""));
    s.next.resize (c.size());
    s.offset.resize (c.size());
    for (size_t k = 0; k < c.size(); ++k) { s.next[k] = c[k].fader; s.offset[k] = c[k].offset; }
    // el fader que cada un voldria (sense els retocs a mà), i la constant que no canvia el volum de la mescla (amb els
    // que no s'acaben de moure a mà: aquests es queden on són, i hi aporten igual)
    double sum = 0.0;
    int n = 0, used = 0;
    for (const auto& x : c) if (x.use) { ++used; if (! x.rebase) { sum += (x.fader - x.offset) - (x.target - x.lufs); ++n; } }
    if (used == 0) return s;
    const double k0 = ! std::isnan (fixedK) ? fixedK : n > 0 ? sum / n : 0.0;
    if (! std::isnan (fixedK) || n > 0) s.k0 = k0;
    for (size_t k = 0; k < c.size(); ++k)
    {
        const auto& x = c[k];
        if (! x.use) continue;
        if (x.rebase) s.offset[k] = x.fader - (x.target - x.lufs + k0);
        const double want = std::clamp (std::clamp (x.target - x.lufs + k0 + s.offset[k], x.home - range, x.home + range), kFaderLo, kFaderHi);
        s.want[k] = want;
        const double err = want - x.fader;
        if (std::abs (err) < deadDb) continue;
        s.next[k] = x.fader + std::clamp (err, -maxMove, maxMove);
    }
    return s;
}

// La banda on s'entén la veu: 1-4 kHz (un passa-alt i un passa-baix de 2n ordre, Butterworth)
struct BandPass
{
    KFilter::Bq hp, lp;
    void design (double fs)
    {
        const double pi = 3.14159265358979323846, q = 0.7071067811865476;
        auto make = [&] (KFilter::Bq& b, double f, bool high)
        {
            const double w = 2.0 * pi * std::min (f, 0.45 * fs) / fs, al = std::sin (w) / (2.0 * q), cw = std::cos (w), a0 = 1.0 + al;
            b.b0 = (high ? (1.0 + cw) : (1.0 - cw)) / 2.0 / a0; b.b1 = (high ? -(1.0 + cw) : (1.0 - cw)) / a0; b.b2 = b.b0;
            b.a1 = -2.0 * cw / a0; b.a2 = (1.0 - al) / a0; b.z1 = b.z2 = 0.0;
        };
        make (hp, 1000.0, true); make (lp, 4000.0, false);
    }
    double tick (double x) { return lp.tick (hp.tick (x)); }
};
// La veu principal (la que no s'ha de tapar): la cantada i la parlada
inline bool isVoice (const std::string& key) { return key == "vox" || key == "speech"; }

class MixFit
{
public:
    static constexpr int kHist = 1 << 15;               // (mostres) el so de cada canal que es guarda (el retard fins al main)
    static constexpr int kSub = 1024;                    // (mostres) de cada vegada
    static constexpr double kBlockSec = 0.2;            // un bloc (una estimació)
    static constexpr int kKeep = 15;                    // les últimes estimacions de cada canal (la mediana)
    static constexpr double kFloorDb = -70.0;           // (LUFS del bloc) per sota, el canal no hi dona res
    static constexpr int kVoiceKeep = 25;               // les últimes estimacions de la veu dins la banda (5 s cantant)
    static constexpr int kSeg = 256;                    // (mostres) el pic de l'entrada d'una veu, a trossos

    // Un canal: el so d'abans del fader (R nullptr: mono), quantes mostres després arriba al main (delay; -1: no se
    // sap) i el fader d'ara (dB; NaN: en mute o tancat, no se'n treu el camí). Si és una veu principal (voice), també
    // la seva entrada (inL, inR: el que veu la porta) i el llindar de la porta (thr, dBFS): canta quan el pic hi arriba
    struct Src
    {
        int id = 0; const float* L = nullptr; const float* R = nullptr; int delay = -1; double fader = 0.0;
        bool voice = false; const float* inL = nullptr; const float* inR = nullptr; float thr = -40.0f;
    };
    void reset() { ch.clear(); rate = 0.0; t = 0; bN = 0; vEst.clear(); vBlocks = 0; }
    // Oblida el camí d'un canal (l'han canviat: un bus, un envio): es torna a mesurar
    void forget (int id) { if (auto it = ch.find (id); it != ch.end()) it->second.est.clear(); }
    // (un fil) n mostres de cada canal i del main (mL, mR: la seva entrada), totes del mateix moment. Els canals que no
    // hi són, fora
    void feed (const std::vector<Src>& src, const float* mL, const float* mR, int n, double fs)
    {
        if (fs != rate)
        {
            reset(); rate = fs;
            blockN = std::max (64, (int) std::lround (kBlockSec * fs));
            mkL.design (fs); mkR.design (fs); mvL.design (fs); mvR.design (fs);
            bL.assign ((size_t) blockN, 0.0f); bR.assign ((size_t) blockN, 0.0f);
            vbL.assign ((size_t) blockN, 0.0f); vbR.assign ((size_t) blockN, 0.0f);
        }
        for (auto it = ch.begin(); it != ch.end();)
            it = std::none_of (src.begin(), src.end(), [&] (const Src& x) { return x.id == it->first; }) ? ch.erase (it) : std::next (it);
        for (const auto& x : src)
        {
            auto [it, fresh] = ch.try_emplace (x.id);
            Ch& c = it->second;
            if (fresh || c.stereo != (x.R != nullptr))
            {
                c.kL.design (fs); c.kR.design (fs);
                c.hL.assign ((size_t) kHist, 0.0f);
                c.hR.assign (x.R != nullptr ? (size_t) kHist : 0, 0.0f);
                c.since = t; c.stereo = x.R != nullptr; c.est.clear(); c.voice = false;
            }
            if (x.voice != c.voice)                     // (una veu: el seu so a 1-4 kHz i el pic de l'entrada, des d'ara)
            {
                c.voice = x.voice;
                c.vL.assign (x.voice ? (size_t) kHist : 0, 0.0f);
                c.vR.assign (x.voice && c.stereo ? (size_t) kHist : 0, 0.0f);
                c.pk.assign (x.voice ? (size_t) (kHist / kSeg) : 0, 0.0f);
                c.bpL.design (fs); c.bpR.design (fs);
                c.vSince = t; c.seg = ~(uint64_t) 0;
            }
            c.delay = x.delay; c.fader = x.fader; c.thr = x.thr;
        }
        for (int o = 0; o < n; o += kSub)
        {
            const int m = std::min (kSub, n - o);
            for (const auto& x : src)
            {
                Ch& c = ch[x.id];
                for (int i = 0; i < m; ++i)
                {
                    const size_t k = (size_t) ((t + (uint64_t) i) & (uint64_t) (kHist - 1));
                    const double l = c.kL.tick (x.L[o + i]);
                    c.hL[k] = (float) l;
                    double r = 0.0;
                    if (c.stereo) c.hR[k] = (float) (r = c.kR.tick (x.R[o + i]));
                    if (! c.voice) continue;
                    c.vL[k] = (float) c.bpL.tick (l);
                    if (c.stereo) c.vR[k] = (float) c.bpR.tick (r);
                    const uint64_t sg = (t + (uint64_t) i) / (uint64_t) kSeg;
                    float& p = c.pk[(size_t) (sg % (uint64_t) c.pk.size())];
                    if (sg != c.seg) { c.seg = sg; p = 0.0f; }
                    if (x.inL != nullptr) p = std::max (p, std::abs (x.inL[o + i]));
                    if (x.inR != nullptr) p = std::max (p, std::abs (x.inR[o + i]));
                }
            }
            for (int i = 0; i < m; ++i)
            {
                const double l = mkL.tick (mL[o + i]), r = mkR.tick (mR[o + i]);
                bL[(size_t) bN] = (float) l; bR[(size_t) bN] = (float) r;
                vbL[(size_t) bN] = (float) mvL.tick (l); vbR[(size_t) bN] = (float) mvR.tick (r);
                ++t;
                if (++bN == blockN) { block (t, (uint64_t) (m - i - 1)); bN = 0; }
            }
        }
    }
    // El camí d'un canal fins al main (dB, sense el fader: la mediana de les últimes estimacions) i de quantes
    struct Path { double db = 0.0; int n = 0; };
    Path path (int id) const
    {
        Path p;
        auto it = ch.find (id);
        if (it == ch.end() || it->second.est.empty()) return p;
        std::vector<float> v (it->second.est.begin(), it->second.est.end());
        std::nth_element (v.begin(), v.begin() + (long) (v.size() / 2), v.end());
        p.db = v[v.size() / 2]; p.n = (int) v.size();
        return p;
    }

    // La veu dins la banda: quants dB està la veu principal per sobre de la resta del main a 1-4 kHz, mentre canta (la
    // mediana de les últimes estimacions; NaN: encara no), de quantes, i quants blocs se n'han fet des del principi (si
    // n'hi ha de nous, ha cantat)
    struct Voice { double db = std::nan (""); int n = 0; uint64_t blocks = 0; };
    Voice voice() const
    {
        Voice v;
        v.blocks = vBlocks; v.n = (int) vEst.size();
        if (vEst.empty()) return v;
        std::vector<float> x (vEst.begin(), vEst.end());
        std::nth_element (x.begin(), x.begin() + (long) (x.size() / 2), x.end());
        v.db = x[x.size() / 2];
        return v;
    }

    // (les proves) Resol G a = c (G simètrica, n x n): Cholesky amb un pèl de cresta (els canals gairebé iguals). false: no
    static bool solve (std::vector<double> G, std::vector<double> c, std::vector<double>& a, int n)
    {
        for (int i = 0; i < n; ++i) G[(size_t) (i * n + i)] *= 1.0 + 1e-6;
        for (int j = 0; j < n; ++j)
        {
            double d = G[(size_t) (j * n + j)];
            for (int k = 0; k < j; ++k) d -= G[(size_t) (j * n + k)] * G[(size_t) (j * n + k)];
            if (! (d > 0.0)) return false;
            d = std::sqrt (d);
            G[(size_t) (j * n + j)] = d;
            for (int i = j + 1; i < n; ++i)
            {
                double s = G[(size_t) (i * n + j)];
                for (int k = 0; k < j; ++k) s -= G[(size_t) (i * n + k)] * G[(size_t) (j * n + k)];
                G[(size_t) (i * n + j)] = s / d;
            }
        }
        for (int i = 0; i < n; ++i) { double s = c[(size_t) i]; for (int k = 0; k < i; ++k) s -= G[(size_t) (i * n + k)] * c[(size_t) k]; c[(size_t) i] = s / G[(size_t) (i * n + i)]; }
        for (int i = n - 1; i >= 0; --i) { double s = c[(size_t) i]; for (int k = i + 1; k < n; ++k) s -= G[(size_t) (k * n + i)] * c[(size_t) k]; c[(size_t) i] = s / G[(size_t) (i * n + i)]; }
        a = std::move (c);
        return true;
    }

private:
    struct Ch
    {
        KFilter kL, kR;
        std::vector<float> hL, hR;                      // el so (ponderat K), kHist mostres en anell
        uint64_t since = 0;                             // la primera mostra que s'hi ha guardat
        bool stereo = false;
        int delay = -1;
        double fader = 0.0;
        std::deque<float> est;                          // les últimes estimacions del camí (dB)
        bool voice = false;                             // una veu principal: el seu so a 1-4 kHz (vL, vR, des de vSince)
        BandPass bpL, bpR;                              // i el pic de l'entrada a trossos de kSeg (pk; seg, el d'ara)
        std::vector<float> vL, vR, pk;
        uint64_t vSince = 0, seg = 0;
        float thr = -40.0f;
    };
    std::map<int, Ch> ch;
    double rate = 0.0;
    int blockN = 9600, bN = 0;
    uint64_t t = 0;                                     // les mostres del main que s'han donat
    KFilter mkL, mkR;
    std::vector<float> bL, bR;                          // el bloc del main (ponderat K)
    BandPass mvL, mvR;
    std::vector<float> vbL, vbR;                        // i a 1-4 kHz
    std::vector<float> rows, vsum;                      // (block) el so de cada canal, alineat; la veu al main
    std::vector<double> G, c, a;
    std::deque<float> vEst;                             // les últimes estimacions de la veu dins la banda (dB)
    uint64_t vBlocks = 0;

    static double dot (const float* x, const float* y, int n)
    {
        float s[8] = {};
        int i = 0;
        for (; i + 8 <= n; i += 8) for (int k = 0; k < 8; ++k) s[k] += x[i + k] * y[i + k];
        double r = 0.0;
        for (float v : s) r += v;
        for (; i < n; ++i) r += (double) x[i] * y[i];
        return r;
    }
    // Un bloc acabat (el main fins a la mostra end; de cada canal, ja n'hi ha ahead més): el guany de tots
    void block (uint64_t end, uint64_t ahead)
    {
        const uint64_t start = end - (uint64_t) blockN;
        struct Row { Ch* c; int l, r; double eL, eR; };    // (r: la fila del costat dret; mono, la mateixa)
        std::vector<Row> rs;
        rows.resize ((size_t) blockN * 2 * ch.size());
        int nr = 0;
        for (auto& [id, cc] : ch)
        {
            Ch& c = cc;
            const int d = c.delay;
            if (d < 0 || (uint64_t) d > start || start - (uint64_t) d < c.since || (uint64_t) d + (uint64_t) blockN + ahead > (uint64_t) kHist) continue;
            Row w { &c, nr, nr, 0.0, 0.0 };
            for (int side = 0; side < (c.stereo ? 2 : 1); ++side)
            {
                const auto& h = side == 0 ? c.hL : c.hR;
                float* dst = rows.data() + (size_t) nr * (size_t) blockN;
                for (int k = 0; k < blockN; ++k) dst[k] = h[(size_t) ((start - (uint64_t) d + (uint64_t) k) & (uint64_t) (kHist - 1))];
                (side == 0 ? w.eL : w.eR) = dot (dst, dst, blockN);
                if (side == 1) w.r = nr;
                ++nr;
            }
            if (! c.stereo) w.eR = w.eL;
            if (w.eL + (c.stereo ? w.eR : 0.0) <= 1e-12 * blockN) continue;                 // (no hi ha res: fora)
            rs.push_back (w);
        }
        if (rs.empty()) return;
        const int n = (int) rs.size();
        std::vector<double> gain2 ((size_t) n, 0.0);    // la suma dels dos costats: el guany al quadrat de cada canal
        std::vector<double> eSide ((size_t) n * 2, 0.0), aSide ((size_t) n * 2, 0.0);
        for (int side = 0; side < 2; ++side)
        {
            const float* m = side == 0 ? bL.data() : bR.data();
            auto row = [&] (int i) { return rows.data() + (size_t) (side == 0 ? rs[(size_t) i].l : rs[(size_t) i].r) * (size_t) blockN; };
            if (side == 0) G.assign ((size_t) (n * n), 0.0);   // (a la dreta, el que és de dos canals mono ja hi és: la mateixa fila)
            c.assign ((size_t) n, 0.0);
            for (int i = 0; i < n; ++i)
            {
                c[(size_t) i] = dot (row (i), m, blockN);
                for (int j = 0; j <= i; ++j)
                {
                    const bool same = side == 1 && rs[(size_t) i].l == rs[(size_t) i].r && rs[(size_t) j].l == rs[(size_t) j].r;
                    if (! same)
                        G[(size_t) (i * n + j)] = G[(size_t) (j * n + i)] = i == j ? (side == 0 ? rs[(size_t) i].eL : rs[(size_t) i].eR) : dot (row (i), row (j), blockN);
                }
            }
            if (! solve (G, c, a, n)) return;
            for (int i = 0; i < n; ++i)
            {
                gain2[(size_t) i] += a[(size_t) i] * a[(size_t) i] * (side == 0 ? rs[(size_t) i].eL : rs[(size_t) i].eR);
                eSide[(size_t) (2 * i + side)] = side == 0 ? rs[(size_t) i].eL : rs[(size_t) i].eR;
                aSide[(size_t) (2 * i + side)] = a[(size_t) i];
            }
        }
        const double floorE = std::pow (10.0, (kFloorDb + 0.691) / 10.0) * blockN;
        for (int i = 0; i < n; ++i)
        {
            Ch& cc = *rs[(size_t) i].c;
            if (std::isnan (cc.fader)) continue;
            const double pre = cc.stereo ? eSide[(size_t) (2 * i)] + eSide[(size_t) (2 * i + 1)] : eSide[(size_t) (2 * i)];
            if (pre < floorE) continue;
            const double db = 10.0 * std::log10 (std::max (gain2[(size_t) i], 1e-30) / pre) - cc.fader;
            cc.est.push_back ((float) std::clamp (db, -150.0, 40.0));
            if ((int) cc.est.size() > kKeep) cc.est.pop_front();
        }
        // la veu dins la banda: les veus que canten en aquest bloc (amb el guany que s'ha trobat), a 1-4 kHz, contra la
        // resta del main (el que no és d'elles)
        std::vector<int> vs;
        for (int i = 0; i < n; ++i)
        {
            const Ch& cc = *rs[(size_t) i].c;
            const uint64_t d = (uint64_t) cc.delay;
            if (! cc.voice || std::isnan (cc.fader) || start - d < cc.vSince) continue;
            float p = 0.0f;
            for (uint64_t sg = (start - d) / (uint64_t) kSeg; sg <= (end - 1 - d) / (uint64_t) kSeg; ++sg) p = std::max (p, cc.pk[(size_t) (sg % (uint64_t) cc.pk.size())]);
            if (p > 0.0f && 20.0 * std::log10 (p) >= cc.thr) vs.push_back (i);
        }
        if (vs.empty()) return;
        double ev = 0.0, er = 0.0;
        vsum.resize ((size_t) blockN);
        for (int side = 0; side < 2; ++side)
        {
            std::fill (vsum.begin(), vsum.end(), 0.0f);
            for (int i : vs)
            {
                const Ch& cc = *rs[(size_t) i].c;
                const auto& h = side == 1 && cc.stereo ? cc.vR : cc.vL;
                const float g = (float) aSide[(size_t) (2 * i + side)];
                const uint64_t from = start - (uint64_t) cc.delay;
                for (int k = 0; k < blockN; ++k) vsum[(size_t) k] += g * h[(size_t) ((from + (uint64_t) k) & (uint64_t) (kHist - 1))];
            }
            const float* m = side == 0 ? vbL.data() : vbR.data();
            for (int k = 0; k < blockN; ++k) { const double v = vsum[(size_t) k], r = m[k] - v; ev += v * v; er += r * r; }
        }
        if (ev <= 1e-20) return;
        vEst.push_back ((float) std::clamp (10.0 * std::log10 (ev / std::max (er, 1e-20)), -60.0, 60.0));
        if ((int) vEst.size() > kVoiceKeep) vEst.pop_front();
        ++vBlocks;
    }
};

} // namespace mixer::automix
