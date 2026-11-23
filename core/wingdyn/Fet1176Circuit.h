// wingdyn/Fet1176Circuit.h - El 1176 fet a partir de l'esquema: el FET/RACK D, clon de l'UREI 1176LN Rev D (esquema
// "FET_RACK_D_v1.11", Analog / MNATS, 2016). És la traducció a C++ d'Esquemes/fet_rack_d.py (l'algorisme del David).
// És el model "1176 (circuit)" dels llocs GATE i COMP de Console Lab (wingdyn/Circuits.h): té els controls del 76 Limiter
// Amp i a la memòria de la WING es desa com a 76 Limiter Amp, amb la marca de Console Lab.
//
//   x --[INPUT]-- R5 27k --+--[Preamp Q2/Q3/Q14]--+--[OUTPUT R23]--[Line amp Q4-Q6, T2]-- y
//                          |                      |
//                  Q1 2N5457 (FET a massa)        +-> cadena lateral (realimentació, abans del pot de sortida)
//                          ^ porta                        |
//                          |                     divisor de RATIO R22/R21/R20/R19/R78
//                 C22 0,22 uF (node de control)           |
//                          ^                     amplificador de GR Q7-Q10
//         R55 ATTACK + (R54 || C27)                       |
//                          ^                     rectificador d'ona completa CR2/CR3
//                          +-------- díode <---- referit al biaix (cadena R58/R61..R64)
//         R57 + R56 RELEASE: descàrrega de C22
//
// Unitats normalitzades: c = k·Vc, w = k·Vdrain, k = 2·R5·Idss/Vp^2.
//   FET (llei quadràtica, porta realimentada amb alpha·Vds pel trim "Linearity"):
//       x_w - w = 1/2·[ max(c + alpha·w, 0)^2 - max(c + (alpha-1)·w, 0)^2 ]      (alpha = 1/2 i poc senyal: w = x_w / (1 + c))
//   Detector: e = Kd · tap(RATIO) · |w| - theta(RATIO)
//   Temps (Euler implícit): C27·du/dt = i - u/R54;  C22·dc/dt = i - c/Rrel;  i = max(0, (e - u - c) / (Rs + R55))
//
// Valors de l'esquema: R5, C22, R54, C27, R55 (25k), R56 (5M), R57, el divisor de RATIO i la cadena de biaix.
// Ajustats (no surten a l'esquema: depenen de l'alimentació del biaix i dels transistors): THETA0 i THETAB (relació
// secant 4:1 i 20:1 als primers 10 dB), W_TH (nivell al llindar del 4:1) i RS (impedància del rectificador, estimada).
// Amb això, 8:1 fa 9,4:1 i 12:1 fa 12,5:1, sols, per les resistències. Els potenciòmetres d'ATTACK i RELEASE són lineals
// (la llista de components no en diu la corba).
// Nivells: amb INPUT = 0 dB, el llindar del 4:1 és a -24 dBFS (pic) i el guany sense compressió és INPUT + OUTPUT.
// Treballa a 4 vegades la freqüència de mostreig (com el Python); els filtres del canvi de freqüència fan ~0,66 ms de retard.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>

namespace wing {

// Els controls del 1176: INPUT i OUTPUT (dB), ATTACK i RELEASE (1..7, 7 = el més ràpid), RATIO 0..4 = 4, 8, 12, 20, ALL
struct Fet1176Cfg { bool on = false; float inDb = 0.0f, outDb = 0.0f, attack = 4.0f, release = 4.0f; int ratio = 0; };

class Fet1176Circuit
{
public:
    // Components (esquema)
    static constexpr double C22 = 0.22e-6, R54 = 470.0, C27 = 0.022e-6, R55max = 25e3, R56max = 5e6, R57 = 270e3;
    static constexpr double RS = 100.0;                  // impedància de font del rectificador (estimada)
    static constexpr double ALPHA = 0.5;                 // trim "Linearity" (R86) ben ajustat
    static constexpr double CMAX = 144.0;                // porta a +0,5 V (el díode porta-canal condueix)
    // Calibratge (vegeu la capçalera)
    static constexpr double THETA0 = 9.2875, THETAB = 47.046, W_TH = 1.15, IN_HEADROOM_DB = 24.0;
    static constexpr int OS = 4, TAPS = 128;
    static constexpr int kLatency = (TAPS - 1) / OS;     // retard dels dos filtres (mostres, arrodonit): per compensar-lo a les mesures

