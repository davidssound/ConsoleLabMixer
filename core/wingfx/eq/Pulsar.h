// PULSAR - Pulsar (EQ passiva) (manual de la WING, capítol 11)
// Processador propi: les quatre corbes del Pultec EQP-1A (LO BOOST, LO ATTEN, HI BOOST, HI ATTEN), cada una amb una
// banda d'EQ que canvia de forma amb el potenciòmetre (com el circuit passiu). Ajustades amb mesures de l'UADx
// Pultec EQP-1A (fxprobe, novembre de 2026) a 30 Hz, 8 kHz i 10 kHz; les altres freqüències s'hi escalen.
// pultecEq() també la fa servir *VINTAGE* (strip/Vintage.h). La secció EQ5 (MEQ-5): pultecMeq5().
// HI WIDTH, LOW FREQ, HIGH FREQ i ATTEN FREQ comprovats amb la segona mesura (amb el realç pujat). Pendent: les
// combinacions (BOOST i ATTEN alhora).
#pragma once
#include "../Common.h"

namespace wing::fx {

// knob 0..10 -> freqüència (escala logarítmica), guany i Q d'una corba, interpolant entre els punts mesurats
struct PultecPoint { double k, f, g, q; };
inline void pultecBand (NativeCfg& n, int type, const std::vector<PultecPoint>& t, double knob, double fScale, double qScale)
{
    knob = std::clamp (knob, 0.0, 10.0);
    if (knob <= 0.0) return;
    double f = t.front().f, g = t.front().g * knob / t.front().k, q = t.front().q;      // de 0 al primer punt
    if (knob > t.front().k)
    {
        size_t i = 1;
        while (i + 1 < t.size() && knob > t[i].k) ++i;
        const PultecPoint& a = t[i - 1];
        const PultecPoint& b = t[i];
        const double u = std::clamp ((knob - a.k) / std::max (1e-9, b.k - a.k), 0.0, 1.0);
        f = std::exp (std::log (a.f) + (std::log (b.f) - std::log (a.f)) * u);
        g = a.g + (b.g - a.g) * u;
        q = a.q + (b.q - a.q) * u;
    }
    addBand (n, type, std::clamp (f * fScale, 10.0, 22000.0), g, q * qScale);
}

// L'EQ1 del Pultec: claus 1lb, 1latt, 1lf (20|30|60|100), 1hb, 1hw, 1hf (3k..16k), 1hatt, 1hattf (5k|10k|20k)
inline void pultecEq (const FxRead& r, NativeCfg& n)
{
    static const std::vector<PultecPoint> lfBoost { { 1, 3897, 0.1, 0.45 }, { 2, 2612, 0.5, 0.6 }, { 3, 756, 1.8, 0.5 }, { 4, 326, 4.3, 0.5 },
        { 5, 179, 7.8, 0.5 }, { 6, 125, 11.0, 0.5 }, { 7, 90.7, 14.2, 0.45 }, { 8, 80.5, 15.7, 0.45 }, { 9, 77.3, 16.3, 0.45 }, { 10, 77.3, 16.4, 0.45 } };
    static const std::vector<PultecPoint> lfAtten { { 1, 3897, -0.2, 0.5 }, { 2, 2317, -0.9, 0.5 }, { 3, 1000, -2.4, 0.5 }, { 4, 487, -5.1, 0.5 },
        { 5, 289.5, -8.6, 0.5 }, { 6, 194, -12.2, 0.5 }, { 7, 140.9, -15.8, 0.45 }, { 8, 120.1, -18.0, 0.45 }, { 9, 110.8, -19.2, 0.45 }, { 10, 106.5, -19.7, 0.45 } };
    static const std::vector<PultecPoint> hfBoost { { 1, 8640, 1.0, 2.5 }, { 2, 8640, 1.7, 1.0 }, { 3, 8640, 2.7, 0.7 }, { 4, 8640, 3.9, 0.6 },
        { 5, 8640, 5.1, 0.5 }, { 6, 8640, 6.6, 0.45 }, { 7, 8640, 8.6, 0.45 }, { 8, 8640, 11.0, 0.45 }, { 9, 8640, 14.6, 0.5 }, { 10, 8640, 20.1, 0.6 } };
    static const std::vector<PultecPoint> hfAtten { { 1, 4394, -0.4, 0.45 }, { 2, 2612, -1.0, 0.5 }, { 3, 2139, -1.8, 0.5 }, { 4, 1974, -2.9, 0.5 },
        { 5, 1823, -4.2, 0.5 }, { 6, 1823, -5.4, 0.5 }, { 7, 1897, -7.0, 0.5 }, { 8, 2139, -9.2, 0.5 }, { 9, 2612, -12.8, 0.45 }, { 10, 3457, -18.7, 0.45 } };
    auto sel = [&] (const char* key, const char* def) { const std::string t = r.text (key); return parseHz (t.empty() ? def : t); };
    const double lf = sel ("1lf", "30"), hf = sel ("1hf", "10k"), af = sel ("1hattf", "20k");
    // HI WIDTH (mesurat amb l'"HF Q" de l'UADx, HI BOOST a 6,5): la taula de HI BOOST és l'amplada mínima (0); com més
    // amplada, més ample (Q x0,56 a 10) i més baix (guany x0,59 a 10)
    const double width = std::clamp (r.num ("1hw", 5), 0.0, 10.0);
    const double wq = lerpTable ({ { 0, 1.0 }, { 1, 0.89 }, { 2, 0.78 }, { 4, 0.78 }, { 5, 0.67 }, { 8, 0.67 }, { 9, 0.56 }, { 10, 0.56 } }, width);
    const double wg = lerpTable ({ { 0, 1.0 }, { 1, 0.92 }, { 2, 0.84 }, { 3, 0.81 }, { 4, 0.78 }, { 5, 0.73 }, { 6, 0.70 }, { 7, 0.70 }, { 8, 0.68 }, { 9, 0.62 }, { 10, 0.59 } }, width);
    pultecBand (n, kLShv, lfBoost, r.num ("1lb", 0), lf / 30.0, 1.0);
    pultecBand (n, kLShv, lfAtten, r.num ("1latt", 0), lf / 30.0, 1.0);
    {
        const int before = n.nb;
        pultecBand (n, kPEQ, hfBoost, r.num ("1hb", 0), hf / 8000.0, wq);
        if (n.nb > before) n.b[(size_t) n.nb - 1].g = (float) (n.b[(size_t) n.nb - 1].g * wg);
    }
    pultecBand (n, kHShv, hfAtten, r.num ("1hatt", 0), af / 10000.0, 1.0);
}

// La secció EQ5 (MEQ-5): realç de mitjos-greus, retall de mitjos i realç de mitjos-aguts. Mesurada amb l'UADx Pultec
// MEQ-5 (ajust d'una campana a cada posició del control, error < 0,25 dB): el guany i la Q per a cada valor de 0 a 10
// (com més realç, més ample, com en una EQ passiva).
inline void pultecMeq5 (const FxRead& r, NativeCfg& n)
{
    auto freqOf = [&] (const char* key, double def)
    {
        std::string t = r.text (key);
        if (t.empty()) return def;
        double f = std::atof (t.c_str());
        if (t.find ('k') != std::string::npos) { const auto k = t.find ('k'); f = std::atof (t.substr (0, k).c_str()) * 1000.0; if (k + 1 < t.size()) f += std::atof (t.substr (k + 1).c_str()) * 100.0; }
        return f > 0 ? f : def;
    };
    const double lb = std::clamp (r.num ("5lb", 0), 0.0, 10.0), md = std::clamp (r.num ("5md", 0), 0.0, 10.0), hb = std::clamp (r.num ("5hb", 0), 0.0, 10.0);
    if (lb > 0.01)
        addBand (n, kPEQ, freqOf ("5lf", 300),
                 lerpTable ({ { 0, 0 }, { 1, 1.0 }, { 2, 1.7 }, { 3, 2.4 }, { 4, 3.3 }, { 5, 4.3 }, { 6, 5.3 }, { 7, 6.8 }, { 8, 7.8 }, { 9, 9.6 }, { 10, 10.4 } }, lb),
                 lerpTable ({ { 1, 2.5 }, { 2, 1.4 }, { 3, 1.0 }, { 4, 0.8 }, { 5, 0.7 }, { 6, 0.6 }, { 7, 0.6 }, { 8, 0.5 }, { 10, 0.5 } }, lb));
    // Segons la freqüència (Waves PuigTec MEQ5, amb el control a 7): el retall de mitjos és més estret i menys fons als
    // aguts (Q x1,5 i guany x0,65 a 7 kHz, respecte a 700 Hz); el realç d'aguts, més estret com més amunt (Q x2 a 4-5 kHz)
    const double fm = freqOf ("5mf", 1000), fh = freqOf ("5hf", 3000), lm = std::log10 (fm), lh = std::log10 (fh);
    const double mq = lerpTable ({ { std::log10 (200.0), 0.8 }, { std::log10 (500.0), 0.7 }, { std::log10 (700.0), 1.0 }, { std::log10 (1000.0), 1.0 },
                                   { std::log10 (1500.0), 0.85 }, { std::log10 (3000.0), 1.0 }, { std::log10 (4000.0), 1.2 }, { std::log10 (5000.0), 1.2 },
                                   { std::log10 (7000.0), 1.5 } }, lm);
    const double mg = lerpTable ({ { std::log10 (4000.0), 1.0 }, { std::log10 (5000.0), 0.78 }, { std::log10 (7000.0), 0.65 } }, lm);
    const double hq = lerpTable ({ { std::log10 (1500.0), 1.0 }, { std::log10 (3000.0), 1.2 }, { std::log10 (4000.0), 2.0 } }, lh);
    if (md > 0.01)
        addBand (n, kPEQ, fm,
                 mg * lerpTable ({ { 0, 0 }, { 1, -0.4 }, { 2, -1.4 }, { 3, -2.8 }, { 4, -4.9 }, { 5, -7.2 }, { 6, -8.4 }, { 7, -9.8 }, { 8, -10.1 }, { 9, -11.0 }, { 10, -11.0 } }, md),
                 mq * lerpTable ({ { 1, 0.8 }, { 2, 0.7 }, { 3, 0.6 }, { 4, 0.7 }, { 5, 0.8 }, { 6, 0.8 }, { 7, 0.9 }, { 8, 0.9 }, { 10, 1.0 } }, md));
    if (hb > 0.01)
        addBand (n, kPEQ, fh,
                 lerpTable ({ { 0, 0 }, { 1, 0.4 }, { 2, 0.9 }, { 3, 1.6 }, { 4, 2.7 }, { 5, 3.4 }, { 6, 4.6 }, { 7, 5.5 }, { 8, 6.8 }, { 9, 7.7 }, { 10, 8.3 } }, hb),
                 hq * lerpTable ({ { 1, 2.0 }, { 2, 1.4 }, { 3, 1.2 }, { 4, 1.2 }, { 5, 1.0 }, { 6, 1.0 }, { 7, 0.9 }, { 8, 0.9 }, { 9, 0.8 }, { 10, 0.8 } }, hb));
}

inline bool pulsarNative (const FxRead& r, NativeCfg& n)
{
    const bool eq1 = r.flag ("eq1", true), eq5 = r.flag ("eq5", true);
    n.eqOn = eq1 || eq5;
    if (eq1) pultecEq (r, n);
    if (eq5) pultecMeq5 (r, n);
    return true;
}

inline FxModel pulsar()
{
    return withExtra (nativeModel ("PULSAR", "Pulsar (EQ passiva)", "EQ", {
        B ("eq1", "EQ1", true, none),
        P ("1lb", "LO BOOST", 0, 10, 0, false, "", none),
        P ("1latt", "LO ATTEN", 0, 10, 0, false, "", none),
        E ("1lf", "LO FREQ", "20|30|60|100", 1, none),
        P ("1hw", "HI WIDTH", 0, 10, 5, false, "", none),
        P ("1hb", "HI BOOST", 0, 10, 0, false, "", none),
        E ("1hf", "HI FREQ", "3k|4k|5k|8k|10k|12k|16k", 4, none),
        P ("1hatt", "HI ATTEN", 0, 10, 0, false, "", none),
        E ("1hattf", "ATTEN FREQ", "5k|10k|20k", 2, none),
        B ("eq5", "EQ5", true, none),
        P ("5lb", "LO (EQ5)", 0, 10, 0, false, "", none),
        E ("5lf", "LO FREQ (EQ5)", "200|300|500|700|1k", 1, none),
        P ("5md", "MID (EQ5)", 0, 10, 0, false, "", none),
        E ("5mf", "MID FREQ (EQ5)", "200|300|500|700|1k|1k5|2k|3k|4k|5k|7k", 4, none),
        P ("5hb", "HI (EQ5)", 0, 10, 0, false, "", none),
        E ("5hf", "HI FREQ (EQ5)", "1k5|2k|3k|4k|5k", 2, none) }, pulsarNative),
        // Extra: MIX (no s'emula). SUPOSICIÓ: el rang (0-200 %) és el de les altres EQ de la WING.
        {
        P ("mix", "MIX", 0, 200, 100, false, "%", none) });
}

} // namespace wing::fx
