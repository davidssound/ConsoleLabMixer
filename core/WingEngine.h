// WingEngine.h - El so de la WING emulada: rep les entrades de la targeta, fa la mescla d'una wing::Mix i
// escriu les sortides de la targeta.
//
//  entrades (48: canals 1-40 + aux 1-8, mono o estèreo) -> guany, polaritat, LC/HC -> insert 1 -> gate/EQ/dinàmica/
//  insert 2 (en l'ordre "proc") -> mute (també grups de mute i DCA) -> fader (+ DCA) -> pan -> mains 1-4 i busos 1-16
//  busos -> trim, insert 1, EQ, dinàmica, insert 2, mute, fader, pan -> mains i matrius
//  mains -> igual -> matrius; matrius -> igual
//  sortides: cada grup de sortides de la WING (LCL, A, USB...) es pot posar a partir d'una sortida de la targeta.
//  Cada grup d'entrades de la WING (LCL, A, USB...) es llegeix a partir d'una entrada de la targeta.
//  Monitor (auriculars): els solos o, sense solos, el main 1.
//
// Les fonts internes (BUS, MAIN, MTX com a entrada d'un canal) arriben amb un tros (≤ 256 mostres) de retard.
// Cada efecte només el pot fer servir un insert: si n'hi ha dos al mateix efecte, el segon passa sense tocar.
#pragma once
#include "WingModel.h"
#include "ChannelStrip.h"
#include "FxDsp.h"
#include "Rta.h"
#include <memory>
#include <vector>

namespace wing {

class Engine
{
public:
    static constexpr int kChunk = 256;
    static constexpr int kMaxCardIn = 64, kMaxCardOut = 64;
    static constexpr int kNone = -1;

    // ---- Configuració (des de la interfície; l'àudio la llegeix a cada tros) ----
    // Patch amb la targeta (matriu):
    //   inMap[grup][n]: l'entrada de la targeta (0..63) que fa d'entrada n del grup de la WING (LCL, A, USB...), -1 = cap
    //   outMap[k]: la sortida de la WING que surt per la sortida k de la targeta (grup * 64 + n), -1 = cap
    std::array<std::array<std::atomic<int>, kMaxOutPerGroup>, kNumInGroups> inMap;
    std::array<std::atomic<int>, kMaxCardOut> outMap;
    static int outCode (int g, int n) { return g * kMaxOutPerGroup + n; }
    static int inGroupSize (int g)
    {
        static const int n[kNumInGroups] = { 8, 8, 48, 48, 48, 32, 48, 64, 64, 4, 2, 48, 2 };   // LCL AUX A B C SC USB CRD MOD PLAY AES USR OSC
        return g >= 0 && g < kNumInGroups ? n[g] : 0;
    }
    // Omple un grup en ordre a partir d'una entrada / sortida de la targeta (-1 = el treu)
    void fillIn (int g, int start)
    {
        for (int n = 0; n < kMaxOutPerGroup; ++n)
        {
            const int k = start < 0 || n >= inGroupSize (g) ? -1 : start + n;
            inMap[(size_t) g][(size_t) n] = k < kMaxCardIn ? k : -1;
        }
    }
    void fillOut (int g, int start)
    {
        for (int k = 0; k < kMaxCardOut; ++k)                          // treu el que hi havia d'aquest grup
        {
            const int c = outMap[(size_t) k].load();
            if (c >= 0 && c / kMaxOutPerGroup == g) outMap[(size_t) k] = kNone;
        }
        if (start < 0) return;
        for (int n = 0; n < outGroupSize (g) && start + n < kMaxCardOut; ++n) outMap[(size_t) (start + n)] = outCode (g, n);
    }
    std::atomic<int> monOutL { kNone }, monOutR { kNone };   // sortides de monitor (auriculars)
    std::atomic<float> monitorDb { 0.0f };
    // Què se sent al monitor quan no hi ha cap solo: tipus + número (0..): MAIN 1 per defecte
    static constexpr int kMonMain = 0, kMonBus = 32, kMonMtx = 64;
    std::atomic<int> monSource { kMonMain };
    std::array<std::atomic<bool>, kIn> soloIn;
    std::array<std::atomic<bool>, kBus> soloBus;
    std::array<std::atomic<bool>, kMain> soloMain;
    std::array<std::atomic<bool>, kMtx> soloMtx;

    // ---- Mesuradors (pic des de l'última lectura; la interfície els posa a 0 en llegir-los) ----
    // Entrades: L i R (un canal mono dona el mateix als dos), reducció del compressor i del gate (1 - guany)
    std::array<std::atomic<float>, kIn> inPeak, inPeakR, inGr, inGateGr;
    // Busos, mains i matrius: L i R (el mono, el mateix als dos) i reducció del compressor (1 - guany)
    std::array<std::atomic<float>, kBus> busPeak, busPeakR, busGr;
    std::array<std::atomic<float>, kMain> mainPeak, mainPeakR, mainGr;
    std::array<std::atomic<float>, kMtx> mtxPeak, mtxPeakR, mtxGr;
    // RTA del canal que es mira a la pàgina CANAL, o de la tira de la pàgina BUS · MAIN · MTX (rtaOut = mena * 64 +
    // número; mena 0 = bus, 1 = main, 2 = matriu; -1 = cap). Després del processat, abans del mute i del fader.
    std::atomic<int> rtaInput { 0 }, rtaOut { -1 };
    static int rtaOutCode (int kind, int idx) { return kind * 64 + idx; }
    m32::Rta rta;
    double sampleRate() const { return fs; }
    std::array<std::atomic<float>, kFx> fxPeak;
    std::array<std::atomic<float>, kFx> fxInPeakL, fxInPeakR, fxOutPeakL, fxOutPeakR;   // entrada i sortida (100 % mullat) de cada efecte
    std::array<std::atomic<float>, kFx> fxGr;                                           // reducció de guany (dB, positiu)
    std::array<std::array<std::atomic<float>, 5>, kFx> cmbLevel, cmbGr;                 // Combinator: nivell i reducció de cada banda
    std::array<std::atomic<float>, kMaxCardIn> cardInPeak;
    std::array<std::atomic<float>, kMaxCardOut> cardOutPeak;

    MixPublisher mixIn;          // la interfície hi publica la mescla

    Engine()
    {
        for (auto& g : inMap) for (auto& v : g) v = kNone;
        for (auto& v : outMap) v = kNone;
        fillIn (G_LCL, 0); fillIn (G_A, 0);                             // LCL i A 1.. = targeta 1..
        for (int n = 0; n < 16; ++n) inMap[G_USB][(size_t) n] = 48 + n; // USB 1-16 = targeta 49-64
        fillOut (O_LCL, 0);                                             // sortides LCL 1-8 = targeta 1-8
        clearSolo();
        for (auto* arr : { &inPeak, &inPeakR, &inGr, &inGateGr }) for (auto& v : *arr) v = 0.0f;
        for (auto* arr : { &busPeak, &busPeakR, &busGr }) for (auto& v : *arr) v = 0.0f;
        for (auto* arr : { &mainPeak, &mainPeakR, &mainGr }) for (auto& v : *arr) v = 0.0f;
        for (auto* arr : { &mtxPeak, &mtxPeakR, &mtxGr }) for (auto& v : *arr) v = 0.0f;
        for (auto& v : fxPeak) v = 0.0f;
        for (auto* arr : { &fxInPeakL, &fxInPeakR, &fxOutPeakL, &fxOutPeakR, &fxGr }) for (auto& v : *arr) v = 0.0f;
        for (auto* arr : { &cmbLevel, &cmbGr }) for (auto& s : *arr) for (auto& v : s) v = 0.0f;
        for (auto& v : cardInPeak) v = 0.0f;
        for (auto& v : cardOutPeak) v = 0.0f;
    }

