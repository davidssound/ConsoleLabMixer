// MixerState.h - Estat de la taula (valors OSC "crus" 0..1 / enters), segur entre fils.
// El fil de xarxa hi escriu (apply), el fil d'àudio en llegeix (get). Tot són std::atomic.
#pragma once
#include "Osc.h"
#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace m32 {

constexpr int kNumChannels = 32;
constexpr int kNumAux      = 8;                                   // aux in 1-8 (/auxin/01..08)
constexpr int kNumFxRtn    = 8;                                   // retorns d'efectes 1L..4R (/fxrtn/01..08)
constexpr int kNumInputs   = kNumChannels + kNumAux + kNumFxRtn;  // 0-31 canals, 32-39 aux, 40-47 retorns (com /-stat/selidx)
constexpr int kNumFx       = 8;
constexpr int kNumFxPar    = 64;

enum InKind { IK_CH = 0, IK_AUX = 1, IK_FXRTN = 2 };
inline InKind inKind (int c) { return c < kNumChannels ? IK_CH : (c < kNumChannels + kNumAux ? IK_AUX : IK_FXRTN); }
inline int firstOfKind (InKind k) { return k == IK_CH ? 0 : (k == IK_AUX ? kNumChannels : kNumChannels + kNumAux); }
constexpr int kNumHeadamps = 32;
constexpr int kNumDca      = 8;
constexpr int kNumMuteGrp  = 6;
constexpr int kNumEqBands  = 4;
constexpr int kNumLinks    = 16;   // parelles 1-2 ... 31-32
constexpr int kNumBuses    = 16;
constexpr int kNumMtx      = 6;
constexpr int kNumOut      = 1 + kNumBuses + kNumMtx;   // tires de sortida: 0 = Main LR, 1-16 = busos, 17-22 = matrius
constexpr int kNumSolo     = 80;   // /-stat/solosw/01..80

// Patch de sortides de la taula: OUT 1-16, AUX 1-6, P16 1-16, AES 1-2, REC 1-2
constexpr int kNumPatchOuts = 16 + 6 + 16 + 2 + 2;
struct PatchGroup { const char* path; const char* label; int first, count; };
inline const PatchGroup* patchGroups()
{
    static const PatchGroup g[5] = { { "main", "OUT", 0, 16 }, { "aux", "AUX", 16, 6 }, { "p16", "P16", 22, 16 },
                                     { "aes", "AES", 38, 2 }, { "rec", "REC", 40, 2 } };
    return g;
}
inline const PatchGroup& patchGroupOf (int o) { const auto* g = patchGroups(); int k = 0; while (k < 4 && o >= g[k + 1].first) ++k; return g[k]; }
inline std::string patchLabel (int o)          // "OUT 15"
{
    const auto& g = patchGroupOf (o);
    return std::string (g.label) + " " + std::to_string (o - g.first + 1);
}
// Fonts de /outputs/.../src (0-76)
enum PatchSrc { PS_OFF = 0, PS_MAIN_L = 1, PS_MAIN_R = 2, PS_MC = 3, PS_BUS = 4, PS_MTX = 20, PS_CH = 26, PS_AUX = 58,
                PS_FX = 66, PS_MON_L = 74, PS_MON_R = 75, PS_TALK = 76, PS_NUM = 77 };
inline std::string patchSourceName (int s)
{
    char b[24];
    if (s <= PS_OFF || s >= PS_NUM) return "OFF";
    if (s == PS_MAIN_L) return "Main L";
    if (s == PS_MAIN_R) return "Main R";
    if (s == PS_MC)     return "M/C";
    if (s < PS_MTX) { std::snprintf (b, sizeof (b), "MixBus %02d", s - PS_BUS + 1); return b; }
    if (s < PS_CH)  { std::snprintf (b, sizeof (b), "Matrix %d", s - PS_MTX + 1); return b; }
    if (s < PS_AUX) { std::snprintf (b, sizeof (b), "Ch %02d", s - PS_CH + 1); return b; }
    if (s < PS_FX)  { std::snprintf (b, sizeof (b), "Aux %d", s - PS_AUX + 1); return b; }
    if (s < PS_MON_L) { const int k = s - PS_FX; std::snprintf (b, sizeof (b), "FX %d%c", k / 2 + 1, (k & 1) ? 'R' : 'L'); return b; }
    if (s == PS_MON_L) return "Monitor L";
    if (s == PS_MON_R) return "Monitor R";
    return "Talkback";
}

// Tires de sortida
enum OutKind { OK_MAIN = 0, OK_BUS = 1, OK_MTX = 2 };
inline OutKind outKind (int s)     { return s == 0 ? OK_MAIN : (s <= kNumBuses ? OK_BUS : OK_MTX); }
inline int outOfBus (int b)        { return 1 + b; }                // b = 0..15
inline int outOfMtx (int m)        { return 1 + kNumBuses + m; }    // m = 0..5
inline int busOfOut (int s)        { return s - 1; }
inline int mtxOfOut (int s)        { return s - 1 - kNumBuses; }

// Números de /-stat/solosw (1-based) i /-stat/selidx (0-based) de cada tira
inline int soloIndexOfChannel (int c) { return 1 + c; }
inline int soloIndexOfDca (int d)     { return 73 + d; }          // /-stat/solosw/73-80
inline int soloIndexOfOut (int s)
{
    switch (outKind (s)) { case OK_MAIN: return 71; case OK_BUS: return 49 + busOfOut (s); default: return 65 + mtxOfOut (s); }
}
inline int selIndexOfOut (int s) { return soloIndexOfOut (s) - 1; }
inline int outOfSelIndex (int sel)        // -1 si no és una sortida
{
    if (sel >= 48 && sel < 64) return outOfBus (sel - 48);
    if (sel >= 64 && sel < 70) return outOfMtx (sel - 64);
    if (sel == 70) return 0;
    return -1;
}

// Què es copia entre canals enllaçats (/config/linkcfg/...). Els envios als busos sempre s'enllacen.
enum LinkGroup { LG_NONE = -1, LG_HADLY = 0, LG_EQ = 1, LG_DYN = 2, LG_FDRMUTE = 3, LG_NUM = 4, LG_ALWAYS = 10 };
inline const char* linkGroupName (int g)
{
    static const char* n[] = { "hadly", "eq", "dyn", "fdrmute" };
    return (g >= 0 && g < LG_NUM) ? n[g] : "";
}

