// WingCombinator.h - C5-COMBINATOR de la WING: compressor de 5 bandes (manual de la WING, 11.2).
//
// El senyal es parteix en 5 bandes amb filtres Linkwitz-Riley (12 o 48 dB/oct, "slope"). Cada banda té el seu
// compressor (llindar = el general + el de la banda, la mateixa relació, atac i release), el seu guany, bypass
// (sense compressió), solo i amplada (WIDTH: mou els límits de la banda cap enfora o cap endins).
// SBC (Spectrum Balance Control): guany automàtic per banda perquè les 5 quedin igualades.
//
// Repartiment de les bandes (mesurat a WING Edit 1.3): amb el WIDTH igual a totes, els límits són 80, 200, 1200 i
// 5000 Hz. El WIDTH és relatiu: l'espectre (de kLowHz a kHighHz, en octaves) es reparteix entre les 5 bandes segons
// un pes per banda. Amb totes les bandes al mateix valor, el repartiment és el mateix que a 0.
//   pes = part per defecte (octaves) * f(W - mitjana dels 5 WIDTH),  f = kGrow^(x/50) si x >= 0, kShrink^(x/50) si x < 0
// Ajustat a 4 mesures de WING Edit (WING -> aquí): banda 2 a +50 i la resta a -50: 30-4000 -> 31-3540 Hz;
// banda 2 a -50 i la resta a +50: 110-130 -> 92-131 Hz; banda 2 a -50: 100-175 -> 87-154 Hz;
// banda 4 a +50: 400-7500 -> 332-9550 Hz.
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>

namespace wing {

struct CmbCfg
{
    float thr = 0.0f, gain = 0.0f, ratio = 2.5f, attMs = 1.0f, relMs = 500.0f;
    bool autoRel = true, sbcOn = true;
    float sbcSpeed = 5.0f;
    bool steep = true;                            // 48 dB/oct (si no, 12)
    float mix = 1.0f;
    std::array<float, 5> bThr {}, bGain {}, bWidth {};
    std::array<bool, 5> bByp {};
    int solo = 0;                                 // 0 = cap; 1..5 = la banda
};

constexpr float kXover[4] = { 80.0f, 200.0f, 1200.0f, 5000.0f };   // límits entre bandes amb el WIDTH igual a totes
constexpr float kLowHz = 13.3f, kHighHz = 48340.0f;                // extrems (virtuals) de l'espectre que es reparteix
constexpr float kGrow = 4.124f, kShrink = 1.339f;

// Límits entre bandes amb les amplades de cada banda
inline std::array<float, 4> cmbCrossovers (const std::array<float, 5>& width)
{
    float edges[6] = { std::log2 (kLowHz), 0, 0, 0, 0, std::log2 (kHighHz) };
    for (int k = 0; k < 4; ++k) edges[k + 1] = std::log2 (kXover[k]);
    float mean = 0.0f;
    for (int b = 0; b < 5; ++b) mean += std::clamp (width[(size_t) b], -50.0f, 50.0f) / 5.0f;
    float w[5], total = 0.0f;
    for (int b = 0; b < 5; ++b)
    {
        const float wd = (std::clamp (width[(size_t) b], -50.0f, 50.0f) - mean) / 50.0f;
        w[b] = (edges[b + 1] - edges[b]) * std::pow (wd >= 0 ? kGrow : kShrink, wd);
        total += w[b];
    }
    std::array<float, 4> x {};
    float acc = 0.0f;
    for (int k = 0; k < 4; ++k)
    {
        acc += w[k];
        x[(size_t) k] = std::clamp (std::pow (2.0f, edges[0] + (edges[5] - edges[0]) * acc / total), 20.0f, 19000.0f);
    }
    return x;
}

class Combinator5
{
public:
    // Mesuradors per a la pantalla: nivell (pic) i reducció de guany (dB) de cada banda
    std::array<float, 5> bandLevel {}, bandGr {};
    float grDb = 0.0f;

    void prepare (double sampleRate) { fs = sampleRate > 0 ? sampleRate : 48000.0; reset(); }

