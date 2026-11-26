// Psa1Circuit.h - Tech 21 SansAmp PSA-1 a partir de l'esquema: la PSA-1 (circuit) (PSA1-C, amb els valors de l'esquema)
// i el RACKAMP de la WING (amb els valors ajustats amb l'AP SansAmp Rack). Els dos jocs de valors: Psa1Values.h.
//
// Esquema: traçat per av500, redibuixat per DimebuGG (el camí d'àudio analògic). Traducció de sansamp_psa1.py (David,
// 25-11-2026), com el 1176 (circuit) és la de fet_rack_d.py:
//   - cada etapa d'amplificador operacional és la seva netlist (resistències, condensadors, amplificadors operacionals
//     ideals i, com a molt, un parell de díodes a la realimentació);
//   - els condensadors es discretitzen amb la regla trapezoidal (bilineal) i l'etapa queda en espai d'estats (mètode
//     DK: x[n+1] = A·x + B·u + Cn·i, v = D·x + E·u + K·i, i = f(v));
//   - les etapes amb díodes (PRE-AMP, BUZZ, PUNCH) resolen el corrent del díode amb Newton a cada mostra;
//   - els TLC2272 a ±5 V (CRUNCH, DRIVE i els filtres de caixa) i els TL072 a ±15 V retallen als rails;
//   - tot a >= 176,4 kHz (4x a 44,1 i 48 kHz), amb filtres de canvi de freqüència de 128 punts (com el 1176).
//
// Cadena: IN (U1b) -> PRE-AMP (U2a, díodes) -> BUZZ (U2b, díodes) -> PUNCH (U3a, díodes) -> CRUNCH (U9a) -> DRIVE (U9b)
//         -> caixa (U10a, U10b) -> LOW / HIGH (U3b) -> LEVEL (U4a) -> post-filtre (U4b) -> sortida (U5a, U5b)
//
// Amb els valors de l'esquema (psa1::schematic) és el fitxer de Python tal com és: els controls van al DS1267 en lineal,
// a 256 passos. Diferències amb el Python (cap no canvia el so de manera apreciable): els filtres de canvi de freqüència
// (Kaiser de 128 punts en lloc dels de resample_poly) i, quan els díodes no condueixen (|K·i| < 0,1 µV), v = p sense
// Newton.
//
// Sense JUCE i sense memòria nova: configure() (que es pot cridar des del fil d'àudio) i process() fan servir taules
// fixes.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include "Psa1Values.h"

namespace fxkit::circuit {

// ---- Una etapa: la netlist i el mètode DK ---------------------------------------------------------------------------
class DkStage
{
public:
    static constexpr int kN = 24, kR = 24, kC = 8, kOp = 2, kM = kN + 1 + kOp;
    static constexpr double kRWiper = 400.0, kRMin = 1.0;     // DS1267: el cursor (típic); resistència mínima

    // ---- La netlist (es torna a fer a cada configure) ----
    void clear() { nn = 0; nr = 0; ncap = 0; nop = 0; da = db = -2; rail = 0.0; node ("in"); }
    int node (const char* name)
    {
        if (std::strcmp (name, "gnd") == 0) return -1;
        for (int i = 0; i < nn; ++i) if (names[(size_t) i] != nullptr && std::strcmp (names[(size_t) i], name) == 0) return i;
        names[(size_t) nn] = name;
        return nn++;
    }
    int anon() { names[(size_t) nn] = nullptr; return nn++; }   // (el cursor d'un potenciòmetre)
    void r (int a, int b, double v) { R[(size_t) nr++] = { a, b, std::max (v, kRMin) }; }
    void r (const char* a, const char* b, double v) { r (node (a), node (b), v); }
    void c (const char* a, const char* b, double v) { C[(size_t) ncap++] = { node (a), node (b), v }; }
    void opamp (const char* plus, const char* minus, const char* out) { O[(size_t) nop++] = { node (plus), node (minus), node (out) }; }
    // pos = fracció de la pista entre a i el cursor (0: el cursor a a)
    void pot (const char* a, const char* w, const char* b, double total, double pos)
    {
        const int ia = node (a), iw = node (w), ib = node (b), wi = anon();
        r (ia, wi, total * pos);
        r (wi, ib, total * (1.0 - pos));
        r (wi, iw, kRWiper);
    }
    void diode (const char* a, const char* b) { da = node (a); db = node (b); }
    void out (const char* o) { outN = node (o); }
    void setRail (double v) { rail = v; }