// Paràmetres de canal (/ch/NN/<sufix>)
enum ChParam
{
    P_SOURCE, P_TRIM, P_INVERT, P_HPON, P_HPF,
    P_GATE_ON, P_GATE_MODE, P_GATE_THR, P_GATE_RANGE, P_GATE_ATT, P_GATE_HOLD, P_GATE_REL,
    P_DYN_ON, P_DYN_MODE, P_DYN_DET, P_DYN_ENV, P_DYN_THR, P_DYN_RATIO, P_DYN_KNEE, P_DYN_MGAIN,
    P_DYN_ATT, P_DYN_HOLD, P_DYN_REL, P_DYN_POS, P_DYN_MIX,
    P_EQ_ON,
    P_EQ1_TYPE, P_EQ1_F, P_EQ1_G, P_EQ1_Q,
    P_EQ2_TYPE, P_EQ2_F, P_EQ2_G, P_EQ2_Q,
    P_EQ3_TYPE, P_EQ3_F, P_EQ3_G, P_EQ3_Q,
    P_EQ4_TYPE, P_EQ4_F, P_EQ4_G, P_EQ4_Q,
    P_MIX_ON, P_MIX_FADER, P_MIX_ST, P_MIX_PAN,
    P_GRP_DCA, P_GRP_MUTE,
    P_INS_ON, P_INS_POS, P_INS_SEL,        // insert (només canals): un efecte del rack
    P_SEND_FIRST,                          // envios als busos: /ch/NN/mix/01..16 (vegeu sendParam)
    P_NUM_CH_PARAMS = P_SEND_FIRST + 48
};

struct ParamDef { const char* suffix; bool isInt; float def; };

// Quins paràmetres té cada tipus d'entrada: els aux in no tenen low cut, gate, dinàmica ni insert;
// els retorns d'efectes tampoc tenen font ni preamp.
inline bool inHasParam (InKind k, int p)
{
    if (k == IK_CH) return true;
    if (p == P_HPON || p == P_HPF || (p >= P_GATE_ON && p <= P_DYN_MIX) || (p >= P_INS_ON && p <= P_INS_SEL)) return false;
    if (k == IK_FXRTN && (p == P_SOURCE || p == P_TRIM || p == P_INVERT)) return false;
    return true;
}
inline const char* inPrefix (InKind k) { return k == IK_CH ? "ch" : (k == IK_AUX ? "auxin" : "fxrtn"); }

// Camps d'un envio: on, level, i als senars també pan i type (punt de presa). Cada parella de busos
// fa servir 6 paràmetres: on, level, pan, type del senar i on, level del parell.
// El pan i el type d'un bus parell són els del senar (com a la taula).
enum SendField { SF_ON = 0, SF_LEVEL = 1, SF_PAN = 2, SF_TYPE = 3 };
enum SendTap { TAP_IN = 0, TAP_PREEQ = 1, TAP_POSTEQ = 2, TAP_PRE = 3, TAP_POST = 4, TAP_GRP = 5 };
inline int sendParamIndex (int firstParam, int dest, int field)
{
    if (field >= SF_PAN) dest &= ~1;
    return firstParam + (dest / 2) * 6 + ((dest % 2 == 0) ? field : 4 + field);
}
inline ChParam sendParam (int bus, int field) { return (ChParam) sendParamIndex (P_SEND_FIRST, bus, field); }

// Paràmetres de les tires de sortida: Main LR (/main/st/), busos (/bus/NN/) i matrius (/mtx/NN/)
constexpr int kNumMainEqBands = 6;
enum MainParam
{
    M_EQ_ON,
    M_EQ1_TYPE, M_EQ1_F, M_EQ1_G, M_EQ1_Q,
    M_EQ2_TYPE, M_EQ2_F, M_EQ2_G, M_EQ2_Q,
    M_EQ3_TYPE, M_EQ3_F, M_EQ3_G, M_EQ3_Q,
    M_EQ4_TYPE, M_EQ4_F, M_EQ4_G, M_EQ4_Q,
    M_EQ5_TYPE, M_EQ5_F, M_EQ5_G, M_EQ5_Q,
    M_EQ6_TYPE, M_EQ6_F, M_EQ6_G, M_EQ6_Q,
    M_DYN_ON, M_DYN_MODE, M_DYN_DET, M_DYN_ENV, M_DYN_THR, M_DYN_RATIO, M_DYN_KNEE, M_DYN_MGAIN,
    M_DYN_ATT, M_DYN_HOLD, M_DYN_REL, M_DYN_POS, M_DYN_MIX,
    M_PAN,
    M_FADER, M_ON, M_ST, M_GRP_DCA, M_GRP_MUTE,
    M_INS_ON, M_INS_POS, M_INS_SEL,
    M_SEND_FIRST,                          // envios a les matrius: mix/01..06 (Main i busos)
    M_NUM_PARAMS = M_SEND_FIRST + 18
};
inline MainParam mtxSendParam (int mtx, int field) { return (MainParam) sendParamIndex (M_SEND_FIRST, mtx, field); }

// Quins paràmetres té cada tipus de tira
inline bool outHasParam (OutKind k, int p)
{
    if (p == M_PAN)  return k != OK_MTX;
    if (p == M_ST)   return k == OK_BUS;
    if (p >= M_SEND_FIRST) return k != OK_MTX;
    return p >= 0 && p < M_NUM_PARAMS;
}

namespace detail
{
    // Sufixos dels envios ("mix/03/pan") generats un sol cop
    inline void addSends (std::vector<ParamDef>& v, std::vector<std::string>& names, int count)
    {
        static const char* fields[4] = { "on", "level", "pan", "type" };
        static const float defs[4] = { 0.0f, 0.0f, 0.5f, 4.0f };     // OFF, -oo, centre, POST
        for (int d = 0; d < count; d += 2)
            for (int k = 0; k < 6; ++k)
            {
                const int dest = d + (k < 4 ? 0 : 1), f = k < 4 ? k : k - 4;
                char b[24];
                std::snprintf (b, sizeof (b), "mix/%02d/%s", dest + 1, fields[f]);
                names.emplace_back (b);
                v.push_back ({ nullptr, f == SF_ON || f == SF_TYPE, defs[f] });
            }
    }
}