    void clearSolo()
    {
        for (auto& v : soloIn) v = false;
        for (auto& v : soloBus) v = false;
        for (auto& v : soloMain) v = false;
        for (auto& v : soloMtx) v = false;
    }
    bool anySolo() const
    {
        for (auto& v : soloIn) if (v.load (std::memory_order_relaxed)) return true;
        for (auto& v : soloBus) if (v.load (std::memory_order_relaxed)) return true;
        for (auto& v : soloMain) if (v.load (std::memory_order_relaxed)) return true;
        for (auto& v : soloMtx) if (v.load (std::memory_order_relaxed)) return true;
        return false;
    }

    void prepare (double sampleRate, int /*maxBlock*/)
    {
        fs = sampleRate > 0 ? sampleRate : 48000.0;
        for (auto& f : fx) { if (! f) f = std::make_unique<m32::FxProcessor>(); f->prepare (fs, kChunk); }
        for (auto& c : cmb) c.prepare (fs);
        auto alloc = [] (std::vector<float>& v) { v.assign (kChunk, 0.0f); };
        for (auto& s : inS) { alloc (s.a); alloc (s.b); alloc (s.pa); alloc (s.pb); }
        forEachOut ([&] (OutUnit& s) { alloc (s.l); alloc (s.r); alloc (s.preL); alloc (s.preR); alloc (s.outL); alloc (s.outR); alloc (s.lastL); alloc (s.lastR); });
        alloc (monL); alloc (monR); alloc (tmpL); alloc (tmpR); alloc (zero); alloc (rtaTmp);
        lastLen = 0;
        for (auto& s : inS) s.reset();
        forEachOut ([] (OutUnit& s) { s.reset(); });
        dirty = true;
    }

    // in[k] / out[k]: canals de la targeta (nullptr = no n'hi ha)
    void process (const float* const* in, int numIn, float* const* out, int numOut, int n)
    {
        if (mixIn.fetch (mix, seenVersion)) dirty = true;
        if (dirty) { configure(); dirty = false; }
        for (int k = 0; k < numOut; ++k) if (out[k] != nullptr) std::fill (out[k], out[k] + n, 0.0f);
        for (int off = 0; off < n; off += kChunk)
        {
            const int len = std::min (kChunk, n - off);
            chunk (in, numIn, out, numOut, off, len);
        }
        for (int k = 0; k < numIn && k < kMaxCardIn; ++k)
            if (in[k] != nullptr) raise (cardInPeak[(size_t) k], peakOf (in[k], n));
        for (int k = 0; k < numOut && k < kMaxCardOut; ++k)
            if (out[k] != nullptr) raise (cardOutPeak[(size_t) k], peakOf (out[k], n));
    }

    const Mix& currentMix() const { return mix; }        // només des del fil d'àudio (o a les proves)

    static float dbGain (float db) { return db <= -143.5f ? 0.0f : std::pow (10.0f, db / 20.0f); }

    // Pan d'un senyal mono (-100..100, potència constant, -3 dB al centre)
    static void monoPan (float pan, float& gl, float& gr)
    {
        const float t = (std::clamp (pan, -100.0f, 100.0f) + 100.0f) / 200.0f * 1.5707963f;
        gl = std::cos (t); gr = std::sin (t);
    }
    // Balanç d'un senyal estèreo (centre: 0 dB a cada costat)
    static void balance (float pan, float& gl, float& gr)
    {
        pan = std::clamp (pan, -100.0f, 100.0f) / 100.0f;
        gl = pan > 0 ? 1.0f - pan : 1.0f;
        gr = pan < 0 ? 1.0f + pan : 1.0f;
    }

private:
    // ---- Processat d'una tira -------------------------------------------------------------------------
    struct EqProc
    {
        bool on = false; float mix = 1.0f; int n = 0;
        std::array<m32::EqBand, 10> l, r;
        void set (const Eq& e, double fs)
        {
            on = e.on; mix = e.mix; n = e.n;
            for (int k = 0; k < n; ++k)
            {
                const Band& b = e.b[(size_t) k];
                l[(size_t) k].set (b.type, b.type == m32::map::LCut, fs, b.f, b.g, b.q);
                r[(size_t) k].set (b.type, b.type == m32::map::LCut, fs, b.f, b.g, b.q);
            }
        }
        void run (float* a, float* b, int len)
        {
            if (! on || n == 0) return;
            for (int i = 0; i < len; ++i)
            {
                float x = a[i], y = b != nullptr ? b[i] : 0.0f;
                const float dx = x, dy = y;
                for (int k = 0; k < n; ++k) { x = l[(size_t) k].process (x); if (b) y = r[(size_t) k].process (y); }
                a[i] = dx + (x - dx) * mix;
                if (b) b[i] = dy + (y - dy) * mix;
            }
        }
        void reset() { for (auto& x : l) x.reset(); for (auto& x : r) x.reset(); }
    };

    struct DynUnit
    {
        m32::DynProc d;
        float gr = 1.0f;
        void set (const Dyn& v, double fs)
        {
            d.on = v.on; d.mode = m32::map::Comp; d.rms = v.rms; d.logEnv = v.logEnv;
            d.thr = v.thr; d.ratio = v.ratio; d.kneeDb = v.knee * 6.0f;   // KNEE 0-5 (com el gràfic) d.makeup = dbGain (v.gainDb); d.mix = v.mix;
            d.att = m32::timeCoeff (v.att, fs); d.rel = m32::timeCoeff (v.rel, fs);
            d.detRel = m32::timeCoeff (10.0f, fs); d.rmsCoeff = m32::timeCoeff (10.0f, fs);
            d.holdSamples = (int) (v.hld * 0.001 * fs);
        }
        void run (float* a, float* b, int len)
        {
            if (! d.on) { gr = 1.0f; return; }
            float lowest = 10.0f;
            for (int i = 0; i < len; ++i)
            {
                const float det = b != nullptr ? std::max (std::abs (a[i]), std::abs (b[i])) : a[i];
                const float g = d.gainFor (det);
                lowest = std::min (lowest, g / std::max (1e-9f, d.makeup));
                const float m = 1.0f + (g - 1.0f) * d.mix;
                a[i] *= m; if (b) b[i] *= m;
            }
            gr = lowest;
        }
    };

