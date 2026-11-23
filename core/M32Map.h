// M32Map.h - Conversió dels valors OSC normalitzats (0..1) de la X32/M32 a unitats reals.
// Fonts: "Unofficial X32/M32 OSC Remote Protocol" (P.-G. Maillot).
#pragma once
#include <cmath>
#include <limits>

namespace m32::map {

inline float clamp01 (float f) { return f < 0.0f ? 0.0f : (f > 1.0f ? 1.0f : f); }

// ---- Fader (corba de 4 trams de la X32/M32) ---------------------------------
// 0.0 = -inf, 0.75 = 0 dB, 1.0 = +10 dB
inline float faderToDb (float f)
{
    f = clamp01 (f);
    if (f <= 0.0f)    return -std::numeric_limits<float>::infinity();
    if (f >= 0.5f)    return f * 40.0f - 30.0f;
    if (f >= 0.25f)   return f * 80.0f - 50.0f;
    if (f >= 0.0625f) return f * 160.0f - 70.0f;
    return f * 480.0f - 90.0f;
}

inline float dbToFader (float db)
{
    if (db <= -90.0f) return 0.0f;
    if (db >= -10.0f) return clamp01 ((db + 30.0f) / 40.0f);
    if (db >= -30.0f) return (db + 50.0f) / 80.0f;
    if (db >= -60.0f) return (db + 70.0f) / 160.0f;
    return (db + 90.0f) / 480.0f;
}

inline float dbToGain (float db) { return std::isinf (db) && db < 0 ? 0.0f : std::pow (10.0f, db / 20.0f); }
inline float gainToDb (float g)  { return g <= 1e-9f ? -180.0f : 20.0f * std::log10 (g); }

// ---- Lineals i logarítmics genèrics ------------------------------------------
inline float lin (float f, float lo, float hi) { return lo + clamp01 (f) * (hi - lo); }
inline float logm (float f, float lo, float hi) { return lo * std::pow (hi / lo, clamp01 (f)); }

// ---- Preamp -----------------------------------------------------------------
inline float headampGainDb (float f) { return lin (f, -12.0f, 60.0f); }   // /headamp/NNN/gain
inline float trimDb (float f)        { return lin (f, -18.0f, 18.0f); }   // /ch/NN/preamp/trim
inline float hpfHz (float f)         { return logm (f, 20.0f, 400.0f); }  // /ch/NN/preamp/hpf

// ---- EQ ---------------------------------------------------------------------
inline float eqFreqHz (float f) { return logm (f, 20.0f, 20000.0f); }
inline float eqGainDb (float f) { return lin (f, -15.0f, 15.0f); }
inline float eqQ (float f)      { return logm (f, 10.0f, 0.3f); }          // 0 -> Q 10, 1 -> Q 0.3

enum EqType { LCut = 0, LShv = 1, PEQ = 2, VEQ = 3, HShv = 4, HCut = 5,
              // Només als busos, matrius i main: filtres de creuament (Butterworth, Bessel, Linkwitz-Riley)
              BU6 = 6, BU12 = 7, BS12 = 8, LR12 = 9, BU18 = 10, BU24 = 11, BS24 = 12, LR24 = 13 };
inline bool isCutType (int t) { return t == LCut || t == HCut || t >= BU6; }

// ---- Gate -------------------------------------------------------------------
enum GateMode { Exp2 = 0, Exp3 = 1, Exp4 = 2, Gate = 3, Duck = 4 };
inline float gateThrDb (float f)    { return lin (f, -80.0f, 0.0f); }
inline float gateRangeDb (float f)  { return lin (f, 3.0f, 60.0f); }
inline float gateAttackMs (float f) { return lin (f, 0.0f, 120.0f); }
inline float holdMs (float f)       { return logm (f, 0.02f, 2000.0f); }  // gate i dyn
inline float releaseMs (float f)    { return logm (f, 5.0f, 4000.0f); }   // gate i dyn

// ---- Compressor / dinàmica ----------------------------------------------------
enum DynMode { Comp = 0, Expander = 1 };
inline float dynThrDb (float f)    { return lin (f, -60.0f, 0.0f); }
inline float dynKnee (float f)     { return lin (f, 0.0f, 5.0f); }
inline float dynMakeupDb (float f) { return lin (f, 0.0f, 24.0f); }
inline float dynAttackMs (float f) { return lin (f, 0.0f, 120.0f); }
inline float dynMixPct (float f)   { return lin (f, 0.0f, 100.0f); }

inline float dynRatio (int idx)
{
    static const float r[] = { 1.1f, 1.3f, 1.5f, 2.0f, 2.5f, 3.0f, 4.0f, 5.0f, 7.0f, 10.0f, 20.0f, 100.0f };
    if (idx < 0) idx = 0;
    if (idx > 11) idx = 11;
    return r[idx];
}

// ---- Mix --------------------------------------------------------------------
inline float pan (float f) { return lin (f, -1.0f, 1.0f); }   // -1 = L, +1 = R

} // namespace m32::map
