// WingLook.h - L'aspecte de la WING a Console Lab: colors, fader (corba de la WING), caixes amb títol de color,
// mesuradors i escala del fader. El fan servir la vista de la WING (WingView.cpp) i el Console Lab Mixer.
#pragma once
#include <atomic>
#include "Graphs.h"                                       // m32ui: colors, font, fmt, Knob, EqGraph, DynGraph
#include "M32Map.h"

namespace wingui
{
    using namespace m32ui;
    using namespace m32ui::fmt;

    inline const juce::Colour wingAccent { 0xffe0562b };     // el taronja de la WING
    inline const juce::Colour busCol     { 0xff8f6bd8 };
    inline const juce::Colour mainCol    { 0xffd8d8d8 };
    inline const juce::Colour mtxCol     { 0xff3fbfb0 };
    inline const juce::Colour dcaCol     { 0xffd8c53d };


    // Fader de la WING: -144 = -inf, fins a +10 dB, amb la corba de 4 trams de les taules Behringer/Midas
    inline float dbToPos (double db) { return db <= -143.0 ? 0.0f : m32::map::dbToFader ((float) db); }
    inline double posToDb (double pos) { return pos <= 0.0005 ? -144.0 : (double) m32::map::faderToDb ((float) pos); }
    inline juce::String dbText (double db) { return db <= -143.0 ? juce::String ("-oo") : fmtDb ((float) db); }

    inline void drawBox (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& title, juce::Colour col)
    {
        g.setColour (panel);
        g.fillRoundedRectangle (r.toFloat(), 6.0f);
        g.setColour (panelEdge);
        g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 6.0f, 1.0f);
        g.setColour (col);
        g.fillRoundedRectangle (r.toFloat().removeFromTop (3.0f), 1.5f);
        const auto t = r.reduced (8, 5).removeFromTop (16);
        if (! g.clipRegionIntersects (t)) return;     // (el text costa encara que no es vegi)
        g.setFont (font (12.0f, true));
        g.drawText (title, t, juce::Justification::centredLeft);
    }

    inline void drawMeterBar (juce::Graphics& g, juce::Rectangle<float> bar, float lin, bool muted)
    {
        g.setColour (graphBg);
        g.fillRect (bar);
        const float db = m32::map::gainToDb (lin);
        g.setColour (muted ? mute.withAlpha (0.6f) : (db > 0 ? meterClip : db > -9 ? meterHot : meterOk));
        g.fillRect (bar.withTop (bar.getBottom() - bar.getHeight() * meterPos (lin)));
    }

    // Mesurador d'un canal o bus: una barra (mono) o dues (L i R) si és estèreo
    inline void drawMeterPair (juce::Graphics& g, juce::Rectangle<float> area, float l, float r, bool stereo, bool muted)
    {
        if (! stereo) { drawMeterBar (g, area, std::max (l, r), muted); return; }
        const float w = (area.getWidth() - 1.0f) * 0.5f;
        drawMeterBar (g, area.withWidth (w), l, muted);
        drawMeterBar (g, area.withTrimmedLeft (w + 1.0f), r, muted);
    }

    // Mesurador al costat d'un fader: va del -∞ al 0 dB del fader, amb la mateixa escala (un senyal a -10 dBFS arriba a la
    // marca de -10; a 0 dBFS, a la de 0). Per sobre del 0, el pilot de saturació: vermell si passa de 0 dBFS.
    // area: l'amplada (i on és) del mesurador; l'alçada la diu el fader (que ha de ser del mateix component pare).
    inline void drawFaderMeter (juce::Graphics& g, juce::Rectangle<float> area, const juce::Slider& fader, float l, float r, bool stereo, bool muted)
    {
        const float y0 = (float) fader.getY();
        const float top = y0 + (float) fader.getPositionOfValue (dbToPos (0.0)), bottom = y0 + (float) fader.getPositionOfValue (0.0);
        if (bottom - top < 4.0f) return;
        const auto span = area.withTop (top).withBottom (bottom);
        auto bar = [&] (juce::Rectangle<float> b, float lin)
        {
            g.setColour (graphBg);
            g.fillRect (b);
            const float db = m32::map::gainToDb (lin);
            if (db <= -90.0f) return;
            const float y = y0 + (float) fader.getPositionOfValue (dbToPos (std::min (0.0f, db)));
            g.setColour (muted ? mute.withAlpha (0.6f) : (db > 0 ? meterClip : db > -9 ? meterHot : meterOk));
            g.fillRect (b.withTop (juce::jlimit (top, bottom, y)));
        };
        const auto led = area.withBottom (top - 3.0f).withTop (top - 9.0f);
        g.setColour (std::max (l, r) > 1.0f ? meterClip : graphBg);
        g.fillRect (led);
        if (! stereo) { bar (span, std::max (l, r)); return; }
        const float w = (span.getWidth() - 1.0f) * 0.5f;
        bar (span.withWidth (w), l);
        bar (span.withTrimmedLeft (w + 1.0f), r);
    }

    // Barra de reducció de guany (de dalt cap avall): 0 a dalt, 'rangeDb' a baix. 'gr' = 1 - guany
    inline void drawGrBar (juce::Graphics& g, juce::Rectangle<float> bar, float gr, juce::Colour col, float rangeDb = 30.0f)
    {
        g.setColour (graphBg);
        g.fillRect (bar);
        const float db = -m32::map::gainToDb (std::max (1.0e-6f, 1.0f - gr));
        if (db > 0.05f)
        {
            g.setColour (col);
            g.fillRect (bar.withHeight (bar.getHeight() * juce::jlimit (0.0f, 1.0f, db / rangeDb)));
        }
    }

    // Escala de dB al costat d'un fader vertical (com les marques de la taula), a l'esquerra de la guia
    inline void drawFaderScale (juce::Graphics& g, const juce::Slider& fader)
    {
        const auto b = fader.getBounds();
        if (! g.clipRegionIntersects (b)) return;     // (el text costa encara que no es vegi: JUCE no mira el retall)
        const float cx = (float) b.getCentreX();
        g.setFont (font (8.5f));
        for (double db : { 10.0, 5.0, 0.0, -5.0, -10.0, -20.0, -30.0, -40.0, -60.0, -144.0 })
        {
            const float y = (float) b.getY() + (float) fader.getPositionOfValue (dbToPos (db));
            const bool zero = db == 0.0;
            g.setColour (zero ? text.withAlpha (0.8f) : dimText.withAlpha (0.75f));
            g.drawHorizontalLine (juce::roundToInt (y), cx - 9.0f, cx + 9.0f);
            const juce::String t = db <= -143.0 ? juce::String::fromUTF8 ("∞") : (db > 0 ? "+" : "") + juce::String ((int) db);
            g.drawText (t, juce::Rectangle<float> ((float) b.getX(), y - 6.0f, cx - 10.0f - (float) b.getX(), 12.0f),
                        juce::Justification::centredRight, false);
        }
    }

    inline void styleToggle (juce::TextButton& b, juce::Colour on)
    {
        b.setClickingTogglesState (true);
        b.setColour (juce::TextButton::buttonOnColourId, on);
    }

    inline float takePeak (std::atomic<float>& a) { return a.exchange (0.0f, std::memory_order_relaxed); }
}