    struct GateUnit
    {
        m32::GateProc g;
        void set (const Gate& v, double fs)
        {
            g.on = v.on; g.mode = v.ratio > 1.0f ? m32::map::Exp2 : m32::map::Gate; g.ratio = std::max (1.0f, v.ratio); g.thr = v.thr; g.range = v.range;
            g.att = m32::timeCoeff (v.att, fs); g.rel = m32::timeCoeff (v.rel, fs);
            g.detRel = m32::timeCoeff (10.0f, fs); g.holdSamples = (int) (v.hld * 0.001 * fs);
        }
        float gr = 1.0f;                               // guany més baix del bloc (per al mesurador)
        void run (float* a, float* b, int len)
        {
            if (! g.on) { gr = 1.0f; return; }
            float lowest = 1.0f;
            for (int i = 0; i < len; ++i)
            {
                g.process (b != nullptr ? std::max (std::abs (a[i]), std::abs (b[i])) : a[i]);
                const float m = m32::map::dbToGain (g.gainDb);
                lowest = std::min (lowest, m);
                a[i] *= m; if (b) b[i] *= m;
            }
            gr = lowest;
        }
    };

    // Guany amb rampa (evita els clics en moure faders)
    struct Ramp
    {
        float cur = 0.0f;
        // dst += src * g (de cur a target al llarg del tros)
        void add (float* dst, const float* src, int len, float target)
        {
            if (cur == 0.0f && target == 0.0f) return;
            // (sense dependència d'una mostra a l'altra: el compilador ho fa amb vectors)
            if (cur == target) { const float g = cur; for (int i = 0; i < len; ++i) dst[i] += src[i] * g; return; }
            const float step = (target - cur) / (float) len, g0 = cur;
            for (int i = 0; i < len; ++i) dst[i] += src[i] * (g0 + step * (float) (i + 1));
            cur = target;
        }
        // x *= g (i també y, si n'hi ha), de cur a target
        void apply (float* x, float* y, int len, float target)
        {
            if (cur == 1.0f && target == 1.0f) return;
            const float step = (target - cur) / (float) len, g0 = cur;
            for (int i = 0; i < len; ++i) x[i] *= g0 + step * (float) (i + 1);
            if (y) for (int i = 0; i < len; ++i) y[i] *= g0 + step * (float) (i + 1);
            cur = target;
        }
    };

public:
    // El processador propi (models sense equivalent a la M32): NativeCfg -> filtres, gate, EQ, bandes dinàmiques,
    // compressor, limitador i guany. Sempre estèreo (L i R), amb els detectors enllaçats.
    struct NativeChain
    {
        NativeCfg c;
        double fs = 48000.0;
        m32::Biquad hp[2][2], lp[2][2];
        std::array<m32::EqBand, 10> eqL, eqR;
        m32::GateProc gate;
        m32::DynProc comp, comp2, lim;
        struct DynBand { m32::Biquad det; m32::EqBand l, r; float env = 0.0f, curG = 0.0f, flatGain = 1.0f; };
        std::array<DynBand, 3> dyn;
        float attC[3] {}, relC[3] {};
        int counter = 0;
        // amplificador (c.amp)
        m32::Biquad apre[2][8], avoice[2][16], atone[2][8];
        float aIn = 1.0f, aOut = 1.0f, aS0 = 0.0f, aNorm = 1.0f, aEnv = 0.0f, aAtt = 0.0f, aRel = 0.0f, aDcR = 0.999f;
        float aDcX[2] {}, aDcY[2] {};
        La2aCircuit la2a;                                        // LA-2A (circuit) (c.la2a)
        Fet1176Circuit fet;                                      // 1176 (circuit) (c.fet)
        std::array<float, 64> dryL {}, dryR {};                  // el sec, retardat com el 1176 (per al MIX)
        int dryPos = 0;

        static float ampShape (float u, float h) { return (1.0f - h) * std::tanh (u) + h * std::clamp (u, -1.0f, 1.0f); }
        // Un canal de l'amplificador, després dels filtres pre i de la compressió (g = guany fins a la saturació)
        float ampRun (int ch, float x, float g)
        {
            const AmpCfg& a = c.amp;
            float y = (ampShape (x * g + a.asym, a.hard) - aS0) * aNorm;
            const float dc = y - aDcX[ch] + aDcR * aDcY[ch];          // treu la continua de l'asimetria
            aDcX[ch] = y; aDcY[ch] = dc;
            y = dc * aOut;
            for (int k = 0; k < a.nvoice; ++k) y = avoice[ch][k].process (y);
            for (int k = 0; k < a.ntone; ++k) y = atone[ch][k].process (y);
            return y;
        }

