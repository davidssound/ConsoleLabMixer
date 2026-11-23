// ChannelStrip.h - Processat d'un canal tipus M32: HPF -> Gate -> (Dyn) -> EQ 4 bandes -> (Dyn)
// És una aproximació: els VALORS són els de la taula, el SO s'hi assembla però no és idèntic.
#pragma once
#include "M32Map.h"
#include "MixerState.h"
#include <algorithm>
#include <cmath>
#include <complex>

namespace m32 {

// ---------------------------------------------------------------------------
struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    double z1 = 0, z2 = 0;
    bool bypass = true;

    inline float process (float xf)
    {
        if (bypass) return xf;
        double x = xf;
        double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return (float) y;
    }
    void reset() { z1 = z2 = 0; }

    // Resposta en dB a una freqüència (per dibuixar la corba d'EQ)
    double magnitudeDb (double freq, double fs) const
    {
        if (bypass) return 0.0;
        const double w = 2.0 * 3.14159265358979323846 * freq / fs;
        const std::complex<double> z1c = std::polar (1.0, -w), z2c = std::polar (1.0, -2.0 * w);
        const auto h = (b0 + b1 * z1c + b2 * z2c) / (1.0 + a1 * z1c + a2 * z2c);
        return 20.0 * std::log10 (std::max (1e-9, std::abs (h)));
    }

    void setNormalised (double nb0, double nb1, double nb2, double na0, double na1, double na2)
    {
        b0 = nb0 / na0; b1 = nb1 / na0; b2 = nb2 / na0; a1 = na1 / na0; a2 = na2 / na0;
        bypass = false;
    }

    // Filtre de primer ordre (6 dB/oct)
    void setFirstOrder (bool highPass, double fs, double freq)
    {
        freq = std::clamp (freq, 10.0, fs * 0.49);
        const double w = std::tan (3.14159265358979323846 * freq / fs);
        const double a1n = (w - 1.0) / (w + 1.0);
        if (highPass) { b0 = 1.0 / (1.0 + w); b1 = -b0; }
        else          { b0 = w / (1.0 + w);   b1 = b0; }
        b2 = 0.0; a1 = a1n; a2 = 0.0;
        bypass = false;
    }

    // Passa-alts o passa-baixos de segon ordre amb una Q donada
    void setPass (bool highPass, double fs, double freq, double q)
    {
        freq = std::clamp (freq, 10.0, fs * 0.49);
        const double w0 = 2.0 * 3.14159265358979323846 * freq / fs;
        const double cw = std::cos (w0), alpha = std::sin (w0) / (2.0 * q);
        if (highPass) setNormalised ((1 + cw) / 2, -(1 + cw), (1 + cw) / 2, 1 + alpha, -2 * cw, 1 - alpha);
        else          setNormalised ((1 - cw) / 2, 1 - cw, (1 - cw) / 2, 1 + alpha, -2 * cw, 1 - alpha);
    }

    // Fórmules del "Audio EQ Cookbook" (R. Bristow-Johnson)
    void set (int type, double fs, double freq, double gainDb, double q)
    {
        freq = std::clamp (freq, 10.0, fs * 0.49);
        q = std::max (q, 0.05);
        const double w0 = 2.0 * 3.14159265358979323846 * freq / fs;
        const double cw = std::cos (w0), sw = std::sin (w0);
        const double A = std::pow (10.0, gainDb / 40.0);
        double alpha = sw / (2.0 * q);

        switch (type)
        {
            case map::LCut:   // passa-alts 12 dB/oct (la Q no s'aplica)
                alpha = sw / (2.0 * 0.70710678);
                setNormalised ((1 + cw) / 2, -(1 + cw), (1 + cw) / 2, 1 + alpha, -2 * cw, 1 - alpha);
                break;
            case map::HCut:   // passa-baixos 12 dB/oct (la Q no s'aplica)
                alpha = sw / (2.0 * 0.70710678);
                setNormalised ((1 - cw) / 2, 1 - cw, (1 - cw) / 2, 1 + alpha, -2 * cw, 1 - alpha);
                break;
            case map::LShv:
            {
                alpha = sw / (2.0 * std::clamp (q, 0.3, 1.5));
                const double sa = 2 * std::sqrt (A) * alpha;
                setNormalised (A * ((A + 1) - (A - 1) * cw + sa), 2 * A * ((A - 1) - (A + 1) * cw), A * ((A + 1) - (A - 1) * cw - sa),
                               (A + 1) + (A - 1) * cw + sa, -2 * ((A - 1) + (A + 1) * cw), (A + 1) + (A - 1) * cw - sa);
                break;
            }
            case map::HShv:
            {
                alpha = sw / (2.0 * std::clamp (q, 0.3, 1.5));
                const double sa = 2 * std::sqrt (A) * alpha;
                setNormalised (A * ((A + 1) + (A - 1) * cw + sa), -2 * A * ((A - 1) + (A + 1) * cw), A * ((A + 1) + (A - 1) * cw - sa),
                               (A + 1) - (A - 1) * cw + sa, 2 * ((A - 1) - (A + 1) * cw), (A + 1) - (A - 1) * cw - sa);
                break;
            }
            case map::VEQ:    // "vintage": Q proporcional al guany (més ample amb poc guany)
                alpha = sw / (2.0 * q * (0.4 + 0.6 * std::min (std::abs (gainDb), 15.0) / 15.0));
                [[fallthrough]];
            case map::PEQ:
            default:
                if (std::abs (gainDb) < 0.01) { bypass = true; return; }
                setNormalised (1 + alpha * A, -2 * cw, 1 - alpha * A, 1 + alpha / A, -2 * cw, 1 - alpha / A);
                break;
        }
    }
};

