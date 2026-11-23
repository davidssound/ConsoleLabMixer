// ReverbCore.h - El motor de reverb dels efectes de la M32 (FDN). El fan servir les reverbs (reverb/Reverb.h,
// reverb/GatedReverse.h), els combinats amb cambra (delay/Combo.h) i el Modulation Delay (delay/ModDelay.h).
#pragma once
#include "Blocks.h"

namespace m32 {
namespace fxd {

// ------------------------------------------------------------------------------------------------
// Reverb: xarxa de 8 retards amb realimentació (FDN), difusió d'entrada, esmorteïment de greus i aguts,
// modulació, reflexions primerenques i ecos. Dona només el senyal de reverb (wet).
struct ReverbParams
{
    float preDelayMs = 0, rt60 = 1.5f, size = 1.0f, dampHz = 8000, diffuse = 0.6f, bassMult = 1.0f, xoverHz = 250;
    float modDepth = 0.2f, modRate = 0.5f, width = 1.0f, loCut = 20, hiCut = 18000, levelDb = 0;
    float erLevel = 0.0f, erLms = 0, erRms = 0, tail = 1.0f;
    float hiRtMult = 0.35f;                     // per sobre del Damping, el decaïment és rt60 * això
    float echoLms = 0, echoRms = 0, echoFbL = 0, echoFbR = 0;
    bool freeze = false;
};

class Reverb
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        for (auto& l : lines) l.allocate ((size_t) (0.25 * fs));
        for (auto& side : diff) for (int i = 0; i < 4; ++i) side[i].d.allocate ((size_t) (0.03 * fs));
        for (auto& p : pre) p.allocate ((size_t) (0.75 * fs));
        reset();
    }
    void reset()
    {
        for (auto& l : lines) l.clear();
        for (auto& side : diff) for (auto& a : side) a.d.clear();
        for (auto& p : pre) p.clear();
        for (auto& f : xo) f.reset();
        for (auto& f : damp) f.reset();
        for (auto& b : outLo) b.reset();
        for (auto& b : outHi) b.reset();
    }