inline const ParamDef* mainParamDefs()
{
    static const ParamDef base[M_SEND_FIRST] = {
        { "eq/on", true, 0.0f },
        { "eq/1/type", true, 1.0f }, { "eq/1/f", false, 0.2f },   { "eq/1/g", false, 0.5f }, { "eq/1/q", false, 0.4648f },
        { "eq/2/type", true, 2.0f }, { "eq/2/f", false, 0.3f },   { "eq/2/g", false, 0.5f }, { "eq/2/q", false, 0.4648f },
        { "eq/3/type", true, 2.0f }, { "eq/3/f", false, 0.465f }, { "eq/3/g", false, 0.5f }, { "eq/3/q", false, 0.4648f },
        { "eq/4/type", true, 2.0f }, { "eq/4/f", false, 0.665f }, { "eq/4/g", false, 0.5f }, { "eq/4/q", false, 0.4648f },
        { "eq/5/type", true, 2.0f }, { "eq/5/f", false, 0.8f },   { "eq/5/g", false, 0.5f }, { "eq/5/q", false, 0.4648f },
        { "eq/6/type", true, 4.0f }, { "eq/6/f", false, 0.9f },   { "eq/6/g", false, 0.5f }, { "eq/6/q", false, 0.4648f },
        { "dyn/on",      true,  0.0f },
        { "dyn/mode",    true,  0.0f },
        { "dyn/det",     true,  0.0f },
        { "dyn/env",     true,  1.0f },
        { "dyn/thr",     false, 1.0f },
        { "dyn/ratio",   true,  5.0f },
        { "dyn/knee",    false, 0.2f },
        { "dyn/mgain",   false, 0.0f },
        { "dyn/attack",  false, 0.0833f },
        { "dyn/hold",    false, 0.5f },
        { "dyn/release", false, 0.5f },
        { "dyn/pos",     true,  1.0f },
        { "dyn/mix",     false, 1.0f },
        { "mix/pan",     false, 0.5f },
        { "mix/fader",   false, 0.75f },
        { "mix/on",      true,  1.0f },
        { "mix/st",      true,  0.0f },
        { "grp/dca",     true,  0.0f },
        { "grp/mute",    true,  0.0f },
        { "insert/on",   true,  0.0f },
        { "insert/pos",  true,  0.0f },
        { "insert/sel",  true,  0.0f },
    };
    static std::vector<std::string> names;
    static const std::vector<ParamDef> defs = []
    {
        std::vector<ParamDef> v (base, base + M_SEND_FIRST);
        names.reserve (32);
        detail::addSends (v, names, kNumMtx);
        for (size_t i = 0; i < names.size(); ++i) v[(size_t) M_SEND_FIRST + i].suffix = names[i].c_str();
        return v;
    }();
    return defs.data();
}

// Valors per defecte: taula "neta" que deixa passar el senyal a 0 dB.
inline const ParamDef* chParamDefs()
{
    static const ParamDef base[P_SEND_FIRST] = {
        { "config/source", true,  0.0f },      // es posa al número de canal a init()
        { "preamp/trim",   false, 0.5f },      // 0 dB
        { "preamp/invert", true,  0.0f },
        { "preamp/hpon",   true,  0.0f },
        { "preamp/hpf",    false, 0.4f },      // ~66 Hz
        { "gate/on",       true,  0.0f },
        { "gate/mode",     true,  3.0f },      // GATE
        { "gate/thr",      false, 0.5f },      // -40 dB
        { "gate/range",    false, 0.6f },
        { "gate/attack",   false, 0.0f },
        { "gate/hold",     false, 0.5f },
        { "gate/release",  false, 0.5f },
        { "dyn/on",        true,  0.0f },
        { "dyn/mode",      true,  0.0f },      // COMP
        { "dyn/det",       true,  0.0f },      // PEAK
        { "dyn/env",       true,  1.0f },      // LOG
        { "dyn/thr",       false, 1.0f },      // 0 dB
        { "dyn/ratio",     true,  5.0f },      // 3:1
        { "dyn/knee",      false, 0.2f },
        { "dyn/mgain",     false, 0.0f },
        { "dyn/attack",    false, 0.0833f },   // 10 ms
        { "dyn/hold",      false, 0.5f },
        { "dyn/release",   false, 0.5f },
        { "dyn/pos",       true,  1.0f },      // POST (després de l'EQ)
        { "dyn/mix",       false, 1.0f },      // 100 %
        { "eq/on",         true,  1.0f },
        { "eq/1/type", true, 1.0f }, { "eq/1/f", false, 0.2650f }, { "eq/1/g", false, 0.5f }, { "eq/1/q", false, 0.4648f },
        { "eq/2/type", true, 2.0f }, { "eq/2/f", false, 0.4650f }, { "eq/2/g", false, 0.5f }, { "eq/2/q", false, 0.4648f },
        { "eq/3/type", true, 2.0f }, { "eq/3/f", false, 0.6650f }, { "eq/3/g", false, 0.5f }, { "eq/3/q", false, 0.4648f },
        { "eq/4/type", true, 4.0f }, { "eq/4/f", false, 0.8650f }, { "eq/4/g", false, 0.5f }, { "eq/4/q", false, 0.4648f },
        { "mix/on",        true,  1.0f },
        { "mix/fader",     false, 0.75f },     // 0 dB
        { "mix/st",        true,  1.0f },
        { "mix/pan",       false, 0.5f },
        { "grp/dca",       true,  0.0f },      // màscara de bits DCA 1..8
        { "grp/mute",      true,  0.0f },      // màscara de bits grups 1..6
        { "insert/on",     true,  0.0f },
        { "insert/pos",    true,  0.0f },      // PRE
        { "insert/sel",    true,  0.0f },      // OFF, FX1L..FX8R (1-16), AUX1-6 (17-22)
    };
    static std::vector<std::string> names;
    static const std::vector<ParamDef> defs = []
    {
        std::vector<ParamDef> v (base, base + P_SEND_FIRST);
        names.reserve (64);
        detail::addSends (v, names, kNumBuses);
        for (size_t i = 0; i < names.size(); ++i) v[(size_t) P_SEND_FIRST + i].suffix = names[i].c_str();
        return v;
    }();
    return defs.data();
}

