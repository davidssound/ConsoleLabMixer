// FxDsp.h - Emulació aproximada dels efectes del rack de la X32/M32, amb els mateixos paràmetres.
// No és el so exacte de la taula (els algorismes són de Behringer/TC/Lexicon...), però cada paràmetre
// fa el que diu, amb el mateix rang, perquè una escena preparada aquí s'hi assembli.
//
// Un FxProcessor és un slot del rack: rep L/R i torna L/R (in place). Llegeix el tipus i els paràmetres
// de MixerState a cada bloc. Les reverbs i els retards de "send" (FX1-4) donen només el senyal processat.
//
// Aquí hi ha la classe (l'estat, que es comparteix entre tots els tipus, i render(), que tria el processat segons el
// tipus). El processat de cada efecte és en un fitxer a fxdsp/ (un per efecte, vegeu fxdsp/README.md); les peces
// petites a fxdsp/Blocks.h i el motor de reverb a fxdsp/ReverbCore.h. Molts efectes de la WING fan servir aquests
// motors (cada fitxer diu quins).
#pragma once
#include "fxdsp/Blocks.h"
#include "fxdsp/ReverbCore.h"
#include "ChannelStrip.h"
#include "ChannelUnit.h"
#include "FxDefs.h"
#include "MixerState.h"
#include <algorithm>
#include <atomic>
#include <memory>
#include <cmath>
#include <cstdint>
#include <vector>

namespace m32 {

// =================================================================================================
class FxProcessor
{
public:
    void prepare (double sampleRate, int maxBlockSize)
    {
        fs = sampleRate;
        cap = std::max (16, maxBlockSize);
        reverb.prepare (fs);
        for (auto& l : longLine) l.allocate ((size_t) (3.2 * fs));
        for (auto& v : mod) v.d.allocate ((size_t) (0.08 * fs));
        for (auto& v : pitch) v.d.allocate ((size_t) (0.6 * fs));
        for (auto& b : tmp) b.assign ((size_t) cap, 0.0f);
        prepared = true;
        resetState();
    }

    bool isPrepared() const { return prepared; }
    float gainReductionDb() const { return grMeter; }
    // De-essers (DES, DES2): reducció de cada banda, en dB (negatiu): 0 = LO A/L, 1 = HI A/L, 2 = LO B/R, 3 = HI B/R
    float bandGainReductionDb (int k) const { return bandGr[k & 3]; }
    // Pic del darrer bloc, d'entrada i de sortida de l'efecte: side 0 = L, 1 = R, -1 = el més alt
    float inputPeak (int side = -1) const  { return side < 0 ? std::max (inPk[0], inPk[1]) : inPk[side & 1]; }
    float outputPeak (int side = -1) const { return side < 0 ? std::max (outPk[0], outPk[1]) : outPk[side & 1]; }

    // Processa el slot 'slot' (0..7) segons l'estat. L i R s'escriuen in place.
    void process (const MixerState& st, int slot, float* L, float* R, int n)
    {
        if (! prepared) return;
        const int type = fxGlobalType (slot, st.fxTypeLocal (slot));
        const auto& defs = fxTypes()[(size_t) type].params;
        float real[64] {};
        for (size_t i = 0; i < defs.size() && i < 64; ++i) real[i] = defs[i].toReal (st.fxParRaw (slot, (int) i));
        processReal (type, real, L, R, n);
    }

