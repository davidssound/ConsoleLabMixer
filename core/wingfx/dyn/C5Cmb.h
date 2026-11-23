// C5-CMB - C5-Combinator (manual de la WING, capítol 11)
// Motor propi: el Combinator de 5 bandes (WingCombinator.h), cada banda amb el seu compressor.
// ATTACK és una escala relativa de 0 a 19 (0,3 ms x 2^(valor/2,6)).
#pragma once
#include "../Common.h"

namespace wing::fx {

inline bool c5Convert (const FxModel& m, const FxRead& r, Fx& fx)
{
    CmbCfg& c = fx.cmb;
    auto val = [&] (const char* key) { for (const auto& p : m.params) if (std::strcmp (p.key, key) == 0) return r.value (p); return 0.0; };
    c.thr = (float) val ("thr"); c.gain = (float) val ("gain"); c.ratio = (float) val ("ratio");
    c.attMs = (float) (0.3 * std::pow (2.0, val ("att") / 2.6));
    c.relMs = (float) val ("rel"); c.autoRel = val ("arel") > 0.5; c.sbcOn = val ("sbcon") > 0.5; c.sbcSpeed = (float) val ("sbc");
    c.steep = val ("slope") > 0.5; c.mix = (float) (val ("mix") / 100.0);
    for (int b = 0; b < 5; ++b)
    {
        const std::string n = std::to_string (b + 1);
        c.bThr[(size_t) b] = (float) val (("thr_" + n).c_str());
        c.bGain[(size_t) b] = (float) val (("gain_" + n).c_str());
        c.bWidth[(size_t) b] = (float) val (("width_" + n).c_str());
        c.bByp[(size_t) b] = val (("byp_" + n).c_str()) > 0.5;
    }
    fx.type = kCombinatorFx;
    return true;
}

inline FxModel c5cmb()
{
    std::vector<FxP> p {
        P ("thr", "THRESH", -40, 0, 0, false, "dB", none), P ("gain", "GAIN", -10, 10, 0, false, "dB", none),
        P ("ratio", "RATIO", 1.1, 10, 2.5, true, ":1", none), P ("att", "ATTACK", 0, 19, 5, false, "", none),
        P ("rel", "RELEASE", 30, 3000, 494, true, "ms", none), B ("arel", "AUTO", true, none),
        B ("sbcon", "SBC", true, none), P ("sbc", "SBC SPEED", 0, 10, 5, false, "", none),
        E ("slope", "SLOPE", "12|48", 1, none), P ("mix", "MIX", 0, 100, 100, false, "%", none) };
    static const char* keys[5][4] = { { "thr_1", "gain_1", "width_1", "byp_1" }, { "thr_2", "gain_2", "width_2", "byp_2" },
                                      { "thr_3", "gain_3", "width_3", "byp_3" }, { "thr_4", "gain_4", "width_4", "byp_4" },
                                      { "thr_5", "gain_5", "width_5", "byp_5" } };
    for (int b = 0; b < 5; ++b)
    {
        p.push_back (P (keys[b][0], "THRESH", -10, 10, 0, false, "dB", none));
        p.push_back (P (keys[b][1], "GAIN", -10, 10, 0, false, "dB", none));
        p.push_back (P (keys[b][2], "WIDTH", -50, 50, 0, false, "", none));
        p.push_back (B (keys[b][3], "BYPASS", false, none));
    }
    FxModel m = model ("C5-CMB", "C5-Combinator", "DYN", kCombinatorFx, p);
    m.custom = c5Convert;
    return m;
}

} // namespace wing::fx
