// ChannelUnit.h - Un canal de la M32 complet: entrada mono -> processat -> estèreo (fader, pan, DCA, mutes).
// És el que fa servir cada instància del plugin en mode Canal, i també MixEngine.
// També hi ha OutStripUnit: una tira de sortida (Main LR, bus o matriu) amb EQ de 6 bandes i dinàmica.
#pragma once
#include "AudioExchange.h"
#include "ChannelStrip.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace m32 {

// Insert: algú (el plugin) processa un efecte del rack sobre un senyal. sel = /insert/sel (1-16 = FX1L..FX8R).
// R = nullptr si la tira és mono (llavors només es fa servir el costat que diu sel).
struct InsertHook
{
    virtual ~InsertHook() = default;
    virtual void processInsert (int sel, float* L, float* R, int n) = 0;
};

// Mute que afecta tot el canal, envios inclosos: mute, DCA en mute o grup de mute actiu
inline bool channelMuted (const MixerState& st, int c)
{
    if (st.geti (c, P_MIX_ON) == 0) return true;
    const int dcaMask = st.geti (c, P_GRP_DCA);
    for (int d = 0; d < kNumDca; ++d)
        if ((dcaMask & (1 << d)) && ! st.dcaIsOn (d)) return true;
    const int muteMask = st.geti (c, P_GRP_MUTE);
    for (int g = 0; g < kNumMuteGrp; ++g)
        if ((muteMask & (1 << g)) && st.muteGroupActive (g)) return true;
    return false;
}

// Guany del fader + DCA (sense mutes)
inline float channelFaderGain (const MixerState& st, int c)
{
    float db = map::faderToDb (st.get (c, P_MIX_FADER));
    const int dcaMask = st.geti (c, P_GRP_DCA);
    for (int d = 0; d < kNumDca; ++d)
        if (dcaMask & (1 << d)) db += map::faderToDb (st.dcaFaderRaw (d));
    return map::dbToGain (db);
}

// Guany final cap a LR i si està silenciat (mute, DCA, grup de mute, no assignat a LR)
inline float channelOutputGain (const MixerState& st, int c, bool& muted)
{
    muted = channelMuted (st, c) || st.geti (c, P_MIX_ST) == 0;
    return muted ? 0.0f : channelFaderGain (st, c);
}

class ChannelUnit
{
public:
    void prepare (double sampleRate, int maxBlockSize)
    {
        fs = sampleRate;
        const size_t n = (size_t) std::max (1, maxBlockSize);
        scratch.assign (n, 0.0f);
        for (auto& t : taps) t.assign (n, 0.0f);
        strip.prepare (fs);
        prevPre = prevL = prevR = prevMute = prevPost = 0.0f;
    }

    // Si hi ha intercanvi, cada bloc hi escriu els punts de presa del canal (per als busos del Master)
    void setExchange (AudioExchange* x) { exchange = x; }
    // Guarda els punts de presa encara que no hi hagi intercanvi (retorns d'efectes, al Master)
    void setKeepTaps (bool b) { keepTaps = b; }
    void setInsertHook (InsertHook* h) { insertHook = h; }
    const float* tap (int t) const { return taps[t].data(); }

    // headampIdx: quin headamp (0..31) s'aplica com a guany d'entrada; -1 = cap (0 dB)
    // accumulate = true: suma a L/R (mescla); false: escriu L/R
    void process (const MixerState& st, int c, int headampIdx, const float* x,
                  float* L, float* R, int n, bool accumulate)
    {
        int offset = 0;
        while (offset < n)
        {
            const int len = std::min ((int) scratch.size(), n - offset);
            processChunk (st, c, headampIdx, x ? x + offset : nullptr, L + offset, R + offset, len, accumulate);
            offset += len;
        }
    }

    // Últim bloc processat (després de gate/EQ/dyn, abans del fader): per a l'RTA del plugin
    const float* lastBuffer() const { return scratch.data(); }
    int lastSize() const { return lastN; }
    // El mateix bloc abans de l'EQ (per a l'RTA PRE EQ); només si hi ha intercanvi
    const float* preEqBuffer() const { return taps[TAP_PREEQ].data(); }