    // El mateix amb el tipus (0..60) i els paràmetres ja en unitats reals (p. ex. per a la WING)
    void processReal (int type, const float* real, float* L, float* R, int n)
    {
        if (! prepared || type < 0 || type >= FX_NUM_TYPES) return;
        if (type != curType) { curType = type; resetState(); }
        for (int i = 0; i < 64; ++i) pv[(size_t) i] = real[i];
        float piL = 0.0f, piR = 0.0f;
        for (int i = 0; i < n; ++i) { piL = std::max (piL, std::abs (L[i])); piR = std::max (piR, std::abs (R[i])); }
        for (int off = 0; off < n; off += cap)
        {
            const int len = std::min (cap, n - off);
            render (type, L + off, R + off, len);
        }
        for (int i = 0; i < n; ++i)                      // seguretat: res d'infinits ni NaN
        {
            if (! std::isfinite (L[i])) { L[i] = 0.0f; resetState(); }
            if (! std::isfinite (R[i])) { R[i] = 0.0f; resetState(); }
        }
        float poL = 0.0f, poR = 0.0f;
        for (int i = 0; i < n; ++i) { poL = std::max (poL, std::abs (L[i])); poR = std::max (poR, std::abs (R[i])); }
        inPk[0] = piL; inPk[1] = piR; outPk[0] = poL; outPk[1] = poR;
        ++blocks;
    }
    uint32_t processedBlocks() const { return blocks; }

private:
    using RP = fxd::ReverbParams;
    float P (int i) const { return pv[(size_t) i]; }
    int   E (int i) const { return (int) std::lround (pv[(size_t) i]); }
    static float factorOf (int idx) { static const float f[9] = { 0.25f, 0.375f, 0.5f, 2.0f / 3.0f, 1.0f, 4.0f / 3.0f, 1.5f, 2.0f, 3.0f }; return f[std::max (0, std::min (8, idx))]; }
    static float patternOf (int idx) { static const float f[7] = { 0.25f, 1.0f / 3.0f, 0.375f, 0.5f, 2.0f / 3.0f, 0.75f, 1.0f }; return f[std::max (0, idx) % 7]; }
    float ms (float m) const { return m * 0.001f * (float) fs; }
    static float sizeScale (float v, float lo, float hi, float a, float b) { return a + (b - a) * fxd::clampf ((v - lo) / (hi - lo), 0.0f, 1.0f); }

    void resetState()
    {
        reverb.reset();
        for (auto& l : longLine) l.clear();
        for (auto& v : mod) { v.d.clear(); v.fbLo.reset(); v.fbHi.reset(); }
        for (auto& v : pitch) { v.d.clear(); v.ph = 0.0; }
        for (auto& a : eqs) for (auto& b : a) { b.s1.reset(); b.s2.reset(); }
        for (auto& b : bq) b.reset();
        for (auto& o : op) o.reset();
        for (auto& e : env) e.v = 0.0f;
        for (auto& c : comps) c.grDb = 0.0f;
        for (auto& l : lfo) l.ph = 0.0;
        for (auto& f : fb) f = 0.0f;
        for (auto& s : svf) s = 0.0f;
        for (auto& a : ap) a = 0.0f;
        subState[0] = subState[1] = subState[2] = subState[3] = 0;
        prevSign[0] = prevSign[1] = 0;
        rotSpeed = 0.0f;
        gateEnv = 0.0f; gateTimer = 0; gateArmed = true;
        grMeter = 0.0f;
        for (auto& b : bandGr) b = 0.0f;
    }