    // Divisor de RATIO a l'entrada de la cadena lateral (R22 a baix, el senyal per R78)
    static double scTap (int r)
    {
        const double r22 = 47e3, r21 = 56e3, r20 = 56e3, r19 = 68e3, r78 = 56e3, tot = r22 + r21 + r20 + r19 + r78;
        switch (r)
        {
            case 1:  return (r22 + r21) / tot;
            case 2:  return (r22 + r21 + r20) / tot;
            case 3:  return (r22 + r21 + r20 + r19) / tot;
            case 4:  return r22 / (r22 + r78);           // tots els botons: R21..R19 curtcircuitades
            default: return r22 / tot;
        }
    }
    // Cadena de biaix del rectificador (llindar): fracció des de R58
    static double biasF (int r)
    {
        const double r58 = 150, r61 = 470, r62 = 560, r63 = 1500, r64 = 1500, tot = r58 + r61 + r62 + r63 + r64;
        switch (r)
        {
            case 1:  return (r58 + r61) / tot;
            case 2:  return (r58 + r61 + r62) / tot;
            case 3:  return (r58 + r61 + r62 + r63) / tot;
            case 4:  return r58 / (r58 + r64);
            default: return r58 / tot;
        }
    }
    static double theta (int r) { return THETA0 + THETAB * biasF (r); }
    static double pot (double knob, double rmax) { return rmax * (7.0 - std::clamp (knob, 1.0, 7.0)) / 6.0; }

    void configure (const Fet1176Cfg& c, double fs)
    {
        cfg = c;
        const int r = std::clamp (c.ratio, 0, 4);
        tap = scTap (r); th = theta (r);
        kd = theta (0) / (scTap (0) * W_TH);
        const double T = 1.0 / (fs * OS);
        const double ra = RS + pot (c.attack, R55max), rr = R57 + pot (c.release, R56max);
        G = 1.0 / ra;
        cT27 = C27 / T; cT22 = C22 / T;
        a11 = cT27 + G + 1.0 / R54;
        a22 = cT22 + G + 1.0 / rr;
        det = a11 * a22 - G * G;
        d27 = std::exp (-T / (R54 * C27));
        dRr = std::exp (-T / (rr * C22));
        inScale = W_TH * std::pow (10.0, (IN_HEADROOM_DB + c.inDb) / 20.0);
        outScale = std::pow (10.0, (c.outDb - IN_HEADROOM_DB) / 20.0) / W_TH;
        // Filtre del canvi de freqüència: sinc amb finestra de Kaiser (beta 8, ~80 dB), tall a fs/2: pla fins a 20 kHz
        // i les imatges per sobre de fs - 20 kHz, fora
        auto i0 = [] (double x) { double s = 1.0, t = 1.0; for (int k = 1; k < 30; ++k) { t *= (x / (2.0 * k)) * (x / (2.0 * k)); s += t; } return s; };
        const double fc = 0.5 / OS, beta = 8.0;
        double sum = 0.0;
        for (int i = 0; i < TAPS; ++i)
        {
            const double m = i - 0.5 * (TAPS - 1), x = 2.0 * fc * m, q = 2.0 * i / (TAPS - 1) - 1.0;
            const double sinc = std::abs (x) < 1e-12 ? 1.0 : std::sin (M_PI * x) / (M_PI * x);
            h[(size_t) i] = 2.0 * fc * sinc * i0 (beta * std::sqrt (std::max (0.0, 1.0 - q * q))) / i0 (beta);
            sum += h[(size_t) i];
        }
        for (auto& v : h) v /= sum;
    }

    void reset()
    {
        u = c = 0.0;
        for (auto& ch : st) ch = Chan();
    }

    // Una mostra estèreo (cadena lateral enllaçada: mana el canal més alt)
    void process (float& l, float& r)
    {
        float* io[2] = { &l, &r };
        for (int ch = 0; ch < 2; ++ch)
        {
            Chan& s = st[ch];
            s.xin[(size_t) s.xpos] = *io[ch] * inScale;
            s.xpos = (s.xpos + 1) % (TAPS / OS);
        }
        for (int k = 0; k < OS; ++k)
        {
            double peak = 0.0;
            for (int ch = 0; ch < 2; ++ch)
            {
                Chan& s = st[ch];
                // pujada de freqüència (polifàsica): y[4n+k] = 4 · sum_m h[k + 4m] · x[n - m]
                double xw = 0.0;
                for (int m = 0; m < TAPS / OS; ++m)
                    xw += h[(size_t) (k + OS * m)] * s.xin[(size_t) ((s.xpos - 1 - m + 2 * (TAPS / OS)) % (TAPS / OS))];
                xw *= OS;
                const double w = s.w = fetW (xw, s.w);
                s.yo[(size_t) s.ypos] = w;
                s.ypos = (s.ypos + 1) % TAPS;
                peak = std::max (peak, std::abs (w));
            }
            detect (peak);
        }
        // baixada de freqüència
        for (int ch = 0; ch < 2; ++ch)
        {
            Chan& s = st[ch];
            double y = 0.0;
            for (int i = 0; i < TAPS; ++i) y += h[(size_t) i] * s.yo[(size_t) ((s.ypos - 1 - i + 2 * TAPS) % TAPS)];
            *io[ch] = (float) (y * outScale);
        }
        atten = (float) (1.0 / (1.0 + c));
    }