    float inputPeak() const  { return inPeak; }    // senyal que entra (abans de guanys)
    float postGainPeak() const { return gainPeak; } // després del gain/trim (el mesurador del canal a la M32)
    float gateGain() const   { return map::dbToGain (strip.gateReductionDb()); }   // 1.0 = sense reducció
    float dynGain() const    { return map::dbToGain (strip.gainReductionDb()); }
    float outputPeak() const { return outPeak; }   // post-fader
    float gainReductionDb() const { return strip.gainReductionDb(); }

private:
    void processChunk (const MixerState& st, int c, int headampIdx, const float* x,
                       float* L, float* R, int n, bool accumulate)
    {
        float* buf = beginChunk (st, c, headampIdx, x, n);
        if (insertHook != nullptr && pendingSel >= 1 && pendingSel <= 16) insertHook->processInsert (pendingSel, buf, nullptr, n);
        endChunk (st, c, L, R, n, accumulate);
    }

public:
    // Una parella enllaçada amb el mateix efecte a l'insert (FXnL al senar, FXnR al parell): l'efecte es fa
    // en estèreo, amb el senar per la L i el parell per la R. (Si no, cada canal fa el seu insert.)
    static bool insertPairable (const MixerState& st, int c)
    {
        if ((c & 1) != 0 || c + 1 >= kNumChannels || ! st.isLinked (c)) return false;
        if (! st.geti (c, P_INS_ON) || ! st.geti (c + 1, P_INS_ON)) return false;
        const int a = st.geti (c, P_INS_SEL), b = st.geti (c + 1, P_INS_SEL);
        return a >= 1 && a <= 16 && b >= 1 && b <= 16 && (a - 1) / 2 == (b - 1) / 2
            && st.geti (c, P_INS_POS) == st.geti (c + 1, P_INS_POS);
    }

    // c i c+1 (enllaçats, insertPairable) amb un sol insert estèreo. Tots dos sumen a L/R com process().
    static void processPair (ChannelUnit& a, ChannelUnit& b, const MixerState& st, int c, int headA, int headB,
                             const float* xa, const float* xb, float* L, float* R, int n, bool accumulate, InsertHook* hook)
    {
        const int cap = (int) std::min (a.scratch.size(), b.scratch.size());
        for (int off = 0; off < n; off += cap)
        {
            const int len = std::min (cap, n - off);
            float* ba = a.beginChunk (st, c, headA, xa ? xa + off : nullptr, len);
            float* bb = b.beginChunk (st, c + 1, headB, xb ? xb + off : nullptr, len);
            if (hook != nullptr) hook->processInsert (((st.geti (c, P_INS_SEL) - 1) & ~1) + 1, ba, bb, len);
            a.endChunk (st, c, L + off, R + off, len, accumulate);
            b.endChunk (st, c + 1, L + off, R + off, len, true);
        }
    }

private:
    // Fins al punt de l'insert: guany d'entrada i (si l'insert és POST o no n'hi ha) gate/EQ/dinàmica
    float* beginChunk (const MixerState& st, int c, int headampIdx, const float* x, int n)
    {
        const float invN = 1.0f / (float) n;
        float pre = map::dbToGain ((headampIdx >= 0 && headampIdx < kNumHeadamps ? map::headampGainDb (st.headampRaw (headampIdx)) : 0.0f)
                                   + map::trimDb (st.get (c, P_TRIM)));
        if (st.geti (c, P_INVERT)) pre = -pre;
        strip.update (st, c);

        float* buf = scratch.data();
        float g0 = prevPre, ip = 0.0f, gp = 0.0f;
        const float dPre = (pre - g0) * invN;
        for (int i = 0; i < n; ++i)
        {
            const float s = x ? x[i] : 0.0f;
            ip = std::max (ip, std::abs (s));
            g0 += dPre;
            buf[i] = s * g0;
            gp = std::max (gp, std::abs (buf[i]));
        }
        prevPre = pre;
        gainPeak = gp;
        inPeak = ip;

        // Insert (només canals): PRE = abans del processat, POST = després (abans del fader)
        pendingSel = (c < kNumChannels && st.geti (c, P_INS_ON)) ? st.geti (c, P_INS_SEL) : 0;
        pendingPost = st.geti (c, P_INS_POS) == 1;
        wantTapsNow = exchange != nullptr || keepTaps;
        stripDone = false;
        if (pendingSel < 1 || pendingSel > 16 || pendingPost) runStrip (n);
        return buf;
    }