// Una banda d'EQ: un o dos biquads (els filtres de creuament de 18/24 dB/oct en necessiten dos).
// Als busos/main, les bandes 1-3 en tipus BU/BS/LR fan de passa-alts i les 4-6 de passa-baixos.
struct EqBand
{
    Biquad s1, s2;

    void set (int type, bool lowerHalf, double fs, double f, double gainDb, double q)
    {
        s2.bypass = true;
        if (type < map::BU6) { s1.set (type, fs, f, gainDb, q); return; }
        const bool hp = lowerHalf;
        switch (type)
        {
            case map::BU6:  s1.setFirstOrder (hp, fs, f); break;
            case map::BU12: s1.setPass (hp, fs, f, 0.7071); break;
            case map::BS12: s1.setPass (hp, fs, f, 0.5773); break;
            case map::LR12: s1.setPass (hp, fs, f, 0.5); break;
            case map::BU18: s1.setFirstOrder (hp, fs, f); s2.setPass (hp, fs, f, 1.0); break;
            case map::BU24: s1.setPass (hp, fs, f, 0.5412); s2.setPass (hp, fs, f, 1.3066); break;
            case map::BS24: s1.setPass (hp, fs, f, 0.5219); s2.setPass (hp, fs, f, 0.8055); break;
            case map::LR24: default: s1.setPass (hp, fs, f, 0.7071); s2.setPass (hp, fs, f, 0.7071); break;
        }
    }
    inline float process (float x) { return s2.process (s1.process (x)); }
    double magnitudeDb (double f, double fs) const { return s1.magnitudeDb (f, fs) + s2.magnitudeDb (f, fs); }
    void reset() { s1.reset(); s2.reset(); }
};

// Coeficient d'un filtre d'un pol a partir d'un temps en ms (0 ms = instantani)
inline float timeCoeff (float ms, double fs)
{
    if (ms <= 0.0f) return 0.0f;
    return (float) std::exp (-1.0 / (ms * 0.001 * fs));
}

// ---------------------------------------------------------------------------
struct GateProc
{
    bool on = false;
    int mode = map::Gate;
    float thr = -40, range = 40, ratio = 2;
    float att = 0, rel = 0, detRel = 0;
    int holdSamples = 0, holdCount = 0;
    float env = 0, gainDb = 0;

    void reset() { env = 0; gainDb = 0; holdCount = 0; }

    inline float process (float x)
    {
        if (! on) return x;
        const float ax = std::abs (x);
        env = ax > env ? ax : env * detRel + ax * (1 - detRel);
        // (el llindar es compara en lineal: el pas a dB només cal a l'expansor per sota del llindar)
        if (thr != cThr) { cThr = thr; thrLin = map::dbToGain (thr); }
        const bool above = env >= thrLin;

        float target = 0;
        switch (mode)
        {
            case map::Gate: target = above ? 0.0f : -range; break;
            case map::Duck: target = above ? -range : 0.0f; break;
            default:        target = above ? 0.0f : std::max (-range, (map::gainToDb (env) - thr) * (ratio - 1)); break;
        }

        if (target >= gainDb)   { gainDb = target + (gainDb - target) * att; holdCount = holdSamples; }
        else if (holdCount > 0) { --holdCount; }
        else                    { gainDb = target + (gainDb - target) * rel; }
        return gainDb > -1e-4f ? x : x * map::dbToGain (gainDb);           // (oberta: sense pow)
    }
private:
    float cThr = 1e30f, thrLin = 1.0f;
public:
};

