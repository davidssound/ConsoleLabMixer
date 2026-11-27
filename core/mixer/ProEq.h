// mixer/ProEq.h - L'EQ dels canals: una emulació de la FabFilter Pro-Q 3 en mode Zero Latency (fase mínima). Sense JUCE.
//
// Com és la Pro-Q 3 (mesurada amb --render-batch: tools/proq3/; vegeu core/mixer/README.md, "EQ"):
//   - Cada banda és un prototip analògic. La Q de la Pro-Q és √2 vegades la "de manual" (RBJ): Q 1 = Butterworth.
//       Bell        (s² + s·A/Q + 1) / (s² + s/(A·Q) + 1), A = 10^(G/40), Q = q/√2
//       Low / High Cut   Butterworth d'ordre pendent/6; la Q multiplica la de la secció més ressonant
//       Low / High Shelf Butterworth de prestatgeria (|H(w)|² = |H1(w^n)|²); la Q (una corba pròpia, shelfQ) també
//                        multiplica la de la secció més ressonant
//       Tilt Shelf  una High Shelf de 2G, de -G a +G
//       Notch / Band Pass  Butterworth (ordre: pendent/12, amunt) passat a elimina-banda / passa-banda, p = Q (s + 1/s)
//       Flat Tilt   ~G/5 dB per octava: una corba fixa (en Hz) amb 0 dB a f; sis prestatgeries de primer ordre
//       Brickwall   (només els talls) un el·líptic d'ordre 12 (0,0255 dB d'arrissat, 90 dB), la vora a f
//   - De cada secció de segon ordre, el biquad té la magnitud (|H|²) de l'analògica a cinc punts: DC, f0, (1-1/qc)·f0,
//     (1-0.05/qc)·f0 (qc: la Q, entre 1,25 i 10) i Nyquist, on hi posa el valor analògic a clamp(1,2·f0, 0,9·Ny, Ny)
//     (les prestatgeries: el de Nyquist). A la campana, això és exacte (0,000 dB contra la Pro-Q).
//   - Les de primer ordre, a tres punts (DC, f0 i Nyquist, amb el valor analògic a 0,9·Ny); el Brickwall, amb la
//     bilineal (pre-warp a f). Els talls i el Notch tenen els zeros exactes ((1 - z⁻¹)², o al cercle a f).
//   - Les bandes dinàmiques (Dynamics; mesurades igual: tools/proq3/dinamica.py). Només Bell, les prestatgeries i les
//     Tilt; el guany va de g a g + rang:
//       detector    sobre l'entrada de l'EQ, els dos canals lligats (el més alt): un filtre d'estat variable de 2n ordre
//                   (bilineal, a f) amb Q 1,0607·q: passa-banda (Bell, Tilt), passa-baix (Low Shelf), passa-alt (High
//                   Shelf); el pic (amb hold d'un període)
//       llindar     el triat, o Auto: max(P, -40 dB) - |rang|, P = els pics detectats, que baixen 1,8 dB/s
//       corba       la sortida es queda al llindar (1:1) fins al rang, amb una rodilla quadràtica d'amplada
//                   W = 3 + 7·rang²/150 + B (B: les octaves que abasta la banda, 3 dB per octava; 0..15 dB)
//       temps       sobre el guany: l'atac depèn de f i de la Q (de 0,3 a 11 ms, taula); l'alliberament, en dues etapes
//                   (una lenta que es carrega en 47,5 ms i torna en 242,5 ms, i la sortida, que hi va en 55 ms): després
//                   d'una reducció llarga, en S; després d'una de curta, més de pressa
//
// Fils: design() i Eq no reserven memòria (el motor els crida al fil d'àudio quan canvia l'EQ).
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstring>
#include <string>