    void runStrip (int n)
    {
        strip.process (scratch.data(), n, wantTapsNow ? taps[TAP_IN].data() : nullptr,
                       wantTapsNow ? taps[TAP_PREEQ].data() : nullptr, wantTapsNow ? taps[TAP_POSTEQ].data() : nullptr);
        stripDone = true;
    }

    // Des del punt de l'insert fins al final: (gate/EQ/dinàmica si l'insert era PRE), punts de presa, fader i pan
    void endChunk (const MixerState& st, int c, float* L, float* R, int n, bool accumulate)
    {
        if (! stripDone) runStrip (n);
        float* buf = scratch.data();
        const float invN = 1.0f / (float) n;
        const bool muted = channelMuted (st, c);
        const float fg = channelFaderGain (st, c);
        const float g = (muted || st.geti (c, P_MIX_ST) == 0) ? 0.0f : fg;
        const float p = map::pan (st.get (c, P_MIX_PAN));           // potència constant (-3 dB al centre)
        const float th = (p + 1.0f) * 0.25f * 3.14159265f;
        const float tL = g * std::cos (th), tR = g * std::sin (th);
        const float tMute = muted ? 0.0f : 1.0f, tPost = muted ? 0.0f : fg;
        lastN = n;

        if (wantTapsNow)
        {
            // Els envios també els talla el mute; el POST porta el fader i els DCA (no l'assignació a LR)
            float m = prevMute, pg = prevPost;
            const float dm = (tMute - m) * invN, dp = (tPost - pg) * invN;
            for (int i = 0; i < n; ++i)
            {
                m += dm; pg += dp;
                taps[TAP_IN][(size_t) i] *= m;
                taps[TAP_PREEQ][(size_t) i] *= m;
                taps[TAP_POSTEQ][(size_t) i] *= m;
                taps[TAP_PRE][(size_t) i] = buf[i] * m;
                taps[TAP_POST][(size_t) i] = buf[i] * pg;
            }
            const float* ptrs[kNumTaps] = { taps[0].data(), taps[1].data(), taps[2].data(), taps[3].data(), taps[4].data() };
            if (exchange != nullptr) exchange->write (c, ptrs, n);
        }
        prevMute = tMute; prevPost = tPost;

        float l = prevL, r = prevR, op = 0.0f;
        const float dl = (tL - l) * invN, dr = (tR - r) * invN;
        for (int i = 0; i < n; ++i)
        {
            l += dl; r += dr;
            const float ol = buf[i] * l, orr = buf[i] * r;
            if (accumulate) { L[i] += ol; R[i] += orr; }
            else            { L[i] = ol;  R[i] = orr; }
            op = std::max (op, std::max (std::abs (ol), std::abs (orr)));
        }
        prevL = tL; prevR = tR;
        outPeak = op;
    }

    int pendingSel = 0;
    bool pendingPost = false, wantTapsNow = false, stripDone = false;

    double fs = 48000.0;
    std::vector<float> scratch = std::vector<float> (512, 0.0f);
    std::vector<float> taps[kNumTaps];
    AudioExchange* exchange = nullptr;
    InsertHook* insertHook = nullptr;
    bool keepTaps = false;
    ChannelStrip strip;
    float prevPre = 0, prevL = 0, prevR = 0, prevMute = 0, prevPost = 0;
    float inPeak = 0, outPeak = 0, gainPeak = 0;
    int lastN = 0;
};

// ---------------------------------------------------------------------------------------------------
// Guany i mute d'una tira de sortida (fader + DCA, mute + DCA + grups de mute)
inline float outStripGain (const MixerState& st, int s, bool& muted)
{
    float db = map::faderToDb (st.getOut (s, M_FADER));
    muted = st.getiOut (s, M_ON) == 0;
    const int dcaMask = st.getiOut (s, M_GRP_DCA);
    for (int d = 0; d < kNumDca; ++d)
        if (dcaMask & (1 << d))
        {
            db += map::faderToDb (st.dcaFaderRaw (d));
            if (! st.dcaIsOn (d)) muted = true;
        }
    const int muteMask = st.getiOut (s, M_GRP_MUTE);
    for (int g = 0; g < kNumMuteGrp; ++g)
        if ((muteMask & (1 << g)) && st.muteGroupActive (g)) muted = true;
    return muted ? 0.0f : map::dbToGain (db);
}