    // ---- Les matrius DK a la freqüència fs (sense memòria nova) ----
    void design (double fs)
    {
        const int N = nn, M = N + 1 + nop, jv = N;
        double S[kM][2 * kM] {};
        auto stamp = [&] (int a, int b, double g)
        {
            if (a >= 0) S[a][a] += g;
            if (b >= 0) S[b][b] += g;
            if (a >= 0 && b >= 0) { S[a][b] -= g; S[b][a] -= g; }
        };
        for (int k = 0; k < nr; ++k) stamp (R[(size_t) k].a, R[(size_t) k].b, 1.0 / R[(size_t) k].v);
        const double T = 1.0 / fs;
        double Gx[kC] {};
        for (int k = 0; k < ncap; ++k) { Gx[k] = 2.0 * C[(size_t) k].v / T; stamp (C[(size_t) k].a, C[(size_t) k].b, Gx[k]); }
        const int in = 0;                                         // ("in" és el primer node)
        S[in][jv] += 1.0; S[jv][in] += 1.0;
        for (int k = 0; k < nop; ++k)
        {
            const int j = N + 1 + k;
            const auto& o = O[(size_t) k];
            S[o.o][j] += 1.0;
            if (o.p >= 0) S[j][o.p] += 1.0;
            if (o.m >= 0) S[j][o.m] -= 1.0;
        }
        // inversa (Gauss-Jordan amb pivot parcial)
        for (int i = 0; i < M; ++i) for (int j = 0; j < M; ++j) S[i][M + j] = i == j ? 1.0 : 0.0;
        for (int col = 0; col < M; ++col)
        {
            int p = col;
            for (int i = col + 1; i < M; ++i) if (std::abs (S[i][col]) > std::abs (S[p][col])) p = i;
            if (p != col) for (int j = 0; j < 2 * M; ++j) std::swap (S[p][j], S[col][j]);
            const double d = S[col][col];
            if (std::abs (d) < 1e-300) continue;
            for (int j = 0; j < 2 * M; ++j) S[col][j] /= d;
            for (int i = 0; i < M; ++i)
            {
                if (i == col || S[i][col] == 0.0) continue;
                const double f = S[i][col];
                for (int j = 0; j < 2 * M; ++j) S[i][j] -= f * S[col][j];
            }
        }
        auto s = [&] (int i, int j) { return i < 0 || j < 0 ? 0.0 : S[i][M + j]; };
        auto two = [&] (int a, int b, int c2, int d) { return s (a, c2) - s (a, d) - s (b, c2) + s (b, d); };   // (e_a - e_b)' Si (e_c - e_d)
        n = ncap;
        for (int k = 0; k < n; ++k)
        {
            const auto& ck = C[(size_t) k];
            for (int l = 0; l < n; ++l) A[k][l] = 2.0 * Gx[k] * two (ck.a, ck.b, C[(size_t) l].a, C[(size_t) l].b) - (k == l ? 1.0 : 0.0);
            B[k] = 2.0 * Gx[k] * (s (ck.a, jv) - s (ck.b, jv));
            Co[k] = s (outN, C[(size_t) k].a) - s (outN, C[(size_t) k].b);
        }
        Do = s (outN, jv);
        nonlinear = da != -2;
        if (nonlinear)
        {
            for (int k = 0; k < n; ++k)
            {
                const auto& ck = C[(size_t) k];
                Cn[k] = 2.0 * Gx[k] * -two (ck.a, ck.b, da, db);
                Dd[k] = two (da, db, ck.a, ck.b);
            }
            E = s (da, jv) - s (db, jv);
            K = -two (da, db, da, db);
            Fo = -(s (outN, da) - s (outN, db));
        }
    }
    // Per sota d'on els díodes condueixen (|K·i| < 0,1 µV), la solució és v = p i el corrent, zero: sense Newton
    void diodeLimit (double I0, double Vk) { vSafe = nonlinear ? Vk * std::asinh (1e-7 / (2.0 * I0 * std::max (std::abs (K), 1e-30))) : 0.0; }
    void reset() { std::fill (std::begin (x), std::end (x), 0.0); v = 0.0; }

