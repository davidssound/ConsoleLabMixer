// SplTdCircuit.h - SPL Transient Designer a partir de l'esquema: el model "Transient Designer (circuit)" (SPLTD-C)
// dels llocs GATE i COMP. És "spl transient designer.cpp" del David (RealisticTransientDesigner), tal com és: només hi
// canvien els noms, que va a dins de fxkit::dyn i que és mono (l'amfitrió en fa un per canal).
//
// La cadena (de l'esquema):
//   1. 0 dBFS = +18 dBu = 8,7 V de pic.
//   2. Cadena lateral: passa-alts de ~80 Hz (C1 100 nF, R2 20k) i rectificador de precisió (IC1A, IC1C).
//   3. ATTACK: IC2D (guany 2,15) amb la realimentació limitadora d'IC3C (D7, R22); dues envolupants (D5/C3/R16 ràpida,
//      D6/R18/C2/R4 lenta, 3,9 ms); la diferència (IC3C, x10, passa-baixos de 2,2 ms); rectificador de mitja ona (IC4D)
//      i suavitzat de 10 ms (R56, C4).
//   4. SUSTAIN: IC1B (x2), díodes D9 i D10; dues envolupants que baixen a 1,716 s (R30 390k · 4,4 µF) i a 5 ms; la
//      diferència (IC3A, x10) i rectificador de mitja ona (IC5A).
//   5. Els potenciòmetres bipolars ATTACK i SUSTAIN i el sumador de la tensió de control (IC5C).
//   6. El VCA THAT 2181 (divisor R70 / R71: 7,36 dB per volt) i l'etapa de sortida (TL072, IC6B), amb els rails a ±13,5 V.
// Els factors de la suma (0,16 i 0,25: ~±15 dB d'ATTACK i ~±24 dB de SUSTAIN) són els del fitxer.
#pragma once
#include <algorithm>
#include <cmath>

namespace fxkit::dyn {

class SplTdCircuit
{
public:
    // Els potenciòmetres bipolars, de -1 a +1
    float attack = 0.0f;
    float sustain = 0.0f;

    void prepare (float sampleRate)
    {
        fs = sampleRate;
        // HPF de la cadena lateral: C1 (100 nF) + R2 (20k) -> tau = 2,0 ms (~79,6 Hz)
        aHpf = std::exp (-1.0f / (0.002f * fs));
        // Envolupants de l'ATTACK: D5/C3/R16 contra D6/R18/C2/R4
        aAttFastUp = calcCoeff (0.00015f);    // càrrega ràpida (impedància del díode + amplificador)
        aAttSlowUp = calcCoeff (0.0039f);     // R18 (39k) · C2 (100 nF)
        aAttDown   = calcCoeff (0.100f);      // R4/R16 (1M) · C2/C3 (100 nF)
        // Filtre d'IC3C (R19 = 100k ∥ C7 = 22 nF = 2,2 ms) i suavitzat R56/C4 (10 ms)
        aIc3cLpf   = calcCoeff (0.0022f);
        aAttSmooth = calcCoeff (0.010f);
        // Envolupants del SUSTAIN: D9/C6+C9/R30 contra D10/C8/R29
        aSusUp       = calcCoeff (0.00015f);
        aSusSlowDown = calcCoeff (1.716f);    // R30 (390k) · 4,4 µF
        aSusFastDown = calcCoeff (0.005f);    // ~5 ms
        reset();
    }

    void reset()
    {
        hpfState = 0.0f;
        attFast = attSlow = ic3cState = attSmooth = 0.0f;
        susFast = susSlow = 0.0f;
        lastGainDb = 0.0f;
    }