class MixerState
{
public:
    MixerState()
    {
        auto* defs = chParamDefs();
        for (int p = 0; p < P_NUM_CH_PARAMS; ++p)
            suffixIndex[defs[p].suffix] = p;
        auto* mdefs = mainParamDefs();
        for (int p = 0; p < M_NUM_PARAMS; ++p)
            mainSuffixIndex[mdefs[p].suffix] = p;
        reset();
    }

    void reset()
    {
        auto* defs = chParamDefs();
        for (int c = 0; c < kNumInputs; ++c)
            for (int p = 0; p < P_NUM_CH_PARAMS; ++p)
                ch[(size_t) c][(size_t) p].store (p == P_SOURCE ? (float) (c + 1) : defs[p].def);
        for (auto& l : auxlink) l.store (0.0f);
        for (auto& l : fxlink) l.store (0.0f);
        for (auto& v : fxType) v.store (0.0f);
        for (auto& sl : fxSource) for (auto& v : sl) v.store (0.0f);
        for (auto& sl : fxPar) for (auto& v : sl) v.store (0.0f);
        for (auto& h : headamp) h.store (12.0f / 72.0f);   // 0 dB
        for (int o = 0; o < kNumOut; ++o)
            for (int p = 0; p < M_NUM_PARAMS; ++p) outP[(size_t) o][(size_t) p].store (mainParamDefs()[p].def);
        for (auto& l : buslink) l.store (0.0f);
        for (auto& l : mtxlink) l.store (0.0f);
        for (auto& v : solo) v.store (0.0f);
        selIdx.store (0.0f);
        for (auto& v : patchSrc) v.store (0.0f);
        for (auto& v : patchPos) v.store (0.0f);
        for (auto& d : dcaFader) d.store (0.75f);
        for (auto& d : dcaOn) d.store (1.0f);
        for (auto& m : muteGrp) m.store (0.0f);
        for (auto& l : chlink) l.store (0.0f);
        for (auto& l : linkcfg) l.store (1.0f);
        changeCounter.fetch_add (1);
    }