    // ---------------------------------------------------------------------------------------------
    void render (int t, float* L, float* R, int n)
    {
        switch (t)
        {
            case FX_HALL: case FX_AMBI: case FX_RPLT: case FX_ROOM: case FX_CHAM: case FX_PLAT: case FX_VREV: case FX_VRM:
                reverbType (t, L, R, n); break;
            case FX_GATE: case FX_RVRS: gatedReverse (t, L, R, n); break;
            case FX_DLY:  stereoDelay (L, R, n); break;
            case FX_3TAP: tapDelay (L, R, n, 3); break;
            case FX_4TAP: tapDelay (L, R, n, 4); break;
            case FX_CRS:  chorusFlanger (L, R, n, false, P (0), P (1), P (2), P (3), P (4), P (5), P (6), P (7), P (8), P (9), P (10), 0, 20, 20000); break;
            case FX_FLNG: chorusFlanger (L, R, n, true, P (0), P (1), P (2), P (3), P (4), P (5), P (6), P (7), P (8), 0, 100, P (11), P (9), P (10)); break;
            case FX_PHAS: phaser (L, R, n); break;
            case FX_DIMC: dimension (L, R, n); break;
            case FX_FILT: moodFilter (L, R, n); break;
            case FX_ROTA: rotary (L, R, n); break;
            case FX_PAN:  tremolo (L, R, n); break;
            case FX_SUB:  subOctaver (L, R, n); break;
            case FX_DRV_CHAM: case FX_CR_R: case FX_FL_R: case FX_D_CR: case FX_D_FL: combo (t, L, R, n); break;
            case FX_MODD: modDelay (L, R, n); break;
            case FX_GEQ2: case FX_TEQ2: graphicEq (L, R, n, true); break;
            case FX_GEQ:  case FX_TEQ:  graphicEq (L, R, n, false); break;
            case FX_DES2: deEsser (L, R, n, true); break;
            case FX_DES:  deEsser (L, R, n, false); break;
            case FX_P1A:  pultec (L, 0, n, 0); pultec (R, 0, n, 1); break;
            case FX_P1A2: pultec (L, 0, n, 0); pultec (R, 11, n, 1); break;
            case FX_PQ5:  midEq (L, 0, n, 0); midEq (R, 0, n, 1); break;
            case FX_PQ5S: midEq (L, 0, n, 0); midEq (R, 9, n, 1); break;
            case FX_WAVD: transient (L, 0, n, 0); transient (R, 3, n, 1); break;
            case FX_LIM:  limiter (L, R, n); break;
            case FX_CMB:  combinator (L, R, n, 0, true); break;
            case FX_CMB2: combinator (L, nullptr, n, 0, false); combinator (R, nullptr, n, 29, false, 1); break;
            case FX_FAC:  fair (L, R, n, 0, true); break;
            case FX_FAC2: fair (L, nullptr, n, 0, false); fair (R, nullptr, n, 7, false, 1); break;
            case FX_FAC1M: fairMs (L, R, n); break;
            case FX_LEC:  leisure (L, R, n, 0); break;
            case FX_LEC2: leisure (L, nullptr, n, 0); leisure (R, nullptr, n, 5, 1); break;
            case FX_ULC:  ultimo (L, R, n, 0); break;
            case FX_ULC2: ultimo (L, nullptr, n, 0); ultimo (R, nullptr, n, 6, 1); break;
            case FX_ENH:  enhancer (L, R, n, true, 0, 0); break;
            case FX_ENH2: enhancer (L, nullptr, n, false, 0, 0); enhancer (R, nullptr, n, false, 8, 1); break;
            case FX_EXC:  exciter (L, 0, n, 0); exciter (R, 0, n, 1); break;
            case FX_EXC2: exciter (L, 0, n, 0); exciter (R, 7, n, 1); break;
            case FX_IMG:  imager (L, R, n); break;
            case FX_EDI:  edison (L, R, n); break;
            case FX_SON:  soundMaxer (L, 0, n, 0); soundMaxer (R, 4, n, 1); break;
            case FX_AMP:  guitarAmp (L, 0, n, 0); guitarAmp (R, 0, n, 1); break;
            case FX_AMP2: guitarAmp (L, 0, n, 0); guitarAmp (R, 9, n, 1); break;
            case FX_DRV:  tube (L, 0, n, 0); tube (R, 0, n, 1); break;
            case FX_DRV2: tube (L, 0, n, 0); tube (R, 10, n, 1); break;
            case FX_PIT:  pitchShift (L, R, n, false); break;
            case FX_PIT2: pitchShift (L, R, n, true); break;
            default: break;
        }
    }

