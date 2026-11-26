// DynKit.h - Els models dels llocs GATE i COMP que fa sonar fxkit (no el NativeChain del nucli): compartit amb M32Emu.
//
//   WAVE     Wave Designer (el model de la WING; el nucli el té sense so): WaveDesigner.h, calibrat amb el Smack Attack
//   SPLTD-C  Transient Designer (circuit): l'SPL Transient Designer de l'esquema (SplTdCircuit.h), amb les claus del
//            Wave Designer. Com el LA-2A (circuit) i el 1176 (circuit) (wing::circuitLibrary): a la memòria es desaria
//            com un WAVE i una marca nostra (vegeu fxkit/PER_A_M32EMU.md).
//
// L'amfitrió: el model i les claus (circuits(), findCircuit()), la configuració de l'estat JSON del lloc (cfgOf) i una
// Unit per lloc, que sona en el lloc (process) al fil d'àudio. configure() no reserva memòria.
// Les claus (les del WAVE): att (ATTACK, -100..100), sust (SUSTAIN, -100..100), g (OUT GAIN, dB), mix (%), gain (dB).
#pragma once
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>
#include "../../core/wingdyn/All.h"                  // wing::DynModel, wing::dyn::waveDesigner()
#include "SplTdCircuit.h"
#include "WaveDesigner.h"

namespace fxkit::dyn {

enum Kind { kNone = 0, kWave = 1, kSplTd = 2 };

// Els circuits de fxkit per als llocs GATE i COMP (com wing::circuitLibrary)
inline const std::vector<wing::DynModel>& circuits()
{
    static const std::vector<wing::DynModel> lib {
        { "SPLTD-C", "Transient Designer (circuit)", "ALTRES", true, wing::dyn::waveDesigner().params, nullptr, "fxkit/dyn/SplTdCircuit.h", "WAVE" },
    };
    return lib;
}
inline const wing::DynModel* findCircuit (const std::string& code)
{
    for (const auto& m : circuits()) if (code == m.code) return &m;
    return nullptr;
}
// Si aquest model el fa sonar fxkit (i quin)
inline int kindOf (const std::string& code) { return code == "WAVE" ? kWave : code == "SPLTD-C" ? kSplTd : kNone; }

struct Cfg
{
    int kind = kNone;
    float att = 0.0f, sust = 0.0f;          // -100..100
    float outDb = 0.0f;                     // OUT GAIN + GAIN (dB)
    float mix = 1.0f;                       // 0..1
    bool operator== (const Cfg& o) const { return kind == o.kind && att == o.att && sust == o.sust && outDb == o.outDb && mix == o.mix; }
};
inline Cfg cfgOf (const wing::JValue* v)
{
    Cfg c;
    if (v == nullptr) return c;
    const wing::FxRead r { v };
    c.kind = kindOf (r.text ("mdl"));
    c.att = (float) std::clamp (r.num ("att", 0), -100.0, 100.0);
    c.sust = (float) std::clamp (r.num ("sust", 0), -100.0, 100.0);
    c.outDb = (float) (r.num ("g", 0) + r.num ("gain", 0));
    c.mix = (float) std::clamp (r.num ("mix", 100) / 100.0, 0.0, 1.0);
    return c;
}

// Un lloc: el WAVE (enllaçat: el detector és el canal més alt) o el circuit (un per canal, com l'aparell)
class Unit
{
public:
    void configure (const Cfg& c, double fs)
    {
        const bool fresh = fs != rate || c.kind != cfg.kind;
        cfg = c; rate = fs;
        if (fresh)
        {
            wave.prepare (fs);
            for (auto& t : td) t.prepare ((float) fs);
        }
        wave.set (c.att, c.sust);
        for (auto& t : td) { t.attack = c.att / 100.0f; t.sustain = c.sust / 100.0f; }
        outG = std::pow (10.0f, c.outDb / 20.0f);
    }
    void reset() { wave.reset(); for (auto& t : td) t.reset(); }

    // En el lloc; R = nullptr: mono. grDb: la reducció més gran del bloc (dB, positiva; 0 si només ha pujat)
    void process (float* L, float* R, int n)
    {
        float most = 0.0f;
        const float mx = cfg.mix;
        for (int i = 0; i < n; ++i)
        {
            const float dl = L[i], dr = R != nullptr ? R[i] : 0.0f;
            float wl, wr, gDb;
            if (cfg.kind == kSplTd)
            {
                wl = td[0].process (dl);
                wr = R != nullptr ? td[1].process (dr) : 0.0f;
                gDb = R != nullptr ? std::min (td[0].gainDb(), td[1].gainDb()) : td[0].gainDb();
            }
            else
            {
                const double g = wave.gainFor (std::max (std::abs (dl), std::abs (dr)));
                wl = (float) (dl * g); wr = (float) (dr * g);
                gDb = (float) wave.gainDb();
            }
            most = std::min (most, gDb);
            if (mx >= 1.0f) { L[i] = wl * outG; if (R != nullptr) R[i] = wr * outG; }     // (sense barreja: exacte)
            else
            {
                L[i] = dl + (wl * outG - dl) * mx;
                if (R != nullptr) R[i] = dr + (wr * outG - dr) * mx;
            }
        }
        grDb = -most;
    }
    float grDb = 0.0f;
    const Cfg& current() const { return cfg; }

private:
    Cfg cfg;
    double rate = 0.0;
    float outG = 1.0f;
    WaveDesigner wave;
    SplTdCircuit td[2];
};

} // namespace fxkit::dyn