namespace mixer::pq {

enum Shape { Bell = 0, LowShelf, LowCut, HighShelf, HighCut, Notch, BandPass, TiltShelf, FlatTilt, kShapes };
inline const char* shapeKey (int s)
{
    static const char* k[] = { "BELL", "LSHV", "LCUT", "HSHV", "HCUT", "NOTCH", "BP", "TILT", "FTILT" };
    return s >= 0 && s < kShapes ? k[s] : "BELL";
}
inline const char* shapeName (int s)
{
    static const char* k[] = { "Bell", "Low Shelf", "Low Cut", "High Shelf", "High Cut", "Notch", "Band Pass", "Tilt Shelf", "Flat Tilt" };
    return s >= 0 && s < kShapes ? k[s] : "Bell";
}
inline int shapeOf (const std::string& key)
{
    for (int s = 0; s < kShapes; ++s) if (key == shapeKey (s)) return s;
    return Bell;
}
// Té guany / pendent / Q (com els controls de la Pro-Q)
inline bool hasGain (int s)  { return s == Bell || s == LowShelf || s == HighShelf || s == TiltShelf || s == FlatTilt; }
inline bool hasSlope (int s) { return s == LowShelf || s == LowCut || s == HighShelf || s == HighCut || s == Notch || s == BandPass || s == TiltShelf; }
inline bool hasQ (int s)     { return s != FlatTilt; }

// Els pendents (dB/oct) que es poden triar; 0 = Brickwall (només els talls)
inline constexpr int kSlopes[] = { 6, 12, 18, 24, 30, 36, 48, 72, 96, 0 };
inline constexpr int kNumSlopes = 10;
inline int slopeOrder (int dbOct) { return dbOct <= 0 ? 0 : std::clamp (dbOct / 6, 1, 16); }

// Els rangs de la Pro-Q 3
inline constexpr double kMinF = 10.0, kMaxF = 30000.0, kMaxG = 30.0, kMinQ = 0.025, kMaxQ = 40.0;
inline constexpr int kMaxBands = 24;

struct Band
{
    bool on = true;
    int shape = Bell;
    double f = 1000.0, g = 0.0, q = 1.0;
    int slope = 12;                                     // dB/oct (0: Brickwall)
    // Dinàmica (com la Pro-Q 3: "Dynamic Range", "Dynamics Enabled", "Threshold" amb Auto): el guany va de g a g + range
    // segons el nivell. Només les formes amb guany (hasGain); range 0: estàtica.
    bool dyn = false;                                   // la dinàmica encesa (per defecte, no; apagar-la no perd el rang)
    double range = 0.0;                                 // dB, ±30
    bool autoThr = true;                                // el llindar el posa ella (segueix els pics)
    double thr = -30.0;                                 // dBFS (-90..0), si no és Auto
};
inline constexpr double kMaxRange = 30.0, kMinThr = -90.0;
inline bool isDynamic (const Band& b) { return b.on && b.dyn && hasGain (b.shape) && std::abs (b.range) >= 0.01; }

// Un biquad: y = (b0 + b1 z⁻¹ + b2 z⁻²) / (1 + a1 z⁻¹ + a2 z⁻²) (els de primer ordre, amb b2 = a2 = 0)
struct Sos { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0; };
inline constexpr int kMaxSos = 8;                       // per banda (96 dB/oct: 8; el Brickwall: 6)

namespace detail {

inline constexpr double kPi = 3.14159265358979323846;
inline constexpr double kR2 = 1.41421356237309504880;

// La Q de les prestatgeries de la Pro-Q (la de RBJ que fan, per a cada Q del control): mesurada, no depèn del guany
inline double shelfQ (double q)
{
    static const double x[] = { 0.1, 0.2, 0.3, 0.5, 0.71, 1, 1.5, 2, 3, 5, 10, 20 };
    static const double y[] = { 0.2414, 0.3330, 0.4023, 0.5109, 0.6022, 0.70710678, 0.8555, 0.9793, 1.1847, 1.5060, 2.0856, 2.8884 };
    const int n = 12;
    const double lq = std::log (std::max (q, 1e-6));
    int i = 0;
    while (i < n - 2 && lq > std::log (x[i + 1])) ++i;
    const double x0 = std::log (x[i]), x1 = std::log (x[i + 1]);
    const double t = (lq - x0) / (x1 - x0);                 // (fora de la taula, extrapola en log-log)
    return std::exp (std::log (y[i]) + t * (std::log (y[i + 1]) - std::log (y[i])));
}

// Les Q de les seccions de segon ordre d'un Butterworth d'ordre n (n/2 seccions; si n és senar, n'hi ha una de primer)
inline int butterQs (int n, double* qs)
{
    const int m = n / 2;
    for (int k = 0; k < m; ++k)
        qs[k] = n % 2 == 0 ? 1.0 / (2.0 * std::cos (kPi * (2 * k + 1) / (2.0 * n))) : 1.0 / (2.0 * std::cos (kPi * (k + 1) / (double) n));
    return m;
}
inline void scaleMax (double* qs, int m, double factor)
{
    if (m <= 0) return;
    int i = 0;
    for (int k = 1; k < m; ++k) if (qs[k] > qs[i]) i = k;
    qs[i] *= factor;
}

// Una secció analògica, en s normalitzada (s / 2πf de la banda): (n0 s² + n1 s + n2) / (d0 s² + d1 s + d2), o de
// primer ordre (n1 s + n2) / (d1 s + d2) (n0 = d0 = 0)
enum Kind { General = 0, HighPassZeros, NotchZeros, Bilinear };
struct ASec
{
    double n[3] {}, d[3] {};
    int order = 2;
    double qPts = -1.0;                                    // la Q per als punts (la campana: la del control)
    int kind = General;
};
struct Proto
{
    ASec s[kMaxSos + 2];
    int n = 0;
    bool shelf = false;                                    // (Nyquist: el valor analògic a Nyquist)
    void add2 (double n0, double n1, double n2, double d0, double d1, double d2, int kind = General, double qp = -1.0)
    {
        if (n >= kMaxSos) return;
        ASec& a = s[n++];
        a.n[0] = n0; a.n[1] = n1; a.n[2] = n2; a.d[0] = d0; a.d[1] = d1; a.d[2] = d2; a.order = 2; a.kind = kind; a.qPts = qp;
    }
    void add1 (double n1, double n2, double d1, double d2)
    {
        if (n >= kMaxSos) return;
        ASec& a = s[n++];
        a.n[0] = 0; a.n[1] = n1; a.n[2] = n2; a.d[0] = 0; a.d[1] = d1; a.d[2] = d2; a.order = 1; a.kind = General;
    }
};

inline double mag2 (const ASec& a, double x)                // |H(j x)|²
{
    const std::complex<double> s (0.0, x);
    const auto num = (a.n[0] * s + a.n[1]) * s + a.n[2];
    const auto den = (a.d[0] * s + a.d[1]) * s + a.d[2];
    const double dd = std::norm (den);
    return dd > 0 ? std::norm (num) / dd : 1e30;
}

// El el·líptic del Brickwall (ordre 12, 0,0255 dB, 90 dB; vora a 1): zeros (wz), pols (wp, Q)
inline constexpr double kEll[6][3] = {
    { 1.1407540513, 0.4370348984, 0.5673063059 }, { 1.1796812999, 0.6341416478, 1.0628752878 },
    { 1.2830447946, 0.8143063058, 2.1428395843 }, { 1.5335401325, 0.9274922727, 4.3872972876 },
    { 2.2457596357, 0.9876333121, 9.6961912570 }, { 6.2526422987, 1.0128889035, 33.8895728187 } };
// El Flat Tilt: sis prestatgeries de primer ordre (freqüència / f, dB per dB de guany)
inline constexpr double kFlat[6][2] = { { 0.00924, 0.51719 }, { 0.0551, 0.50296 }, { 0.29693, 0.48124 },
                                        { 1.48788, 0.4451 }, { 6.99009, 0.46411 }, { 37.27098, 0.54579 } };

inline void prototype (const Band& b, Proto& p)
{
    p.n = 0;
    const double q = std::clamp (b.q, kMinQ, kMaxQ), G = std::clamp (b.g, -kMaxG, kMaxG);
    const int order = slopeOrder (b.slope);
    double qs[8];
    switch (b.shape)
    {
        case Bell:
        default:
        {
            const double A = std::pow (10.0, G / 40.0), Q = q / kR2;
            p.add2 (1, A / Q, 1, 1, 1 / (A * Q), 1, General, q);
            break;
        }
        case LowShelf: case HighShelf: case TiltShelf:
        {
            p.shelf = true;
            const int n = std::max (1, order == 0 ? 16 : order);
            // la low shelf de guany g (a DC): zeros a g^(1/2n), pols a g^(-1/2n); la high shelf = g · low shelf (1/g)
            double g, post;
            if (b.shape == TiltShelf) { g = std::pow (10.0, -2.0 * G / 20.0); post = std::pow (10.0, G / 20.0); }
            else if (b.shape == HighShelf) { g = std::pow (10.0, -G / 20.0); post = std::pow (10.0, G / 20.0); }
            else { g = std::pow (10.0, G / 20.0); post = 1.0; }
            const int m = butterQs (n, qs);
            scaleMax (qs, m, shelfQ (q) / 0.70710678118654752);
            const double rz = std::pow (g, 1.0 / (2 * n)), rp = std::pow (g, -1.0 / (2 * n));
            for (int k = 0; k < m; ++k) p.add2 (1, rz / qs[k], rz * rz, 1, rp / qs[k], rp * rp);
            if (n % 2) p.add1 (1, rz, 1, rp);
            if (p.n > 0) for (double& c : p.s[0].n) c *= post;
            break;
        }
        case LowCut: case HighCut:
        {
            const bool hp = b.shape == LowCut;
            if (order == 0)
            {
                for (const auto& e : kEll)
                {
                    const double wz = e[0], wp = e[1], Q = e[2];
                    if (hp) p.add2 (1, 0, 1 / (wz * wz), 1, 1 / (wp * Q), 1 / (wp * wp), Bilinear);
                    else    p.add2 (1 / (wz * wz), 0, 1, 1 / (wp * wp), 1 / (wp * Q), 1, Bilinear);
                }
                break;
            }
            const int m = butterQs (order, qs);
            scaleMax (qs, m, q);
            for (int k = 0; k < m; ++k)
            {
                if (hp) p.add2 (1, 0, 0, 1, 1 / qs[k], 1, HighPassZeros);
                else    p.add2 (0, 0, 1, 1, 1 / qs[k], 1);
            }
            if (order % 2) { if (hp) p.add1 (1, 0, 1, 1); else p.add1 (0, 1, 1, 1); }
            break;
        }
        case Notch: case BandPass:
        {
            // prototip Butterworth d'ordre N, passat a passa-banda: p = Q (s + 1/s); cada pol p dona dos pols en s
            const int N = order == 0 ? 8 : std::max (1, (order + 1) / 2);
            const double Q = q / kR2;
            std::complex<double> roots[16];
            int nr = 0;
            const int m = butterQs (N, qs);
            for (int k = 0; k < m; ++k)
            {
                const double zeta = 1.0 / (2.0 * qs[k]);
                roots[nr++] = std::complex<double> (-zeta, std::sqrt (std::max (0.0, 1.0 - zeta * zeta)));
            }
            if (N % 2) roots[nr++] = std::complex<double> (-1.0, 0.0);
            // Q s² - r s + Q = 0 -> s = (r ± √(r² - 4Q²)) / 2Q; un pol de cada parell conjugat fa una secció
            for (int i = 0; i < nr; ++i)
            {
                const auto r = roots[i];
                const auto disc = std::sqrt (r * r - 4.0 * Q * Q);
                const std::complex<double> s1 = (r + disc) / (2.0 * Q), s2 = (r - disc) / (2.0 * Q);
                const bool realRoot = std::abs (r.imag()) < 1e-12;
                if (realRoot)
                {
                    // un pol real del prototip: els dos pols en s (conjugats o reals) fan una sola secció
                    const double c1 = -(s1 + s2).real(), c0 = (s1 * s2).real();
                    if (b.shape == Notch) p.add2 (1, 0, 1, 1, c1, c0, NotchZeros); else p.add2 (0, 1, 0, 1, c1, c0);
                }
                else
                {
                    for (const auto& s : { s1, s2 })
                    {
                        const double c1 = -2.0 * s.real(), c0 = std::norm (s);
                        if (b.shape == Notch) p.add2 (1, 0, 1, 1, c1, c0, NotchZeros); else p.add2 (0, 1, 0, 1, c1, c0);
                    }
                }
            }
            if (b.shape == BandPass && p.n > 0)
            {
                double tot = 1.0;                                  // guany 1 al centre
                for (int i = 0; i < p.n; ++i) tot *= std::sqrt (mag2 (p.s[i], 1.0));
                if (tot > 0) for (double& c : p.s[0].n) c /= tot;
            }
            break;
        }
        case FlatTilt:
        {
            // la mateixa corba per a qualsevol f (en Hz: les freqüències són les de f = 1 kHz), amb 0 dB a f
            double tot = 1.0;
            const double fr = 1000.0 / std::clamp (b.f, kMinF, kMaxF);
            for (const auto& e : kFlat)
            {
                const double g = std::pow (10.0, e[1] * G / 20.0), w = e[0] * fr;
                p.add1 (g, std::sqrt (g) * w, 1, std::sqrt (g) * w);
                tot *= std::sqrt (mag2 (p.s[p.n - 1], 1.0));
            }
            if (tot > 0 && p.n > 0) { p.s[0].n[1] /= tot; p.s[0].n[2] /= tot; }
            break;
        }
    }
}

// La base de |H|²: φ0 = cos²(w/2), φ1 = sin²(w/2), φ2 = 4 φ0 φ1
inline void phis (double w, double* p)
{
    const double s = std::sin (w * 0.5);
    p[1] = s * s; p[0] = 1.0 - p[1]; p[2] = 4.0 * p[0] * p[1];
}
// (C0, C1, C2) a la base φ -> un polinomi de segon ordre de fase mínima (c0 + c1 z⁻¹ + c2 z⁻²)
inline bool factor2 (double C0, double C1, double C2, double* c)
{
    if (! std::isfinite (C0) || ! std::isfinite (C1) || ! std::isfinite (C2)) return false;
    C0 = std::max (C0, 0.0); C1 = std::max (C1, 0.0);                 // (un zero a DC o a Nyquist: pot sortir -1e-15)
    const double W = 0.5 * (std::sqrt (C0) + std::sqrt (C1));
    const double d = std::max (W * W + C2, 0.0);
    c[0] = 0.5 * (W + std::sqrt (d));
    if (! (c[0] > 0)) return false;
    c[1] = 0.5 * (std::sqrt (C0) - std::sqrt (C1));
    c[2] = -C2 / (4.0 * c[0]);
    return std::isfinite (c[0]) && std::isfinite (c[1]) && std::isfinite (c[2]);
}
inline bool stable (double a1, double a2) { return std::abs (a2) < 1.0 && std::abs (a1) < 1.0 + a2; }

// Sistema lineal n×n (n <= 5), eliminació de Gauss amb pivot
inline bool solve (double M[5][5], double* r, int n)
{
    for (int c = 0; c < n; ++c)
    {
        int piv = c;
        for (int i = c + 1; i < n; ++i) if (std::abs (M[i][c]) > std::abs (M[piv][c])) piv = i;
        if (std::abs (M[piv][c]) < 1e-300) return false;
        if (piv != c) { for (int j = 0; j < n; ++j) std::swap (M[c][j], M[piv][j]); std::swap (r[c], r[piv]); }
        for (int i = c + 1; i < n; ++i)
        {
            const double f = M[i][c] / M[c][c];
            for (int j = c; j < n; ++j) M[i][j] -= f * M[c][j];
            r[i] -= f * r[c];
        }
    }
    for (int i = n - 1; i >= 0; --i)
    {
        double s = r[i];
        for (int j = i + 1; j < n; ++j) s -= M[i][j] * r[j];
        r[i] = s / M[i][i];
    }
    for (int i = 0; i < n; ++i) if (! std::isfinite (r[i])) return false;
    return true;
}

// La bilineal, amb el pre-warp a wc (rad/mostra); w0T: la freqüència de la banda (rad/mostra)
inline Sos bilinear (const ASec& a, double w0T, double wc)
{
    const double K = (wc / std::tan (wc * 0.5)) / w0T;
    double b[3], d[3];
    if (a.order == 1)
    {
        b[0] = a.n[1] * K + a.n[2]; b[1] = a.n[2] - a.n[1] * K; b[2] = 0;
        d[0] = a.d[1] * K + a.d[2]; d[1] = a.d[2] - a.d[1] * K; d[2] = 0;
    }
    else
    {
        const double K2 = K * K;
        b[0] = a.n[0] * K2 + a.n[1] * K + a.n[2]; b[1] = 2 * (a.n[2] - a.n[0] * K2); b[2] = a.n[0] * K2 - a.n[1] * K + a.n[2];
        d[0] = a.d[0] * K2 + a.d[1] * K + a.d[2]; d[1] = 2 * (a.d[2] - a.d[0] * K2); d[2] = a.d[0] * K2 - a.d[1] * K + a.d[2];
    }
    Sos s;
    s.b0 = b[0] / d[0]; s.b1 = b[1] / d[0]; s.b2 = b[2] / d[0]; s.a1 = d[1] / d[0]; s.a2 = d[2] / d[0];
    return s;
}

inline double sosMag2 (const Sos& s, double w)
{
    const std::complex<double> z1 = std::polar (1.0, -w), z2 = z1 * z1;
    const double den = std::norm (1.0 + s.a1 * z1 + s.a2 * z2);
    return den > 0 ? std::norm (s.b0 + s.b1 * z1 + s.b2 * z2) / den : 1e30;
}

// La secció en digital, ajustada a la magnitud analògica (com la Pro-Q). false: no s'ha pogut (cal la bilineal)
inline bool matched (const ASec& a, double w0T, bool shelf, Sos& out)
{
    const double pi = kPi;
    auto T = [&] (double w) { return mag2 (a, std::max (w, 1e-9) / w0T); };
    if (a.order == 1)
    {
        // tres punts: DC, wc i Nyquist (el valor analògic a 0,9·Ny)
        const double wc = std::min (w0T * a.d[2] / a.d[1], 0.9 * pi);
        const double T0 = T (1e-6), TN = T (0.9 * pi), Tc = T (wc);
        double p[3];
        phis (wc, p);
        double A1 = std::abs (TN - Tc) > 1e-15 ? (Tc - T0) * p[0] / ((TN - Tc) * p[1]) : 1.0;
        if (! (A1 > 1e-12) || ! std::isfinite (A1)) return false;
        const double B0 = T0, B1 = TN * A1;
        const double a0 = (1 + std::sqrt (A1)) * 0.5, a1 = (1 - std::sqrt (A1)) * 0.5;
        const double b0 = (std::sqrt (B0) + std::sqrt (B1)) * 0.5, b1 = (std::sqrt (B0) - std::sqrt (B1)) * 0.5;
        out = Sos();
        out.b0 = b0 / a0; out.b1 = b1 / a0; out.a1 = a1 / a0;
        return std::isfinite (out.b0) && std::isfinite (out.b1) && std::abs (out.a1) < 1.0;
    }
    const double wc = w0T * std::sqrt (a.d[2] / a.d[0]);
    const double Qd = a.d[1] > 0 ? std::sqrt (a.d[0] * a.d[2]) / a.d[1] : 10.0;
    const double qq = a.qPts > 0 ? a.qPts : Qd * kR2;
    const double qc = std::clamp (qq, 1.25, 10.0);
    const double ny = shelf ? pi : std::clamp (1.2 * wc, 0.9 * pi, pi);
    if (a.kind == HighPassZeros || a.kind == NotchZeros)
    {
        // el numerador, exacte; el denominador i el guany, a tres punts
        double nb[3];
        if (a.kind == HighPassZeros) { nb[0] = 1; nb[1] = -2; nb[2] = 1; }
        else { const double wz = std::min (w0T, pi * 0.999); nb[0] = 1; nb[1] = -2 * std::cos (wz); nb[2] = 1; }
        double w[3], tw[3];
        if (a.kind == HighPassZeros) { w[0] = pi; w[1] = std::min (wc, 0.97 * pi); w[2] = std::min ((1 - 1 / qc) * wc, 0.95 * pi); }
        else { w[0] = 1e-6; w[1] = pi; w[2] = std::min ((1 - 1 / qc) * wc, 0.95 * pi); }
        for (int i = 0; i < 3; ++i) tw[i] = std::abs (w[i] - pi) < 1e-12 ? ny : w[i];
        double M[5][5] {}, r[5] {};
        for (int i = 0; i < 3; ++i)
        {
            const std::complex<double> z1 = std::polar (1.0, -w[i]);
            const double N2 = std::norm (nb[0] + nb[1] * z1 + nb[2] * z1 * z1);
            const double t = T (tw[i]);
            double p[3];
            phis (w[i], p);
            M[i][0] = N2; M[i][1] = -t * p[1]; M[i][2] = -t * p[2]; r[i] = t * p[0];
        }
        double c[3];
        if (! (solve (M, r, 3) && r[0] > 0 && factor2 (1.0, r[1], r[2], c) && stable (c[1] / c[0], c[2] / c[0]))) return false;
        const double g = std::sqrt (r[0]) / c[0];
        out = Sos();
        out.b0 = nb[0] * g; out.b1 = nb[1] * g; out.b2 = nb[2] * g; out.a1 = c[1] / c[0]; out.a2 = c[2] / c[0];
        return true;
    }
    // cinc punts: DC, Nyquist, wc i els dos de la regla (si wc és massa a prop de Nyquist, uns de fixos)
    double w[5];
    if (wc < 0.95 * pi) { w[0] = 1e-6; w[1] = pi; w[2] = wc; w[3] = (1 - 1 / qc) * wc; w[4] = (1 - 0.05 / qc) * wc; }
    else { w[0] = 1e-6; w[1] = pi; w[2] = 0.25 * pi; w[3] = 0.5 * pi; w[4] = 0.75 * pi; }
    double M[5][5] {}, r[5] {};
    for (int i = 0; i < 5; ++i)
    {
        const double t = i == 1 ? T (ny) : T (w[i]);
        double p[3];
        phis (w[i], p);
        M[i][0] = p[0]; M[i][1] = p[1]; M[i][2] = p[2]; M[i][3] = -t * p[1]; M[i][4] = -t * p[2];
        r[i] = t * p[0];
    }
    double bn[3], ad[3];
    if (! (solve (M, r, 5) && factor2 (r[0], r[1], r[2], bn) && factor2 (1.0, r[3], r[4], ad) && stable (ad[1] / ad[0], ad[2] / ad[0]))) return false;
    out = Sos();
    out.b0 = bn[0] / ad[0]; out.b1 = bn[1] / ad[0]; out.b2 = bn[2] / ad[0]; out.a1 = ad[1] / ad[0]; out.a2 = ad[2] / ad[0];
    return true;
}

// La secció en digital: la magnitud ajustada (matched) o, si no surt o la bilineal s'acosta més a l'analògica en uns
// quants punts (els casos difícils, a prop de Nyquist), la bilineal
inline Sos digital (const ASec& a, double w0T, bool shelf)
{
    const double pi = kPi;
    const double wc = a.order == 1 ? w0T * a.d[2] / a.d[1] : w0T * std::sqrt (a.d[2] / a.d[0]);
    const Sos bil = bilinear (a, w0T, std::min (a.kind == Bilinear ? w0T : wc, 0.95 * pi));
    if (a.kind == Bilinear) return bil;
    Sos m;
    if (! matched (a, w0T, shelf, m)) return bil;
    auto err = [&] (const Sos& s)
    {
        double e = 0.0;
        for (double k : { 0.3, 0.6, 1.0, 1.5 })
        {
            const double w = std::min (k * wc, 0.9 * pi);
            const double t = mag2 (a, w / w0T);
            if (! (t > 1e-8)) continue;                                  // (per sota de -80 dB no compta)
            e = std::max (e, std::abs (10.0 * std::log10 (std::max (sosMag2 (s, w), 1e-30) / t)));
        }
        return e;
    };
    return err (m) <= err (bil) + 0.05 ? m : bil;
}

// La Q del control de la Pro-Q que fa una prestatgeria amb aquesta Q de RBJ (la inversa de shelfQ)
inline double qForShelf (double rbjQ)
{
    double lo = 0.01, hi = 100.0;
    for (int i = 0; i < 60; ++i) { const double m = std::sqrt (lo * hi); (shelfQ (m) < rbjQ ? lo : hi) = m; }
    return std::sqrt (lo * hi);
}

} // namespace detail

// Els biquads d'una banda a la freqüència fs (torna quants: 0..kMaxSos). Sense memòria nova.
inline int design (const Band& b, double fs, Sos* out)
{
    if (fs <= 0) return 0;
    detail::Proto p;
    detail::prototype (b, p);
    const double w0T = 2.0 * detail::kPi * std::clamp (b.f, kMinF, kMaxF) / fs;
    for (int i = 0; i < p.n; ++i) out[i] = detail::digital (p.s[i], w0T, p.shelf);
    return p.n;
}

// La resposta (dB) d'uns quants biquads a la freqüència f
inline double magDb (const Sos* s, int n, double f, double fs)
{
    const std::complex<double> z1 = std::polar (1.0, -2.0 * detail::kPi * f / fs);
    const std::complex<double> z2 = z1 * z1;
    double m = 1.0;
    for (int i = 0; i < n; ++i)
    {
        const auto num = s[i].b0 + s[i].b1 * z1 + s[i].b2 * z2;
        const auto den = 1.0 + s[i].a1 * z1 + s[i].a2 * z2;
        m *= std::abs (num) / std::max (std::abs (den), 1e-300);
    }
    return 20.0 * std::log10 (std::max (m, 1e-15));
}
inline double bandDb (const Band& b, double f, double fs)
{
    Sos s[kMaxSos];
    const int n = design (b, fs, s);
    return magDb (s, n, f, fs);
}

// Un biquad que sona (transposada II, en double)
struct SosState { double z1 = 0, z2 = 0; };
inline double tick (const Sos& c, SosState& st, double x)
{
    const double y = c.b0 * x + st.z1;
    st.z1 = c.b1 * x - c.a1 * y + st.z2;
    st.z2 = c.b2 * x - c.a2 * y;
    return y;
}

// ---- Les bandes dinàmiques --------------------------------------------------------------------------------
namespace detail {

// L'amplada de la rodilla (dB): 3 + 7·rang²/150, més les octaves que abasta la banda (3 dB per octava, de 0 a 15)
inline double dynKnee (const Band& b)
{
    const double r = std::clamp (std::abs (b.range), 0.0, kMaxRange);
    const double f = std::clamp (b.f, kMinF, kMaxF);
    double B = 0.0;
    if (b.shape == Bell)
    {
        // les octaves entre els punts a -9,9 dB del passa-banda del detector (per dalt, fins a 29,4 kHz)
        const double qd = 1.0607 * std::clamp (b.q, kMinQ, kMaxQ), u = std::sqrt (8.7) / qd, k = 0.5 * (u + std::sqrt (u * u + 4.0));
        B = 3.0 * (std::log2 (std::min (f * k, 29360.0) / (f / k)) - 2.95);
    }
    else if (b.shape == LowShelf) B = 3.0 * std::log2 (f / 159.0);
    else if (b.shape == HighShelf) B = 3.0 * std::log2 (3730.0 / f);
    return 3.0 + 7.0 * r * r / 150.0 + std::clamp (B, 0.0, 15.04);
}

// L'atac (s) del guany: taula mesurada a 100 Hz - 10 kHz i Q 0,1 - 4 (interpolada en logaritmes; fora, el de la vora)
inline double dynAttack (double f, double q)
{
    static constexpr double fT[5] = { 100, 300, 1000, 3000, 10000 }, qT[4] = { 0.1, 0.3, 1, 4 };
    static constexpr double ms[4][5] = { { 11.1, 10.05, 8.83, 6.64, 4.36 }, { 9.92, 8.15, 5.80, 4.41, 2.53 },
                                         { 6.57, 3.63, 2.32, 1.50, 1.09 },   { 5.47, 1.93, 0.75, 0.34, 0.27 } };
    auto at = [] (const double* t, int n, double v, int& i, double& w)
    {
        v = std::clamp (v, t[0], t[n - 1]);
        for (i = 0; i < n - 2 && v > t[i + 1]; ++i) {}
        w = std::log (v / t[i]) / std::log (t[i + 1] / t[i]);
    };
    int fi, qi; double fw, qw;
    at (fT, 5, f, fi, fw);
    at (qT, 4, q, qi, qw);
    auto lg = [&] (int a, int c) { return std::log (ms[a][c]); };
    const double lo = lg (qi, fi) + (lg (qi, fi + 1) - lg (qi, fi)) * fw, hi = lg (qi + 1, fi) + (lg (qi + 1, fi + 1) - lg (qi + 1, fi)) * fw;
    return 0.001 * std::exp (lo + (hi - lo) * qw);
}

} // namespace detail

// La dinàmica d'una banda: el detector (els dos canals lligats), el llindar, la corba i els temps. run() torna la
// variació del guany (dB) a la fi del tros. Sense memòria nova (també setup).
class Dynamics
{
public:
    static constexpr double kMinHold = 0.0025;          // s (menys arrissat amb els tons lluny del centre)
    // keep: la banda ja era dinàmica (mateixa forma): l'estat es queda (moure-la no fa salts)
    void setup (const Band& b, double fs, bool keep)
    {
        const double sr = fs > 0 ? fs : 48000.0;
        const double f = std::clamp (b.f, kMinF, std::min (kMaxF, 0.49 * sr));
        const double qd = 1.0607 * (b.shape == FlatTilt ? 1.0 : std::clamp (b.q, kMinQ, kMaxQ));
        mode = b.shape == LowShelf ? 1 : b.shape == HighShelf ? 2 : 0;
        // el filtre d'estat variable (bilineal, pre-warp a f: com el de la Pro-Q)
        const double gg = std::tan (detail::kPi * f / sr);
        k = 1.0 / qd;
        a1 = 1.0 / (1.0 + gg * (gg + k)); a2 = gg * a1; a3 = gg * a2;
        // el hold del pic: mig període (i una mica més) de la freqüència més baixa que passa (la vora de -3 dB; com a
        // mínim kMinHold); després, el pic baixa de pressa (la Pro-Q no fa esperar més l'alliberament)
        double flo = 20.0;
        if (mode == 0) { const double u = 1.0 / qd; flo = f / (0.5 * (u + std::sqrt (u * u + 4.0))); }
        else if (mode == 2) flo = 0.5 * f;
        flo = std::max (flo, 20.0);
        holdN = std::max (1, (int) std::lround (sr * std::max (kMinHold, 0.55 / flo)));
        relK = std::exp (-6.0 / holdN);
        // el llindar, la corba
        rng = std::clamp (std::abs (b.range), 0.0, kMaxRange);
        sign = b.range < 0 ? -1.0 : 1.0;
        autoThr = b.autoThr;
        thr = std::clamp (b.thr, kMinThr, 0.0);
        W = detail::dynKnee (b);
        pDecay = 1.8 / sr;
        // els temps del guany
        auto c = [sr] (double t) { return std::exp (-1.0 / (t * sr)); };
        ka = c (detail::dynAttack (f, std::clamp (b.q, kMinQ, kMaxQ)));
        ksa = c (0.0475); ksr = c (0.2425); kor = c (0.055);
        if (! keep) reset();
        fresh = true;                                    // (la corba ha pogut canviar: es torna a calcular)
    }
    void reset()
    {
        for (auto& v : st) v = {};
        p = 0; hold = 0; P = -40.0; fresh = true; T = 0; s = 0; o = 0;
    }
    double run (const float* L, const float* R, int len)
    {
        for (int i = 0; i < len; ++i)
        {
            double a = std::abs (detect (st[0], L[i]));
            if (R != nullptr) a = std::max (a, std::abs (detect (st[1], R[i])));
            // el pic, amb hold
            bool moved = fresh;
            if (a >= p) { moved = moved || a > p; p = a; hold = holdN; }
            else if (hold > 0) --hold;
            else { p = a + (p - a) * relK; moved = true; }
            // la corba (només quan canvia el pic o el llindar Auto)
            if (moved) { fresh = false; Ldb = 20.0 * std::log10 (std::max (p, 1e-9)); if (! autoThr) T = target (thr); }
            if (autoThr)
            {
                P = std::max (P - pDecay, Ldb);
                T = target (std::max (P, -40.0) - rng);
            }
            // el guany (dB de reducció o d'aument, >= 0): una etapa lenta i la sortida
            s = T + (T > s ? ksa : ksr) * (s - T);
            if (T > o) o = T + ka * (o - T);
            else { const double tg = std::max (T, s); o = tg + kor * (o - tg); }
        }
        return sign * o;
    }
    double delta() const { return sign * o; }

private:
    struct Svf { double ic1 = 0, ic2 = 0; };
    double detect (Svf& v, double x) const
    {
        const double v3 = x - v.ic2;
        const double v1 = a1 * v.ic1 + a2 * v3, v2 = v.ic2 + a2 * v.ic1 + a3 * v3;
        v.ic1 = 2.0 * v1 - v.ic1; v.ic2 = 2.0 * v2 - v.ic2;
        return mode == 0 ? k * v1 : mode == 1 ? v2 : x - k * v1 - v2;
    }
    double target (double th) const
    {
        const double x = Ldb - th;
        const double d = x < -0.5 * W ? 0.0 : x > 0.5 * W ? x : (x + 0.5 * W) * (x + 0.5 * W) / (2.0 * W);
        return std::min (d, rng);
    }
    int mode = 0;                                        // detector: 0 passa-banda, 1 passa-baix, 2 passa-alt
    double k = 1, a1 = 0, a2 = 0, a3 = 0;
    Svf st[2];
    int holdN = 48, hold = 0;
    double relK = 0.9, p = 0, Ldb = -180;
    bool fresh = true;
    bool autoThr = true;
    double thr = -30, rng = 0, sign = -1, W = 10, pDecay = 0, P = -40;
    double ka = 0, ksa = 0, ksr = 0, kor = 0, T = 0, s = 0, o = 0;
};

// L'EQ sencera d'una tira: les seccions de totes les bandes en cascada (double) i la dinàmica de les que en tenen.
// configure() i process() van al fil d'àudio: sense memòria nova.
class Eq
{
public:
    static constexpr int kMaxSections = kMaxBands * kMaxSos;
    static constexpr int kSub = 16;                      // cada quantes mostres es refan les bandes dinàmiques