    void process (const float* inL, const float* inR, float* outL, float* outR, int n, const ReverbParams& p,
                  DelayLine* echoL = nullptr, DelayLine* echoR = nullptr)
    {
        static const float base[8] = { 29.7f, 37.1f, 41.1f, 43.7f, 53.3f, 59.9f, 67.7f, 73.1f };
        static const float dbase[4] = { 4.7f, 3.6f, 12.7f, 9.3f };
        const float size = clampf (p.size, 0.2f, 2.5f);
        float len[8], gMid[8], gLow[8], gHi[8];
        const float rt = std::max (0.05f, p.rt60), rtLow = std::max (0.05f, p.rt60 * p.bassMult);
        for (int i = 0; i < 8; ++i)
        {
            len[i] = std::min (base[i] * size * 0.001f * (float) fs, lines[(size_t) i].maxDelay() - 64.0f);
            gMid[i] = p.freeze ? 1.0f : std::pow (10.0f, -3.0f * len[i] / (rt * (float) fs));
            gLow[i] = p.freeze ? 1.0f : std::pow (10.0f, -3.0f * len[i] / (rtLow * (float) fs));
            gHi[i]  = p.freeze ? 1.0f : std::pow (10.0f, -3.0f * len[i] / (std::max (0.05f, rt * p.hiRtMult) * (float) fs));   // per sobre del Damping
            xo[(size_t) i].set (p.xoverHz, fs);
            damp[(size_t) i].set (p.freeze ? 20000.0f : p.dampHz, fs);
        }
        for (int s = 0; s < 2; ++s)
            for (int i = 0; i < 4; ++i)
                diff[s][i].len = std::max (1, (int) (dbase[i] * (0.6f + 0.4f * size) * (s ? 1.07f : 1.0f) * 0.001f * (float) fs));
        const float dg = clampf (0.45f + 0.3f * p.diffuse, 0.3f, 0.78f);
        const float preS = clampf (p.preDelayMs * 0.001f * (float) fs, 0.0f, pre[0].maxDelay());
        const float erL = clampf ((p.preDelayMs + p.erLms) * 0.001f * (float) fs, 0.0f, pre[0].maxDelay());
        const float erR = clampf ((p.preDelayMs + p.erRms) * 0.001f * (float) fs, 0.0f, pre[1].maxDelay());
        const float modAmp = p.modDepth * 0.0006f * (float) fs;       // fins a ~0.6 ms
        const float inGain = p.freeze ? 0.0f : 0.35f;
        const float out = dbg (p.levelDb) * 0.45f;
        const float w = clampf (p.width, 0.0f, 2.0f);
        outLo[0].setPass (true, fs, clampf (p.loCut, 10.0f, 1000.0f), 0.707);
        outLo[1].setPass (true, fs, clampf (p.loCut, 10.0f, 1000.0f), 0.707);
        outHi[0].setPass (false, fs, clampf (p.hiCut, 200.0f, (float) fs * 0.45f), 0.707);
        outHi[1].setPass (false, fs, clampf (p.hiCut, 200.0f, (float) fs * 0.45f), 0.707);
        const float eL = clampf (p.echoLms * 0.001f * (float) fs, 1.0f, echoL ? echoL->maxDelay() : 1.0f);
        const float eR = clampf (p.echoRms * 0.001f * (float) fs, 1.0f, echoR ? echoR->maxDelay() : 1.0f);
        const bool echoes = echoL && echoR && (p.echoLms > 0.5f || p.echoRms > 0.5f);

        for (int i = 0; i < n; ++i)
        {
            pre[0].push (inL[i]); pre[1].push (inR[i]);
            float a = pre[0].read (preS), b = pre[1].read (preS);
            for (int k = 0; k < 4; ++k) { a = diff[0][k].process (a, dg); b = diff[1][k].process (b, dg); }

            const float m1 = std::sin (2.0f * kPi * (float) modPh) * modAmp, m2 = std::cos (2.0f * kPi * (float) modPh) * modAmp;
            modPh += p.modRate / fs;
            if (modPh >= 1.0) modPh -= 1.0;

            float y[8], sum = 0.0f;
            for (int k = 0; k < 8; ++k)
            {
                float d = len[k] + (k == 0 ? m1 : (k == 1 ? m2 : 0.0f)) + 2.0f;
                float v = lines[(size_t) k].read (d);
                const float lo = xo[(size_t) k].lp (v), rest = v - lo;
                const float mid = damp[(size_t) k].lp (rest);
                v = lo * gLow[k] + mid * gMid[k] + (rest - mid) * gHi[k];
                y[k] = v;
                sum += v;
            }
            sum *= 0.25f;                                            // Householder: 2/N
            for (int k = 0; k < 8; ++k)
                lines[(size_t) k].push (y[k] - sum + inGain * ((k & 1) ? b : a));

            float l = (y[0] - y[2] + y[4] - y[6]) * p.tail;
            float r = (y[1] + y[3] - y[5] - y[7]) * p.tail;
            if (p.erLevel > 0.0f)
            {
                l += p.erLevel * 0.7f * (pre[0].read (erL) + 0.5f * pre[1].read (erL * 1.3f));
                r += p.erLevel * 0.7f * (pre[1].read (erR) + 0.5f * pre[0].read (erR * 1.3f));
            }
            if (echoes)
            {
                const float el = echoL->read (eL), er = echoR->read (eR);
                echoL->push (l + p.echoFbL * el);
                echoR->push (r + p.echoFbR * er);
                l += el; r += er;
            }
            const float mid = 0.5f * (l + r), side = 0.5f * (l - r) * w;
            l = mid + side; r = mid - side;
            l = outHi[0].process (outLo[0].process (l));
            r = outHi[1].process (outLo[1].process (r));
            outL[i] = l * out;
            outR[i] = r * out;
        }
    }

private:
    double fs = 48000.0, modPh = 0.0;
    DelayLine lines[8];
    Allpass diff[2][4];
    DelayLine pre[2];
    OnePole xo[8], damp[8];
    Biquad outLo[2], outHi[2];
};

} // namespace fxd
} // namespace m32