    // ---- Lectura (fil d'àudio) ----------------------------------------------
    float get (int c, ChParam p) const    { return ch[c][p].load (std::memory_order_relaxed); }
    int   geti (int c, ChParam p) const   { return (int) (get (c, p) + 0.5f); }
    float headampRaw (int i) const        { return headamp[i].load (std::memory_order_relaxed); }
    float getOut (int s, MainParam p) const  { return outP[(size_t) s][(size_t) p].load (std::memory_order_relaxed); }
    int   getiOut (int s, MainParam p) const { return (int) (getOut (s, p) + 0.5f); }
    float mainFaderRaw() const            { return getOut (0, M_FADER); }
    bool  mainIsOn() const                { return getOut (0, M_ON) > 0.5f; }
    float getMain (MainParam p) const     { return getOut (0, p); }
    int   getiMain (MainParam p) const    { return getiOut (0, p); }
    static std::string outPrefix (int s)
    {
        char b[24];
        if (s == 0) return "/main/st/";
        if (outKind (s) == OK_BUS) std::snprintf (b, sizeof (b), "/bus/%02d/", busOfOut (s) + 1);
        else                       std::snprintf (b, sizeof (b), "/mtx/%02d/", mtxOfOut (s) + 1);
        return b;
    }
    static std::string outAddress (int s, int p) { return outPrefix (s) + mainParamDefs()[p].suffix; }
    static std::string mainAddress (int p) { return outAddress (0, p); }
    bool  isBusLinked (int b) const       { return b >= 0 && b < kNumBuses && buslink[(size_t) (b / 2)].load() > 0.5f; }
    bool  isMtxLinked (int m) const       { return m >= 0 && m < kNumMtx && mtxlink[(size_t) (m / 2)].load() > 0.5f; }
    // Parella d'una tira de sortida enllaçable (bus o matriu): l'altra de la parella, o -1
    static int outPartner (int s)
    {
        const auto k = outKind (s);
        if (k == OK_BUS) return outOfBus (busOfOut (s) ^ 1);
        if (k == OK_MTX) return outOfMtx (mtxOfOut (s) ^ 1);
        return -1;
    }
    // Grup d'enllaç d'un paràmetre d'una tira de sortida (com /config/linkcfg; els envios sempre)
    static int outLinkGroupOf (int p)
    {
        if (p >= M_EQ_ON && p <= M_EQ6_Q) return LG_EQ;
        if (p >= M_DYN_ON && p <= M_DYN_MIX) return LG_DYN;
        if (p == M_FADER || p == M_ON || p == M_ST || p == M_GRP_DCA || p == M_GRP_MUTE) return LG_FDRMUTE;
        if (p == M_INS_ON || p == M_INS_POS || p == M_INS_SEL) return LG_ALWAYS;
        if (p >= M_SEND_FIRST && p < M_NUM_PARAMS) return LG_ALWAYS;
        return LG_NONE;                                   // el pan (fa de balanç a la parella) no es copia
    }
    bool outParam (const std::string& addr, int& o, int& p) const { return parseOut (addr, o, p); }
    void setOutRaw (int s, MainParam p, float v) { outP[(size_t) s][(size_t) p].store (v); changeCounter.fetch_add (1); }
    static std::string outLinkAddress (int s)       // "/config/buslink/3-4"
    {
        const bool bus = outKind (s) == OK_BUS;
        const int i = (bus ? busOfOut (s) : mtxOfOut (s)) & ~1;
        char b[48];
        std::snprintf (b, sizeof (b), "/config/%slink/%d-%d", bus ? "bus" : "mtx", i + 1, i + 2);
        return b;
    }
    bool  isOutLinked (int s) const
    {
        const auto k = outKind (s);
        return k == OK_BUS ? isBusLinked (busOfOut (s)) : (k == OK_MTX ? isMtxLinked (mtxOfOut (s)) : false);
    }
    bool  soloOn (int idx1) const         { return idx1 >= 1 && idx1 <= kNumSolo && solo[(size_t) (idx1 - 1)].load (std::memory_order_relaxed) > 0.5f; }
    bool  anySolo() const                 { for (auto& v : solo) if (v.load (std::memory_order_relaxed) > 0.5f) return true; return false; }
    // Solo d'una entrada o d'una tira, també si és d'un DCA que té el solo (com la taula)
    bool inputSoloed (int c) const
    {
        if (soloOn (soloIndexOfChannel (c))) return true;
        const int mask = geti (c, P_GRP_DCA);
        for (int d = 0; d < kNumDca; ++d) if ((mask & (1 << d)) && soloOn (soloIndexOfDca (d))) return true;
        return false;
    }
    bool outDcaSoloed (int s) const
    {
        const int mask = getiOut (s, M_GRP_DCA);
        for (int d = 0; d < kNumDca; ++d) if ((mask & (1 << d)) && soloOn (soloIndexOfDca (d))) return true;
        return false;
    }
    int   selectedIndex() const           { return (int) (selIdx.load (std::memory_order_relaxed) + 0.5f); }
    static std::string soloAddress (int idx1) { char b[32]; std::snprintf (b, sizeof (b), "/-stat/solosw/%02d", idx1); return b; }
    int   patchSource (int o) const         { return (int) (patchSrc[(size_t) o].load (std::memory_order_relaxed) + 0.5f); }
    int   patchTap (int o) const            { return (int) (patchPos[(size_t) o].load (std::memory_order_relaxed) + 0.5f); }
    static std::string patchAddress (int o, bool pos)     // "/outputs/main/15/src"
    {
        const auto& g = patchGroupOf (o);
        char b[40];
        std::snprintf (b, sizeof (b), "/outputs/%s/%02d/%s", g.path, o - g.first + 1, pos ? "pos" : "src");
        return b;
    }
    float dcaFaderRaw (int d) const       { return dcaFader[d].load (std::memory_order_relaxed); }
    bool  dcaIsOn (int d) const           { return dcaOn[d].load (std::memory_order_relaxed) > 0.5f; }
    bool  muteGroupActive (int g) const   { return muteGrp[g].load (std::memory_order_relaxed) > 0.5f; }
    bool  isLinked (int c) const
    {
        if (c < 0 || c >= kNumInputs) return false;
        if (c < kNumChannels) return chlink[(size_t) (c / 2)].load() > 0.5f;
        if (c < kNumChannels + kNumAux) return auxlink[(size_t) ((c - kNumChannels) / 2)].load() > 0.5f;
        return fxlink[(size_t) ((c - kNumChannels - kNumAux) / 2)].load() > 0.5f;
    }
    // Efectes: tipus (índex local del slot: FX1-4 0..60, FX5-8 0..33), font L/R (FX1-4) i paràmetres 0..1
    int   fxTypeLocal (int fx) const        { return (int) (fxType[(size_t) fx].load (std::memory_order_relaxed) + 0.5f); }
    int   fxSourceOf (int fx, int side) const { return (int) (fxSource[(size_t) fx][(size_t) side].load (std::memory_order_relaxed) + 0.5f); }
    float fxParRaw (int fx, int i) const    { return fxPar[(size_t) fx][(size_t) i].load (std::memory_order_relaxed); }
    void  setFxParRaw (int fx, int i, float v) { fxPar[(size_t) fx][(size_t) i].store (v); changeCounter.fetch_add (1); }
    static std::string fxParAddress (int fx, int i) { char b[32]; std::snprintf (b, sizeof (b), "/fx/%d/par/%02d", fx + 1, i + 1); return b; }
    static std::string fxTypeAddress (int fx) { char b[24]; std::snprintf (b, sizeof (b), "/fx/%d/type", fx + 1); return b; }
    bool  linkGroupOn (int g) const       { return g == LG_ALWAYS || (g >= 0 && g < LG_NUM && linkcfg[(size_t) g].load() > 0.5f); }
    static std::string linkAddress (int pair)
    {
        char buf[32];
        std::snprintf (buf, sizeof (buf), "/config/chlink/%d-%d", pair * 2 + 1, pair * 2 + 2);
        return buf;
    }

    // Grup d'enllaç d'un paràmetre de canal (el pan, la font i el nom no s'enllacen)
    static int linkGroupOf (int p)
    {
        if (p == P_TRIM || p == P_HPON || p == P_HPF) return LG_HADLY;
        if (p >= P_EQ_ON && p <= P_EQ4_Q) return LG_EQ;
        if (p >= P_GATE_ON && p <= P_DYN_MIX) return LG_DYN;
        if (p == P_MIX_ON || p == P_MIX_FADER || p == P_MIX_ST || p == P_GRP_DCA || p == P_GRP_MUTE) return LG_FDRMUTE;
        if (p == P_INS_ON || p == P_INS_POS || p == P_INS_SEL) return LG_ALWAYS;   // insert: la parella fa FXnL / FXnR
        if (p >= P_SEND_FIRST && p < P_NUM_CH_PARAMS)
        {
            const int k = (p - P_SEND_FIRST) % 6;
            return k == SF_PAN ? LG_NONE : LG_ALWAYS;      // el pan de l'envio és de cada canal
        }
        return LG_NONE;
    }

    // "/ch/NN/<sufix>" -> canal i paràmetre
    bool channelParam (const std::string& addr, int& c, int& p) const { return parseChannel (addr, c, p); }
    static std::string channelAddress (int c, int p)
    {
        char buf[64];
        const auto k = inKind (c);
        std::snprintf (buf, sizeof (buf), "/%s/%02d/%s", inPrefix (k), c - firstOfKind (k) + 1, chParamDefs()[p].suffix);
        return buf;
    }
    static std::string headampAddress (int i)
    {
        char buf[32];
        std::snprintf (buf, sizeof (buf), "/headamp/%03d/gain", i);
        return buf;
    }
    void setRaw (int c, ChParam p, float v) { ch[(size_t) c][(size_t) p].store (v); changeCounter.fetch_add (1); }
    void setHeadampRaw (int i, float v)     { if (i >= 0 && i < kNumHeadamps) { headamp[(size_t) i].store (v); changeCounter.fetch_add (1); } }
    void setLinkRaw (int pair, bool on)     { if (pair >= 0 && pair < kNumLinks) { chlink[(size_t) pair].store (on ? 1.0f : 0.0f); changeCounter.fetch_add (1); } }
    uint32_t changes() const              { return changeCounter.load(); }

