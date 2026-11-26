// WaveDesigner.h - WAVE (Wave Designer de la WING): el modelador de transitoris dels llocs GATE i COMP.
//
// Calibrat amb el Waves Smack Attack (Mono), amb els valors per defecte de la resta de controls (sensibilitats,
// durades i formes), mesurat amb ràfegues i cops (`--render` de l'app i fxkit/dyn/wave/: el guany en el temps). El que
// fa el Smack Attack (i, per tant, això):
//   - ATTACK: en començar un so, el guany puja (ATTACK > 0) o baixa (< 0). El valor és el sostre: ±24 dB al 100 %,
//     ±12 dB al 50 %. La corba en el temps és sempre la mateixa: la diferència (dB) entre una envolupant ràpida i
//     una de lenta (atac kAttTau). Quan baixa, la mateixa diferència va multiplicada per kAttNeg: es queda al sostre
//     uns 10 ms i després torna. No depèn del nivell. Amb un so estable queda un petit guany fix (kOffPos, kOffNeg).
//   - SUSTAIN: mentre un so s'apaga, el guany puja (SUSTAIN > 0) o baixa (< 0) en proporció a quant ha caigut
//     l'envolupant respecte a una memòria del pic que baixa lentament (kSusTau): +100 recupera uns 0,7 dB per cada dB
//     que cau. Proporcional al valor. Amb un so estable no fa res.
// Els valors (WaveDesignerParams) són els de l'ajust: vegeu fxkit/dyn/README.md.
#pragma once
#include <algorithm>
#include <cmath>

namespace fxkit::dyn {

// Ajustats amb el Smack Attack (fxkit/dyn/wave/fitwave.py): error mitjà de 0,84 dB en el guany en el temps de 8 mesures
// (ATTACK -100, -50, 50, 100 i SUSTAIN -100, -50, 50, 100; ràfegues a -30, -18 i -6 dBFS i cops a -12 i -24 dBFS)
struct WaveDesignerParams
{
    double attTau = 0.015529;       // s: l'atac de l'envolupant lenta de l'ATTACK
    double attPos = 0.71324;       // ATTACK > 0: dB de guany per dB de diferència
    double attNeg = 4.0293;       // ATTACK < 0: el mateix (amb el sostre, fa el "hold" de ~10 ms)
    double attCap = 22.976;       // dB al 100 % (el sostre)
    double offPos = 1.5185, offNeg = -0.55752;   // guany fix amb un so estable (ATTACK > 0, < 0)
    double susTau = 1.0777;       // s: la baixada de la memòria del pic del SUSTAIN
    double susPos = 0.69832, susNeg = 1.1679;   // dB per dB de caiguda (SUSTAIN = ±100)
    double susCap = 40.161;       // dB
    double envRel = 0.0099825;       // s: la baixada de l'envolupant ràpida (pic)
    double envSmooth = 0.00022288; // s: el suavitzat de l'envolupant ràpida
};

class WaveDesigner
{
public:
    using Params = WaveDesignerParams;


    void prepare (double sampleRate, const Params& p = Params())
    {
        fs = sampleRate; P = p;
        aAtt = coeff (P.attTau); aRel = coeff (P.envRel); aSm = coeff (P.envSmooth); aSus = coeff (P.susTau);
        reset();
    }
    // ATTACK i SUSTAIN de -100 a 100 (com a la WING)
    void set (double attack, double sustain) { att = std::clamp (attack, -100.0, 100.0) / 100.0; sus = std::clamp (sustain, -100.0, 100.0) / 100.0; }
    void reset() { pk = env = slowA = slowS = 0.0; lastDb = 0.0; }

    // El guany (lineal) per a aquesta mostra del detector (|x|, o el més gran dels canals)
    inline double gainFor (double detector)
    {
        // envolupant ràpida: pic (puja de cop, baixa amb envRel) i suavitzada
        pk = detector > pk ? detector : aRel * pk + (1.0 - aRel) * detector;
        env = aSm * env + (1.0 - aSm) * pk;
        // ATTACK: l'envolupant lenta puja amb attTau i baixa de cop
        slowA = env > slowA ? aAtt * slowA + (1.0 - aAtt) * env : env;
        // SUSTAIN: la memòria del pic puja de cop i baixa amb susTau
        slowS = env > slowS ? env : aSus * slowS + (1.0 - aSus) * env;
        constexpr double floor = 1e-7;                       // (-140 dBFS: per sota, res)
        double gDb = 0.0;
        if (env > floor)
        {
            const double d = 20.0 * std::log10 (env / std::max (slowA, floor));        // >= 0 en començar un so
            const double drop = 20.0 * std::log10 (std::max (slowS, floor) / env);     // >= 0 mentre s'apaga
            if (att > 0.0) gDb += std::min (P.attCap * att, P.attPos * d) + P.offPos * std::min (1.0, att * 5.0);
            else if (att < 0.0) gDb -= std::min (P.attCap * -att, P.attNeg * d) - P.offNeg * std::min (1.0, -att * 5.0);
            if (sus > 0.0) gDb += std::min (P.susCap, P.susPos * drop) * sus;
            else if (sus < 0.0) gDb -= std::min (P.susCap, P.susNeg * drop) * -sus;
        }
        lastDb = gDb;
        return std::pow (10.0, gDb / 20.0);
    }
    double gainDb() const { return lastDb; }

private:
    double coeff (double tau) const { return tau <= 0.0 ? 0.0 : std::exp (-1.0 / (tau * fs)); }
    Params P;
    double fs = 48000.0, att = 0.0, sus = 0.0;
    double aAtt = 0.0, aRel = 0.0, aSm = 0.0, aSus = 0.0;
    double pk = 0.0, env = 0.0, slowA = 0.0, slowS = 0.0, lastDb = 0.0;
};

} // namespace fxkit::dyn
