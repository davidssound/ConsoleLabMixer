// XarxaPont.h - El pont amb correcció de deriva del servei de les targetes (clmxarxad): passa el so d'un rellotge a un
// altre (d'una targeta a la xarxa, o de la xarxa a una targeta) quan no van exactament a la mateixa velocitat. La
// targeta mestra no en fa servir (la xarxa va amb el seu rellotge: hi va a la mostra, amb un TxRing); les altres, sí.
// Sense CoreAudio (les proves el fan servir sol).
//
// L'escriptor (el fil d'E/S d'un costat) hi deixa les mostres al seu ritme, en blocs, amb l'hora (host) de la primera.
// El lector (el de l'altre costat) en treu al seu ritme, remostrejant: un filtre sinc enfinestrat (Kaiser, 48
// coeficients, 512 fases interpolades; uns -95 dB) llegeix a posicions fraccionàries, i la posició avança ratio mostres de
// l'escriptor per cada mostra que treu. La ratio és la prevista (la relació entre els dos rellotges, si se sap; si no,
// 1) corregida per un llaç PI sobre el retard: el que hi ha entre l'última mostra que existeix (estimada a l'hora del
// lector, amb l'hora i la velocitat de l'escriptor: sense les dents de serra dels blocs) i la que es llegeix, menys el
// que es vol. Si el lector es queda sense mostres o l'escriptor el passa, es torna a començar (un tall, es compta).
//
// Fils: un sol escriptor i un sol lector, sense bloquejar ni reservar memòria (prepare, fora del fil d'E/S).
//
// TimeFilter (al final): l'hora dels cicles d'una targeta, filtrada (Windows: JUCE no en dona l'hora del maquinari).
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

namespace xarxa {

// Els coeficients del filtre per a cada fase (fracció de mostra), comuns a tots els ponts
struct SincTable
{
    static constexpr int kTaps = 48, kPhases = 512;
    float h[kPhases + 1][kTaps];

    SincTable()
    {
        const double fc = 0.93, beta = 10.0;    // (el tall, sobre Nyquist; la finestra)
        auto i0 = [] (double x) {
            double s = 1.0, t = 1.0;
            for (int k = 1; k < 40; ++k) { t *= (x / (2.0 * k)) * (x / (2.0 * k)); s += t; }
            return s;
        };
        for (int p = 0; p <= kPhases; ++p)
        {
            const double frac = (double) p / kPhases;
            double sum = 0, v[kTaps];
            for (int k = 0; k < kTaps; ++k)
            {
                const double t = (k - (kTaps / 2 - 1)) - frac;        // (la distància a la posició, en mostres)
                const double x = fc * t;
                const double sinc = std::abs (x) < 1e-12 ? 1.0 : std::sin (M_PI * x) / (M_PI * x);
                const double w = t / (kTaps / 2.0);
                v[k] = std::abs (w) >= 1.0 ? 0.0 : fc * sinc * i0 (beta * std::sqrt (1.0 - w * w)) / i0 (beta);
                sum += v[k];
            }
            for (int k = 0; k < kTaps; ++k) h[p][k] = (float) (v[k] / sum);     // (guany 1 a la contínua)
        }
    }
    static const SincTable& get() { static const SincTable t; return t; }
};

class DriftBridge
{
public:
    static constexpr int kTaps = SincTable::kTaps;
    static constexpr int64_t kFifo = 16384;             // mostres per canal (potència de 2)

    // channels: els canals; target: el retard que es vol (mostres de l'escriptor); rateW, rateR: les freqüències
    // nominals de l'escriptor i del lector (per als guanys del llaç)
    void prepare (int channels, double target, double rateW, double rateR)
    {
        ch = channels;
        want = target;
        fsW = rateW;
        fsR = rateR;
        fifo.assign ((size_t) ch * (size_t) kFifo, 0.0f);
        written.store (0);
        seq.store (0);
        running = false;
        drops.store (0);
        ratioNow.store (1.0);
    }

