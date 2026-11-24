// fxkit/ui/FxGraphics.h - La pantalla de cada efecte (cua de la reverb, repeticions del delay, LFO de la modulació,
// corba d'EQ, corba i reducció de guany de la dinàmica, amplificador, pitch, Combinator...), el color de cada família i
// una unitat del rack. Tot es dibuixa a partir de la configuració que sona (wing::Fx: paràmetres del motor de la M32 o
// NativeCfg) i dels mesuradors de la unitat.
//
// Compartit entre M32Emu i el Console Lab Mixer (fxkit/). Va venir de M32Emu (app/WingFxGraphics.h). Només depèn de
// JUCE, de core/ i de M32LookAndFeel.h (els dos projectes en tenen la mateixa còpia: el busca pel camí d'includes).
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "../../core/WingModel.h"
#include "../../core/ChannelStrip.h"
#include "M32LookAndFeel.h"
#include <cmath>
#include <functional>
#include <memory>

namespace wingfx
{
    struct Look { juce::Colour plate, accent; };

    inline Look lookOf (const std::string& family)
    {
        if (family == "REVERB")  return { juce::Colour (0xff27324a), juce::Colour (0xff74abff) };
        if (family == "DELAY")   return { juce::Colour (0xff24402f), juce::Colour (0xff6fdc9a) };
        if (family == "MOD")     return { juce::Colour (0xff40284a), juce::Colour (0xffd08cff) };
        if (family == "PITCH")   return { juce::Colour (0xff47361f), juce::Colour (0xffffb45a) };
        if (family == "EXCITER") return { juce::Colour (0xff44401f), juce::Colour (0xffffe066) };
        if (family == "SUB")     return { juce::Colour (0xff42252a), juce::Colour (0xffff7a6a) };
        if (family == "AMP")     return { juce::Colour (0xff3d2a1b), juce::Colour (0xffe8a660) };
        if (family == "EQ")      return { juce::Colour (0xff1d3a40), juce::Colour (0xff4fd0e0) };
        if (family == "DYN")     return { juce::Colour (0xff3b3a1f), juce::Colour (0xffd8c53d) };
        if (family == "STRIP")   return { juce::Colour (0xff2a2a36), juce::Colour (0xffb0b8ff) };
        return { juce::Colour (0xff2a2d33), juce::Colour (0xffc9ced6) };
    }

    inline juce::Font font (float h, bool bold = false) { return m32ui::font (h, bold); }

    // Valor d'un paràmetre del motor de la M32 pel nom (per dibuixar); def si no hi és
    inline float realOf (const wing::Fx& fx, const char* name, float def)
    {
        if (fx.type < 0 || fx.type >= m32::FX_NUM_TYPES) return def;
        const auto& ps = m32::fxTypes()[(size_t) fx.type].params;
        for (size_t i = 0; i < ps.size() && i < 64; ++i) if (ps[i].name == name) return fx.real[i];
        return def;
    }

    struct Data
    {
        const wing::Fx* fx = nullptr;
        const wing::FxModel* fm = nullptr;      // nullptr: NONE o desconegut
        std::string mdl;
        float inL = 0, inR = 0, outL = 0, outR = 0, grDb = 0;
        double t = 0.0;                         // temps (s) per a les animacions
        std::array<float, 5> bandLvl {}, bandGr {};   // Combinator: nivell (lineal) i reducció (dB) de cada banda
        int selBand = 0;                              // Combinator: banda triada (0..4)
    };

    // ---- Peces comunes ----------------------------------------------------------------------------------
    inline void grid (juce::Graphics& g, juce::Rectangle<float> r, int nx, int ny)
    {
        g.setColour (juce::Colours::white.withAlpha (0.06f));
        for (int k = 1; k < nx; ++k) g.drawVerticalLine ((int) (r.getX() + r.getWidth() * (float) k / (float) nx), r.getY(), r.getBottom());
        for (int k = 1; k < ny; ++k) g.drawHorizontalLine ((int) (r.getY() + r.getHeight() * (float) k / (float) ny), r.getX(), r.getRight());
    }

    inline void caption (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& t, juce::Colour c)
    {
        g.setColour (c.withAlpha (0.85f));
        g.setFont (font (11.0f, true));
        g.drawText (t, r.removeFromTop (14.0f), juce::Justification::topLeft);
    }

    // Posició d'un mesurador (lineal -> 0..1, de -60 a +6 dB)
    inline float meterPos (float lin) { return juce::jlimit (0.0f, 1.0f, (m32::map::gainToDb (lin) + 60.0f) / 66.0f); }

    inline void vbar (juce::Graphics& g, juce::Rectangle<float> r, float lin)
    {
        g.setColour (juce::Colour (0xff0d0f11));
        g.fillRect (r);
        const float db = m32::map::gainToDb (lin);
        g.setColour (db > 0 ? m32ui::meterClip : db > -9 ? m32ui::meterHot : m32ui::meterOk);
        g.fillRect (r.withTop (r.getBottom() - r.getHeight() * meterPos (lin)));
    }

    // Mesurador estèreo amb títol (IN / OUT)
    inline void stereoMeter (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& title, float l, float rr)
    {
        g.setColour (m32ui::dimText);
        g.setFont (font (9.0f, true));
        g.drawText (title, r.removeFromTop (12.0f), juce::Justification::centred);
        const float w = (r.getWidth() - 2.0f) / 2.0f;
        vbar (g, r.withWidth (w), l);
        vbar (g, r.withX (r.getX() + w + 2.0f).withWidth (w), rr);
    }

    // Reducció de guany: barra de dalt a baix (0..20 dB)
    inline void grBar (juce::Graphics& g, juce::Rectangle<float> r, float grDb, juce::Colour c)
    {
        g.setColour (m32ui::dimText);
        g.setFont (font (9.0f, true));
        g.drawText ("GR", r.removeFromTop (12.0f), juce::Justification::centred);
        g.setColour (juce::Colour (0xff0d0f11));
        g.fillRect (r);
        g.setColour (c);
        g.fillRect (r.withHeight (r.getHeight() * juce::jlimit (0.0f, 1.0f, grDb / 20.0f)));
    }