    float attenuation() const { return atten; }        // guany del FET (1 = sense reducció)

    // La corba estàtica (sortida en dB per a una entrada en dB), per als gràfics: es simula el nucli del circuit (a 4x,
    // sense els filtres) amb una escala de sinus d'1 kHz (de -60 a +12 dBFS, 2 dB per graó, 25 ms cada un). Es desa (les
    // últimes 8 configuracions) per no repetir-ho.
    static float staticDb (const Fet1176Cfg& c, float in)
    {
        struct Entry { Fet1176Cfg cfg; std::array<float, 37> out {}; bool used = false; };
        static std::array<Entry, 8> cache;
        static int next = 0;
        auto same = [] (const Fet1176Cfg& a, const Fet1176Cfg& b) { return a.inDb == b.inDb && a.outDb == b.outDb && a.attack == b.attack && a.release == b.release && a.ratio == b.ratio; };
        Entry* e = nullptr;
        for (auto& x : cache) if (x.used && same (x.cfg, c)) e = &x;
        if (e == nullptr)
        {
            e = &cache[(size_t) next]; next = (next + 1) % (int) cache.size();
            e->cfg = c; e->used = true;
            Fet1176Circuit sim; sim.configure (c, 48000.0); sim.reset();
            const int hold = 1200 * OS, meas = 480 * OS;        // 25 ms per graó; es mesuren els últims 10 ms
            long n = 0;
            double w = 0.0;
            for (size_t k = 0; k < e->out.size(); ++k)
            {
                const double a = std::pow (10.0, (-60.0 + 2.0 * (double) k) / 20.0);
                double si = 0.0, so = 0.0;
                for (int i = 0; i < hold; ++i, ++n)
                {
                    const double x = a * std::sin (2.0 * M_PI * 1000.0 * (double) n / (48000.0 * OS));
                    w = sim.fetW (x * sim.inScale, w);
                    sim.detect (std::abs (w));
                    if (i >= hold - meas) { si += x * x; so += (w * sim.outScale) * (w * sim.outScale); }
                }
                e->out[k] = (float) (-60.0 + 2.0 * (double) k + 10.0 * std::log10 (std::max (1e-20, so) / std::max (1e-20, si)));
            }
        }
        const float p = std::clamp ((in + 60.0f) / 2.0f, 0.0f, 36.0f);
        const int i = std::min (35, (int) p);
        const float f = p - (float) i;
        return e->out[(size_t) i] + f * (e->out[(size_t) i + 1] - e->out[(size_t) i]) + (in - std::clamp (in, -60.0f, 12.0f));
    }

private:
    // FET: resol x_w - w = i_fet(w, c) per Newton (la funció és monòtona), des de l'última w
    double fetW (double xw, double w) const
    {
        for (int it = 0; it < 3; ++it)
        {
            const double a = c + ALPHA * w, b = c + (ALPHA - 1.0) * w;
            const double ap = a > 0.0 ? a : 0.0, bp = b > 0.0 ? b : 0.0;
            w -= (w + 0.5 * (ap * ap - bp * bp) - xw) / (1.0 + ALPHA * ap + (1.0 - ALPHA) * bp);
        }
        return w;
    }
    // Detector i xarxa de temps, una mostra a 4x (Euler implícit, amb el díode en conducció; si no condueix, descàrrega)
    void detect (double peak)
    {
        const double e = kd * tap * peak - th;
        const double b1 = cT27 * u + G * e, b2 = cT22 * c + G * e;
        double u1 = (a22 * b1 - G * b2) / det, c1 = (a11 * b2 - G * b1) / det;
        if (e - u1 - c1 <= 0.0) { u1 = u * d27; c1 = c * dRr; }
        u = u1;
        c = std::clamp (c1, 0.0, CMAX);
    }
    struct Chan { std::array<double, TAPS / OS> xin {}; std::array<double, TAPS> yo {}; int xpos = 0, ypos = 0; double w = 0.0; };
    Fet1176Cfg cfg;
    std::array<double, TAPS> h {};
    double tap = 0, th = 0, kd = 0, G = 0, cT27 = 0, cT22 = 0, a11 = 0, a22 = 0, det = 1, d27 = 0, dRr = 0, inScale = 1, outScale = 1;
    double u = 0.0, c = 0.0;
    Chan st[2];
    float atten = 1.0f;
};

} // namespace wing
