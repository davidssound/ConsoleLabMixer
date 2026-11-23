// wingdyn/La2aCircuit.h - El LA-2A fet a partir de l'esquema (Teletronix "Leveling Amplifier", plànol C-10953,
// 8-8-1968: Esquemes/la2a_1968.jpg). És el model "LA-2A (circuit)" dels llocs GATE i COMP de Console Lab
// (wingdyn/Circuits.h): té els controls del LA Leveler i a la memòria
// de la WING es desa com a LA Leveler, amb la marca de Console Lab.
//
// El camí del senyal, com a l'esquema:
//   T1 (UTC A-10) -> R6 68K -> node B -> [T4: fotoresistència (LDR) a massa, en paral·lel amb R1 100K (GAIN)]
//   -> R1 (GAIN) -> V1 12AX7 (dues etapes) -> V2 12BH7 -> T2 (UTC A-24) -> sortida
// La cadena lateral surt del node B, abans del GAIN (per això el GAIN no canvia la compressió: ho confirma la mesura):
//   R2 (PEAK REDUCTION) -> V3 12AX7 (dues etapes) -> V4 6AQ5 -> C11 -> panell electroluminescent (EL) de la T4
// El panell fa llum amb la tensió alterna (sense rectificador: la llum batega al doble de la freqüència) i la llum
// baixa la resistència de la LDR, que fa de divisor amb R6. És un llaç de realimentació: la reducció depèn del senyal
// que ja ha passat per la cèl·lula.
//
// Què surt de l'esquema i què no:
//   - De l'esquema: la topologia (realimentació des del node B), el divisor R6 / LDR / R1 (A0 = 1 + R6/R1), el panell
//     EL alimentat en alterna (la LDR segueix l'ondulació: distorsió als greus quan comprimeix), la saturació de V4
//     (sostre de la llum: la reducció màxima s'aplana), la sortida amb V2 i T2 (saturació i harmònics parells).
//   - No hi surt (constants ajustades amb mesures de l'UADx LA-2A Gray, fxprobe, 22-11-2026): la forma del
//     potenciòmetre de PEAK REDUCTION i de GAIN (taules de Circuits.h), la llum del panell segons la tensió (exponent),
//     la resposta de la LDR (exponent i temps), la resposta en freqüència de la cadena lateral i el nivell on
//     satura la sortida.
//   - LIMIT / COMPRESS (SW3, amb R7 1K-2,7K): a l'esquema no es veu prou bé on va. SUPOSICIÓ: en LIMIT, una part del
//     senyal d'abans de la cèl·lula també va a la cadena lateral (una mica de "feed-forward"). Dona el que mesura el
//     plugin: comença a comprimir al mateix lloc però amb més relació (8,8:1 contra 4,6:1).
//   - El R37 (LIM RESP, l'èmfasi d'aguts de la cadena lateral) no hi és: és un ajust intern, no un control del panell, i
//     a l'UADx Gray l'Emphasis no canvia la mesura.
// Error contra l'UADx LA-2A Gray: corba estàtica a 1 kHz, 0,2-0,4 dB (PEAK 20 a 100); de 50 Hz a 10 kHz, 0,3-0,9 dB;
// LIMIT 8,6:1 (plugin 8,8:1); atac (63 %) igual; distorsió dels greus comprimint, 1,7 % (plugin 2,0 %) a 50 Hz.
// No fa igual: l'alliberament (el plugin torna més de pressa com més reducció: 185 / 135 / 100 ms al 63 % a PEAK
// 30 / 50 / 80; aquest, 136 / 153 / 176 ms; la cua del 90 %, 0,5 s contra 0,3-1 s) ni la compressió de més quan la
// sortida del plugin satura (per sobre de +6 dBFS).
#pragma once
#include <algorithm>
#include <array>
#include <cmath>

