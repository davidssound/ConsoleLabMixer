// LMT - Listen Mic Toolkit (manual de la WING, 11.2). Codi i claus de la memòria real (models_seccions_dinamiques.snap).
// Aproximació: el compressor (COMP 0-10: com més alt, més llindar avall) és un limitador de talkback molt dur;
// el modelador de transitoris (SPEED, TRANSIENTS) encara no; T GAIN és un guany.
#pragma once
#include "Common.h"

namespace wing::dyn {

inline bool lmtMake (const FxRead& r, NativeCfg& n)
{
    if (r.flag ("con", true))
    {
        n.compOn = true;
        n.cThr = (float) (-3.5 * std::clamp (r.num ("comp", 10), 0.0, 10.0)); n.cRatio = 12.0f; n.cKnee = 2.0f;
        n.cAtt = 0.5f; n.cRel = 120.0f; n.cGain = (float) r.num ("cgain", 0);
    }
    n.outDb += (float) r.num ("tgain", 0);
    mixGain (r, n);
    return true;
}

inline DynModel lmt()
{
    return model ("LMT", "Listen Mic Toolkit", "COMP", true, withMixGain ({
        P ("tspd", "SPEED", 0, 1, 0.5, false, "", none), P ("trans", "TRANSIENTS", -1, 1, 0, false, "", none),
        P ("tgain", "T GAIN", -12, 12, 0, false, "dB", none), B ("ton", "T ON", false, none),
        P ("comp", "COMP", 0, 10, 10, false, "", none), P ("cgain", "C GAIN", -12, 24, 0, false, "dB", none), B ("con", "C ON", true, none) }), lmtMake);
}

} // namespace wing::dyn