    // Les bandes (les apagades no sonen). Les seccions que ja hi eren es queden l'estat (moure una banda no fa clics;
    // les noves comencen de zero); una banda que ja era dinàmica, també la dinàmica.
    void configure (const Band* bands, int count, double sampleRate)
    {
        fs = sampleRate > 0 ? sampleRate : 48000.0;
        const int was = n;
        n = 0; anyDyn = false;
        nb = std::min (count, kMaxBands);
        for (int i = 0; i < nb; ++i)
        {
            Slot& sl = slot[(size_t) i];
            const Band& b = bands[i];
            const bool dyn = isDynamic (b);
            const bool keep = dyn && sl.dyn && sl.band.shape == b.shape && sl.band.range * b.range > 0;
            sl.band = b; sl.first = n; sl.count = 0; sl.dyn = dyn;
            if (dyn) { dynamics[(size_t) i].setup (b, fs, keep); anyDyn = true; }
            if (! keep) sl.made = 0.0;
            if (! b.on || n + kMaxSos > kMaxSections) continue;
            Band d = b;
            if (dyn) d.g = b.g + sl.made;
            sl.count = design (d, fs, sos.data() + n);
            n += sl.count;
        }
        for (int i = nb; i < kMaxBands; ++i) slot[(size_t) i].dyn = false;
        for (int k = was; k < n; ++k) { stL[(size_t) k] = {}; stR[(size_t) k] = {}; }
    }
    void reset()
    {
        for (auto& s : stL) s = {};
        for (auto& s : stR) s = {};
        for (int i = 0; i < nb; ++i)
        {
            Slot& sl = slot[(size_t) i];
            if (! sl.dyn) continue;
            dynamics[(size_t) i].reset();
            sl.made = 0.0;
            if (sl.count > 0) design (sl.band, fs, sos.data() + sl.first);         // (les seccions, sense la variació)
        }
    }
    // R pot ser nullptr (mono)
    void process (float* L, float* R, int len)
    {
        if (n == 0 && ! anyDyn) return;
        for (int i0 = 0; i0 < len; i0 += anyDyn ? kSub : len)
        {
            const int m = anyDyn ? std::min (kSub, len - i0) : len;
            if (anyDyn)
                for (int b = 0; b < nb; ++b)
                {
                    Slot& sl = slot[(size_t) b];
                    if (! sl.dyn) continue;
                    const double d = dynamics[(size_t) b].run (L + i0, R != nullptr ? R + i0 : nullptr, m);
                    if (std::abs (d - sl.made) > 0.01 && sl.count > 0)
                    {
                        Band x = sl.band;
                        x.g = sl.band.g + d;
                        Sos tmp[kMaxSos];
                        if (design (x, fs, tmp) == sl.count) { std::copy (tmp, tmp + sl.count, sos.data() + sl.first); sl.made = d; }
                    }
                }
            for (int i = i0; i < i0 + m; ++i)
            {
                double x = L[i];
                for (int k = 0; k < n; ++k) x = tick (sos[(size_t) k], stL[(size_t) k], x);
                L[i] = (float) x;
                if (R != nullptr)
                {
                    double y = R[i];
                    for (int k = 0; k < n; ++k) y = tick (sos[(size_t) k], stR[(size_t) k], y);
                    R[i] = (float) y;
                }
            }
        }
    }
    // La variació dinàmica d'ara (dB) de la banda b (la de la llista de configure; 0: estàtica)
    double dynDb (int b) const { return b >= 0 && b < nb && slot[(size_t) b].dyn ? dynamics[(size_t) b].delta() : 0.0; }
    int sections() const { return n; }

private:
    struct Slot { Band band; int first = 0, count = 0; bool dyn = false; double made = 0.0; };
    std::array<Sos, kMaxSections> sos {};
    std::array<SosState, kMaxSections> stL {}, stR {};
    std::array<Slot, kMaxBands> slot {};
    std::array<Dynamics, kMaxBands> dynamics {};
    int n = 0, nb = 0;
    bool anyDyn = false;
    double fs = 48000.0;
};

} // namespace mixer::pq