    inline float process (float x)
    {
        // 1. A volts (0 dBFS = +18 dBu = 8,7 V de pic)
        constexpr float V_REF = 8.7f;
        const float vIn = x * V_REF;

        // 2. HPF de la cadena lateral (~80 Hz: C1, R2) + rectificador de precisió (IC1A, IC1C)
        hpfState = aHpf * hpfState + (1.0f - aHpf) * vIn;
        const float vRect = std::fabs (vIn - hpfState);

        // 3. ATTACK: IC2D (guany 2,15) amb la realimentació limitadora d'IC3C (D7, R22)
        const float attFb = diode (ic3cState) * 0.35f;
        const float vAttDrive = opAmpClip (std::max (0.0f, vRect * 2.15f - attFb));
        const float vAttDiode = diode (vAttDrive);
        attFast = envStep (attFast, vAttDiode, aAttFastUp, aAttDown);
        attSlow = envStep (attSlow, vAttDiode, aAttSlowUp, aAttDown);
        // diferencial IC3C (guany 10 + LPF de 2,2 ms + rails de ±13,5 V)
        const float rawAttDiff = opAmpClip ((attFast - attSlow) * 10.0f);
        ic3cState = aIc3cLpf * ic3cState + (1.0f - aIc3cLpf) * rawAttDiff;
        // rectificador de mitja ona (IC4D, D16-D18) + suavitzat de 10 ms (R56, C4)
        const float attPos = std::max (0.0f, ic3cState);
        attSmooth = aAttSmooth * attSmooth + (1.0f - aAttSmooth) * attPos;

        // 4. SUSTAIN: IC1B (guany 2) -> díodes D9, D10
        const float vSusDiode = diode (opAmpClip (vRect * 2.0f));
        susSlow = envStep (susSlow, vSusDiode, aSusUp, aSusSlowDown);
        susFast = envStep (susFast, vSusDiode, aSusUp, aSusFastDown);
        // diferencial IC3A (guany 10 + rails) + rectificador de mitja ona (IC5A)
        const float susPos = std::max (0.0f, opAmpClip ((susSlow - susFast) * 10.0f));

        // 5. Potenciòmetres bipolars + sumador de la tensió de control (IC5C)
        // (factors dels divisors R48/R62 i R61/R63: ~±15 dB d'ATTACK i ~±24 dB de SUSTAIN)
        const float cvAttack = attack * attSmooth * 0.16f;
        const float cvSustain = sustain * susPos * 0.25f;
        const float vCv = opAmpClip (cvAttack + cvSustain);

        // 6. VCA THAT 2181: divisor R70 (1k) / R71 (47R) -> 0,0449 V/V; 6,1 mV/dB -> 7,36 dB/V
        const float gainDb = vCv * 7.36f;
        lastGainDb = gainDb;
        const float gainLin = std::pow (10.0f, gainDb / 20.0f);

        // sortida amb la saturació suau de l'etapa de sortida TL072 (IC6B)
        const float vOut = opAmpClip (vIn * gainLin);
        return vOut / V_REF;
    }

    float gainDb() const { return lastGainDb; }       // el guany del VCA ara (dB): positiu = puja, negatiu = baixa

private:
    float fs = 48000.0f;
    float aHpf = 0.0f;
    float aAttFastUp = 0.0f, aAttSlowUp = 0.0f, aAttDown = 0.0f;
    float aIc3cLpf = 0.0f, aAttSmooth = 0.0f;
    float aSusUp = 0.0f, aSusSlowDown = 0.0f, aSusFastDown = 0.0f;
    float hpfState = 0.0f;
    float attFast = 0.0f, attSlow = 0.0f, ic3cState = 0.0f, attSmooth = 0.0f;
    float susFast = 0.0f, susSlow = 0.0f;
    float lastGainDb = 0.0f;

    float calcCoeff (float tauSec) const { return std::exp (-1.0f / (tauSec * fs)); }

    static inline float envStep (float state, float input, float aUp, float aDown)
    {
        const float a = (input > state) ? aUp : aDown;
        return a * state + (1.0f - a) * input;
    }
    // Díode de silici 1N4148 suau (caiguda de ~0,55 V, corba exponencial sense salts)
    static inline float diode (float v)
    {
        constexpr float k = 15.0f;
        constexpr float vf = 0.55f;
        const float x = k * (v - vf);
        if (x > 20.0f) return v - vf;                    // (evita que std::exp desbordi)
        return std::log1p (std::exp (x)) / k;
    }
    // Saturació suau dels rails dels TL074 / TL072 a ±15 V
    static inline float opAmpClip (float v)
    {
        constexpr float RAIL = 13.5f;
        return RAIL * std::tanh (v / RAIL);
    }
};

} // namespace fxkit::dyn