    // ---- El processat de cada efecte: un fitxer per efecte a fxdsp/ (vegeu fxdsp/README.md) -----------------
    // reverb/Reverb.h
    void reverbType (int t, float* L, float* R, int n);
    static constexpr int kWingX = 48;            // fx.real[48..]: valors interns que només posa la WING (la M32, 0)
    void wingHall (fxd::ReverbParams& p);
    // reverb/GatedReverse.h
    void gatedReverse (int t, float* L, float* R, int n);
    // delay/Delay.h
    void stereoDelay (float* L, float* R, int n);
    void delayCommon (float* L, float* R, int n, float dL, float dR, int mode, float fbL, float fbR,
                      float fbLoHz, float fbHiHz, float loCut, float hiCut, float mix);
    // delay/TapDelay.h
    void tapDelay (float* L, float* R, int n, int taps);
    // delay/Combo.h
    void combo (int t, float* L, float* R, int n);
    // delay/ModDelay.h
    void modDelay (float* L, float* R, int n);
    // mod/ChorusFlanger.h
    void chorusFlanger (float* L, float* R, int n, bool flanger, float speed, float depthL, float depthR, float delayL, float delayR,
                        float mixPct, float loCut, float hiCut, float phaseDeg, float wave, float spread, float feedPct,
                        float fbLoHz, float fbHiHz);
    // mod/Phaser.h
    void phaser (float* L, float* R, int n);
    // mod/Dimension.h
    void dimension (float* L, float* R, int n);
    // mod/MoodFilter.h
    float svfStep (int idx, float x, float g, float k, int mode);
    void moodFilter (float* L, float* R, int n);
    // mod/Rotary.h
    void rotary (float* L, float* R, int n);
    // mod/Tremolo.h
    void tremolo (float* L, float* R, int n);
    // mod/SubOctaver.h
    void subOctaver (float* L, float* R, int n);
    // eq/GraphicEq.h
    void graphicEq (float* L, float* R, int n, bool dual);
    // eq/Pultec.h
    void pultec (float* x, int b, int n, int s);
    // eq/MidEq.h
    void midEq (float* x, int b, int n, int s);
    // dyn/DeEsser.h
    void deEsser (float* L, float* R, int n, bool dual);
    // dyn/WaveDesigner.h
    void transient (float* x, int b, int n, int s);
    // dyn/Limiter.h
    static float ceilingClip (float x);
    void limiter (float* L, float* R, int n);
    // dyn/Combinator.h
    void combinator (float* L, float* R, int n, int b, bool stereo, int ci = 0);
    // dyn/Fair.h
    void fairCore (float* x, float* y, int n, int b, int ci);
    void fair (float* L, float* R, int n, int b, bool, int ci = 0);
    void fairMs (float* L, float* R, int n);
    // dyn/Leisure.h
    void leisure (float* L, float* R, int n, int b, int ci = 0);
    // dyn/Ultimo.h
    void ultimo (float* L, float* R, int n, int b, int ci = 0);
    // enh/Enhancer.h
    void enhancer (float* L, float* R, int n, bool stereo, int b, int s);
    // enh/Exciter.h
    void exciter (float* x, int b, int n, int s);
    // enh/Imager.h
    void imager (float* L, float* R, int n);
    // enh/Edison.h
    void edison (float* L, float* R, int n);
    // enh/SoundMaxer.h
    void soundMaxer (float* x, int b, int n, int s);
    // drive/GuitarAmp.h
    void guitarAmp (float* x, int b, int n, int s);
    // drive/Tube.h
    void tube (float* x, int b, int n, int s);
    // pitch/Pitch.h
    void pitchShift (float* L, float* R, int n, bool dual);

    double fs = 48000.0;
    int cap = 512;
    bool prepared = false;
    int curType = -1;
    float pv[64] {};
    float grMeter = 0.0f;
    float bandGr[4] {};
    float inPk[2] {}, outPk[2] {};
    uint32_t blocks = 0;

    fxd::Reverb reverb;
    fxd::DelayLine longLine[2];
    fxd::ModVoice mod[2];
    fxd::PitchVoice pitch[2];
    EqBand eqs[2][31];
    Biquad bq[8];
    fxd::OnePole op[6];
    fxd::Env env[6];
    fxd::Comp comps[2];
    fxd::Lfo lfo[2];
    float fb[2] {};
    float svf[8] {};
    float ap[24] {};
    int subState[4] {}, prevSign[2] {};
    float rotSpeed = 0.0f;
    float gateEnv = 0.0f;
    int gateTimer = 0;
    bool gateArmed = true;
    std::vector<float> tmp[4];
};

} // namespace m32

// El processat de cada efecte
#include "fxdsp/reverb/Reverb.h"
#include "fxdsp/reverb/GatedReverse.h"
#include "fxdsp/delay/Delay.h"
#include "fxdsp/delay/TapDelay.h"
#include "fxdsp/delay/Combo.h"
#include "fxdsp/delay/ModDelay.h"
#include "fxdsp/mod/ChorusFlanger.h"
#include "fxdsp/mod/Phaser.h"
#include "fxdsp/mod/Dimension.h"
#include "fxdsp/mod/MoodFilter.h"
#include "fxdsp/mod/Rotary.h"
#include "fxdsp/mod/Tremolo.h"
#include "fxdsp/mod/SubOctaver.h"
#include "fxdsp/eq/GraphicEq.h"
#include "fxdsp/eq/Pultec.h"
#include "fxdsp/eq/MidEq.h"
#include "fxdsp/dyn/DeEsser.h"
#include "fxdsp/dyn/WaveDesigner.h"
#include "fxdsp/dyn/Limiter.h"
#include "fxdsp/dyn/Combinator.h"
#include "fxdsp/dyn/Fair.h"
#include "fxdsp/dyn/Leisure.h"
#include "fxdsp/dyn/Ultimo.h"
#include "fxdsp/enh/Enhancer.h"
#include "fxdsp/enh/Exciter.h"
#include "fxdsp/enh/Imager.h"
#include "fxdsp/enh/Edison.h"
#include "fxdsp/enh/SoundMaxer.h"
#include "fxdsp/drive/GuitarAmp.h"
#include "fxdsp/drive/Tube.h"
#include "fxdsp/pitch/Pitch.h"