        void configure (const NativeCfg& cfg, double sampleRate)
        {
            const bool la2aWas = c.la2a.on, fetWas = c.fet.on;
            c = cfg; fs = sampleRate;
            if (c.la2a.on) { la2a.configure (c.la2a, fs); if (! la2aWas) la2a.reset(); }   // (sense esborrar l'estat si ja sonava)
            if (c.fet.on) { fet.configure (c.fet, fs); if (! fetWas) fet.reset(); }
            if (c.amp.on)
            {
                const AmpCfg& a = c.amp;
                for (int ch = 0; ch < 2; ++ch)
                {
                    for (int k = 0; k < 8; ++k)  { if (k < a.npre)   wing::ampBiquad (apre[ch][k], a.pre[(size_t) k], fs);     else apre[ch][k].bypass = true; }
                    for (int k = 0; k < 16; ++k) { if (k < a.nvoice) wing::ampBiquad (avoice[ch][k], a.voice[(size_t) k], fs); else avoice[ch][k].bypass = true; }
                    for (int k = 0; k < 8; ++k)  { if (k < a.ntone)  wing::ampBiquad (atone[ch][k], a.tone[(size_t) k], fs);   else atone[ch][k].bypass = true; }
                }
                aIn = dbGain (a.inDb); aOut = dbGain (a.outDb);
                const float h = std::clamp (a.hard, 0.0f, 1.0f), s = std::clamp (a.asym, 0.0f, 0.9f);
                aS0 = ampShape (s, h);
                aNorm = 1.0f / std::max (0.05f, (1.0f - h) * (1.0f - std::tanh (s) * std::tanh (s)) + h);
                aAtt = m32::timeCoeff (40.0f, fs); aRel = m32::timeCoeff (250.0f, fs);
                aDcR = (float) std::exp (-2.0 * 3.14159265358979 * 10.0 / fs);
            }
            for (int ch = 0; ch < 2; ++ch)
                for (int k = 0; k < 2; ++k)
                {
                    if (c.hpOrder >= (k + 1) * 2) hp[ch][k].setPass (true, fs, c.hpF, 0.7071); else hp[ch][k].bypass = true;
                    if (c.lpOrder >= (k + 1) * 2) lp[ch][k].setPass (false, fs, c.lpF, 0.7071); else lp[ch][k].bypass = true;
                }
            for (int k = 0; k < 10; ++k)
            {
                if (k < c.nb && c.b[(size_t) k].type >= 0)
                {
                    const NBand& b = c.b[(size_t) k];
                    eqL[(size_t) k].set (b.type, b.type == m32::map::LCut, fs, b.f, b.g, b.q);
                    eqR[(size_t) k].set (b.type, b.type == m32::map::LCut, fs, b.f, b.g, b.q);
                }
                else { eqL[(size_t) k].s1.bypass = eqL[(size_t) k].s2.bypass = true; eqR[(size_t) k].s1.bypass = eqR[(size_t) k].s2.bypass = true; }
            }
            gate.on = c.gateOn; gate.mode = c.gMode; gate.thr = c.gThr; gate.range = c.gRange; gate.ratio = std::max (1.0f, c.gRatio);
            gate.att = m32::timeCoeff (c.gAtt, fs); gate.rel = m32::timeCoeff (c.gRel, fs);
            gate.detRel = m32::timeCoeff (10.0f, fs); gate.holdSamples = (int) (c.gHold * 0.001 * fs);
            comp.on = c.compOn; comp.mode = m32::map::Comp; comp.rms = c.cRms; comp.logEnv = c.cLog;
            comp.thr = c.cThr; comp.ratio = c.cRatio < 0.0f ? std::min (-0.05f, c.cRatio) : std::max (1.0f, c.cRatio); comp.kneeDb = c.cKnee;
            comp.makeup = dbGain (c.cGain); comp.mix = 1.0f;
            comp.att = m32::timeCoeff (c.cAtt, fs); comp.rel = m32::timeCoeff (c.cRel, fs);
            comp.detRel = m32::timeCoeff (10.0f, fs); comp.rmsCoeff = m32::timeCoeff (10.0f, fs); comp.holdSamples = (int) (c.cHold * 0.001 * fs);
            comp.split = c.cSplit; comp.rel2 = m32::timeCoeff (std::max (1.0f, c.cRel2), fs);
            comp2.on = c.comp2On; comp2.mode = m32::map::Comp; comp2.rms = c.c2Rms; comp2.logEnv = true;
            comp2.split = c.c2Split; comp2.rel2 = m32::timeCoeff (std::max (1.0f, c.c2Rel2), fs);
            comp2.thr = c.c2Thr; comp2.ratio = std::max (1.0f, c.c2Ratio); comp2.kneeDb = c.c2Knee; comp2.makeup = dbGain (c.c2Gain); comp2.mix = 1.0f;
            comp2.att = m32::timeCoeff (c.c2Att, fs); comp2.rel = m32::timeCoeff (c.c2Rel, fs);
            comp2.detRel = m32::timeCoeff (10.0f, fs); comp2.rmsCoeff = m32::timeCoeff (10.0f, fs); comp2.holdSamples = 0;
            lim.on = c.limOn; lim.mode = m32::map::Comp; lim.rms = false; lim.logEnv = true;
            lim.thr = c.lCeil; lim.ratio = 50.0f; lim.kneeDb = 0.0f; lim.makeup = 1.0f; lim.mix = 1.0f;
            lim.att = m32::timeCoeff (0.05f, fs); lim.rel = m32::timeCoeff (c.lRel, fs);
            lim.detRel = m32::timeCoeff (5.0f, fs); lim.holdSamples = 0;
            for (int k = 0; k < c.nd && k < 3; ++k)
            {
                const NDyn& d = c.d[(size_t) k];
                // detector: passa-banda a la freqüència de la banda (prestatge de greus: passa-baix; d'aguts: passa-alt;
                // plana: tot el senyal)
                const double f = std::clamp ((double) d.f, 20.0, fs * 0.45), w0 = 2.0 * 3.14159265358979 * f / fs, cw = std::cos (w0);
                const double alpha = std::sin (w0) / (2.0 * (d.type == 0 ? std::max (0.3, (double) d.q) : 0.7071));
                if (d.type == 1)      dyn[(size_t) k].det.setNormalised ((1 - cw) / 2, 1 - cw, (1 - cw) / 2, 1.0 + alpha, -2.0 * cw, 1.0 - alpha);
                else if (d.type == 2) dyn[(size_t) k].det.setNormalised ((1 + cw) / 2, -(1 + cw), (1 + cw) / 2, 1.0 + alpha, -2.0 * cw, 1.0 - alpha);
                else if (d.type == 3) dyn[(size_t) k].det.setNormalised (1.0, 0.0, 0.0, 1.0, 0.0, 0.0);
                else                  dyn[(size_t) k].det.setNormalised (alpha, 0.0, -alpha, 1.0 + alpha, -2.0 * cw, 1.0 - alpha);
                attC[k] = m32::timeCoeff (std::max (0.5f, d.att), fs);
                relC[k] = m32::timeCoeff (std::max (4.0f, d.rel), fs);
                dyn[(size_t) k].curG = 1e9f;                       // força posar el filtre
            }
        }