// Tira de sortida: EQ de 6 bandes, dinàmica (detector comú si és estèreo), fader, mute.
// Mono (R = nullptr) per a un bus o matriu sol; estèreo per al Main LR o una parella enllaçada.
// Deixa els punts de presa (IN, <-EQ, EQ->, PRE, POST) per als envios a les matrius i el solo.
class OutStripUnit
{
public:
    void prepare (double sampleRate, int maxBlockSize)
    {
        fs = sampleRate;
        for (auto& side : eq) for (auto& b : side) b.reset();
        dyn.reset();
        const size_t n = (size_t) std::max (1, maxBlockSize);
        mono.assign (n, 0.0f);
        preMono.assign (n, 0.0f);
        for (auto& side : taps) for (auto& t : side) t.assign (n, 0.0f);
        prevL = prevR = 0.0f;
        lastN = 0;
    }

    // balance = true: M_PAN fa de balanç (Main LR). hook: inserts (/insert, PRE o POST)
    void process (const MixerState& st, int s, float* L, float* R, int n, bool balance, InsertHook* hook = nullptr)
    {
        n = std::min (n, (int) mono.size());
        update (st, s);
        bool muted;
        const float target = outStripGain (st, s, muted);
        float tL = target, tR = target;
        if (balance && R != nullptr)
        {
            const float p = map::pan (st.getOut (s, M_PAN));
            if (p > 0.0f) tL *= 1.0f - p;
            if (p < 0.0f) tR *= 1.0f + p;
        }
        if (R == nullptr) tR = 0.0f;
        const float invN = 1.0f / (float) std::max (1, n);
        const float dl = (tL - prevL) * invN, dr = (tR - prevR) * invN;
        float gl = prevL, gr = prevR, pl = 0, pr = 0, pin = 0;
        lastN = n;
        stereo = R != nullptr;

        const int insSel = (hook != nullptr && st.getiOut (s, M_INS_ON)) ? st.getiOut (s, M_INS_SEL) : 0;
        const bool insOk = insSel >= 1 && insSel <= 16;
        const bool insPost = st.getiOut (s, M_INS_POS) == 1;
        if (insOk && ! insPost) hook->processInsert (insSel, L, R, n);

        // 1) Processat fins abans del fader (el resultat torna a L/R)
        for (int i = 0; i < n; ++i)
        {
            float l = L[i], r = R ? R[i] : 0.0f;
            pin = std::max (pin, std::max (std::abs (l), std::abs (r)));
            setTap (TAP_IN, i, l, r);
            if (! dynPost) applyDyn (l, r);
            setTap (TAP_PREEQ, i, l, r);
            preMono[(size_t) i] = R ? 0.5f * (l + r) : l;
            if (eqOn)
                for (int b = 0; b < kNumMainEqBands; ++b)
                {
                    l = eq[0][b].process (l);
                    if (R) r = eq[1][b].process (r);
                }
            setTap (TAP_POSTEQ, i, l, r);
            if (dynPost) applyDyn (l, r);
            L[i] = l;
            if (R) R[i] = r;
        }
        if (insOk && insPost) hook->processInsert (insSel, L, R, n);

        // 2) Fader
        for (int i = 0; i < n; ++i)
        {
            float l = L[i], r = R ? R[i] : 0.0f;
            setTap (TAP_PRE, i, l, r);
            mono[(size_t) i] = R ? 0.5f * (l + r) : l;
            gl += dl; gr += dr;
            l *= gl; r *= gr;
            setTap (TAP_POST, i, l, r);
            L[i] = l;
            if (R) R[i] = r;
            pl = std::max (pl, std::abs (l));
            pr = std::max (pr, std::abs (r));
        }
        prevL = tL; prevR = tR;
        peakL = pl; peakR = R ? pr : pl; inPeak = pin;
    }