    // ---- L'escriptor ----
    // frames mostres intercalades (stride), de la primera a l'hora host; tpf: ticks per mostra del seu rellotge
    void write (const float* in, int frames, int stride, double host, double tpf)
    {
        const int64_t w = written.load (std::memory_order_relaxed);
        const int n = std::min (ch, stride);
        for (int c = 0; c < n; ++c)
        {
            float* d = fifo.data() + (size_t) c * kFifo;
            for (int i = 0; i < frames; ++i) d[(w + i) & (kFifo - 1)] = in[(size_t) i * (size_t) stride + (size_t) c];
        }
        seq.fetch_add (1, std::memory_order_acq_rel);   // (senar: s'està escrivint)
        endHost.store (host + frames * tpf, std::memory_order_relaxed);
        wTpf.store (tpf, std::memory_order_relaxed);
        written.store (w + frames, std::memory_order_release);
        seq.fetch_add (1, std::memory_order_release);
    }

    // ---- El lector ----
    // frames mostres a out (intercalades, stride); host: l'hora a què sonarà la primera (al rellotge del lector);
    // expected: la relació prevista (mostres de l'escriptor per mostra del lector)
    void read (float* out, int frames, int stride, double host, double expected = 1.0)
    {
        int64_t w = 0;
        double eh = 0, tpf = 0;
        if (! snapshot (w, eh, tpf)) { silence (out, frames, stride); return; }
        // L'última mostra que existeix a l'hora del lector (estimada amb l'hora i la velocitat de l'escriptor)
        const double now = (double) w + (tpf > 0 ? (host - eh) / tpf : 0.0);
        if (! running)
        {
            // Es comença amb el retard que es vol, si ja hi ha prou mostres
            const double p = now - want;
            if (p + frames * expected + kTaps / 2 >= (double) w || p - kTaps / 2 < 0.0) { silence (out, frames, stride); return; }
            pos = p;
            el = integ = 0;
            running = true;
        }
        // El llaç: el retard d'ara menys el que es vol
        const double backlog = now - pos;
        const double e = backlog - want, tc = frames / fsR;
        el += (e - el) * std::min (1.0, tc / kSmooth);
        integ = std::clamp (integ + el * tc, -kMaxIntegral, kMaxIntegral);
        const double corr = std::clamp (kp / fsW * el + ki / fsW * integ, -kMaxCorr, kMaxCorr);
        const double ratio = expected * (1.0 + corr);
        ratioNow.store (ratio, std::memory_order_relaxed);

        // Si no hi ha prou mostres (o ja s'han trepitjat): un tall, i es torna a començar
        const double last = pos + ratio * frames;
        if (std::floor (last) + kTaps / 2 >= (double) w || (double) w - (std::floor (pos) - kTaps / 2 + 1) > (double) (kFifo - 1024))
        {
            running = false;
            drops.fetch_add (1, std::memory_order_relaxed);
            silence (out, frames, stride);
            return;
        }
        const auto& t = SincTable::get();
        const int n = std::min (ch, stride);
        for (int i = 0; i < frames; ++i)
        {
            const double ip = std::floor (pos);
            const double ph = (pos - ip) * SincTable::kPhases;
            const int p0 = std::min ((int) ph, SincTable::kPhases - 1);
            const float a = (float) (ph - p0);
            float k[kTaps];
            for (int j = 0; j < kTaps; ++j) k[j] = t.h[p0][j] + a * (t.h[p0 + 1][j] - t.h[p0][j]);
            const auto first = (int64_t) ip - (kTaps / 2 - 1);
            for (int c = 0; c < n; ++c)
            {
                const float* d = fifo.data() + (size_t) c * kFifo;
                float acc = 0.0f;
                if ((first & (kFifo - 1)) + kTaps <= kFifo)
                {
                    const float* x = d + (first & (kFifo - 1));
                    for (int j = 0; j < kTaps; ++j) acc += x[j] * k[j];
                }
                else
                    for (int j = 0; j < kTaps; ++j) acc += d[(first + j) & (kFifo - 1)] * k[j];
                out[(size_t) i * (size_t) stride + (size_t) c] = acc;
            }
            for (int c = n; c < stride; ++c) out[(size_t) i * (size_t) stride + (size_t) c] = 0.0f;
            pos += ratio;
        }
    }

