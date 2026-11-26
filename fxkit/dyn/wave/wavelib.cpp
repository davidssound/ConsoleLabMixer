// Per a fitwave.py: el WaveDesigner amb uns paràmetres donats (biblioteca per a ctypes)
#include "dyn/WaveDesigner.h"
extern "C" void run (const double* p, const float* in, float* out, int n, double att, double sus)
{
    fxkit::dyn::WaveDesigner::Params P;
    P.attTau = p[0]; P.attPos = p[1]; P.attNeg = p[2]; P.attCap = p[3]; P.offPos = p[4]; P.offNeg = p[5];
    P.susTau = p[6]; P.susPos = p[7]; P.susNeg = p[8]; P.susCap = p[9]; P.envRel = p[10]; P.envSmooth = p[11];
    fxkit::dyn::WaveDesigner w; w.prepare (48000.0, P); w.set (att, sus);
    for (int i = 0; i < n; ++i) out[i] = (float) (in[i] * w.gainFor (std::abs ((double) in[i])));
}