// ---------------------------------------------------------------------------
struct DynProc
{
    bool on = false;
    int mode = map::Comp;
    bool rms = false, logEnv = true;
    float thr = 0, ratio = 3, kneeDb = 0, makeup = 1, mix = 1;
    float att = 0, rel = 0, detRel = 0, rmsCoeff = 0;
    // Alliberament en dues etapes (com un LA-2A): una part (split, 0..1) de la reducció torna amb rel2 (lent) i la
    // resta amb rel. split = 0: una sola etapa (només logEnv)
    float split = 0, rel2 = 0;
    int holdSamples = 0, holdCount = 0;
    float env = 0, ms = 0, grDb = 0, grLin = 1, grFast = 0, grSlow = 0;

    void reset() { env = ms = grDb = grFast = grSlow = 0; grLin = 1; holdCount = 0; }

    // El detector en lineal on la corba val 0 dB segur: per sota d'aquí (compressor: l'inici del colze) o per sobre
    // (expansor: el llindar). Així no cal passar a dB les mostres que no comprimeixen.
    inline bool quiet (float lin)
    {
        if (thr != cThr || kneeDb != cKnee || mode != cMode)
        {
            cThr = thr; cKnee = kneeDb; cMode = mode;
            zeroLin = map::dbToGain (mode == map::Expander ? thr : thr - std::max (0.0f, kneeDb) * 0.5f);
        }
        return mode == map::Expander ? lin >= zeroLin : lin < zeroLin;
    }
    float cThr = 1e30f, cKnee = -1.0f, zeroLin = 0.0f;
    int cMode = -1;
    static inline float toGain (float db) { return db > -1e-4f ? 1.0f : map::dbToGain (db); }   // (sense reducció: 1)

    inline float curve (float lvl) const
    {
        if (mode == map::Expander)
        {
            const float under = lvl - thr;
            return under >= 0 ? 0.0f : std::max (-60.0f, under * (ratio - 1));
        }
        const float over = lvl - thr;
        const float slope = 1.0f / ratio - 1.0f;
        if (kneeDb > 0 && 2 * std::abs (over) <= kneeDb)
            return slope * (over + kneeDb / 2) * (over + kneeDb / 2) / (2 * kneeDb);
        return over > 0 ? slope * over : 0.0f;
    }

    inline float process (float x)
    {
        if (! on) return x;
        const float wet = x * gainFor (x);
        return mix >= 0.999f ? wet : x + (wet - x) * mix;
    }

    // Guany (lineal, amb el makeup) per a una mostra del detector. Per a estèreo: la més gran de L i R.
    inline float gainFor (float x)
    {
        float lin;
        if (rms)
        {
            ms = x * x + (ms - x * x) * rmsCoeff;
            lin = std::sqrt (ms) * 1.41421356f;                   // RMS escalat a pic de sinus
        }
        else
        {
            const float ax = std::abs (x);
            env = ax > env ? ax : env * detRel + ax * (1 - detRel);
            lin = env;
        }

        const float target = quiet (lin) ? 0.0f : curve (map::gainToDb (lin));
        float g;
        if (logEnv && split > 0)
        {
            grFast = target + (grFast - target) * (target < grFast ? att : rel);
            grSlow = target + (grSlow - target) * (target < grSlow ? att : rel2);
            grDb = grFast + (grSlow - grFast) * split;
            g = toGain (grDb);
        }
        else if (logEnv)
        {
            if (target < grDb)      { grDb = target + (grDb - target) * att; holdCount = holdSamples; }
            else if (holdCount > 0) { --holdCount; }
            else                    { grDb = target + (grDb - target) * rel; }
            g = toGain (grDb);
        }
        else
        {
            const float tLin = map::dbToGain (target);
            if (tLin < grLin)       { grLin = tLin + (grLin - tLin) * att; holdCount = holdSamples; }
            else if (holdCount > 0) { --holdCount; }
            else                    { grLin = tLin + (grLin - tLin) * rel; }
            g = grLin;
        }
        return g * makeup;
    }

    float gainReductionDb() const { return logEnv ? grDb : map::gainToDb (grLin); }
};

