#include <cmath>
#include <algorithm>

class RealisticTransientDesigner {
public:
    // Paràmetres d'usuari: [-1.0, +1.0] (com els potenciòmetres bipolars ATTACK i RELEASE)
    float attack = 0.0f;
    float sustain = 0.0f;

    void prepare(float sampleRate) {
        fs = sampleRate;

        // HPF sidechain: C1 (100nF) + R2 (20k) -> tau = 2.0 ms (~79.6 Hz)
        aHpf = std::exp(-1.0f / (0.002f * fs));

        // Envolupants d'Attack: D5/C3/R16 vs D6/R18/C2/R4
        aAttFastUp = calcCoeff(0.00015f); // Càrrega ràpida (impedància díode + opamp)
        aAttSlowUp = calcCoeff(0.0039f);  // R18 (39k) * C2 (100nF)
        aAttDown   = calcCoeff(0.100f);   // R4/R16 (1M) * C2/C3 (100nF)

        // Filtre IC3C (R19=100k || C7=22nF = 2.2ms) i suavitzat R56/C4 (10ms)
        aIc3cLpf   = calcCoeff(0.0022f);
        aAttSmooth = calcCoeff(0.010f);

        // Envolupants de Sustain: D9/C6+C9/R30 vs D10/C8/R29
        aSusUp       = calcCoeff(0.00015f);
        aSusSlowDown = calcCoeff(1.716f); // R30 (390k) * 4.4uF
        aSusFastDown = calcCoeff(0.005f); // ~5 ms

        reset();
    }

    void reset() {
        hpfState = 0.0f;
        attFast = attSlow = ic3cState = attSmooth = 0.0f;
        susFast = susSlow = 0.0f;
    }

    inline float process(float x) {
        // 1. Conversió a Volts reals (0 dBFS = +18 dBu = 8.7 V pic)
        constexpr float V_REF = 8.7f;
        float vIn = x * V_REF;

        // 2. Sidechain HPF ~80 Hz (C1, R2) + Rectificador de precisió (IC1A, IC1C)
        hpfState = aHpf * hpfState + (1.0f - aHpf) * vIn;
        float vRect = std::fabs(vIn - hpfState);

        // 3. Camí d'Attack
        // IC2D (guany 2.15x) amb realimentació limitadora des d'IC3C (D7, R22)
        float attFb = diode(ic3cState) * 0.35f;
        float vAttDrive = opAmpClip(std::max(0.0f, vRect * 2.15f - attFb));
        float vAttDiode = diode(vAttDrive);

        attFast = envStep(attFast, vAttDiode, aAttFastUp, aAttDown);
        attSlow = envStep(attSlow, vAttDiode, aAttSlowUp, aAttDown);

        // Diferencial IC3C (guany 10x + LPF 2.2ms + rails +/-13.5V)
        float rawAttDiff = opAmpClip((attFast - attSlow) * 10.0f);
        ic3cState = aIc3cLpf * ic3cState + (1.0f - aIc3cLpf) * rawAttDiff;

        // Rectificador mitja ona (IC4D, D16-D18) + suavitzat 10ms (R56, C4)
        float attPos = std::max(0.0f, ic3cState);
        attSmooth = aAttSmooth * attSmooth + (1.0f - aAttSmooth) * attPos;

        // 4. Camí de Sustain / Release
        // IC1B (guany 2.0x) -> Díodes D9, D10
        float vSusDiode = diode(opAmpClip(vRect * 2.0f));

        susSlow = envStep(susSlow, vSusDiode, aSusUp, aSusSlowDown);
        susFast = envStep(susFast, vSusDiode, aSusUp, aSusFastDown);

        // Diferencial IC3A (guany 10x + rails) + rectificador mitja ona (IC5A)
        float susPos = std::max(0.0f, opAmpClip((susSlow - susFast) * 10.0f));

        // 5. Potenciòmetres bipolars + Sumador CV (IC5C)
        // Factors calibrats a partir dels divisors R48/R62 i R61/R63 per ~+/-15 dB Attack i ~+/-24 dB Sustain
        float cvAttack  = attack  * attSmooth * 0.16f;
        float cvSustain = sustain * susPos    * 0.25f;
        float vCv = opAmpClip(cvAttack + cvSustain);

        // 6. VCA THAT 2181: divisor R70 (1k) / R71 (47R) -> 0.0449 V/V; sensibilitat 6.1 mV/dB -> 7.36 dB/V
        float gainDb = vCv * 7.36f;
        float gainLin = std::pow(10.0f, gainDb / 20.0f);

        // Sortida amb saturació suau de l'etapa de sortida TL072 (IC6B)
        float vOut = opAmpClip(vIn * gainLin);
        return vOut / V_REF;
    }

private:
    float fs = 48000.0f;
    float aHpf = 0.0f;
    float aAttFastUp = 0.0f, aAttSlowUp = 0.0f, aAttDown = 0.0f;
    float aIc3cLpf = 0.0f, aAttSmooth = 0.0f;
    float aSusUp = 0.0f, aSusSlowDown = 0.0f, aSusFastDown = 0.0f;

    float hpfState = 0.0f;
    float attFast = 0.0f, attSlow = 0.0f, ic3cState = 0.0f, attSmooth = 0.0f;
    float susFast = 0.0f, susSlow = 0.0f;

    inline float calcCoeff(float tauSec) const {
        return std::exp(-1.0f / (tauSec * fs));
    }

    static inline float envStep(float state, float input, float aUp, float aDown) {
        float a = (input > state) ? aUp : aDown;
        return a * state + (1.0f - a) * input;
    }

    // Díode de silici 1N4148 suau (caiguda ~0.55V, corba exponencial sense discontinuïtats)
    static inline float diode(float v) {
        constexpr float k = 15.0f;
        constexpr float vf = 0.55f;
        float x = k * (v - vf);
        if (x > 20.0f) return v - vf; // Evita overflow de std::exp
        return std::log1p(std::exp(x)) / k;
    }

    // Saturació suau de rails TL074/TL072 alimentats a +/-15V
    static inline float opAmpClip(float v) {
        constexpr float RAIL = 13.5f;
        return RAIL * std::tanh(v / RAIL);
    }
};