    void configure (const CmbCfg& c)
    {
        cfg = c;
        const auto x = cmbCrossovers (c.bWidth);
        for (int k = 0; k < 4; ++k)
            for (int ch = 0; ch < 2; ++ch)
            {
                xo[k][ch].set (x[(size_t) k], fs, c.steep);
                for (int a = 0; a < 4; ++a) ap[k][a][ch].set (x[(size_t) k], fs, c.steep);
        for (int b = 0; b < 5; ++b) bandGain[(size_t) b] = std::pow (10.0f, (c.gain + c.bGain[(size_t) b]) / 20.0f);
            }
        static const float ratios[14] = { 1.1f, 1.2f, 1.3f, 1.5f, 1.7f, 2, 2.5f, 3, 3.5f, 4, 5, 7, 10, 50 };
        (void) ratios;
        att = coef (std::max (0.05f, c.attMs));
        rel = coef (std::max (5.0f, c.relMs));
        relFast = coef (std::max (5.0f, c.relMs * 0.15f));
        sbcCoef = coef (200.0f + (10.0f - std::clamp (c.sbcSpeed, 0.0f, 10.0f)) * 400.0f);
    }

    void reset()
    {
        for (auto& k : xo) for (auto& c : k) c.reset();
        for (auto& k : ap) for (auto& a : k) for (auto& c : a) c.reset();
        env.fill (0.0f); slowEnv.fill (0.0f); sbcGain.fill (0.0f);
    }

    void process (float* L, float* R, int n)
    {
        std::array<float, 5> lvl {}, minG; minG.fill (1.0f);
        for (int i = 0; i < n; ++i)
        {
            float band[5][2];
            split (L[i], 0, band, 0);
            split (R[i], 1, band, 1);
            float outL = 0.0f, outR = 0.0f;
            for (int b = 0; b < 5; ++b)
            {
                const float det = std::max (std::abs (band[b][0]), std::abs (band[b][1]));
                lvl[(size_t) b] = std::max (lvl[(size_t) b], det);
                // detector de pic amb atac i release (release automàtic: més ràpid en els transitoris)
                float& e = env[(size_t) b];
                const float r = cfg.autoRel && det < e * 0.5f ? relFast : rel;
                e = det > e ? det + (e - det) * att : det + (e - det) * r;
                float g = 1.0f;
                if (! cfg.bByp[(size_t) b])
                {
                    const float lv = 20.0f * std::log10 (std::max (1e-9f, e));
                    const float thr = cfg.thr + cfg.bThr[(size_t) b], over = lv - thr, knee = 6.0f;
                    const float slope = 1.0f / std::max (1.0f, cfg.ratio) - 1.0f;
                    float red = over > knee / 2 ? slope * over : (over > -knee / 2 ? slope * (over + knee / 2) * (over + knee / 2) / (2 * knee) : 0.0f);
                    if (cfg.sbcOn)                               // SBC: torna una part del que s'ha comprimit, lentament
                    {
                        float& s = sbcGain[(size_t) b];
                        s = -red * 0.5f + (s + red * 0.5f) * sbcCoef;
                        red += s;
                    }
                    g = std::pow (10.0f, red / 20.0f);
                    minG[(size_t) b] = std::min (minG[(size_t) b], g);
                }
                const float bg = bandGain[(size_t) b] * g;
                if (cfg.solo != 0 && cfg.solo != b + 1) continue;
                outL += band[b][0] * bg;
                outR += band[b][1] * bg;
            }
            L[i] += (outL - L[i]) * cfg.mix;
            R[i] += (outR - R[i]) * cfg.mix;
        }
        float worst = 0.0f;
        for (int b = 0; b < 5; ++b)
        {
            bandLevel[(size_t) b] = lvl[(size_t) b];
            bandGr[(size_t) b] = -20.0f * std::log10 (std::max (1e-6f, minG[(size_t) b]));
            worst = std::max (worst, bandGr[(size_t) b]);
        }
        grDb = worst;
    }

private:
    // Biquad simple (forma directa transposada)
    struct BQ
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        void reset() { z1 = z2 = 0; }
        void setLP (double f, double fs, double q)
        {
            const double w = 2 * 3.14159265358979 * f / fs, cw = std::cos (w), al = std::sin (w) / (2 * q), a0 = 1 + al;
            b0 = (1 - cw) / 2 / a0; b1 = (1 - cw) / a0; b2 = b0; a1 = -2 * cw / a0; a2 = (1 - al) / a0;
        }
        void setHP (double f, double fs, double q)
        {
            const double w = 2 * 3.14159265358979 * f / fs, cw = std::cos (w), al = std::sin (w) / (2 * q), a0 = 1 + al;
            b0 = (1 + cw) / 2 / a0; b1 = -(1 + cw) / a0; b2 = b0; a1 = -2 * cw / a0; a2 = (1 - al) / a0;
        }
        float process (float x)
        {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return (float) y;
        }
    };

