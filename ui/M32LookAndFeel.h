// M32LookAndFeel.h - Aspecte de la interfície: fosc, amb colors per secció, a l'estil d'una pantalla de taula.
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace m32ui
{
    // Colors de la interfície
    const juce::Colour bg        { 0xff17191c };
    const juce::Colour panel     { 0xff22252a };
    const juce::Colour panelEdge { 0xff363a41 };
    const juce::Colour graphBg   { 0xff0d0f11 };
    const juce::Colour grid      { 0xff2a2e34 };
    const juce::Colour text      { 0xffd9dde3 };
    const juce::Colour dimText   { 0xff858c97 };
    const juce::Colour input     { 0xffc9ced6 };   // Input: gris clar
    const juce::Colour gate      { 0xffe8a33a };   // Gate: taronja
    const juce::Colour eq        { 0xff3fa9f5 };   // EQ: blau
    const juce::Colour dyn       { 0xffd8c53d };   // Dinàmica: groc
    const juce::Colour faderCol  { 0xffe9ecef };
    const juce::Colour meterOk   { 0xff4cc38a };
    const juce::Colour meterHot  { 0xffe8b04a };
    const juce::Colour meterClip { 0xffe5534b };
    const juce::Colour mute      { 0xffd8443c };

    inline juce::Font font (float h, bool bold = false)
    {
        return juce::Font (juce::FontOptions (h, bold ? juce::Font::bold : juce::Font::plain));
    }

    class LookAndFeel : public juce::LookAndFeel_V4
    {
    public:
        LookAndFeel()
        {
            setColour (juce::Slider::textBoxTextColourId, text);
            setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
            setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
            setColour (juce::Slider::rotarySliderFillColourId, eq);
            setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff2c3036));
            setColour (juce::ComboBox::outlineColourId, panelEdge);
            setColour (juce::ComboBox::textColourId, text);
            setColour (juce::ComboBox::arrowColourId, dimText);
            setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff2c3036));
            setColour (juce::PopupMenu::textColourId, text);
            setColour (juce::PopupMenu::highlightedBackgroundColourId, eq.withAlpha (0.5f));
            setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2c3036));
            setColour (juce::TextButton::buttonOnColourId, eq);
            setColour (juce::TextButton::textColourOffId, dimText);
            setColour (juce::TextButton::textColourOnId, juce::Colours::black);
            setColour (juce::Label::textColourId, text);
            setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff2c3036));
            setColour (juce::TextEditor::outlineColourId, panelEdge);
            setColour (juce::TextEditor::textColourId, text);
        }

        void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float pos,
                               float startAngle, float endAngle, juce::Slider& s) override
        {
            const float size = (float) juce::jmin (width, height) - 6.0f;
            const auto c = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height).getCentre();
            const float r = size * 0.5f;
            const float angle = startAngle + pos * (endAngle - startAngle);
            const auto accent = s.findColour (juce::Slider::rotarySliderFillColourId);

            // Arc de fons i arc del valor
            juce::Path back, val;
            back.addCentredArc (c.x, c.y, r, r, 0.0f, startAngle, endAngle, true);
            g.setColour (juce::Colour (0xff3a3f46));
            g.strokePath (back, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            val.addCentredArc (c.x, c.y, r, r, 0.0f, startAngle, angle, true);
            g.setColour (s.isEnabled() ? accent : accent.withAlpha (0.3f));
            g.strokePath (val, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            // Cos del potenciòmetre
            const float kr = r - 5.0f;
            g.setColour (juce::Colour (0xff2e3238));
            g.fillEllipse (c.x - kr, c.y - kr, kr * 2, kr * 2);
            g.setColour (juce::Colour (0xff474c54));
            g.drawEllipse (c.x - kr, c.y - kr, kr * 2, kr * 2, 1.0f);

            // Indicador
            juce::Path p;
            p.addRoundedRectangle (-1.25f, -kr + 2.0f, 2.5f, kr * 0.55f, 1.0f);
            p.applyTransform (juce::AffineTransform::rotation (angle).translated (c.x, c.y));
            g.setColour (text);
            g.fillPath (p);
        }

        void drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height, float sliderPos,
                               float minPos, float maxPos, juce::Slider::SliderStyle style, juce::Slider& s) override
        {
            if (style != juce::Slider::LinearVertical)
            {
                LookAndFeel_V4::drawLinearSlider (g, x, y, width, height, sliderPos, minPos, maxPos, style, s);
                return;
            }
            // Fader de taula: guia fosca, marques de dB i tap gris
            const float cx = (float) x + (float) width * 0.5f;
            g.setColour (juce::Colours::black);
            g.fillRoundedRectangle (cx - 2.5f, (float) y, 5.0f, (float) height, 2.0f);
            const float capH = 26.0f, capW = juce::jmin (36.0f, (float) width - 4.0f);
            juce::Rectangle<float> cap (cx - capW * 0.5f, sliderPos - capH * 0.5f, capW, capH);
            g.setColour (juce::Colour (0xff8d939b));
            g.fillRoundedRectangle (cap, 3.0f);
            g.setColour (juce::Colour (0xff5b6168));
            g.drawRoundedRectangle (cap, 3.0f, 1.0f);
            g.setColour (juce::Colours::white);
            g.fillRect (cap.withSizeKeepingCentre (capW - 6.0f, 2.0f));
        }

        void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& bgColour,
                                   bool highlighted, bool down) override
        {
            auto r = b.getLocalBounds().toFloat().reduced (1.0f);
            const bool on = b.getToggleState();
            auto c = on ? b.findColour (juce::TextButton::buttonOnColourId) : bgColour;
            if (highlighted || down) c = c.brighter (0.15f);
            g.setColour (c);
            g.fillRoundedRectangle (r, 3.0f);
            g.setColour (on ? c.brighter (0.4f) : panelEdge);
            g.drawRoundedRectangle (r, 3.0f, 1.0f);
        }

        juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override
        {
            return font (juce::jmin (13.0f, (float) buttonHeight * 0.6f), true);
        }

        juce::Font getComboBoxFont (juce::ComboBox&) override { return font (12.0f); }
        juce::Font getPopupMenuFont() override { return font (13.0f); }
        juce::Font getLabelFont (juce::Label& l) override { return l.getFont(); }
    };
}