    // Una mostra. I0, Vk: el parell de díodes (i = 2·I0·sinh (v / Vk))
    inline double run (double u, double I0, double Vk)
    {
        double y = Do * u, cur = 0.0;
        if (nonlinear)
        {
            double p = E * u;
            for (int i = 0; i < n; ++i) p += Dd[i] * x[i];
            if (std::abs (p) < vSafe) { v = p; goto linear; }
            // g(v) = p + K·f(v) - v = 0: Newton amb el resultat sempre entre 0 i p
            double lo = p < 0.0 ? p : 0.0, hi = p < 0.0 ? 0.0 : p;
            if (v < lo || v > hi) v = 0.5 * (lo + hi);
            for (int it = 0; it < 60; ++it)
            {
                double df;
                cur = f (v, I0, Vk, df);
                const double g = p + K * cur - v;
                if (g > 0.0) lo = v; else hi = v;
                double vn = v - g / (K * df - 1.0);
                if (! (vn >= lo && vn <= hi)) vn = 0.5 * (lo + hi);  // (amb les vores: sense conduir, la solució és p mateix)
                if (std::abs (vn - v) < 1e-10) { v = vn; break; }
                v = vn;
            }
            double df;
            cur = f (v, I0, Vk, df);
            y += Fo * cur;
        }
    linear:
        for (int i = 0; i < n; ++i) y += Co[i] * x[i];
        double xn[kC];
        for (int i = 0; i < n; ++i)
        {
            double a = B[i] * u + (nonlinear ? Cn[i] * cur : 0.0);
            for (int j = 0; j < n; ++j) a += A[i][j] * x[j];
            xn[i] = a;
        }
        for (int i = 0; i < n; ++i) x[i] = xn[i];
        if (rail > 0.0)                                            // els rails de l'amplificador operacional (retall dur i suau)
        {
            const double q = (y / rail) * (y / rail), q8 = (q * q) * (q * q);
            y /= std::sqrt (std::sqrt (std::sqrt (1.0 + q8)));
        }
        return y;
    }

private:
    static inline double f (double vv, double I0, double Vk, double& df)
    {
        const double a = std::clamp (vv / Vk, -700.0, 700.0), e = std::exp (a), ei = 1.0 / e;
        df = I0 * (e + ei) / Vk;
        return I0 * (e - ei);
    }
    struct Rr { int a, b; double v; };
    struct Cc { int a, b; double v; };
    struct Oo { int p, m, o; };
    std::array<const char*, kN> names {};
    std::array<Rr, kR> R {};
    std::array<Cc, kC> C {};
    std::array<Oo, kOp> O {};
    int nn = 0, nr = 0, ncap = 0, nop = 0, da = -2, db = -2, outN = 0, n = 0;
    bool nonlinear = false;
    double rail = 0.0;
    double A[kC][kC] {}, B[kC] {}, Co[kC] {}, Do = 0.0, Cn[kC] {}, Dd[kC] {}, E = 0.0, K = 0.0, Fo = 0.0;
    double x[kC] {}, v = 0.0, vSafe = 0.0;
};

// ---- La PSA-1 ---------------------------------------------------------------------------------------------------------
class Psa1Circuit
{
public:
    // Els controls, de 0 a 10 (5 = a les 12); cab = false: les dues etapes de caixa passen sense filtrar (el CABINET del
    // RACKAMP; la PSA-1 no en té)
    struct Knobs
    {
        double pre = 5, buzz = 5, punch = 5, crunch = 5, drive = 5, low = 5, high = 5, level = 5;
        bool cab = true;
        bool operator== (const Knobs& o) const
        {
            return pre == o.pre && buzz == o.buzz && punch == o.punch && crunch == o.crunch && drive == o.drive && low == o.low
                   && high == o.high && level == o.level && cab == o.cab;
        }
    };
    static constexpr int kTaps = 128, kMaxOs = 4;

