// FxDefs.h - Els 61 tipus d'efecte del rack de la X32/M32 amb els seus paràmetres (nom, rang, escala).
// Rangs segons "Unofficial X32/M32 OSC Remote Protocol" (P.-G. Maillot), capítol d'efectes.
// Els valors per defecte són els nostres (raonables), no els de fàbrica.
//
// A l'OSC cada paràmetre és un float 0..1 (/fx/N/par/NN):
//   linf: v = lo + raw (hi - lo)      logf: v = lo (hi/lo)^raw      enum: índex = raw (n - 1)
#pragma once
#include <cmath>
#include <string>
#include <vector>

namespace m32 {

struct FxParam
{
    std::string name;
    char kind = 'l';                    // 'l' lineal, 'g' logarítmic, 'e' llista
    float lo = 0, hi = 1, def = 0;      // def en unitats reals (o índex a la llista)
    std::vector<std::string> names;     // 'e'
    int decimals = 0;

    float toReal (float raw) const
    {
        raw = raw < 0.0f ? 0.0f : (raw > 1.0f ? 1.0f : raw);
        if (kind == 'g') return lo * std::pow (hi / lo, raw);
        if (kind == 'e') return std::round (raw * (float) (names.size() - 1));
        return lo + raw * (hi - lo);
    }
    float toRaw (float v) const
    {
        float r;
        if (kind == 'g') r = std::log (std::max (v, 1e-9f) / lo) / std::log (hi / lo);
        else if (kind == 'e') r = names.size() > 1 ? v / (float) (names.size() - 1) : 0.0f;
        else r = (v - lo) / (hi - lo);
        return r < 0.0f ? 0.0f : (r > 1.0f ? 1.0f : r);
    }
    float defRaw() const { return toRaw (def); }
};

struct FxTypeDef
{
    std::string code, name;
    std::vector<FxParam> params;
};

// Tipus globals (els de FX1-4, 0..60)
enum FxType
{
    FX_HALL, FX_AMBI, FX_RPLT, FX_ROOM, FX_CHAM, FX_PLAT, FX_VREV, FX_VRM, FX_GATE, FX_RVRS,
    FX_DLY, FX_3TAP, FX_4TAP, FX_CRS, FX_FLNG, FX_PHAS, FX_DIMC, FX_FILT, FX_ROTA, FX_PAN, FX_SUB,
    FX_DRV_CHAM, FX_CR_R, FX_FL_R, FX_D_CR, FX_D_FL, FX_MODD,
    FX_GEQ2, FX_GEQ, FX_TEQ2, FX_TEQ, FX_DES2, FX_DES, FX_P1A, FX_P1A2, FX_PQ5, FX_PQ5S, FX_WAVD, FX_LIM,
    FX_CMB, FX_CMB2, FX_FAC, FX_FAC1M, FX_FAC2, FX_LEC, FX_LEC2, FX_ULC, FX_ULC2, FX_ENH2, FX_ENH,
    FX_EXC2, FX_EXC, FX_IMG, FX_EDI, FX_SON, FX_AMP2, FX_AMP, FX_DRV2, FX_DRV, FX_PIT2, FX_PIT,
    FX_NUM_TYPES
};

namespace fxdetail
{
    inline FxParam L (const std::string& n, float lo, float hi, float def)
    {
        FxParam p; p.name = n; p.kind = 'l'; p.lo = lo; p.hi = hi; p.def = def;
        p.decimals = (hi - lo) >= 20.0f ? 0 : ((hi - lo) >= 2.0f ? 1 : 2);
        return p;
    }
    inline FxParam G (const std::string& n, float lo, float hi, float def)
    {
        FxParam p; p.name = n; p.kind = 'g'; p.lo = lo; p.hi = hi; p.def = def;
        p.decimals = hi >= 100.0f ? 1 : 2;
        return p;
    }
    inline FxParam E (const std::string& n, std::vector<std::string> names, int def)
    {
        FxParam p; p.name = n; p.kind = 'e'; p.lo = 0; p.hi = (float) (names.size() - 1); p.def = (float) def;
        p.names = std::move (names);
        return p;
    }
    inline std::vector<std::string> onOff()  { return { "OFF", "ON" }; }
    inline std::vector<std::string> factors() { return { "1/4", "3/8", "1/2", "2/3", "1", "4/3", "3/2", "2", "3" }; }
    inline std::vector<std::string> patterns() { return { "1/4", "1/3", "3/8", "1/2", "2/3", "3/4", "1", "1/4X", "1/3X", "3/8X", "1/2X", "2/3X", "3/4X", "1X" }; }
    inline std::vector<FxParam> suffixed (std::vector<FxParam> v, const std::string& s)
    {
        for (auto& p : v) p.name += " " + s;
        return v;
    }
    inline std::vector<FxParam> concat (std::vector<FxParam> a, const std::vector<FxParam>& b)
    {
        a.insert (a.end(), b.begin(), b.end());
        return a;
    }
}

inline const std::vector<FxTypeDef>& fxTypes()
{
    using namespace fxdetail;
    static const std::vector<FxTypeDef> types = []
    {
        std::vector<FxTypeDef> t (FX_NUM_TYPES);
        auto set = [&t] (int i, const char* code, const char* name, std::vector<FxParam> ps)
        {
            t[(size_t) i].code = code; t[(size_t) i].name = name; t[(size_t) i].params = std::move (ps);
        };
        // ---- Reverbs
        set (FX_HALL, "HALL", "Hall Reverb", { L ("Pre Delay", 0, 200, 20), G ("Decay", 0.2f, 5, 1.6f), L ("Size", 2, 100, 60),
             G ("Damping", 1000, 20000, 5740), L ("Diffuse", 1, 30, 25), L ("Level", -12, 12, 0), G ("Lo Cut", 10, 500, 83),
             G ("Hi Cut", 200, 20000, 7200), G ("Bass Multi", 0.5f, 2, 0.95f), L ("Spread", 0, 50, 25), L ("Shape", 0, 250, 40),
             L ("Mod Speed", 0, 100, 20) });
        set (FX_AMBI, "AMBI", "Ambiance", { L ("Pre Delay", 0, 200, 0), G ("Decay", 0.2f, 7.3f, 0.8f), L ("Size", 2, 100, 40),
             G ("Damping", 1000, 20000, 8000), L ("Diffuse", 1, 30, 20), L ("Level", -12, 12, 0), G ("Lo Cut", 10, 500, 20),
             G ("Hi Cut", 200, 20000, 12000), L ("Modulate", 0, 100, 20), L ("Tail Gain", 0, 100, 50) });
        auto richBase = [] (float sizeHi, float sizeDef)
        {
            return std::vector<FxParam> { L ("Pre Delay", 0, 200, 0), G ("Decay", 0.3f, 29, 1.6f), L ("Size", 4, sizeHi, sizeDef),
                G ("Damping", 1000, 20000, 8000), L ("Diffuse", 0, 100, 50), L ("Level", -12, 12, 0), G ("Lo Cut", 10, 500, 20),
                G ("Hi Cut", 200, 20000, 15000), G ("Bass Multi", 0.25f, 4, 1), L ("Spread", 0, 50, 25) };
        };
        set (FX_RPLT, "RPLT", "Rich Plate Reverb", concat (richBase (39, 25), { L ("Attack", 0, 100, 50), L ("Spin", 0, 100, 20),
             L ("Echo L", 0, 1200, 0), L ("Echo R", 0, 1200, 0), L ("Echo Feed L", -100, 100, 0), L ("Echo Feed R", -100, 100, 0) }));
        set (FX_ROOM, "ROOM", "Room Reverb", concat (richBase (76, 30), { L ("Shape", 0, 250, 100), L ("Spin", 0, 100, 20),
             L ("Echo L", 0, 1200, 0), L ("Echo R", 0, 1200, 0), L ("Echo Feed L", -100, 100, 0), L ("Echo Feed R", -100, 100, 0) }));
        set (FX_CHAM, "CHAM", "Chamber Reverb", concat (richBase (72, 30), { L ("Shape", 0, 250, 100), L ("Spin", 0, 100, 20),
             L ("Reflection L", 0, 500, 0), L ("Reflection R", 0, 500, 0), L ("Refl Gain L", 0, 100, 0), L ("Refl Gain R", 0, 100, 0) }));
        set (FX_PLAT, "PLAT", "Plate Reverb", { L ("Pre Delay", 0, 200, 0), G ("Decay", 0.5f, 10, 1.5f), L ("Size", 2, 100, 50),
             G ("Damping", 1000, 20000, 7000), L ("Diffuse", 1, 30, 25), L ("Level", -12, 12, 0), G ("Lo Cut", 10, 500, 20),
             G ("Hi Cut", 200, 20000, 12000), G ("Bass Multi", 0.5f, 2, 1), G ("Xover", 10, 500, 200), L ("Mod Depth", 1, 50, 20),
             L ("Mod Speed", 0, 100, 20) });
        set (FX_VREV, "VREV", "Vintage Reverb", { L ("Pre Delay", 0, 120, 0), L ("Decay", 0.4f, 4.5f, 1.5f), L ("Modulate", 0, 100, 30),
             E ("Vintage", onOff(), 1), E ("Position", { "FRONT", "REAR" }, 0), L ("Level", -12, 12, 0), G ("Lo Cut", 10, 500, 20),
             G ("Hi Cut", 10000, 20000, 12000), G ("Lo Multiply", 0.5f, 2, 1), G ("Hi Multiply", 0.25f, 1, 0.7f) });
        set (FX_VRM, "VRM", "Vintage Room", { L ("Reverb Delay", 0, 200, 0), G ("Decay", 0.1f, 20, 1), L ("Size", 2, 100, 40),
             L ("Density", 1, 30, 15), L ("ER Level", 0, 100, 50), L ("Level", -12, 12, 0), G ("Lo Multiply", 0.1f, 10, 1),
             G ("Hi Multiply", 0.1f, 10, 0.7f), G ("Lo Cut", 10, 500, 20), G ("Hi Cut", 200, 20000, 12000), L ("ER Left", 0, 200, 10),
             L ("ER Right", 0, 200, 15), E ("Freeze", onOff(), 0) });
        set (FX_GATE, "GATE", "Gated Reverb", { L ("Pre Delay", 0, 200, 0), L ("Decay", 140, 1000, 300), L ("Attack", 0, 30, 5),
             L ("Density", 1, 50, 25), L ("Spread", 0, 100, 50), L ("Level", -12, 12, 0), G ("Lo Cut", 10, 500, 20),
             G ("Hi Shv Freq", 200, 20000, 8000), L ("Hi Shv Gain", -30, 0, 0), L ("Diffuse", 1, 30, 20) });
        set (FX_RVRS, "RVRS", "Reverse Reverb", { L ("Pre Delay", 0, 200, 0), G ("Decay", 140, 1000, 400), L ("Rise", 0, 50, 25),
             L ("Diffuse", 1, 30, 20), L ("Spread", 0, 100, 50), L ("Level", -12, 12, 0), G ("Lo Cut", 10, 500, 20),
             G ("Hi Shv Freq", 200, 20000, 8000), L ("Hi Shv Gain", -30, 0, 0) });
        // ---- Delays
        set (FX_DLY, "DLY", "Stereo Delay", { L ("Mix", 0, 100, 100), L ("Time", 1, 3000, 300), E ("Mode", { "ST", "X", "M" }, 0),
             E ("Factor L", factors(), 4), E ("Factor R", factors(), 4), L ("Offset L/R", -100, 100, 0), G ("Lo Cut", 10, 500, 20),
             G ("Hi Cut", 200, 20000, 15000), G ("Feed Lo Cut", 10, 500, 20), L ("Feed Left", 1, 100, 30), L ("Feed Right", 1, 100, 30),
             G ("Feed Hi Cut", 200, 20000, 8000) });
        set (FX_3TAP, "3TAP", "3-Tap Delay", { L ("Time", 1, 3000, 300), L ("Gain Base", 0, 100, 100), L ("Pan Base", -100, 100, 0),
             L ("Feedback", 0, 100, 20), G ("Lo Cut", 10, 500, 20), G ("Hi Cut", 200, 20000, 15000), E ("Factor A", factors(), 2),
             L ("Gain A", 0, 100, 70), L ("Pan A", -100, 100, -50), E ("Factor B", factors(), 6), L ("Gain B", 0, 100, 70),
             L ("Pan B", -100, 100, 50), E ("Cross Feed", onOff(), 0), E ("Mono", onOff(), 0), E ("Dry", onOff(), 0) });
        set (FX_4TAP, "4TAP", "Rhythm Delay", { L ("Time", 1, 3000, 300), L ("Gain Base", 0, 100, 100), L ("Feedback", 0, 100, 20),
             G ("Lo Cut", 10, 500, 20), G ("Hi Cut", 200, 20000, 15000), L ("Spread", 0, 6, 3), E ("Factor A", factors(), 2),
             L ("Gain A", 0, 100, 70), E ("Factor B", factors(), 6), L ("Gain B", 0, 100, 60), E ("Factor C", factors(), 7),
             L ("Gain C", 0, 100, 50), E ("Cross Feed", onOff(), 0), E ("Mono", onOff(), 0), E ("Dry", onOff(), 0) });
        // ---- Modulació
        set (FX_CRS, "CRS", "Stereo Chorus", { G ("Speed", 0.05f, 5, 0.5f), L ("Depth L", 0, 100, 30), L ("Depth R", 0, 100, 30),
             G ("Delay L", 0.5f, 50, 10), G ("Delay R", 0.5f, 50, 12), L ("Mix", 0, 100, 50), G ("Lo Cut", 10, 500, 20),
             G ("Hi Cut", 200, 20000, 15000), L ("Phase", 0, 180, 90), L ("Wave", 0, 100, 50), L ("Spread", 0, 100, 50) });
        set (FX_FLNG, "FLNG", "Stereo Flanger", { G ("Speed", 0.05f, 5, 0.3f), L ("Depth L", 0, 100, 50), L ("Depth R", 0, 100, 50),
             G ("Delay L", 0.5f, 20, 2), G ("Delay R", 0.5f, 20, 2.5f), L ("Mix", 0, 100, 50), G ("Lo Cut", 10, 500, 20),
             G ("Hi Cut", 200, 20000, 15000), L ("Phase", 0, 180, 90), G ("Feed Lo Cut", 10, 500, 20), G ("Feed Hi Cut", 200, 20000, 15000),
             L ("Feed", -90, 90, 50) });
        set (FX_PHAS, "PHAS", "Stereo Phaser", { G ("Speed", 0.05f, 5, 0.5f), L ("Depth", 0, 100, 50), L ("Resonance", 0, 80, 30),
             L ("Base", 0, 50, 20), L ("Stages", 2, 12, 6), L ("Mix", 0, 100, 50), L ("Wave", -50, 50, 0), L ("Phase", 0, 180, 90),
             L ("Env Modulation", -100, 100, 0), G ("Attack", 10, 1000, 50), G ("Hold", 1, 2000, 50), G ("Release", 10, 1000, 200) });
        set (FX_DIMC, "DIMC", "Dimension-C", { E ("Active", onOff(), 1), E ("Mode", { "M", "ST" }, 1), E ("Dry", onOff(), 1),
             E ("Mode 1", onOff(), 1), E ("Mode 2", onOff(), 0), E ("Mode 3", onOff(), 0), E ("Mode 4", onOff(), 0) });
        set (FX_FILT, "FILT", "Mood Filter", { G ("Speed", 0.05f, 20, 1), L ("Depth", 0, 100, 50), L ("Resonance", 0, 100, 50),
             G ("Base", 20, 15000, 500), E ("Mode", { "LP", "HP", "BP", "NO" }, 0), L ("Mix", 0, 100, 100),
             E ("Wave", { "TRI", "SIN", "SAW", "SAW-", "RMP", "SQU", "RND" }, 1), L ("Phase", 0, 180, 0), L ("Env Modulation", -100, 100, 0),
             G ("Attack", 10, 250, 20), G ("Release", 10, 500, 100), L ("Drive", 0, 100, 0), E ("4 Pole", { "2POL", "4POL" }, 0),
             E ("Side Chain", onOff(), 0) });
        set (FX_ROTA, "ROTA", "Rotary Speaker", { G ("Lo Speed", 0.1f, 4, 0.7f), G ("Hi Speed", 2, 10, 6), L ("Accelerate", 0, 100, 50),
             L ("Distance", 0, 100, 50), L ("Balance", -100, 100, 0), L ("Mix", 0, 100, 100), E ("Stop", { "RUN", "STOP" }, 0),
             E ("Slow", { "SLOW", "FAST" }, 0) });
        set (FX_PAN, "PAN", "Tremolo/Panner", { G ("Speed", 0.05f, 5, 2), L ("Phase", 0, 180, 180), L ("Wave", -50, 50, 0),
             L ("Depth", 0, 100, 50), L ("Env Speed", 0, 100, 0), L ("Env Depth", 0, 100, 0), G ("Attack", 10, 1000, 50),
             G ("Hold", 1, 2000, 50), G ("Release", 10, 1000, 200) });
        {
            const std::vector<FxParam> sub { E ("Active", onOff(), 1), E ("Range", { "LO", "MID", "HI" }, 1), L ("Dry", 0, 100, 100),
                                             L ("Octave -1", 0, 100, 50), L ("Octave -2", 0, 100, 0) };
            set (FX_SUB, "SUB", "Suboctaver", concat (suffixed (sub, "A"), suffixed (sub, "B")));
        }
        // ---- Combinats
        const std::vector<FxParam> dlyPart { L ("Time", 1, 3000, 300), E ("Pattern", patterns(), 6), G ("Feed Hi Cut", 1000, 20000, 8000),
                                             L ("Feedback", 0, 100, 30), L ("Cross Feed", 0, 100, 0), L ("Balance", -100, 100, 0) };
        const std::vector<FxParam> chamPart { L ("Pre Delay", 0, 200, 0), G ("Decay", 0.1f, 5, 1.5f), L ("Size", 2, 100, 40),
                                              G ("Damping", 1000, 20000, 7000), G ("Lo Cut", 10, 500, 20), L ("Mix", 0, 100, 100) };
        set (FX_DRV_CHAM, "D/RV", "Delay + Chamber", concat (dlyPart, chamPart));
        set (FX_CR_R, "CR/R", "Chorus + Chamber", concat ({ G ("Speed", 0.05f, 4, 0.5f), L ("Depth", 0, 100, 30), G ("Delay", 0.5f, 50, 10),
             L ("Phase", 0, 180, 90), L ("Wave", 0, 100, 50), L ("Balance", -100, 100, 0) }, chamPart));
        set (FX_FL_R, "FL/R", "Flanger + Chamber", concat ({ G ("Speed", 0.05f, 4, 0.3f), L ("Depth", 0, 100, 50), G ("Delay", 0.5f, 20, 2),
             L ("Phase", 0, 180, 90), L ("Feed", -90, 90, 50), L ("Balance", -100, 100, 0) }, chamPart));
        set (FX_D_CR, "D/CR", "Delay + Chorus", concat (dlyPart, { G ("Speed", 0.05f, 4, 0.5f), L ("Depth", 0, 100, 30),
             G ("Delay", 0.5f, 50, 10), L ("Phase", 0, 180, 90), L ("Wave", 0, 100, 50), L ("Mix", 0, 100, 100) }));
        set (FX_D_FL, "D/FL", "Delay + Flanger", concat (dlyPart, { G ("Speed", 0.05f, 4, 0.3f), L ("Depth", 0, 100, 50),
             G ("Delay", 0.5f, 20, 2), L ("Phase", 0, 180, 90), L ("Feed", -90, 90, 50), L ("Mix", 0, 100, 100) }));
        set (FX_MODD, "MODD", "Modulation Delay", { L ("Time", 1, 3000, 400), E ("Delay", { "1", "1/2", "2/3", "3/2" }, 0),
             L ("Feed", 0, 100, 30), G ("Lo Cut", 10, 500, 20), G ("Hi Cut", 200, 20000, 10000), L ("Depth", 0, 100, 30),
             G ("Rate", 0.05f, 10, 0.5f), E ("Setup", { "PAR", "SER" }, 0), E ("Type", { "AMB", "CLUB", "HALL" }, 0), L ("Decay", 1, 10, 3),
             G ("Damping", 1000, 20000, 7000), L ("Balance", -100, 100, 0), L ("Mix", 0, 100, 100) });
        // ---- Equalitzadors gràfics
        {
            std::vector<FxParam> a, b;
            for (int i = 0; i < 31; ++i) a.push_back (L ("Band " + std::to_string (i + 1), -15, 15, 0));
            a.push_back (L ("Master", -15, 15, 0));
            b = a;
            set (FX_GEQ2, "GEQ2", "Dual Graphic EQ", concat (suffixed (a, "A"), suffixed (b, "B")));
            set (FX_GEQ, "GEQ", "Stereo Graphic EQ", a);
            set (FX_TEQ2, "TEQ2", "Dual TrueEQ", concat (suffixed (a, "A"), suffixed (b, "B")));
            set (FX_TEQ, "TEQ", "Stereo TrueEQ", a);
        }
        // ---- De-essers, EQ vintage, dinàmica
        set (FX_DES2, "DES2", "Dual DeEsser", { L ("Lo Band A", 0, 50, 0), L ("Hi Band A", 0, 50, 0), L ("Lo Band B", 0, 50, 0),
             L ("Hi Band B", 0, 50, 0), E ("Voice A", { "FEM", "MALE" }, 0), E ("Voice B", { "FEM", "MALE" }, 0) });
        set (FX_DES, "DES", "Stereo DeEsser", { L ("Lo Band L", 0, 50, 0), L ("Hi Band L", 0, 50, 0), L ("Lo Band R", 0, 50, 0),
             L ("Hi Band R", 0, 50, 0), E ("Voice", { "FEM", "MALE" }, 0), E ("Mode", { "ST", "MS" }, 0) });
        const std::vector<FxParam> p1a { E ("Active", onOff(), 1), L ("Gain", -12, 12, 0), L ("Lo Boost", 0, 10, 0),
             E ("Lo Freq", { "20", "30", "60", "100" }, 2), L ("Lo Atten", 0, 10, 0), L ("Hi Width", 0, 10, 5), L ("Hi Boost", 0, 10, 0),
             E ("Hi Freq", { "3k", "4k", "5k", "8k", "10k", "12k", "16k" }, 4), L ("Hi Atten", 0, 10, 0),
             E ("Atten Freq", { "5k", "10k", "20k" }, 1), E ("Transformer", onOff(), 0) };
        set (FX_P1A, "P1A", "Stereo Xtec EQ1", p1a);
        set (FX_P1A2, "P1A2", "Dual Xtec EQ1", concat (suffixed (p1a, "A"), suffixed (p1a, "B")));
        const std::vector<FxParam> pq5 { E ("Active", onOff(), 1), L ("Gain", -12, 12, 0), E ("Lo Freq", { "200", "300", "500", "700", "1000" }, 2),
             L ("Lo Boost", 0, 10, 0), E ("Mid Freq", { "200", "300", "500", "700", "1k", "1k5", "2k", "3k", "4k", "5k", "7k" }, 6),
             L ("Mid Boost", 0, 10, 0), E ("Hi Freq", { "1k5", "2k", "3k", "4k", "5k" }, 2), L ("Hi Boost", 0, 10, 0),
             E ("Transformer", onOff(), 0) };
        set (FX_PQ5, "PQ5", "Stereo Xtec EQ5", pq5);
        set (FX_PQ5S, "PQ5S", "Dual Xtec EQ5", concat (suffixed (pq5, "A"), suffixed (pq5, "B")));
        set (FX_WAVD, "WAVD", "Wave Designer", { L ("Attack A", -100, 100, 0), L ("Sustain A", -100, 100, 0), L ("Gain A", -24, 24, 0),
             L ("Attack B", -100, 100, 0), L ("Sustain B", -100, 100, 0), L ("Gain B", -24, 24, 0) });
        set (FX_LIM, "LIM", "Precision Limiter", { L ("Input Gain", 0, 18, 0), L ("Out Gain", -18, 0, 0), L ("Squeeze", 0, 100, 50),
             L ("Knee", 0, 10, 2), G ("Attack", 0.05f, 1, 0.5f), G ("Release", 20, 2000, 200), E ("Stereo Link", onOff(), 1),
             E ("Auto Gain", onOff(), 0) });
        {
            std::vector<FxParam> cmb { E ("Active", onOff(), 1), E ("Band Solo", { "OFF", "Bd1", "Bd2", "Bd3", "Bd4", "Bd5" }, 0),
                L ("Mix", 0, 100, 100), L ("Attack", 0, 19, 10), G ("Release", 20, 3000, 200), E ("Autorelease", onOff(), 0),
                L ("SBC Speed", 0, 10, 5), E ("SBC", onOff(), 0), L ("Xover", -50, 50, 0), E ("Xover Slope", { "12", "48" }, 0),
                E ("Ratio", { "1.1", "1.2", "1.3", "1.5", "1.7", "2", "2.5", "3", "3.5", "4", "5", "7", "10", "LIM" }, 5),
                L ("Threshold", -40, 0, -10), L ("Gain", -10, 10, 0) };
            for (int b = 1; b <= 5; ++b)
            {
                cmb.push_back (L ("Band " + std::to_string (b) + " Thr", -10, 10, 0));
                cmb.push_back (L ("Band " + std::to_string (b) + " Gain", -10, 10, 0));
                cmb.push_back (E ("Band " + std::to_string (b) + " Lock", { "0", "1" }, 0));
            }
            cmb.push_back (E ("Meter Mode", { "GR", "SBC", "PEAK" }, 0));
            set (FX_CMB, "CMB", "Combinator", cmb);
            set (FX_CMB2, "CMB2", "Dual Combinator", concat (suffixed (cmb, "A"), suffixed (cmb, "B")));
        }
        const std::vector<FxParam> fac { E ("Active", onOff(), 1), L ("Input Gain", -20, 0, -10), L ("Threshold", 0, 10, 5),
             L ("Time", 1, 6, 2), L ("Bias", 0, 100, 50), L ("Gain", -18, 6, 0), L ("Balance", -100, 100, 0) };
        set (FX_FAC, "FAC", "Fair Comp", fac);
        set (FX_FAC1M, "FAC1M", "M/S Fair Comp", concat (suffixed (fac, "M"), suffixed (fac, "S")));
        set (FX_FAC2, "FAC2", "Dual Fair Comp", concat (suffixed (fac, "A"), suffixed (fac, "B")));
        const std::vector<FxParam> lec { E ("Active", onOff(), 1), L ("Gain", 0, 100, 50), L ("Peak", 0, 100, 30),
             E ("Mode", { "COMP", "LIM" }, 0), L ("Out Gain", -18, 6, 0) };
        set (FX_LEC, "LEC", "Leisure Comp", lec);
        set (FX_LEC2, "LEC2", "Dual Leisure Comp", concat (suffixed (lec, "A"), suffixed (lec, "B")));
        const std::vector<FxParam> ulc { E ("Active", onOff(), 1), L ("Input Gain", -48, 0, -24), L ("Out Gain", -48, 0, -24),
             L ("Attack", 1, 7, 3), L ("Release", 1, 7, 5), E ("Ratio", { "4", "8", "12", "20", "ALL" }, 0) };
        set (FX_ULC, "ULC", "Ultimo Comp", ulc);
        set (FX_ULC2, "ULC2", "Dual Ultimo Comp", concat (suffixed (ulc, "A"), suffixed (ulc, "B")));
        // ---- Realçadors i imatge
        const std::vector<FxParam> enhSet { L ("Out Gain", -12, 12, 0), L ("Bass Gain", 0, 100, 0), L ("Bass Freq", 1, 50, 25),
             L ("Mid Gain", 0, 100, 0), L ("Mid Q", 1, 50, 25), L ("Hi Gain", 0, 100, 0), L ("Hi Freq", 1, 50, 25), E ("Solo", onOff(), 0) };
        set (FX_ENH2, "ENH2", "Dual Enhancer", concat (suffixed (enhSet, "A"), suffixed (enhSet, "B")));
        set (FX_ENH, "ENH", "Stereo Enhancer", { L ("Out Gain", -12, 12, 0), L ("Spread", 0, 100, 0), L ("Bass Gain", 0, 100, 0),
             L ("Bass Freq", 1, 50, 25), L ("Mid Gain", 0, 100, 0), L ("Mid Q", 1, 50, 25), L ("Hi Gain", 0, 100, 0),
             L ("Hi Freq", 1, 50, 25), E ("Solo", onOff(), 0) });
        const std::vector<FxParam> exc { G ("Tune", 1000, 10000, 5000), L ("Peak", 0, 100, 50), L ("Zero Fill", 0, 100, 0),
             L ("Timbre", -50, 50, 0), L ("Harmonics", 0, 100, 30), L ("Mix", 0, 100, 50), E ("Solo", onOff(), 0) };
        set (FX_EXC2, "EXC2", "Dual Exciter", concat (suffixed (exc, "A"), suffixed (exc, "B")));
        set (FX_EXC, "EXC", "Stereo Exciter", exc);
        set (FX_IMG, "IMG", "Stereo Imager", { L ("Balance", -100, 100, 0), L ("Mono Pan", -100, 100, 0), L ("Stereo Pan", -100, 100, 0),
             L ("Shv Gain", 0, 12, 0), G ("Shv Freq", 100, 1000, 300), G ("Shv Q", 1, 10, 3), L ("Out Gain", -12, 12, 0) });
        set (FX_EDI, "EDI", "Edison EX1", { E ("Active", onOff(), 1), E ("Stereo In", { "ST", "M/S" }, 0), E ("Stereo Out", { "ST", "M/S" }, 0),
             L ("St Spread", -50, 50, 0), L ("LMF Spread", -50, 50, 0), L ("Balance", -50, 50, 0), L ("Center Dist", -50, 50, 0),
             L ("Out Gain", -12, 12, 0) });
        set (FX_SON, "SON", "Sound Maxer", { E ("Active A", onOff(), 1), L ("Lo Contour A", 0, 10, 0), L ("Process A", 0, 10, 0),
             L ("Out Gain A", -12, 12, 0), E ("Active B", onOff(), 1), L ("Lo Contour B", 0, 10, 0), L ("Process B", 0, 10, 0),
             L ("Out Gain B", -12, 12, 0) });
        // ---- Saturació i to
        const std::vector<FxParam> amp { L ("Preamp", 0, 10, 5), L ("Buzz", 0, 10, 5), L ("Punch", 0, 10, 5), L ("Crunch", 0, 10, 5),
             L ("Drive", 0, 10, 5), L ("Level", 0, 10, 5), L ("Low", 0, 10, 5), L ("High", 0, 10, 5), E ("Cabinet", onOff(), 1) };
        set (FX_AMP2, "AMP2", "Dual Guitar Amp", concat (suffixed (amp, "A"), suffixed (amp, "B")));
        set (FX_AMP, "AMP", "Stereo Guitar Amp", amp);
        const std::vector<FxParam> drv { L ("Drive", 0, 100, 30), L ("Even Har", 0, 50, 20), L ("Odd Har", 0, 50, 20), L ("Gain", -12, 12, 0),
             G ("Lo Cut", 20, 200, 20), G ("Hi Cut", 4000, 20000, 20000), L ("Lo Gain", -12, 12, 0), G ("Lo Freq", 50, 400, 100),
             L ("Hi Gain", -12, 12, 0), G ("Hi Freq", 1000, 10000, 5000) };
        set (FX_DRV2, "DRV2", "Dual Tube Stage", concat (suffixed (drv, "A"), suffixed (drv, "B")));
        set (FX_DRV, "DRV", "Stereo Tube Stage", drv);
        // ---- Pitch
        const std::vector<FxParam> pit { L ("Semitone", -12, 12, 0), L ("Cent", -50, 50, 0), G ("Delay", 1, 500, 10),
             L ("Gain", 0, 100, 100), L ("Pan", -100, 100, 0), L ("Mix", 0, 100, 100) };
        set (FX_PIT2, "PIT2", "Dual Pitch Shifter", concat (concat (suffixed (pit, "1"), suffixed (pit, "2")), { G ("Hi Cut", 2000, 20000, 20000) }));
        set (FX_PIT, "PIT", "Stereo Pitch", pit);
        return t;
    }();
    return types;
}

// FX1-4 fan servir els 61 tipus; FX5-8 només aquests (índex local -> tipus global)
inline const std::vector<int>& fxInsertTypes()
{
    static const std::vector<int> t { FX_GEQ2, FX_GEQ, FX_TEQ2, FX_TEQ, FX_DES2, FX_DES, FX_P1A, FX_P1A2, FX_PQ5, FX_PQ5S, FX_WAVD,
                                      FX_LIM, FX_FAC, FX_FAC1M, FX_FAC2, FX_LEC, FX_LEC2, FX_ULC, FX_ULC2, FX_ENH2, FX_ENH, FX_EXC2,
                                      FX_EXC, FX_IMG, FX_EDI, FX_SON, FX_AMP2, FX_AMP, FX_DRV2, FX_DRV, FX_PHAS, FX_FILT, FX_PAN, FX_SUB };
    return t;
}
inline int fxGlobalType (int slot, int local)
{
    if (slot < 4) return (local >= 0 && local < FX_NUM_TYPES) ? local : 0;
    const auto& t = fxInsertTypes();
    return (local >= 0 && local < (int) t.size()) ? t[(size_t) local] : t[0];
}
inline int fxNumLocalTypes (int slot) { return slot < 4 ? FX_NUM_TYPES : (int) fxInsertTypes().size(); }

} // namespace m32