    // ---- Corbes de freqüència -----------------------------------------------------------------------------
    inline float xOfHz (juce::Rectangle<float> r, double f) { return r.getX() + r.getWidth() * (float) (std::log (f / 20.0) / std::log (1000.0)); }

    inline void freqCurve (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c, double rangeDb, const std::function<double (double)>& db)
    {
        g.setColour (juce::Colours::white.withAlpha (0.06f));
        for (double f : { 100.0, 1000.0, 10000.0 }) g.drawVerticalLine ((int) xOfHz (r, f), r.getY(), r.getBottom());
        g.drawHorizontalLine ((int) r.getCentreY(), r.getX(), r.getRight());
        g.setFont (font (9.0f));
        g.setColour (m32ui::dimText.withAlpha (0.7f));
        g.drawText ("100", juce::Rectangle<float> (xOfHz (r, 100) + 2, r.getBottom() - 11, 30, 10), juce::Justification::left);
        g.drawText ("1k", juce::Rectangle<float> (xOfHz (r, 1000) + 2, r.getBottom() - 11, 30, 10), juce::Justification::left);
        g.drawText ("10k", juce::Rectangle<float> (xOfHz (r, 10000) + 2, r.getBottom() - 11, 30, 10), juce::Justification::left);
        juce::Path p, fill;
        const int N = 160;
        for (int k = 0; k <= N; ++k)
        {
            const double f = 20.0 * std::pow (1000.0, (double) k / N);
            const float x = r.getX() + r.getWidth() * (float) k / (float) N;
            const float y = r.getCentreY() - (float) (juce::jlimit (-rangeDb, rangeDb, db (f)) / rangeDb) * r.getHeight() * 0.45f;
            if (k == 0) { p.startNewSubPath (x, y); fill.startNewSubPath (x, r.getCentreY()); }
            else p.lineTo (x, y);
            fill.lineTo (x, y);
        }
        fill.lineTo (r.getRight(), r.getCentreY());
        fill.closeSubPath();
        g.setColour (c.withAlpha (0.18f));
        g.fillPath (fill);
        g.setColour (c);
        g.strokePath (p, juce::PathStrokeType (2.0f));
    }

    // Resposta (dB) d'una configuració del processador propi
    inline std::function<double (double)> nativeResponse (const wing::NativeCfg& n)
    {
        auto bands = std::make_shared<std::vector<m32::EqBand>>();
        if (n.eqOn)
            for (int k = 0; k < n.nb; ++k)
            {
                const auto& b = n.b[(size_t) k];
                bands->emplace_back();
                bands->back().set (b.type, b.type == m32::map::LCut, 48000.0, b.f, b.g, b.q);
                // la barreja (MIX) escala el guany
                if (std::abs (n.eqMix - 1.0f) > 0.01f) bands->back().set (b.type, false, 48000.0, b.f, b.g * n.eqMix, b.q);
            }
        for (int k = 0; k < n.nd; ++k)
        {
            const auto& d = n.d[(size_t) k];
            bands->emplace_back();
            bands->back().set (m32::map::PEQ, false, 48000.0, d.f, d.g, d.q);
        }
        auto hp = std::make_shared<std::vector<m32::Biquad>>(), lp = std::make_shared<std::vector<m32::Biquad>>();
        for (int k = 0; k < n.hpOrder / 2; ++k) { hp->emplace_back(); hp->back().setPass (true, 48000.0, n.hpF, 0.7071); }
        for (int k = 0; k < n.lpOrder / 2; ++k) { lp->emplace_back(); lp->back().setPass (false, 48000.0, n.lpF, 0.7071); }
        const double out = n.outDb;
        return [bands, hp, lp, out] (double f)
        {
            double db = out;
            for (auto& b : *bands) db += b.magnitudeDb (f, 48000.0);
            for (auto& b : *hp) db += b.magnitudeDb (f, 48000.0);
            for (auto& b : *lp) db += b.magnitudeDb (f, 48000.0);
            return db;
        };
    }

    // GEQ de 31 bandes (i PIA, que fa servir el mateix motor)
    inline double geqResponse (const wing::Fx& fx, double f)
    {
        double sum = realOf (fx, "Master", 0.0f);
        for (int b = 0; b < 31; ++b)
        {
            const double fc = 20.0 * std::pow (2.0, b / 3.0);
            const double oct = std::log2 (f / fc);
            sum += fx.real[(size_t) b] * std::exp (-oct * oct / (2.0 * 0.22 * 0.22));
        }
        return sum;
    }

    // ---- Dinàmica: corba entrada -> sortida ------------------------------------------------------------------
    inline void transferCurve (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c, bool on, const std::function<float (float)>& outDb, float thrDb)
    {
        const float minDb = -60.0f;
        auto xOf = [&] (float db) { return r.getX() + r.getWidth() * (db - minDb) / -minDb; };
        auto yOf = [&] (float db) { return r.getBottom() - r.getHeight() * juce::jlimit (0.0f, 1.0f, (db - minDb) / -minDb); };
        grid (g, r, 6, 6);
        g.setColour (juce::Colours::white.withAlpha (0.15f));
        g.drawLine (r.getX(), r.getBottom(), r.getRight(), r.getY(), 1.0f);
        g.setColour (c.withAlpha (0.35f));
        g.drawVerticalLine ((int) xOf (thrDb), r.getY(), r.getBottom());
        juce::Path p;
        for (int i = 0; i <= 80; ++i)
        {
            const float x = minDb - minDb * (float) i / 80.0f;
            const float y = yOf (on ? outDb (x) : x);
            if (i == 0) p.startNewSubPath (xOf (x), y); else p.lineTo (xOf (x), y);
        }
        g.setColour (on ? c : c.withAlpha (0.35f));
        g.strokePath (p, juce::PathStrokeType (2.0f));
    }

    inline std::function<float (float)> compCurve (float thr, float ratio, float knee, float gain)
    {
        return [=] (float in)
        {
            const float over = in - thr, slope = 1.0f / std::max (1.0f, ratio) - 1.0f;
            float red = over > 0 ? slope * over : 0.0f;
            if (knee > 0 && 2 * std::abs (over) <= knee) red = slope * (over + knee / 2) * (over + knee / 2) / (2 * knee);
            return in + red + gain;
        };
    }