    // (es pot cridar al fil d'àudio: sense memòria nova) Una freqüència nova reinicia l'estat. v: el joc de valors
    // (psa1::schematic() o psa1::rackAmp()), que ha de viure tant com el circuit
    void configure (const Knobs& k, double fs, const Psa1Values& v = psa1::schematic())
    {
        const bool newRate = fs != rate;
        rate = fs;
        vals = &v;
        os = oversampling (fs);
        knobs = k;
        build (k);
        for (auto& ch : st)
            for (int s = 0; s < kStages; ++s)
            {
                ch.stage[s].design (s <= kLastFast ? fs * os : fs);      // (vegeu runChannel)
                ch.stage[s].diodeLimit (psa1::kDiodeI0, psa1::kDiodeVk);
            }
        if (newRate) { designFir(); reset(); }
    }
    void reset()
    {
        for (auto& ch : st)
        {
            for (auto& s : ch.stage) s.reset();
            ch.xin.fill (0.0); ch.yo.fill (0.0); ch.xpos = ch.ypos = 0;
        }
    }
    // El retard dels filtres de canvi de freqüència (mostres a fs)
    static int oversampling (double fs) { return std::clamp ((int) std::ceil (176400.0 / fs - 1e-9), 1, kMaxOs); }
    static int latencyFor (double fs) { const int o = oversampling (fs); return o > 1 ? (kTaps - 1) / o : 0; }
    int latency() const { return latencyFor (rate); }
    const Knobs& current() const { return knobs; }

    // En el lloc; R = nullptr: mono
    void process (float* L, float* R, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            L[i] = (float) runChannel (st[0], L[i]);
            if (R != nullptr) R[i] = (float) runChannel (st[1], R[i]);
        }
    }

private:
    static constexpr int kStages = 12;
    enum { sInput, sPre, sBuzz, sPunch, sCrunch, sDrive, sCab1, sCab2, sTone, sLevel, sPost, sOut };
    static constexpr int kLastFast = sOut;                     // fins aquí, a os·fs (ara, totes: vegeu runChannel)
    struct Chan
    {
        std::array<DkStage, kStages> stage;
        std::array<double, 2 * kTaps> xin {}, yo {};             // (dobles: cada mostra hi és dues vegades, per llegir seguit)
        int xpos = 0, ypos = 0;
    };