        // R = nullptr: mono (només L)
        void process (float* L, float* R, int n)
        {
            const float pol = c.invert ? -1.0f : 1.0f, inG = dbGain (c.lIn), outG = dbGain (c.outDb), wet = std::clamp (c.mix, 0.0f, 1.0f);
            float minGr = 1.0f;
            for (int i = 0; i < n; ++i)
            {
                const float dl = L[i], dr = R != nullptr ? R[i] : L[i];
                float l = dl * pol, r = dr * pol;
                if (c.amp.on)
                {
                    float g = aIn;
                    if (c.amp.sagRatio > 1.0f)
                    {
                        // compressió (RMS de l'entrada, 40 ms / 250 ms: lenta, com la caiguda de l'alimentació), enllaçada
                        const float p = 0.5f * (l * l + r * r);
                        aEnv = p + (aEnv - p) * (p > aEnv ? aAtt : aRel);
                        const float lvl = 10.0f * std::log10 (2.0f * aEnv + 1e-20f);
                        if (lvl > c.amp.sagThr) g *= dbGain (-(lvl - c.amp.sagThr) * (1.0f - 1.0f / c.amp.sagRatio));
                    }
                    for (int k = 0; k < c.amp.npre; ++k) { l = apre[0][k].process (l); r = apre[1][k].process (r); }
                    l = ampRun (0, l, g); r = ampRun (1, r, g);
                }
                for (int k = 0; k < 2; ++k)
                {
                    l = lp[0][k].process (hp[0][k].process (l));
                    r = lp[1][k].process (hp[1][k].process (r));
                }
                if (c.gateOn)
                {
                    gate.process (std::max (std::abs (l), std::abs (r)));
                    const float g = m32::map::dbToGain (gate.gainDb);
                    l *= g; r *= g;
                }
                if (c.eqOn && c.nb > 0)
                {
                    float el = l, er = r;
                    for (int k = 0; k < c.nb; ++k) { el = eqL[(size_t) k].process (el); er = eqR[(size_t) k].process (er); }
                    l += (el - l) * c.eqMix; r += (er - r) * c.eqMix;
                }
                for (int k = 0; k < c.nd && k < 3; ++k)
                {
                    auto& db = dyn[(size_t) k];
                    const NDyn& d = c.d[(size_t) k];
                    const float x = std::abs (db.det.process (0.5f * (l + r)));
                    db.env = x > db.env ? x + (db.env - x) * attC[k] : x + (db.env - x) * relC[k];
                    if ((counter & 15) == 0)
                    {
                        const float lvl = m32::map::gainToDb (db.env);
                        const float over = d.above ? lvl - d.thr : d.thr - lvl;
                        const float red = over > 0 ? over * (1.0f - 1.0f / d.ratio) : 0.0f;
                        const float g = std::clamp (d.g - (d.above ? red : -red), -24.0f, 24.0f);
                        if (std::abs (g - db.curG) > 0.05f)
                        {
                            db.curG = g;
                            if (d.type == 3) db.flatGain = m32::map::dbToGain (g);
                            else
                            {
                                // prestatges: 12 dB/oct amb Q 0,707; 6 dB/oct, més suau (Q 0,4)
                                const int t = d.type == 1 ? m32::map::LShv : d.type == 2 ? m32::map::HShv : m32::map::PEQ;
                                const float q = d.type == 0 ? d.q : (d.slope <= 6 ? 0.4f : 0.7071f);
                                db.l.set (t, false, fs, d.f, g, q);
                                db.r.set (t, false, fs, d.f, g, q);
                            }
                        }
                    }
                    if (d.type == 3) { l *= db.flatGain; r *= db.flatGain; }
                    else { l = db.l.process (l); r = db.r.process (r); }
                }
                ++counter;
                float grLin = 1.0f;
                if (c.compOn)
                {
                    const float g = comp.gainFor (std::max (std::abs (l), std::abs (r)));
                    l *= g; r *= g;
                    grLin *= g / std::max (1e-9f, comp.makeup);
                }
                if (c.comp2On)
                {
                    const float g = comp2.gainFor (std::max (std::abs (l), std::abs (r)));
                    l *= g; r *= g;
                    grLin *= g / std::max (1e-9f, comp2.makeup);
                }
                if (c.la2a.on)
                {
                    la2a.process (l, r);
                    grLin *= la2a.attenuation();
                }
                if (c.fet.on)
                {
                    fet.process (l, r);
                    grLin *= fet.attenuation();
                }
                if (c.limOn)
                {
                    l *= inG; r *= inG;
                    const float g = lim.gainFor (std::max (std::abs (l), std::abs (r)));
                    l *= g; r *= g;
                    grLin *= g;
                }
                if (c.gateOn) grLin *= m32::map::dbToGain (gate.gainDb);
                minGr = std::min (minGr, grLin);
                l *= outG; r *= outG;
                if (wet < 0.999f)
                {
                    float xl = dl, xr = dr;
                    if (c.fet.on)                                       // 1176 (circuit): el sec, amb el mateix retard
                    {
                        const int d = Fet1176Circuit::kLatency, n = (int) dryL.size();
                        dryL[(size_t) dryPos] = dl; dryR[(size_t) dryPos] = dr;
                        const int k = (dryPos - d + n) % n;
                        xl = dryL[(size_t) k]; xr = dryR[(size_t) k];
                        dryPos = (dryPos + 1) % n;
                    }
                    l = xl + (l - xl) * wet; r = xr + (r - xr) * wet;
                }
                L[i] = l; if (R != nullptr) R[i] = r;
            }
            grDb = -m32::map::gainToDb (std::max (1e-6f, minGr));
        }
        float grDb = 0.0f;
    };
private:
    // Un lloc de dinàmica amb un model de wingdyn/ (processador propi)
    struct NativeSlot
    {
        NativeChain ch;
        bool active = false, on = false;
        float gr = 1.0f;
        void set (const DynSlot& x, double fs) { active = x.native; on = x.on && x.emulated; if (active && on) ch.configure (x.cfg, fs); }
        void run (float* a, float* b, int len)
        {
            if (! active || ! on) { gr = 1.0f; return; }
            ch.process (a, b, len);
            gr = m32::map::dbToGain (-ch.grDb);
        }
    };

    struct InUnit
    {
        std::vector<float> a, b, pa, pb;              // pa/pb: post-fader amb l'efecte d'INS2
        Ramp postG, postGB;
        bool postOn = false;
        m32::Biquad lcA, lcB, hcA, hcB;
        EqProc peq, eq;
        GateUnit gate;
        DynUnit dyn;
        NativeSlot gateN, dynN;                        // els llocs GATE / COMP amb un model de wingdyn/
        Ramp mute { 1.0f };                            // guany de mute (0/1)
        std::array<Ramp, kMain * 2> mainG;             // L/R a cada main
        std::array<Ramp, kBus * 2> sendG;              // L/R (o mono) a cada bus
        std::array<Ramp, 2> soloG;
        void reset() { lcA.reset(); lcB.reset(); hcA.reset(); hcB.reset(); peq.reset(); eq.reset(); gate.g.reset(); dyn.d.reset(); }
    };

    struct OutUnit
    {
        std::vector<float> l, r, preL, preR, outL, outR, lastL, lastR;
        EqProc eq;
        DynUnit dyn;
        NativeSlot dynN;
        Ramp mute { 1.0f }, fdrL, fdrR;
        std::array<Ramp, kMain * 2> mainG;
        std::array<Ramp, kMtx * 2> mtxG;
        std::array<Ramp, 2> soloG;
        void reset() { eq.reset(); dyn.d.reset(); }
    };

    void configure()
    {
        for (int i = 0; i < kIn; ++i)
        {
            const Input& c = mix.in[(size_t) i];
            InUnit& u = inS[(size_t) i];
            if (c.lc) { u.lcA.setPass (true, fs, c.lcf, 0.7071); u.lcB.setPass (true, fs, c.lcf, 0.7071); }
            else u.lcA.bypass = u.lcB.bypass = true;
            if (c.hc) { u.hcA.setPass (false, fs, c.hcf, 0.7071); u.hcB.setPass (false, fs, c.hcf, 0.7071); }
            else u.hcA.bypass = u.hcB.bypass = true;
            u.peq.set (c.peq, fs);
            u.eq.set (c.eq, fs);
            u.gate.set (c.gate, fs);
            u.dyn.set (c.dyn, fs);
            u.gateN.set (c.gateX, fs);
            u.dynN.set (c.dynX, fs);
        }
        for (int f = 0; f < kFx; ++f)
            if (mix.fx[(size_t) f].type == kNativeFx) native[(size_t) f].configure (mix.fx[(size_t) f].nat, fs);
            else if (mix.fx[(size_t) f].type == kCombinatorFx) cmb[(size_t) f].configure (mix.fx[(size_t) f].cmb);
        auto cfgOut = [this] (const Strip& s, OutUnit& u) { u.eq.set (s.eq, fs); u.dyn.set (s.dyn, fs); u.dynN.set (s.dynX, fs); };
        for (int b = 0; b < kBus; ++b)  cfgOut (mix.bus[(size_t) b], busS[(size_t) b]);
        for (int k = 0; k < kMain; ++k) cfgOut (mix.main[(size_t) k], mainS[(size_t) k]);
        for (int k = 0; k < kMtx; ++k)  cfgOut (mix.mtx[(size_t) k], mtxS[(size_t) k]);
    }