namespace m32 {

// Un FX de 1-4 amb una font (MIX) fa d'envio i no es pot fer servir d'insert
inline bool fxIsSend (const MixerState& st, int slot)
{
    return slot >= 0 && slot < 4 && (st.fxSourceOf (slot, 0) != 0 || st.fxSourceOf (slot, 1) != 0);
}

// Processa un insert (sel 1-16 = FX1L..FX8R) amb un FxProcessor. Si la tira és mono (R = nullptr),
// el senyal entra pel costat que diu sel i en surt pel mateix costat.
inline void runInsert (FxProcessor& fx, const MixerState& st, int sel, float* L, float* R, int n, float* tmpA, float* tmpB)
{
    const int slot = (sel - 1) / 2, side = (sel - 1) & 1;
    if (slot < 0 || slot >= kNumFx || fxIsSend (st, slot)) return;
    if (R != nullptr) { fx.process (st, slot, L, R, n); return; }
    for (int i = 0; i < n; ++i) { tmpA[i] = side == 0 ? L[i] : 0.0f; tmpB[i] = side == 1 ? L[i] : 0.0f; }
    fx.process (st, slot, tmpA, tmpB, n);
    for (int i = 0; i < n; ++i) L[i] = side == 0 ? tmpA[i] : tmpB[i];
}

// Insert d'un canal, fet a la mateixa pista (cada pista té el seu processador: no comparteixen estat).
// La memòria de l'efecte (uns quants MB amb les línies de retard) només es reserva quan el canal fa servir
// un insert: configure() a prepareToPlay, ensureAllocated() des del fil de missatges quan cal.
class LocalInsert : public InsertHook
{
public:
    void configure (double sampleRate, int maxBlockSize)        // l'àudio no corre
    {
        fs = sampleRate; maxBlock = std::max (16, maxBlockSize);
        ready.store (nullptr);
        impl.reset();
    }
    void ensureAllocated()                                      // fil de missatges
    {
        if (impl != nullptr) return;
        auto p = std::make_unique<Impl>();
        p->fx.prepare (fs, maxBlock);
        p->a.assign ((size_t) maxBlock, 0.0f);
        p->b.assign ((size_t) maxBlock, 0.0f);
        Impl* raw = p.get();
        impl = std::move (p);
        ready.store (raw, std::memory_order_release);
    }
    void prepare (double sampleRate, int maxBlockSize) { configure (sampleRate, maxBlockSize); ensureAllocated(); }
    void setState (const MixerState* s) { st = s; }
    void processInsert (int sel, float* L, float* R, int n) override
    {
        Impl* p = ready.load (std::memory_order_acquire);
        if (st == nullptr || p == nullptr || (size_t) n > p->a.size()) return;
        runInsert (p->fx, *st, sel, L, R, n, p->a.data(), p->b.data());
        lastSlot = (sel - 1) / 2;
    }
    // Slot que ha processat des de l'última crida (-1 = cap) i els seus pics (fil d'àudio)
    // (bandGr: la reducció de cada banda dels de-essers, si es demana)
    int takeProcessedSlot (float in[2], float out[2], float* bandGr = nullptr)
    {
        const int s = lastSlot; lastSlot = -1;
        Impl* p = ready.load (std::memory_order_acquire);
        if (s < 0 || p == nullptr) return -1;
        for (int k = 0; k < 2; ++k) { in[k] = p->fx.inputPeak (k); out[k] = p->fx.outputPeak (k); }
        if (bandGr != nullptr) for (int k = 0; k < 4; ++k) bandGr[k] = p->fx.bandGainReductionDb (k);
        return s;
    }
private:
    struct Impl { FxProcessor fx; std::vector<float> a, b; };
    const MixerState* st = nullptr;
    double fs = 48000.0;
    int maxBlock = 512;
    std::unique_ptr<Impl> impl;
    std::atomic<Impl*> ready { nullptr };
    int lastSlot = -1;
};

} // namespace m32
