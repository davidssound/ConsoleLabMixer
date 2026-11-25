// Graphs.h - Peces de la interfície que venen de M32Emu (plugin/ChannelView.h): els formats dels valors, el
// potenciòmetre (Knob) i els gràfics d'EQ (EqGraph) i de dinàmica (DynGraph). La implementació és a Graphs.cpp.
#pragma once
#include <cstdint>
#include <juce_gui_basics/juce_gui_basics.h>
#include "M32LookAndFeel.h"
#include "M32Map.h"
#include <cmath>
#include <functional>
#include <memory>
#include <vector>

// Format dels valors i colors de les bandes
namespace m32ui::fmt
{
    inline juce::String fmtDb (float db, int dec = 1)
    {
        if (std::isinf (db) && db < 0) return "-oo";
        return (db > 0.0f ? "+" : "") + juce::String (db, dec) + " dB";
    }
    inline juce::String fmtHz (double hz)
    {
        if (hz < 1000.0) return juce::String (hz, hz < 100.0 ? 1 : 0) + " Hz";
        return juce::String (hz / 1000.0, 2) + " kHz";
    }
    inline juce::String fmtMs (float ms)
    {
        return juce::String (ms, ms < 10.0f ? 2 : (ms < 100.0f ? 1 : 0)) + " ms";
    }
    inline juce::String fmtPan (float raw)
    {
        const int p = juce::roundToInt (m32::map::pan (raw) * 100.0f);
        if (p == 0) return "C";
        return (p < 0 ? "L" : "R") + juce::String (std::abs (p));
    }
    inline juce::Colour bandColour (int b)
    {
        static const juce::Colour c[6] = { juce::Colour (0xffe0564c), juce::Colour (0xffe8b04a), juce::Colour (0xff4cc38a),
                                           juce::Colour (0xff5aa9e6), juce::Colour (0xffb37be0), juce::Colour (0xffe07bb7) };
        return c[(b % 6 + 6) % 6];
    }
    inline float meterPos (float lin) { return juce::jlimit (0.0f, 1.0f, (m32::map::gainToDb (lin) + 60.0f) / 66.0f); }

}

// Potenciòmetre amb títol a dalt i valor a sota
class Knob : public juce::Component
{
public:
    Knob (const juce::String& title, juce::Colour accent)
    {
        caption.setText (title, juce::dontSendNotification);
        caption.setFont (m32ui::font (11.0f, true));
        caption.setColour (juce::Label::textColourId, m32ui::dimText);
        caption.setJustificationType (juce::Justification::centred);
        addAndMakeVisible (caption);

        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 70, 15);
        slider.setRange (0.0, 1.0);
        slider.setColour (juce::Slider::rotarySliderFillColourId, accent);
        slider.setMouseDragSensitivity (220);
        addAndMakeVisible (slider);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        caption.setBounds (r.removeFromTop (13));
        slider.setBounds (r);
    }

    juce::Slider slider;
    juce::Label caption;
};

// Gràfic de l'EQ: corba total, bandes arrossegables i RTA de fons. Serveix per al canal (4 bandes)
// i per al Main LR (6 bandes): qui el fa servir li dona aquestes funcions.
class EqGraph : public juce::Component
{
public:
    int numBands = 4;
    std::function<int (int)> bandType;                      // banda -> tipus
    std::function<float (int, int)> bandRaw;                // banda, camp (1 = freq, 2 = guany, 3 = Q) -> valor 0..1
    std::function<void (int, int, float)> setBandRaw;
    std::function<double (double)> totalDb;                 // resposta total a una freqüència
    std::function<double (int, double)> bandDb;             // resposta d'una banda
    std::function<bool()> isOn;
    std::vector<float> rta;                                 // dBFS per banda logarítmica (20 Hz - 20 kHz)
    // Filtres de tall (LO CUT, HI CUT) com a punts sobre la corba: arrossegar-los canvia la freqüència (i l'encén);
    // doble clic l'encén o l'apaga
    struct Cut
    {
        juce::String label;                                 // "LC", "HC"
        double lo = 20.0, hi = 20000.0;                     // rang de la freqüència
        std::function<double()> freq;
        std::function<void (double)> setFreq;
        std::function<bool()> on;
        std::function<void (bool)> setOn;
    };
    std::vector<Cut> cuts;
    juce::Colour cutColour = juce::Colour (0xffb0b8c4);
    juce::Colour backdrop = m32ui::panel;                   // el color del panell on va (el gràfic és opac)

    EqGraph() { setOpaque (true); }
    // Cridar-ho des del temporitzador en lloc de repaint(): només repinta si l'RTA o l'EQ han canviat
    void update (const std::vector<float>* newRta = nullptr);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override { dragBand = -1; }
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    float xOfFreq (double f) const;
    double freqOfX (float x) const;
    float yOfDb (double db) const;
    juce::Point<float> handleOf (int band) const;            // (band >= numBands: el filtre de tall band - numBands)
    int bandAt (juce::Point<float> p, float maxDist) const;

    // La graella i les corbes es dibuixen en dues imatges que només es tornen a fer quan canvia l'EQ (o la mida);
    // a cada fotograma només es pinta l'RTA entre totes dues.
    uint64_t signature() const;
    void renderLayers (float scale);
    juce::Image gridImg, curveImg;
    uint64_t layersSig = 0, lastSig = 0;
    float layersScale = 0.0f;
    juce::Rectangle<int> layersSize;

    int dragBand = -1;
    static constexpr double kRange = 15.0;    // ±15 dB
};

// Corba de transferència del gate o del compressor, amb el nivell actual
class DynGraph : public juce::Component
{
public:
    std::function<float (float)> outDb;     // entrada dB -> sortida dB
    std::function<float()> thresholdDb;
    std::function<float()> levelDb;          // nivell d'entrada actual
    std::function<bool()> enabled;
    float minDb = -60.0f;
    juce::Colour colour = m32ui::dyn;
    juce::Colour backdrop = m32ui::panel;   // el color del panell on va (el gràfic és opac)

    DynGraph() { setOpaque (true); }
    // Cridar-ho des del temporitzador en lloc de repaint(): només repinta si la corba o el nivell han canviat
    void update();

    void paint (juce::Graphics&) override;

private:
    uint64_t signature() const;
    uint64_t lastSig = 0;
};

