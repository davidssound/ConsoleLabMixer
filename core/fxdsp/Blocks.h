// Blocks.h - Peces petites que fan servir els efectes de la M32 (FxProcessor): línia de retard, filtre d'un pol,
// LFO, seguidor d'envolupant, difusor, compressor, veu de modulació i veu de pitch.
#pragma once
#include "../ChannelStrip.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdint>
#include <vector>

namespace m32 {
namespace fxd {

constexpr float kPi = 3.14159265358979f;
inline float clampf (float x, float a, float b) { return x < a ? a : (x > b ? b : x); }
inline float dbg (float db) { return std::pow (10.0f, db / 20.0f); }
inline float coefMs (float ms, double fs) { return ms <= 0.0f ? 0.0f : (float) std::exp (-1.0 / (ms * 0.001 * fs)); }

// Línia de retard circular (mida potència de 2), lectura fraccional
struct DelayLine
{
    std::vector<float> buf;
    size_t mask = 0, w = 0;
    void allocate (size_t minSize)
    {
        size_t n = 16;
        while (n < minSize + 4) n <<= 1;
        buf.assign (n, 0.0f);
        mask = n - 1; w = 0;
    }
    void clear() { std::fill (buf.begin(), buf.end(), 0.0f); }
    float maxDelay() const { return (float) buf.size() - 4.0f; }
    inline void push (float x) { buf[w] = x; w = (w + 1) & mask; }
    // d = mostres enrere des de l'últim valor entrat (0 = l'últim)
    inline float read (float d) const
    {
        d = clampf (d, 0.0f, maxDelay());
        const size_t di = (size_t) d;
        const float fr = d - (float) di;
        const float s0 = buf[(w - 1 - di) & mask], s1 = buf[(w - 2 - di) & mask];
        return s0 + (s1 - s0) * fr;
    }
};

struct OnePole
{
    float c = 0.0f, z = 0.0f;
    void set (float hz, double fs) { c = (float) std::exp (-2.0 * kPi * clampf (hz, 1.0f, (float) fs * 0.49f) / fs); }
    inline float lp (float x) { z = x + c * (z - x); return z; }
    inline float hp (float x) { return x - lp (x); }
    void reset() { z = 0.0f; }
};

struct Lfo
{
    double ph = 0.0;
    // wave: 0 sinus, 1 triangle, 2 serra amunt, 3 serra avall, 4 rampa, 5 quadrada, 6 aleatòria
    inline float next (double hz, double fs, int wave = 0, float offset = 0.0f)
    {
        ph += hz / fs;
        if (ph >= 1.0) { ph -= 1.0; rnd = (float) ((seed = seed * 1664525u + 1013904223u) >> 8) / 16777216.0f * 2.0f - 1.0f; }
        return at (ph + offset, wave);
    }
    inline float at (double p, int wave) const
    {
        p -= std::floor (p);
        switch (wave)
        {
            case 1:  return (float) (p < 0.5 ? 4.0 * p - 1.0 : 3.0 - 4.0 * p);
            case 2:  return (float) (2.0 * p - 1.0);
            case 3:  return (float) (1.0 - 2.0 * p);
            case 4:  return (float) (p < 0.5 ? 4.0 * p - 1.0 : 1.0);
            case 5:  return p < 0.5 ? 1.0f : -1.0f;
            case 6:  return rnd;
            default: return (float) std::sin (2.0 * kPi * p);
        }
    }
    uint32_t seed = 12345u;
    float rnd = 0.0f;
};

struct Env      // seguidor d'envolupant
{
    float v = 0.0f;
    inline float process (float x, float att, float rel) { x = std::abs (x); v = x + (x > v ? att : rel) * (v - x); return v; }
    // Amb HOLD: després d'un pic, l'envolupant es queda quieta holdSamples abans de baixar
    int held = 0;
    inline float processHold (float x, float att, float rel, int holdSamples)
    {
        x = std::abs (x);
        if (x > v) { v = x + att * (v - x); held = holdSamples; }
        else if (held > 0) --held;
        else v = x + rel * (v - x);
        return v;
    }
};

struct Allpass  // difusor de Schroeder
{
    DelayLine d;
    int len = 1;
    inline float process (float x, float g)
    {
        const float v = d.read ((float) (len - 1));
        const float w = x + g * v;
        d.push (w);
        return v - g * w;
    }
};

// Compressor senzill (detector de pic, guany en dB suavitzat)
struct Comp
{
    float grDb = 0.0f;
    inline float gainFor (float level, float thrDb, float ratio, float kneeDb, float att, float rel)
    {
        const float lv = 20.0f * std::log10 (std::max (level, 1e-9f));
        float over = lv - thrDb, target = 0.0f;
        if (kneeDb > 0.0f && over > -kneeDb * 0.5f && over < kneeDb * 0.5f)
        {
            const float k = over + kneeDb * 0.5f;
            target = -(1.0f - 1.0f / ratio) * k * k / (2.0f * kneeDb);
        }
        else if (over > 0.0f) target = -(1.0f - 1.0f / ratio) * over;
        grDb = target + (target < grDb ? att : rel) * (grDb - target);
        return dbg (grDb);
    }
};

// ------------------------------------------------------------------------------------------------
// Retard modulat (chorus / flanger), un per canal
struct ModVoice
{
    DelayLine d;
    float fb = 0.0f;
    Biquad fbLo, fbHi;
    inline float process (float x, float delaySamples, float feedback)
    {
        const float y = d.read (std::max (1.0f, delaySamples));
        float f = y * feedback;
        f = fbHi.process (fbLo.process (f));
        d.push (x + f);
        return y;
    }
};

// Desplaçament de to granular (dues lectures que s'encreuen)
struct PitchVoice
{
    DelayLine d;
    double ph = 0.0;
    inline float process (float x, float ratio, float baseDelay, float window)
    {
        d.push (x);
        ph += (1.0 - ratio) / window;
        ph -= std::floor (ph);
        const double p2 = ph + 0.5 - std::floor (ph + 0.5);
        const float g1 = (float) std::sin (kPi * ph), g2 = (float) std::sin (kPi * p2);
        return d.read (baseDelay + (float) ph * window) * g1 * g1 + d.read (baseDelay + (float) p2 * window) * g2 * g2;
    }
};

} // namespace fxd
} // namespace m32
