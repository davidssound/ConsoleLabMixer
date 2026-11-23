// SPKMAN - Speaker Manager (manual de la WING, capítol 11)
// Processador propi: filtres de pas alt i baix, inclinació (tilt), polaritat, una banda d'EQ dinàmica i limitador.
#pragma once
#include "../Common.h"

namespace wing::fx {

inline bool spkmanNative (const FxRead& r, NativeCfg& n)
{
    auto order = [] (const std::string& t) { return t == "FLAT" || t.empty() ? 0 : (t.find ("12") != std::string::npos ? 2 : 4); };
    n.hpOrder = order (r.text ("hptype")); n.hpF = (float) r.num ("hpf", 100);
    n.lpOrder = order (r.text ("lptype")); n.lpF = (float) r.num ("lpf", 2000);
    n.invert = r.flag ("invert", false);
    const double tg = r.num ("tiltg", 0), tf = r.num ("tiltf", 1000);
    if (std::abs (tg) > 0.05) { n.eqOn = true; addBand (n, kLShv, tf, -tg / 2, 0.5); addBand (n, kHShv, tf, tg / 2, 0.5); }
    if (r.flag ("dyneq", false))
    {
        n.nd = 1;
        NDyn& d = n.d[0];
        d.thr = (float) r.num ("deqthr", -20); d.ratio = (float) std::max (1.0, r.num ("deqratio", 2)); d.att = (float) r.num ("deqatt", 50);
        d.rel = (float) r.num ("deqrel", 300); d.g = (float) r.num ("deqg", 0); d.f = (float) r.num ("deqf", 1000); d.q = (float) r.num ("deqq", 1);
        d.above = r.text ("deqmode") != "low";
    }
    n.limOn = r.flag ("lim", false); n.lCeil = (float) r.num ("limthr", 0); n.lRel = (float) r.num ("limrel", 150);
    return true;
}

inline FxModel spkman()
{
    return withExtra (nativeModel ("SPKMAN", "Speaker Manager", "ALTRES", {
        P ("hpf", "HPF", 10, 1000, 100, true, "Hz", none), E ("hptype", "HPF TYPE", "FLAT|BW12|BW24|LR24", 0, none),
        P ("lpf", "LPF", 500, 20000, 2000, true, "Hz", none), E ("lptype", "LPF TYPE", "FLAT|BW12|BW24|LR24", 0, none),
        P ("tiltf", "TILT FREQ", 100, 10000, 1000, true, "Hz", none), P ("tiltg", "TILT", -12, 12, 0, false, "dB", none),
        B ("invert", "INVERT", false, none), B ("dyneq", "DYN EQ", false, none), P ("deqthr", "DEQ THR", -60, 0, -20, false, "dB", none),
        P ("deqratio", "DEQ RATIO", 1, 10, 2, true, "", none), P ("deqg", "DEQ GAIN", -15, 15, 0, false, "dB", none),
        P ("deqf", "DEQ FREQ", 20, 20000, 1000, true, "Hz", none), P ("deqq", "DEQ Q", 0.3, 10, 1, true, "", none),
        B ("lim", "LIMITER", false, none), P ("limthr", "LIM THR", -30, 0, 0, false, "dB", none), P ("limrel", "LIM REL", 10, 1000, 151, true, "ms", none) },
        spkmanNative),
        // Extra (noms del manual): PHASE (0-180°), PRECISION DELAY i POSITION (rang desconegut), l'ATTACK, el RELEASE i el MODE de la
        // DYN EQ (es llegeixen), el FILTER de la DYN EQ i RMS/PEAK del limitador (no s'emulen).
        {
        P ("phase", "PHASE", 0, 180, 0, false, "deg", none),
        X ("dist", "PRECISION DELAY", "", 0),
        X ("pos", "POSITION", "", 0),
        direct (P ("deqatt", "DEQ ATTACK", 0.5, 200, 50, true, "ms", none)),
        direct (P ("deqrel", "DEQ RELEASE", 4, 4000, 300, true, "ms", none)),
        E ("deqfilt", "DEQ FILTER", "BP|LP6|LP12|HP6|HP12|OFF", 0, none),
        direct (E ("deqmode", "DEQ MODE", "high|low", 0, none)),
        B ("limrms", "LIM RMS", true, none) });
}

} // namespace wing::fx