namespace wing {

// Ajustos del LA-2A per al model del circuit. scDb: guany de la cadena lateral (R2, PEAK REDUCTION) en dB;
// outDb: guany total sense compressió (R1, GAIN); limit: LIMIT (si no, COMPRESS)
struct La2aCfg { bool on = false; float scDb = 0.0f, outDb = 0.0f; bool limit = false; };

class La2aCircuit
{
public:
    // Constants del model. Les de components surten de l'esquema; les altres, de l'ajust amb l'UADx LA-2A Gray.
    struct Tune
    {
        double t1Hz = 1.0, t2Hz = 1.5;           // transformadors: tall de greus (fase mesurada: +6,9 graus a 20 Hz)
        double scHpHz = 0.46, scLpHz = 11800.0;  // cadena lateral: acoblament (C6 i els condensadors de V3) i aguts
        double scRefDb = -3.0;                    // nivell de la cadena lateral (guany de V3/V4; R2 va a part, scDb)
        double v4Sat = 4.16;                     // on satura V4 (dB sobre scRefDb): sostre de la llum
        double elExp = 6.72;                     // llum del panell EL ~ tensió^elExp (zona del llindar del panell: molt dreta)
        double elMs = 0.02;                      // persistència del fòsfor (gairebé res: la llum batega amb el senyal)
        // LDR (CdS): la llum genera portadors i es recombinen, més de pressa com més n'hi ha (fins a un màxim):
        //   dG/dt = alpha * llum - G * (r0 + rMax * G / (G + gK))
        //   (G = conductància de la LDR x R6 / (1 + R6/R1): el guany del divisor, relatiu al de sense llum, és 1 / (1 + G))
        // Puja de pressa amb molta llum; en baixar fa les dues etapes del LA-2A: ràpida amb molta reducció (fins a uns
        // 20 /s: 1,7 dB cada 10 ms) i lenta al final (r0)
        double alpha = 1000.0, r0 = 2.39, rMax = 15.8, gK = 0.25;
        // Trampes del CdS: una part de la conductància segueix la ràpida a poc a poc (puja en desenes de ms, baixa en
        // segons). És la "memòria" de la cèl·lula: després de molta compressió, l'última part torna lenta
        double slowW = 0.20, slowAttMs = 950.0, slowRelMs = 340.0;
        double ffLimit = 0.025;                  // LIMIT: part del senyal d'abans de la cèl·lula a la cadena lateral
        double outClip = 1.85;                   // sortida (V2/T2): on satura (pic; +5,3 dBFS)
        double outSoft = 6.0;                    // forma de la saturació (com més, més dura)
        double outH2 = 0.0195;                   // asimetria (2n harmònic: 0,13 % a -12 dBFS de sortida)
        double hfHz = 20000.0, hfDb = 0.9, hfQ = 0.6;   // la pujada d'aguts de la sortida (+0,8 dB a 20 kHz)
    };
    static Tune& tune() { static Tune t; return t; }

    void configure (const La2aCfg& c, double sampleRate)
    {
        cfg = c; fs = sampleRate;
        const Tune& t = tune();
        scGain = std::pow (10.0, (c.scDb + t.scRefDb) / 20.0);
        outGain = std::pow (10.0, c.outDb / 20.0);
        v4 = std::pow (10.0, (t.scRefDb + t.v4Sat) / 20.0);
        auto onePole = [this] (double hz) { return std::exp (-2.0 * M_PI * hz / fs); };
        t1 = onePole (t.t1Hz); t2 = onePole (t.t2Hz);
        scHp = onePole (t.scHpHz); scLp = onePole (t.scLpHz);
        el = 1.0 - std::exp (-1000.0 / (t.elMs * fs));
        dt = 1.0 / fs;
        kSlowA = 1.0 - std::exp (-1000.0 / (t.slowAttMs * fs));
        kSlowR = 1.0 - std::exp (-1000.0 / (t.slowRelMs * fs));
        // pujada d'aguts (RBJ, campana)
        {
            const double A = std::pow (10.0, t.hfDb / 40.0), w0 = 2.0 * M_PI * std::min (t.hfHz, 0.45 * fs) / fs;
            const double al = std::sin (w0) / (2.0 * t.hfQ), cw = std::cos (w0), n0 = 1.0 + al / A;
            hb0 = (1.0 + al * A) / n0; hb1 = -2.0 * cw / n0; hb2 = (1.0 - al * A) / n0; ha1 = -2.0 * cw / n0; ha2 = (1.0 - al / A) / n0;
        }
    }

    void reset()
    {
        g = m = light = 0.0;
        for (auto& ch : st) ch = Chan();
    }