    // Passa-tot d'un creuament: LP + HP (amb la polaritat del creuament). És el passa-tot de Butterworth de l'ordre de la
    // meitat: LR8 -> dos de 2n ordre (Q 0,5412 i 1,3066); LR2 (HP invertit) -> un de 1r ordre. La mateixa resposta que
    // passar pel creuament sencer i sumar (8 biquads), amb 2 o 1.
    struct Allpass
    {
        BQ s[2];
        int stages = 1;
        void set (double f, double fs, bool steep)
        {
            const double w = 2 * 3.14159265358979 * f / fs;
            if (steep)
            {
                static const double q4[2] = { 0.54119610, 1.30656296 };
                stages = 2;
                for (int k = 0; k < 2; ++k)
                {
                    const double cw = std::cos (w), al = std::sin (w) / (2 * q4[k]), a0 = 1 + al;
                    s[k].b0 = (1 - al) / a0; s[k].b1 = -2 * cw / a0; s[k].b2 = 1.0;
                    s[k].a1 = -2 * cw / a0;  s[k].a2 = (1 - al) / a0;
                }
            }
            else
            {
                // (1 - s/w0) / (1 + s/w0), bilineal amb la freqüència prèvia
                const double t = std::tan (w / 2), c = (t - 1) / (t + 1);
                stages = 1;
                s[0].b0 = c; s[0].b1 = 1.0; s[0].b2 = 0.0; s[0].a1 = c; s[0].a2 = 0.0;
            }
        }
        void reset() { for (auto& b : s) b.reset(); }
        float allpass (float x) { for (int k = 0; k < stages; ++k) x = s[k].process (x); return x; }
    };

    // Creuament Linkwitz-Riley: LR2 (12 dB/oct: un biquad Q 0.5) o LR8 (48 dB/oct: dos Butterworth de 4t ordre)
    struct Xover
    {
        BQ lp[4], hp[4];
        int stages = 1;
        bool invertHp = true;
        void set (double f, double fs, bool steep)
        {
            if (steep)
            {
                static const double q4[2] = { 0.54119610, 1.30656296 };
                stages = 4;
                for (int k = 0; k < 4; ++k) { lp[k].setLP (f, fs, q4[k % 2]); hp[k].setHP (f, fs, q4[k % 2]); }
                invertHp = false;
            }
            else { stages = 1; lp[0].setLP (f, fs, 0.5); hp[0].setHP (f, fs, 0.5); invertHp = true; }
        }
        void reset() { for (auto& b : lp) b.reset(); for (auto& b : hp) b.reset(); }
        void process (float x, float& lo, float& hi)
        {
            lo = x; hi = x;
            for (int k = 0; k < stages; ++k) { lo = lp[k].process (lo); hi = hp[k].process (hi); }
            if (invertHp) hi = -hi;
        }
        float allpass (float x) { float lo, hi; process (x, lo, hi); return lo + hi; }
    };

    // Banda 1 = LP(f1); la resta es torna a partir. Per mantenir la fase igualada, cada banda baixa passa
    // també pels passa-tot dels creuaments de més amunt.
    void split (float x, int ch, float band[5][2], int side)
    {
        float lo, hi = x;
        for (int k = 0; k < 4; ++k)
        {
            xo[k][ch].process (hi, lo, hi);
            float y = lo;
            for (int a = k + 1; a < 4; ++a) y = ap[a][k][ch].allpass (y);
            band[k][side] = y;
        }
        band[4][side] = hi;
    }

    float coef (float ms) const { return std::exp (-1.0f / (0.001f * ms * (float) fs)); }

    double fs = 48000.0;
    CmbCfg cfg;
    Xover xo[4][2];
    Allpass ap[4][4][2];                      // ap[creuament][banda][canal]
    std::array<float, 5> bandGain {};         // GAIN + el guany de cada banda (lineal)
    std::array<float, 5> env {}, slowEnv {}, sbcGain {};
    float att = 0.0f, rel = 0.0f, relFast = 0.0f, sbcCoef = 0.0f;
};

} // namespace wing