    // ---- Pantalles per família ------------------------------------------------------------------------------
    inline void reverbDisplay (juce::Graphics& g, juce::Rectangle<float> r, const Data& d, juce::Colour c)
    {
        const auto& fx = *d.fx;
        float pre = realOf (fx, "Pre Delay", realOf (fx, "Reverb Delay", 0.0f));
        float decay = realOf (fx, "Decay", 1.5f);
        const bool gated = fx.type == m32::FX_GATE, reverse = fx.type == m32::FX_RVRS;
        if (gated || reverse) decay /= 1000.0f;
        if (fx.type == m32::FX_MODD) { pre = 0; decay = realOf (fx, "Decay", 3.0f) * 0.35f; }
        const float damp = realOf (fx, "Damping", realOf (fx, "Hi Cut", 8000.0f));
        const float span = std::max (0.5f, pre / 1000.0f + (gated || reverse ? decay * 1.6f : decay * 1.4f));
        auto xOf = [&] (float s) { return r.getX() + r.getWidth() * s / span; };
        auto yOf = [&] (float db) { return r.getBottom() - r.getHeight() * juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f); };
        grid (g, r, 8, 4);
        juce::Path main, hi;
        const int N = 200;
        for (int k = 0; k <= N; ++k)
        {
            const float s = span * (float) k / (float) N;
            const float t = s - pre / 1000.0f;
            float db = -60.0f, dbHi = -60.0f;
            if (t >= 0)
            {
                if (gated) db = dbHi = t < decay ? -3.0f - 6.0f * t / decay : -60.0f;
                else if (reverse) db = dbHi = t < decay ? -40.0f + 37.0f * t / decay : -60.0f;
                else
                {
                    const float build = std::min (1.0f, t / 0.03f);
                    db = 20.0f * std::log10 (std::max (1e-4f, build)) - 60.0f * t / std::max (0.05f, decay);
                    const float hiDecay = decay * juce::jlimit (0.2f, 1.0f, damp / 12000.0f);
                    dbHi = 20.0f * std::log10 (std::max (1e-4f, build)) - 60.0f * t / std::max (0.05f, hiDecay);
                }
            }
            const float x = xOf (s);
            if (k == 0) { main.startNewSubPath (x, r.getBottom()); hi.startNewSubPath (x, yOf (dbHi)); }
            main.lineTo (x, yOf (db));
            hi.lineTo (x, yOf (dbHi));
        }
        main.lineTo (r.getRight(), r.getBottom());
        main.closeSubPath();
        g.setColour (c.withAlpha (0.25f));
        g.fillPath (main);
        g.setColour (c);
        g.strokePath (main, juce::PathStrokeType (1.6f));
        g.setColour (juce::Colours::white.withAlpha (0.5f));
        g.strokePath (hi, juce::PathStrokeType (1.0f));
        // primeres reflexions
        g.setColour (c.brighter (0.4f));
        for (int k = 0; k < 7 && ! reverse; ++k)
        {
            const float s = pre / 1000.0f + 0.006f * (float) (k + 1) * (1.0f + 0.3f * (float) (k % 3));
            g.drawVerticalLine ((int) xOf (s), yOf (-12.0f - 4.0f * (float) k), r.getBottom());
        }
        g.setColour (juce::Colours::white.withAlpha (0.85f));
        g.setFont (font (12.0f, true));
        g.drawText ("DECAY " + juce::String (decay, decay < 1.0f ? 2 : 1) + " s   PRE " + juce::String ((int) pre) + " ms",
                    r.reduced (6.0f).removeFromTop (16.0f), juce::Justification::topRight);
    }

    inline void delayDisplay (juce::Graphics& g, juce::Rectangle<float> r, const Data& d, juce::Colour c)
    {
        const auto& fx = *d.fx;
        struct Tap { float ms, gain; int side; };
        std::vector<Tap> taps;
        float time = realOf (fx, "Time", 300.0f);
        auto repeats = [&taps] (float ms, float g0, float fb, int side, bool cross)
        {
            float gg = g0;
            int s = side;
            for (int k = 1; k <= 12 && gg > 0.02f; ++k) { taps.push_back ({ ms * (float) k, gg, s }); gg *= fb; if (cross) s = 1 - s; }
        };
        if (fx.type == m32::FX_DLY)
        {
            const int mode = juce::roundToInt (realOf (fx, "Mode", 0));
            const float off = realOf (fx, "Offset L/R", 0);
            const float fl = realOf (fx, "Feed Left", 30) / 100.0f, fr = realOf (fx, "Feed Right", 30) / 100.0f;
            if (mode == 2) repeats (time, 1.0f, fl, 2, false);
            else
            {
                repeats (time + (off < 0 ? -off : 0.0f), 1.0f, fl, 0, mode == 1);
                repeats (time + (off > 0 ? off : 0.0f), mode == 1 ? 0.0f : 1.0f, fr, 1, false);
            }
        }
        else if (fx.type == m32::FX_4TAP) repeats (time, 1.0f, realOf (fx, "Feedback", 20) / 100.0f, 2, false);
        else repeats (time, 1.0f, realOf (fx, "Feed", 30) / 100.0f, 2, false);
        const float span = std::max (time * 4.5f, 200.0f);
        grid (g, r, 8, 2);
        const float mid = r.getCentreY();
        g.setColour (juce::Colours::white.withAlpha (0.25f));
        g.drawHorizontalLine ((int) mid, r.getX(), r.getRight());
        g.setColour (m32ui::dimText);
        g.setFont (font (10.0f, true));
        g.drawText ("L", r.withWidth (14).withHeight (14), juce::Justification::centred);
        g.drawText ("R", r.withWidth (14).withTrimmedTop (r.getHeight() - 14), juce::Justification::centred);
        // so directe
        g.setColour (juce::Colours::white.withAlpha (0.6f));
        g.fillRect (r.getX() + 1.0f, r.getY() + 4.0f, 3.0f, r.getHeight() - 8.0f);
        for (const auto& t : taps)
        {
            if (t.ms > span) continue;
            const float x = r.getX() + r.getWidth() * t.ms / span;
            const float h = (r.getHeight() * 0.5f - 6.0f) * t.gain;
            g.setColour (c.withAlpha (0.35f + 0.65f * t.gain));
            if (t.side != 1) g.fillRect (x - 2.0f, mid - h, 4.0f, h);
            if (t.side != 0) g.fillRect (x - 2.0f, mid, 4.0f, h);
        }
        g.setColour (juce::Colours::white.withAlpha (0.85f));
        g.setFont (font (12.0f, true));
        g.drawText (juce::String ((int) time) + " ms   " + juce::String (60000.0f / std::max (1.0f, time), 1) + " BPM",
                    r.reduced (6.0f).removeFromTop (16.0f), juce::Justification::topRight);
    }

    inline void modDisplay (juce::Graphics& g, juce::Rectangle<float> r, const Data& d, juce::Colour c)
    {
        const auto& fx = *d.fx;
        grid (g, r, 8, 4);
        if (fx.type == m32::FX_ROTA)                         // altaveu rotatiu: banya i tambor que giren
        {
            const bool fast = realOf (fx, "Slow", 0) > 0.5f;
            const float lo = realOf (fx, "Lo Speed", 0.7f), hi = realOf (fx, "Hi Speed", 6.0f);
            const float sp = fast ? hi : lo;
            for (int k = 0; k < 2; ++k)
            {
                auto cr = r.withWidth (r.getWidth() / 2).translated (r.getWidth() / 2 * (float) k, 0).reduced (10.0f);
                const float rad = std::min (cr.getWidth(), cr.getHeight()) * 0.42f;
                const auto ctr = cr.getCentre();
                g.setColour (juce::Colours::white.withAlpha (0.15f));
                g.drawEllipse (ctr.x - rad, ctr.y - rad, rad * 2, rad * 2, 1.5f);
                const float ang = (float) (d.t * sp * (k == 0 ? 0.9 : 1.1) * 6.2831853);
                g.setColour (c);
                g.drawLine (ctr.x, ctr.y, ctr.x + std::cos (ang) * rad, ctr.y + std::sin (ang) * rad, 4.0f);
                g.setFont (font (10.0f, true));
                g.setColour (m32ui::dimText);
                g.drawText (k == 0 ? "DRUM" : "HORN", cr.removeFromBottom (12.0f), juce::Justification::centred);
            }
            return;
        }
        if (fx.type == m32::FX_DIMC)
        {
            g.setFont (font (16.0f, true));
            for (int k = 0; k < 4; ++k)
            {
                const bool on = realOf (fx, ("Mode " + std::to_string (k + 1)).c_str(), 0) > 0.5f;
                auto b = r.withWidth (r.getWidth() / 4).translated (r.getWidth() / 4 * (float) k, 0).reduced (12.0f, r.getHeight() * 0.3f);
                g.setColour (on ? c : juce::Colour (0xff1a1d22));
                g.fillRoundedRectangle (b, 4.0f);
                g.setColour (on ? juce::Colours::black : m32ui::dimText);
                g.drawText (juce::String (k + 1), b, juce::Justification::centred);
            }
            return;
        }
        // LFO (esquerra i dreta, desfasades), animat
        const float speed = realOf (fx, "Speed", 0.5f);
        const float depth = juce::jlimit (0.05f, 1.0f, realOf (fx, "Depth", realOf (fx, "Depth L", 50.0f)) / 100.0f);
        const float phase = realOf (fx, "Phase", 90.0f) / 360.0f;
        const float wave = realOf (fx, "Wave", 50.0f);
        auto lfo = [&] (double x)
        {
            const double ph = x - std::floor (x);
            if (fx.type == m32::FX_PAN || fx.type == m32::FX_PHAS)
            {
                const double skew = 0.5 + wave / 110.0;
                return ph < skew ? -1.0 + 2.0 * ph / skew : 1.0 - 2.0 * (ph - skew) / (1.0 - skew);
            }
            const double sine = std::sin (ph * 6.2831853), tri = ph < 0.5 ? -1 + 4 * ph : 3 - 4 * ph;
            const double w = juce::jlimit (0.0, 1.0, wave / 100.0);
            return sine * w + tri * (1.0 - w);
        };
        const double window = 2.0;
        for (int side = 0; side < 2; ++side)
        {
            juce::Path p;
            for (int k = 0; k <= 200; ++k)
            {
                const double s = window * k / 200.0;
                const double v = lfo ((d.t + s) * speed + (side ? phase : 0.0));
                const float x = r.getX() + r.getWidth() * (float) k / 200.0f;
                const float y = r.getCentreY() - (float) v * depth * r.getHeight() * 0.42f;
                if (k == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
            }
            g.setColour (side ? c.withAlpha (0.5f) : c);
            g.strokePath (p, juce::PathStrokeType (side ? 1.4f : 2.0f));
        }
        g.setColour (juce::Colours::white.withAlpha (0.85f));
        g.setFont (font (12.0f, true));
        g.drawText (juce::String (speed, 2) + " Hz   " + juce::String ((int) (depth * 100)) + " %", r.reduced (6.0f).removeFromTop (16.0f),
                    juce::Justification::topRight);
    }

    inline void pitchDisplay (juce::Graphics& g, juce::Rectangle<float> r, const Data& d, juce::Colour c)
    {
        const auto& fx = *d.fx;
        if (d.fm == nullptr || fx.type < 0)
        {
            g.setColour (m32ui::dimText);
            g.setFont (font (14.0f, true));
            g.drawText (juce::String::fromUTF8 ("Afinació automàtica: no s'emula (el so passa sense tocar)"), r, juce::Justification::centred);
            return;
        }
        const int voices = fx.type == m32::FX_PIT2 ? 2 : 1;
        for (int v = 0; v < voices; ++v)
        {
            const std::string sfx = voices == 2 ? " " + std::to_string (v + 1) : "";
            const float semi = realOf (fx, ("Semitone" + sfx).c_str(), 0), cent = realOf (fx, ("Cent" + sfx).c_str(), 0);
            auto box = r.withWidth (r.getWidth() / (float) voices).translated (r.getWidth() / (float) voices * (float) v, 0.0f).reduced (8.0f);
            // escala de -12 a +12 semitons
            auto bar = box.removeFromBottom (18.0f);
            g.setColour (juce::Colour (0xff1a1d22));
            g.fillRoundedRectangle (bar, 3.0f);
            const float pos = juce::jlimit (0.0f, 1.0f, (semi + cent / 100.0f + 12.0f) / 24.0f);
            g.setColour (c);
            g.fillRoundedRectangle (bar.withX (bar.getX() + bar.getWidth() * pos - 3.0f).withWidth (6.0f), 2.0f);
            g.setColour (juce::Colours::white.withAlpha (0.3f));
            g.drawVerticalLine ((int) bar.getCentreX(), bar.getY(), bar.getBottom());
            g.setColour (c);
            g.setFont (font (30.0f, true));
            g.drawText ((semi > 0 ? "+" : "") + juce::String ((int) semi) + " st", box.removeFromTop (box.getHeight() * 0.6f), juce::Justification::centredBottom);
            g.setFont (font (16.0f, true));
            g.setColour (c.withAlpha (0.8f));
            g.drawText ((cent >= 0 ? "+" : "") + juce::String ((int) cent) + " cent", box, juce::Justification::centredTop);
        }
    }

    inline void ampDisplay (juce::Graphics& g, juce::Rectangle<float> r, const Data& d, juce::Colour c)
    {
        const auto& fx = *d.fx;
        // reixeta de l'altaveu i el con
        auto cab = r.reduced (6.0f);
        g.setColour (juce::Colour (0xff1c1712));
        g.fillRoundedRectangle (cab, 6.0f);
        g.setColour (juce::Colours::white.withAlpha (0.05f));
        for (float x = cab.getX(); x < cab.getRight(); x += 6.0f) g.drawLine (x, cab.getY(), x + cab.getHeight() * 0.3f, cab.getBottom(), 1.0f);
        const bool native = fx.type == wing::kNativeFx && fx.nat.amp.on;      // (els amplificadors de la WING: etapa pròpia)
        const bool cabOn = native ? fx.nat.amp.cab : realOf (fx, "Cabinet", 1) > 0.5f;
        const float rad = std::min (cab.getWidth() * 0.2f, cab.getHeight() * 0.4f);
        for (int k = 0; k < 2; ++k)
        {
            const float cx = cab.getX() + cab.getWidth() * (k == 0 ? 0.3f : 0.7f), cy = cab.getCentreY();
            g.setColour (cabOn ? juce::Colour (0xff2b241d) : juce::Colour (0xff17140f));
            g.fillEllipse (cx - rad, cy - rad, rad * 2, rad * 2);
            g.setColour (juce::Colours::black.withAlpha (0.6f));
            g.drawEllipse (cx - rad, cy - rad, rad * 2, rad * 2, 2.0f);
            const float pulse = juce::jlimit (0.0f, 1.0f, std::max (d.outL, d.outR) * 2.0f);
            g.setColour (c.withAlpha (0.25f + 0.5f * pulse));
            g.fillEllipse (cx - rad * 0.25f, cy - rad * 0.25f, rad * 0.5f, rad * 0.5f);
        }
        // el "drive": un llum que s'encén amb el guany
        const float drive = (native ? fx.nat.amp.drive : realOf (fx, "Drive", 5)) / 10.0f;
        auto lamp = juce::Rectangle<float> (cab.getRight() - 30.0f, cab.getY() + 10.0f, 16.0f, 16.0f);
        g.setColour (juce::Colour (0xffff4a2a).withAlpha (0.2f + 0.8f * drive));
        g.fillEllipse (lamp.getX(), lamp.getY(), lamp.getWidth(), lamp.getHeight());
        g.setColour (juce::Colours::white.withAlpha (0.8f));
        g.setFont (font (11.0f, true));
        g.drawText (cabOn ? "CAB ON" : "CAB OFF", cab.reduced (8.0f).removeFromBottom (14.0f), juce::Justification::bottomLeft);
    }

    // EQ: corba de resposta segons el model
    inline void eqDisplay (juce::Graphics& g, juce::Rectangle<float> r, const Data& d, juce::Colour c)
    {
        const auto& fx = *d.fx;
        if (fx.type == wing::kNativeFx) { freqCurve (g, r, c, 18.0, nativeResponse (fx.nat)); return; }
        if (fx.type == m32::FX_GEQ) { freqCurve (g, r, c, 15.0, [&fx] (double f) { return geqResponse (fx, f); }); return; }
        if (fx.type == m32::FX_P1A)                         // Pulsar: prestatges de greus i campana d'aguts
        {
            static const float lf[4] = { 20, 30, 60, 100 }, hf[7] = { 3000, 4000, 5000, 8000, 10000, 12000, 16000 }, af[3] = { 5000, 10000, 20000 };
            auto bands = std::make_shared<std::vector<m32::EqBand>> (4);
            const int li = juce::jlimit (0, 3, juce::roundToInt (realOf (fx, "Lo Freq", 1))), hi = juce::jlimit (0, 6, juce::roundToInt (realOf (fx, "Hi Freq", 4)));
            const int ai = juce::jlimit (0, 2, juce::roundToInt (realOf (fx, "Atten Freq", 2)));
            (*bands)[0].set (m32::map::LShv, false, 48000, lf[li], realOf (fx, "Lo Boost", 0) * 1.4, 0.6);
            (*bands)[1].set (m32::map::PEQ, false, 48000, lf[li] * 2.5, -realOf (fx, "Lo Atten", 0) * 1.2, 0.8);
            (*bands)[2].set (m32::map::PEQ, false, 48000, hf[hi], realOf (fx, "Hi Boost", 0) * 1.6, 0.4 + realOf (fx, "Hi Width", 5) * 0.15);
            (*bands)[3].set (m32::map::HShv, false, 48000, af[ai], -realOf (fx, "Hi Atten", 0) * 1.6, 0.7);
            const float gain = realOf (fx, "Gain", 0);
            freqCurve (g, r, c, 18.0, [bands, gain] (double f) { double db = gain; for (auto& b : *bands) db += b.magnitudeDb (f, 48000.0); return db; });
            return;
        }
        freqCurve (g, r, c, 18.0, [] (double) { return 0.0; });
    }

    // Excitadors i subgreus: on actuen (la part de l'espectre que realcen)
    inline void exciterDisplay (juce::Graphics& g, juce::Rectangle<float> r, const Data& d, juce::Colour c)
    {
        const auto& fx = *d.fx;
        std::function<double (double)> fn;
        if (fx.type == m32::FX_EXC)
        {
            const double tune = realOf (fx, "Tune", 5000), amt = realOf (fx, "Harmonics", 30) * realOf (fx, "Mix", 50) / 600.0;
            fn = [tune, amt] (double f) { return amt * 0.5 * (1.0 + std::tanh (std::log2 (f / tune) * 2.0)); };
        }
        else if (fx.type == m32::FX_ENH)
        {
            const double b = realOf (fx, "Bass Gain", 0) / 8.0, m = realOf (fx, "Mid Gain", 0) / 8.0, h = realOf (fx, "Hi Gain", 0) / 8.0;
            fn = [b, m, h] (double f)
            {
                const double lb = std::log2 (f / 80.0), lm = std::log2 (f / 1000.0), lh = std::log2 (f / 8000.0);
                return b * std::exp (-lb * lb) + m * std::exp (-lm * lm * 0.5) + h * std::exp (-lh * lh);
            };
        }
        else if (fx.type == m32::FX_SUB)
        {
            const double o1 = realOf (fx, "Octave -1 A", 50) / 10.0, o2 = realOf (fx, "Octave -2 A", 0) / 10.0;
            fn = [o1, o2] (double f) { const double a = std::log2 (f / 50.0), b = std::log2 (f / 30.0); return o1 * std::exp (-a * a * 2) + o2 * std::exp (-b * b * 2); };
        }
        else                                                 // màquina de cinta / escalfor
        {
            const double lo = realOf (fx, "Lo Gain", 0), hi = realOf (fx, "Hi Gain", 0), drv = realOf (fx, "Drive", 0) / 25.0;
            fn = [lo, hi, drv] (double f)
            {
                const double a = std::log2 (f / 80.0);
                return lo * std::exp (-a * a) + hi * 0.5 * (1.0 + std::tanh (std::log2 (f / 8000.0) * 2.0)) + drv * 0.5 * (1.0 + std::tanh (std::log2 (f / 2000.0)));
            };
        }
        freqCurve (g, r, c, 12.0, fn);
    }

    inline void dynDisplay (juce::Graphics& g, juce::Rectangle<float> r, const Data& d, juce::Colour c)
    {
        const auto& fx = *d.fx;
        auto meters = r.removeFromRight (34.0f);
        grBar (g, meters.reduced (6.0f, 2.0f), d.grDb, c);
        r.removeFromRight (6.0f);
        auto curve = r.withSizeKeepingCentre (std::min (r.getWidth(), r.getHeight()), std::min (r.getWidth(), r.getHeight()));
        if (fx.type == wing::kNativeFx)
        {
            const auto& n = fx.nat;
            if (n.limOn && ! n.compOn) transferCurve (g, curve, c, true, compCurve (n.lCeil - n.lIn, 50, 0, n.lIn), n.lCeil - n.lIn);
            else transferCurve (g, curve, c, n.compOn, compCurve (n.cThr, n.cRatio, n.cKnee * 6.0f, n.cGain), n.cThr);
            return;
        }
        if (fx.type == m32::FX_LIM)
        {
            const float in = realOf (fx, "Input Gain", 0), out = realOf (fx, "Out Gain", 0);
            transferCurve (g, curve, c, true, compCurve (out - in, 50, realOf (fx, "Knee", 2), in), out - in);
            return;
        }
        if (fx.type == m32::FX_CMB)
        {
            static const float ratios[14] = { 1.1f, 1.2f, 1.3f, 1.5f, 1.7f, 2, 2.5f, 3, 3.5f, 4, 5, 7, 10, 50 };
            const float ratio = ratios[juce::jlimit (0, 13, juce::roundToInt (realOf (fx, "Ratio", 6)))];
            const float thr = realOf (fx, "Threshold", -10);
            transferCurve (g, curve, c, true, compCurve (thr, ratio, 3, realOf (fx, "Gain", 0)), thr);
            return;
        }
        // de-esser i altres: la zona on actua
        freqCurve (g, r, c, 12.0, [&fx] (double f)
        {
            const double amt = (realOf (fx, "Hi Band L", 0) + realOf (fx, "Lo Band L", 0) * 0.5) / 5.0;
            const double a = std::log2 (f / 7000.0);
            return -amt * std::exp (-a * a);
        });
    }

    // C5-Combinator: l'espectre partit en 5 bandes. A cada banda: el nivell que hi entra (de baix a dalt), la
    // reducció de guany (de dalt a baix), el llindar (línia), i si és en BYPASS o en SOLO.
    inline juce::Colour bandColour (int b)
    {
        static const uint32_t c[5] = { 0xffff6a5a, 0xffffb347, 0xfff4e04d, 0xff6fdc9a, 0xff6fb4ff };
        return juce::Colour (c[juce::jlimit (0, 4, b)]);
    }
    // Banda que hi ha a la x (per clicar a la pantalla)
    inline int combinatorBandAt (juce::Rectangle<float> r, const wing::CmbCfg& c, float x)
    {
        const auto xo = wing::cmbCrossovers (c.bWidth);
        for (int k = 0; k < 4; ++k) if (x < xOfHz (r, xo[(size_t) k])) return k;
        return 4;
    }
    inline juce::Rectangle<float> combinatorArea (juce::Rectangle<float> display)
    {
        auto in = display.reduced (10.0f, 8.0f);
        in.removeFromRight (62.0f);
        return in;
    }

    inline void combinatorDisplay (juce::Graphics& g, juce::Rectangle<float> r, const Data& d)
    {
        const auto& c = d.fx->cmb;
        const auto xo = wing::cmbCrossovers (c.bWidth);
        const float minDb = -60.0f;
        auto yOf = [&] (float db) { return r.getBottom() - 14.0f - (r.getHeight() - 30.0f) * juce::jlimit (0.0f, 1.0f, (db - minDb) / -minDb); };
        float edges[6] = { r.getX(), 0, 0, 0, 0, r.getRight() };
        for (int k = 0; k < 4; ++k) edges[k + 1] = xOfHz (r, xo[(size_t) k]);
        // escala de dB
        g.setFont (font (9.0f));
        for (float db : { -48.0f, -36.0f, -24.0f, -12.0f, 0.0f })
        {
            g.setColour (juce::Colours::white.withAlpha (0.06f));
            g.drawHorizontalLine ((int) yOf (db), r.getX(), r.getRight());
            g.setColour (m32ui::dimText.withAlpha (0.6f));
            g.drawText (juce::String ((int) db), juce::Rectangle<float> (r.getX() + 2, yOf (db) - 10, 30, 10), juce::Justification::left);
        }
        for (int b = 0; b < 5; ++b)
        {
            auto band = juce::Rectangle<float> (edges[b], r.getY(), edges[b + 1] - edges[b], r.getHeight()).reduced (1.5f, 0.0f);
            const auto col = bandColour (b);
            const bool byp = c.bByp[(size_t) b], muted = c.solo != 0 && c.solo != b + 1, solo = c.solo == b + 1;
            // fons de la banda (com un passa-banda)
            g.setColour (col.withAlpha (muted ? 0.03f : (b == d.selBand ? 0.16f : 0.08f)));
            g.fillRoundedRectangle (band.withTrimmedTop (16.0f).withTrimmedBottom (14.0f), 4.0f);
            if (b == d.selBand)
            {
                g.setColour (col);
                g.drawRoundedRectangle (band.withTrimmedTop (16.0f).withTrimmedBottom (14.0f), 4.0f, 1.5f);
            }
            // nivell que entra a la banda
            const float lv = m32::map::gainToDb (std::max (1e-6f, d.bandLvl[(size_t) b]));
            auto bars = band.withSizeKeepingCentre (std::min (34.0f, band.getWidth() * 0.5f), band.getHeight());
            auto lvBar = bars.removeFromLeft (bars.getWidth() * 0.5f).reduced (2.0f, 0.0f);
            g.setColour (col.withAlpha (muted ? 0.15f : 0.55f));
            g.fillRect (juce::Rectangle<float> (lvBar.getX(), yOf (lv), lvBar.getWidth(), std::max (0.0f, yOf (minDb) - yOf (lv))));
            // reducció de guany, de dalt a baix (0..-24 dB)
            const float grv = byp ? 0.0f : d.bandGr[(size_t) b];
            auto grBox = bars.reduced (2.0f, 0.0f).withTop (yOf (0.0f)).withBottom (yOf (0.0f) + (yOf (minDb) - yOf (0.0f)) * 0.5f);
            g.setColour (juce::Colour (0xff0d0f11));
            g.fillRect (grBox);
            g.setColour (juce::Colour (0xffffc23a));
            g.fillRect (grBox.withHeight (grBox.getHeight() * juce::jlimit (0.0f, 1.0f, grv / 24.0f)));
            // llindar de la banda
            const float thr = c.thr + c.bThr[(size_t) b];
            g.setColour (byp ? m32ui::dimText.withAlpha (0.4f) : col);
            g.drawLine (band.getX() + 3.0f, yOf (thr), band.getRight() - 3.0f, yOf (thr), 1.5f);
            // títol: número, i BYPASS / SOLO / reducció
            g.setFont (font (12.0f, true));
            g.setColour (muted ? m32ui::dimText.withAlpha (0.5f) : col);
            g.drawText (juce::String (b + 1), band.removeFromTop (16.0f), juce::Justification::centred);
            g.setFont (font (10.0f, true));
            const juce::String state = solo ? juce::String ("SOLO") : byp ? juce::String ("BYPASS") : (grv > 0.05f ? "-" + juce::String (grv, 1) + " dB" : juce::String());
            g.setColour (solo ? juce::Colour (0xffd8c53d) : byp ? m32ui::dimText : juce::Colours::white.withAlpha (0.85f));
            g.drawText (state, band.removeFromBottom (14.0f), juce::Justification::centred);
        }
        // límits entre bandes (freqüències)
        g.setFont (font (9.0f, true));
        for (int k = 0; k < 4; ++k)
        {
            const float x = edges[k + 1];
            g.setColour (juce::Colours::white.withAlpha (0.35f));
            g.drawVerticalLine ((int) x, r.getY() + 16.0f, r.getBottom() - 14.0f);
            const float f = xo[(size_t) k];
            g.setColour (juce::Colours::white.withAlpha (0.7f));
            g.drawText (f >= 1000.0f ? juce::String (f / 1000.0f, 1) + "k" : juce::String ((int) f), juce::Rectangle<float> (x - 20.0f, r.getBottom() - 26.0f, 40.0f, 10.0f),
                        juce::Justification::centred);
        }
        g.setColour (juce::Colours::white.withAlpha (0.85f));
        g.setFont (font (11.0f, true));
        g.drawText ("THR " + juce::String (c.thr, 1) + " dB   RATIO " + juce::String (c.ratio, 1) + ":1   " + (c.steep ? "48" : "12") + " dB/oct" + (c.sbcOn ? "   SBC" : ""),
                    r.withHeight (14.0f).withTrimmedLeft (r.getWidth() * 0.45f), juce::Justification::topRight);
    }

    // Channel strip: gate, EQ i compressor en petit
    inline void stripDisplay (juce::Graphics& g, juce::Rectangle<float> r, const Data& d, juce::Colour c)
    {
        const auto& n = d.fx->nat;
        const float w = (r.getWidth() - 16.0f) / 4.0f;
        auto gateR = r.removeFromLeft (w).reduced (2.0f);
        r.removeFromLeft (8.0f);
        auto eqR = r.removeFromLeft (w * 2.0f).reduced (2.0f);
        r.removeFromLeft (8.0f);
        auto compR = r.reduced (2.0f);
        caption (g, gateR, "GATE", n.gateOn ? m32ui::gate : m32ui::dimText);
        caption (g, eqR, "EQ", n.eqOn ? m32ui::eq : m32ui::dimText);
        caption (g, compR, n.limOn && ! n.compOn ? "LIMIT" : "COMP", (n.compOn || n.limOn) ? m32ui::dyn : m32ui::dimText);
        gateR.removeFromTop (14.0f); eqR.removeFromTop (14.0f); compR.removeFromTop (14.0f);
        const float gThr = n.gThr, gRange = n.gRange;
        transferCurve (g, gateR.withSizeKeepingCentre (std::min (gateR.getWidth(), gateR.getHeight()), std::min (gateR.getWidth(), gateR.getHeight())),
                       m32ui::gate, n.gateOn, [gThr, gRange] (float in) { return in >= gThr ? in : in - gRange; }, gThr);
        freqCurve (g, eqR, n.eqOn ? m32ui::eq : m32ui::dimText, 18.0, nativeResponse (n));
        auto cr = compR.withSizeKeepingCentre (std::min (compR.getWidth(), compR.getHeight()), std::min (compR.getWidth(), compR.getHeight()));
        if (n.limOn && ! n.compOn) transferCurve (g, cr, m32ui::dyn, true, compCurve (n.lCeil - n.lIn, 50, 0, n.lIn), n.lCeil - n.lIn);
        else transferCurve (g, cr, m32ui::dyn, n.compOn, compCurve (n.cThr, n.cRatio, n.cKnee * 6.0f, n.cGain), n.cThr);
        juce::ignoreUnused (c);
    }

    // La pantalla de l'efecte (tria segons la família)
    inline void display (juce::Graphics& g, juce::Rectangle<float> r, const Data& d)
    {
        g.setColour (juce::Colour (0xff07090b));
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (juce::Colours::black);
        g.drawRoundedRectangle (r, 6.0f, 2.0f);
        auto in = r.reduced (10.0f, 8.0f);
        if (d.fx == nullptr || d.fm == nullptr)
        {
            g.setColour (m32ui::dimText);
            g.setFont (font (16.0f, true));
            g.drawText (d.mdl == "NONE" || d.mdl.empty() ? juce::String ("SENSE EFECTE") : juce::String (d.mdl) + "  (desconegut)", in, juce::Justification::centred);
            return;
        }
        const std::string fam = d.fm->family;
        const auto look = lookOf (fam);
        // mesuradors d'entrada i sortida a la dreta
        auto meters = in.removeFromRight (52.0f);
        stereoMeter (g, meters.removeFromLeft (24.0f), "IN", d.inL, d.inR);
        meters.removeFromLeft (4.0f);
        stereoMeter (g, meters, "OUT", d.outL, d.outR);
        in.removeFromRight (10.0f);
        if (d.fx->type < 0)
        {
            if (fam == "PITCH") { pitchDisplay (g, in, d, look.accent); return; }
            g.setColour (m32ui::dimText);
            g.setFont (font (14.0f, true));
            g.drawText (juce::String::fromUTF8 (d.mdl == "EXT" ? "Insert extern: a l'emulador no fa res (el so passa)" : "Aquest model no s'emula: el so passa sense tocar"),
                        in, juce::Justification::centred);
            return;
        }
        if (d.fx->type == wing::kCombinatorFx) { combinatorDisplay (g, in, d); return; }
        if (fam == "REVERB")        reverbDisplay (g, in, d, look.accent);
        else if (fam == "DELAY")    delayDisplay (g, in, d, look.accent);
        else if (fam == "MOD")      { if (d.fx->type == m32::FX_FILT || d.fx->type == m32::FX_IMG) eqDisplay (g, in, d, look.accent); else modDisplay (g, in, d, look.accent); }
        else if (fam == "PITCH")    pitchDisplay (g, in, d, look.accent);
        else if (fam == "AMP")      { if (d.fx->type == wing::kNativeFx && ! d.fx->nat.amp.on) eqDisplay (g, in, d, look.accent); else ampDisplay (g, in, d, look.accent); }
        else if (fam == "EQ")       eqDisplay (g, in, d, look.accent);
        else if (fam == "DYN")      dynDisplay (g, in, d, look.accent);
        else if (fam == "STRIP")    stripDisplay (g, in, d, look.accent);
        else if (fam == "EXCITER" || fam == "SUB") exciterDisplay (g, in, d, look.accent);
        else                        eqDisplay (g, in, d, look.accent);          // Speaker Manager, Triple DEQ
    }

    // Una unitat del rack (llista de l'esquerra)
    inline void rackUnit (juce::Graphics& g, juce::Rectangle<float> r, int slot, const std::string& mdl, const wing::FxModel* fm,
                          bool selected, bool emulated, const juce::String& where, float out)
    {
        const auto look = lookOf (fm ? fm->family : "");
        const bool empty = mdl == "NONE" || mdl.empty();
        juce::ColourGradient grad (empty ? juce::Colour (0xff1b1e22) : look.plate.brighter (0.12f), r.getX(), r.getY(),
                                   empty ? juce::Colour (0xff15171a) : look.plate.darker (0.3f), r.getX(), r.getBottom(), false);
        g.setGradientFill (grad);
        g.fillRoundedRectangle (r, 3.0f);
        g.setColour (selected ? look.accent : juce::Colours::black.withAlpha (0.6f));
        g.drawRoundedRectangle (r.reduced (0.5f), 3.0f, selected ? 2.0f : 1.0f);
        // "cargols" del rack
        g.setColour (juce::Colours::white.withAlpha (0.18f));
        for (float y : { r.getY() + 5.0f, r.getBottom() - 9.0f }) g.fillEllipse (r.getX() + 4.0f, y, 4.0f, 4.0f);
        auto t = r.reduced (14.0f, 2.0f);
        g.setColour (juce::Colours::white.withAlpha (0.6f));
        g.setFont (font (10.0f, true));
        g.drawText ((slot < 8 ? "PREMIUM " : "STD ") + juce::String (slot + 1), t.removeFromLeft (64.0f), juce::Justification::centredLeft);
        auto meter = t.removeFromRight (6.0f).reduced (0.0f, 2.0f);
        vbar (g, meter, out);
        t.removeFromRight (4.0f);
        g.setColour (empty ? m32ui::dimText : (emulated ? juce::Colours::white : juce::Colours::white.withAlpha (0.55f)));
        g.setFont (font (12.0f, true));
        auto top = t.removeFromTop (t.getHeight() * 0.58f);
        g.drawText (empty ? juce::String ("---") : juce::String (fm ? fm->name : mdl), top, juce::Justification::centredLeft, true);
        g.setColour (empty ? m32ui::dimText.withAlpha (0.5f) : look.accent.withAlpha (0.9f));
        g.setFont (font (9.5f));
        g.drawText (where.isEmpty() ? (empty ? juce::String() : juce::String ("no inserit")) : where, t, juce::Justification::centredLeft, true);
    }
}