    // ---- Escriptura des d'OSC (fil de xarxa) ---------------------------------
    // Retorna true si l'adreça és coneguda i té un valor numèric.
    bool apply (const OscMessage& m)
    {
        if (! m.args.empty() && m.args[0].type == 's')
        {
            const int c = nameChannel (m.address);
            if (c >= 0) { setName (c, m.args[0].s); return true; }
            const int o = nameOut (m.address);
            if (o < 0) return false;
            std::lock_guard<std::mutex> lk (nameLock);
            outNames[(size_t) o] = m.args[0].s;
            return true;
        }
        if (m.args.empty() || ! m.args[0].isNumber()) return false;
        std::atomic<float>* target = find (m.address);
        if (target == nullptr) return false;
        target->store (m.args[0].asFloat(), std::memory_order_relaxed);
        changeCounter.fetch_add (1);
        return true;
    }

    // ---- Noms dels canals (/ch/NN/config/name) ----------------------------------
    void setName (int c, const std::string& n)
    {
        if (c < 0 || c >= kNumInputs) return;
        std::lock_guard<std::mutex> lk (nameLock);
        names[(size_t) c] = n;
    }
    std::string getName (int c) const
    {
        if (c < 0 || c >= kNumInputs) return {};
        std::lock_guard<std::mutex> lk (nameLock);
        return names[(size_t) c];
    }
    std::string getOutName (int s) const
    {
        if (s < 0 || s >= kNumOut) return {};
        std::lock_guard<std::mutex> lk (nameLock);
        return outNames[(size_t) s];
    }
    static int nameOut (const std::string& a)        // "/bus/NN/config/name", "/mtx/NN/config/name", "/main/st/config/name"
    {
        if (a == "/main/st/config/name") return 0;
        if (a.size() != 19 || a.compare (7, 12, "/config/name") != 0) return -1;
        const int n = std::atoi (a.substr (5, 2).c_str()) - 1;
        if (a.compare (0, 5, "/bus/") == 0 && n >= 0 && n < kNumBuses) return outOfBus (n);
        if (a.compare (0, 5, "/mtx/") == 0 && n >= 0 && n < kNumMtx) return outOfMtx (n);
        return -1;
    }
    static std::string nameAddress (int c)
    {
        char buf[40];
        const auto k = inKind (c);
        std::snprintf (buf, sizeof (buf), "/%s/%02d/config/name", inPrefix (k), c - firstOfKind (k) + 1);
        return buf;
    }
    static int nameChannel (const std::string& a)      // "/ch/NN/config/name", "/auxin/NN/...", "/fxrtn/NN/..."
    {
        const size_t s1 = a.find ('/', 1);
        if (s1 == std::string::npos || a.size() != s1 + 15 || a.compare (s1 + 3, 12, "/config/name") != 0) return -1;
        const std::string pre = a.substr (1, s1 - 1);
        if (a[s1 + 1] < '0' || a[s1 + 1] > '9' || a[s1 + 2] < '0' || a[s1 + 2] > '9') return -1;
        const int n = (a[s1 + 1] - '0') * 10 + (a[s1 + 2] - '0') - 1;
        if (pre == "ch")    return (n >= 0 && n < kNumChannels) ? n : -1;
        if (pre == "auxin") return (n >= 0 && n < kNumAux) ? kNumChannels + n : -1;
        if (pre == "fxrtn") return (n >= 0 && n < kNumFxRtn) ? kNumChannels + kNumAux + n : -1;
        return -1;
    }

    // Valor actual d'una adreça (per enviar l'estat a la taula)
    bool read (const std::string& addr, float& value)
    {
        auto* t = find (addr);
        if (t == nullptr) return false;
        value = t->load (std::memory_order_relaxed);
        return true;
    }

    // Totes les adreces que coneixem (per demanar l'estat sencer a la taula/emulador)
    std::vector<std::string> allAddresses() const
    {
        std::vector<std::string> out;
        auto* defs = chParamDefs();
        char buf[64];
        (void) defs;
        for (int c = 0; c < kNumInputs; ++c)
            for (int p = 0; p < P_NUM_CH_PARAMS; ++p)
                if (inHasParam (inKind (c), p)) out.push_back (channelAddress (c, p));
        for (int l = 0; l < kNumAux / 2; ++l)
        {
            std::snprintf (buf, sizeof (buf), "/config/auxlink/%d-%d", l * 2 + 1, l * 2 + 2);
            out.emplace_back (buf);
        }
        for (int l = 0; l < kNumFxRtn / 2; ++l)
        {
            std::snprintf (buf, sizeof (buf), "/config/fxlink/%d-%d", l * 2 + 1, l * 2 + 2);
            out.emplace_back (buf);
        }
        for (int f = 0; f < kNumFx; ++f)
        {
            out.push_back (fxTypeAddress (f));
            if (f < 4) { std::snprintf (buf, sizeof (buf), "/fx/%d/source/l", f + 1); out.emplace_back (buf);
                         std::snprintf (buf, sizeof (buf), "/fx/%d/source/r", f + 1); out.emplace_back (buf); }
        }
        for (int i = 0; i < kNumHeadamps; ++i)
        {
            std::snprintf (buf, sizeof (buf), "/headamp/%03d/gain", i);
            out.emplace_back (buf);
        }
        for (int o = 0; o < kNumOut; ++o)
            for (int p = 0; p < M_NUM_PARAMS; ++p)
                if (outHasParam (outKind (o), p)) out.push_back (outAddress (o, p));
        for (int l = 0; l < kNumBuses / 2; ++l)
        {
            std::snprintf (buf, sizeof (buf), "/config/buslink/%d-%d", l * 2 + 1, l * 2 + 2);
            out.emplace_back (buf);
        }
        for (int l = 0; l < kNumMtx / 2; ++l)
        {
            std::snprintf (buf, sizeof (buf), "/config/mtxlink/%d-%d", l * 2 + 1, l * 2 + 2);
            out.emplace_back (buf);
        }
        for (int o = 0; o < kNumPatchOuts; ++o) { out.push_back (patchAddress (o, false)); out.push_back (patchAddress (o, true)); }
        for (int d = 1; d <= kNumDca; ++d)
        {
            std::snprintf (buf, sizeof (buf), "/dca/%d/fader", d); out.emplace_back (buf);
            std::snprintf (buf, sizeof (buf), "/dca/%d/on", d);    out.emplace_back (buf);
        }
        for (int g = 1; g <= kNumMuteGrp; ++g)
        {
            std::snprintf (buf, sizeof (buf), "/config/mute/%d", g);
            out.emplace_back (buf);
        }
        for (int l = 0; l < kNumLinks; ++l) out.push_back (linkAddress (l));
        for (int g = 0; g < LG_NUM; ++g) out.push_back (std::string ("/config/linkcfg/") + linkGroupName (g));
        return out;
    }