    // Mute efectiu (propi, grups de mute i DCA) i dB del DCA
    bool mutedBy (bool own, uint32_t dca, uint32_t mgrp) const
    {
        if (own) return true;
        for (int g = 0; g < kMgrp; ++g) if ((mgrp >> g) & 1u) if (mix.mgrpMute[(size_t) g]) return true;
        for (int d = 0; d < kDca; ++d) if ((dca >> d) & 1u) if (mix.dca[(size_t) d].mute) return true;
        return false;
    }
    float dcaDb (uint32_t dca) const
    {
        float db = 0.0f;
        for (int d = 0; d < kDca; ++d) if ((dca >> d) & 1u) db += mix.dca[(size_t) d].fdr;
        return db;
    }

    // Insert: l'efecte k (si encara no l'ha fet servir ningú en aquest tros)
    void runInsert (const Insert& ins, float* a, float* b, int len)
    {
        if (! ins.on || ins.fx < 0 || ins.fx >= kFx || fxUsed[(size_t) ins.fx]) return;
        fxUsed[(size_t) ins.fx] = true;
        const Fx& f = mix.fx[(size_t) ins.fx];
        if (f.type < 0) return;                                          // model sense emulació: passa
        float* L = tmpL.data(); float* R = tmpR.data();
        std::copy (a, a + len, L);
        if (b) std::copy (b, b + len, R); else std::copy (a, a + len, R);
        const size_t k = (size_t) ins.fx;
        raise (fxInPeakL[k], peakOf (L, len));
        raise (fxInPeakR[k], peakOf (R, len));
        float gr = 0.0f;
        if (f.type == kNativeFx) { native[k].process (L, R, len); gr = native[k].grDb; }
        else if (f.type == kCombinatorFx)
        {
            cmb[k].process (L, R, len);
            gr = cmb[k].grDb;
            for (int b = 0; b < 5; ++b) { raise (cmbLevel[k][(size_t) b], cmb[k].bandLevel[(size_t) b]); raise (cmbGr[k][(size_t) b], cmb[k].bandGr[(size_t) b]); }
        }
        else
        {
            fx[k]->processReal (f.type, f.real.data(), L, R, len);
            gr = fx[k]->gainReductionDb();
            if (f.outDb != 0.0f) { const float og = dbGain (f.outDb); for (int i = 0; i < len; ++i) { L[i] *= og; R[i] *= og; } }
        }
        raise (fxGr[k], std::abs (gr));
        float pk = 0.0f;
        for (int i = 0; i < len; ++i)
        {
            const float wl = b ? L[i] : 0.5f * (L[i] + R[i]);
            a[i] += (wl - a[i]) * f.mix;
            pk = std::max (pk, std::abs (wl));
            if (b) b[i] += (R[i] - b[i]) * f.mix;
        }
        raise (fxPeak[k], pk);
        raise (fxOutPeakL[k], peakOf (L, len));
        raise (fxOutPeakR[k], peakOf (R, len));
    }

    // Font d'una entrada: la targeta (segons el grup) o un senyal intern (amb un tros de retard)
    const float* source (const float* const* in, int numIn, int grp, int idx, int off, int len) const
    {
        if (grp < 0) return nullptr;
        if (grp < kNumInGroups)
        {
            if (idx < 0 || idx >= kMaxOutPerGroup) return nullptr;
            const int k = inMap[(size_t) grp][(size_t) idx].load (std::memory_order_relaxed);
            return k >= 0 && k < numIn && in[k] != nullptr ? in[k] + off : nullptr;
        }
        const int strip = idx / 2, side = idx % 2;
        const OutUnit* u = nullptr;
        if (grp == G_BUS && strip < kBus)   u = &busS[(size_t) strip];
        if (grp == G_MAIN && strip < kMain) u = &mainS[(size_t) strip];
        if (grp == G_MTX && strip < kMtx)   u = &mtxS[(size_t) strip];
        if (u == nullptr || lastLen < len) return nullptr;
        return side == 0 ? u->lastL.data() : u->lastR.data();
    }