// ---------------------------------------------------------------------------
class ChannelStrip
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        hpf.reset();
        for (auto& b : eq) b.reset();
        gate.reset();
        dyn.reset();
    }

    // Es crida un cop per bloc: llegeix l'estat i recalcula coeficients
    void update (const MixerState& s, int c)
    {
        // HPF del preamp
        if (s.geti (c, P_HPON)) hpf.set (map::LCut, fs, map::hpfHz (s.get (c, P_HPF)), 0, 0.7071);
        else                    hpf.bypass = true;

        // Gate
        gate.on    = s.geti (c, P_GATE_ON) != 0;
        gate.mode  = s.geti (c, P_GATE_MODE);
        gate.thr   = map::gateThrDb (s.get (c, P_GATE_THR));
        gate.range = map::gateRangeDb (s.get (c, P_GATE_RANGE));
        gate.ratio = gate.mode == map::Exp2 ? 2.0f : gate.mode == map::Exp3 ? 3.0f : 4.0f;
        gate.att   = timeCoeff (map::gateAttackMs (s.get (c, P_GATE_ATT)), fs);
        gate.rel   = timeCoeff (map::releaseMs (s.get (c, P_GATE_REL)), fs);
        gate.detRel = timeCoeff (10.0f, fs);
        gate.holdSamples = (int) (map::holdMs (s.get (c, P_GATE_HOLD)) * 0.001 * fs);

        // Dinàmica
        dyn.on     = s.geti (c, P_DYN_ON) != 0;
        dyn.mode   = s.geti (c, P_DYN_MODE);
        dyn.rms    = s.geti (c, P_DYN_DET) == 1;
        dyn.logEnv = s.geti (c, P_DYN_ENV) == 1;
        dyn.thr    = map::dynThrDb (s.get (c, P_DYN_THR));
        dyn.ratio  = map::dynRatio (s.geti (c, P_DYN_RATIO));
        dyn.kneeDb = map::dynKnee (s.get (c, P_DYN_KNEE)) * 6.0f;   // aproximació de l'amplada del knee
        dyn.makeup = map::dbToGain (map::dynMakeupDb (s.get (c, P_DYN_MGAIN)));
        dyn.mix    = map::dynMixPct (s.get (c, P_DYN_MIX)) / 100.0f;
        dyn.att    = timeCoeff (map::dynAttackMs (s.get (c, P_DYN_ATT)), fs);
        dyn.rel    = timeCoeff (map::releaseMs (s.get (c, P_DYN_REL)), fs);
        dyn.detRel = timeCoeff (10.0f, fs);
        dyn.rmsCoeff = timeCoeff (10.0f, fs);
        dyn.holdSamples = (int) (map::holdMs (s.get (c, P_DYN_HOLD)) * 0.001 * fs);
        dynPost = s.geti (c, P_DYN_POS) == 1;

        // EQ
        eqOn = s.geti (c, P_EQ_ON) != 0;
        for (int b = 0; b < kNumEqBands; ++b)
        {
            const int base = P_EQ1_TYPE + b * 4;
            eq[b].set (s.geti (c, (ChParam) base), fs,
                       map::eqFreqHz (s.get (c, (ChParam) (base + 1))),
                       map::eqGainDb (s.get (c, (ChParam) (base + 2))),
                       map::eqQ (s.get (c, (ChParam) (base + 3))));
        }
    }

    // Punts de presa per als envios (opcionals): IN/LC (després del low cut), abans i després de l'EQ
    void process (float* buf, int n, float* tapIn = nullptr, float* tapPreEq = nullptr, float* tapPostEq = nullptr)
    {
        for (int i = 0; i < n; ++i)
        {
            float x = hpf.process (buf[i]);
            if (tapIn) tapIn[i] = x;
            x = gate.process (x);
            if (! dynPost) x = dyn.process (x);
            if (tapPreEq) tapPreEq[i] = x;
            if (eqOn) for (auto& b : eq) x = b.process (x);
            if (tapPostEq) tapPostEq[i] = x;
            if (dynPost) x = dyn.process (x);
            buf[i] = x;
        }
    }

    float gainReductionDb() const { return dyn.on ? dyn.gainReductionDb() : 0.0f; }
    float gateReductionDb() const { return gate.on ? gate.gainDb : 0.0f; }


private:
    double fs = 48000.0;
    Biquad hpf;
    Biquad eq[kNumEqBands];
    bool eqOn = true, dynPost = true;
    GateProc gate;
    DynProc dyn;
};

} // namespace m32