    double ratio() const { return ratioNow.load (std::memory_order_relaxed); }
    int dropouts() const { return drops.load (std::memory_order_relaxed); }
    double position() const { return pos; }         // (les proves: on llegeix, en mostres de l'escriptor)

private:
    static constexpr double kSmooth = 0.5;          // s: el filtre de l'error
    static constexpr double kp = 0.4, ki = 0.0625;  // (sobre fsW: ωn = 0,25 rad/s, ζ = 0,8)
    static constexpr double kMaxCorr = 0.002, kMaxIntegral = 1.0e5;

    int ch = 0;
    double want = 0, fsW = 48000, fsR = 48000;
    std::vector<float> fifo;                        // canal per canal
    std::atomic<int64_t> written { 0 };
    std::atomic<uint32_t> seq { 0 };                // (seqlock: endHost i wTpf, amb written)
    std::atomic<double> endHost { 0 }, wTpf { 0 };
    // (el lector)
    bool running = false;
    double pos = 0, el = 0, integ = 0;
    std::atomic<double> ratioNow { 1.0 };
    std::atomic<int> drops { 0 };

    bool snapshot (int64_t& w, double& eh, double& tpf) const
    {
        for (int tries = 0; tries < 8; ++tries)
        {
            const uint32_t s1 = seq.load (std::memory_order_acquire);
            if (s1 & 1u) continue;
            w = written.load (std::memory_order_acquire);
            eh = endHost.load (std::memory_order_relaxed);
            tpf = wTpf.load (std::memory_order_relaxed);
            std::atomic_thread_fence (std::memory_order_acquire);
            if (seq.load (std::memory_order_relaxed) == s1) return true;
        }
        return false;
    }
    void silence (float* out, int frames, int stride) const
    {
        std::fill (out, out + (size_t) frames * (size_t) stride, 0.0f);
    }
};

// L'hora dels cicles d'una targeta, filtrada (Windows: JUCE no dona l'hora del maquinari, només hi ha l'hora en què
// arriba cada cicle, i balla fins a un mil·lisegon o més). Un llaç de segon ordre (DLL) en treu una recta: l'hora de cada
// mostra i quants ticks fa cada mostra (el rellotge de la targeta, vist des del del sistema). Comença ample, per trobar-la
// de pressa, i s'estreny. Si un cicle arriba molt lluny d'on tocava (la targeta s'ha aturat, un tall), torna a començar.
// Un sol fil (el de la targeta).
class TimeFilter
{
public:
    // tps: ticks per segon del rellotge del sistema; rate: la freqüència nominal de la targeta
    void reset (double tps, double rate)
    {
        ticksPerSecond = tps;
        nominal = tps / rate;
        r = nominal;
        started = false;
        restarts = 0;
        n0 = 0;
    }
    // Un cicle de n mostres, vist a l'hora now (ticks; just després del bloc). Torna l'hora filtrada del final del bloc
    // (la de la mostra count(), comptant-lo)
    double update (double now, int n)
    {
        n0 += n;
        const double p = t + r * n;                     // on havia de ser
        const double e = now - p;
        if (! started || std::abs (e) > kRestartPeriods * n * r)
        {
            if (started) ++restarts;
            if (std::abs (r / nominal - 1.0) > 0.01) r = nominal;
            t = now;
            elapsed = 0;
            started = true;
            return t;
        }
        elapsed += n * r / ticksPerSecond;
        const double bw = elapsed < kWideSeconds ? kWideHz : kNarrowHz;
        const double w = 2.0 * M_PI * bw * n * r / ticksPerSecond;
        t = p + std::sqrt (2.0) * w * e;
        r += w * w * e / n;
        return t;
    }
    double time() const { return t; }               // l'hora de la mostra count()
    double ticksPerFrame() const { return r; }
    int64_t count() const { return n0; }            // les mostres que han passat (fins al final de l'últim bloc)
    int restartCount() const { return restarts; }

private:
    static constexpr double kWideHz = 1.0, kNarrowHz = 0.1, kWideSeconds = 3.0, kRestartPeriods = 4.0;
    double ticksPerSecond = 1.0e9, nominal = 1, r = 1, t = 0, elapsed = 0;
    int64_t n0 = 0;
    bool started = false;
    int restarts = 0;
};

} // namespace xarxa