    void chunk (const float* const* in, int numIn, float* const* out, int numOut, int off, int len)
    {
        std::fill (fxUsed.begin(), fxUsed.end(), false);
        forEachOut ([len] (OutUnit& s) { std::fill (s.l.begin(), s.l.begin() + len, 0.0f); std::fill (s.r.begin(), s.r.begin() + len, 0.0f); });
        std::fill (monL.begin(), monL.begin() + len, 0.0f);
        std::fill (monR.begin(), monR.begin() + len, 0.0f);
        const bool solo = anySolo();

        // ---- Entrades ----
        for (int i = 0; i < kIn; ++i)
        {
            const Input& c = mix.in[(size_t) i];
            InUnit& u = inS[(size_t) i];
            float* a = u.a.data();
            float* b = c.stereo ? u.b.data() : nullptr;
            const float* sa = source (in, numIn, c.srcGrp, c.srcIn, off, len);
            const float* sb = c.stereo ? source (in, numIn, c.srcGrp, c.srcIn + 1, off, len) : nullptr;
            const float g = dbGain (c.gainDb) * (c.inv ? -1.0f : 1.0f);
            if (sa) for (int k = 0; k < len; ++k) a[k] = sa[k] * g; else std::fill (a, a + len, 0.0f);
            if (b) { if (sb) for (int k = 0; k < len; ++k) b[k] = sb[k] * g; else std::fill (b, b + len, 0.0f); }

            if (! u.lcA.bypass || ! u.hcA.bypass)
                for (int k = 0; k < len; ++k)
                {
                    a[k] = u.hcA.process (u.lcA.process (a[k]));
                    if (b) b[k] = u.hcB.process (u.lcB.process (b[k]));
                }
            // Balanç d'una font estèreo: positiu baixa la L i puja la R (fins a 9 dB)
            if (b != nullptr && std::abs (c.bal) > 0.01f)
            {
                const float gl = dbGain (-c.bal), gr = dbGain (c.bal);
                for (int k = 0; k < len; ++k) { a[k] *= gl; b[k] *= gr; }
            }
            u.peq.run (a, b, len);
            // GATE, EQ, COMP i INS1: els 4 punts del processat, en l'ordre del canal (sempre abans del fader)
            for (int s = 0; s < 4; ++s)
                switch (c.order[s])
                {
                    case 'G': if (c.gateX.native) u.gateN.run (a, b, len); else u.gate.run (a, b, len); break;
                    case 'E': u.eq.run (a, b, len); break;
                    case 'D': if (c.dynX.native) u.dynN.run (a, b, len); else u.dyn.run (a, b, len); break;
                    case 'I': runInsert (c.pre, a, b, len); break;
                    default: break;
                }
            {
                const float pl = peakOf (a, len);
                raise (inPeak[(size_t) i], pl);
                raise (inPeakR[(size_t) i], b ? peakOf (b, len) : pl);
            }
            raise (inGr[(size_t) i], 1.0f - (c.dynX.native ? u.dynN.gr : u.dyn.gr));
            raise (inGateGr[(size_t) i], 1.0f - (c.gateX.native ? u.gateN.gr : u.gate.gr));
            if (i == rtaInput.load (std::memory_order_relaxed))
            {
                if (b) { for (int k = 0; k < len; ++k) rtaTmp[(size_t) k] = 0.5f * (a[k] + b[k]); rta.push (rtaTmp.data(), len); }
                else rta.push (a, len);
            }

            // Solo (PFL): abans del mute i del fader
            if (! solo) u.soloG[0].cur = u.soloG[1].cur = 0.0f;
            else
            {
                const float sg = soloIn[(size_t) i].load (std::memory_order_relaxed) ? 1.0f : 0.0f;
                u.soloG[0].add (monL.data(), a, len, sg);
                u.soloG[1].add (monR.data(), b ? b : a, len, sg);
            }

            u.mute.apply (a, b, len, mutedBy (c.mute, c.dca, c.mgrp) ? 0.0f : 1.0f);

            const float fdr = dbGain (c.fdr + dcaDb (c.dca));
            // INS2 és sempre després del fader: amb un efecte a INS2, el senyal post-fader passa per l'efecte
            const float* postA = a;
            const float* postB = b;
            float postF = fdr;                                   // guany que falta aplicar al senyal post-fader
            if (c.post.on && c.post.fx >= 0 && c.post.fx < kFx && mix.fx[(size_t) c.post.fx].type >= 0 && ! fxUsed[(size_t) c.post.fx])
            {
                if (! u.postOn) { u.postG.cur = u.postGB.cur = fdr; u.postOn = true; }   // acaba d'entrar: sense rampa des de 0
                float* pa = u.pa.data();
                float* pb = b ? u.pb.data() : nullptr;
                std::fill (pa, pa + len, 0.0f);
                u.postG.add (pa, a, len, fdr);
                if (pb) { std::fill (pb, pb + len, 0.0f); u.postGB.add (pb, b, len, fdr); }
                runInsert (c.post, pa, pb, len);
                postA = pa; postB = pb; postF = 1.0f;
            }
            else { u.postG.cur = fdr; u.postGB.cur = fdr; u.postOn = false; }
            float pl, pr;
            if (b) balance (c.pan, pl, pr); else monoPan (c.pan, pl, pr);
            const float* srcR = b ? b : a;
            const float* postR = postB ? postB : postA;
            for (int k = 0; k < kMain; ++k)
            {
                const Assign& as = c.main[(size_t) k];
                const float lv = as.on ? dbGain (as.lvl) * (as.pre ? 1.0f : postF) : 0.0f;
                u.mainG[(size_t) (2 * k)].add (mainS[(size_t) k].l.data(), as.pre ? a : postA, len, lv * pl);
                u.mainG[(size_t) (2 * k + 1)].add (mainS[(size_t) k].r.data(), as.pre ? srcR : postR, len, lv * pr);
            }
            for (int bs = 0; bs < kBus; ++bs)
            {
                const Send& sd = c.send[(size_t) bs];
                const Strip& dst = mix.bus[(size_t) bs];
                // GRP (subgrup): només ON/OFF, a 0 dB després del fader i amb el pan del canal; PRE / POST: amb el nivell
                const bool grp = sd.tap == TapGrp;
                const bool pre = sd.tap == TapPre;
                float lv = ! sd.on ? 0.0f : grp ? postF : dbGain (sd.lvl) * (pre ? 1.0f : postF);
                const float* sA = pre ? a : postA;
                const float* sR = pre ? srcR : postR;
                OutUnit& bu = busS[(size_t) bs];
                if (dst.mono)
                {
                    if (b) lv *= 0.5f;
                    u.sendG[(size_t) (2 * bs)].add (bu.l.data(), sA, len, lv);
                    u.sendG[(size_t) (2 * bs + 1)].add (bu.l.data(), sR, len, b ? lv : 0.0f);
                }
                else
                {
                    const float pan = (sd.plink || grp) ? c.pan : sd.pan;
                    float gl, gr;
                    if (b) balance (pan, gl, gr); else monoPan (pan, gl, gr);
                    u.sendG[(size_t) (2 * bs)].add (bu.l.data(), sA, len, lv * gl);
                    u.sendG[(size_t) (2 * bs + 1)].add (bu.r.data(), sR, len, lv * gr);
                }
            }
        }

        // ---- Busos -> mains i matrius; mains -> matrius; matrius ----
        const int rtaO = rtaOut.load (std::memory_order_relaxed);
        for (int bs = 0; bs < kBus; ++bs)  runOut (mix.bus[(size_t) bs], busS[(size_t) bs], len, 0, solo && soloBus[(size_t) bs].load (std::memory_order_relaxed), solo,
                                                   busPeak[(size_t) bs], busPeakR[(size_t) bs], busGr[(size_t) bs], rtaO == rtaOutCode (0, bs));
        for (int k = 0; k < kMain; ++k)    runOut (mix.main[(size_t) k], mainS[(size_t) k], len, 1, solo && soloMain[(size_t) k].load (std::memory_order_relaxed), solo,
                                                   mainPeak[(size_t) k], mainPeakR[(size_t) k], mainGr[(size_t) k], rtaO == rtaOutCode (1, k));
        for (int k = 0; k < kMtx; ++k)     runOut (mix.mtx[(size_t) k], mtxS[(size_t) k], len, 2, solo && soloMtx[(size_t) k].load (std::memory_order_relaxed), solo,
                                                   mtxPeak[(size_t) k], mtxPeakR[(size_t) k], mtxGr[(size_t) k], rtaO == rtaOutCode (2, k));

        // Monitor: sense solos, la font triada (per defecte el main 1)
        if (! solo)
        {
            const OutUnit& u = monitorUnit();
            std::copy (u.outL.begin(), u.outL.begin() + len, monL.begin());
            std::copy (u.outR.begin(), u.outR.begin() + len, monR.begin());
        }
        const float mg = dbGain (monitorDb.load (std::memory_order_relaxed));
        for (int k = 0; k < len; ++k) { monL[(size_t) k] *= mg; monR[(size_t) k] *= mg; }

        // ---- Sortides de la targeta ----
        for (int co = 0; co < numOut && co < kMaxCardOut; ++co)
        {
            const int code = outMap[(size_t) co].load (std::memory_order_relaxed);
            if (code < 0 || out[co] == nullptr) continue;
            const int g = code / kMaxOutPerGroup, k = code % kMaxOutPerGroup;
            if (g >= kNumOutGroups || k >= outGroupSize (g)) continue;
            const OutRoute& r = mix.out[(size_t) g][(size_t) k];
            const float* s = outputSource (in, numIn, r, off, len);
            if (s != nullptr) for (int i = 0; i < len; ++i) out[co][off + i] += s[i];
        }
        const int ml = monOutL.load (std::memory_order_relaxed), mr = monOutR.load (std::memory_order_relaxed);
        if (ml >= 0 && ml < numOut && out[ml] != nullptr) for (int i = 0; i < len; ++i) out[ml][off + i] += monL[(size_t) i];
        if (mr >= 0 && mr < numOut && out[mr] != nullptr) for (int i = 0; i < len; ++i) out[mr][off + i] += monR[(size_t) i];

        // Senyals interns per al tros següent
        forEachOut ([len] (OutUnit& s)
        {
            std::copy (s.outL.begin(), s.outL.begin() + len, s.lastL.begin());
            std::copy (s.outR.begin(), s.outR.begin() + len, s.lastR.begin());
        });
        lastLen = len;
    }