    // Les etapes, de l'esquema (els valors: Psa1Values.h)
    void build (const Knobs& k)
    {
        const Psa1Values& V = *vals;
        const double qPre = V.knobPos (k.pre, V.aPre), qBuzz = V.knobPos (k.buzz, V.aBuzz), qPunch = V.punchPos (k.punch);
        const double qCrunch = V.knobPos (k.crunch, V.aCrunch), qDrive = V.knobPos (k.drive, V.aDrive);
        const double qLow = V.knobPos (k.low, V.aLow), qHigh = V.knobPos (k.high, V.aHigh), qLevel = V.knobPos (k.level, V.aLevel);
        for (auto& ch : st)
        {
            auto& S = ch.stage;
            for (auto& s : S) s.clear();
            {   // IN: 22n, 10K, 1M ∥ 10p, U1b seguidor
                auto& s = S[sInput];
                s.c ("in", "a", 22e-9); s.r ("a", "b", 10e3); s.r ("b", "gnd", 1e6); s.c ("b", "gnd", 10e-12);
                s.opamp ("b", "out", "out"); s.out ("out");
            }
            {   // PRE-AMP (U2a): xarxa en T amb el potenciòmetre, díodes a la realimentació
                auto& s = S[sPre];
                s.c ("in", "a", 100e-9); s.r ("a", "p3", 1e3); s.pot ("p3", "w", "p1", 100e3, 1.0 - qPre);
                s.r ("p1", "out", 47e3); s.r ("w", "s", 1e3); s.opamp ("gnd", "s", "out");
                s.r ("s", "out", 100e3); s.c ("s", "out", 100e-12); s.diode ("s", "out"); s.out ("out");
            }
            {   // BUZZ (U2b): Baxandall de greus a la realimentació, díodes
                auto& s = S[sBuzz];
                s.c ("in", "a", 2.2e-6); s.r ("a", "p3", 10e3); s.pot ("p3", "w", "p1", 100e3, 1.0 - qBuzz);
                s.c ("p3", "w", V.buzzC1); s.c ("w", "p1", V.buzzC2); s.r ("w", "s", 10e3); s.r ("p1", "out", 10e3);
                s.opamp ("gnd", "s", "out"); s.r ("s", "out", 100e3); s.c ("s", "out", 300e-12); s.diode ("s", "out"); s.out ("out");
            }
            {   // PUNCH (U3a): mitjos, díodes
                auto& s = S[sPunch];
                s.c ("in", "n", 2.2e-6); s.r ("n", "p3", V.puR); s.r ("n", "s", 100e3); s.pot ("p3", "w", "p1", 100e3, 1.0 - qPunch);
                s.c ("p3", "p1", V.puC1); s.c ("w", "s", V.puC2); s.r ("p1", "out", V.puR); s.opamp ("gnd", "s", "out");
                s.r ("s", "out", 100e3); s.c ("s", "out", 300e-12); s.diode ("s", "out"); s.out ("out");
            }
            {   // CRUNCH (U9a): zona tapada de l'esquema (l'esbós del traçador)
                auto& s = S[sCrunch];
                s.c ("in", "a", V.crCin); s.r ("a", "gnd", V.crRa); s.r ("a", "b", V.crRb); s.c ("b", "gnd", V.crCb);
                s.opamp ("b", "m", "out"); s.r ("m", "out", V.crRf); s.c ("m", "out", V.crCf); s.c ("m", "g", V.crCg); s.r ("g", "r", V.crRg);
                s.pot ("r", "gnd", "gnd", V.crPot, 1.0 - qCrunch); s.out ("out"); s.setRail (psa1::kTlcRail);
            }
            {   // DRIVE (U9b): zona tapada (l'esbós)
                auto& s = S[sDrive];
                s.c ("in", "a", V.drCin); s.r ("a", "gnd", V.drRa); s.opamp ("a", "m", "out");
                s.r ("m", "out", V.drRf); s.c ("m", "out", V.drCf); s.r ("m", "r", V.drRg); s.pot ("r", "gnd", "gnd", V.drPot, 1.0 - qDrive);
                s.out ("out"); s.setRail (psa1::kTlcRail);
            }
            {   // caixa 1 (U10a): Sallen-Key i xarxa 10K/47n (l'esbós); sense CABINET, un seguidor
                auto& s = S[sCab1];
                if (k.cab)
                {
                    s.r ("in", "m", V.c1R1); s.r ("m", "t", V.c1R2); s.c ("t", "gnd", V.c1C2); s.r ("m", "x", V.c1R3);
                    s.c ("x", "gnd", V.c1C3); s.c ("m", "out", V.c1Cf); s.opamp ("x", "out", "out");
                }
                else { s.r ("in", "x", 1e3); s.r ("x", "gnd", 1e9); s.opamp ("x", "out", "out"); }
                s.out ("out"); s.setRail (psa1::kTlcRail);
            }
            {   // caixa 2 (U10b): Sallen-Key (l'esbós); sense CABINET, un seguidor. Després, V.cabGain (a runChannel)
                auto& s = S[sCab2];
                if (k.cab) { s.r ("in", "m", V.c2R1); s.r ("m", "x", V.c2R2); s.c ("x", "gnd", V.c2C1); s.c ("m", "out", V.c2C2); s.opamp ("x", "out", "out"); }
                else { s.r ("in", "x", 1e3); s.r ("x", "gnd", 1e9); s.opamp ("x", "out", "out"); }
                s.out ("out"); s.setRail (psa1::kTlcRail);
            }
            {   // LOW / HIGH (U3b), sumats a terra virtual
                auto& s = S[sTone];
                s.c ("in", "t", 100e-9); s.r ("t", "l3", V.tLr); s.pot ("l3", "lw", "l1", 100e3, 1.0 - qLow);
                s.c ("l3", "lw", V.tLc1); s.c ("lw", "l1", V.tLc2); s.r ("l1", "gnd", V.tL1); s.r ("lw", "s", V.tLw);
                s.c ("t", "h3", V.tHc); s.pot ("h3", "hw", "h1", 100e3, 1.0 - qHigh); s.c ("h1", "gnd", V.tHc1); s.r ("hw", "s", V.tHw);
                s.opamp ("gnd", "s", "out"); s.r ("s", "out", 100e3); s.c ("s", "out", 300e-12); s.out ("out"); s.setRail (psa1::kTl072Rail);
            }
            {   // LEVEL (U4a): atenua l'entrada i canvia el guany alhora
                auto& s = S[sLevel];
                s.c ("in", "a", 2.2e-6); s.r ("a", "L", 100e3); s.pot ("L", "w", "top", 100e3, qLevel);
                s.r ("w", "gnd", 4.7e3); s.r ("top", "F", 10e3); s.opamp ("L", "F", "out"); s.r ("F", "out", 100e3); s.c ("F", "out", 100e-12);
                s.out ("out"); s.setRail (psa1::kTl072Rail);
            }
            {   // post-filtre (U4b)
                auto& s = S[sPost];
                s.c ("in", "g", 100e-9); s.c ("g", "h", 10e-9); s.r ("h", "gnd", 6.2e3); s.c ("h", "j", 22e-9);
                s.r ("g", "j", 22e3); s.r ("j", "k", 100e3); s.r ("k", "gnd", 1e6); s.c ("k", "q", 10e-9); s.r ("q", "gnd", 100e3); s.c ("k", "gnd", 300e-12);
                s.opamp ("k", "m", "out"); s.r ("m", "out", 10e3); s.c ("m", "out", V.u4bCap); s.r ("m", "z", 10e3); s.c ("z", "sw", 2.2e-6); s.r ("sw", "gnd", 1e6);
                s.out ("out"); s.setRail (psa1::kTl072Rail);
            }
            {   // sortida: SEND -> RETURN -> U5a -> U5b -> OUTPUT 1
                auto& s = S[sOut];
                s.c ("in", "a", 2.2e-6); s.r ("a", "gnd", 100e3); s.r ("a", "snd", 1e3);
                s.c ("snd", "b", 2.2e-6); s.r ("b", "s1", 100e3);
                s.opamp ("gnd", "s1", "o1"); s.r ("s1", "o1", 100e3); s.c ("s1", "o1", 33e-12);
                s.c ("o1", "c", 2.2e-6); s.r ("c", "s2", 100e3);
                s.opamp ("gnd", "s2", "o2"); s.r ("s2", "o2", 100e3); s.c ("s2", "o2", 33e-12);
                s.c ("o2", "d", 2.2e-6); s.r ("d", "out", 1e3); s.r ("out", "gnd", 100e3); s.out ("out");
            }
        }
    }