    bool isIntAddress (const std::string& addr) const
    {
        int c, p;
        if (parseChannel (addr, c, p)) return chParamDefs()[p].isInt;
        int o;
        if (parseOut (addr, o, p)) return mainParamDefs()[p].isInt;
        return (addr.size() > 3 && addr.compare (addr.size() - 3, 3, "/on") == 0)
            || addr.rfind ("/config/mute/", 0) == 0
            || addr.rfind ("/config/chlink/", 0) == 0
            || addr.rfind ("/config/buslink/", 0) == 0
            || addr.rfind ("/config/mtxlink/", 0) == 0
            || addr.rfind ("/config/auxlink/", 0) == 0
            || addr.rfind ("/config/fxlink/", 0) == 0
            || (addr.rfind ("/fx/", 0) == 0 && addr.find ("/par/") == std::string::npos)
            || addr.rfind ("/-stat/", 0) == 0
            || addr.rfind ("/outputs/", 0) == 0
            || addr.rfind ("/config/linkcfg/", 0) == 0;
    }

    // ---- Desar / recuperar (projecte de Reaper) -----------------------------
    // Format de text: una línia per paràmetre, "adreça valor"
    std::string serialize()
    {
        std::ostringstream os;
        os.precision (7);
        os << "M32EMU 1\n";
        for (auto& a : allAddresses())
            if (auto* t = find (a)) os << a << ' ' << t->load() << '\n';
        return os.str();
    }

    bool deserialize (const std::string& text)
    {
        std::istringstream is (text);
        std::string header; int version = 0;
        is >> header >> version;
        if (header != "M32EMU") return false;
        std::string addr; float v;
        while (is >> addr >> v)
            if (auto* t = find (addr)) t->store (v);
        changeCounter.fetch_add (1);
        return true;
    }

private:
    bool parseChannel (const std::string& a, int& c, int& p) const
    {
        // "/ch/NN/<sufix>", "/auxin/NN/<sufix>", "/fxrtn/NN/<sufix>"
        size_t at;
        InKind k;
        if (a.compare (0, 4, "/ch/") == 0)         { k = IK_CH;    at = 4; }
        else if (a.compare (0, 7, "/auxin/") == 0) { k = IK_AUX;   at = 7; }
        else if (a.compare (0, 7, "/fxrtn/") == 0) { k = IK_FXRTN; at = 7; }
        else return false;
        if (a.size() < at + 4 || a[at + 2] != '/') return false;
        if (a[at] < '0' || a[at] > '9' || a[at + 1] < '0' || a[at + 1] > '9') return false;
        const int n = (a[at] - '0') * 10 + (a[at + 1] - '0') - 1;
        const int count = k == IK_CH ? kNumChannels : (k == IK_AUX ? kNumAux : kNumFxRtn);
        if (n < 0 || n >= count) return false;
        auto it = suffixIndex.find (a.substr (at + 3));
        if (it == suffixIndex.end() || ! inHasParam (k, it->second)) return false;
        c = firstOfKind (k) + n;
        p = it->second;
        return true;
    }

    // "/fx/N/type", "/fx/N/source/l|r", "/fx/N/par/NN"
    std::atomic<float>* findFx (const std::string& a)
    {
        if (a.size() < 9 || a.compare (0, 4, "/fx/") != 0 || a[4] < '1' || a[4] > '8' || a[5] != '/') return nullptr;
        const int f = a[4] - '1';
        const std::string rest = a.substr (6);
        if (rest == "type") return &fxType[(size_t) f];
        if (rest == "source/l" && f < 4) return &fxSource[(size_t) f][0];
        if (rest == "source/r" && f < 4) return &fxSource[(size_t) f][1];
        if (rest.size() == 6 && rest.compare (0, 4, "par/") == 0)
        {
            const int i = std::atoi (rest.c_str() + 4) - 1;
            if (i >= 0 && i < kNumFxPar) return &fxPar[(size_t) f][(size_t) i];
        }
        return nullptr;
    }

    // "/main/st/<sufix>", "/bus/NN/<sufix>", "/mtx/NN/<sufix>" -> tira i paràmetre
    bool parseOut (const std::string& a, int& o, int& p) const
    {
        size_t at;
        if (a.compare (0, 9, "/main/st/") == 0) { o = 0; at = 9; }
        else if (a.size() > 8 && (a.compare (0, 5, "/bus/") == 0 || a.compare (0, 5, "/mtx/") == 0) && a[7] == '/'
                 && a[5] >= '0' && a[5] <= '9' && a[6] >= '0' && a[6] <= '9')
        {
            const int n = (a[5] - '0') * 10 + (a[6] - '0') - 1;
            if (a[1] == 'b') { if (n < 0 || n >= kNumBuses) return false; o = outOfBus (n); }
            else             { if (n < 0 || n >= kNumMtx) return false;   o = outOfMtx (n); }
            at = 8;
        }
        else return false;
        auto it = mainSuffixIndex.find (a.substr (at));
        if (it == mainSuffixIndex.end() || ! outHasParam (outKind (o), it->second)) return false;
        p = it->second;
        return true;
    }