    // Punts de presa del darrer bloc. side 1 d'una tira mono = side 0.
    const float* tap (int side, int t) const { return taps[stereo ? side : 0][t].data(); }
    bool isStereo() const { return stereo; }
    float peak (int side) const { return side == 0 ? peakL : peakR; }
    float inputPeak() const { return inPeak; }
    float gainReductionDb() const { return dyn.on ? dyn.gainReductionDb() : 0.0f; }
    const float* lastBuffer() const { return mono.data(); }   // després de l'EQ i la dinàmica, abans del fader (L+R)
    const float* preEqBuffer() const { return preMono.data(); }   // abans de l'EQ (L+R)
    int lastSize() const { return lastN; }

private:
    inline void setTap (int t, int i, float l, float r)
    {
        taps[0][t][(size_t) i] = l;
        taps[1][t][(size_t) i] = r;
    }

    inline void applyDyn (float& l, float& r)
    {
        if (! dyn.on) return;
        const float g = dyn.gainFor (std::max (std::abs (l), std::abs (r)));
        const float m = dyn.mix;
        l = l + (l * g - l) * m;
        r = r + (r * g - r) * m;
    }

    void update (const MixerState& st, int s)
    {
        eqOn = st.getiOut (s, M_EQ_ON) != 0;
        for (int b = 0; b < kNumMainEqBands; ++b)
        {
            const int base = M_EQ1_TYPE + b * 4;
            const int type = st.getiOut (s, (MainParam) base);
            const double f = map::eqFreqHz (st.getOut (s, (MainParam) (base + 1)));
            const double g = map::eqGainDb (st.getOut (s, (MainParam) (base + 2)));
            const double q = map::eqQ (st.getOut (s, (MainParam) (base + 3)));
            eq[0][b].set (type, b < 3, fs, f, g, q);
            eq[1][b].set (type, b < 3, fs, f, g, q);
        }
        dyn.on     = st.getiOut (s, M_DYN_ON) != 0;
        dyn.mode   = st.getiOut (s, M_DYN_MODE);
        dyn.rms    = st.getiOut (s, M_DYN_DET) == 1;
        dyn.logEnv = st.getiOut (s, M_DYN_ENV) == 1;
        dyn.thr    = map::dynThrDb (st.getOut (s, M_DYN_THR));
        dyn.ratio  = map::dynRatio (st.getiOut (s, M_DYN_RATIO));
        dyn.kneeDb = map::dynKnee (st.getOut (s, M_DYN_KNEE)) * 6.0f;
        dyn.makeup = map::dbToGain (map::dynMakeupDb (st.getOut (s, M_DYN_MGAIN)));
        dyn.mix    = map::dynMixPct (st.getOut (s, M_DYN_MIX)) / 100.0f;
        dyn.att    = timeCoeff (map::dynAttackMs (st.getOut (s, M_DYN_ATT)), fs);
        dyn.rel    = timeCoeff (map::releaseMs (st.getOut (s, M_DYN_REL)), fs);
        dyn.detRel = timeCoeff (10.0f, fs);
        dyn.rmsCoeff = timeCoeff (10.0f, fs);
        dyn.holdSamples = (int) (map::holdMs (st.getOut (s, M_DYN_HOLD)) * 0.001 * fs);
        dynPost = st.getiOut (s, M_DYN_POS) == 1;
    }

    double fs = 48000.0;
    EqBand eq[2][kNumMainEqBands];
    DynProc dyn;
    bool eqOn = false, dynPost = true, stereo = false;
    std::vector<float> mono = std::vector<float> (512, 0.0f), preMono = std::vector<float> (512, 0.0f);
    std::vector<float> taps[2][kNumTaps];
    int lastN = 0;
    float prevL = 0.0f, prevR = 0.0f, peakL = 0.0f, peakR = 0.0f, inPeak = 0.0f;
};

// Main LR sol (el fan servir MixEngine i les proves)
class MainUnit
{
public:
    void prepare (double sampleRate = 48000.0, int maxBlockSize = 512)
    {
        cap = std::max (1, maxBlockSize);
        unit.prepare (sampleRate, cap);
    }
    void process (const MixerState& st, float* L, float* R, int n)
    {
        for (int off = 0; off < n; off += cap)
            unit.process (st, 0, L + off, R + off, std::min (cap, n - off), true);
    }
    float peak (int side) const { return unit.peak (side); }
    float inputPeak() const { return unit.inputPeak(); }
    float gainReductionDb() const { return unit.gainReductionDb(); }
    const float* lastBuffer() const { return unit.lastBuffer(); }
    int lastSize() const { return unit.lastSize(); }

private:
    OutStripUnit unit;
    int cap = 512;
};

} // namespace m32