    // Una mostra estèreo (les dues cadenes laterals encenen el mateix panell: estèreo enllaçat)
    void process (float& l, float& r)
    {
        const Tune& t = tune();
        const double a = 1.0 / (1.0 + g + t.slowW * m);         // divisor R6 / (LDR || R1): 1 sense llum
        double drive = 0.0;
        float* io[2] = { &l, &r };
        for (int c = 0; c < 2; ++c)
        {
            Chan& h = st[c];
            // T1: tall de greus
            const double x = *io[c];
            const double xin = x - h.t1x + t1 * h.t1y; h.t1x = x; h.t1y = xin;
            const double vb = xin * a;                            // node B
            // cadena lateral: R2 -> V3 -> V4 (amb el tall de greus i d'aguts) -> panell EL
            double sc = vb + (cfg.limit ? t.ffLimit * xin : 0.0);
            const double hp = sc - h.scx + scHp * h.scy; h.scx = sc; h.scy = hp;
            h.sclp = hp + (h.sclp - hp) * scLp;
            const double d = v4 * std::tanh (h.sclp * scGain / v4);
            drive = std::max (drive, std::abs (d));
            // sortida: GAIN, V1/V2 (saturació), pujada d'aguts, T2
            double y = vb * outGain / t.outClip;
            y = t.outClip * sat (y + t.outH2 * y * y, t.outSoft);
            const double z = hb0 * y + h.hz1; h.hz1 = hb1 * y - ha1 * z + h.hz2; h.hz2 = hb2 * y - ha2 * z;
            const double o = z - h.t2x + t2 * h.t2y; h.t2x = z; h.t2y = o;
            *io[c] = (float) o;
        }
        // panell EL: llum ~ tensió^elExp, amb la persistència del fòsfor
        const double lt = std::pow (drive, t.elExp);
        light += (lt - light) * el;
        // LDR: generació per la llum i recombinació
        // (semi-implícit: estable i sempre positiu encara que la llum sigui molt forta)
        g = (g + dt * t.alpha * light) / (1.0 + dt * (t.r0 + t.rMax * g / (g + t.gK)));
        m += (g - m) * (g > m ? kSlowA : kSlowR);
        atten = (float) (1.0 / (1.0 + g + t.slowW * m));
    }

    float attenuation() const { return atten; }        // guany de la cèl·lula (1 = sense reducció)

    // La corba estàtica (sortida en dB per a una entrada en dB), per als gràfics: es simula el circuit amb una escala
    // de sinus d'1 kHz (de -60 a +12 dBFS, 2 dB per graó, 75 ms cada un). Es desa (les últimes 8 configuracions) per no repetir-ho.
    static float staticDb (const La2aCfg& c, float in)
    {
        struct Entry { La2aCfg cfg; std::array<float, 37> out {}; bool used = false; };
        static std::array<Entry, 8> cache;
        static int next = 0;
        auto same = [] (const La2aCfg& a, const La2aCfg& b) { return a.scDb == b.scDb && a.outDb == b.outDb && a.limit == b.limit; };
        Entry* e = nullptr;
        for (auto& x : cache) if (x.used && same (x.cfg, c)) e = &x;
        if (e == nullptr)
        {
            e = &cache[(size_t) next]; next = (next + 1) % (int) cache.size();
            e->cfg = c; e->used = true;
            La2aCircuit sim; sim.configure (c, 48000.0); sim.reset();
            const int hold = 3600, meas = 960;                  // 75 ms per graó; es mesuren els últims 20 ms
            long n = 0;
            for (size_t k = 0; k < e->out.size(); ++k)
            {
                const double a = std::pow (10.0, (-60.0 + 2.0 * (double) k) / 20.0);
                double si = 0.0, so = 0.0;
                for (int i = 0; i < hold; ++i, ++n)
                {
                    float l = (float) (a * std::sin (2.0 * M_PI * 1000.0 * (double) n / 48000.0)), r = l;
                    const double x = l;
                    sim.process (l, r);
                    if (i >= hold - meas) { si += x * x; so += (double) l * l; }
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
    static double sat (double u, double n) { return u / std::pow (1.0 + std::pow (std::abs (u), n), 1.0 / n); }

    struct Chan { double t1x = 0, t1y = 0, scx = 0, scy = 0, sclp = 0, hz1 = 0, hz2 = 0, t2x = 0, t2y = 0; };
    La2aCfg cfg;
    double fs = 48000.0, scGain = 1.0, outGain = 1.0, v4 = 1.0;
    double t1 = 0, t2 = 0, scHp = 0, scLp = 0, el = 1, dt = 1.0 / 48000.0, kSlowA = 1, kSlowR = 1;
    double hb0 = 1, hb1 = 0, hb2 = 0, ha1 = 0, ha2 = 0;
    double g = 0.0, m = 0.0, light = 0.0;
    Chan st[2];
    float atten = 1.0f;
};

} // namespace wing