    std::atomic<float>* findPair (const std::string& rest, std::atomic<float>* arr, int numPairs)
    {
        const auto dash = rest.find ('-');
        if (dash == std::string::npos) return nullptr;
        const int n1 = std::atoi (rest.substr (0, dash).c_str());
        const int n2 = std::atoi (rest.substr (dash + 1).c_str());
        if (n1 < 1 || (n1 % 2) != 1 || n2 != n1 + 1 || (n1 - 1) / 2 >= numPairs) return nullptr;
        return &arr[(n1 - 1) / 2];
    }

    std::atomic<float>* find (const std::string& a)
    {
        int c, p;
        if (parseChannel (a, c, p)) return &ch[c][p];
        if (parseOut (a, c, p)) return &outP[(size_t) c][(size_t) p];
        if (a.compare (0, 4, "/fx/") == 0) return findFx (a);
        if (a.compare (0, 16, "/config/auxlink/") == 0) return findPair (a.substr (16), auxlink.data(), kNumAux / 2);
        if (a.compare (0, 15, "/config/fxlink/") == 0) return findPair (a.substr (15), fxlink.data(), kNumFxRtn / 2);
        if (a.compare (0, 16, "/config/buslink/") == 0) return findPair (a.substr (16), buslink.data(), kNumBuses / 2);
        if (a.compare (0, 16, "/config/mtxlink/") == 0) return findPair (a.substr (16), mtxlink.data(), kNumMtx / 2);
        if (a == "/-stat/selidx") return &selIdx;
        if (a.compare (0, 9, "/outputs/") == 0)
        {
            const size_t s1 = a.find ('/', 9), s2 = s1 == std::string::npos ? s1 : a.find ('/', s1 + 1);
            if (s2 == std::string::npos) return nullptr;
            const std::string grp = a.substr (9, s1 - 9), field = a.substr (s2 + 1);
            const int n = std::atoi (a.substr (s1 + 1, s2 - s1 - 1).c_str()) - 1;
            const auto* g = patchGroups();
            for (int k = 0; k < 5; ++k)
                if (grp == g[k].path && n >= 0 && n < g[k].count)
                {
                    if (field == "src") return &patchSrc[(size_t) (g[k].first + n)];
                    if (field == "pos") return &patchPos[(size_t) (g[k].first + n)];
                }
            return nullptr;
        }
        if (a.compare (0, 14, "/-stat/solosw/") == 0 && a.size() == 16)
        {
            const int i = std::atoi (a.c_str() + 14);
            return (i >= 1 && i <= kNumSolo) ? &solo[(size_t) (i - 1)] : nullptr;
        }

        if (a.compare (0, 9, "/headamp/") == 0 && a.size() == 17 && a.compare (12, 5, "/gain") == 0)
        {
            int i = std::atoi (a.substr (9, 3).c_str());
            return (i >= 0 && i < kNumHeadamps) ? &headamp[i] : nullptr;
        }

        if (a.compare (0, 5, "/dca/") == 0 && a.size() >= 9)
        {
            int d = a[5] - '1';
            if (d < 0 || d >= kNumDca || a[6] != '/') return nullptr;
            if (a.compare (7, std::string::npos, "fader") == 0) return &dcaFader[d];
            if (a.compare (7, std::string::npos, "on") == 0)    return &dcaOn[d];
            return nullptr;
        }
        if (a.compare (0, 13, "/config/mute/") == 0 && a.size() == 14)
        {
            int g = a[13] - '1';
            return (g >= 0 && g < kNumMuteGrp) ? &muteGrp[g] : nullptr;
        }
        if (a.compare (0, 15, "/config/chlink/") == 0)
        {
            const std::string rest = a.substr (15);                 // "N-M"
            const auto dash = rest.find ('-');
            if (dash == std::string::npos) return nullptr;
            const int n1 = std::atoi (rest.substr (0, dash).c_str());
            const int n2 = std::atoi (rest.substr (dash + 1).c_str());
            if (n1 < 1 || n1 > 31 || (n1 % 2) != 1 || n2 != n1 + 1) return nullptr;
            return &chlink[(size_t) ((n1 - 1) / 2)];
        }
        if (a.compare (0, 16, "/config/linkcfg/") == 0)
        {
            const std::string g = a.substr (16);
            for (int k = 0; k < LG_NUM; ++k)
                if (g == linkGroupName (k)) return &linkcfg[(size_t) k];
            return nullptr;
        }
        return nullptr;
    }

    std::array<std::array<std::atomic<float>, P_NUM_CH_PARAMS>, kNumInputs> ch;
    std::array<std::atomic<float>, kNumAux / 2> auxlink;
    std::array<std::atomic<float>, kNumFxRtn / 2> fxlink;
    std::array<std::atomic<float>, kNumFx> fxType;
    std::array<std::array<std::atomic<float>, 2>, 4> fxSource;
    std::array<std::array<std::atomic<float>, kNumFxPar>, kNumFx> fxPar;
    std::array<std::atomic<float>, kNumHeadamps> headamp;
    std::array<std::array<std::atomic<float>, M_NUM_PARAMS>, kNumOut> outP;
    std::array<std::atomic<float>, kNumBuses / 2> buslink;
    std::array<std::atomic<float>, kNumMtx / 2> mtxlink;
    std::array<std::atomic<float>, kNumSolo> solo;
    std::atomic<float> selIdx { 0.0f };
    std::array<std::atomic<float>, kNumPatchOuts> patchSrc, patchPos;
    std::array<std::string, kNumOut> outNames;
    std::unordered_map<std::string, int> mainSuffixIndex;
    std::array<std::atomic<float>, kNumDca> dcaFader, dcaOn;
    std::array<std::atomic<float>, kNumMuteGrp> muteGrp;
    std::array<std::atomic<float>, kNumLinks> chlink;
    std::array<std::atomic<float>, LG_NUM> linkcfg;
    std::atomic<uint32_t> changeCounter { 0 };
    mutable std::mutex nameLock;
    std::array<std::string, kNumInputs> names;
    std::unordered_map<std::string, int> suffixIndex;   // només s'escriu al constructor
};

} // namespace m32