    const float* outputSource (const float* const* in, int numIn, const OutRoute& r, int off, int len) const
    {
        if (r.grp < 0 || r.n < 1) return nullptr;
        const int idx = r.n - 1, strip = idx / 2, side = idx % 2;
        const OutUnit* u = nullptr;
        switch (r.grp)
        {
            case G_BUS:  if (strip < kBus) u = &busS[(size_t) strip]; break;
            case G_MAIN: if (strip < kMain) u = &mainS[(size_t) strip]; break;
            case G_MTX:  if (strip < kMtx) u = &mtxS[(size_t) strip]; break;
            case G_MON:  return side == 0 ? monL.data() : monR.data();
            default:     return source (in, numIn, r.grp, idx, off, len);   // directa d'una entrada
        }
        if (u == nullptr) return nullptr;
        return side == 0 ? u->outL.data() : u->outR.data();
    }

    const OutUnit& monitorUnit() const
    {
        const int code = monSource.load (std::memory_order_relaxed), n = code % 32;
        if (code >= kMonMtx && n < kMtx) return mtxS[(size_t) n];
        if (code >= kMonBus && code < kMonMtx && n < kBus) return busS[(size_t) n];
        return mainS[(size_t) (code >= 0 && code < kMain ? code : 0)];
    }

    void runOut (const Strip& s, OutUnit& u, int len, int kind, bool soloed, bool anySoloOn,
                 std::atomic<float>& peak, std::atomic<float>& peakR, std::atomic<float>& grMeter, bool toRta = false)
    {
        float* l = u.l.data();
        float* r = s.mono ? nullptr : u.r.data();
        if (s.trim != 0.0f) { const float t = dbGain (s.trim); for (int k = 0; k < len; ++k) { l[k] *= t; if (r) r[k] *= t; } }
        runInsert (s.pre, l, r, len);
        u.eq.run (l, r, len);
        if (s.dynX.native) u.dynN.run (l, r, len); else u.dyn.run (l, r, len);
        if (toRta)
        {
            if (r) { for (int k = 0; k < len; ++k) rtaTmp[(size_t) k] = 0.5f * (l[k] + r[k]); rta.push (rtaTmp.data(), len); }
            else rta.push (l, len);
        }
        u.mute.apply (l, r, len, mutedBy (s.mute, s.dca, s.mgrp) ? 0.0f : 1.0f);
        // Pre-fader (per als envios "pre")
        std::copy (l, l + len, u.preL.begin());
        std::copy (r ? r : l, (r ? r : l) + len, u.preR.begin());
        // Post-fader i pan -> la sortida de la tira (L/R)
        const float fdr = dbGain (s.fdr + dcaDb (s.dca));
        float gl, gr;
        if (r) balance (s.pan, gl, gr); else monoPan (s.pan, gl, gr);
        if (! r) { gl *= 1.41421356f; gr *= 1.41421356f; }      // un bus mono al centre surt a 0 dB per cada costat
        std::fill (u.outL.begin(), u.outL.begin() + len, 0.0f);
        std::fill (u.outR.begin(), u.outR.begin() + len, 0.0f);
        u.fdrL.add (u.outL.data(), l, len, fdr * gl);
        u.fdrR.add (u.outR.data(), r ? r : l, len, fdr * gr);
        // INS2: sempre després del fader
        if (s.post.on && s.post.fx >= 0)
        {
            runInsert (s.post, u.outL.data(), r ? u.outR.data() : nullptr, len);
            if (! r) std::copy (u.outL.begin(), u.outL.begin() + len, u.outR.begin());
        }
        raise (peak, peakOf (u.outL.data(), len));
        raise (peakR, peakOf (u.outR.data(), len));
        raise (grMeter, 1.0f - (s.dynX.native ? u.dynN.gr : u.dyn.gr));
        if (! anySoloOn) u.soloG[0].cur = u.soloG[1].cur = 0.0f;
        else
        {
            u.soloG[0].add (monL.data(), u.outL.data(), len, soloed ? 1.0f : 0.0f);
            u.soloG[1].add (monR.data(), u.outR.data(), len, soloed ? 1.0f : 0.0f);
        }
        // Envios
        auto sendTo = [&] (OutUnit& dst, const Assign& as, Ramp& gL, Ramp& gR, bool dstMono)
        {
            const float lv = as.on ? dbGain (as.lvl) : 0.0f;
            const float* sl = as.pre ? u.preL.data() : u.outL.data();
            const float* sr = as.pre ? u.preR.data() : u.outR.data();
            if (dstMono) { gL.add (dst.l.data(), sl, len, lv * 0.5f); gR.add (dst.l.data(), sr, len, lv * 0.5f); }
            else         { gL.add (dst.l.data(), sl, len, lv);        gR.add (dst.r.data(), sr, len, lv); }
        };
        if (kind == 0)
            for (int k = 0; k < kMain; ++k)
                sendTo (mainS[(size_t) k], s.main[(size_t) k], u.mainG[(size_t) (2 * k)], u.mainG[(size_t) (2 * k + 1)], mix.main[(size_t) k].mono);
        if (kind == 2) return;                                         // les matrius no envien enlloc
        for (int k = 0; k < kMtx; ++k)
            sendTo (mtxS[(size_t) k], s.mtx[(size_t) k], u.mtxG[(size_t) (2 * k)], u.mtxG[(size_t) (2 * k + 1)], mix.mtx[(size_t) k].mono);
    }

    template <typename F> void forEachOut (F&& f)
    {
        for (auto& u : busS) f (u);
        for (auto& u : mainS) f (u);
        for (auto& u : mtxS) f (u);
    }

    static float peakOf (const float* x, int n) { float p = 0.0f; for (int i = 0; i < n; ++i) p = std::max (p, std::abs (x[i])); return p; }
    static void raise (std::atomic<float>& a, float v)
    {
        float cur = a.load (std::memory_order_relaxed);
        while (v > cur && ! a.compare_exchange_weak (cur, v, std::memory_order_relaxed)) {}
    }

    double fs = 48000.0;
    Mix mix;
    uint64_t seenVersion = 0;
    bool dirty = true;
    std::array<InUnit, kIn> inS;
    std::array<OutUnit, kBus> busS;
    std::array<OutUnit, kMain> mainS;
    std::array<OutUnit, kMtx> mtxS;
    std::array<std::unique_ptr<m32::FxProcessor>, kFx> fx;
    std::array<NativeChain, kFx> native;
    std::array<Combinator5, kFx> cmb;
    std::array<bool, kFx> fxUsed {};
    std::vector<float> monL, monR, tmpL, tmpR, zero, rtaTmp;
    int lastLen = 0;
};

} // namespace wing