    // Filtre del canvi de freqüència: sinc amb finestra de Kaiser (beta 8), tall a fs/2 (com el 1176)
    void designFir()
    {
        if (os <= 1) return;
        auto i0 = [] (double x) { double s = 1.0, t = 1.0; for (int k = 1; k < 30; ++k) { t *= (x / (2.0 * k)) * (x / (2.0 * k)); s += t; } return s; };
        const double fc = 0.5 / os, beta = 8.0;
        double sum = 0.0;
        for (int i = 0; i < kTaps; ++i)
        {
            const double m = i - 0.5 * (kTaps - 1), x = 2.0 * fc * m, q = 2.0 * i / (kTaps - 1) - 1.0;
            const double sinc = std::abs (x) < 1e-12 ? 1.0 : std::sin (M_PI * x) / (M_PI * x);
            h[(size_t) i] = 2.0 * fc * sinc * i0 (beta * std::sqrt (std::max (0.0, 1.0 - q * q))) / i0 (beta);
            sum += h[(size_t) i];
        }
        for (auto& v : h) v /= sum;
    }

    // Les etapes fins a kLastFast van a os·fs; les de després, a fs (després de baixar la freqüència). Ara hi van totes:
    // a fs, la bilineal fa la caixa, el to i la sortida massa foscos per sobre de 8 kHz (-6 dB a 8 kHz, -27 a 16 kHz amb
    // la caixa i el que ve després a fs; -10 a 16 kHz amb només el to i el que ve després), i guanyar-hi només és un 10 %.
    double runChannel (Chan& c, double in)
    {
        const double I0 = psa1::kDiodeI0, Vk = psa1::kDiodeVk;
        const Psa1Values& V = *vals;
        auto front = [&] (double u)
        {
            u *= V.inVolts;
            for (int s = sInput; s <= kLastFast; ++s)
            {
                u = c.stage[s].run (u, I0, Vk);
                if (s == sCab2) u *= V.cabGain;
            }
            return u;
        };
        auto back = [&] (double u)
        {
            for (int s = kLastFast + 1; s < kStages; ++s)
            {
                u = c.stage[s].run (u, I0, Vk);
                if (s == sCab2) u *= V.cabGain;
            }
            return u / V.outVolts;
        };
        if (os <= 1) return back (front (in));
        const int nin = kTaps / os;
        // xin: les nin últimes entrades, la més nova a xin[xpos + nin - 1] (i a xin[xpos - 1])
        c.xin[(size_t) c.xpos] = c.xin[(size_t) (c.xpos + nin)] = in;
        c.xpos = c.xpos + 1 == nin ? 0 : c.xpos + 1;
        const double* xn = c.xin.data() + c.xpos + nin - 1;       // xn[-m] = x[n - m]
        for (int k = 0; k < os; ++k)
        {
            // pujada (polifàsica): y[os·n + k] = os · sum_m h[k + os·m] · x[n - m]
            double xw = 0.0;
            for (int m = 0; m < nin; ++m) xw += h[(size_t) (k + os * m)] * xn[-m];
            const double yk = front (xw * os);
            c.yo[(size_t) c.ypos] = c.yo[(size_t) (c.ypos + kTaps)] = yk;
            c.ypos = c.ypos + 1 == kTaps ? 0 : c.ypos + 1;
        }
        const double* yn = c.yo.data() + c.ypos + kTaps - 1;      // yn[-i]: la i-èsima més nova
        double y = 0.0;                                            // baixada
        for (int i = 0; i < kTaps; ++i) y += h[(size_t) i] * yn[-i];
        return back (y);
    }

    Knobs knobs;
    const Psa1Values* vals = &psa1::schematic();
    double rate = 0.0;
    int os = 4;
    std::array<double, kTaps> h {};
    Chan st[2];
};

} // namespace fxkit::circuit
