// fxkit/ui/FxEditor.h - La finestra d'un efecte, com l'editor d'un plugin: capçalera (nom, família, on és, model, MIX,
// ON), la pantalla de l'efecte (FxGraphics.h) amb els mesuradors de la unitat, què el fa sonar i els controls de tots
// els paràmetres (números, opcions, ON/OFF, i número-o-opció). Disposicions pròpies per al GEQ (31 faders) i el
// C5-Combinator (fila general, 5 bandes, SOLO).
//
// L'editor no sap res del mesclador: l'amfitrió li dona un Binding (on és l'estat i com es canvia). Compartit entre
// M32Emu i el Console Lab Mixer (fxkit/). Necessita JUCE, core/ i M32LookAndFeel.h (pel camí d'includes).
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "../FxUnit.h"
#include "FxGraphics.h"

namespace fxkit::ui {

// ============================================================================================================
// Com es lliga a l'amfitrió (l'única cosa que el mesclador ha de donar)
// ============================================================================================================
struct Binding
{
    // L'estat de l'efecte ({ "mdl", "fxmix", ...claus }); nullptr: ja no hi és (l'editor avisa amb onGone)
    std::function<const wing::JValue*()> state;
    // Canvia un valor ("fxmix" o una clau del model): l'amfitrió el desa i fa que soni (Unit::setState o setConfig)
    std::function<void (const std::string& key, const wing::JValue& value)> set;
    // Opcionals
    std::function<void (const std::string& code)> setModel;      // canviar de model (sense: no es pot triar)
    bool allowNone = false;                                       // el desplegable també té "NONE" (un lloc de rack buit)
    std::function<bool (const Info&)> showModel;                  // quins models surten al desplegable (sense: tots; l'actual, sempre)
    std::function<Unit*()> unit;                                  // la unitat que sona: mesuradors i SOLO del Combinator
    std::function<std::string()> where;                           // on és, per a la capçalera ("INSERT 2 · Veu"; UTF-8)
    std::function<bool()> isOn;                                   // l'ON de l'insert (sense: no hi ha botó ON)
    std::function<void (bool)> setOn;
};

inline juce::String str (const std::string& s) { return juce::String::fromUTF8 (s.c_str()); }

inline juce::String valueText (double v, const juce::String& unit)
{
    if (unit == "Hz") return v < 1000.0 ? juce::String (v, v < 100.0 ? 1 : 0) + " Hz" : juce::String (v / 1000.0, 2) + " kHz";
    const int dec = std::abs (v) < 10.0 ? (std::abs (v) < 1.0 && v != 0.0 ? 2 : 1) : 0;
    return juce::String (v, dec) + (unit.isEmpty() ? juce::String() : " " + unit);
}

// ============================================================================================================
// Controls (cadascun d'una clau de l'estat)
// ============================================================================================================
using Setter = std::function<void (const std::string&, const wing::JValue&)>;

struct Control : public juce::Component
{
    Control (std::string k, Setter s) : key (std::move (k)), set (std::move (s)) {}
    virtual void refresh (const wing::JValue& state) = 0;
    std::string key;
    Setter set;
    bool updating = false;
};

// Potenciòmetre amb el títol a dalt i el valor a sota (o fader vertical: el GEQ)
struct KnobBase : public Control
{
    KnobBase (std::string k, Setter s, const juce::String& title, juce::Colour accent, bool vertical = false) : Control (std::move (k), std::move (s))
    {
        caption.setText (title, juce::dontSendNotification);
        caption.setFont (m32ui::font (vertical ? 10.0f : 11.0f, true));
        caption.setColour (juce::Label::textColourId, m32ui::dimText);
        caption.setJustificationType (juce::Justification::centred);
        caption.setMinimumHorizontalScale (0.6f);
        addAndMakeVisible (caption);
        slider.setSliderStyle (vertical ? juce::Slider::LinearVertical : juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, vertical ? 26 : 70, 15);
        slider.setColour (juce::Slider::rotarySliderFillColourId, accent);
        slider.setColour (juce::Slider::trackColourId, accent.withAlpha (0.6f));
        slider.setMouseDragSensitivity (220);
        addAndMakeVisible (slider);
    }
    void resized() override
    {
        auto r = getLocalBounds();
        caption.setBounds (r.removeFromTop (13));
        slider.setBounds (r);
    }
    juce::Label caption;
    juce::Slider slider;
};

// Un número
struct NumKnob : public KnobBase
{
    NumKnob (const Param& p, Setter s, juce::Colour accent, bool vertical = false)
        : KnobBase (p.key, std::move (s), str (vertical ? p.key : p.label), accent, vertical), def (p.def)
    {
        slider.setRange (p.lo, p.hi, 0.0);
        if (p.log && p.lo > 0) slider.setSkewFactorFromMidPoint (std::sqrt (p.lo * p.hi));
        slider.setDoubleClickReturnValue (true, p.def);
        const juce::String u = str (p.unit);
        if (vertical) slider.textFromValueFunction = [] (double v) { return juce::String (v, std::abs (v) < 9.95 ? 1 : 0); };
        else slider.textFromValueFunction = [u] (double v) { return valueText (v, u); };
        slider.onValueChange = [this] { if (! updating) { wing::JValue v; v.setNumber (slider.getValue()); set (key, v); } };
    }
    void refresh (const wing::JValue& st) override
    {
        const wing::JValue* c = st.child (key);
        updating = true;
        slider.setValue (c != nullptr ? c->number (def) : def, juce::dontSendNotification);
        slider.updateText();
        updating = false;
    }
    double def;
};

// Un número o una opció especial, desat com a text ("1.6", "AUTO"): el potenciòmetre fa els números fins al 85 % del
// recorregut i, al final, les opcions
struct HybridKnob : public KnobBase
{
    HybridKnob (const Param& p, Setter s, juce::Colour accent)
        : KnobBase (p.key, std::move (s), str (p.label), accent), lo (p.lo), hi (p.hi), log (p.log && p.lo > 0), unit (str (p.unit)), specials (p.specials)
    {
        slider.setRange (0.0, 1.0, 0.0);
        slider.textFromValueFunction = [this] (double pos)
        {
            const int k = specialAt (pos);
            return k >= 0 ? str (specials[(size_t) k]) : valueText (valueAt (pos), unit);
        };
        slider.onValueChange = [this]
        {
            if (updating) return;
            const int k = specialAt (slider.getValue());
            wing::JValue v; v.setString (k >= 0 ? specials[(size_t) k] : wing::Model::numberText (valueAt (slider.getValue())));
            set (key, v);
        };
    }
    static constexpr double split = 0.85;
    int specialAt (double pos) const
    {
        if (pos <= split || specials.empty()) return -1;
        return std::min ((int) specials.size() - 1, (int) ((pos - split) / (1.0 - split) * (double) specials.size()));
    }
    double valueAt (double pos) const
    {
        const double x = std::clamp (pos / split, 0.0, 1.0);
        return log ? lo * std::pow (hi / lo, x) : lo + (hi - lo) * x;
    }
    double posOf (double v) const
    {
        v = std::clamp (v, std::min (lo, hi), std::max (lo, hi));
        return hi == lo ? 0.0 : split * (log ? std::log (v / lo) / std::log (hi / lo) : (v - lo) / (hi - lo));
    }
    void refresh (const wing::JValue& st) override
    {
        const wing::JValue* c = st.child (key);
        const std::string t = c != nullptr ? (c->type == wing::JValue::Number ? wing::Model::numberText (c->number (0.0)) : c->str()) : std::string();
        double pos = posOf (std::atof (t.c_str()));
        for (size_t k = 0; k < specials.size(); ++k)
            if (t == specials[k]) pos = split + (1.0 - split) * ((double) k + 0.5) / (double) specials.size();
        updating = true;
        slider.setValue (pos, juce::dontSendNotification);
        slider.updateText();
        updating = false;
    }
    double lo, hi;
    bool log;
    juce::String unit;
    std::vector<std::string> specials;
};

// ON / OFF
struct ToggleCtl : public Control
{
    ToggleCtl (const Param& p, Setter s, juce::Colour accent) : Control (p.key, std::move (s)), def (p.def > 0.5)
    {
        btn.setButtonText (str (p.label));
        btn.setClickingTogglesState (true);
        btn.setColour (juce::TextButton::buttonOnColourId, accent);
        btn.onClick = [this] { if (! updating) { wing::JValue v; v.setBool (btn.getToggleState()); set (key, v); } };
        addAndMakeVisible (btn);
    }
    void resized() override { btn.setBounds (getLocalBounds()); }
    void refresh (const wing::JValue& st) override
    {
        const wing::JValue* c = st.child (key);
        updating = true;
        btn.setToggleState (c != nullptr ? (c->type == wing::JValue::Bool ? c->boolean() : c->number (0.0) > 0.5) : def, juce::dontSendNotification);
        updating = false;
    }
    juce::TextButton btn;
    bool def;
};

// Una llista d'opcions (el valor és el text)
struct ChoiceCtl : public Control
{
    ChoiceCtl (const Param& p, Setter s) : Control (p.key, std::move (s)), opts (p.opts)
    {
        caption.setText (str (p.label), juce::dontSendNotification);
        caption.setFont (m32ui::font (11.0f, true));
        caption.setColour (juce::Label::textColourId, m32ui::dimText);
        caption.setJustificationType (juce::Justification::centred);
        addAndMakeVisible (caption);
        for (size_t k = 0; k < opts.size(); ++k) box.addItem (str (opts[k]), (int) k + 1);
        box.onChange = [this]
        {
            if (updating || box.getSelectedId() <= 0) return;
            wing::JValue v; v.setString (opts[(size_t) box.getSelectedId() - 1]);
            set (key, v);
        };
        addAndMakeVisible (box);
    }
    void resized() override
    {
        auto r = getLocalBounds();
        caption.setBounds (r.removeFromTop (14));
        box.setBounds (r.removeFromTop (24).reduced (2, 0));
    }
    void refresh (const wing::JValue& st) override
    {
        const wing::JValue* c = st.child (key);
        const std::string v = c != nullptr ? c->str() : std::string();
        int id = 0;
        for (size_t k = 0; k < opts.size(); ++k) if (opts[k] == v) id = (int) k + 1;
        updating = true;
        box.setSelectedId (id, juce::dontSendNotification);
        updating = false;
    }
    juce::Label caption;
    juce::ComboBox box;
    std::vector<std::string> opts;
};

// ============================================================================================================
// L'editor
// ============================================================================================================
class FxEditor : public juce::Component, private juce::Timer
{
public:
    explicit FxEditor (Binding b) : bind (std::move (b))
    {
        setLookAndFeel (&laf);
        if (bind.setModel)
        {
            modelBox.onChange = [this]
            {
                if (updating) return;
                const int id = modelBox.getSelectedId();
                if (! bind.setModel) return;
                if (id == kNoneId) bind.setModel ("NONE");
                else if (id >= 1 && id <= (int) catalog().size()) bind.setModel (catalog()[(size_t) id - 1].code);
            };
            addAndMakeVisible (modelBox);
        }
        if (bind.setOn)
        {
            onBtn.setButtonText ("ON");
            onBtn.setClickingTogglesState (true);
            onBtn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff4cc38a));
            onBtn.onClick = [this] { if (bind.setOn) bind.setOn (onBtn.getToggleState()); };
            addAndMakeVisible (onBtn);
        }
        info.setFont (m32ui::font (11.5f));
        info.setColour (juce::Label::textColourId, m32ui::dimText);
        info.setMinimumHorizontalScale (0.7f);
        addAndMakeVisible (info);
        poll();
        startTimerHz (30);
    }
    ~FxEditor() override { stopTimer(); setLookAndFeel (nullptr); }

    std::function<void()> onGone;                   // l'efecte ja no hi és (s'ha tret)
    std::function<void()> onResize;                 // ha canviat de model: potser cal una altra mida (wanted)

    // La mida que li cal per a aquesta amplada
    juce::Point<int> wanted (int width = 900) const
    {
        const int inner = width - 16 - 24;
        int ctl = 60;
        if (cmb) ctl = 84 + 6 + 190;
        else if (geq) ctl = 210;
        else if (! controls.empty()) { const int perRow = std::max (1, inner / kCellW); ctl = ((int) controls.size() + perRow - 1) / perRow * kCellH; }
        return { width, 6 + 58 + 8 + kDisplayH + 4 + 18 + 6 + ctl + 20 + 6 };
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (m32ui::bg);
        const Info* inf = find (code);
        const auto look = wingfx::lookOf (inf != nullptr ? inf->family : "");
        // capçalera
        {
            auto h = headerArea;
            juce::ColourGradient grad (look.plate.brighter (0.2f), h.getX(), h.getY(), look.plate.darker (0.25f), h.getX(), h.getBottom(), false);
            g.setGradientFill (grad);
            g.fillRoundedRectangle (h, 6.0f);
            g.setColour (look.accent);
            g.fillRoundedRectangle (h.removeFromTop (3.0f), 1.5f);
            auto t = headerArea.reduced (14.0f, 6.0f).withTrimmedRight (headerRight);
            g.setColour (juce::Colours::white.withAlpha (0.6f));
            g.setFont (m32ui::font (11.0f, true));
            juce::String top = inf != nullptr ? str (familyName (inf->family)) : juce::String ("EFECTE");
            if (bind.where) if (const auto w = bind.where(); ! w.empty()) top += juce::String::fromUTF8 ("  ·  ") + str (w);
            g.drawText (top, t.removeFromTop (14.0f), juce::Justification::topLeft, true);
            g.setColour (juce::Colours::white);
            g.setFont (m32ui::font (22.0f, true));
            g.drawText (inf != nullptr ? str (inf->name) : (code.empty() || code == "NONE" ? juce::String ("---") : str (code)), t, juce::Justification::centredLeft, true);
        }
        // pantalla
        wingfx::Data d;
        d.fx = &fx;
        d.fm = inf != nullptr ? inf->model : nullptr;
        d.mdl = code;
        d.inL = inL; d.inR = inR; d.outL = outL; d.outR = outR; d.grDb = gr; d.t = animT;
        for (size_t b = 0; b < 5; ++b) { d.bandLvl[b] = bandLvl[b]; d.bandGr[b] = bandGr[b]; }
        d.selBand = selBand;
        wingfx::display (g, displayArea, d);
        // placa dels controls
        juce::ColourGradient grad (look.plate.darker (0.1f), controlsArea.getX(), controlsArea.getY(), look.plate.darker (0.5f),
                                   controlsArea.getX(), controlsArea.getBottom(), false);
        g.setGradientFill (grad);
        g.fillRoundedRectangle (controlsArea, 6.0f);
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.drawRoundedRectangle (controlsArea.reduced (0.5f), 6.0f, 1.0f);
        if (cmb)
        {
            g.setFont (m32ui::font (11.0f, true));
            for (int b = 0; b < 5; ++b)
            {
                const auto col = wingfx::bandColour (b);
                g.setColour (col.withAlpha (b == selBand ? 0.25f : 0.1f));
                g.fillRoundedRectangle (bandCols[b], 4.0f);
                g.setColour (col);
                g.drawText ("BANDA " + juce::String (b + 1), bandCols[b].withHeight (16.0f), juce::Justification::centred);
            }
            g.setColour (m32ui::dimText);
            g.drawText ("GENERAL", globalRow.withHeight (14.0f), juce::Justification::topLeft);
        }
        if (controls.empty())
        {
            g.setColour (m32ui::dimText);
            g.setFont (m32ui::font (13.0f));
            g.drawText (inf == nullptr ? juce::String ("Sense efecte.") : juce::String::fromUTF8 ("Aquest model no té controls."), controlsArea, juce::Justification::centred);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().toFloat().reduced (8.0f, 6.0f);
        headerArea = r.removeFromTop (58.0f);
        {
            auto h = headerArea.reduced (10.0f, 8.0f).toNearestInt();
            const int right0 = h.getRight();
            if (bind.setOn) { onBtn.setBounds (h.removeFromRight (52).withSizeKeepingCentre (52, 28)); h.removeFromRight (8); }
            if (mixKnob != nullptr) { mixKnob->setBounds (h.removeFromRight (96).withTrimmedTop (-4).withTrimmedBottom (-4)); h.removeFromRight (10); }
            if (bind.setModel) modelBox.setBounds (h.removeFromRight (std::min (300, h.getWidth() / 2)).withSizeKeepingCentre (std::min (300, h.getWidth() / 2), 28));
            headerRight = (float) (right0 - h.getRight());
        }
        r.removeFromTop (8.0f);
        displayArea = r.removeFromTop ((float) kDisplayH);
        r.removeFromTop (4.0f);
        info.setBounds (r.removeFromTop (18.0f).toNearestInt());
        r.removeFromTop (6.0f);
        controlsArea = r;
        auto a = controlsArea.reduced (12.0f, 10.0f).toNearestInt();
        if (cmb && controls.size() == 30)
        {
            // fila general (10 controls) i 5 columnes de banda (THRESH, GAIN, WIDTH, BYPASS, i el SOLO)
            auto row = a.removeFromTop (84);
            globalRow = row.toFloat();
            row.removeFromTop (14);
            const int gw = row.getWidth() / 10;
            for (int k = 0; k < 10; ++k) place (*controls[(size_t) k], { row.getX() + k * gw, row.getY(), gw, row.getHeight() });
            a.removeFromTop (6);
            const int bw = a.getWidth() / 5;
            for (int b = 0; b < 5; ++b)
            {
                auto col = juce::Rectangle<int> (a.getX() + b * bw, a.getY(), bw - 6, a.getHeight());
                bandCols[b] = col.toFloat();
                col.removeFromTop (18);
                auto btns = col.removeFromBottom (28);
                const int kw = col.getWidth() / 3;
                for (int k = 0; k < 3; ++k) controls[(size_t) (10 + 4 * b + k)]->setBounds (col.getX() + k * kw, col.getY(), kw, std::min (80, col.getHeight()));
                controls[(size_t) (10 + 4 * b + 3)]->setBounds (btns.removeFromLeft (soloBtns.empty() ? btns.getWidth() : btns.getWidth() / 2).reduced (4, 1));
                if (b < (int) soloBtns.size()) soloBtns[(size_t) b]->setBounds (btns.reduced (4, 1));
            }
        }
        else if (geq)
        {
            const int w = a.getWidth() / std::max (1, (int) controls.size());
            for (size_t k = 0; k < controls.size(); ++k) controls[k]->setBounds (a.getX() + (int) k * w, a.getY(), w, a.getHeight());
        }
        else
        {
            const int perRow = std::max (1, a.getWidth() / kCellW);
            for (size_t k = 0; k < controls.size(); ++k)
                place (*controls[k], { a.getX() + (int) (k % (size_t) perRow) * kCellW, a.getY() + (int) (k / (size_t) perRow) * kCellH, kCellW, kCellH });
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! cmb) return;
        int band = -1;
        if (displayArea.contains (e.position)) band = wingfx::combinatorBandAt (wingfx::combinatorArea (displayArea), fx.cmb, e.position.x);
        for (int b = 0; b < 5; ++b) if (bandCols[b].contains (e.position)) band = b;
        if (band >= 0) { wing::JValue v; v.setNumber (band + 1); change ("bandsel", v); }
    }

private:
    static constexpr int kCellW = 76, kCellH = 80, kDisplayH = 200, kNoneId = 10000;

    static void place (juce::Component& c, juce::Rectangle<int> cell)
    {
        if (dynamic_cast<ToggleCtl*> (&c) != nullptr) cell = cell.withSizeKeepingCentre (cell.getWidth() - 10, 26);
        else if (dynamic_cast<ChoiceCtl*> (&c) != nullptr) cell = cell.withSizeKeepingCentre (cell.getWidth() - 2, 42);
        c.setBounds (cell);
    }

    // Un canvi des d'un control: a l'amfitrió, i la pantalla el segueix de seguida
    void change (const std::string& key, const wing::JValue& v)
    {
        if (bind.set) bind.set (key, v);
        poll();
    }

    // Els controls del model
    void rebuild (const wing::JValue& st)
    {
        for (auto& c : controls) removeChildComponent (c.get());
        controls.clear();
        soloBtns.clear();
        mixKnob.reset();
        code = wing::detail::text (&st, "mdl");
        const Info* inf = find (code);
        const auto accent = wingfx::lookOf (inf != nullptr ? inf->family : "").accent;
        const Setter set = [this] (const std::string& k, const wing::JValue& v) { change (k, v); };
        Param mix; mix.key = "fxmix"; mix.label = "MIX"; mix.unit = "%"; mix.lo = 0; mix.hi = 100; mix.def = 100;
        mixKnob = std::make_unique<NumKnob> (mix, set, m32ui::text);
        mixKnob->slider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 50, 15);
        mixKnob->caption.setJustificationType (juce::Justification::centredLeft);
        addAndMakeVisible (*mixKnob);
        geq = code == "GEQ";
        cmb = code == "C5-CMB";
        if (inf != nullptr)
            for (const auto& p : inf->params)
            {
                std::unique_ptr<Control> c;
                if (p.type == Param::Bool) c = std::make_unique<ToggleCtl> (p, set, accent);
                else if (p.type == Param::Choice) c = std::make_unique<ChoiceCtl> (p, set);
                else if (p.type == Param::Hybrid) c = std::make_unique<HybridKnob> (p, set, accent);
                else c = std::make_unique<NumKnob> (p, set, accent, geq);
                addAndMakeVisible (*c);
                controls.push_back (std::move (c));
            }
        cmb = cmb && controls.size() == 30;
        Unit* u = bind.unit ? bind.unit() : nullptr;
        if (cmb && u != nullptr)
            for (int b = 0; b < 5; ++b)
            {
                auto sb = std::make_unique<juce::TextButton> ("SOLO");
                sb->setClickingTogglesState (true);
                sb->setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffd8c53d));
                sb->onClick = [this, b]
                {
                    if (Unit* un = bind.unit ? bind.unit() : nullptr) un->setSolo (un->getSolo() == b + 1 ? 0 : b + 1);
                    soloState();
                };
                addAndMakeVisible (*sb);
                soloBtns.push_back (std::move (sb));
            }
        // el desplegable de models (per famílies)
        if (bind.setModel)
        {
            updating = true;
            modelBox.clear (juce::dontSendNotification);
            std::string fam;
            int sel = 0;
            if (bind.allowNone) { modelBox.addItem ("NONE", kNoneId); if (inf == nullptr && (code.empty() || code == "NONE")) sel = kNoneId; }
            for (size_t k = 0; k < catalog().size(); ++k)
            {
                const auto& i = catalog()[k];
                if (bind.showModel && &i != inf && ! bind.showModel (i)) continue;
                if (i.family != fam) { modelBox.addSectionHeading (str (familyName (i.family))); fam = i.family; }
                modelBox.addItem (str (i.name) + "   (" + str (i.code) + ")" + (i.emulated ? juce::String() : juce::String::fromUTF8 ("  · sense so")), (int) k + 1);
                if (&i == inf) sel = (int) k + 1;
            }
            modelBox.setSelectedId (sel, juce::dontSendNotification);
            updating = false;
        }
        lastSig.clear();
        resized();
    }

    void soloState()
    {
        Unit* u = bind.unit ? bind.unit() : nullptr;
        for (int b = 0; b < (int) soloBtns.size(); ++b) soloBtns[(size_t) b]->setToggleState (u != nullptr && u->getSolo() == b + 1, juce::dontSendNotification);
    }

    // Mira l'estat: si ha canviat el model, refà els controls; si han canviat els valors, els posa al dia
    void poll()
    {
        const wing::JValue* st = bind.state ? bind.state() : nullptr;
        if (st == nullptr) { gone = true; return; }
        if (wing::detail::text (st, "mdl") != code || (controls.empty() && mixKnob == nullptr)) { rebuild (*st); if (onResize) onResize(); }
        std::string sig;
        wing::serialize (*st, sig);                 // (sense la reserva gran de serialize (v): és a cada fotograma)
        if (sig != lastSig)
        {
            lastSig = sig;
            fx = configOf (*st);
            for (auto& c : controls) c->refresh (*st);
            if (mixKnob != nullptr) mixKnob->refresh (*st);
            selBand = juce::jlimit (0, 4, (int) wing::detail::num (st, "bandsel", 1) - 1);
            info.setText (str (soundNote (code, fx)), juce::dontSendNotification);
            soloState();
            repaint();
        }
        if (bind.isOn) onBtn.setToggleState (bind.isOn(), juce::dontSendNotification);
    }

    void timerCallback() override
    {
        poll();
        if (gone) { stopTimer(); if (onGone) onGone(); return; }
        if (Unit* u = bind.unit ? bind.unit() : nullptr)
        {
            auto& m = u->meters;
            auto fall = [] (float& v, std::atomic<float>& a) { v = std::max (Meters::take (a), v * 0.85f); };
            fall (inL, m.inL); fall (inR, m.inR); fall (outL, m.outL); fall (outR, m.outR); fall (gr, m.gr);
            for (size_t b = 0; b < 5; ++b) { fall (bandLvl[b], m.bandLvl[b]); fall (bandGr[b], m.bandGr[b]); }
        }
        animT += 1.0 / 30.0;
        repaint (displayArea.toNearestInt());
    }

    m32ui::LookAndFeel laf;
    Binding bind;
    std::string code = "\x01", lastSig;            // (cap model encara: el primer poll construeix)
    wing::Fx fx;
    bool updating = false, geq = false, cmb = false, gone = false;
    int selBand = 0;
    float inL = 0, inR = 0, outL = 0, outR = 0, gr = 0;
    std::array<float, 5> bandLvl {}, bandGr {};
    double animT = 0.0;
    juce::ComboBox modelBox;
    juce::TextButton onBtn;
    juce::Label info;
    std::unique_ptr<NumKnob> mixKnob;
    std::vector<std::unique_ptr<Control>> controls;
    std::vector<std::unique_ptr<juce::TextButton>> soloBtns;
    juce::Rectangle<float> headerArea, displayArea, controlsArea, bandCols[5], globalRow;
    float headerRight = 0.0f;
};

// ============================================================================================================
// Una finestra amb l'editor (com la d'un plugin). onClosed: l'amfitrió l'esborra (amb callAsync).
// ============================================================================================================
class FxWindow : public juce::DocumentWindow
{
public:
    FxWindow (const juce::String& title, Binding b, std::function<void()> closed)
        : juce::DocumentWindow (title, m32ui::bg, juce::DocumentWindow::closeButton), onClosed (std::move (closed))
    {
        setUsingNativeTitleBar (true);
        ed = new FxEditor (std::move (b));
        ed->onGone = [this] { closeButtonPressed(); };
        ed->onResize = [this] { if (ed != nullptr) { const auto w = ed->wanted (std::max (700, ed->getWidth())); ed->setSize (w.x, w.y); } };
        const auto w = ed->wanted();
        ed->setSize (w.x, w.y);
        setContentOwned (ed, true);
        centreWithSize (getWidth(), getHeight());
        setVisible (true);
    }
    void closeButtonPressed() override { if (onClosed) onClosed(); }
    FxEditor& editor() { return *ed; }

private:
    FxEditor* ed = nullptr;
    std::function<void()> onClosed;
};

} // namespace fxkit::ui
