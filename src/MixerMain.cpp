// MixerMain.cpp - Console Lab Mixer: la interfície (el control) d'un mesclador independent, amb l'aspecte de la WING.
// El so és a una altra app, Console Lab Mixer Motor (MotorMain.cpp): el control s'hi connecta per la xarxa
// (ControlSession.h) i en pot haver diversos alhora.
//
// Tires sense límit (canals, busos, matrius i mains: totes iguals), envios lliures entre tires (sense bucles), entrades
// físiques a qualsevol tira, qualsevol tira (o sortida directa) a qualsevol sortida física i plugins VST3 / AU als
// inserts. El so és a core/mixer/ (MixerModel: l'escena; MixerEngine: el motor, repartit entre els nuclis).
//
// Pàgines (com la WING): TIRES (totes les tires: fader, pan, mute, mesuradors), TIRA (la tira triada: ENTRADA, GATE,
// EQ, DINÀMICA, ENVIAMENTS, INSERTS i CANAL) i E/S (entrades de cada tira i sortides físiques).
// Menús: Arxiu, Edita, Visualització, Canal, Escenes, Motor (on és, la targeta, els plugins, connectar-se a un altre).
#include <juce_audio_utils/juce_audio_utils.h>
#include "mixer/MixerModel.h"
#include "mixer/MixerEngine.h"
#include "mixer/FxInsert.h"
#include "mixer/Shown.h"
#include "mixer/Scenes.h"
#include "mixer/Recon.h"
#include "../fxkit/ui/FxEditor.h"                // la finestra dels efectes (compartida amb M32Emu)
#include "CpuMeter.h"
#include "WingLook.h"
#include "PluginRack.h"
#include "PluginBrowser.h"
#include "ControlSession.h"
#include "MotorServer.h"                            // (les captures i les proves: un motor dins de la mateixa app)
#include "MotorPanels.h"                            // (les captures: les finestres de la targeta del motor)
#include "PluginScan.h"                             // (les captures: la cerca de plugins del motor)
#include "BinaryData.h"                             // (la icona: resources/icona.png)

using namespace wingui;

namespace
{
juce::String U (const char* s) { return juce::String::fromUTF8 (s); }
juce::String S (const std::string& s) { return juce::String::fromUTF8 (s.c_str()); }
using mixer::Kind;

juce::Colour kindColour (Kind k)
{
    switch (k)
    {
        case Kind::Channel: return wingAccent;
        case Kind::Bus:     return busCol;
        case Kind::Matrix:  return mtxCol;
        case Kind::Main:    return mainCol;
    }
    return dimText;
}
juce::String kindName (Kind k)
{
    switch (k)
    {
        case Kind::Channel: return "CANAL";
        case Kind::Bus:     return "BUS";
        case Kind::Matrix:  return "MATRIU";
        case Kind::Main:    return "MAIN";
    }
    return {};
}
const juce::Colour soloCol { 0xffe8c547 };            // el groc del SOLO
const juce::Colour safeCol { 0xffd9822b };            // el taronja del RECALL SAFE
const juce::Colour delayCol { 0xff4fb8b0 };           // el DELAY de les tires

// Els mòduls d'una tira (en l'ordre de Model::kModOrder): el nom curt (les graelles), el llarg i què són
juce::String modShort (int k)
{
    static const char* n[] = { "ENTRADA", "GATE", "EQ", "DIN", "INS", "DELAY", "ENVIOS", "FADER", "PAN", "MUTE", "NOM" };
    return k >= 0 && k < mixer::Model::kModules ? juce::String (n[k]) : juce::String();
}
juce::String modLong (int k)
{
    static const char* n[] = { "ENTRADA", "GATE", "EQ", "DINÀMICA", "INSERTS", "DELAY", "ENVIOS", "FADER", "PAN", "MUTE", "NOM I COLOR" };
    return k >= 0 && k < mixer::Model::kModules ? U (n[k]) : juce::String();
}
juce::String modTip (int k)
{
    static const char* n[] = { "Trim, fase i filtres LC / HC (l'entrada física i mono / estèreo, no)", "El GATE sencer (també un plugin)", "L'EQ sencera",
                               "La DINÀMICA sencera (també un plugin)", "Els plugins i els efectes de la tira, amb els seus paràmetres",
                               "El DELAY (ON i temps)", "Els envios (i el mode, als busos)", "El fader", "El pan", "El mute", "El nom i el color" };
    return k >= 0 && k < mixer::Model::kModules ? U (n[k]) : juce::String();
}
// "EQ, MUTE" (tots: "tot"; cap: "res")
juce::String modList (unsigned m)
{
    if ((m & mixer::Model::ModAll) == mixer::Model::ModAll) return U ("tot");
    juce::StringArray a;
    for (int k = 0; k < mixer::Model::kModules; ++k) if (m & mixer::Model::kModOrder[k]) a.add (modLong (k));
    return a.isEmpty() ? U ("res") : a.joinIntoString (", ");
}

juce::String hzText (double f) { return f >= 1000.0 ? juce::String (f / 1000.0, 2) + " kHz" : juce::String (f, 1) + " Hz"; }

// La sessió d'un control (ControlSession.h): el xou és una còpia del del motor; el motor és una altra app
using control::Session;

// Una parella de sortides de la targeta del motor ("OUT 3-4"; l'última, si és sola: "OUT 5")
juce::String motorPair (int k, int n) { return "OUT " + juce::String (k + 1) + (k + 1 < n ? "-" + juce::String (k + 2) : juce::String()); }
// El que ja surt per les sortides k i k + 1 del motor (el nom de la tira; buit: res)
juce::String motorOutUse (Session& ses, int k)
{
    for (int i : { k, k + 1 })
        if (const auto* o = ses.model.findOut (i))
            if (const int id = (int) mixer::Model::num (o, "strip", -1); ses.model.strip (id) != nullptr) return S (ses.model.name (id));
    return {};
}
// El monitor d'un altre control que ja surt per les sortides k o k + 1 del motor (el nom del control; buit: cap)
juce::String motorOutMonitor (Session& ses, int k)
{
    for (const auto& u : ses.otherMonitorOuts())
        if (u.phys >= 0 && u.phys <= k + 1 && u.phys + 1 >= k) return u.name;
    return {};
}
// On surt el monitor d'aquest control: la targeta d'aquest ordinador i els canals ("Auriculars 1-2"), o sortides del
// motor, directe ("Fireface OUT 3-4"). Buit: enlloc
juce::String monitorOuts (Session& ses)
{
    auto& mo = ses.monitorOut();
    if (mo.direct())
    {
        const int k = ses.monitorPhys();
        if (k < 0 || k >= ses.numOuts() || ! ses.connected()) return {};
        return (ses.cardName.isNotEmpty() ? ses.cardName : U ("el motor")) + " " + motorPair (k, ses.numOuts());
    }
    if (! mo.isOpen()) return {};
    const auto pairs = mo.channelPairs();
    const int k = mo.firstChannel() / 2;
    return mo.deviceName() + (k < pairs.size() ? " " + pairs[k] : juce::String());
}
// Com va el monitor d'aquest control (per al text de la caixa MONITOR i el de la barra de dalt)
juce::String monitorState (Session& ses, bool& bad)
{
    auto& mo = ses.monitorOut();
    bad = true;
    if (mo.chosen().isEmpty()) return U ("No surt enlloc: tria una targeta d'aquest ordinador (els teus cascos) o unes sortides del motor.");
    if (mo.direct())
    {
        if (! ses.connected()) return U ("Sense motor: no hi surt res.");
        const int k = ses.monitorPhys();
        if (k < 0) return U ("No surt enlloc: les sortides es van triar al motor ") + ses.monitorMotor()
                          + U (". Torna-les a triar per a aquest (aquí poden ser una altra cosa).");
        if (k >= ses.numOuts()) return U ("La targeta del motor no té la sortida OUT ") + juce::String (k + 1) + ".";
        if (const auto other = motorOutMonitor (ses, k); other.isNotEmpty())
            return U ("Per ") + motorPair (k, ses.numOuts()) + U (" també hi surt el monitor de ") + other + U (": tria'n unes altres.");
        bad = false;
        juce::String t = U ("Surt pel motor: ") + monitorOuts (ses) + U ("  ·  directe, sense xarxa: el retard dels mains");
        if (const auto use = motorOutUse (ses, k); use.isNotEmpty()) t << U ("  ·  hi trepitja ") << use;
        return t;
    }
    if (! mo.isOpen()) return U ("No s'ha pogut obrir ") + mo.chosen() + (mo.error.isNotEmpty() ? U (": ") + mo.error : juce::String());
    if (! ses.connected()) return U ("Sense motor: no hi arriba so.");
    const auto& st = mo.stream();
    if (! st.playing()) return U ("Esperant el so del motor...");
    bad = false;
    juce::String t = U ("Se sent per ") + monitorOuts (ses) + U ("  ·  retard ") + juce::String (mo.latencyMs(), 1) + " ms";
    if (const auto via = ses.monitorTransport(); via.isNotEmpty())
        t << U ("  ·  per ") << via << (ses.monitorUdpFailed() ? U (" (l'UDP no hi arriba: el tallafocs o el permís de xarxa local?)") : juce::String());
    if (st.dropouts() > 0) t << U ("  ·  ") << st.dropouts() << (st.dropouts() == 1 ? U (" tall") : U (" talls")) << U (" (la xarxa)");
    if (st.gapCount() > 0) t << U ("  ·  ") << st.gapCount() << (st.gapCount() == 1 ? U (" pèrdua") : U (" pèrdues")) << U (" (amagades)");
    if (st.sourceRate() > 0) t << U ("  ·  motor a ") << juce::String (st.sourceRate() / 1000.0, 1) << " kHz";
    return t;
}
// Un desplegable que es torna a omplir just abans d'obrir-se (les targetes que hi ha ara)
struct RefreshBox : public juce::ComboBox
{
    std::function<void()> beforePopup;
    void showPopup() override { if (beforePopup) beforePopup(); juce::ComboBox::showPopup(); }
};

// ============================================================================================================
// Controls lligats a un valor d'una tira (la funció id diu quina): camí dins la tira
// ============================================================================================================
struct Bound { virtual ~Bound() = default; virtual void refresh() = 0; };
using IdFn = std::function<int()>;

// Potenciòmetre (com els de la WING)
struct MKnob : public Knob, public Bound
{
    MKnob (Session& s, IdFn i, std::string p, const juce::String& title, juce::Colour c, double lo, double hi, double def, const juce::String& unit, bool logScale)
        : Knob (title, c), ses (s), id (std::move (i)), path (std::move (p))
    {
        slider.setRange (lo, hi, 0.0);
        if (logScale && lo > 0) slider.setSkewFactorFromMidPoint (std::sqrt (lo * hi));
        slider.setDoubleClickReturnValue (true, def);
        const juce::String u = unit;
        slider.textFromValueFunction = [u] (double v)
        {
            if (u == "Hz") return hzText (v);
            return juce::String (v, std::abs (v) < 10.0 ? 1 : 0) + (u.isEmpty() ? juce::String() : " " + u);
        };
        slider.onValueChange = [this] { if (! updating) { ses.model.setNum (id(), path, slider.getValue()); ses.changed(); } };
        refresh();
    }
    void refresh() override
    {
        if (slider.isMouseButtonDown()) return;
        updating = true;
        slider.setValue (ses.model.getNum (id(), path, slider.getMinimum()), juce::dontSendNotification);
        slider.updateText();
        updating = false;
    }
    // Encès: un AUTOAJUST l'està movent (un marc i el títol, del color d'ajustar)
    static juce::Colour litColour() { return juce::Colour (0xffffb020); }
    void setLit (bool b)
    {
        if (b == lit) return;
        lit = b;
        caption.setColour (juce::Label::textColourId, b ? litColour() : m32ui::dimText);
        repaint();
    }
    void paintOverChildren (juce::Graphics& g) override
    {
        if (! lit) return;
        g.setColour (litColour());
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 4.0f, 1.5f);
    }
    Session& ses; IdFn id; std::string path; bool updating = false, lit = false;
};

// Botó que s'encén (true / false)
struct MToggle : public juce::TextButton, public Bound
{
    MToggle (Session& s, IdFn i, std::string p, const juce::String& t, juce::Colour on) : juce::TextButton (t), ses (s), id (std::move (i)), path (std::move (p))
    {
        styleToggle (*this, on);
        onClick = [this] { ses.model.setFlag (id(), path, getToggleState()); ses.changed(); };
        refresh();
    }
    void refresh() override { setToggleState (ses.model.getFlag (id(), path), juce::dontSendNotification); }
    Session& ses; IdFn id; std::string path;
};

// El temps del DELAY (dly/ms): fi a prop de 0 (el mig del recorregut, 50 ms). S'hi pot escriure en ms o en metres
// ("3.4 m"; el so: 343 m/s, a uns 20 °C)
constexpr double kSoundMs = 0.343;                     // metres per ms
struct DelayKnob : public MKnob
{
    DelayKnob (Session& s, IdFn i) : MKnob (s, std::move (i), "dly/ms", "TEMPS", delayCol, 0.0, mixer::kMaxDelayMs, 0.0, "ms", false)
    {
        slider.setSkewFactorFromMidPoint (50.0);
        slider.textFromValueFunction = [] (double v) { return juce::String (v, v < 10.0 ? 2 : v < 100.0 ? 1 : 0) + " ms"; };
        slider.valueFromTextFunction = [] (const juce::String& t)
        {
            const auto x = t.trim().toLowerCase();
            const double v = x.getDoubleValue();
            return x.endsWith ("m") && ! x.endsWith ("ms") ? v / kSoundMs : v;
        };
        slider.setTooltip (U ("El retard, en ms (s'hi pot escriure en metres: \"3.4 m\"). Doble clic: 0"));
        refresh();
    }
};
// Els metres i les mostres del DELAY
struct DelayInfo : public juce::Label, public Bound
{
    DelayInfo (Session& s, IdFn i) : ses (s), id (std::move (i))
    {
        setFont (m32ui::font (11.0f));
        setColour (juce::Label::textColourId, m32ui::dimText);
        setJustificationType (juce::Justification::centred);
        refresh();
    }
    void refresh() override
    {
        const double ms = ses.model.getNum (id(), "dly/ms", 0);
        const double fs = ses.engine.sampleRate();
        setText (juce::String (ms * kSoundMs, 2) + " m  ·  " + juce::String ((int) std::lround (ms * 0.001 * fs)) + U (" mostres"), juce::dontSendNotification);
    }
    Session& ses; IdFn id;
};

// Botó petit amb una icona: copiar (dos fulls) o enganxar (un porta-retalls)
struct IconButton : public juce::Button
{
    enum Icon { Copy, Paste };
    IconButton (Icon i, juce::Colour c) : juce::Button ({}), icon (i), col (c) {}
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        if (over || down) { g.setColour (col.withAlpha (down ? 0.35f : 0.2f)); g.fillRoundedRectangle (r, 3.0f); }
        const auto c = isEnabled() ? (over ? col.brighter (0.3f) : col) : dimText.withAlpha (0.4f);
        const auto a = r.withSizeKeepingCentre (12.0f, 13.0f);
        g.setColour (c);
        if (icon == Copy)
        {
            g.drawRoundedRectangle (a.getX(), a.getY(), 8.0f, 9.0f, 1.5f, 1.2f);                       // el full de darrere
            const juce::Rectangle<float> front (a.getX() + 4.0f, a.getY() + 4.0f, 8.0f, 9.0f);
            g.setColour (panel); g.fillRoundedRectangle (front, 1.5f);
            g.setColour (c); g.drawRoundedRectangle (front, 1.5f, 1.2f);
        }
        else
        {
            g.drawRoundedRectangle (a.getX() + 0.5f, a.getY() + 2.0f, 11.0f, 11.0f, 1.5f, 1.2f);       // el porta-retalls
            g.fillRoundedRectangle (a.getX() + 3.5f, a.getY(), 5.0f, 3.5f, 1.0f);                     // la pinça
            g.drawLine (a.getX() + 3.0f, a.getY() + 7.0f, a.getX() + 9.0f, a.getY() + 7.0f, 1.0f);
            g.drawLine (a.getX() + 3.0f, a.getY() + 9.5f, a.getX() + 9.0f, a.getY() + 9.5f, 1.0f);
        }
    }
    Icon icon; juce::Colour col;
};

// El porta-retalls d'una secció (GATE, EQ, COMP): al del Mac, en JSON, perquè serveixi entre escenes i sessions
//   { "type": "consolelab.mixer.section", "section": "dyn", "from": "Caixa", "data": { ...la secció... } }
void copySectionToClipboard (const mixer::Model& m, int id, const std::string& key)
{
    wing::JValue v; v.type = wing::JValue::Object;
    v.make ("type")->setString ("consolelab.mixer.section");
    v.make ("section")->setString (key);
    v.make ("from")->setString (m.name (id));
    *v.make ("data") = m.copySection (id, key);
    juce::SystemClipboard::copyTextToClipboard (S (wing::serialize (v)));
}
// La secció "key" del porta-retalls (false si n'hi ha cap). També la treu d'una tira copiada sencera.
bool sectionFromClipboard (const std::string& key, wing::JValue& data, std::string& from)
{
    const std::string t = juce::SystemClipboard::getTextFromClipboard().toStdString();
    if (t.find ("consolelab.mixer.") == std::string::npos) return false;
    wing::JValue v;
    wing::Parser p (t);
    if (! p.parse (v)) return false;
    const std::string type = mixer::Model::text (&v, "type");
    const wing::JValue* d = nullptr;
    if (type == "consolelab.mixer.section" && mixer::Model::text (&v, "section") == key) d = v.child ("data");
    else if (type == "consolelab.mixer.strip") if (const auto* st = v.child ("data")) d = st->child (key);
    if (d == nullptr || d->type != wing::JValue::Object) return false;
    data = *d; from = mixer::Model::text (&v, "from");
    return true;
}

// ---- Copiar i enganxar una tira sencera -------------------------------------------------------------------
// Al porta-retalls del Mac, en JSON (serveix entre escenes i sessions); els plugins, amb el seu estat:
//   { "type": "consolelab.mixer.strip", "from": "Caixa", "id": 3, "data": { ...la tira... } }
void copyStripToClipboard (Session& ses, int id)
{
    if (ses.model.strip (id) == nullptr) return;
    ses.rack->captureStates (ses.model, id);
    wing::JValue v; v.type = wing::JValue::Object;
    v.make ("type")->setString ("consolelab.mixer.strip");
    v.make ("from")->setString (ses.model.name (id));
    v.make ("id")->setNumber (id);
    ses.copyToken = juce::Uuid().toString().toStdString();
    v.make ("token")->setString (ses.copyToken);            // (per saber si és d'aquesta escena)
    *v.make ("data") = ses.model.copyStrip (id);
    juce::SystemClipboard::copyTextToClipboard (S (wing::serialize (v)));
}
// srcId: la tira d'on s'ha copiat, si és d'aquesta escena (-1: d'una altra o d'una altra sessió)
bool stripFromClipboard (const Session& ses, wing::JValue& data, std::string& from, int& srcId)
{
    const std::string t = juce::SystemClipboard::getTextFromClipboard().toStdString();
    if (t.find ("consolelab.mixer.strip") == std::string::npos) return false;
    wing::JValue v;
    wing::Parser p (t);
    if (! p.parse (v) || mixer::Model::text (&v, "type") != "consolelab.mixer.strip") return false;
    const wing::JValue* d = v.child ("data");
    if (d == nullptr || d->type != wing::JValue::Object) return false;
    data = *d; from = mixer::Model::text (&v, "from");
    const std::string tok = mixer::Model::text (&v, "token");
    srcId = ! tok.empty() && tok == ses.copyToken ? (int) mixer::Model::num (&v, "id", -1) : -1;
    return true;
}

// Enganxar una tira: quins mòduls (un, uns quants o tots) i a quines tires
class PasteStripDialog : public juce::Component
{
public:
    PasteStripDialog (Session& s, wing::JValue d, const std::string& fromName, int src) : ses (s), data (std::move (d)), srcId (src)
    {
        using M = mixer::Model;
        const struct { unsigned bit; const char* name; const char* tip; juce::Colour col; } mods[] = {
            { M::ModInput,   "ENTRADA",    "Trim, fase i filtres LC / HC (l'entrada física i mono / estèreo es queden)", m32ui::input },
            { M::ModGate,    "GATE",       "El model, l'ON i tots els valors", m32ui::gate },
            { M::ModEq,      "EQ",         "L'ON i les bandes", m32ui::eq },
            { M::ModDyn,     "DINÀMICA",   "El model, l'ON i tots els valors", m32ui::dyn },
            { M::ModInserts, "INSERTS",    "Els plugins i els efectes, amb els seus paràmetres (substitueixen els que hi hagi)", juce::Colour (0xff9b7be0) },
            { M::ModDelay,   "DELAY",      "El DELAY: l'ON i el temps", delayCol },
            { M::ModSends,   "ENVIAMENTS", "Els enviaments, amb nivell, pan i presa (substitueixen els que hi hagi; els que farien un bucle, no)", busCol },
            { M::ModFader,   "FADER",      "El fader", wingAccent },
            { M::ModPan,     "PAN",        "El pan", wingAccent },
            { M::ModMute,    "MUTE",       "El mute", wingAccent },
            { M::ModName,    "NOM I COLOR", "El nom i el color de la tira", mainCol },
        };
        unsigned last = (unsigned) ses.settings->getIntValue ("pasteStripModules", (int) (M::ModAll & ~M::ModName));
        if (last < 256u && (last & M::ModFader)) last |= M::ModPan | M::ModMute;     // (abans, el FADER era fader, pan i mute)
        for (const auto& m : mods)
        {
            auto b = std::make_unique<juce::TextButton> (U (m.name));
            styleToggle (*b, m.col);
            b->setTooltip (U (m.tip));
            b->setToggleState ((last & m.bit) != 0, juce::dontSendNotification);
            b->onClick = [this] { update(); };
            bits.push_back (m.bit);
            addAndMakeVisible (*b);
            toggles.push_back (std::move (b));
        }
        allBtn.setButtonText ("TOT");
        allBtn.onClick = [this] { for (auto& b : toggles) b->setToggleState (true, juce::dontSendNotification); update(); };
        noneBtn.setButtonText ("CAP");
        noneBtn.onClick = [this] { for (auto& b : toggles) b->setToggleState (false, juce::dontSendNotification); update(); };
        addAndMakeVisible (allBtn);
        addAndMakeVisible (noneBtn);

        title.setText (U ("Enganxa de ") + S (fromName), juce::dontSendNotification);
        title.setFont (font (15.0f, true));
        addAndMakeVisible (title);
        what.setText (U ("Què hi enganxes:"), juce::dontSendNotification);
        where.setText (U ("A on:"), juce::dontSendNotification);
        for (auto* l : { &what, &where }) { l->setFont (font (12.0f)); l->setColour (juce::Label::textColourId, dimText); addAndMakeVisible (*l); }

        // a on: la tira oberta, els grups i una tira qualsevol
        const auto ids = ses.model.stripIds();
        std::vector<int> chans, buses;
        for (int id : ids) { if (ses.model.kind (id) == Kind::Channel) chans.push_back (id); if (ses.model.kind (id) == Kind::Bus) buses.push_back (id); }
        auto addTarget = [this] (const juce::String& name, std::vector<int> to, bool group)
        {
            if (to.empty()) return;
            targets.push_back ({ std::move (to), group });
            targetBox.addItem (name, (int) targets.size());
        };
        if (ses.model.strip (ses.selected) != nullptr) addTarget (U ("La tira oberta: ") + S (ses.model.name (ses.selected)), { ses.selected }, false);
        addTarget (U ("Tots els canals (") + juce::String ((int) chans.size()) + ")", chans, true);
        addTarget (U ("Tots els busos (") + juce::String ((int) buses.size()) + ")", buses, true);
        addTarget (U ("Totes les tires (") + juce::String ((int) ids.size()) + ")", ids, true);
        targetBox.addSeparator();
        for (int id : ids) addTarget (kindName (ses.model.kind (id)) + "  " + S (ses.model.name (id)), { id }, false);
        targetBox.setSelectedItemIndex (0, juce::dontSendNotification);
        targetBox.onChange = [this] { update(); };
        addAndMakeVisible (targetBox);

        note.setFont (font (11.0f));
        note.setColour (juce::Label::textColourId, dimText);
        note.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (note);
        okBtn.onClick = [this] { paste(); };
        cancelBtn.setButtonText (U ("Cancel·la"));
        cancelBtn.onClick = [this] { close(); };
        addAndMakeVisible (okBtn);
        addAndMakeVisible (cancelBtn);
        update();
        setSize (560, 270);
    }

    void paint (juce::Graphics& g) override { g.fillAll (panel); }
    void resized() override
    {
        auto r = getLocalBounds().reduced (14, 12);
        title.setBounds (r.removeFromTop (24));
        r.removeFromTop (6);
        auto h = r.removeFromTop (22);
        noneBtn.setBounds (h.removeFromRight (54).reduced (0, 1));
        h.removeFromRight (6);
        allBtn.setBounds (h.removeFromRight (54).reduced (0, 1));
        what.setBounds (h);
        r.removeFromTop (6);
        for (int row = 0; row < 2; ++row)
        {
            auto line = r.removeFromTop (30);
            const int w = (line.getWidth() - 5 * 6) / 6;
            for (int c = 0; c < 6 && row * 6 + c < (int) toggles.size(); ++c) { toggles[(size_t) (row * 6 + c)]->setBounds (line.removeFromLeft (w)); line.removeFromLeft (6); }
            r.removeFromTop (6);
        }
        r.removeFromTop (8);
        auto t = r.removeFromTop (26);
        where.setBounds (t.removeFromLeft (50));
        targetBox.setBounds (t);
        r.removeFromTop (8);
        auto b = r.removeFromBottom (30);
        cancelBtn.setBounds (b.removeFromRight (110));
        b.removeFromRight (8);
        okBtn.setBounds (b.removeFromRight (180));
        note.setBounds (r);
    }

private:
    unsigned chosen() const
    {
        unsigned m = 0;
        for (size_t k = 0; k < toggles.size(); ++k) if (toggles[k]->getToggleState()) m |= bits[k];
        return m;
    }
    std::vector<int> to() const
    {
        const int k = targetBox.getSelectedId() - 1;
        if (k < 0 || k >= (int) targets.size()) return {};
        auto list = targets[(size_t) k].ids;
        // a un grup: la tira d'on s'ha copiat (si és d'aquesta escena) ja és com és
        if (targets[(size_t) k].group && srcId >= 0)
            list.erase (std::remove (list.begin(), list.end(), srcId), list.end());
        return list;
    }
    void update()
    {
        const auto n = to().size();
        const unsigned m = chosen();
        okBtn.setButtonText (n == 1 ? U ("Enganxa") : U ("Enganxa a ") + juce::String ((int) n) + U (" tires"));
        okBtn.setEnabled (m != 0 && n > 0);
        juce::String t;
        if (m & mixer::Model::ModInserts) t << U ("Els plugins i els efectes substitueixen els de la tira (s'obren de nou, amb els mateixos paràmetres). ");
        if (m & mixer::Model::ModSends) t << U ("Els enviaments que farien un bucle no s'enganxen. ");
        t << U ("No es pot desfer.");
        note.setText (t, juce::dontSendNotification);
    }
    void paste()
    {
        const unsigned m = chosen();
        const auto list = to();
        if (m == 0 || list.empty()) return;
        ses.settings->setValue ("pasteStripModules", (int) m);
        for (int id : list) ses.model.pasteStrip (id, data, m, [] { return juce::Uuid().toString().toStdString(); });
        ses.changed();
        close();
    }
    void close() { if (auto* dw = findParentComponentOfClass<juce::DialogWindow>()) dw->exitModalState (0); }

    struct Target { std::vector<int> ids; bool group; };
    Session& ses;
    wing::JValue data;
    int srcId;
    std::vector<std::unique_ptr<juce::TextButton>> toggles;
    std::vector<unsigned> bits;
    std::vector<Target> targets;
    juce::TextButton allBtn, noneBtn, okBtn, cancelBtn;
    juce::Label title, what, where, note;
    juce::ComboBox targetBox;
};

// Obre el diàleg d'enganxar (si al porta-retalls hi ha una tira; si no, ho diu)
void pasteStripDialog (Session& ses)
{
    wing::JValue data; std::string from; int src = -1;
    if (! stripFromClipboard (ses, data, from, src))
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, U ("Enganxa una tira"),
                                                U ("No hi ha cap tira copiada. Copia-la primer: COPIA a la pàgina CANAL, o Canal → Copia la tira oberta (⇧⌘C)."));
        return;
    }
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (new PasteStripDialog (ses, std::move (data), from, src));
    o.dialogTitle = U ("Enganxa una tira");
    o.dialogBackgroundColour = m32ui::panel;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.launchAsync();
}

// SOLO d'una tira (no és de l'escena: Model::setSolo)
struct SoloButton : public juce::TextButton, public Bound
{
    SoloButton (Session& s, IdFn i) : juce::TextButton ("SOLO"), ses (s), id (std::move (i))
    {
        styleToggle (*this, soloCol);
        setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        onClick = [this] { ses.model.setSolo (id(), getToggleState()); ses.changed(); };
        refresh();
    }
    void refresh() override { setToggleState (ses.model.solo (id()), juce::dontSendNotification); }
    Session& ses; IdFn id;
};

// Desplegable: opcions de text ("A|B|C") o números (values), amb un títol petit a dalt (si n'hi ha)
struct MChoice : public juce::Component, public Bound
{
    MChoice (Session& s, IdFn i, std::string p, const juce::String& title, juce::StringArray opts, std::vector<double> values = {}, juce::StringArray shown = {})
        : ses (s), id (std::move (i)), path (std::move (p)), options (std::move (opts)), nums (std::move (values))
    {
        caption.setText (title, juce::dontSendNotification);
        caption.setFont (font (11.0f, true)); caption.setColour (juce::Label::textColourId, dimText);
        caption.setJustificationType (juce::Justification::centred);
        if (title.isNotEmpty()) addAndMakeVisible (caption);
        const auto& labels = shown.isEmpty() ? options : shown;
        for (int k = 0; k < labels.size(); ++k) box.addItem (labels[k], k + 1);
        box.onChange = [this]
        {
            if (updating) return;
            const int k = box.getSelectedId() - 1;
            if (k < 0) return;
            if (! nums.empty()) ses.model.setNum (id(), path, nums[(size_t) k]);
            else ses.model.setText (id(), path, options[k].toStdString());
            ses.changed();
        };
        addAndMakeVisible (box);
        refresh();
    }
    void refresh() override
    {
        if (box.isPopupActive()) return;
        updating = true;
        int sel = 0;
        if (! nums.empty())
        {
            const double v = ses.model.getNum (id(), path, -1e9);
            for (size_t k = 0; k < nums.size(); ++k) if (std::abs (nums[k] - v) < 1e-6) sel = (int) k + 1;
        }
        else sel = options.indexOf (S (ses.model.getText (id(), path))) + 1;
        box.setSelectedId (sel, juce::dontSendNotification);
        updating = false;
    }
    void resized() override
    {
        auto r = getLocalBounds();
        if (caption.isVisible()) caption.setBounds (r.removeFromTop (13));
        box.setBounds (r.withSizeKeepingCentre (r.getWidth(), std::min (24, r.getHeight())));
    }
    Session& ses; IdFn id; std::string path;
    juce::StringArray options; std::vector<double> nums;
    juce::Label caption; juce::ComboBox box; bool updating = false;
};

// Barra de nivell (fader de la WING, -oo a +10 dB): l'envio a una tira
struct MLevel : public juce::Slider, public Bound
{
    MLevel (Session& s, IdFn i, std::string p, juce::Colour c) : ses (s), id (std::move (i)), path (std::move (p))
    {
        setSliderStyle (juce::Slider::LinearBar);
        setTextBoxStyle (juce::Slider::TextBoxBelow, true, 60, 18);
        setRange (0.0, 1.0, 0.0);
        setDoubleClickReturnValue (true, 0.75);
        setColour (juce::Slider::trackColourId, c.withAlpha (0.55f));
        textFromValueFunction = [] (double v) { return dbText (posToDb (v)); };
        onValueChange = [this] { if (! updating) { ses.model.setNum (id(), path, posToDb (getValue())); ses.changed(); } };
        refresh();
    }
    void refresh() override
    {
        if (isMouseButtonDown()) return;
        updating = true;
        setValue (dbToPos (ses.model.getNum (id(), path, -144)), juce::dontSendNotification);
        updating = false;
    }
    Session& ses; IdFn id; std::string path; bool updating = false;
};

// ============================================================================================================
// Pàgina: es refà quan canvia l'estructura (sync) i es mou amb els mesuradors (tick)
// ============================================================================================================
class Page : public juce::Component
{
public:
    explicit Page (Session& s) : ses (s) { setOpaque (true); }
    virtual void sync() = 0;
    virtual void tick() {}
    std::function<void (int)> openStrip;              // (TIRES -> TIRA)
    Session& ses;
};

// ---- El color d'una tira (el que tria l'usuari: la tira queda tenyida, translúcida) -------------------------
// Els vius, i cada un matisat (més suau: menys saturat i una mica més fosc). FORT (colorStrong): el tenyit es veu més.
struct StripColour { const char* name; juce::uint32 argb; };
const std::vector<StripColour>& stripColours()
{
    static const std::vector<StripColour> c = {
        { "Vermell", 0xffe0412b }, { "Taronja", 0xffe8862a }, { "Groc", 0xffe8c547 }, { "Llima", 0xffa6d43a },
        { "Verd", 0xff3fbf6a }, { "Turquesa", 0xff3fbfb0 }, { "Cel", 0xff4fb3e8 }, { "Blau", 0xff3f6fe0 },
        { "Lila", 0xff8f6bd8 }, { "Rosa", 0xffe060b0 }, { "Marró", 0xffa0704a }, { "Gris", 0xffb0b4ba } };
    return c;
}
juce::Colour softColour (juce::Colour c) { return c.withMultipliedSaturation (0.5f).withMultipliedBrightness (0.88f); }
// Quant es veu el tenyit: el cos de la tira i la franja del nom (FORT: més)
struct Tint { float body, head; };
Tint stripTint (const mixer::Model& m, int id) { return m.colourStrong (id) ? Tint { 0.36f, 0.58f } : Tint { 0.16f, 0.28f }; }
// El color triat (transparent: cap)
juce::Colour stripColour (const mixer::Model& m, int id)
{
    const std::string c = m.colour (id);
    return c.empty() ? juce::Colours::transparentBlack : juce::Colour::fromString ("ff" + juce::String (c));
}
// El menú per triar-lo (sobre target)
void colourMenu (Session& ses, int id, juce::Component* target)
{
    juce::PopupMenu m;
    m.addSectionHeader (U ("Color de ") + S (ses.model.name (id)));
    const auto& cs = stripColours();
    const std::string now = ses.model.colour (id);
    auto hex = [] (juce::Colour c) { return c.toDisplayString (false).toStdString(); };
    for (int soft = 0; soft < 2; ++soft)
    {
        juce::PopupMenu sub;
        for (size_t k = 0; k < cs.size(); ++k)
        {
            const juce::Colour c = soft ? softColour (juce::Colour (cs[k].argb)) : juce::Colour (cs[k].argb);
            m.addColouredItem (soft * 20 + (int) k + 1, U (cs[k].name) + (soft ? U (" matisat") : juce::String()), c, true, now == hex (c));
        }
        if (soft == 0) m.addSeparator();
    }
    m.addSeparator();
    m.addItem (50, U ("FORT (el color es veu més)"), ! now.empty(), ses.model.colourStrong (id));
    m.addItem (100, U ("Sense color"), ! now.empty());
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target), [&ses, id, hex] (int r)
    {
        if (r <= 0 || ses.model.strip (id) == nullptr) return;
        const auto& cs2 = stripColours();
        if (r == 50) ses.model.setColourStrong (id, ! ses.model.colourStrong (id));
        else if (r == 100) ses.model.setColour (id, std::string());
        else
        {
            const juce::Colour c (cs2[(size_t) (r - 1) % 20].argb);
            ses.model.setColour (id, hex (r > 20 ? softColour (c) : c));
        }
        ses.changed();
    });
}

// ============================================================================================================
// GANGS (Model, "gangs"): tires que es mouen juntes. El diàleg (Canal -> Gangs..., o GANG a la pàgina CANAL): cada
// gang, el nom, el color, l'ON, què lliga i quines tires. Els canvis es fan de seguida (es poden desfer).
// ============================================================================================================
juce::Colour gangColour (const mixer::Model& m, int g)
{
    const std::string c = m.gangColour (g);
    return c.size() == 6 ? juce::Colour::fromString ("ff" + juce::String (c)) : wingAccent;
}
// Un gang nou (amb el següent color de la paleta): torna la posició
int newGang (Session& ses)
{
    const auto& cs = stripColours();
    const int n = ses.model.gangCount();
    static constexpr int order[] = { 6, 8, 1, 4, 9, 2, 5, 0, 7, 3, 10, 11 };        // (Cel, Lila, Taronja, Verd...: ben diferents)
    const juce::Colour c (cs[(size_t) order[n % 12] % cs.size()].argb);
    using M = mixer::Model;
    return ses.model.addGang ("GANG " + std::to_string (n + 1), c.toDisplayString (false).toStdString(), M::ModFader | M::ModMute);
}

class GangsDialog : public juce::Component
{
public:
    GangsDialog (Session& s, int g) : ses (s), sel (g)
    {
        using M = mixer::Model;
        const struct { unsigned bit; const char* name; const char* tip; juce::Colour col; } mods[] = {
            { M::ModInput,   "ENTRADA",    "Trim, fase i filtres LC / HC", m32ui::input },
            { M::ModGate,    "GATE",       "L'ON, el model i els valors (a les tires amb el mateix model)", m32ui::gate },
            { M::ModEq,      "EQ",         "L'ON i les bandes (les que tinguin totes: la banda 1 amb la banda 1...)", m32ui::eq },
            { M::ModDyn,     "DINÀMICA",   "L'ON, el model i els valors (a les tires amb el mateix model)", m32ui::dyn },
            { M::ModInserts, "INSERTS",    "L'ON, el MIX i els valors dels efectes (a les tires amb el mateix efecte o plugin a la mateixa posició)", juce::Colour (0xff9b7be0) },
            { M::ModDelay,   "DELAY",      "L'ON i el temps", delayCol },
            { M::ModSends,   "ENVIAMENTS", "Nivell, pan, ON i presa dels envios al mateix destí", busCol },
            { M::ModFader,   "FADER",      "El fader (en relatiu, com si estiguessin enganxats)", wingAccent },
            { M::ModPan,     "PAN",        "El pan (en relatiu)", wingAccent },
            { M::ModMute,    "MUTE",       "El mute", wingAccent },
        };
        for (const auto& m : mods)
        {
            auto b = std::make_unique<juce::TextButton> (U (m.name));
            styleToggle (*b, m.col);
            b->setTooltip (U (m.tip));
            b->onClick = [this] { if (has()) { ses.model.setGangMods (sel, chosen()); ses.changed(); refreshState(); } };
            bits.push_back (m.bit);
            addAndMakeVisible (*b);
            modBtns.push_back (std::move (b));
        }
        allBtn.setButtonText ("TOT");
        allBtn.onClick = [this] { if (has()) { ses.model.setGangMods (sel, M::kGangMods); ses.changed(); refreshState(); } };
        noneBtn.setButtonText ("CAP");
        noneBtn.onClick = [this] { if (has()) { ses.model.setGangMods (sel, 0); ses.changed(); refreshState(); } };

        title.setText ("GANGS", juce::dontSendNotification);
        title.setFont (font (15.0f, true));
        what.setText (U ("Què lliga:"), juce::dontSendNotification);
        which.setText (U ("Tires (clic: hi entra o en surt; una tira només pot ser d'un gang):"), juce::dontSendNotification);
        for (auto* l : { &what, &which }) { l->setFont (font (12.0f)); l->setColour (juce::Label::textColourId, dimText); }
        note.setText (U ("Quan toques una tira del gang, les altres fan el mateix moviment: els valors continus en relatiu (el fader, "
                         "en recorregut de fader: es mantenen les diferències), els botons i les opcions iguals. Les escenes no toquen els gangs."),
                      juce::dontSendNotification);
        note.setFont (font (11.0f));
        note.setColour (juce::Label::textColourId, dimText);
        note.setJustificationType (juce::Justification::topLeft);
        for (auto* c : std::initializer_list<juce::Component*> { &allBtn, &noneBtn, &title, &what, &which, &note, &addBtn, &delBtn, &nameEd, &colourBtn, &onBtn, &closeBtn, &view })
            addAndMakeVisible (*c);

        addBtn.setButtonText (U ("+ GANG NOU"));
        addBtn.onClick = [this] { sel = newGang (ses); ses.changed(); build(); };
        delBtn.setButtonText (U ("ESBORRA"));
        delBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff5a2420));
        delBtn.setTooltip (U ("Esborra aquest gang (les tires es queden com són)"));
        delBtn.onClick = [this] { if (has()) { ses.model.removeGang (sel); sel = std::min (sel, ses.model.gangCount() - 1); ses.changed(); build(); } };
        nameEd.setTextToShowWhenEmpty (U ("nom del gang"), dimText);
        nameEd.onTextChange = [this] { if (has()) { ses.model.setGangName (sel, nameEd.getText().toStdString()); ses.changed(); buildList(); } };
        colourBtn.setButtonText ("COLOR");
        colourBtn.onClick = [this] { colourMenu(); };
        onBtn.setButtonText ("ON");
        styleToggle (onBtn, wingAccent);
        onBtn.setTooltip (U ("Apagat, cada tira es mou sola (el gang es queda com és)"));
        onBtn.onClick = [this] { if (has()) { ses.model.setGangOn (sel, onBtn.getToggleState()); ses.changed(); buildList(); } };
        closeBtn.setButtonText ("Tanca");
        closeBtn.onClick = [this] { if (auto* dw = findParentComponentOfClass<juce::DialogWindow>()) dw->exitModalState (0); };

        // les tires, en l'ordre de CANALS -> TOTS
        for (int id : ses.model.allOrder())
        {
            auto b = std::make_unique<juce::TextButton> (S (ses.model.name (id)));
            b->onClick = [this, id]
            {
                if (! has()) return;
                auto list = ses.model.gangStrips (sel);
                const auto it = std::find (list.begin(), list.end(), id);
                if (it != list.end()) list.erase (it); else list.push_back (id);
                ses.model.setGangStrips (sel, list);
                ses.changed();
                refreshState();
            };
            grid.addAndMakeVisible (*b);
            stripIds.push_back (id);
            stripBtns.push_back (std::move (b));
        }
        view.setViewedComponent (&grid, false);
        view.setScrollBarsShown (true, false);
        if (ses.model.gangCount() == 0) { sel = newGang (ses); ses.changed(); }      // (sense cap: en fa un, per començar)
        build();
        setSize (800, 560);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (panel);
        g.setColour (juce::Colours::white.withAlpha (0.08f));
        g.fillRect (listArea.getRight() + 10, listArea.getY(), 1, listArea.getHeight());
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (14, 12);
        title.setBounds (r.removeFromTop (24));
        r.removeFromTop (6);
        auto bottom = r.removeFromBottom (30);
        closeBtn.setBounds (bottom.removeFromRight (110));
        r.removeFromBottom (8);
        note.setBounds (r.removeFromBottom (32));
        r.removeFromBottom (6);
        // a l'esquerra, els gangs
        listArea = r.removeFromLeft (170);
        {
            auto l = listArea;
            delBtn.setBounds (l.removeFromBottom (26));
            l.removeFromBottom (6);
            addBtn.setBounds (l.removeFromBottom (26));
            l.removeFromBottom (8);
            for (auto& b : gangBtns) { b->setBounds (l.removeFromTop (28)); l.removeFromTop (4); }
        }
        r.removeFromLeft (21);
        auto top = r.removeFromTop (28);
        nameEd.setBounds (top.removeFromLeft (240).reduced (0, 2));
        top.removeFromLeft (8);
        colourBtn.setBounds (top.removeFromLeft (80).reduced (0, 1));
        top.removeFromLeft (8);
        onBtn.setBounds (top.removeFromLeft (60).reduced (0, 1));
        r.removeFromTop (10);
        auto h = r.removeFromTop (22);
        noneBtn.setBounds (h.removeFromRight (54).reduced (0, 1));
        h.removeFromRight (6);
        allBtn.setBounds (h.removeFromRight (54).reduced (0, 1));
        what.setBounds (h);
        r.removeFromTop (6);
        for (int row = 0; row < 2; ++row)
        {
            auto line = r.removeFromTop (30);
            const int w = (line.getWidth() - 4 * 6) / 5;
            for (int c = 0; c < 5 && row * 5 + c < (int) modBtns.size(); ++c) { modBtns[(size_t) (row * 5 + c)]->setBounds (line.removeFromLeft (w)); line.removeFromLeft (6); }
            r.removeFromTop (6);
        }
        r.removeFromTop (6);
        which.setBounds (r.removeFromTop (20));
        r.removeFromTop (4);
        view.setBounds (r);
        const int cols = 7, gap = 5, bw = (r.getWidth() - 14 - (cols - 1) * gap) / cols, bh = 26;
        for (size_t k = 0; k < stripBtns.size(); ++k)
            stripBtns[k]->setBounds ((int) (k % cols) * (bw + gap), (int) (k / cols) * (bh + gap), bw, bh);
        grid.setSize (r.getWidth() - 14, (int) ((stripBtns.size() + cols - 1) / cols) * (bh + gap));
    }

private:
    bool has() const { return sel >= 0 && sel < ses.model.gangCount(); }
    unsigned chosen() const
    {
        unsigned m = 0;
        for (size_t k = 0; k < modBtns.size(); ++k) if (modBtns[k]->getToggleState()) m |= bits[k];
        return m;
    }
    void build() { buildList(); refreshState(); }
    // la llista de l'esquerra: un botó per gang (el color, el nom i quantes tires)
    void buildList()
    {
        gangBtns.clear();
        for (int g = 0; g < ses.model.gangCount(); ++g)
        {
            const auto c = gangColour (ses.model, g);
            const bool on = ses.model.gangOn (g);
            auto b = std::make_unique<juce::TextButton> (S (ses.model.gangName (g)) + "  (" + juce::String ((int) ses.model.gangStrips (g).size()) + ")"
                                                         + (on ? juce::String() : U ("  OFF")));
            b->setColour (juce::TextButton::buttonColourId, c.withAlpha (g == sel ? 0.85f : on ? 0.3f : 0.12f));
            b->setColour (juce::TextButton::textColourOffId, g == sel ? juce::Colours::black : text);
            b->onClick = [this, g] { sel = g; build(); };
            addAndMakeVisible (*b);
            gangBtns.push_back (std::move (b));
        }
        resized();
        repaint();
    }
    void refreshState()
    {
        const bool h = has();
        for (auto* c : std::initializer_list<juce::Component*> { &nameEd, &colourBtn, &onBtn, &allBtn, &noneBtn, &delBtn, &view })
            c->setEnabled (h);
        for (auto& b : modBtns) b->setEnabled (h);
        if (! h) return;
        if (! nameEd.hasKeyboardFocus (true)) nameEd.setText (S (ses.model.gangName (sel)), false);
        const auto gc = gangColour (ses.model, sel);
        colourBtn.setColour (juce::TextButton::buttonColourId, gc.withAlpha (0.8f));
        onBtn.setToggleState (ses.model.gangOn (sel), juce::dontSendNotification);
        const unsigned m = ses.model.gangMods (sel);
        for (size_t k = 0; k < modBtns.size(); ++k) modBtns[k]->setToggleState ((m & bits[k]) != 0, juce::dontSendNotification);
        for (size_t k = 0; k < stripBtns.size(); ++k)
        {
            const int id = stripIds[k], g = ses.model.gangOf (id);
            auto& b = *stripBtns[k];
            const auto kc = kindColour (ses.model.kind (id));
            if (g == sel)
            {
                b.setColour (juce::TextButton::buttonColourId, gc.withAlpha (0.85f));
                b.setColour (juce::TextButton::textColourOffId, juce::Colours::black);
                b.setTooltip (kindName (ses.model.kind (id)) + U (": és d'aquest gang (clic: en surt)"));
            }
            else
            {
                b.setColour (juce::TextButton::buttonColourId, g >= 0 ? gangColour (ses.model, g).withAlpha (0.22f) : panel.brighter (0.12f));
                b.setColour (juce::TextButton::textColourOffId, g >= 0 ? dimText : kc.brighter (0.3f));
                b.setTooltip (kindName (ses.model.kind (id)) + (g >= 0 ? U (": és de ") + S (ses.model.gangName (g)) + U (" (clic: passa a aquest)")
                                                                     : U (": clic per afegir-la al gang")));
            }
        }
        buildListLabelsOnly();
    }
    // (el nombre de tires de cada gang, sense refer els botons)
    void buildListLabelsOnly()
    {
        for (int g = 0; g < (int) gangBtns.size() && g < ses.model.gangCount(); ++g)
            gangBtns[(size_t) g]->setButtonText (S (ses.model.gangName (g)) + "  (" + juce::String ((int) ses.model.gangStrips (g).size()) + ")"
                                                 + (ses.model.gangOn (g) ? juce::String() : U ("  OFF")));
    }
    void colourMenu()
    {
        if (! has()) return;
        juce::PopupMenu m;
        const auto& cs = stripColours();
        for (int soft = 0; soft < 2; ++soft)
        {
            for (size_t k = 0; k < cs.size(); ++k)
            {
                const juce::Colour c = soft ? softColour (juce::Colour (cs[k].argb)) : juce::Colour (cs[k].argb);
                m.addColouredItem (soft * 20 + (int) k + 1, U (cs[k].name) + (soft ? U (" matisat") : juce::String()), c);
            }
            if (soft == 0) m.addSeparator();
        }
        juce::Component::SafePointer<GangsDialog> self (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&colourBtn), [self] (int r)
        {
            if (self == nullptr || r <= 0 || ! self->has()) return;
            const juce::Colour c (stripColours()[(size_t) (r - 1) % 20].argb);
            self->ses.model.setGangColour (self->sel, (r > 20 ? softColour (c) : c).toDisplayString (false).toStdString());
            self->ses.changed();
            self->build();
        });
    }

    Session& ses;
    int sel;
    std::vector<std::unique_ptr<juce::TextButton>> modBtns, gangBtns, stripBtns;
    std::vector<unsigned> bits;
    std::vector<int> stripIds;
    juce::TextButton allBtn, noneBtn, addBtn, delBtn, colourBtn, onBtn, closeBtn;
    juce::TextEditor nameEd;
    juce::Label title, what, which, note;
    juce::Viewport view;
    juce::Component grid;
    juce::Rectangle<int> listArea;
};

void gangsDialog (Session& ses, int g = 0)
{
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (new GangsDialog (ses, g));
    o.dialogTitle = "GANGS";
    o.dialogBackgroundColour = m32ui::panel;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.launchAsync();
}
// GANG a la pàgina CANAL: a quin gang és la tira (entrar-hi, sortir-ne, un de nou) i el diàleg
void gangMenu (Session& ses, int id, juce::Component* target)
{
    juce::PopupMenu m;
    const int now = ses.model.gangOf (id);
    m.addSectionHeader (U ("Gang de ") + S (ses.model.name (id)));
    for (int g = 0; g < ses.model.gangCount(); ++g)
        m.addColouredItem (g + 1, S (ses.model.gangName (g)) + "  (" + juce::String ((int) ses.model.gangStrips (g).size()) + ")", gangColour (ses.model, g), true, g == now);
    if (ses.model.gangCount() > 0) m.addSeparator();
    m.addItem (1000, U ("Un gang nou amb aquesta tira"));
    m.addItem (1001, U ("Treu-la del gang"), now >= 0);
    m.addSeparator();
    m.addItem (1002, U ("Gangs..."));
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target), [&ses, id] (int r)
    {
        if (r <= 0 || ses.model.strip (id) == nullptr) return;
        const int now2 = ses.model.gangOf (id);
        if (r == 1002) { gangsDialog (ses, std::max (0, now2)); return; }
        if (r == 1001 && now2 >= 0)
        {
            auto list = ses.model.gangStrips (now2);
            list.erase (std::remove (list.begin(), list.end(), id), list.end());
            ses.model.setGangStrips (now2, list);
        }
        else if (r == 1000) ses.model.setGangStrips (newGang (ses), { id });
        else if (r >= 1 && r <= ses.model.gangCount() && r - 1 != now2)
        {
            auto list = ses.model.gangStrips (r - 1);
            list.push_back (id);
            ses.model.setGangStrips (r - 1, list);
        }
        ses.changed();
    });
}

// ============================================================================================================
// TIRES: totes les tires, com la pàgina CANALS de la WING
// ============================================================================================================
class StripsPage : public Page
{
public:
    // Els bancs (com a la WING): tots, o només una mena de canal
    enum Bank { All = 0, Channels, Buses, MainsMtx, NumBanks };

    explicit StripsPage (Session& s) : Page (s)
    {
        bank = juce::jlimit (0, NumBanks - 1, ses.settings->getIntValue ("mixerBank", All));
        for (int k = 0; k < NumBanks; ++k)
        {
            bankBtn[k].setColour (juce::TextButton::buttonOnColourId, wingAccent);
            bankBtn[k].onClick = [this, k] { bank = k; ses.settings->setValue ("mixerBank", k); sync(); };
            addAndMakeVisible (bankBtn[k]);
        }
        // ORDENA: només amb aquest botó encès es pot canviar l'ordre arrossegant (si no, el nom només obre el canal)
        styleToggle (orderBtn, wingAccent);
        orderBtn.setTooltip (U ("Encès: arrossega el nom d'un canal per canviar-ne l'ordre (a TOTS, on vulguis; als altres bancs, dins del seu grup)"));
        orderBtn.onClick = [this] { ordering = orderBtn.getToggleState(); updateHint(); content.repaint(); for (auto& c : strips) c->repaint(); };
        addAndMakeVisible (orderBtn);
        // PER GRUPS: TOTS torna a l'ordre per grups (només amb ORDENA, a TOTS, si se n'ha fet un de lliure)
        groupsBtn.setTooltip (U ("TOTS torna a anar per grups: canals, busos, mains, matrius"));
        groupsBtn.onClick = [this] { juce::MessageManager::callAsync ([this] { ses.model.clearAllOrder(); ses.changed(); }); };
        addChildComponent (groupsBtn);
        // l'scroll de cada banc: es recorda (també entre sessions)
        {
            const auto xs = juce::StringArray::fromTokens (ses.settings->getValue ("mixerScroll"), ",", "");
            for (int k = 0; k < NumBanks && k < xs.size(); ++k) scrollX[k] = std::max (0, xs[k].getIntValue());
        }
        view.moved = [this]
        {
            if (restoring || ! isShowing() || strips.empty()) return;
            const int x = view.getViewPositionX();
            if (x == scrollX[bank]) return;
            scrollX[bank] = x;
            ses.settings->setValue ("mixerScroll", juce::String (scrollX[0]) + "," + juce::String (scrollX[1]) + "," + juce::String (scrollX[2]) + "," + juce::String (scrollX[3]));
        };
        // SOF (Sends On Fader): tria un bus (també els subgrups) o una matriu; els faders passen a ser els seus envios
        // (el botó SOF l'encén o l'apaga amb el bus triat al desplegable; canviar el bus amb el SOF encès hi salta)
        sofBtn.setClickingTogglesState (false);
        sofBtn.setTooltip (U ("SOF (Sends On Fader): els faders de la pàgina fan els envios al bus o la matriu del desplegable. "
                              "En un subgrup, els faders queden bloquejats i només s'encén o s'apaga l'envio."));
        sofBtn.onClick = [this] { setSof (sof >= 0 ? -1 : sofChoice); };
        addAndMakeVisible (sofBtn);
        sofBox.setTextWhenNoChoicesAvailable (U ("(cap bus ni matriu)"));
        sofBox.setTooltip (U ("El bus, subgrup o matriu del SOF"));
        sofBox.onChange = [this]
        {
            if (updatingSof || sofBox.getSelectedId() <= 0) return;
            sofChoice = sofBox.getSelectedId();
            if (sof >= 0) setSof (sofChoice); else fillSofBox();
        };
        addAndMakeVisible (sofBox);
        updateHint();
        hint.setFont (font (11.0f)); hint.setColour (juce::Label::textColourId, dimText);
        hint.setJustificationType (juce::Justification::centredRight);
        addAndMakeVisible (hint);
        view.setViewedComponent (&content, false);
        view.setScrollBarsShown (false, true);
        addAndMakeVisible (view);
    }
    void paint (juce::Graphics& g) override { g.fillAll (bg); }
    void resized() override
    {
        auto r = getLocalBounds().reduced (6, 4);
        auto row = r.removeFromTop (28);
        for (int k = 0; k < NumBanks; ++k) { bankBtn[k].setBounds (row.removeFromLeft (150)); row.removeFromLeft (4); }
        row.removeFromLeft (8);
        orderBtn.setBounds (row.removeFromLeft (96));
        row.removeFromLeft (4);
        groupsBtn.setBounds (row.removeFromLeft (90));
        row.removeFromLeft (8);
        sofBtn.setBounds (row.removeFromLeft (64));
        row.removeFromLeft (4);
        sofBox.setBounds (row.removeFromLeft (190));
        row.removeFromLeft (8);
        hint.setBounds (row);
        r.removeFromTop (4);
        restoring = true;
        view.setBounds (r);
        layout();
        restoreScroll();
    }
    void visibilityChanged() override { if (isVisible()) restoreScroll(); }

    void sync() override
    {
        // els noms dels bancs, amb quants canals hi ha
        int n[NumBanks] {};
        for (int id : ses.model.stripIds()) { ++n[All]; ++n[bankOf (ses.model.kind (id))]; }
        static const char* names[NumBanks] = { "TOTS", "CANALS", "BUSOS", "MAINS · MATRIUS" };
        for (int k = 0; k < NumBanks; ++k)
        {
            bankBtn[k].setButtonText (U (names[k]) + "  (" + juce::String (n[k]) + ")");
            bankBtn[k].setToggleState (k == bank, juce::dontSendNotification);
        }
        std::string sig = std::to_string (bank) + ":";
        for (int id : visible()) sig += std::to_string (id) + ",";
        if (sig != built)
        {
            built = sig;
            strips.clear();
            content.removeAllChildren();
            restoring = true;
            for (int id : visible())
            {
                auto c = std::make_unique<Strip> (*this, id);
                content.addAndMakeVisible (*c);
                strips.push_back (std::move (c));
            }
            layout();
            restoreScroll();
        }
        groupsBtn.setVisible (bank == All && ordering && ses.model.hasAllOrder());
        // un SOF d'una tira que ja no hi és: s'apaga
        if (sof >= 0 && ses.model.strip (sof) == nullptr) sof = -1;
        followCue();
        fillSofBox();
        updateHint();
        for (auto& c : strips) c->refresh();
    }
    void tick() override { for (auto& c : strips) c->tick(); }
    void setBank (int b) { bank = juce::jlimit (0, NumBanks - 1, b); sync(); }
    // SOF: els faders de la pàgina són els envios a aquest bus o matriu (-1: cap)
    void setSof (int target)
    {
        sof = target;
        if (target >= 0) sofChoice = target;
        followCue();
        fillSofBox();
        updateHint();
        for (auto& c : strips) c->refresh();
    }
    // SOF > CUE (E/S -> EL TEU MONITOR): amb el SOF encès, el SOLO del bus o la matriu del SOF; en acabar el SOF, canviar
    // de bus o apagar l'opció, es treu. Només el que ha encès el SOF: si ja hi tenies el SOLO, es queda.
    void followCue()
    {
        const int want = sof >= 0 && ses.model.getFlag (mixer::kMonitorId, "sofCue") ? sof : -1;
        if (want == cueFor) return;
        cueFor = want;
        bool touched = false;
        if (cued >= 0 && ses.model.solo (cued)) { ses.model.setSolo (cued, false); touched = true; }
        cued = -1;
        if (want >= 0 && ! ses.model.solo (want)) { ses.model.setSolo (want, true); cued = want; touched = true; }
        if (touched) ses.changed();                         // (els botons SOLO i el monitor: a la propera sincronització)
    }
    // El desplegable del SOF: els busos (els subgrups, marcats) i les matrius (id del desplegable = id de la tira). El
    // botó SOF, encès si n'hi ha un d'actiu, del color del bus.
    void fillSofBox()
    {
        updatingSof = true;
        std::string sig;
        std::vector<int> targets;
        for (int id : ses.model.stripIds())
            if (const Kind k = ses.model.kind (id); k == Kind::Bus || k == Kind::Matrix)
            {
                targets.push_back (id);
                sig += std::to_string (id) + ses.model.name (id) + ses.model.getText (id, "mode") + ",";
            }
        if (sig != sofSig)
        {
            sofSig = sig;
            sofBox.clear (juce::dontSendNotification);
            for (int id : targets)
            {
                const Kind k = ses.model.kind (id);
                const bool sub = k == Kind::Bus && ses.model.getText (id, "mode") == "sub";
                sofBox.addItem (S (ses.model.name (id)) + (sub ? U ("  (subgrup)") : k == Kind::Matrix ? U ("  (matriu)") : juce::String()), id);
            }
        }
        if (std::find (targets.begin(), targets.end(), sofChoice) == targets.end()) sofChoice = targets.empty() ? -1 : targets.front();
        sofBox.setSelectedId (sofChoice > 0 ? sofChoice : 0, juce::dontSendNotification);
        const auto c = sofChoice > 0 ? kindColour (ses.model.kind (sofChoice)) : wingAccent;
        styleToggle (sofBtn, c);
        sofBtn.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        sofBtn.setToggleState (sof >= 0, juce::dontSendNotification);
        sofBtn.setEnabled (sofChoice > 0);
        sofBox.setColour (juce::ComboBox::backgroundColourId, sof >= 0 ? c.withAlpha (0.45f) : panel);
        updatingSof = false;
    }
    void setOrdering (bool on) { orderBtn.setToggleState (on, juce::dontSendNotification); ordering = on; updateHint(); for (auto& c : strips) c->repaint(); }
    int scrollOf (int b) const { return scrollX[b]; }
    // Un canal nou: si el banc d'ara no el mostra, el banc on surt
    void reveal (int id)
    {
        if (ses.model.strip (id) == nullptr || bank == All || bankOf (ses.model.kind (id)) == bank) return;
        bank = bankOf (ses.model.kind (id));
        ses.settings->setValue ("mixerBank", bank);
    }

private:
    static constexpr int kW = 86;
    void updateHint()
    {
        if (sof >= 0 && ! ordering)
        {
            const bool sub = ses.model.kind (sof) == Kind::Bus && ses.model.getText (sof, "mode") == "sub";
            hint.setText (sub ? U ("SOF ") + S (ses.model.name (sof)) + U (" (subgrup): el botó de sota encén o apaga l'envio; el fader és el del canal (bloquejat).")
                              : U ("SOF ") + S (ses.model.name (sof)) + U (": els faders són els envios; el botó de sota els encén, apaga o crea (a -oo). Torna a prémer SOF per acabar."),
                          juce::dontSendNotification);
            hint.setColour (juce::Label::textColourId, kindColour (ses.model.kind (sof)));
            return;
        }
        groupsBtn.setVisible (bank == All && ordering && ses.model.hasAllOrder());
        hint.setText (ordering ? (bank == All ? U ("ORDENA: arrossega el nom d'un canal on vulguis (a TOTS es poden barrejar canals i busos). Torna a prémer ORDENA per acabar.")
                                              : U ("ORDENA: arrossega el nom d'un canal on vulguis (dins del seu grup). Torna a prémer ORDENA per acabar."))
                               : U ("Clic al nom: obre el canal. Clic dret: el color. Per canviar l'ordre, encén ORDENA."), juce::dontSendNotification);
        hint.setColour (juce::Label::textColourId, ordering ? wingAccent : dimText);
    }
    static int bankOf (Kind k) { return k == Kind::Channel ? Channels : k == Kind::Bus ? Buses : MainsMtx; }
    std::vector<int> visible() const
    {
        if (bank == All) return ses.model.allOrder();                 // (TOTS: l'ordre lliure, si n'hi ha)
        std::vector<int> v;
        for (int id : ses.model.stripIds()) if (bankOf (ses.model.kind (id)) == bank) v.push_back (id);
        return v;
    }
    // Torna a l'scroll que tenia el banc (després de refer les tires o de tornar a la pàgina)
    void restoreScroll()
    {
        restoring = true;
        view.setViewPosition (scrollX[bank], 0);
        restoring = false;
    }
    void layout()
    {
        const int h = std::max (300, view.getHeight() - 10);
        int x = 0;
        for (auto& c : strips) { c->setBounds (x, 0, kW - 2, h); x += kW; }
        content.setSize (std::max (x + kW, 10), h);
    }

    // Arrossegar un canal: la línia on anirà (x dins del contingut) i deixar-lo anar
    // (a TOTS, on sigui; als altres bancs, només dins del seu grup: canals, busos, mains o matrius)
    int dropSlot (int id, float x) const
    {
        const auto v = visible();
        if (bank == All) return juce::jlimit (0, (int) v.size(), juce::roundToInt (x / (float) kW));
        const Kind kd = ses.model.kind (id);
        int a = (int) v.size(), b = 0;
        for (int i = 0; i < (int) v.size(); ++i) if (ses.model.kind (v[(size_t) i]) == kd) { a = std::min (a, i); b = i + 1; }
        return juce::jlimit (std::min (a, b), b, juce::roundToInt (x / (float) kW));
    }
    void dragTo (int id, float x) { content.marker = dropSlot (id, x); content.repaint(); }
    void dropAt (int id, float x)
    {
        content.marker = -1; content.repaint();
        const auto v = visible();
        const int k = dropSlot (id, x);
        if (bank == All)
        {
            // TOTS: l'ordre lliure (el del model, per grups, no canvia)
            const int at = (int) (std::find (v.begin(), v.end(), id) - v.begin());
            const int to = at < k ? k - 1 : k;
            if (at >= (int) v.size() || to == at) return;
            juce::MessageManager::callAsync ([this, id, to] { ses.model.moveInAll (id, to); ses.changed(); });
            return;
        }
        const int from = ses.model.indexOf (id);
        if (from < 0 || v.empty()) return;
        int pos = k < (int) v.size() ? ses.model.indexOf (v[(size_t) k]) : ses.model.indexOf (v.back()) + 1;
        if (from < pos) --pos;
        if (pos == from) return;
        juce::MessageManager::callAsync ([this, id, pos] { ses.model.moveStrip (id, pos); ses.changed(); });
    }
    struct Content : public juce::Component
    {
        int marker = -1;
        void paintOverChildren (juce::Graphics& g) override
        {
            if (marker < 0) return;
            g.setColour (wingAccent);
            g.fillRect ((float) (marker * kW) - 2.0f, 0.0f, 3.0f, (float) getHeight());
        }
    };

    class Strip : public juce::Component
    {
    public:
        Strip (StripsPage& p, int i) : page (p), ses (p.ses), id (i)
        {
            fader.setSliderStyle (juce::Slider::LinearVertical);
            fader.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
            fader.setRange (0.0, 1.0, 0.0);
            fader.setDoubleClickReturnValue (true, 0.75);
            // el fader: el del canal o, amb un SOF encès, el nivell del seu envio a aquell bus o matriu (faderPath)
            fader.onValueChange = [this] { if (! updating && ! faderPath.empty()) { ses.model.setNum (id, faderPath, posToDb (fader.getValue())); ses.changed(); repaint (dbArea); } };
            addAndMakeVisible (fader);
            pan.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            pan.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
            pan.setRange (-100.0, 100.0, 1.0);
            pan.setDoubleClickReturnValue (true, 0.0);
            pan.setColour (juce::Slider::rotarySliderFillColourId, wingAccent);
            pan.onValueChange = [this] { if (! updating) { ses.model.setNum (id, "pan", pan.getValue()); ses.changed(); } };
            addAndMakeVisible (pan);
            styleToggle (muteBtn, mute);
            muteBtn.onClick = [this] { ses.model.setFlag (id, "mute", muteBtn.getToggleState()); ses.changed(); repaint(); };
            addAndMakeVisible (muteBtn);
            addAndMakeVisible (soloBtn);
            // SOF: l'envio d'aquesta tira al bus o la matriu triats (encès / apagat; si no n'hi ha, el crea a -oo)
            sendBtn.setClickingTogglesState (false);
            sendBtn.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
            sendBtn.onClick = [this]
            {
                const int t = sofTarget;
                if (t < 0) return;
                const int k = ses.model.sendIndex (id, t);
                if (k < 0) { if (ses.model.canSend (id, t)) ses.model.addSend (id, t, -144.0f, mixer::TapPost); }   // (a -oo: el pujaràs tu)
                else ses.model.setFlag (id, ses.model.sendPath (id, t) + "/on", ! ses.model.getFlag (id, ses.model.sendPath (id, t) + "/on"));
                ses.changed();
            };
            addChildComponent (sendBtn);
        }
        void refresh()
        {
            updating = true;
            // SOF: quin valor fa el fader i què diu el botó de l'envio
            const int sof = page.sof;
            const int before = sofTarget;
            sofTarget = sof >= 0 && sof != id ? sof : -1;
            sofSub = sofTarget >= 0 && ses.model.kind (sofTarget) == Kind::Bus && ses.model.getText (sofTarget, "mode") == "sub";
            sending = sendOn = false;
            locked = false;
            if (sofTarget >= 0)
            {
                const int k = ses.model.sendIndex (id, sofTarget);
                sending = k >= 0;
                sendOn = sending && ses.model.getFlag (id, ses.model.sendPath (id, sofTarget) + "/on");
                if (sofSub) { faderPath = "fdr"; locked = true; }                    // subgrup: el fader del canal, bloquejat
                else faderPath = sending ? ses.model.sendPath (id, sofTarget) + "/lvl" : std::string();
                const auto sc = kindColour (ses.model.kind (sofTarget));
                styleToggle (sendBtn, sc);
                sendBtn.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
                sendBtn.setButtonText (S (ses.model.name (sofTarget)));
                sendBtn.setToggleState (sendOn, juce::dontSendNotification);
                const bool can = sending || ses.model.canSend (id, sofTarget);
                sendBtn.setEnabled (can);
                sendBtn.setTooltip (! can ? U ("No hi pot enviar (faria un bucle)")
                                          : ! sending ? U ("No hi envia: clic per crear l'envio (a -oo; el puges amb el fader)")
                                          : sendOn ? U ("Envio encès: clic per apagar-lo") : U ("Envio apagat: clic per encendre'l"));
            }
            else faderPath = "fdr";
            sendBtn.setVisible (sofTarget >= 0);
            fader.setEnabled (! faderPath.empty() && ! locked);
            fader.setAlpha (faderPath.empty() ? 0.35f : locked ? 0.6f : 1.0f);
            if (before != sofTarget) resized();
            if (! fader.isMouseButtonDown())
                fader.setValue (faderPath.empty() ? 0.0 : dbToPos (ses.model.getNum (id, faderPath, sofTarget >= 0 && ! locked ? -144 : 0)), juce::dontSendNotification);   // (sense envio: a baix)
            if (! pan.isMouseButtonDown()) pan.setValue (ses.model.getNum (id, "pan", 0), juce::dontSendNotification);
            muteBtn.setToggleState (ses.model.getFlag (id, "mute"), juce::dontSendNotification);
            soloBtn.refresh();
            updating = false;
            repaint();
        }
        void tick()
        {
            if (auto m = ses.engine.meters (id))
            {
                hold = std::max (takePeak (m->postL), hold * 0.85f);
                holdR = std::max (takePeak (m->postR), holdR * 0.85f);
                dynGr = std::max (takePeak (m->dynGr), dynGr * 0.85f);
                gateGr = m->gateGr.load (std::memory_order_relaxed);      // (la d'ara: segueix els temps de la porta)
            }
            // només el que ha canviat, cada zona per separat (la unió és gairebé tota la tira: l'escala del fader, el nom i
            // els botons es tornarien a pintar 30 vegades per segon, i el text és el que més costa)
            auto moved = [] (float now, float& shown, float step) { if (std::abs (now - shown) < step) return false; shown = now; return true; };
            const bool m1 = moved (hold, shownHold, 1.0e-5f), m2 = moved (holdR, shownHoldR, 1.0e-5f);
            if (m1 || m2) repaint (meterArea);
            const bool f1 = moved (gateGr, shownGateGr, 0.05f), f2 = moved (dynGr, shownDynGr, 0.05f);
            if (f1 || f2) repaint (flagArea);
        }
        void paint (juce::Graphics& g) override
        {
            const Kind k = ses.model.kind (id);
            const auto col = kindColour (k);
            const bool sel = ses.selected == id;
            g.setColour (panel);
            g.fillRoundedRectangle (getLocalBounds().toFloat(), 5.0f);
            // el color triat: tota la tira tenyida, translúcida (una mica més a dalt, al nom)
            if (const auto uc = stripColour (ses.model, id); ! uc.isTransparent())
            {
                const Tint t = stripTint (ses.model, id);
                g.setColour (uc.withAlpha (t.body));
                g.fillRoundedRectangle (getLocalBounds().toFloat(), 5.0f);
                g.setColour (uc.withAlpha (t.head));
                g.fillRoundedRectangle (getLocalBounds().toFloat().removeFromTop ((float) header.getBottom() + 2.0f), 5.0f);
            }
            if (sel) { g.setColour (col.withAlpha (0.7f)); g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 5.0f, 1.5f); }
            g.setColour (col);
            g.fillRoundedRectangle (getLocalBounds().toFloat().removeFromTop (3.0f), 1.5f);
            // (cada zona, només si toca el que es repinta: els mesuradors es repinten 30 vegades per segon, i el text costa
            // encara que quedi fora del retall. Amb JUCE_COREGRAPHICS_RENDER_WITH_MULTIPLE_PAINT_CALLS cada zona arriba sola.)
            if (page.ordering)
            {
                // (ORDENA: la vora del color de l'ordre i una nansa per arrossegar)
                g.setColour (wingAccent.withAlpha (0.55f));
                g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 5.0f, 1.2f);
                if (g.clipRegionIntersects (header))
                {
                    g.setColour (wingAccent); g.setFont (font (12.0f, true));
                    g.drawText (U ("⇆"), header.withHeight (16).removeFromRight (14), juce::Justification::centred);
                }
            }
            if (g.clipRegionIntersects (header.getUnion (info))) paintTop (g, k, col);
            paintMini (g);
            if (g.clipRegionIntersects (meterArea))
                drawFaderMeter (g, meterArea.toFloat(), fader, hold, holdR, true, muteBtn.getToggleState());
            if (! g.clipRegionIntersects (fader.getBounds().expanded (1, 2).getUnion (dbArea))) return;
            if (sofTarget >= 0)
            {
                // SOF: el fader és l'envio (el color del bus o la matriu); en un subgrup, el del canal, bloquejat
                const auto sc = kindColour (ses.model.kind (sofTarget));
                const bool live = sending && sendOn;
                g.setColour (sc.withAlpha (live ? 0.16f : 0.05f));
                g.fillRect (fader.getBounds().expanded (1, 2));
                g.setColour (live ? sc : dimText); g.setFont (font (9.0f, true));
                const juce::String t = ! sending ? U ("no hi envia")
                                     : sofSub ? U ("SUBGRUP") + (sendOn ? juce::String() : U (" (OFF)"))
                                     : dbText (posToDb (fader.getValue())) + (sendOn ? juce::String() : U (" (OFF)"));
                g.drawFittedText (t, dbArea, juce::Justification::centred, 1);
                drawFaderScale (g, fader);
            }
            else
            {
                drawFaderScale (g, fader);
                // la MESCLA AUTOMÀTICA: una A verda si el mescla (amb la fletxa cap on el mou; A×, apagada: no arriba al main)
                // i, a la dreta, el retoc a mà (llavors el valor, sense "dB", perquè hi càpiga)
                const auto a = k == Kind::Channel && ses.autoMixOn() ? ses.autoMixCh (id) : Session::AutoMixCh {};
                const bool marks = a.state == 1 || a.state == 3 || (a.state >= 0 && std::abs (a.offset) >= 0.5);
                juce::String v = dbText (posToDb (fader.getValue()));
                if (marks && v.endsWith (" dB")) v = v.dropLastCharacters (3);
                g.setColour (text); g.setFont (font (10.0f));
                g.drawText (v, dbArea, juce::Justification::centred);
                if (marks)
                    {
                        const juce::Colour green (0xff3fbf6a);
                        g.setFont (font (9.0f, true));
                        if (a.state == 1)
                        {
                            const double d = std::isnan (a.want) ? 0.0 : a.want - posToDb (fader.getValue());
                            g.setColour (green);
                            g.drawText (std::abs (d) >= 0.5 ? (d > 0 ? U ("A▲") : U ("A▼")) : U ("A"), dbArea.withTrimmedLeft (4), juce::Justification::centredLeft);
                        }
                        if (a.state == 3) { g.setColour (dimText); g.drawText (U ("A×"), dbArea.withTrimmedLeft (4), juce::Justification::centredLeft); }
                        if (std::abs (a.offset) >= 0.5)
                        {
                            g.setColour (a.state == 1 ? green : dimText);
                            g.drawText ((a.offset > 0 ? "+" : "") + juce::String (a.offset, 1), dbArea.withTrimmedRight (4), juce::Justification::centredRight);
                        }
                    }
            }
        }
        // A dalt: el nom, la mena i les entrades (amb el GANG)
        void paintTop (juce::Graphics& g, Kind k, juce::Colour col)
        {
            auto h = header;
            g.setColour (text); g.setFont (font (11.0f, true));
            g.drawFittedText (S (ses.model.name (id)), h.removeFromTop (16), juce::Justification::centred, 1);
            g.setColour (col); g.setFont (font (10.0f));
            g.drawText (kindName (k) + (ses.model.stereo (id) ? " ST" : ""), h, juce::Justification::centred);
            g.setColour (dimText); g.setFont (font (10.0f));
            const int l = (int) ses.model.getNum (id, "in/l", -1), r = (int) ses.model.getNum (id, "in/r", -1);
            juce::String src = l < 0 ? juce::String ("-") : "IN " + juce::String (l + 1) + (ses.model.stereo (id) && r >= 0 ? "-" + juce::String (r + 1) : juce::String());
            if (const int gg = ses.model.gangOf (id); gg >= 0)
            {
                // GANG: una etiqueta amb el seu color i el nom, a la dreta de l'entrada
                auto ia = info;
                auto pill = ia.removeFromRight (ia.getWidth() / 2 + 6).reduced (2, 1).toFloat();
                const bool on = ses.model.gangOn (gg);
                g.setColour (gangColour (ses.model, gg).withAlpha (on ? 0.9f : 0.3f));
                g.fillRoundedRectangle (pill, 3.0f);
                g.setColour (on ? juce::Colours::black : dimText); g.setFont (font (9.0f, true));
                g.drawFittedText (S (ses.model.gangName (gg)), pill.toNearestInt().reduced (2, 0), juce::Justification::centred, 1, 0.7f);
                g.setColour (dimText); g.setFont (font (10.0f));
                g.drawText (src, ia, juce::Justification::centred);
            }
            else g.drawText (src, info, juce::Justification::centred);
        }
        // La tira en petit: la corba d'EQ (amb els filtres) i GATE / COMP / INS (cada part, només si s'ha de pintar: tick hi
        // repinta el mesurador o les caixetes, i la corba és cara de calcular)
        void paintMini (juce::Graphics& g)
        {
            if (g.clipRegionIntersects (eqArea)) paintMiniEq (g);
            if (g.clipRegionIntersects (flagArea)) paintFlags (g);
        }
        void paintMiniEq (juce::Graphics& g)
        {
            auto& m = ses.model;
            // l'EQ (la Pro-Q 3), en biquads a 48 kHz (per dibuixar-la)
            struct D { mixer::pq::Sos s[mixer::pq::kMaxSos]; int n = 0; };
            std::vector<D> bands;
            if (m.getFlag (id, "eq/on"))
                for (int b = 0; b < m.eqBandCount (id); ++b)
                {
                    const std::string p = "eq/bands/" + std::to_string (b);
                    if (! m.getFlag (id, p + "/on")) continue;
                    mixer::pq::Band bd;
                    bd.shape = mixer::pq::shapeOf (m.getText (id, p + "/shape"));
                    bd.f = m.getNum (id, p + "/f", 1000); bd.g = m.getNum (id, p + "/g", 0); bd.q = m.getNum (id, p + "/q", 1);
                    bd.slope = (int) m.getNum (id, p + "/slope", 12);
                    bands.emplace_back();
                    bands.back().n = mixer::pq::design (bd, 48000.0, bands.back().s);
                }
            m32::Biquad lcq, hcq;
            if (m.getFlag (id, "lc/on")) lcq.setPass (true, 48000.0, m.getNum (id, "lc/f", 80), 0.7071);
            if (m.getFlag (id, "hc/on")) hcq.setPass (false, 48000.0, m.getNum (id, "hc/f", 18000), 0.7071);
            auto e = eqArea.toFloat();
            g.setColour (graphBg);
            g.fillRoundedRectangle (e, 3.0f);
            juce::Path p;
            bool any = false;
            for (int k = 0; k <= 32; ++k)
            {
                const double f = 20.0 * std::pow (1000.0, (double) k / 32.0);
                double db = lcq.magnitudeDb (f, 48000.0) + hcq.magnitudeDb (f, 48000.0);
                for (auto& bd : bands) db += mixer::pq::magDb (bd.s, bd.n, f, 48000.0);
                any = any || std::abs (db) > 0.05;
                const float x = e.getX() + e.getWidth() * (float) k / 32.0f;
                const float y = e.getCentreY() - e.getHeight() * 0.5f * (float) juce::jlimit (-1.0, 1.0, db / 15.0);
                if (k == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
            }
            g.setColour (any ? m32ui::eq : dimText.withAlpha (0.5f));
            g.strokePath (p, juce::PathStrokeType (1.3f));
        }
        void paintFlags (juce::Graphics& g)
        {
            auto& m = ses.model;
            auto f = flagArea.toFloat();
            const float hh = f.getHeight() / 3.0f;
            bool insOn = false;
            for (int k = 0; k < m.insertCount (id); ++k) insOn = insOn || m.getFlag (id, "ins/" + std::to_string (k) + "/on");
            const char* names[3] = { "GATE", "COMP", "INS" };
            const bool on[3] = { m.getFlag (id, "gate/on"), m.getFlag (id, "dyn/on"), insOn };
            const juce::Colour cols[3] = { m32ui::gate, m32ui::dyn, juce::Colour (0xff9b7be0) };
            const float red[3] = { gateGr, dynGr, 0.0f };
            for (int k = 0; k < 3; ++k)
            {
                auto box = f.removeFromTop (hh).reduced (1.0f, 1.0f);
                g.setColour (on[k] ? cols[k].withAlpha (0.25f) : graphBg);
                g.fillRoundedRectangle (box, 2.0f);
                if (on[k] && red[k] > 0.05f)
                {
                    g.setColour (cols[k].withAlpha (0.7f));
                    g.fillRect (box.withWidth (box.getWidth() * juce::jlimit (0.0f, 1.0f, red[k] / (k == 0 ? 60.0f : 30.0f))));
                }
                g.setColour (on[k] ? cols[k] : dimText.withAlpha (0.5f));
                g.setFont (font (9.0f, true));
                g.drawText (names[k], box, juce::Justification::centred);
            }
        }
        void resized() override
        {
            auto r = getLocalBounds().reduced (3);
            header = r.removeFromTop (34);
            info = r.removeFromTop (16);
            r.removeFromTop (2);
            eqArea = r.removeFromTop (34);
            r.removeFromTop (3);
            flagArea = r.removeFromTop (48);
            r.removeFromTop (3);
            pan.setBounds (r.removeFromTop (38).withSizeKeepingCentre (38, 38));
            r.removeFromTop (2);
            soloBtn.setBounds (r.removeFromTop (22).reduced (2, 0));
            r.removeFromTop (3);
            muteBtn.setBounds (r.removeFromTop (22).reduced (2, 0));
            r.removeFromTop (6);
            if (sofTarget >= 0) { sendBtn.setBounds (r.removeFromBottom (22).reduced (2, 0)); r.removeFromBottom (3); }   // (SOF: l'envio)
            dbArea = r.removeFromBottom (16);
            meterArea = r.removeFromRight (10);
            r.removeFromRight (1);
            fader.setBounds (r);
        }
        // Clic al nom (o a la part de dalt): obre el canal. Amb ORDENA encès, arrossegar-lo el canvia de lloc.
        bool onTop (juce::Point<int> p) const { return header.contains (p) || info.contains (p) || eqArea.contains (p) || flagArea.contains (p); }
        void mouseDown (const juce::MouseEvent& e) override
        {
            dragging = false;
            if (e.mods.isPopupMenu() && onTop (e.getPosition())) { pressed = false; colourMenu (ses, id, this); return; }   // clic dret: el color
            pressed = onTop (e.getPosition());
        }
        void mouseMove (const juce::MouseEvent& e) override
        {
            setMouseCursor (page.ordering && onTop (e.getPosition()) ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
        }
        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (! pressed || ! page.ordering) return;
            if (! dragging && e.getDistanceFromDragStart() < 8) return;
            dragging = true;
            setMouseCursor (juce::MouseCursor::DraggingHandCursor);
            page.dragTo (id, e.getEventRelativeTo (&page.content).position.x);
        }
        void mouseUp (const juce::MouseEvent& e) override
        {
            setMouseCursor (juce::MouseCursor::NormalCursor);
            if (dragging) page.dropAt (id, e.getEventRelativeTo (&page.content).position.x);
            else if (pressed && onTop (e.getPosition()))
            {
                ses.select (id);
                if (page.openStrip) page.openStrip (id);
            }
            pressed = dragging = false;
        }

    private:
        StripsPage& page;
        Session& ses;
        int id;
        juce::Slider fader, pan;
        juce::TextButton muteBtn { "MUTE" };
        SoloButton soloBtn { ses, [this] { return id; } };
        juce::TextButton sendBtn;                                 // (SOF) l'envio a la tira triada: ON / OFF, o crear-lo
        int sofTarget = -1;                                       // (SOF d'una altra tira: el fader és l'envio a aquesta)
        bool sofSub = false, sending = false, sendOn = false, locked = false;
        std::string faderPath = "fdr";                            // buit: la tira no hi envia (fader apagat)
        juce::Rectangle<int> header, info, eqArea, flagArea, meterArea, dbArea;
        float hold = 0, holdR = 0, dynGr = 0, gateGr = 0;
        float shownHold = 0, shownHoldR = 0, shownDynGr = 0, shownGateGr = 0;   // (els de l'últim repaint: tick)
        bool updating = false, pressed = false, dragging = false;
    };

    int bank = All;
    juce::TextButton bankBtn[NumBanks];
    juce::TextButton orderBtn { "ORDENA" }, groupsBtn { "PER GRUPS" };
    bool ordering = false;
    int scrollX[NumBanks] {};                                // l'scroll de cada banc
    bool restoring = false;
    int sof = -1, sofChoice = -1;                            // el SOF actiu (-1: cap) i el bus triat al desplegable
    int cueFor = -1, cued = -1;                              // SOF > CUE: per a quin SOF s'ha fet, i el SOLO que hi ha encès (-1: cap)
    juce::TextButton sofBtn { "SOF" };
    juce::ComboBox sofBox;
    std::string sofSig;
    bool updatingSof = false;
    juce::Label hint;
    struct ScrollView : public juce::Viewport
    {
        std::function<void()> moved;
        void visibleAreaChanged (const juce::Rectangle<int>&) override { if (moved) moved(); }
    };
    ScrollView view;
    Content content;
    std::vector<std::unique_ptr<Strip>> strips;
    std::string built;
};

// ============================================================================================================
// TIRA: la tira oberta, com la pàgina CANAL de la WING
// ============================================================================================================
// Una latència (ms) que es posa al dia sola (en vermell si passa de 10 ms: latui, PluginBrowser.h)
class LatencyLabel : public juce::Component, private juce::Timer
{
public:
    LatencyLabel (std::function<double()> f, juce::String pre = {}) : get (std::move (f)), prefix (std::move (pre))
    {
        setInterceptsMouseClicks (false, false);
        ms = get();
        startTimerHz (3);
    }
    void paint (juce::Graphics& g) override
    {
        g.setColour (latui::colour (ms));
        g.setFont (font (11.0f, ms > latui::kRedMs));
        g.drawText (prefix + latui::text (ms), getLocalBounds(), juce::Justification::centredRight);
    }

private:
    void timerCallback() override { const double v = get(); if (v != ms) { ms = v; repaint(); } }
    std::function<double()> get;
    juce::String prefix;
    double ms = -1.0;
};

class StripPage : public Page
{
public:
    explicit StripPage (Session& s) : Page (s)
    {
        stripBox.onChange = [this] { const int id = stripBox.getSelectedId(); if (id > 0 && id != ses.selected) ses.select (id); };
        addAndMakeVisible (stripBox);
        // ◀ ▶: el canal anterior o el següent (l'ordre de CANALS -> TOTS). L'ordre es canvia a CANALS amb ORDENA.
        for (int k = 0; k < 2; ++k)
        {
            moveBtn[k].setButtonText (U (k == 0 ? "◀" : "▶"));
            moveBtn[k].setTooltip (U (k == 0 ? "El canal anterior" : "El canal següent"));
            moveBtn[k].onClick = [this, k]
            {
                const auto ids = ses.model.allOrder();
                const int i = (int) (std::find (ids.begin(), ids.end(), cur()) - ids.begin()) + (k == 0 ? -1 : 1);
                if (cur() < 0 || i < 0 || i >= (int) ids.size()) return;
                ses.select (ids[(size_t) i]);
            };
            addAndMakeVisible (moveBtn[k]);
        }
        // copiar / enganxar GATE, EQ i COMP (a la capçalera de cada caixa)
        for (int k = 0; k < 3; ++k)
        {
            const juce::Colour c = k == 0 ? m32ui::gate : k == 1 ? m32ui::eq : m32ui::dyn;
            const juce::String what = sectionName (k);
            copyBtn[k] = std::make_unique<IconButton> (IconButton::Copy, c);
            pasteBtn[k] = std::make_unique<IconButton> (IconButton::Paste, c);
            copyBtn[k]->setTooltip (U ("Copia el ") + what + U (" d'aquest canal (el model, l'ON i tots els valors)"));
            pasteBtn[k]->setTooltip (U ("Enganxa el ") + what + U (" copiat: a aquest canal o a uns altres"));
            copyBtn[k]->onClick = [this, k]
            {
                if (cur() < 0) return;
                ses.rack->captureStates (ses.model, cur());           // (un plugin al lloc: amb el seu estat d'ara)
                copySectionToClipboard (ses.model, cur(), sectionKey (k));
            };
            pasteBtn[k]->onClick = [this, k] { pasteMenu (k); };
            addChildComponent (*copyBtn[k]);
            addChildComponent (*pasteBtn[k]);
        }
        // AUTOAJUST a ENTRADA (el TRIM), GATE, EQ i DINÀMICA: el motor escolta el canal i ajusta el mòdul (Session::autoAdjust)
        for (int k = 0; k < 4; ++k)
        {
            autoBtn[k].setButtonText ("AUTOAJUST");
            autoBtn[k].onClick = [this, k] { if (cur() >= 0) { ses.autoAdjust (cur(), kAutoMod[k]); autoShown = -1; } };
            addChildComponent (autoBtn[k]);
        }
        // AUTOAJUST DEL CANAL: tot, per etapes i per ordre (el TRIM; després el GATE, el LO CUT, l'EQ i el COMP)
        autoAllBtn.setButtonText (U ("AUTOAJUST DEL CANAL"));
        autoAllBtn.onClick = [this] { if (cur() >= 0) { ses.autoAdjust (cur(), Session::AutoAll); autoShown = -1; } };
        addChildComponent (autoAllBtn);
        title.setFont (font (16.0f, true));
        addAndMakeVisible (title);
        nameEd.setTextToShowWhenEmpty (U ("nom del canal"), dimText);
        nameEd.onReturnKey = nameEd.onFocusLost = [this]
        {
            if (cur() < 0 || nameEd.getText().toStdString() == ses.model.name (cur())) return;
            ses.model.setText (cur(), "name", nameEd.getText().toStdString()); ses.changed();
        };
        addAndMakeVisible (nameEd);
        stereoBtn.setButtonText ("ST");
        styleToggle (stereoBtn, m32ui::input);
        stereoBtn.onClick = [this] { const bool v = stereoBtn.getToggleState(); const int id = cur(); juce::MessageManager::callAsync ([this, id, v] { ses.model.setStereo (id, v); ses.changed(); }); };
        // RTA de l'EQ: encès o no, i abans o després de l'EQ (de la configuració de l'app, no de l'escena)
        rtaBtn.setButtonText ("RTA");
        styleToggle (rtaBtn, m32ui::eq);
        rtaBtn.setToggleState (ses.settings->getBoolValue ("eqRta", true), juce::dontSendNotification);
        rtaBtn.setTooltip (U ("L'analitzador d'espectre de la tira, darrere la corba de l'EQ"));
        rtaBtn.onClick = [this] { ses.settings->setValue ("eqRta", rtaBtn.getToggleState()); rtaPosBtn.setEnabled (rtaBtn.getToggleState()); };
        styleToggle (rtaPosBtn, m32ui::eq.darker (0.4f));
        rtaPosBtn.setToggleState (ses.settings->getBoolValue ("eqRtaPost", true), juce::dontSendNotification);
        rtaPosBtn.setEnabled (rtaBtn.getToggleState());
        rtaPosBtn.setTooltip (U ("On mira l'RTA: abans de l'EQ (després del GATE) o després de l'EQ (abans de la DINÀMICA)"));
        rtaPosBtn.onClick = [this] { ses.settings->setValue ("eqRtaPost", rtaPosBtn.getToggleState()); rtaPosText(); };
        rtaPosText();
        delBtn.setButtonText (U ("ESBORRA EL CANAL"));
        delBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff5a2420));
        delBtn.onClick = [this] { const int id = cur(); juce::MessageManager::callAsync ([this, id] { ses.model.removeStrip (id); ses.selected = -1; ses.changed(); }); };
        addAndMakeVisible (delBtn);
        // copiar la tira sencera i enganxar-ne els mòduls que es vulguin (PasteStripDialog)
        copyStripBtn.setButtonText ("COPIA");
        copyStripBtn.setTooltip (U ("Copia tota la tira: entrada, GATE, EQ, DINÀMICA, inserts (amb els paràmetres), enviaments, fader i nom  (⇧⌘C)"));
        copyStripBtn.onClick = [this] { if (cur() >= 0) copyStripToClipboard (ses, cur()); };
        pasteStripBtn.setButtonText (U ("ENGANXA..."));
        pasteStripBtn.setTooltip (U ("Enganxa la tira copiada: tria quins mòduls (un o tots) i a quines tires  (⇧⌘V)"));
        pasteStripBtn.onClick = [this] { pasteStripDialog (ses); };
        addAndMakeVisible (copyStripBtn);
        addAndMakeVisible (pasteStripBtn);
        colourBtn.setButtonText ("COLOR");
        colourBtn.setTooltip (U ("El color de la tira (queda tenyida, translúcida, aquí i a CANALS)"));
        colourBtn.onClick = [this] { if (cur() >= 0) colourMenu (ses, cur(), &colourBtn); };
        addAndMakeVisible (colourBtn);
        strongBtn.setButtonText ("FORT");
        strongBtn.setTooltip (U ("El color de la tira es veu més (aquí i a CANALS)"));
        strongBtn.setClickingTogglesState (true);
        strongBtn.onClick = [this] { if (cur() >= 0) { ses.model.setColourStrong (cur(), strongBtn.getToggleState()); ses.changed(); } };
        addAndMakeVisible (strongBtn);
        safeBtn.setButtonText ("SAFE");
        safeBtn.setClickingTogglesState (true);
        safeBtn.setColour (juce::TextButton::buttonOnColourId, safeCol.darker (0.25f));
        safeBtn.onClick = [this] { if (cur() >= 0) { ses.model.setSafe (cur(), safeBtn.getToggleState()); ses.changed(); } };
        addAndMakeVisible (safeBtn);
        gangBtn.onClick = [this] { if (cur() >= 0) gangMenu (ses, cur(), &gangBtn); };
        addAndMakeVisible (gangBtn);

        fader.setSliderStyle (juce::Slider::LinearVertical);
        fader.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        fader.setRange (0.0, 1.0, 0.0);
        fader.setDoubleClickReturnValue (true, 0.75);
        fader.onValueChange = [this] { if (! updating && cur() >= 0) { ses.model.setNum (cur(), "fdr", posToDb (fader.getValue())); ses.changed(); repaint (dbArea); } };

        gateGraph.backdrop = dynGraph.backdrop = eqGraph.backdrop = panel;
        gateGraph.colour = m32ui::gate;
        dynGraph.colour = m32ui::dyn;
        auto slotFns = [this] (DynGraph& gph, const char* slot)
        {
            const std::string sl = slot;
            gph.outDb = [this, sl] (float in) { return slotCfg (sl).emulated ? wing::dyn::curveDb (slotCfg (sl).cfg, in) : in; };
            gph.thresholdDb = [this, sl] { return wing::dyn::thresholdDb (slotCfg (sl).cfg); };
            gph.levelDb = [this] { return m32::map::gainToDb (inLevel); };
            gph.enabled = [this, sl] { return cur() >= 0 && ses.model.getFlag (cur(), sl + "/on") && slotCfg (sl).emulated; };
        };
        slotFns (gateGraph, "gate");
        slotFns (dynGraph, "dyn");

        // L'EQ (la Pro-Q 3: mixer::pq): el gràfic llegeix i escriu les bandes de l'escena
        eqGraph.count = [this] { return cur() >= 0 ? ses.model.eqBandCount (cur()) : 0; };
        eqGraph.band = [this] (int b) { return eqBandOf (b); };
        eqGraph.move = [this] (int b, double f, double g)
        {
            if (cur() < 0) return;
            ses.model.setNum (cur(), band (b) + "/f", juce::jlimit (mixer::pq::kMinF, mixer::pq::kMaxF, f));
            if (mixer::pq::hasGain (eqBandOf (b).shape)) ses.model.setNum (cur(), band (b) + "/g", std::round (g * 10.0) / 10.0);
            ses.changed();
        };
        eqGraph.setQ = [this] (int b, double q) { if (cur() >= 0) { ses.model.setNum (cur(), band (b) + "/q", q); ses.changed(); } };
        eqGraph.add = [this] (double f, double g) -> int
        {
            if (cur() < 0) return -1;
            const int k = ses.model.addEqBand (cur(), mixer::pq::Bell, f, std::round (g * 10.0) / 10.0, 1.0, 12);
            if (k >= 0) { eqSel = k; ses.changed(); }
            return k;
        };
        eqGraph.toggle = [this] (int b) { if (cur() >= 0) { ses.model.setFlag (cur(), band (b) + "/on", ! ses.model.getFlag (cur(), band (b) + "/on")); ses.changed(); } };
        eqGraph.remove = [this] (int b) { removeEqBand (b); };
        eqGraph.menu = [this] (int b) { eqBandMenu (b); };
        eqGraph.onSelect = [this] (int b) { if (b != eqSel) { eqSel = b; ses.changed(); } };
        eqGraph.bandDb = [this] (int b, double f) { return b < (int) eqDesign.size() ? mixer::pq::magDb (eqDesign[(size_t) b].s, eqDesign[(size_t) b].n, f, eqRate) : 0.0; };
        eqGraph.rangeDb = [this] (int b, double f, int which)
        {
            const auto& v = which == 0 ? eqLo : eqHi;
            return b < (int) v.size() ? mixer::pq::magDb (v[(size_t) b].s, v[(size_t) b].n, f, eqRate) : 0.0;
        };
        eqGraph.dynDb = [this] (int b) { return b < (int) eqLive.size() ? (double) eqLive[(size_t) b] : 0.0; };
        eqGraph.setRange = [this] (int b, double r)
        {
            if (cur() < 0) return;
            ses.model.setNum (cur(), band (b) + "/range", r);
            ses.model.setFlag (cur(), band (b) + "/dyn", true);                // (⌘ + arrossegar l'encén)
            ses.changed();
        };
        eqGraph.totalDb = [this] (double f)
        {
            double db = lcCurve.magnitudeDb (f, eqRate) + hcCurve.magnitudeDb (f, eqRate);
            if (cur() >= 0 && ses.model.getFlag (cur(), "eq/on"))
                for (const auto& d : eqDesign) if (d.on) db += mixer::pq::magDb (d.s, d.n, f, eqRate);
            return db;
        };
        eqGraph.isOn = [this] { return cur() >= 0 && ses.model.getFlag (cur(), "eq/on"); };
        // LO CUT i HI CUT (de la caixa ENTRADA) com a punts al gràfic
        for (const auto& [key, label, lo, hi, def] : { std::tuple<const char*, const char*, double, double, double> { "lc", "LC", 20.0, 1000.0, 80.0 },
                                                       std::tuple<const char*, const char*, double, double, double> { "hc", "HC", 1000.0, 20000.0, 18000.0 } })
        {
            EqGraph::Cut c;
            const std::string k = key;
            const double d = def;
            c.label = label; c.lo = lo; c.hi = hi;
            c.freq = [this, k, d] { return cur() >= 0 ? ses.model.getNum (cur(), k + "/f", d) : d; };
            c.setFreq = [this, k] (double f) { if (cur() >= 0) { ses.model.setNum (cur(), k + "/f", f); ses.changed(); } };
            c.on = [this, k] { return cur() >= 0 && ses.model.getFlag (cur(), k + "/on"); };
            c.setOn = [this, k] (bool v) { if (cur() >= 0) { ses.model.setFlag (cur(), k + "/on", v); ses.changed(); } };
            eqGraph.cuts.push_back (std::move (c));
        }
        eqGraph.cutColour = m32ui::input;
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (bg);
        if (cur() < 0) { g.setColour (dimText); g.setFont (font (14.0f)); g.drawText (U ("Tria un canal a CANALS (clic al nom) o al desplegable de dalt."), getLocalBounds(), juce::Justification::centred); return; }
        const auto col = kindColour (ses.model.kind (cur()));
        drawBox (g, boxIn, "ENTRADA", m32ui::input);
        drawBox (g, boxGate, "GATE", m32ui::gate);
        drawBox (g, boxEq, "EQ", m32ui::eq);
        drawBox (g, boxDyn, U ("DINÀMICA"), m32ui::dyn);
        drawBox (g, boxSend, "ENVIAMENTS", busCol);
        drawBox (g, boxIns, "INSERTS (plugins i efectes)", juce::Colour (0xff9b7be0));
        drawBox (g, boxDly, "DELAY", delayCol);
        drawBox (g, boxFader, kindName (ses.model.kind (cur())), col);
        // el color triat: la caixa del canal i la franja del nom, tenyides (translúcides)
        if (const auto uc = stripColour (ses.model, cur()); ! uc.isTransparent())
        {
            const Tint t = stripTint (ses.model, cur());
            g.setColour (uc.withAlpha (t.body));
            g.fillRoundedRectangle (boxFader.toFloat(), 6.0f);
            g.setColour (uc.withAlpha (t.head * 0.8f));
            g.fillRoundedRectangle (title.getBounds().getUnion (nameEd.getBounds()).expanded (8, 1).toFloat(), 4.0f);
        }
        if (insNote.isNotEmpty() && g.clipRegionIntersects (insNoteArea)) { g.setColour (dimText); g.setFont (font (11.0f)); g.drawFittedText (insNote, insNoteArea, juce::Justification::topLeft, 3); }
        drawFaderMeter (g, meterArea.toFloat(), fader, hold, holdR, true, ses.model.getFlag (cur(), "mute"));
        drawFaderScale (g, fader);
        if (g.clipRegionIntersects (dbArea))
        {
            g.setColour (text); g.setFont (font (10.0f));
            g.drawText (dbText (posToDb (fader.getValue())), dbArea, juce::Justification::centred);
        }
        // (amb un plugin al lloc, el gràfic no hi és: tampoc la barra)
        if (gateGraph.isVisible() && gateGraph.getParentComponent() != nullptr) drawGrBar (g, grBarOf (gateGraph), gateOnNow() ? 1.0f - m32::map::dbToGain (-gateGr) : 0.0f, m32ui::gate, 60.0f);
        if (dynGraph.isVisible() && dynGraph.getParentComponent() != nullptr) drawGrBar (g, grBarOf (dynGraph), dynOnNow() ? 1.0f - m32::map::dbToGain (-dynGr) : 0.0f, m32ui::dyn);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8, 6);
        auto top = r.removeFromTop (30);
        stripBox.setBounds (top.removeFromLeft (220).reduced (0, 2));
        top.removeFromLeft (4);
        moveBtn[0].setBounds (top.removeFromLeft (30).reduced (0, 2));
        moveBtn[1].setBounds (top.removeFromLeft (30).reduced (0, 2));
        top.removeFromLeft (14);
        // el títol i el nom s'estrenyen si no hi cap tot (la resta de la línia fa 946 px; a 1400, sobra)
        const int spare = std::max (0, top.getWidth() - 648);              // (el que hi ha després del nom: 308 + 340)
        const int titleW = std::clamp (spare * 160 / 420, 70, 160), nameW = std::clamp (spare - titleW, 100, 260);
        title.setBounds (top.removeFromLeft (titleW));
        nameEd.setBounds (top.removeFromLeft (nameW).reduced (0, 3));
        top.removeFromLeft (6);
        colourBtn.setBounds (top.removeFromLeft (76).reduced (0, 2));
        top.removeFromLeft (4);
        strongBtn.setBounds (top.removeFromLeft (52).reduced (0, 2));
        top.removeFromLeft (4);
        safeBtn.setBounds (top.removeFromLeft (52).reduced (0, 2));
        top.removeFromLeft (4);
        gangBtn.setBounds (top.removeFromLeft (110).reduced (0, 2));
        delBtn.setBounds (top.removeFromRight (150).reduced (0, 2));
        top.removeFromRight (14);
        pasteStripBtn.setBounds (top.removeFromRight (96).reduced (0, 2));
        top.removeFromRight (4);
        copyStripBtn.setBounds (top.removeFromRight (76).reduced (0, 2));
        r.removeFromTop (8);
        auto row1 = r.removeFromTop ((int) ((float) r.getHeight() * 0.6f));
        r.removeFromTop (6);
        boxIn = row1.removeFromLeft (206);   row1.removeFromLeft (6);
        boxGate = row1.removeFromLeft (260); row1.removeFromLeft (6);
        boxDyn = row1.removeFromRight (330); row1.removeFromRight (6);
        boxEq = row1;
        boxFader = r.removeFromRight (120);  r.removeFromRight (6);
        boxDly = r.removeFromRight (130);    r.removeFromRight (6);
        boxIns = r.removeFromRight (300);    r.removeFromRight (6);
        boxSend = r;
        // les icones de copiar i enganxar, a dalt a la dreta de GATE, EQ i DINÀMICA; i AUTOAJUST (també a ENTRADA)
        const juce::Rectangle<int>* boxes[3] = { &boxGate, &boxEq, &boxDyn };
        for (int k = 0; k < 3; ++k)
        {
            auto h = boxes[k]->reduced (6, 3).removeFromTop (20);
            pasteBtn[k]->setBounds (h.removeFromRight (22));
            h.removeFromRight (2);
            copyBtn[k]->setBounds (h.removeFromRight (22));
            h.removeFromRight (6);
            autoBtn[k + 1].setBounds (h.removeFromRight (78));
        }
        autoBtn[0].setBounds (boxIn.reduced (6, 3).removeFromTop (20).removeFromRight (78));
        autoAllBtn.setBounds (boxIn.reduced (10, 10).removeFromBottom (30));           // (a baix d'ENTRADA: comença pel TRIM)
        layoutContent();
    }

    void sync() override
    {
        stripsCombo();
        const std::string sig = structure();
        if (sig != built) { built = sig; rebuild(); }
        for (auto* b : bound) b->refresh();
        if (cur() >= 0)
        {
            updating = true;
            if (! fader.isMouseButtonDown()) fader.setValue (dbToPos (ses.model.getNum (cur(), "fdr", 0)), juce::dontSendNotification);
            updating = false;
            if (! nameEd.hasKeyboardFocus (true)) nameEd.setText (S (ses.model.name (cur())), false);
            title.setText (S (ses.model.name (cur())), juce::dontSendNotification);
            title.setColour (juce::Label::textColourId, kindColour (ses.model.kind (cur())));
            const auto uc = stripColour (ses.model, cur());
            colourBtn.setColour (juce::TextButton::buttonColourId, uc.isTransparent() ? m32ui::panel : uc.withAlpha (ses.model.colourStrong (cur()) ? 0.9f : 0.55f));
            strongBtn.setColour (juce::TextButton::buttonOnColourId, uc.isTransparent() ? wingAccent : uc);
            strongBtn.setToggleState (ses.model.colourStrong (cur()), juce::dontSendNotification);
            strongBtn.setEnabled (! uc.isTransparent());
            {
                const unsigned sm = ses.model.safeMods (cur()), gm = ses.model.globalSafeMods();
                safeBtn.setToggleState (sm == mixer::Model::ModAll, juce::dontSendNotification);
                // (només uns mòduls: a mig color)
                if (sm != 0 && sm != mixer::Model::ModAll) safeBtn.setColour (juce::TextButton::buttonColourId, safeCol.withAlpha (0.35f));
                else safeBtn.removeColour (juce::TextButton::buttonColourId);
                juce::String tip = U ("RECALL SAFE: les escenes no toquen aquesta tira. Clic: tota o res; per mòduls, al menú Escenes -> RECALL SAFE.");
                if (sm != 0 && sm != mixer::Model::ModAll) tip << U ("\nSAFE d'aquesta tira: ") << modList (sm);
                if (gm != 0) tip << U ("\nSAFE de totes: ") << modList (gm);
                safeBtn.setTooltip (tip);
            }
            stereoBtn.setToggleState (ses.model.stereo (cur()), juce::dontSendNotification);
            if (const int gg = ses.model.gangOf (cur()); gg >= 0)
            {
                const bool on = ses.model.gangOn (gg);
                gangBtn.setButtonText (U ("GANG: ") + S (ses.model.gangName (gg)) + (on ? juce::String() : U (" (OFF)")));
                gangBtn.setColour (juce::TextButton::buttonColourId, gangColour (ses.model, gg).withAlpha (on ? 0.85f : 0.3f));
                gangBtn.setColour (juce::TextButton::textColourOffId, on ? juce::Colours::black : text);
                gangBtn.setTooltip (U ("Aquesta tira és del gang ") + S (ses.model.gangName (gg)) + U (": lliga ") + modList (ses.model.gangMods (gg))
                                    + U (" amb ") + juce::String ((int) ses.model.gangStrips (gg).size() - 1) + U (" tires més. Clic: canviar-ho"));
            }
            else
            {
                gangBtn.setButtonText ("GANG");
                gangBtn.removeColour (juce::TextButton::buttonColourId);
                gangBtn.removeColour (juce::TextButton::textColourOffId);
                gangBtn.setTooltip (U ("GANGS: tires que es mouen juntes. Clic: posar-la en un gang"));
            }
            curves();
        }
        repaint();
    }
    void tick() override
    {
        if (cur() < 0) return;
        tickAuto();
        if (auto m = ses.engine.meters (cur()))
        {
            hold = std::max (takePeak (m->postL), hold * 0.85f);
            holdR = std::max (takePeak (m->postR), holdR * 0.85f);
            const float a = takePeak (m->inL), b = takePeak (m->inR);
            inLevel = std::max (std::max (a, b), inLevel * 0.85f);
            dynGr = std::max (takePeak (m->dynGr), dynGr * 0.85f);
            gateGr = m->gateGr.load (std::memory_order_relaxed);          // (la d'ara: segueix els temps de la porta)
            // les bandes dinàmiques de l'EQ: la corba es mou amb el guany d'ara
            for (int b = 0; b < (int) std::min (eqLive.size(), m->eqDyn.size()); ++b)
            {
                const float v = m->eqDyn[(size_t) b].load (std::memory_order_relaxed);
                if (std::abs (v - eqLive[(size_t) b]) < 0.05f) continue;
                const auto bd = eqBandOf (b);
                eqLive[(size_t) b] = mixer::pq::isDynamic (bd) ? v : 0.0f;
                eqBandCurves (b, bd);
            }
        }
        gateGraph.update();
        dynGraph.update();
        tickRta();
        repaint (meterArea);
        repaint (grBarOf (gateGraph).toNearestInt().expanded (1));
        repaint (grBarOf (dynGraph).toNearestInt().expanded (1));
    }

    void visibilityChanged() override { if (! isVisible()) stopRta(); }

private:
    // ---- RTA ----------------------------------------------------------------------------------------------
    static constexpr int kRtaBands = 100;            // com la M32: 100 bandes de 20 Hz a 20 kHz
    void rtaPosText() { rtaPosBtn.setButtonText (rtaPosBtn.getToggleState() ? "POST EQ" : "PRE EQ"); }
    void stopRta()
    {
        if (rtaFor >= 0) ses.engine.setRta (-1, true);
        rtaFor = -1;
        rtaShow.clear();
        eqGraph.update (&rtaShow);
    }
    // (a cada fotograma) Demana l'espectre de la tira al motor i el fa caure a poc a poc (com un mesurador)
    void tickRta()
    {
        const int want = rtaBtn.getToggleState() && eqGraph.isVisible() && eqGraph.getParentComponent() != nullptr && isShowing() ? cur() : -1;
        const bool post = rtaPosBtn.getToggleState();
        if (want != rtaFor || post != rtaPost)
        {
            ses.engine.setRta (want, post);
            rtaFor = want; rtaPost = post;
            rtaShow.clear();
            rtaSkip = 4;                             // els primers espectres encara porten so d'abans (de l'altra tira)
        }
        if (want < 0) { rtaShow.clear(); eqGraph.update (&rtaShow); return; }
        constexpr float fall = 1.5f;                 // dB per fotograma (30 per segon: 45 dB/s)
        const bool fresh = ses.engine.rtaSpectrum (rtaNow, kRtaBands);
        if (fresh && rtaSkip > 0) --rtaSkip;
        else if (fresh)
        {
            if (rtaShow.size() != rtaNow.size()) rtaShow.assign (rtaNow.size(), -120.0f);
            for (size_t i = 0; i < rtaShow.size(); ++i) rtaShow[i] = std::max (rtaNow[i], rtaShow[i] - fall);
        }
        else if (! rtaShow.empty())
        {
            bool any = false;
            for (auto& v : rtaShow) { v -= fall; any = any || v > -90.0f; }
            if (! any) rtaShow.clear();
        }
        eqGraph.update (&rtaShow);
    }
    juce::TextButton rtaBtn, rtaPosBtn;
    std::vector<float> rtaNow, rtaShow;
    int rtaFor = -1, rtaSkip = 0;
    bool rtaPost = true;

    int cur() const { return ses.model.strip (ses.selected) != nullptr ? ses.selected : -1; }
    IdFn idFn() { return [this] { return cur(); }; }
    static std::string band (int b) { return "eq/bands/" + std::to_string (b); }
    mixer::pq::Band eqBandOf (int b) const
    {
        mixer::pq::Band bd;
        const int id = cur();
        if (id < 0) return bd;
        const std::string p = band (b);
        bd.on = ses.model.getFlag (id, p + "/on");
        bd.shape = mixer::pq::shapeOf (ses.model.getText (id, p + "/shape"));
        bd.f = ses.model.getNum (id, p + "/f", 1000); bd.g = ses.model.getNum (id, p + "/g", 0); bd.q = ses.model.getNum (id, p + "/q", 1);
        bd.slope = (int) ses.model.getNum (id, p + "/slope", 12);
        bd.dyn = ses.model.getFlag (id, p + "/dyn");
        bd.range = ses.model.getNum (id, p + "/range", 0);
        bd.autoThr = ! ses.model.has (id, p + "/auto") || ses.model.getFlag (id, p + "/auto");
        bd.thr = ses.model.getNum (id, p + "/thr", -30);
        return bd;
    }
    // Les corbes d'una banda per al gràfic: la d'ara (amb la variació dinàmica) i, si és dinàmica, la del guany de la banda
    // i la del guany + rang
    void eqBandCurves (int b, const mixer::pq::Band& bd)
    {
        namespace pq = mixer::pq;
        if (b < 0 || b >= (int) eqDesign.size()) return;
        auto& d = eqDesign[(size_t) b];
        d.on = bd.on;
        pq::Band now = bd;
        if (pq::isDynamic (bd) && b < (int) eqLive.size()) now.g = bd.g + eqLive[(size_t) b];
        d.n = pq::design (now, eqRate, d.s);
        if (pq::isDynamic (bd) && b < (int) eqLo.size() && b < (int) eqHi.size())
        {
            pq::Band hi = bd;
            hi.g = bd.g + bd.range;
            eqLo[(size_t) b].n = pq::design (bd, eqRate, eqLo[(size_t) b].s);
            eqHi[(size_t) b].n = pq::design (hi, eqRate, eqHi[(size_t) b].s);
        }
    }
    void removeEqBand (int b)
    {
        if (cur() < 0) return;
        ses.model.removeEqBand (cur(), b);
        if (eqSel >= b) eqSel = std::max (-1, eqSel - 1);
        if (eqSel < 0 && ses.model.eqBandCount (cur()) > 0) eqSel = 0;
        ses.changed();
    }
    // Clic dret a una banda del gràfic: la forma, el pendent, ON i esborrar
    void eqBandMenu (int b)
    {
        namespace pq = mixer::pq;
        const int id = cur();
        if (id < 0) return;
        const pq::Band bd = eqBandOf (b);
        juce::PopupMenu m, slopes;
        m.addSectionHeader (U ("Banda ") + juce::String (b + 1));
        for (int sh = 0; sh < pq::kShapes; ++sh) m.addItem (100 + sh, S (pq::shapeName (sh)), true, sh == bd.shape);
        if (pq::hasSlope (bd.shape))
        {
            for (int k = 0; k < pq::kNumSlopes; ++k)
            {
                const int v = pq::kSlopes[k];
                if (v == 0 && bd.shape != pq::LowCut && bd.shape != pq::HighCut) continue;      // (el Brickwall: només els talls)
                slopes.addItem (200 + k, v == 0 ? juce::String ("Brickwall") : juce::String (v) + " dB/oct", true, v == bd.slope);
            }
            m.addSubMenu (U ("Pendent"), slopes);
        }
        m.addSeparator();
        if (pq::hasGain (bd.shape))
        {
            m.addItem (3, bd.dyn ? U ("Apaga la dinàmica") : U ("Fes-la dinàmica"));
        }
        m.addItem (1, bd.on ? U ("Apaga-la") : U ("Encén-la"));
        m.addItem (2, U ("Esborra-la"));
        m.showMenuAsync (juce::PopupMenu::Options(), [this, id, b] (int r)
        {
            if (r <= 0 || cur() != id || b >= ses.model.eqBandCount (id)) return;
            const std::string p = band (b);
            if (r == 1) ses.model.setFlag (id, p + "/on", ! ses.model.getFlag (id, p + "/on"));
            else if (r == 2) { removeEqBand (b); return; }
            else if (r == 3)
            {
                const bool on = ! ses.model.getFlag (id, p + "/dyn");
                ses.model.setFlag (id, p + "/dyn", on);
                if (on && std::abs (ses.model.getNum (id, p + "/range", 0)) < 0.01) ses.model.setNum (id, p + "/range", -6);   // (si no en tenia, -6 dB)
            }
            else if (r >= 200) ses.model.setNum (id, p + "/slope", pq::kSlopes[r - 200]);
            else if (r >= 100)
            {
                const int sh = r - 100;
                ses.model.setText (id, p + "/shape", pq::shapeKey (sh));
                // (el Brickwall és només dels talls)
                if ((int) ses.model.getNum (id, p + "/slope", 12) == 0 && sh != pq::LowCut && sh != pq::HighCut) ses.model.setNum (id, p + "/slope", 96);
            }
            ses.changed();
        });
    }
    // Sota el gràfic: un botó per banda (la tria) i "+", i els controls de la banda triada: ON, forma, pendent, FREQ,
    // GUANY, Q i esborrar (com la Pro-Q: només hi ha els que la forma fa servir)
    void eqControls (int id)
    {
        namespace pq = mixer::pq;
        const int nb = ses.model.eqBandCount (id);
        if (eqSel >= nb) eqSel = nb - 1;
        if (eqSel < 0 && nb > 0) eqSel = 0;
        for (int b = 0; b < nb; ++b)
        {
            auto chip = std::make_unique<juce::TextButton> (juce::String (b + 1));
            const bool on = ses.model.getFlag (id, band (b) + "/on");
            chip->setColour (juce::TextButton::buttonColourId, EqGraph::colourOf (b).withAlpha (b == eqSel ? 0.9f : on ? 0.45f : 0.12f));
            chip->setColour (juce::TextButton::textColourOffId, b == eqSel ? juce::Colours::black : text);
            chip->setTooltip (S (pq::shapeName (pq::shapeOf (ses.model.getText (id, band (b) + "/shape")))) + (on ? juce::String() : U ("  (apagada)")));
            chip->onClick = [this, b] { eqSel = b; ses.changed(); };
            own (std::move (chip), gEqChips);
        }
        if (nb < pq::kMaxBands)
        {
            auto add = std::make_unique<juce::TextButton> ("+");
            add->setTooltip (U ("Una banda nova (també: doble clic al gràfic)"));
            add->onClick = [this, id] { const int k = ses.model.addEqBand (id, pq::Bell, 1000.0, 0.0, 1.0, 12); if (k >= 0) { eqSel = k; ses.changed(); } };
            own (std::move (add), gEqChips);
        }
        if (eqSel < 0)
        {
            auto l = std::make_unique<juce::Label> (juce::String(), U ("Sense bandes. Doble clic al gràfic (o +) per posar-ne una; com la FabFilter Pro-Q 3."));
            l->setFont (font (11.0f));
            l->setColour (juce::Label::textColourId, dimText);
            own (std::move (l), gEq);
            return;
        }
        const std::string p = band (eqSel);
        const int shape = pq::shapeOf (ses.model.getText (id, p + "/shape"));
        const auto col = EqGraph::colourOf (eqSel);
        own (std::make_unique<MToggle> (ses, idFn(), p + "/on", "ON", col), gEq);
        juce::StringArray keys, names;
        for (int sh = 0; sh < pq::kShapes; ++sh) { keys.add (pq::shapeKey (sh)); names.add (S (pq::shapeName (sh))); }
        own (std::make_unique<MChoice> (ses, idFn(), p + "/shape", U ("FORMA"), keys, std::vector<double> {}, names), gEq);
        if (pq::hasSlope (shape))
        {
            juce::StringArray sl; std::vector<double> vals;
            for (int k = 0; k < pq::kNumSlopes; ++k)
            {
                const int v = pq::kSlopes[k];
                if (v == 0 && shape != pq::LowCut && shape != pq::HighCut) continue;
                vals.push_back (v); sl.add (v == 0 ? juce::String ("Brickwall") : juce::String (v) + " dB/oct");
            }
            own (std::make_unique<MChoice> (ses, idFn(), p + "/slope", U ("PENDENT"), sl, vals, sl), gEq);
        }
        own (std::make_unique<MKnob> (ses, idFn(), p + "/f", "FREQ", col, pq::kMinF, pq::kMaxF, 1000, "Hz", true), gEq);
        if (pq::hasGain (shape)) own (std::make_unique<MKnob> (ses, idFn(), p + "/g", "GUANY", col, -pq::kMaxG, pq::kMaxG, 0, "dB", false), gEq);
        if (pq::hasQ (shape)) own (std::make_unique<MKnob> (ses, idFn(), p + "/q", "Q", col, pq::kMinQ, pq::kMaxQ, 1, "", true), gEq);
        if (pq::hasGain (shape))
        {
            // la dinàmica (com la Pro-Q 3): el guany va fins a GUANY + RANG segons el nivell. Per defecte, apagada; en
            // encendre-la, si no té rang, -6 dB. Apagada, no hi ha els altres controls.
            auto dn = std::make_unique<MToggle> (ses, idFn(), p + "/dyn", "DIN", col);
            dn->setTooltip (U ("La dinàmica de la banda (apagada per defecte): amb RANG, el guany es mou de GUANY a GUANY + RANG "
                               "segons el nivell (com la Pro-Q 3). Al gràfic: ⌘ + arrossegar el punt amunt o avall"));
            {
                const int sid = id;
                const std::string pp = p;
                dn->onClick = [this, sid, pp]
                {
                    const bool on = ! ses.model.getFlag (sid, pp + "/dyn");
                    ses.model.setFlag (sid, pp + "/dyn", on);
                    if (on && std::abs (ses.model.getNum (sid, pp + "/range", 0)) < 0.01) ses.model.setNum (sid, pp + "/range", -6);
                    ses.changed();
                };
            }
            const bool dynOn = ses.model.getFlag (id, p + "/dyn");
            own (std::move (dn), gEq);
            if (dynOn)
            {
                auto rg = std::make_unique<MKnob> (ses, idFn(), p + "/range", "RANG", col, -pq::kMaxRange, pq::kMaxRange, 0, "dB", false);
                rg->slider.setTooltip (U ("El rang dinàmic: negatiu, baixa quan el nivell passa del llindar; positiu, puja. 0: estàtica"));
                own (std::move (rg), gEq);
                auto au = std::make_unique<MToggle> (ses, idFn(), p + "/auto", "AUTO", col);
                au->setTooltip (U ("El llindar el posa ella: el rang sencer amb els pics més forts d'ara, que es van oblidant "
                                   "a 1,8 dB/s (com l'Auto de la Pro-Q 3)"));
                own (std::move (au), gEq);
                if (ses.model.has (id, p + "/auto") && ! ses.model.getFlag (id, p + "/auto"))
                    own (std::make_unique<MKnob> (ses, idFn(), p + "/thr", "LLINDAR", col, pq::kMinThr, 0.0, -30, "dB", false), gEq);
            }
        }
        auto rm = std::make_unique<juce::TextButton> (U ("×"));
        rm->setTooltip (U ("Esborra la banda (també: Alt + clic al punt, o clic dret)"));
        const int sel = eqSel;
        rm->onClick = [this, sel] { juce::MessageManager::callAsync ([this, sel] { removeEqBand (sel); }); };
        own (std::move (rm), gEq);
    }
    bool gateOnNow() const { return cur() >= 0 && ses.model.getFlag (cur(), "gate/on"); }
    bool dynOnNow() const { return cur() >= 0 && ses.model.getFlag (cur(), "dyn/on"); }
    juce::Rectangle<float> grBarOf (const juce::Component& gph) const { return { (float) gph.getRight() + 3.0f, (float) gph.getY(), 6.0f, (float) gph.getHeight() }; }

    // La configuració de dinàmica d'un lloc (per als gràfics), feta quan canvien els valors
    const mixer::DynSlotCfg& slotCfg (const std::string& sl) const { return sl == "gate" ? gateCfg : dynCfg; }
    void curves()
    {
        const int id = cur();
        auto make = [&] (const char* sl, mixer::DynSlotCfg& c)
        {
            c = mixer::DynSlotCfg();
            const wing::JValue* v = mixer::Model::node (ses.model.strip (id), sl);
            c.mdl = ses.model.getText (id, std::string (sl) + "/mdl");
            const wing::DynModel* m = mixer::findDyn (c.mdl);
            c.emulated = v != nullptr && m != nullptr && m->make != nullptr && m->make (wing::FxRead { v }, c.cfg);
        };
        make ("gate", gateCfg);
        make ("dyn", dynCfg);
        // l'EQ, als biquads de la freqüència de la targeta (com sona)
        eqRate = ses.engine.sampleRate() > 0 ? ses.engine.sampleRate() : 48000.0;
        const int nb = ses.model.eqBandCount (id);
        eqDesign.resize ((size_t) nb);
        eqLo.resize ((size_t) nb); eqHi.resize ((size_t) nb);
        eqLive.resize ((size_t) nb, 0.0f);
        for (int b = 0; b < nb; ++b)
        {
            const auto bd = eqBandOf (b);
            if (! mixer::pq::isDynamic (bd)) eqLive[(size_t) b] = 0.0f;
            eqBandCurves (b, bd);
        }
        if (eqSel >= nb) eqSel = nb - 1;
        eqGraph.selected = eqSel;
        lcCurve = m32::Biquad(); hcCurve = m32::Biquad();
        if (ses.model.getFlag (id, "lc/on")) lcCurve.setPass (true, eqRate, ses.model.getNum (id, "lc/f", 80), 0.7071);
        if (ses.model.getFlag (id, "hc/on")) hcCurve.setPass (false, eqRate, ses.model.getNum (id, "hc/f", 18000), 0.7071);
        gateGraph.repaint(); dynGraph.repaint(); eqGraph.repaint();
    }

    void stripsCombo()
    {
        std::string sig;
        for (int id : ses.model.stripIds()) sig += std::to_string (id) + ses.model.name (id) + ",";
        if (sig != comboSig)
        {
            comboSig = sig;
            stripBox.clear (juce::dontSendNotification);
            for (int id : ses.model.stripIds()) stripBox.addItem (kindName (ses.model.kind (id)) + "  " + S (ses.model.name (id)), id);
        }
        stripBox.setSelectedId (cur() > 0 ? cur() : 0, juce::dontSendNotification);
        const int i = ses.model.indexOf (cur()), n = (int) ses.model.stripIds().size();
        moveBtn[0].setEnabled (i > 0);
        moveBtn[1].setEnabled (i >= 0 && i < n - 1);
    }

    std::string structure() const
    {
        const int id = cur();
        if (id < 0) return "-";
        std::string s = std::to_string (id) + "|" + ses.model.getText (id, "gate/mdl") + ses.model.getText (id, "gate/plugin/uid") + "|"
                      + ses.model.getText (id, "dyn/mdl") + ses.model.getText (id, "dyn/plugin/uid") + "|"
                      + (ses.model.stereo (id) ? "st" : "mono") + "|" + std::to_string (ses.inChoices()) + "|" + std::to_string (ses.rack->known.getNumTypes());
        for (int t : ses.model.sendTargets (id)) s += "," + std::to_string (t) + ses.model.name (t) + ses.model.getText (t, "mode");
        s += "|" + ses.model.getText (id, "mode");
        for (int o : ses.model.stripIds()) s += ";" + std::to_string (o) + (ses.model.canSend (id, o) ? "y" : "n");
        for (int k = 0; k < ses.model.insertCount (id); ++k) s += "/" + ses.model.getText (id, "ins/" + std::to_string (k) + "/uid");
        // l'EQ: quantes bandes, la triada i la seva forma (els controls de sota canvien)
        s += "|eq" + std::to_string (ses.model.eqBandCount (id)) + ":" + std::to_string (eqSel) + ":"
           + (eqSel >= 0 ? ses.model.getText (id, band (eqSel) + "/shape") + (ses.model.getFlag (id, band (eqSel) + "/auto") ? "A" : "M") + (ses.model.getFlag (id, band (eqSel) + "/dyn") ? "D" : "-") : std::string());
        for (int b = 0; b < ses.model.eqBandCount (id); ++b) s += ses.model.getFlag (id, band (b) + "/on") ? "1" : "0";
        s += ses.noGraphs() ? "|sense" : "|grafics";
        return s;
    }

    // ---- Construcció dels controls de la tira oberta -----------------------------------------------------
    template <typename T> T* own (std::unique_ptr<T> c, std::vector<juce::Component*>& group)
    {
        T* raw = c.get();
        if (auto* b = dynamic_cast<Bound*> (raw)) bound.push_back (b);
        addAndMakeVisible (*raw);
        group.push_back (raw);
        comps.push_back (std::move (c));
        return raw;
    }
    juce::StringArray physNames() const
    {
        juce::StringArray a { U ("—") };
        for (int k = 0; k < ses.inChoices(); ++k) a.add ("IN " + juce::String (k + 1));
        return a;
    }
    std::vector<double> physValues() const
    {
        std::vector<double> v { -1.0 };
        for (int k = 0; k < ses.inChoices(); ++k) v.push_back (k);
        return v;
    }

    // El model d'un lloc de dinàmica (els de la WING i els circuits) i els seus controls
    void dynControls (const char* slot, juce::Colour col, std::vector<juce::Component*>& head, std::vector<juce::Component*>& knobs)
    {
        const int id = cur();
        const std::string sl = slot;
        own (std::make_unique<MToggle> (ses, idFn(), sl + "/on", sl == "gate" ? "GATE" : "COMP", col), head);
        auto box = std::make_unique<juce::ComboBox>();
        // els bàsics de la WING del lloc, els circuits (i el Wave Designer) i, si n'hi ha un altre a l'escena, aquest
        // (mixer::shown: els altres models no surten al menú fins que els fem)
        const std::string curM = ses.model.getText (id, sl + "/mdl");
        std::vector<const wing::DynModel*> basic, ours;
        for (const auto& m : wing::dynLibrary())
            if (mixer::shown::dyn (m.code, sl)) (fxkit::dyn::kindOf (m.code) != fxkit::dyn::kNone ? ours : basic).push_back (&m);
        for (const auto& m : wing::circuitLibrary()) ours.push_back (&m);
        for (const auto& m : fxkit::dyn::circuits()) ours.push_back (&m);
        const wing::DynModel* other = mixer::findDyn (curM);
        for (const auto* m : basic) if (m == other) other = nullptr;
        for (const auto* m : ours) if (m == other) other = nullptr;
        auto codes = std::make_shared<std::vector<std::string>>();
        auto add = [&] (const wing::DynModel* m)
        {
            const bool sounds = m->make != nullptr || fxkit::dyn::kindOf (m->code) != fxkit::dyn::kNone;
            codes->push_back (m->code);
            box->addItem (S (mixer::shown::name (m->name)) + (sounds ? juce::String() : U ("  · sense so")), (int) codes->size());
            if (curM == m->code) box->setSelectedId ((int) codes->size(), juce::dontSendNotification);
        };
        for (const auto* m : basic) add (m);
        box->addSectionHeading (U ("Console Lab"));
        for (const auto* m : ours) add (m);
        if (other != nullptr) { box->addSectionHeading (U ("Del xou")); add (other); }
        // o un plugin (VST3 / AU) en aquest lloc: el GATE és abans de l'EQ
        const bool plug = curM == mixer::kPluginModel;
        const juce::String plugName = S (ses.model.getText (id, sl + "/plugin/name"));
        box->addSectionHeading (U ("Plugin"));
        if (plug) box->addItem (plugName, kPlugNow);
        box->addItem (plug ? U ("Un altre plugin (VST3 / AU)...") : U ("Plugin (VST3 / AU)..."), kPlugPick);
        if (plug) box->setSelectedId (kPlugNow, juce::dontSendNotification);
        auto* b = box.get();
        const int was = box->getSelectedId();
        box->onChange = [this, b, id, sl, codes, was]
        {
            const int sel = b->getSelectedId();
            if (sel == kPlugNow) return;
            if (sel == kPlugPick)
            {
                b->setSelectedId (was, juce::dontSendNotification);    // (fins que se'n triï un: si es cancel·la, es queda el que hi havia)
                juce::MessageManager::callAsync ([this, id, sl] { pluginMenu (id, sl); });
                return;
            }
            if (sel < 1 || sel > (int) codes->size()) return;
            const std::string code = (*codes)[(size_t) sel - 1];
            juce::MessageManager::callAsync ([this, id, sl, code] { ses.model.setDynModel (id, sl, code); ses.changed(); });
        };
        own (std::move (box), head);
        if (plug)
        {
            // el plugin: el nom obre la seva finestra
            const std::string uid = ses.model.getText (id, sl + "/plugin/uid");
            const juce::String err = ses.rack->error (uid), note = ses.rack->note (uid);
            const bool wrong = note.startsWith (U ("ATENCIÓ"));
            auto name = std::make_unique<juce::TextButton> (plugName + (err.isNotEmpty() ? U (" (no s'obre)") : wrong ? U (" (⚠ un altre)") : juce::String()));
            name->setColour (juce::TextButton::buttonColourId, col.withAlpha (0.25f));
            if (wrong) name->setColour (juce::TextButton::textColourOffId, juce::Colour (0xffe0412b));
            name->setTooltip (err.isNotEmpty() ? err : U ("Obre la finestra del plugin  ·  ") + S (ses.model.getText (id, sl + "/plugin/maker")) + " "
                                                         + S (ses.model.getText (id, sl + "/plugin/format")) + U ("\nSona al lloc del ")
                                                         + (sl == "gate" ? U ("GATE (abans de l'EQ)") : U ("COMP")) + U (". La latència es compensa.")
                                                         + (note.isNotEmpty() ? U ("\n") + note : juce::String()));
            name->onClick = [this, uid] { ses.rack->openEditor (uid); };
            own (std::move (name), knobs);
            auto l = std::make_unique<juce::Label> (juce::String(), sl == "gate" ? U ("Plugin al lloc del GATE: sona abans de l'EQ. La latència es compensa.")
                                                                              : U ("Plugin al lloc de la DINÀMICA. La latència es compensa."));
            l->setFont (font (11.0f));
            l->setColour (juce::Label::textColourId, dimText);
            l->setJustificationType (juce::Justification::topLeft);
            own (std::move (l), knobs);
            return;
        }
        if (const wing::DynModel* dm = mixer::findDyn (curM))
            for (const auto& p : dm->params)
            {
                const std::string path = sl + "/" + p.key;
                if (p.isBool) own (std::make_unique<MToggle> (ses, idFn(), path, S (p.label), col), knobs);
                else if (p.opts != nullptr) own (std::make_unique<MChoice> (ses, idFn(), path, S (p.label), juce::StringArray::fromTokens (p.opts, "|", "")), knobs);
                else if (p.specials != nullptr) continue;          // (número o opció especial: encara no)
                else own (std::make_unique<MKnob> (ses, idFn(), path, S (p.label), col, p.lo, p.hi, p.def, S (p.unit ? p.unit : ""), p.log), knobs);
            }
    }

    void rebuild()
    {
        bound.clear(); comps.clear();
        for (auto* g : { &gIn, &gGateHead, &gGate, &gEqHead, &gEq, &gEqChips, &gDynHead, &gDyn, &gSend, &gIns, &gInsAdd, &gFader, &gBus, &gInsLat, &gInsTotal, &gDly }) g->clear();
        addSendBox = addPluginBtn = addFxBtn = busModeBox = nullptr;
        for (auto* c : std::initializer_list<juce::Component*> { &gateGraph, &dynGraph, &eqGraph, &fader, &stereoBtn, &rtaBtn, &rtaPosBtn }) removeChildComponent (c);
        insNote.clear();
        const int id = cur();
        for (auto* c : std::initializer_list<juce::Component*> { &title, &nameEd, &delBtn, &moveBtn[0], &moveBtn[1], &copyStripBtn, &pasteStripBtn, &colourBtn, &strongBtn, &safeBtn }) c->setVisible (id >= 0);
        for (int k = 0; k < 3; ++k) { copyBtn[k]->setVisible (id >= 0); pasteBtn[k]->setVisible (id >= 0); }
        for (auto& b : autoBtn) b.setVisible (id >= 0 && ses.model.kind (id) == Kind::Channel);
        autoAllBtn.setVisible (id >= 0 && ses.model.kind (id) == Kind::Channel);
        autoShown = -1; litPath = "-";
        if (id >= 0)
        {
            // ENTRADA
            addAndMakeVisible (stereoBtn);
            gIn.push_back (&stereoBtn);
            own (std::make_unique<MToggle> (ses, idFn(), "inv", U ("Ø"), m32ui::input), gIn);
            own (std::make_unique<MToggle> (ses, idFn(), "lc/on", "LC", m32ui::input), gIn);
            own (std::make_unique<MToggle> (ses, idFn(), "hc/on", "HC", m32ui::input), gIn);
            own (std::make_unique<MChoice> (ses, idFn(), "in/l", ses.model.stereo (id) ? "ENTRADA L" : "ENTRADA", physNames(), physValues()), gIn);
            if (ses.model.stereo (id)) own (std::make_unique<MChoice> (ses, idFn(), "in/r", "ENTRADA R", physNames(), physValues()), gIn);
            own (std::make_unique<MKnob> (ses, idFn(), "trim", "TRIM", m32ui::input, -24, 24, 0, "dB", false), gIn);
            own (std::make_unique<MKnob> (ses, idFn(), "lc/f", "LO CUT", m32ui::input, 20, 1000, 80, "Hz", true), gIn);
            own (std::make_unique<MKnob> (ses, idFn(), "hc/f", "HI CUT", m32ui::input, 1000, 20000, 18000, "Hz", true), gIn);
            // un bus: com hi arriben TOTS els envios (com el mode dels busos de la WING)
            if (ses.model.kind (id) == Kind::Bus)
            {
                auto mb = std::make_unique<MChoice> (ses, idFn(), "mode", U ("ENVIOS AL BUS"), juce::StringArray { "pre", "post", "sub" },
                                                     std::vector<double> {}, juce::StringArray { "PRE (pre-fader)", "POST (post-fader)", "SUBGRUP (sense nivell)" });
                mb->box.setTooltip (U ("Tots els envios que arriben a aquest bus: abans del fader, després, o com a subgrup "
                                   "(després del fader i del pan, a 0 dB: només ON)"));
                busModeBox = own (std::move (mb), gBus);
            }
            // GATE i DINÀMICA (amb un plugin al lloc, sense gràfic)
            // (Visualització -> Sense gràfics: cap gràfic, i l'RTA tampoc: és el fons del gràfic de l'EQ)
            const bool graphs = ! ses.noGraphs();
            dynControls ("gate", m32ui::gate, gGateHead, gGate);
            if (graphs && ses.model.getText (id, "gate/mdl") != mixer::kPluginModel) addAndMakeVisible (gateGraph);
            dynControls ("dyn", m32ui::dyn, gDynHead, gDyn);
            if (graphs && ses.model.getText (id, "dyn/mdl") != mixer::kPluginModel) addAndMakeVisible (dynGraph);
            // EQ
            own (std::make_unique<MToggle> (ses, idFn(), "eq/on", "EQ", m32ui::eq), gEqHead);
            if (graphs)
            {
                for (auto* b : { &rtaBtn, &rtaPosBtn }) { addAndMakeVisible (*b); gEqHead.push_back (b); }
                addAndMakeVisible (eqGraph);
            }
            eqControls (id);
            // ENVIAMENTS: una cel·la per envio (destí, nivell, presa, ON, treu) i "+ Envia a..."
            for (int t : ses.model.sendTargets (id))
            {
                const std::string p = ses.model.sendPath (id, t);
                const juce::Colour kc = kindColour (ses.model.kind (t));
                auto name = std::make_unique<juce::TextButton> (S (ses.model.name (t)));
                name->setColour (juce::TextButton::buttonColourId, kc.withAlpha (0.25f));
                name->setTooltip (U ("Obre ") + S (ses.model.name (t)));
                name->onClick = [this, t] { juce::MessageManager::callAsync ([this, t] { ses.select (t); }); };
                own (std::move (name), gSend);
                // a un bus, mana el mode del bus (PRE, POST o SUBGRUP: post-fader i post-pan a 0 dB, sense nivell, només ON);
                // a la resta, cada envio tria IN, PRE o POST
                const bool toBus = ses.model.kind (t) == Kind::Bus;
                const std::string mode = toBus ? ses.model.getText (t, "mode") : std::string();
                if (mode == "sub")
                {
                    auto l = std::make_unique<juce::Label> (juce::String(), U ("SUBGRUP · 0 dB"));
                    l->setJustificationType (juce::Justification::centred);
                    l->setFont (font (11.0f, true));
                    l->setColour (juce::Label::textColourId, kc);
                    l->setColour (juce::Label::outlineColourId, kc.withAlpha (0.5f));
                    l->setTooltip (U ("Subgrup: hi va el canal després del fader i del pan, a 0 dB. El nivell el porta el fader del canal."));
                    own (std::move (l), gSend);
                }
                else own (std::make_unique<MLevel> (ses, idFn(), p + "/lvl", kc), gSend);
                if (toBus)
                {
                    auto l = std::make_unique<juce::Label> (juce::String(), mode == "sub" ? U ("SUB") : mode == "pre" ? U ("PRE") : U ("POST"));
                    l->setJustificationType (juce::Justification::centred);
                    l->setFont (font (11.0f, true));
                    l->setColour (juce::Label::textColourId, dimText);
                    l->setTooltip (U ("El mode el tria el bus (a la pàgina del bus: ENVIOS AL BUS)"));
                    own (std::move (l), gSend);
                }
                else own (std::make_unique<MChoice> (ses, idFn(), p + "/tap", juce::String(), juce::StringArray { "in", "pre", "post" },
                                                     std::vector<double> {}, juce::StringArray { "IN", "PRE", "POST" }), gSend);
                own (std::make_unique<MToggle> (ses, idFn(), p + "/on", "ON", kc), gSend);
                auto rm = std::make_unique<juce::TextButton> (U ("×"));
                rm->setTooltip (U ("Treu l'envio"));
                rm->onClick = [this, id, t] { juce::MessageManager::callAsync ([this, id, t] { ses.model.removeSend (id, t); ses.changed(); }); };
                own (std::move (rm), gSend);
            }
            {
                auto box = std::make_unique<juce::ComboBox>();
                box->setTextWhenNothingSelected (U ("+ Envia a..."));
                for (int o : ses.model.stripIds())
                    if (ses.model.canSend (id, o)) box->addItem (kindName (ses.model.kind (o)) + "  " + S (ses.model.name (o)), o);
                if (box->getNumItems() == 0) box->setTextWhenNothingSelected (U ("(cap canal on enviar sense fer un bucle)"));
                auto* b = box.get();
                // (un envio nou neix a -oo: el puges tu)
                box->onChange = [this, b, id] { const int to = b->getSelectedId(); juce::MessageManager::callAsync ([this, id, to] { ses.model.addSend (id, to, -144.0f, mixer::TapPost); ses.changed(); }); };
                addSendBox = own (std::move (box), gSend);
            }
            // INSERTS: plugins (ON, nom -> finestra, amunt, treu) i "+ PLUGIN"
            for (int k = 0; k < ses.model.insertCount (id); ++k)
            {
                const std::string p = "ins/" + std::to_string (k);
                const std::string uid = ses.model.getText (id, p + "/uid");
                own (std::make_unique<MToggle> (ses, idFn(), p + "/on", "ON", juce::Colour (0xff9b7be0)), gIns);
                if (ses.model.getText (id, p + "/type") == "fx")
                {
                    // un efecte nostre: el nom obre la finestra amb els paràmetres
                    auto name = std::make_unique<juce::TextButton> (S (ses.model.getText (id, p + "/mdl")) + U ("  ·  ") + S (ses.model.getText (id, p + "/name")));
                    name->setColour (juce::TextButton::buttonColourId, wingAccent.withAlpha (0.22f));
                    name->setTooltip (U ("Efecte de Console Lab (WING): obre'n els paràmetres"));
                    name->onClick = [this, id, uid] { if (ses.openFx) ses.openFx (id, uid); };
                    own (std::move (name), gIns);
                }
                else
                {
                    const juce::String err = ses.rack->error (uid), note = ses.rack->note (uid);
                    const bool wrong = note.startsWith (U ("ATENCIÓ"));       // (s'ha obert un altre plugin: Waves)
                    auto name = std::make_unique<juce::TextButton> (S (ses.model.getText (id, p + "/name"))
                                                                    + (err.isNotEmpty() ? U (" (no s'obre)") : wrong ? U (" (⚠ un altre)") : juce::String()));
                    if (wrong) name->setColour (juce::TextButton::textColourOffId, juce::Colour (0xffe0412b));
                    name->setTooltip (err.isNotEmpty() ? err : U ("Obre la finestra del plugin") + U ("  ·  ") + S (ses.model.getText (id, p + "/maker")) + " " + S (ses.model.getText (id, p + "/format"))
                                                               + (note.isNotEmpty() ? U ("\n") + note : juce::String()));
                    name->onClick = [this, uid] { ses.rack->openEditor (uid); };
                    own (std::move (name), gIns);
                }
                // la seva latència (un efecte nostre: 0; un plugin: la que diu, a la freqüència de la targeta)
                const bool isFx = ses.model.getText (id, p + "/type") == "fx";
                own (std::make_unique<LatencyLabel> ([this, uid, isFx]
                {
                    if (isFx) return 0.0;
                    return ses.rack->latencyOf (uid);
                }), gInsLat);
                auto up = std::make_unique<juce::TextButton> (U ("▲"));
                up->setTooltip (U ("Abans (l'ordre dels inserts)"));
                up->setEnabled (k > 0);
                up->onClick = [this, id, k] { juce::MessageManager::callAsync ([this, id, k] { ses.model.moveInsert (id, k, k - 1); ses.changed(); }); };
                own (std::move (up), gIns);
                auto rm = std::make_unique<juce::TextButton> (U ("×"));
                rm->setTooltip (U ("Treu-lo"));
                rm->onClick = [this, id, k, uid] { juce::MessageManager::callAsync ([this, id, k, uid] { removeInsertSoftly (id, k, uid); }); };
                own (std::move (rm), gIns);
            }
            // la latència del canal (GATE / COMP i inserts encesos), al títol
            own (std::make_unique<LatencyLabel> ([this, id]
            {
                const double fs = ses.engine.sampleRate();
                return fs > 0 ? 1000.0 * ses.engine.stripLatency (id) / fs : 0.0;
            }, U ("latència del canal: ")), gInsTotal);
            {
                auto add = std::make_unique<juce::TextButton> ("+ PLUGIN");
                add->onClick = [this, id] { pluginMenu (id); };
                addPluginBtn = own (std::move (add), gIns);
                auto fx = std::make_unique<juce::TextButton> ("+ EFECTE");
                fx->setTooltip (U ("Un efecte de Console Lab: els del rack de la WING (reverbs, delays, modulació, EQ, dinàmica...)"));
                fx->onClick = [this, id] { fxMenu (id); };
                addFxBtn = own (std::move (fx), gInsAdd);
                if (ses.model.insertCount (id) == 0)
                    insNote = U ("Van després del COMP, abans del fader. La latència es compensa.")
                              + (ses.rack->known.getNumTypes() == 0 ? U ("\nEncara no hi ha plugins a la llista: Motor → Cerca plugins...") : juce::String());
            }
            // DELAY: ON, el temps i els metres
            {
                auto on = std::make_unique<MToggle> (ses, idFn(), "dly/on", "DELAY", delayCol);
                on->setTooltip (U ("Retarda la tira després dels inserts, abans del pre-fader (els envios PRE i POST, les sortides). "
                                   "No es compensa: és per alinear micros o altaveus."));
                own (std::move (on), gDly);
                own (std::make_unique<DelayKnob> (ses, idFn()), gDly);
                own (std::make_unique<DelayInfo> (ses, idFn()), gDly);
            }
            // CANAL: PAN, MUTE i fader
            own (std::make_unique<MKnob> (ses, idFn(), "pan", "PAN", wingAccent, -100, 100, 0, "", false), gFader);
            own (std::make_unique<MToggle> (ses, idFn(), "mute", "MUTE", mute), gFader);
            own (std::make_unique<SoloButton> (ses, idFn()), gFader);
            addAndMakeVisible (fader);
            curves();
        }
        layoutContent();
    }

    // ---- Copiar i enganxar GATE (0), EQ (1) i COMP (2) ---------------------------------------------------
    static std::string sectionKey (int k) { return k == 0 ? "gate" : k == 1 ? "eq" : "dyn"; }
    static juce::String sectionName (int k) { return k == 0 ? juce::String ("GATE") : k == 1 ? juce::String ("EQ") : juce::String ("COMP"); }
    void pasteMenu (int k)
    {
        const std::string key = sectionKey (k);
        wing::JValue data; std::string from;
        juce::PopupMenu m;
        if (! sectionFromClipboard (key, data, from))
        {
            m.addItem (1, U ("No hi ha cap ") + sectionName (k) + U (" copiat: copia'l amb la icona del costat"), false);
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (pasteBtn[k].get()));
            return;
        }
        juce::String what = sectionName (k);
        if (key != "eq") if (const auto* dm = mixer::findDyn (mixer::Model::text (&data, "mdl"))) what += U (" · ") + S (mixer::shown::name (dm->name));
        if (mixer::Model::isPluginSlot (&data)) what += U (" · ") + S (mixer::Model::text (&data, "plugin/name"));
        m.addSectionHeader (what + U (" de ") + S (from));
        const auto ids = ses.model.stripIds();
        std::vector<int> chans, buses;
        for (int id : ids) { if (ses.model.kind (id) == Kind::Channel) chans.push_back (id); if (ses.model.kind (id) == Kind::Bus) buses.push_back (id); }
        m.addItem (1, U ("Enganxa'l a ") + S (ses.model.name (cur())));
        m.addSeparator();
        m.addItem (2, U ("A tots els canals (") + juce::String ((int) chans.size()) + ")", ! chans.empty());
        m.addItem (3, U ("A tots els busos (") + juce::String ((int) buses.size()) + ")", ! buses.empty());
        m.addItem (4, U ("A totes les tires (") + juce::String ((int) ids.size()) + ")");
        juce::PopupMenu one;
        for (size_t i = 0; i < ids.size(); ++i) one.addItem (100 + (int) i, kindName (ses.model.kind (ids[i])) + "  " + S (ses.model.name (ids[i])));
        m.addSubMenu (U ("A una tira"), one);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (pasteBtn[k].get()), [this, key, data, what, ids, chans, buses] (int r)
        {
            std::vector<int> to;
            if (r == 1) to = { cur() };
            else if (r == 2) to = chans;
            else if (r == 3) to = buses;
            else if (r == 4) to = ids;
            else if (r >= 100 && r - 100 < (int) ids.size()) to = { ids[(size_t) r - 100] };
            if (to.empty()) return;
            auto apply = [this, key, data, to]
            {
                for (int id : to) ses.model.pasteSection (id, key, data);
                ses.changed();
            };
            if (to.size() == 1) { apply(); return; }
            // a moltes tires alhora: primer ho pregunta (no es pot desfer)
            juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, U ("Enganxar a ") + juce::String ((int) to.size()) + U (" tires"),
                                                U ("Es canviarà el ") + what + U (" de ") + juce::String ((int) to.size()) + U (" tires. No es pot desfer."),
                                                U ("Enganxa"), U ("Cancel·la"), nullptr,
                                                juce::ModalCallbackFunction::create ([apply] (int ok) { if (ok != 0) apply(); }));
        });
    }

    // Els efectes nostres, per famílies (com la pàgina d'efectes de la WING)
    void fxMenu (int id)
    {
        juce::PopupMenu m;
        const auto& lib = fxkit::catalog();                      // (els de la WING i els circuits de fxkit)
        std::vector<std::string> fams;
        for (const auto& fm : lib) if (mixer::shown::fx (fm) && std::find (fams.begin(), fams.end(), fm.family) == fams.end()) fams.push_back (fm.family);
        for (const auto& f : fams)
        {
            juce::PopupMenu sub;
            for (size_t k = 0; k < lib.size(); ++k)
            {
                if (lib[k].family != f || ! mixer::shown::fx (lib[k])) continue;
                sub.addItem ((int) k + 1, S (lib[k].code) + U ("  ·  ") + S (lib[k].name) + (! lib[k].emulated ? U ("  (encara no s'emula: passa el so)") : juce::String()));
            }
            m.addSubMenu (S (f), sub);
        }
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (addFxBtn), [this, id] (int r)
        {
            if (r <= 0 || r > (int) fxkit::catalog().size()) return;
            const std::string uid = juce::Uuid().toString().toStdString();
            if (ses.model.addFxInsert (id, uid, fxkit::catalog()[(size_t) r - 1].code) < 0) return;
            ses.changed();
            if (ses.openFx) ses.openFx (id, uid);
        });
    }

    // Treu un insert sense clic: si és encès, primer l'apaga (el motor el fon cap al sec, kFadeMs) i el treu una mica
    // després (pel uid: mentrestant l'ordre pot haver canviat)
    void removeInsertSoftly (int id, int k, const std::string& uid)
    {
        const std::string p = "ins/" + std::to_string (k);
        if (uid.empty() || ! ses.model.getFlag (id, p + "/on"))
        {
            ses.model.removeInsert (id, k);
            ses.changed();
            return;
        }
        ses.model.setFlagAlone (id, p + "/on", false);           // (només aquesta: no és un moviment del gang)
        ses.changed();
        juce::Component::SafePointer<StripPage> sp (this);
        juce::Timer::callAfterDelay (150, [sp, id, uid]
        {
            if (sp == nullptr) return;
            auto& m = sp->ses.model;
            for (int j = 0; j < m.insertCount (id); ++j)
                if (m.getText (id, "ins/" + std::to_string (j) + "/uid") == uid) { m.removeInsert (id, j); sp->ses.changed(); return; }
        });
    }

    // "+ PLUGIN": la finestra amb la cerca, els fabricants i els plugins (PluginBrowser.h). Una sola; si ja és oberta,
    // passa a ser per a aquest canal.
    // slot "gate" / "dyn": el plugin va en aquest lloc (en lloc del model de dinàmica), no als inserts
    void pluginMenu (int id, const std::string& slot = {})
    {
        browser.reset();
        const juce::String where = slot.empty() ? U ("Afegeix un plugin") : slot == "gate" ? U ("Plugin al GATE") : U ("Plugin a la DINÀMICA");
        browser = std::make_unique<PluginBrowserWindow> (where + U ("  ·  ") + S (ses.model.name (id)), *ses.rack, *ses.settings,
            [this, id, slot] (const juce::PluginDescription& d)
            {
                if (slot.empty()) ses.model.addInsert (id, PluginRack::fieldsFor (d));
                else ses.model.setDynPlugin (id, slot, PluginRack::fieldsFor (d));
                ses.changed();
                juce::MessageManager::callAsync ([this] { browser.reset(); });
            },
            [this] { juce::MessageManager::callAsync ([this] { browser.reset(); }); });
    }

    // ---- Disposició ---------------------------------------------------------------------------------------
    static void grid (const std::vector<juce::Component*>& cs, juce::Rectangle<int> a, int cols, int h)
    {
        if (cs.empty() || cols <= 0) return;
        const int w = a.getWidth() / cols;
        for (size_t k = 0; k < cs.size(); ++k)
        {
            juce::Rectangle<int> cell (a.getX() + (int) (k % (size_t) cols) * w, a.getY() + (int) (k / (size_t) cols) * h, w, h);
            if (dynamic_cast<juce::Button*> (cs[k]) != nullptr) cell = cell.withSizeKeepingCentre (w - 8, std::min (24, h));   // (un botó, de l'alçada d'un botó)
            cs[k]->setBounds (cell);
        }
    }
    // Controls d'un model de dinàmica: una graella a baix, i el que queda per al gràfic
    static juce::Rectangle<int> knobGrid (const std::vector<juce::Component*>& cs, juce::Rectangle<int> a, int cols)
    {
        const int n = (int) cs.size();
        if (n == 0) return a;
        const int rows = (n + cols - 1) / cols;
        const int kh = juce::jlimit (40, 56, (a.getHeight() - 90) / rows);
        auto g = a.removeFromBottom (std::min (a.getHeight() - 40, rows * kh));
        grid (cs, g, cols, kh);
        return a;
    }
    // Sense gràfics: una graella centrada que omple l'espai (cada cel·la, fins a maxH); els potenciòmetres, grans. Els
    // botons i els desplegables, de la seva alçada, al mig de la cel·la.
    static void bigGrid (const std::vector<juce::Component*>& cs, juce::Rectangle<int> a, int cols, int maxH)
    {
        if (cs.empty() || cols <= 0) return;
        const int rows = ((int) cs.size() + cols - 1) / cols;
        const int h = juce::jlimit (40, maxH, a.getHeight() / rows);
        const int w = std::min (a.getWidth() / cols, maxH);
        const int x0 = a.getX() + (a.getWidth() - w * cols) / 2;
        for (size_t k = 0; k < cs.size(); ++k)
        {
            const juce::Rectangle<int> cell (x0 + (int) (k % (size_t) cols) * w, a.getY() + (int) (k / (size_t) cols) * h, w, h);
            if (auto* kn = dynamic_cast<Knob*> (cs[k])) { kn->setBig (h >= 80); kn->setBounds (cell.reduced (4, 3)); }
            else if (dynamic_cast<juce::Button*> (cs[k]) != nullptr) cs[k]->setBounds (cell.withSizeKeepingCentre (w - 14, 30));
            else cs[k]->setBounds (cell.withSizeKeepingCentre (w - 10, std::min (h, 44)));
        }
    }
    void layoutContent()
    {
        if (cur() < 0) return;
        // ENTRADA: ST, Ø, LC, HC; les entrades; TRIM, LO CUT, HI CUT
        {
            auto a = boxIn.reduced (8).withTrimmedTop (22);
            auto tg = a.removeFromTop (26);
            const int w = tg.getWidth() / 4;
            for (int k = 0; k < 4 && k < (int) gIn.size(); ++k) gIn[(size_t) k]->setBounds (tg.removeFromLeft (w).reduced (2, 0));
            a.removeFromTop (6);
            size_t k = 4;
            const int nIn = ses.model.stereo (cur()) ? 2 : 1;
            for (int i = 0; i < nIn && k < gIn.size(); ++i, ++k) gIn[k]->setBounds (a.removeFromTop (40));
            a.removeFromTop (6);
            std::vector<juce::Component*> kn (gIn.begin() + (long) k, gIn.end());
            grid (kn, a.removeFromTop (64), 3, 64);
            a.removeFromTop (10);
            if (busModeBox != nullptr) busModeBox->setBounds (a.removeFromTop (42));
        }
        // GATE / DINÀMICA: el botó i el model a dalt, el gràfic al mig, els controls a baix
        const bool graphs = ! ses.noGraphs();
        auto dynBox = [this, graphs] (juce::Rectangle<int> box, std::vector<juce::Component*>& head, std::vector<juce::Component*>& knobs, DynGraph& gph, int cols,
                                      const char* slot)
        {
            auto a = box.reduced (8).withTrimmedTop (22);
            auto h = a.removeFromTop (26);
            if (head.size() >= 2) { head[0]->setBounds (h.removeFromLeft (70)); h.removeFromLeft (6); head[1]->setBounds (h); }
            a.removeFromTop (6);
            const bool plugin = ses.model.getText (cur(), std::string (slot) + "/mdl") == mixer::kPluginModel;
            if (! graphs && ! plugin)                                 // sense gràfic: els controls ocupen tota la caixa, més grans
            {
                a.removeFromTop (4);
                bigGrid (knobs, a, cols, 120);
                return;
            }
            if (plugin)                                               // un plugin al lloc: el nom (obre la finestra), gran
            {
                if (! knobs.empty()) knobs[0]->setBounds (a.removeFromTop (40));
                a.removeFromTop (4);
                if (knobs.size() > 1) knobs[1]->setBounds (a.removeFromTop (40));
                return;
            }
            auto g = knobGrid (knobs, a, cols);
            g.removeFromRight (12);
            const int s = std::min (g.getWidth(), g.getHeight());
            gph.setBounds (g.withSizeKeepingCentre (s, s));
            gph.setVisible (s >= 40);
        };
        dynBox (boxGate, gGateHead, gGate, gateGraph, 3, "gate");
        dynBox (boxDyn, gDynHead, gDyn, dynGraph, 4, "dyn");
        // EQ: botó, gràfic i una columna per banda (tipus, G, F, Q)
        {
            auto a = boxEq.reduced (8).withTrimmedTop (22);
            if (! gEqHead.empty())
            {
                auto h = a.removeFromTop (26);
                gEqHead[0]->setBounds (h.removeFromLeft (70));
                if (gEqHead.size() >= 3)                                       // (RTA i POST EQ: només amb el gràfic)
                {
                    gEqHead[2]->setBounds (h.removeFromRight (64));
                    h.removeFromRight (4);
                    gEqHead[1]->setBounds (h.removeFromRight (48));
                }
            }
            a.removeFromTop (6);
            if (! graphs)
            {
                // sense gràfic: els botons de les bandes, grans; a sota, els botons i desplegables de la triada, i a sota
                // de tot, els seus potenciòmetres, grans
                auto chips = a.removeFromTop (34);
                for (auto* c : gEqChips) c->setBounds (chips.removeFromLeft (44).withTrimmedRight (4));
                a.removeFromTop (12);
                if (gEq.size() == 1) gEq[0]->setBounds (a.removeFromTop (40));                         // (sense bandes: el text)
                else if (! gEq.empty())
                {
                    std::vector<juce::Component*> small, knobs;
                    for (auto* c : gEq) (dynamic_cast<Knob*> (c) != nullptr ? knobs : small).push_back (c);
                    auto row = a.removeFromTop (44);
                    int units = 0, fixed = 0;
                    auto btnW = [] (juce::Component* c) { return dynamic_cast<MToggle*> (c) != nullptr ? 60 : dynamic_cast<juce::TextButton*> (c) != nullptr ? 34 : 0; };
                    for (auto* c : small) { fixed += btnW (c) + 6; units += btnW (c) > 0 ? 0 : 1; }
                    const int u = std::min (170, std::max (0, row.getWidth() - fixed) / std::max (1, units));
                    for (auto* c : small)
                    {
                        const int bw = btnW (c);
                        auto cell = row.removeFromLeft (bw > 0 ? bw : u);
                        row.removeFromLeft (6);
                        c->setBounds (bw > 0 ? cell.withSizeKeepingCentre (cell.getWidth(), 30) : cell);
                    }
                    a.removeFromTop (14);
                    bigGrid (knobs, a, std::max (1, (int) knobs.size()), 140);
                }
            }
            else
            {
                // a baix: els botons de les bandes i els controls de la triada; la resta, el gràfic
                auto ctl = a.removeFromBottom (std::min (a.getHeight() / 2, 66));
                auto chips = a.removeFromBottom (22);
                eqGraph.setBounds (a.withTrimmedBottom (4));
                for (auto* c : gEqChips) { c->setBounds (chips.removeFromLeft (26).withTrimmedRight (3)); }
                ctl.removeFromTop (4);
                if (gEq.size() == 1) gEq[0]->setBounds (ctl);                       // (sense bandes: el text)
                else if (! gEq.empty())
                {
                    // ON, DIN, AUTO i × d'amplada fixa; FORMA i PENDENT, desplegables (3 parts); FREQ, GUANY, Q, RANG i
                    // LLINDAR, potenciòmetres (2 parts)
                    auto btnW = [] (juce::Component* c) { return dynamic_cast<MToggle*> (c) != nullptr ? 44 : dynamic_cast<juce::TextButton*> (c) != nullptr ? 26 : 0; };
                    int units = 0, fixed = 0;
                    for (auto* c : gEq) { fixed += btnW (c); units += btnW (c) > 0 ? 0 : dynamic_cast<MChoice*> (c) != nullptr ? 3 : 2; }
                    const int u = std::max (0, ctl.getWidth() - fixed) / std::max (1, units);
                    for (auto* c : gEq)
                    {
                        const int bw = btnW (c);
                        const int w = bw > 0 ? bw : dynamic_cast<MChoice*> (c) != nullptr ? 3 * u : 2 * u;
                        auto cell = ctl.removeFromLeft (w).reduced (2, 0);
                        c->setBounds (bw > 0 ? cell.withSizeKeepingCentre (cell.getWidth(), 24) : cell);
                    }
                }
            }
        }
        // ENVIAMENTS: cel·les de 5 controls (nom, nivell, presa, ON, ×) i el "+"
        {
            auto a = boxSend.reduced (8).withTrimmedTop (24);
            const int cellW = 124, cellH = 96, cols = std::max (1, a.getWidth() / cellW);
            const int n = gSend.empty() ? 0 : (int) (gSend.size() - 1) / 5;
            for (int c = 0; c < n; ++c)
            {
                auto cell = juce::Rectangle<int> (a.getX() + (c % cols) * cellW, a.getY() + (c / cols) * cellH, cellW - 6, cellH - 6);
                gSend[(size_t) c * 5]->setBounds (cell.removeFromTop (22));
                cell.removeFromTop (3);
                gSend[(size_t) c * 5 + 1]->setBounds (cell.removeFromTop (24));
                cell.removeFromTop (3);
                auto row = cell.removeFromTop (24);
                gSend[(size_t) c * 5 + 2]->setBounds (row.removeFromLeft (58));
                row.removeFromLeft (3);
                gSend[(size_t) c * 5 + 4]->setBounds (row.removeFromRight (24));
                row.removeFromRight (3);
                gSend[(size_t) c * 5 + 3]->setBounds (row);
            }
            if (addSendBox != nullptr)
                addSendBox->setBounds (juce::Rectangle<int> (a.getX() + (n % cols) * cellW, a.getY() + (n / cols) * cellH, std::min (a.getWidth(), cellW * 2 - 6), 24));
        }
        // INSERTS: una fila per plugin (ON, nom, latència, ▲, ×) i el "+"; la latència del canal, al títol
        {
            if (! gInsTotal.empty()) gInsTotal[0]->setBounds (boxIns.reduced (8, 5).removeFromTop (16).removeFromRight (200));
            auto a = boxIns.reduced (8).withTrimmedTop (24);
            const int n = gIns.empty() ? 0 : (int) (gIns.size() - 1) / 4;
            for (int k = 0; k < n; ++k)
            {
                auto row = a.removeFromTop (26);
                a.removeFromTop (4);
                gIns[(size_t) k * 4]->setBounds (row.removeFromLeft (40));
                row.removeFromLeft (4);
                gIns[(size_t) k * 4 + 3]->setBounds (row.removeFromRight (26));
                row.removeFromRight (2);
                gIns[(size_t) k * 4 + 2]->setBounds (row.removeFromRight (26));
                row.removeFromRight (4);
                if ((size_t) k < gInsLat.size()) { gInsLat[(size_t) k]->setBounds (row.removeFromRight (58)); row.removeFromRight (6); }
                gIns[(size_t) k * 4 + 1]->setBounds (row);
            }
            {
                auto row = a.removeFromTop (26);
                if (addPluginBtn != nullptr) addPluginBtn->setBounds (row.removeFromLeft (110));
                row.removeFromLeft (6);
                if (addFxBtn != nullptr) addFxBtn->setBounds (row.removeFromLeft (110));
            }
            a.removeFromTop (6);
            insNoteArea = a.removeFromTop (48);
        }
        // DELAY
        if (gDly.size() >= 3)
        {
            auto a = boxDly.reduced (8).withTrimmedTop (24);
            gDly[0]->setBounds (a.removeFromTop (26));
            a.removeFromTop (8);
            gDly[1]->setBounds (a.removeFromTop (64).withSizeKeepingCentre (80, 64));
            a.removeFromTop (4);
            gDly[2]->setBounds (a.removeFromTop (16));
        }
        // CANAL
        {
            auto a = boxFader.reduced (8).withTrimmedTop (22);
            if (gFader.size() >= 3)
            {
                gFader[0]->setBounds (a.removeFromTop (64).withSizeKeepingCentre (80, 64));
                a.removeFromTop (4);
                gFader[2]->setBounds (a.removeFromTop (24).reduced (4, 0));       // SOLO
                a.removeFromTop (4);
                gFader[1]->setBounds (a.removeFromTop (24).reduced (4, 0));       // MUTE
            }
            a.removeFromTop (8);
            dbArea = a.removeFromBottom (16);
            // el fader (amb l'escala a l'esquerra) i el mesurador enganxat a la dreta, junts i al mig (com a CANALS)
            a = a.withSizeKeepingCentre (std::min (a.getWidth(), 72), a.getHeight());
            meterArea = a.removeFromRight (12);
            a.removeFromRight (1);
            fader.setBounds (a);
        }
        repaint();
    }

    juce::ComboBox stripBox;
    juce::TextButton moveBtn[2];
    std::unique_ptr<IconButton> copyBtn[3], pasteBtn[3];
    // AUTOAJUST: 0 ENTRADA (el TRIM), 1 GATE, 2 EQ, 3 DINÀMICA
    static constexpr int kAutoMod[4] = { Session::AutoTrim, Session::AutoGate, Session::AutoEq, Session::AutoComp };
    juce::TextButton autoBtn[4], autoAllBtn;
    int autoShown = -1;                              // (el que ensenyen els botons: canal, mòduls, segons i missatge)
    int allOn = -1;                                  // (el canal on s'està posant un AUTOAJUST DEL CANAL)
    juce::String autoSeen;
    std::string litPath = "-";                       // (el potenciòmetre encès: el que mou un AUTOAJUST; "-": cal tornar-ho a mirar)
    void tickAuto()
    {
        const int id = cur();
        if (! autoBtn[0].isVisible()) return;
        // el paràmetre que un AUTOAJUST està movent ara: encès (si és d'una banda de l'EQ, aquesta banda, triada)
        if (const std::string p = ses.autoPath (id); p != litPath)
        {
            litPath = p;
            if (p.rfind ("eq/bands/", 0) == 0)
                if (const int k = std::atoi (p.c_str() + 9); k != eqSel && k < ses.model.eqBandCount (id)) { eqSel = k; ses.changed(); }
            for (auto* b : bound) if (auto* k = dynamic_cast<MKnob*> (b)) k->setLit (! p.empty() && k->path == p);
        }
        const int mods = ses.autoMods (id), glide = ses.autoGlide (id), secs = ses.autoSecs (id), need = ses.autoNeed();
        const juce::String msg = ses.autoMsg (id);
        const bool can = ses.connected() && ses.canListen();
        const int key = ((id * 31 + mods) * 17 + glide) * 61 + secs + (can ? 7 : 0);
        if (key == autoShown && msg == autoSeen) return;
        autoShown = key; autoSeen = msg;
        static const char* what[4] = {
            "porta els pics dels moments forts al NIVELL (el de Canal → Processa els canals; per defecte -12 dBFS de pic)",
            "posa el GATE: el llindar entre la sang (quan el seu instrument calla) i els cops; porta per al bombo, la caixa i els "
            "toms, expansor suau per a la resta",
            "posa l'EQ de partida: talls on sobra (segons el que sent) i realços suaus, segons l'instrument (substitueix la que hi ha)",
            "posa el compressor segons l'instrument, i el seu GAIN perquè en surtin els pics com hi entren (amb el LO CUT i l'EQ d'ara)" };
        for (int k = 0; k < 4; ++k)
        {
            auto& b = autoBtn[k];
            const bool on = (mods & kAutoMod[k]) != 0, moving = (glide & kAutoMod[k]) != 0;
            b.setButtonText (moving ? U ("AJUSTANT") : on ? U ("● ") + juce::String (secs) + "/" + juce::String (need) + " s" : juce::String ("AUTOAJUST"));
            b.setColour (juce::TextButton::buttonColourId, moving ? MKnob::litColour() : on ? juce::Colour (0xffd23a32) : m32ui::panel.brighter (0.12f));
            b.setColour (juce::TextButton::textColourOffId, moving ? juce::Colours::black : m32ui::text);
            b.setEnabled (can || on || moving);
            juce::String tip = can ? U ("AUTOAJUST: el motor escolta aquest canal (feu-lo sonar com sonarà) i, quan n'ha sentit ") + juce::String (need)
                                         + U (" s, ") + U (what[k]) + U (". Es pot desfer; tornar-lo a prémer abans, el cancel·la.")
                                   : U ("Aquest motor no pot escoltar (cal un Mac amb macOS 12 o més).");
            if (on) tip << U ("\nEscoltant: ") << secs << U (" s de so de ") << need << ".";
            if (moving) tip << U ("\nS'hi està posant: cada paràmetre es mou fins al seu valor (el que s'encén). Prémer-lo: acabar ja.");
            if (msg.isNotEmpty()) tip << U ("\nL'últim autoajust d'aquest canal: ") << msg;
            b.setTooltip (tip);
        }
        // el del canal sencer: escoltant (l'etapa: el TRIM o la resta), posant-s'hi o res
        {
            const bool all = (mods & Session::AutoLc) != 0, moving = glide != 0 && (all || allOn == id);
            if (all) allOn = id; else if (! moving) allOn = -1;
            auto& b = autoAllBtn;
            b.setButtonText (moving ? U ("AJUSTANT EL CANAL")
                             : all ? U ("● ") + ((mods & Session::AutoTrim) ? U ("TRIM") : U ("GATE · EQ · COMP")) + "  " + juce::String (secs) + "/" + juce::String (need) + " s"
                                   : U ("AUTOAJUST DEL CANAL"));
            b.setColour (juce::TextButton::buttonColourId, moving ? MKnob::litColour() : all ? juce::Colour (0xffd23a32) : m32ui::panel.brighter (0.12f));
            b.setColour (juce::TextButton::textColourOffId, moving ? juce::Colours::black : m32ui::text);
            b.setEnabled (can || all || moving);
            juce::String tip = can ? U ("AUTOAJUST DEL CANAL: tot el canal, per etapes i per ordre. Primer el TRIM (el motor escolta ") + juce::String (need)
                                         + U (" s i porta els pics al NIVELL); després, amb el TRIM nou, torna a escoltar i posa el GATE, el LO CUT "
                                              "(el de l'instrument), l'EQ de partida i el COMP (amb el seu GAIN). Feu sonar el canal com sonarà. Es pot "
                                              "desfer; tornar-lo a prémer abans, el cancel·la (mentre s'hi posa, l'acaba ja).")
                                   : U ("Aquest motor no pot escoltar (cal un Mac amb macOS 12 o més).");
            if (msg.isNotEmpty()) tip << U ("\nL'últim autoajust d'aquest canal: ") << msg;
            b.setTooltip (tip);
        }
    }
    juce::Label title;
    juce::TextEditor nameEd;
    juce::TextButton stereoBtn, delBtn, copyStripBtn, pasteStripBtn, colourBtn, strongBtn, safeBtn, gangBtn;
    juce::Slider fader;
    DynGraph gateGraph, dynGraph;
    EqGraph eqGraph;
    struct EqDesign { mixer::pq::Sos s[mixer::pq::kMaxSos]; int n = 0; bool on = true; };
    std::vector<EqDesign> eqDesign;                          // (les bandes, en biquads, per al gràfic; amb el guany d'ara)
    std::vector<EqDesign> eqLo, eqHi;                        // (les dinàmiques: al guany de la banda i al guany + rang)
    std::vector<float> eqLive;                               // (la variació d'ara de cada banda dinàmica, del motor)
    double eqRate = 48000.0;
    int eqSel = -1;                                          // la banda triada (els controls de sota)
    std::vector<juce::Component*> gEqChips;
    m32::Biquad lcCurve, hcCurve;
    mixer::DynSlotCfg gateCfg, dynCfg;
    std::vector<std::unique_ptr<juce::Component>> comps;
    std::vector<Bound*> bound;
    std::vector<juce::Component*> gIn, gGateHead, gGate, gEqHead, gEq, gDynHead, gDyn, gSend, gIns, gInsAdd, gFader, gBus, gInsLat, gInsTotal, gDly;
    juce::Component* addSendBox = nullptr;
    juce::Component* addPluginBtn = nullptr;
    juce::Component* addFxBtn = nullptr;
    juce::Component* busModeBox = nullptr;
    juce::Rectangle<int> boxIn, boxGate, boxEq, boxDyn, boxSend, boxIns, boxDly, boxFader, meterArea, dbArea, insNoteArea;
    juce::String insNote;
    std::string built, comboSig;
    float hold = 0, holdR = 0, inLevel = 0, dynGr = 0, gateGr = 0;
    bool updating = false;
    static constexpr int kPlugPick = 9000, kPlugNow = 9001;      // (al desplegable del GATE / COMP: triar un plugin, el que hi ha)
    std::unique_ptr<PluginBrowserWindow> browser;              // (l'últim: es tanca abans que la resta)
};

// ============================================================================================================
// E/S: les entrades de cada tira i què surt per cada sortida física
// ============================================================================================================
class IoPage : public Page
{
public:
    explicit IoPage (Session& s) : Page (s)
    {
        inView.setViewedComponent (&inContent, false);
        outView.setViewedComponent (&outContent, false);
        addAndMakeVisible (inView);
        addAndMakeVisible (outView);
    }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (bg);
        drawBox (g, boxIn, U ("ENTRADES: les entrades físiques de cada canal"), m32ui::input);
        drawBox (g, boxOut, U ("SORTIDES FÍSIQUES: què surt per cada una"), wingAccent);
        drawBox (g, boxMon, U ("EL TEU MONITOR: el que sents als cascos (els teus SOLO o, sense cap solo, la font). Només és d'aquest control"), soloCol);
        g.setColour (dimText); g.setFont (font (11.0f, true));
        g.drawText (U ("SORTIDA: UNA TARGETA D'AQUEST ORDINADOR O SORTIDES DEL MOTOR"), monCaption, juce::Justification::centredLeft);
        bool bad = false;
        const auto st = monitorState (ses, bad);
        g.setColour (bad ? meterClip.withAlpha (0.9f) : dimText); g.setFont (font (11.0f));
        g.drawFittedText (st, monNote, juce::Justification::centredLeft, 1);
    }
    void tick() override
    {
        if (++ticks % 10 != 0) return;                       // (3 vegades per segon: el text de com va el monitor)
        bool bad = false;
        const auto st = monitorState (ses, bad);
        if (st != shownState) { shownState = st; repaint (monNote); }
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (8, 6);
        boxIn = r.removeFromLeft (r.getWidth() / 2 - 3);
        r.removeFromLeft (6);
        boxMon = r.removeFromBottom (226);
        r.removeFromBottom (6);
        boxOut = r;
        inView.setBounds (boxIn.reduced (8).withTrimmedTop (24));
        outView.setBounds (boxOut.reduced (8).withTrimmedTop (24));
        layout();
    }
    void sync() override
    {
        std::string sig = std::to_string (ses.inChoices()) + "/" + std::to_string (ses.outChoices());
        for (int id : ses.model.stripIds()) sig += "," + std::to_string (id) + ses.model.name (id) + (ses.model.stereo (id) ? "s" : "m");
        if (sig != built) { built = sig; rebuild(); }
        for (auto* b : bound) b->refresh();
        updating = true;
        for (size_t k = 0; k < outBoxes.size(); ++k)
        {
            int sel = 1;
            if (const auto* o = ses.model.findOut ((int) k))
            {
                const int strip = (int) mixer::Model::num (o, "strip", -1), tap = mixer::tapOf (mixer::Model::text (o, "tap")), side = mixer::Model::text (o, "side") == "R" ? 1 : 0;
                for (size_t i = 0; i < codes.size(); ++i) if (codes[i].strip == strip && codes[i].tap == tap && codes[i].side == side) sel = (int) i + 1;
            }
            if (! outBoxes[k]->isPopupActive()) outBoxes[k]->setSelectedId (sel, juce::dontSendNotification);
        }
        updating = false;
        fillMonitorOut();
        repaint (boxMon);
    }

private:
    struct Code { int strip, tap, side; };
    // La targeta i els canals del monitor (MonitorOut: no són del xou, són d'aquest ordinador)
    void fillMonitorOut (bool rescan = false)
    {
        auto& mo = ses.monitorOut();
        updating = true;
        if (rescan || monDev.getNumItems() == 0)
        {
            monDev.clear (juce::dontSendNotification);
            monDev.addItem (U ("— (cap)"), 1);
            devNames = mo.devices();
            // les sortides del motor, directe (si el motor és en aquest ordinador, la seva targeta no s'obre també aquí)
            if (ses.isLocalMotor() && ses.cardName.isNotEmpty()) devNames.removeString (ses.cardName);
            devNames.insert (0, control::MonitorOut::kMotor);
            if (mo.chosen().isNotEmpty() && ! devNames.contains (mo.chosen())) devNames.add (mo.chosen());   // (la triada, encara que ara no hi sigui)
            for (int k = 0; k < devNames.size(); ++k)
                monDev.addItem (devNames[k] == control::MonitorOut::kMotor
                                    ? U ("SORTIDES DEL MOTOR") + (ses.cardName.isNotEmpty() ? U (": ") + ses.cardName : juce::String())
                                    : devNames[k], k + 2);
        }
        monDev.setSelectedId (mo.chosen().isEmpty() ? 1 : devNames.indexOf (mo.chosen()) + 2, juce::dontSendNotification);
        monCh.clear (juce::dontSendNotification);
        if (mo.direct())
        {
            // les sortides del motor (" · en ús": ja hi surt alguna cosa del xou, i el monitor la trepitjaria; el nom d'un
            // control: ja hi surt el seu monitor). Triades en un altre motor: cap de marcada (se n'ha de triar una)
            const int n = ses.numOuts();
            for (int k = 0; k < n; k += 2)
            {
                juce::String t = motorPair (k, n);
                if (const auto other = motorOutMonitor (ses, k); other.isNotEmpty()) t << U (" · ") << other;
                else if (motorOutUse (ses, k).isNotEmpty()) t << U (" · en ús");
                monCh.addItem (t, k / 2 + 1);
            }
            monCh.setSelectedId (ses.monitorPhys() >= 0 ? mo.firstChannel() / 2 + 1 : 0, juce::dontSendNotification);
            monCh.setEnabled (n > 2);
        }
        else
        {
            const auto pairs = mo.channelPairs();
            for (int k = 0; k < pairs.size(); ++k) monCh.addItem (U ("canals ") + pairs[k], k + 1);
            monCh.setSelectedId (mo.firstChannel() / 2 + 1, juce::dontSendNotification);
            monCh.setEnabled (pairs.size() > 1);
        }
        updating = false;
    }
    void rebuild()
    {
        for (auto& c : monComps) removeChildComponent (c.get());
        monComps.clear();
        bound.clear(); inRows.clear(); inContent.removeAllChildren();
        outBoxes.clear(); outLabels.clear(); outContent.removeAllChildren(); codes.clear(); items.clear();
        juce::StringArray phys { U ("—") };
        std::vector<double> vals { -1.0 };
        for (int k = 0; k < ses.inChoices(); ++k) { phys.add ("IN " + juce::String (k + 1)); vals.push_back (k); }
        for (int id : ses.model.stripIds())
        {
            auto l = std::make_unique<juce::Label> (juce::String(), kindName (ses.model.kind (id)) + "  " + S (ses.model.name (id)));
            l->setColour (juce::Label::textColourId, kindColour (ses.model.kind (id)));
            inContent.addAndMakeVisible (*l);
            inRows.push_back (std::move (l));
            for (const char* side : { "in/l", "in/r" })
            {
                const bool use = std::string (side) == "in/l" || ses.model.stereo (id);
                auto c = std::make_unique<MChoice> (ses, [id] { return id; }, side, juce::String(), phys, vals);
                bound.push_back (c.get());
                if (use) inContent.addAndMakeVisible (*c); else inContent.addChildComponent (*c);
                inRows.push_back (std::move (c));
            }
        }
        items.add (U ("—")); codes.push_back ({ -1, 0, 0 });
        for (int id : ses.model.stripIds())
        {
            const juce::String n = S (ses.model.name (id));
            const bool st = ses.model.stereo (id);
            items.add (n + "  post L"); codes.push_back ({ id, mixer::TapPost, 0 });
            items.add (n + "  post R"); codes.push_back ({ id, mixer::TapPost, 1 });
            items.add (n + (st ? "  pre L" : "  pre")); codes.push_back ({ id, mixer::TapPre, 0 });
            if (st) { items.add (n + "  pre R"); codes.push_back ({ id, mixer::TapPre, 1 }); }
            items.add (n + (st ? "  entrada L" : "  entrada")); codes.push_back ({ id, mixer::TapInput, 0 });
            if (st) { items.add (n + "  entrada R"); codes.push_back ({ id, mixer::TapInput, 1 }); }
        }
        for (int k = 0; k < ses.outChoices(); ++k)
        {
            auto l = std::make_unique<juce::Label> (juce::String(), "OUT " + juce::String (k + 1));
            l->setColour (juce::Label::textColourId, dimText);
            outContent.addAndMakeVisible (*l);
            outLabels.push_back (std::move (l));
            auto b = std::make_unique<juce::ComboBox>();
            for (int i = 0; i < items.size(); ++i) b->addItem (items[i], i + 1);
            auto* raw = b.get();
            b->onChange = [this, raw, k]
            {
                const int i = raw->getSelectedId() - 1;
                if (i < 0 || updating) return;
                const auto c = codes[(size_t) i];
                if (c.strip == -1) ses.model.clearOut (k); else ses.model.setOut (k, c.strip, c.tap, c.side);   // (-1: "—")
                ses.changed();
            };
            outContent.addAndMakeVisible (*b);
            outBoxes.push_back (std::move (b));
        }
        // MONITOR: la font sense solo, PFL / AFL, EXCLUSIU, MONO, DIM i el nivell; i on surt (la targeta d'aquest ordinador)
        {
            const IdFn mon = [] { return mixer::kMonitorId; };
            juce::StringArray srcNames { U ("—"), U ("EL PRIMER MAIN") };
            std::vector<double> srcIds { -1.0, 0.0 };
            for (int id : ses.model.stripIds()) { srcNames.add (kindName (ses.model.kind (id)) + "  " + S (ses.model.name (id))); srcIds.push_back (id); }
            const juce::StringArray taps { "pre", "post" }, tapNames { "PFL (pre-fader)", "AFL (post-fader)" };
            auto add = [this] (std::unique_ptr<juce::Component> c)
            {
                if (auto* b = dynamic_cast<Bound*> (c.get())) bound.push_back (b);
                addAndMakeVisible (*c);
                monComps.push_back (std::move (c));
            };
            add (std::make_unique<MChoice> (ses, mon, "src", U ("FONT SENSE SOLO"), juce::StringArray(), srcIds, srcNames));
            add (std::make_unique<MChoice> (ses, mon, "chTap", U ("SOLO DELS CANALS"), taps, std::vector<double> {}, tapNames));
            add (std::make_unique<MChoice> (ses, mon, "busTap", U ("SOLO DE BUSOS · MAINS · MATRIUS"), taps, std::vector<double> {}, tapNames));
            add (std::make_unique<MToggle> (ses, mon, "excl", "EXCLUSIU", soloCol));
            add (std::make_unique<MToggle> (ses, mon, "mono", "MONO", soloCol));
            add (std::make_unique<MToggle> (ses, mon, "dim", "DIM", wingAccent));
            add (std::make_unique<MKnob> (ses, mon, "dimDb", "DIM", wingAccent, -40, 0, -20, "dB", false));
            add (std::make_unique<MKnob> (ses, mon, "lvl", "NIVELL", soloCol, -60, 10, 0, "dB", false));
            add (std::make_unique<MToggle> (ses, mon, "sofCue", U ("SOF › CUE"), soloCol));
            if (auto* b = dynamic_cast<juce::TextButton*> (monComps[3].get())) b->setTooltip (U ("Encendre un solo apaga els altres"));
            if (auto* b = dynamic_cast<juce::TextButton*> (monComps[8].get()))
                b->setTooltip (U ("SOF › CUE: amb el SOF encès (pàgina CANALS), el SOLO del bus o la matriu del SOF: sents el que hi "
                                  "envies. En acabar el SOF (o canviar de bus), es treu."));
            if (monDev.getParentComponent() == nullptr)
            {
                monDev.setTooltip (U ("On surt el teu monitor: una targeta d'aquest ordinador (el so arriba del motor per la xarxa) o dues "
                                      "sortides del motor (directe, sense xarxa: p. ex. uns cascos sense fils connectats al motor)"));
                monCh.setTooltip (U ("Els canals (L i R). Al motor, \"en ús\": ja hi surt alguna cosa del xou, i el monitor la trepitja; "
                                     "un nom: ja hi surt el monitor d'aquell control"));
                monDev.beforePopup = [this] { fillMonitorOut (true); };
                monDev.onChange = [this]
                {
                    if (updating) return;
                    const int k = monDev.getSelectedId() - 2;
                    const auto err = ses.chooseMonitorOut (k >= 0 && k < devNames.size() ? devNames[k] : juce::String(), 0);
                    fillMonitorOut();
                    ses.changed();
                    if (err.isNotEmpty()) juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, U ("Monitor"), err);
                };
                monCh.onChange = [this]
                {
                    if (updating || monCh.getSelectedId() <= 0) return;
                    ses.chooseMonitorOut (ses.monitorOut().chosen(), (monCh.getSelectedId() - 1) * 2);
                    fillMonitorOut();
                    ses.changed();
                };
                addAndMakeVisible (monDev);
                addAndMakeVisible (monCh);
            }
            fillMonitorOut (true);
        }
        layout();
    }
    void layout()
    {
        const int wi = std::max (300, inView.getWidth() - 14);
        int y = 0;
        for (size_t k = 0; k + 2 < inRows.size(); k += 3)
        {
            inRows[k]->setBounds (0, y, wi - 240, 26);
            inRows[k + 1]->setBounds (wi - 236, y + 1, 112, 24);
            inRows[k + 2]->setBounds (wi - 118, y + 1, 112, 24);
            y += 30;
        }
        inContent.setSize (wi, y);
        const int wo = std::max (300, outView.getWidth() - 14);
        y = 0;
        for (size_t k = 0; k < outBoxes.size(); ++k)
        {
            outLabels[k]->setBounds (0, y, 70, 26);
            outBoxes[k]->setBounds (74, y + 1, std::min (360, wo - 74), 24);
            y += 30;
        }
        outContent.setSize (wo, y);
        // MONITOR: els tres desplegables a dalt; els botons i els potenciòmetres a baix
        if (monComps.size() >= 9)
        {
            auto a = boxMon.reduced (10).withTrimmedTop (22);
            auto row = a.removeFromTop (42);
            const int w = row.getWidth() / 3;
            for (int k = 0; k < 3; ++k) monComps[(size_t) k]->setBounds (row.removeFromLeft (w).reduced (4, 0));
            a.removeFromTop (6);
            auto row2 = a.removeFromTop (64);
            for (int k : { 3, 8, 4, 5 }) { monComps[(size_t) k]->setBounds (row2.removeFromLeft (92).withSizeKeepingCentre (84, 24)); row2.removeFromLeft (4); }   // EXCLUSIU, SOF › CUE, MONO, DIM
            for (int k = 6; k < 8; ++k) { monComps[(size_t) k]->setBounds (row2.removeFromLeft (80)); row2.removeFromLeft (4); }
            a.removeFromTop (8);
            monCaption = a.removeFromTop (14).withTrimmedLeft (4);
            auto row3 = a.removeFromTop (26).reduced (4, 1);
            monCh.setBounds (row3.removeFromRight (150));
            row3.removeFromRight (6);
            monDev.setBounds (row3);
            a.removeFromTop (4);
            monNote = a.removeFromTop (18).withTrimmedLeft (4);
        }
    }
    juce::Rectangle<int> boxIn, boxOut, boxMon, monNote, monCaption;
    RefreshBox monDev;
    juce::ComboBox monCh;
    juce::StringArray devNames;
    juce::String shownState;
    int ticks = 0;
    std::vector<std::unique_ptr<juce::Component>> monComps;
    juce::Viewport inView, outView;
    juce::Component inContent, outContent;
    std::vector<std::unique_ptr<juce::Component>> inRows;
    std::vector<Bound*> bound;
    std::vector<std::unique_ptr<juce::ComboBox>> outBoxes;
    std::vector<std::unique_ptr<juce::Label>> outLabels;
    juce::StringArray items;
    std::vector<Code> codes;
    std::string built;
    bool updating = false;
};

// ============================================================================================================
// Un efecte nostre (insert): la finestra és la de fxkit (compartida amb M32Emu), lligada a l'escena (ins/<k>/<clau>).
// L'insert es busca pel uid (l'ordre pot canviar mentre la finestra és oberta).
// ============================================================================================================
inline fxkit::ui::Binding fxBinding (Session& ses, int strip, const std::string& uid)
{
    auto index = [&ses, strip, uid]
    {
        for (int i = 0; i < ses.model.insertCount (strip); ++i) if (ses.model.getText (strip, "ins/" + std::to_string (i) + "/uid") == uid) return i;
        return -1;
    };
    auto base = [index] { return "ins/" + std::to_string (index()) + "/"; };
    fxkit::ui::Binding b;
    b.showModel = [] (const fxkit::Info& i) { return mixer::shown::fx (i); };
    b.state = [&ses, strip, index] () -> const wing::JValue*
    {
        const int k = index();
        const wing::JValue* s = ses.model.strip (strip);
        const wing::JValue* ins = s != nullptr ? s->child ("ins") : nullptr;
        return k >= 0 && ins != nullptr && k < (int) ins->items.size() ? &ins->items[(size_t) k] : nullptr;
    };
    b.set = [&ses, strip, index, base] (const std::string& key, const wing::JValue& v)
    {
        if (index() < 0) return;
        const std::string path = base() + key;
        if (v.type == wing::JValue::Bool) ses.model.setFlag (strip, path, v.boolean());
        else if (v.type == wing::JValue::Number) ses.model.setNum (strip, path, v.number (0.0));
        else ses.model.setText (strip, path, v.str());
        ses.changed();
    };
    b.setModel = [&ses, strip, index] (const std::string& code) { if (ses.model.setFxModel (strip, index(), code)) ses.changed(); };
    b.unit = [] () -> fxkit::Unit* { return nullptr; };             // (la unitat que sona és al motor: sense mesuradors aquí)
    b.where = [&ses, strip, index] { return "INSERT " + std::to_string (index() + 1) + "  ·  " + ses.model.name (strip); };
    b.isOn = [&ses, strip, base] { return ses.model.getFlag (strip, base() + "on"); };
    b.setOn = [&ses, strip, index, base] (bool on) { if (index() >= 0) { ses.model.setFlag (strip, base() + "on", on); ses.changed(); } };
    return b;
}

// ============================================================================================================
// MONITOR (a la barra de dalt): el d'aquest control. SOLO (s'encén si n'hi ha algun; clic: els treu), DIM, el nivell, el
// mesurador i on surt (la targeta d'aquest ordinador)
// ============================================================================================================
// LATÈNCIA (a la barra de dalt): el total de l'entrada a la sortida i, a sota, de què surt: la targeta (entrada i
// sortida, cadascuna amb el seu buffer, la latència del dispositiu i el marge de seguretat; amb dues targetes
// diferents, JUCE hi afegeix un buffer per sincronitzar-les) i el mesclador (plugins, 1176 i la compensació).
// En vermell si passa de 10 ms. (--latency-info: la de la targeta de la configuració, sense obrir el mesclador.)
class LatencyBar : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit LatencyBar (Session& s) : ses (s) {}
    void tick()
    {
        const double fs = ses.engine.sampleRate();
        const double mix = fs > 0 ? 1000.0 * ses.engine.latency() / fs : 0.0;
        // la targeta (la del motor)
        const double cardIn = ses.cardInMs, cardOut = ses.cardOutMs, buf = ses.cardBufMs;
        const juce::String dev = ses.cardName;
        // quants plugins (VST3 / AU) i efectes nostres hi ha encesos als inserts
        int plugs = 0, fx = 0;
        for (int id : ses.model.stripIds())
        {
            for (const char* sl : { "gate", "dyn" })                    // (un plugin al lloc GATE / COMP)
                if (ses.model.getText (id, std::string (sl) + "/mdl") == mixer::kPluginModel && ses.model.getFlag (id, std::string (sl) + "/on")) ++plugs;
            for (int k = 0; k < ses.model.insertCount (id); ++k)
            {
                const std::string p = "ins/" + std::to_string (k);
                if (! ses.model.getFlag (id, p + "/on")) continue;
                if (ses.model.getText (id, p + "/type") == "fx") ++fx; else ++plugs;
            }
        }
        if (mix == mixMs && cardIn == inMs && cardOut == outMs && plugs == nPlugs && fx == nFx && buf == bufMs) return;
        bufMs = buf;
        mixMs = mix; inMs = cardIn; outMs = cardOut; nPlugs = plugs; nFx = fx;
        const juce::String inserts = juce::String (plugs) + (plugs == 1 ? U (" plugin") : U (" plugins")) + U (" (VST3 / AU) i ")
                                     + juce::String (fx) + (fx == 1 ? U (" efecte nostre") : U (" efectes nostres")) + U (" encesos als inserts");
        setTooltip (cardIn < 0.0 ? U ("Sense targeta. Mesclador (plugins i compensació): ") + latui::text (mixMs) + "\n" + inserts
                                 : U ("De l'entrada a la sortida: ") + latui::text (total()) + U ("\nTargeta (") + dev + U ("): entrada ") + latui::text (inMs)
                                       + U (" + sortida ") + latui::text (outMs) + U (" (cadascuna: el buffer, ") + latui::text (bufMs)
                                       + U (", i la del dispositiu, tal com la diu el driver: entrada ") + latui::text (std::max (0.0, inMs - bufMs))
                                       + U (", sortida ") + latui::text (std::max (0.0, outMs - bufMs))
                                       + U (")\nMesclador (plugins, efectes amb latència i compensació, fins a les sortides i el monitor): ")
                                       + latui::text (mixMs) + "\n" + inserts);
        repaint();
    }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (panel);
        g.fillRoundedRectangle (r, 4.0f);
        auto a = getLocalBounds().reduced (8, 2);
        auto top = a.removeFromTop (a.getHeight() / 2 + 1);
        const double main = inMs < 0.0 ? mixMs : total();
        g.setColour (dimText);
        g.setFont (font (10.0f, true));
        g.drawText (U ("LATÈNCIA"), top, juce::Justification::centredLeft);
        g.setColour (main > latui::kRedMs ? meterClip : text);
        g.setFont (font (13.0f, true));
        g.drawText (latui::text (main), top, juce::Justification::centredRight);
        // a sota, de què surt: la targeta (entrada + sortida, amb el buffer) i el mesclador
        // (els plugins i efectes encesos i la latència que hi afegeixen; "sense plugins" si no n'hi ha cap)
        const int n = nPlugs + nFx;
        g.setColour (latui::colour (n == 0 ? -1.0 : mixMs));
        g.setFont (font (10.0f, mixMs > latui::kRedMs));
        const juce::String what = n > 0 ? juce::String (n) + (n == 1 ? U (" plugin · ") : U (" plugins · ")) + latui::text (mixMs)
                                : mixMs >= 0.05 ? U ("mesclador ") + latui::text (mixMs)          // (el 1176 (circuit) d'un lloc de dinàmica)
                                : U ("sense plugins");
        g.drawText (what, a, juce::Justification::centredRight);
        const double card = inMs < 0.0 ? -1.0 : inMs + outMs;
        g.setColour (latui::colour (card));
        g.setFont (font (10.0f, card > latui::kRedMs));
        g.drawText (U ("targeta ") + latui::text (card), a, juce::Justification::centredLeft);
    }

private:
    double total() const { return inMs + outMs + mixMs; }
    Session& ses;
    double mixMs = -1.0, inMs = -2.0, outMs = -2.0, bufMs = -1.0;
    int nPlugs = -1, nFx = -1;
};

class MonitorBar : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit MonitorBar (Session& s) : ses (s)
    {
        styleToggle (soloBtn, soloCol);
        soloBtn.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        soloBtn.setClickingTogglesState (false);
        soloBtn.onClick = [this] { ses.model.clearSolo(); ses.changed(); };
        addAndMakeVisible (soloBtn);
        addAndMakeVisible (dim);
        addAndMakeVisible (lvl);
        refresh();
    }
    void refresh()
    {
        const bool any = ses.model.anySolo();
        soloBtn.setToggleState (any, juce::dontSendNotification);
        soloBtn.setButtonText (any ? "SOLO " + juce::String ((int) ses.model.soloed().size()) : juce::String ("SOLO"));
        soloBtn.setTooltip (any ? U ("Hi ha solos al monitor: clic per treure'ls tots") : U ("Cap solo: el monitor escolta la seva font (E/S → MONITOR)"));
        dim.refresh(); lvl.refresh();
        dest = monitorOuts (ses);
        bool bad = false;
        setTooltip (monitorState (ses, bad));
        repaint();
    }
    void tick()
    {
        auto& m = ses.engine.monitorMeters();
        holdL = std::max (takePeak (m.postL), holdL * 0.85f);
        holdR = std::max (takePeak (m.postR), holdR * 0.85f);
        repaint (meterArea);
        if (++ticks % 15 == 0)                                 // (dos cops per segon: on surt i com va)
        {
            bool bad = false;
            const auto st = monitorState (ses, bad);
            if (const auto d = monitorOuts (ses); d != dest || st != getTooltip()) { dest = d; setTooltip (st); repaint (destArea); }
        }
    }
    void paint (juce::Graphics& g) override
    {
        g.setColour (dimText); g.setFont (font (10.0f, true));
        g.drawText ("MON", labelArea, juce::Justification::centredRight);
        drawMeterPair (g, meterArea.toFloat(), holdL, holdR, true, false);
        g.setColour (dest.isEmpty() ? m32ui::mute : dimText); g.setFont (font (10.0f));
        g.drawFittedText (dest.isEmpty() ? U ("sense sortida") : U ("→ ") + dest, destArea, juce::Justification::centredLeft, 1);
    }
    void resized() override
    {
        auto r = getLocalBounds();
        soloBtn.setBounds (r.removeFromLeft (70).reduced (0, 2));
        r.removeFromLeft (4);
        dim.setBounds (r.removeFromLeft (46).reduced (0, 2));
        r.removeFromLeft (4);
        labelArea = r.removeFromLeft (30);
        r.removeFromLeft (4);
        lvl.setBounds (r.removeFromLeft (120).reduced (0, 2));
        r.removeFromLeft (3);
        meterArea = r.removeFromLeft (12).reduced (0, 1);
        r.removeFromLeft (6);
        destArea = r;
    }

private:
    Session& ses;
    juce::TextButton soloBtn { "SOLO" };
    MToggle dim { ses, [] { return mixer::kMonitorId; }, "dim", "DIM", wingAccent };
    MLevel lvl { ses, [] { return mixer::kMonitorId; }, "lvl", soloCol };
    juce::Rectangle<int> labelArea, meterArea, destArea;
    juce::String dest;
    float holdL = 0, holdR = 0;
    int ticks = 0;
};

// ============================================================================================================
// Gravar: el diàleg (Arxiu -> Gravació...: les fonts, la carpeta, el format) i el botó de la barra de dalt
// ============================================================================================================
class RecordPanel : public juce::Component, private juce::Timer
{
public:
    explicit RecordPanel (Session& s) : ses (s)
    {
        for (auto* l : { &srcTitle, &folderTitle, &fmtTitle })
        {
            l->setFont (font (12.0f, true));
            l->setColour (juce::Label::textColourId, text);
            addAndMakeVisible (*l);
        }
        srcTitle.setText (U ("Fonts (cada una, un fitxer WAV; totes alineades entre elles)"), juce::dontSendNotification);
        folderTitle.setText (U ("Carpeta"), juce::dontSendNotification);
        fmtTitle.setText (U ("Format"), juce::dontSendNotification);
        view.setViewedComponent (&list, false);
        view.setScrollBarsShown (true, false);
        addAndMakeVisible (view);
        folder.setFont (font (11.0f));
        folder.setColour (juce::Label::textColourId, dimText);
        addAndMakeVisible (folder);
        pick.setButtonText (U ("TRIA..."));
        pick.onClick = [this]
        {
            chooser = std::make_unique<juce::FileChooser> (U ("La carpeta on es grava"), ses.recFolder());
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                                  [this] (const juce::FileChooser& fc)
                                  {
                                      if (fc.getResult().isDirectory()) { ses.setRecFolder (fc.getResult()); refresh(); }
                                  });
        };
        addAndMakeVisible (pick);
        open.setButtonText (U ("OBRE-LA"));
        open.setTooltip (U ("Mostra la carpeta de l'última presa (o la de gravar) al Finder"));
        open.onClick = [this] { (ses.recTake.isDirectory() ? ses.recTake : ses.recFolder()).revealToUser(); };
        addAndMakeVisible (open);
        fmt.addItem (U ("WAV 24 bits"), 24);
        fmt.addItem (U ("WAV 32 bits (coma flotant)"), 32);
        fmt.onChange = [this] { ses.setRecBits (fmt.getSelectedId()); };
        addAndMakeVisible (fmt);
        go.onClick = [this]
        {
            if (ses.recording) ses.stopRecording();
            else if (const auto e = ses.startRecording(); e.isNotEmpty()) juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, U ("Gravar"), e);
            refresh();
        };
        addAndMakeVisible (go);
        status.setFont (font (11.0f));
        status.setColour (juce::Label::textColourId, text);
        addAndMakeVisible (status);
        build();
        refresh();
        startTimerHz (4);
    }
    void paint (juce::Graphics& g) override { g.fillAll (m32ui::panel); }
    void resized() override
    {
        auto a = getLocalBounds().reduced (12, 10);
        auto bottom = a.removeFromBottom (36);
        go.setBounds (bottom.removeFromLeft (150).reduced (0, 2));
        bottom.removeFromLeft (10);
        status.setBounds (bottom);
        a.removeFromBottom (8);
        auto f = a.removeFromBottom (26);
        fmtTitle.setBounds (f.removeFromLeft (70));
        fmt.setBounds (f.removeFromLeft (240).reduced (0, 1));
        a.removeFromBottom (6);
        auto d = a.removeFromBottom (26);
        folderTitle.setBounds (d.removeFromLeft (70));
        open.setBounds (d.removeFromRight (80).reduced (0, 1));
        d.removeFromRight (4);
        pick.setBounds (d.removeFromRight (70).reduced (0, 1));
        d.removeFromRight (6);
        folder.setBounds (d);
        a.removeFromBottom (8);
        srcTitle.setBounds (a.removeFromTop (20));
        a.removeFromTop (4);
        view.setBounds (a);
        list.setSize (a.getWidth() - 10, (int) rows.size() * 26);
        for (size_t k = 0; k < rows.size(); ++k)
        {
            auto r = juce::Rectangle<int> (0, (int) k * 26, list.getWidth(), 24);
            rows[k].on->setBounds (r.removeFromLeft (r.getWidth() - 130));
            rows[k].tap->setBounds (r.reduced (0, 1));
        }
    }

private:
    struct Row { int id = 0; std::unique_ptr<juce::ToggleButton> on; std::unique_ptr<juce::ComboBox> tap; };
    void build()
    {
        rows.clear();
        const auto src = ses.model.recSources();
        for (int id : ses.model.allOrder())
        {
            Row r;
            r.id = id;
            r.on = std::make_unique<juce::ToggleButton> (S (ses.model.name (id)) + "   " + kindName (ses.model.kind (id)) + (ses.model.stereo (id) ? " ST" : ""));
            r.tap = std::make_unique<juce::ComboBox>();
            r.tap->addItem (U ("POST (fader)"), mixer::TapPost + 1);
            r.tap->addItem (U ("PRE (fader)"), mixer::TapPre + 1);
            r.tap->addItem (U ("ENTRADA"), mixer::TapInput + 1);
            int tap = ses.model.kind (id) == Kind::Channel ? mixer::TapInput : mixer::TapPost;
            bool on = false;
            for (const auto& x : src) if (x.strip == id) { on = true; tap = x.tap; }
            r.on->setToggleState (on, juce::dontSendNotification);
            r.tap->setSelectedId (tap + 1, juce::dontSendNotification);
            r.on->onClick = [this] { save(); };
            r.tap->onChange = [this] { save(); };
            list.addAndMakeVisible (*r.on);
            list.addAndMakeVisible (*r.tap);
            rows.push_back (std::move (r));
        }
        fmt.setSelectedId (ses.recBits(), juce::dontSendNotification);
    }
    void save()
    {
        std::vector<mixer::Model::RecSource> v;
        for (const auto& r : rows) if (r.on->getToggleState()) v.push_back ({ r.id, r.tap->getSelectedId() - 1 });
        ses.model.setRecSources (v);
        ses.changed();
        refresh();
    }
    void timerCallback() override { refresh(); }
    void refresh()
    {
        const bool rec = ses.recording;
        folder.setText (ses.recFolder().getFullPathName(), juce::dontSendNotification);
        go.setButtonText (rec ? U ("■ PARA") : U ("● GRAVA"));
        go.setColour (juce::TextButton::buttonColourId, rec ? juce::Colour (0xffd23a32) : m32ui::panel.brighter (0.15f));
        for (auto& r : rows) { r.on->setEnabled (! rec); r.tap->setEnabled (! rec && r.on->getToggleState()); }
        fmt.setEnabled (! rec); pick.setEnabled (! rec);
        int n = 0;
        for (const auto& r : rows) n += r.on->getToggleState() ? 1 : 0;
        juce::String t;
        if (rec)
        {
            const int sec = (int) (juce::Time::getCurrentTime() - ses.recStarted).inSeconds();
            t << U ("Gravant ") << juce::String (sec / 3600) << ":" << juce::String ((sec / 60) % 60).paddedLeft ('0', 2) << ":" << juce::String (sec % 60).paddedLeft ('0', 2)
              << U ("  ·  ") << ses.recTake.getFileName();
            if (ses.recorder.drops.load() > 0) t << U ("  ·  COMPTE: el disc no arriba (") << ses.recorder.drops.load() << U (" blocs perduts)");
        }
        else t << n << (n == 1 ? U (" font") : U (" fonts")) << U (". Cada presa va a una carpeta nova (el xou i l'hora).");
        status.setText (t, juce::dontSendNotification);
    }

    Session& ses;
    juce::Label srcTitle, folderTitle, fmtTitle, folder, status;
    juce::Viewport view;
    juce::Component list;
    std::vector<Row> rows;
    juce::TextButton pick, open, go;
    juce::ComboBox fmt;
    std::unique_ptr<juce::FileChooser> chooser;
};
void openRecordDialog (Session& s)
{
    auto* p = new RecordPanel (s);
    p->setSize (560, 520);
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (p);
    o.dialogTitle = U ("Gravació");
    o.dialogBackgroundColour = m32ui::panel;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = true;
    o.launchAsync();
}

// ---- Reconeix les entrades i Processa els canals (menú Canal) -------------------------------------------------------
// El motor escolta l'entrada de tots els canals i un classificador de sons diu què hi entra (MotorSession.h, Escolta.h,
// mixer/Recon.h). Dues finestres, amb el mateix que s'ha sentit:
//   Reconeix les entrades: el nom (es pot editar) i el color de la família.
//   Processa els canals: el LO CUT, el GATE, l'EQ de partida (talls on sobra, realços suaus; substitueix la que hi ha), el
//   TRIM que porta els pics dels moments forts al NIVELL i el COMP amb el GAIN que en deixa sortir els pics com hi
//   entren. Els faders, no: els porta la MESCLA AUTO. PROCESSA-HO TOT: tot, a tots els canals que sonen (si no se sap
//   què és, les receptes genèriques).
// El que es marca s'aplica al xou (es pot desfer). Escolten mentre n'hi ha alguna d'oberta.
juce::String eqText (const std::vector<mixer::pq::Band>& eq)
{
    auto hz = [] (double f) { return f >= 1000.0 ? juce::String (f / 1000.0, f >= 10000.0 || std::abs (std::fmod (f, 1000.0)) < 1e-6 ? 0 : 1) + " kHz" : juce::String (juce::roundToInt (f)) + " Hz"; };
    auto db = [] (double g) { return (g > 0 ? "+" : "") + juce::String (g, std::fmod (std::abs (g), 1.0) < 1e-6 ? 0 : 1) + " dB"; };
    juce::StringArray v;
    for (const auto& b : eq)
        if (b.shape == mixer::pq::HighShelf) v.add (U ("prestatgeria ") + db (b.g) + U (" a ") + hz (b.f));
        else if (b.shape == mixer::pq::LowShelf) v.add (U ("prestatgeria de greus ") + db (b.g) + U (" a ") + hz (b.f));
        else if (b.shape == mixer::pq::HighCut) v.add (U ("tall d'aguts a ") + hz (b.f));
        else v.add (db (b.g) + U (" a ") + hz (b.f) + " (Q " + juce::String (b.q, 1) + ")");
    return v.joinIntoString (U ("  ·  "));
}
// ---- Prioritats de la mescla (Canal → Prioritats de la mescla..., i el botó de Processa els canals) --------------------
// La taula de la mescla de partida (Recon.h, mixTarget): on va cada instrument respecte de la veu principal, en dB (el
// volum que se sent, ponderat K; més amunt, més prioritat a la mescla). Surt d'un perfil (els de fàbrica: Rock, Jazz,
// Xerrada...; o un de desat amb DESA COM A...) i s'hi pot tocar. Tot es desa al control (val per a tots els xous;
// Session::mixTargets, useMixProfile) i la MESCLA AUTO ho fa servir de seguida. Doble clic a una barra: la del perfil;
// TORNA AL PERFIL: totes. Les files, de més prioritat a menys (en obrir-lo i en canviar de perfil; movent-les, no).
class MixPrioPanel : public juce::Component
{
public:
    explicit MixPrioPanel (Session& s) : ses (s)
    {
        help.setText (U ("On va cada instrument a la mescla respecte de la veu principal (dB del volum que se sent, "
                         "ponderat K): més amunt, més prioritat. La MESCLA AUTO hi porta els faders, a poc a poc. El perfil també "
                         "tria l'estil de l'EQ i del LO CUT de partida (Processa els canals, els AUTOAJUST). Tria un perfil i "
                         "retoca'l; DESA COM A... en fa un de teu (amb l'EQ del perfil d'on surt). Valen per a tots els xous."),
                      juce::dontSendNotification);
        help.setFont (font (11.0f));
        help.setColour (juce::Label::textColourId, dimText);
        help.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (help);
        profTitle.setText (U ("PERFIL:"), juce::dontSendNotification);
        profTitle.setFont (font (11.0f, true));
        profTitle.setColour (juce::Label::textColourId, text);
        addAndMakeVisible (profTitle);
        profile.onChange = [this] { pick(); };
        addAndMakeVisible (profile);
        saveAs.setButtonText (U ("DESA COM A..."));
        saveAs.setTooltip (U ("Desa la taula d'ara com un perfil teu, amb un nom"));
        saveAs.onClick = [this] { askName(); };
        addAndMakeVisible (saveAs);
        del.setButtonText (U ("ESBORRA"));
        del.setTooltip (U ("Esborra aquest perfil (només els teus; la taula d'ara no canvia)"));
        del.onClick = [this] { askDelete(); };
        addAndMakeVisible (del);
        desc.setFont (font (11.0f));
        desc.setColour (juce::Label::textColourId, text);
        desc.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (desc);
        add ("*", U ("No se sap què és"), m32ui::dimText);
        for (const auto& src : mixer::recon::sources())
            add (src.key, U (src.label), juce::Colour::fromString (juce::String ("ff") + mixer::recon::familyColour (src.fam)));
        view.setViewedComponent (&list, false);
        view.setScrollBarsShown (true, false);
        addAndMakeVisible (view);
        reset.setButtonText (U ("TORNA AL PERFIL"));
        reset.setTooltip (U ("Totes les barres, com són al perfil (es perden els retocs)"));
        reset.onClick = [this] { ses.useMixProfile (ses.mixProfileName()); load (true); };
        addAndMakeVisible (reset);
        close.setButtonText (U ("TANCA"));
        close.onClick = [this] { if (auto* dw = findParentComponentOfClass<juce::DialogWindow>()) dw->exitModalState (0); };
        addAndMakeVisible (close);
        count.setFont (font (11.0f));
        count.setColour (juce::Label::textColourId, dimText);
        addAndMakeVisible (count);
        load (true);
    }
    void paint (juce::Graphics& g) override { g.fillAll (m32ui::panel); }
    void resized() override
    {
        auto a = getLocalBounds().reduced (12, 10);
        help.setBounds (a.removeFromTop (46));
        a.removeFromTop (6);
        auto top = a.removeFromTop (30);
        profTitle.setBounds (top.removeFromLeft (56));
        del.setBounds (top.removeFromRight (90).reduced (0, 2));
        top.removeFromRight (6);
        saveAs.setBounds (top.removeFromRight (120).reduced (0, 2));
        top.removeFromRight (8);
        profile.setBounds (top.reduced (0, 2));
        a.removeFromTop (4);
        desc.setBounds (a.removeFromTop (60));
        a.removeFromTop (4);
        auto bottom = a.removeFromBottom (30);
        close.setBounds (bottom.removeFromRight (100).reduced (0, 2));
        bottom.removeFromRight (8);
        reset.setBounds (bottom.removeFromRight (150).reduced (0, 2));
        count.setBounds (bottom);
        a.removeFromBottom (8);
        view.setBounds (a);
        layoutRows();
    }

private:
    void layoutRows()
    {
        list.setSize (view.getWidth() - view.getScrollBarThickness(), (int) rows.size() * Row::kH);
        for (size_t k = 0; k < rows.size(); ++k) rows[k]->setBounds (0, (int) k * Row::kH, list.getWidth(), Row::kH);
    }
    // Una fila: un instrument (el color de la família, el nom i la barra)
    struct Row : public juce::Component
    {
        static constexpr int kH = 28;
        std::string key;
        juce::String label;
        juce::Colour col;
        float def = 0.0f;                              // el del perfil
        bool custom = false;                           // retocat (no és el del perfil)
        juce::Slider slider { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
        Row()
        {
            slider.setRange (-30.0, 10.0, 0.5);
            slider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 70, 20);
            slider.textFromValueFunction = [] (double v) { return (v > 0 ? "+" : "") + juce::String (v, 1) + " dB"; };
            slider.valueFromTextFunction = [] (const juce::String& t) { return t.retainCharacters ("+-.,0123456789").replaceCharacter (',', '.').getDoubleValue(); };
            addAndMakeVisible (slider);
        }
        void resized() override { slider.setBounds (getLocalBounds().withTrimmedLeft (220).reduced (0, 3)); }
        void paint (juce::Graphics& g) override
        {
            auto r = getLocalBounds();
            g.setColour (m32ui::panelEdge.withAlpha (0.4f));
            g.drawHorizontalLine (getHeight() - 1, 0.0f, (float) getWidth());
            g.setColour (col); g.fillRoundedRectangle (r.removeFromLeft (8).reduced (0, 7).toFloat(), 2.0f);
            r.removeFromLeft (8);
            g.setColour (custom ? wingAccent : text);
            g.setFont (font (12.0f, custom));
            g.drawText (label, r.removeFromLeft (170), juce::Justification::centredLeft, true);
            g.setColour (dimText); g.setFont (font (10.0f));
            if (custom) g.drawText (U ("(") + juce::String (def, std::fmod (std::abs (def), 1.0f) < 0.01f ? 0 : 1) + ")", r.removeFromLeft (38), juce::Justification::centredLeft);
        }
    };
    void add (const std::string& key, const juce::String& label, juce::Colour col)
    {
        auto r = std::make_unique<Row>();
        r->key = key; r->label = label; r->col = col;
        auto* raw = r.get();
        r->slider.onValueChange = [this, raw] { store (*raw); };
        list.addAndMakeVisible (*r);
        rows.push_back (std::move (r));
    }
    static std::string tableKey (const std::string& key) { return key == "*" ? std::string() : key; }
    // (la barra d'una fila s'ha mogut) es desa la taula d'ara
    void store (Row& r)
    {
        if (loading) return;
        auto m = ses.mixTargets();
        m[r.key] = (float) r.slider.getValue();
        ses.setMixTargets (m);
        r.custom = std::abs ((float) r.slider.getValue() - r.def) >= 0.01f;
        r.repaint();
        showState();
    }
    // La taula d'ara i el perfil: les barres, el que és del perfil i el que s'hi ha retocat; sort: ordenades de més
    // prioritat a menys (en obrir i en canviar de perfil)
    void load (bool sort)
    {
        fillProfiles();
        const auto now = ses.mixTargets(), base = ses.profileTargets (ses.mixProfileName());
        loading = true;
        for (auto& r : rows)
        {
            const std::string k = tableKey (r->key);
            r->def = mixer::recon::mixTarget (k, base);
            const float v = mixer::recon::mixTarget (k, now);
            r->custom = std::abs (v - r->def) >= 0.01f;
            r->slider.setDoubleClickReturnValue (true, r->def);
            r->slider.setTooltip (U ("Al perfil: ") + juce::String (r->def, 1) + U (" dB respecte de la veu. Doble clic: el del perfil."));
            r->slider.setValue (v, juce::dontSendNotification);
            r->slider.updateText();                                         // (el 0: el valor no canvia, però el text sí)
            r->repaint();
        }
        loading = false;
        if (sort)
        {
            // de més prioritat a menys (els iguals, en l'ordre de la taula: per famílies)
            std::stable_sort (rows.begin(), rows.end(), [] (const auto& a, const auto& b) { return a->slider.getValue() > b->slider.getValue(); });
            layoutRows();
        }
        showState();
    }
    // El desplegable: els de fàbrica i, a part, els desats
    void fillProfiles()
    {
        names.clear();
        profile.clear (juce::dontSendNotification);
        const std::string now = ses.mixProfileName();
        for (const auto& p : mixer::recon::mixProfiles()) { names.push_back (p.name); profile.addItem (U (p.name), (int) names.size()); }
        const auto mine = ses.userProfiles();
        if (! mine.empty())
        {
            profile.addSectionHeading (U ("Els meus"));
            for (const auto& [n, m] : mine) { names.push_back (n); profile.addItem (S (n), (int) names.size()); }
        }
        for (size_t k = 0; k < names.size(); ++k) if (names[k] == now) profile.setSelectedId ((int) k + 1, juce::dontSendNotification);
        const auto* p = mixer::recon::mixProfile (now);
        juce::String d = p != nullptr ? U (p->desc) : U ("Un perfil teu (desat en aquest control); l'EQ, la de ") + S (ses.profileBase (now)) + ".";
        if (const auto* st = mixer::recon::eqStyle (ses.profileBase (now))) d << "\n" << U ("L'EQ i el LO CUT de partida: ") << U (st->desc);
        desc.setText (d, juce::dontSendNotification);
        del.setEnabled (ses.isUserProfile (now));
    }
    void showState()
    {
        int n = 0;
        for (auto& r : rows) n += r->custom ? 1 : 0;
        const juce::String name = S (ses.mixProfileName());
        count.setText (n == 0 ? name + U (": tal com és.")
                              : name + U (", amb ") + juce::String (n) + (n == 1 ? U (" retoc") : U (" retocs")) + U (" (en color; entre parèntesis, el del perfil)."),
                       juce::dontSendNotification);
        reset.setEnabled (n > 0);
    }
    // S'ha triat un perfil al desplegable: si la taula d'ara té retocs, primer ho pregunta (es perdrien)
    void pick()
    {
        const int id = profile.getSelectedId();
        if (id < 1 || id > (int) names.size()) return;
        const std::string name = names[(size_t) id - 1];
        if (name == ses.mixProfileName() && ! ses.mixProfileTouched()) return;
        auto go = [this, name] { ses.useMixProfile (name); load (true); };
        if (! ses.mixProfileTouched()) { go(); return; }
        juce::Component::SafePointer<MixPrioPanel> safe (this);
        juce::AlertWindow::showAsync (juce::MessageBoxOptions::makeOptionsOkCancel (juce::MessageBoxIconType::QuestionIcon, U ("Canviar de perfil"),
                                          U ("La taula d'ara té retocs que no són a cap perfil: es perdran. (Per guardar-los, cancel·la i fes DESA COM A...)"),
                                          U ("Canvia"), U ("Cancel·la")),
                                      [safe, go] (int k) { if (safe == nullptr) return; if (k == 1) go(); else safe->fillProfiles(); });
    }
    // DESA COM A...: el nom (un de fàbrica, no; un dels teus, el substitueix si ho confirmes)
    void askName()
    {
        const std::string now = ses.mixProfileName();
        auto* aw = new juce::AlertWindow (U ("Desa el perfil"), U ("La taula d'ara, com un perfil teu (en aquest control). El nom:"), juce::MessageBoxIconType::NoIcon);
        aw->addTextEditor ("nom", ses.isUserProfile (now) ? S (now) : juce::String(), U ("Nom:"));
        aw->addButton (U ("Desa"), 1, juce::KeyPress (juce::KeyPress::returnKey));
        aw->addButton (U ("Cancel·la"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
        juce::Component::SafePointer<MixPrioPanel> safe (this);
        aw->enterModalState (true, juce::ModalCallbackFunction::create ([safe, aw] (int r)
        {
            // (sense tabuladors ni salts de línia: és com es desen)
            const juce::String name = aw->getTextEditorContents ("nom").removeCharacters ("\t\r\n").trim();
            if (r != 1 || name.isEmpty() || safe == nullptr) return;
            const std::string n = name.toStdString();
            if (mixer::recon::mixProfile (n) != nullptr)
            {
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, U ("Desa el perfil"),
                                                        U ("\"") + name + U ("\" és un perfil de fàbrica: posa-li un altre nom."));
                return;
            }
            auto save = [safe, n]
            {
                if (safe == nullptr) return;
                auto& ses = safe->ses;
                auto v = ses.userProfiles();
                const auto table = mixer::recon::withoutDefaults (ses.mixTargets());
                bool found = false;
                for (auto& [pn, m] : v) if (pn == n) { m = table; found = true; }
                if (! found) v.push_back ({ n, table });
                ses.setProfileBase (n, ses.eqStyle());               // (l'EQ, la del perfil d'on surt)
                ses.setUserProfiles (v);
                ses.useMixProfile (n);
                safe->load (false);
            };
            if (! safe->ses.isUserProfile (n)) { save(); return; }
            juce::AlertWindow::showAsync (juce::MessageBoxOptions::makeOptionsOkCancel (juce::MessageBoxIconType::QuestionIcon, U ("Desa el perfil"),
                                              U ("Ja tens un perfil \"") + name + U ("\". El vols substituir?"), U ("Substitueix"), U ("Cancel·la")),
                                          [save] (int k) { if (k == 1) save(); });
        }), true);
    }
    // ESBORRA (un perfil teu): la taula d'ara no canvia; queda com a retocs del perfil per defecte
    void askDelete()
    {
        const std::string n = ses.mixProfileName();
        if (! ses.isUserProfile (n)) return;
        juce::Component::SafePointer<MixPrioPanel> safe (this);
        juce::AlertWindow::showAsync (juce::MessageBoxOptions::makeOptionsOkCancel (juce::MessageBoxIconType::QuestionIcon, U ("Esborra el perfil"),
                                          U ("Esborrar el perfil \"") + S (n) + U ("\"? La taula d'ara no canvia."), U ("Esborra"), U ("Cancel·la")),
                                      [safe, n] (int k)
                                      {
                                          if (k != 1 || safe == nullptr) return;
                                          auto& ses = safe->ses;
                                          auto v = ses.userProfiles();
                                          v.erase (std::remove_if (v.begin(), v.end(), [&n] (const auto& p) { return p.first == n; }), v.end());
                                          const auto table = ses.mixTargets();
                                          ses.setUserProfiles (v);
                                          ses.setProfileBase (n, {});
                                          ses.settings->setValue ("mixProfile", juce::String());
                                          ses.setMixTargets (table);
                                          safe->load (false);
                                      });
    }

    Session& ses;
    bool loading = false;
    std::vector<std::string> names;                  // (els del desplegable: l'id és la posició + 1)
    juce::Label help, profTitle, desc, count;
    juce::ComboBox profile;
    juce::TextButton saveAs, del, reset, close;
    juce::Viewport view;
    juce::Component list;
    std::vector<std::unique_ptr<Row>> rows;
};
void openMixPrioDialog (Session& s)
{
    auto* p = new MixPrioPanel (s);
    p->setSize (600, 700);
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (p);
    o.dialogTitle = U ("Prioritats de la mescla");
    o.dialogBackgroundColour = m32ui::panel;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = true;
    o.launchAsync();
}

// El desplegable de l'instrument (Reconeix les entrades: el NOM; Processa els canals: l'INSTRUMENT): per famílies
// (Bateria > Caixa...), amb l'instrument d'ara marcat. El text és el que s'hi ha de veure (el nom de la tira o
// l'instrument). onPick: la clau triada ("": com ho sent, el classificador). canType: hi ha "Escriu el nom..." (s'hi
// escriu al mateix lloc; onText, el nom escrit)
class InstrumentBox : public juce::ComboBox
{
public:
    std::string current;                               // l'instrument d'ara (surt marcat)
    bool fixed = false;                                // triat a mà (si no, surt marcat "Com ho sent")
    bool byName = false;                               // el que diu el nom del canal (també surt marcat)
    bool canType = false;
    std::function<void (const std::string&)> onPick;
    std::function<void (const juce::String&)> onText;
    InstrumentBox()
    {
        setTextWhenNothingSelected (U ("tria..."));
        onChange = [this] { if (onText) onText (getText().trim()); };     // (només l'escrit: els ítems no passen pel ComboBox)
    }
    void showPopup() override
    {
        juce::PopupMenu m;
        m.addItem (1, byName ? U ("Com ho sent (el classificador, no pel nom)") : U ("Com ho sent (el classificador)"), true, ! fixed && ! byName);
        m.addSeparator();
        const auto& all = mixer::recon::sources();
        for (auto f : mixer::recon::kFamilies)
        {
            juce::PopupMenu sub;
            bool here = false;
            for (size_t k = 0; k < all.size(); ++k)
                if (all[k].fam == f)
                {
                    const bool on = (fixed || byName) && current == all[k].key;
                    sub.addItem (100 + (int) k, U (all[k].label), true, on);
                    here |= on;
                }
            m.addSubMenu (U (mixer::recon::familyLabel (f)), sub, true, juce::Image(), here);
        }
        if (canType) { m.addSeparator(); m.addItem (2, U ("Escriu el nom...")); }
        m.setLookAndFeel (&getLookAndFeel());
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMinimumWidth (getWidth()),
                         [sp = juce::Component::SafePointer<InstrumentBox> (this)] (int r)
                         {
                             if (sp == nullptr) return;
                             sp->hidePopup();
                             if (r == 1) { if (sp->onPick) sp->onPick ({}); }
                             else if (r == 2) { sp->setEditableText (true); sp->showEditor(); }
                             else if (r >= 100 && sp->onPick) sp->onPick (mixer::recon::sources()[(size_t) (r - 100)].key);
                         });
    }
    // (la finestra, de tant en tant) Acabat d'escriure: torna a ser un desplegable
    void settle() { if (isTextEditable() && ! hasKeyboardFocus (true)) setEditableText (false); }
    bool typing() const { return isTextEditable(); }
};

class ReconPanel : public juce::Component, private juce::Timer
{
public:
    enum Mode { Names, Process };
    // les opcions de cada finestra (Names: NOM, COLOR; Process: LO CUT, GATE, EQ, TRIM, COMP)
    enum { OptName = 0, OptColour };
    enum { OptLc = 0, OptGate, OptEq, OptTrim, OptComp };

    ReconPanel (Session& s, Mode m) : ses (s), mode (m)
    {
        ++openPanels;
        help.setText (mode == Names
                        ? U ("El motor escolta l'entrada de tots els canals. Feu sonar cada instrument (un per un o tota la banda) i "
                             "marqueu a quins canals voleu posar el nom i el color de la família. Amb la banda sencera, cada micro "
                             "sent també els altres: compten els moments en què el canal sona més fort. Si no l'encerta (o encara no "
                             "sona), trieu l'instrument al desplegable del NOM (Bateria > Caixa...): val també per a Processa els "
                             "canals i els AUTO. Si canten diversos micros, la veu principal és la que canta més i les altres, veus "
                             "de cor (si no l'encerta, trieu-la). Escriu el nom..., un nom vostre.")
                        : U ("El motor escolta l'entrada de tots els canals (feu sonar la banda com sonarà). Per a cada canal: el "
                             "LO CUT, el GATE (entre la sang i els cops), l'EQ de partida (talls on sobra i realços suaus), el TRIM "
                             "(els pics al NIVELL) i el COMP (el GAIN en deixa sortir els pics com hi entren). Si no se sap què és, "
                             "receptes genèriques. Els faders els porta la MESCLA AUTO (a dalt de la finestra principal). "
                             "PROCESSA-HO TOT: tot, a tots els canals que sonen."),
                      juce::dontSendNotification);
        help.setFont (font (11.0f));
        help.setColour (juce::Label::textColourId, dimText);
        help.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (help);
        if (mode == Process)
        {
            targetTitle.setText (U ("NIVELL (pics quan sona fort):"), juce::dontSendNotification);
            targetTitle.setFont (font (11.0f, true));
            targetTitle.setColour (juce::Label::textColourId, text);
            targetTitle.setJustificationType (juce::Justification::centredRight);
            addAndMakeVisible (targetTitle);
            for (int db = -24; db <= -6; db += 2) target.addItem (juce::String (db) + U (" dBFS de pic"), 100 + db);
            target.setSelectedId (100 + juce::jlimit (-24, -6, ses.settings->getIntValue ("reconPeak", -12)), juce::dontSendNotification);
            target.setTooltip (U ("On han d'arribar els pics de cada canal als moments forts: el TRIM els hi porta, i el GAIN del compressor els en deixa sortir igual"));
            target.onChange = [this] { ses.settings->setValue ("reconPeak", target.getSelectedId() - 100); refresh(); };
            addAndMakeVisible (target);
            prio.setButtonText (U ("PRIORITATS..."));                       // (refresh hi posa el perfil)
            prio.setTooltip (U ("El perfil: l'estil de l'EQ i del LO CUT de partida, i on va cada instrument respecte de la veu a la MESCLA AUTO"));
            prio.onClick = [this] { openMixPrioDialog (ses); };
            addAndMakeVisible (prio);
        }
        go.onClick = [this]
        {
            ses.setListening (! ses.listening());
            refresh();
        };
        addAndMakeVisible (go);
        status.setFont (font (11.0f));
        status.setColour (juce::Label::textColourId, text);
        addAndMakeVisible (status);
        view.setViewedComponent (&list, false);
        view.setScrollBarsShown (true, false);
        addAndMakeVisible (view);
        applyTitle.setText (U ("Aplica:"), juce::dontSendNotification);
        applyTitle.setFont (font (11.0f, true));
        applyTitle.setColour (juce::Label::textColourId, text);
        addAndMakeVisible (applyTitle);
        static const char* nameKeys[] = { "reconName", "reconColour" };
        static const char* nameLabels[] = { "NOM", "COLOR" };
        static const char* procKeys[] = { "reconLc", "reconGate", "reconEq", "reconTrim", "reconComp" };
        static const char* procLabels[] = { "LO CUT", "GATE", "EQ", "TRIM", "COMP" };
        nOpts = mode == Names ? 2 : 5;
        keys = mode == Names ? nameKeys : procKeys;
        for (int k = 0; k < nOpts; ++k)
        {
            opt[k].setButtonText (U ((mode == Names ? nameLabels : procLabels)[k]));
            opt[k].setToggleState (ses.settings->getBoolValue (keys[k], true), juce::dontSendNotification);
            opt[k].onClick = [this, k] { ses.settings->setValue (keys[k], opt[k].getToggleState()); refresh(); };
            addAndMakeVisible (opt[k]);
        }
        apply.setColour (juce::TextButton::buttonColourId, wingAccent.withAlpha (0.6f));
        apply.onClick = [this] { applyMarked(); };
        addAndMakeVisible (apply);
        if (mode == Process)
        {
            whole.setButtonText (U ("PROCESSA-HO TOT"));
            whole.setColour (juce::TextButton::buttonColourId, wingAccent.withAlpha (0.85f));
            whole.setTooltip (U ("Tot (LO CUT, GATE, EQ, TRIM i COMP) a tots els canals que sonen. Es pot desfer."));
            whole.onClick = [this] { wholeMix(); };
            addAndMakeVisible (whole);
        }
        close.setButtonText (U ("TANCA"));
        close.onClick = [this] { if (auto* dw = findParentComponentOfClass<juce::DialogWindow>()) dw->exitModalState (0); };
        addAndMakeVisible (close);
        note.setFont (font (11.0f));
        note.setColour (juce::Label::textColourId, dimText);
        addAndMakeVisible (note);
        refresh();
        startTimerHz (4);
    }
    ~ReconPanel() override { if (--openPanels == 0 && ses.listening()) ses.setListening (false); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (m32ui::panel);
        // les capçaleres de les columnes
        g.setColour (dimText);
        g.setFont (font (10.0f, true));
        auto h = head;
        h.removeFromLeft (Row::kCheck);
        g.drawText (U ("CANAL"), h.removeFromLeft (Row::kChan), juce::Justification::centredLeft);
        if (mode == Names)
        {
            g.drawText (U ("QUÈ SENT"), h.removeFromLeft (Row::kHeard), juce::Justification::centredLeft);
            g.drawText (U ("NOM"), h.removeFromLeft (Row::kName), juce::Justification::centredLeft);
            g.drawText (U ("COLOR"), h, juce::Justification::centredLeft);
            return;
        }
        g.drawText (U ("INSTRUMENT"), h.removeFromLeft (Row::kInst), juce::Justification::centredLeft);
        g.drawText (U ("LO CUT"), h.removeFromLeft (Row::kLc), juce::Justification::centredLeft);
        g.drawText (U ("GATE"), h.removeFromLeft (Row::kGate), juce::Justification::centredLeft);
        g.drawText (U ("EQ DE PARTIDA"), h.removeFromLeft (Row::kEq), juce::Justification::centredLeft);
        g.drawText (U ("TRIM · COMP · GAIN"), h, juce::Justification::centredLeft);
    }
    void resized() override
    {
        auto a = getLocalBounds().reduced (12, 10);
        help.setBounds (a.removeFromTop (mode == Names ? 72 : 44));
        a.removeFromTop (4);
        auto top = a.removeFromTop (30);
        go.setBounds (top.removeFromLeft (150).reduced (0, 2));
        top.removeFromLeft (10);
        if (mode == Process)
        {
            target.setBounds (top.removeFromRight (170).reduced (0, 3));
            targetTitle.setBounds (top.removeFromRight (190));
            top.removeFromRight (12);
            prio.setBounds (top.removeFromRight (230).reduced (0, 2));
        }
        status.setBounds (top);
        a.removeFromTop (8);
        auto bottom = a.removeFromBottom (30);
        close.setBounds (bottom.removeFromRight (100).reduced (0, 2));
        bottom.removeFromRight (8);
        apply.setBounds (bottom.removeFromRight (130).reduced (0, 2));
        if (mode == Process) { bottom.removeFromRight (8); whole.setBounds (bottom.removeFromRight (150).reduced (0, 2)); }
        applyTitle.setBounds (bottom.removeFromLeft (52));
        for (int k = 0; k < nOpts; ++k) opt[k].setBounds (bottom.removeFromLeft (opt[k].getButtonText().length() > 3 ? 84 : 62));
        a.removeFromBottom (4);
        note.setBounds (a.removeFromBottom (18));
        a.removeFromBottom (4);
        head = a.removeFromTop (18);
        view.setBounds (a);
        layoutRows();
    }
    static juce::Point<int> idealSize (Mode m) { return m == Names ? juce::Point<int> (740, 620) : juce::Point<int> (1060, 600); }

private:
    // Una fila: un canal
    struct Row : public juce::Component, public juce::SettableTooltipClient
    {
        static constexpr int kH = 30, kCheck = 28, kChan = 130;
        static constexpr int kHeard = 210, kName = 170;                                  // (Names)
        static constexpr int kInst = 165, kLc = 60, kGate = 112, kEq = 140;              // (Process; i el TRIM i el COMP)
        Mode mode = Names;
        int id = 0;
        Session::Heard heard;
        juce::ToggleButton check;
        InstrumentBox name;                            // Names: el nom (desplegable o escrit); Process: l'instrument
        bool checkTouched = false, nameTouched = false;
        // l'instrument que s'acaba de triar, fins que el motor ho diu (si no hi ha motor que reconegui, es queda aquí; "?":
        // com ho sent, encara que el nom del canal digui un instrument)
        bool hasPending = false;
        std::string pending;
        // l'instrument: a Reconeix les entrades, el que sent (per proposar el nom); a Processa els canals, amb el que es
        // processa (el triat, el que diu el nom del canal o el que sent)
        std::string key() const
        {
            if (hasPending) return pending == "?" ? heard.heardKey : pending;
            return mode == Names ? heard.heardKey : heard.key;
        }
        bool fixed() const { return hasPending ? ! pending.empty() && pending != "?" : heard.fixed(); }
        bool byName() const { return ! hasPending && mode == Process && heard.byName(); }
        const mixer::recon::Source* src = nullptr;
        int lcHz = 0;                                  // el LO CUT de partida (el de l'estil: el motor; si no, aquí)
        juce::String chan, input;
        mixer::recon::CompApply comp;                  // el que posaria el COMP (amb el NIVELL i el TRIM d'ara)
        float gateThr = 0.0f;                          // el llindar del GATE (amb el TRIM que s'hi posa)

        Row()
        {
            check.onClick = [this] { checkTouched = true; };
            addAndMakeVisible (check);
            name.onText = [this] (const juce::String& t) { nameTouched = t.isNotEmpty(); };
            addChildComponent (name);
        }
        void resized() override
        {
            auto r = getLocalBounds();
            check.setBounds (r.removeFromLeft (kCheck));
            r.removeFromLeft (kChan);
            if (mode == Names) { r.removeFromLeft (kHeard); name.setBounds (r.removeFromLeft (kName - 8).reduced (0, 3)); }
            else name.setBounds (r.removeFromLeft (kInst).withTrimmedLeft (12).withTrimmedRight (8).reduced (0, 3));
        }
        static juce::String sg (float v) { return (v > 0 ? "+" : "") + juce::String (v, std::fmod (std::abs (v), 1.0f) < 0.01f ? 0 : 1); }
        void paint (juce::Graphics& g) override
        {
            auto r = getLocalBounds();
            g.setColour (m32ui::panelEdge.withAlpha (0.5f));
            g.drawHorizontalLine (getHeight() - 1, 0.0f, (float) getWidth());
            r.removeFromLeft (kCheck);
            // el canal: el nom d'ara i l'entrada
            auto c = r.removeFromLeft (kChan).reduced (0, 2);
            g.setColour (text); g.setFont (font (12.0f, true));
            g.drawText (chan, c.removeFromLeft (80), juce::Justification::centredLeft, true);
            g.setColour (dimText); g.setFont (font (10.0f));
            g.drawText (input, c, juce::Justification::centredLeft, true);
            if (mode == Names) paintNames (g, r); else paintProcess (g, r);
        }
        // què sent (l'instrument i la confiança, i una barra amb el nivell més alt), el nom (l'editor) i el color
        void paintNames (juce::Graphics& g, juce::Rectangle<int> r)
        {
            auto hd = r.removeFromLeft (kHeard).reduced (0, 2);
            if (src != nullptr)
            {
                g.setColour (text); g.setFont (font (12.0f));
                g.drawText (U (src->label), hd.removeFromLeft (122), juce::Justification::centredLeft, true);
                g.setColour (fixed() ? wingAccent : dimText); g.setFont (font (11.0f, fixed()));
                g.drawText (fixed() ? U ("triat") : juce::String (heard.heardConf) + " %", hd.removeFromLeft (40), juce::Justification::centredLeft);
            }
            else
            {
                g.setColour (dimText); g.setFont (font (11.0f));
                g.drawText (heard.secs <= 0 ? U ("— no sona") : heard.heardKey.empty() && ! heard.top.empty() ? U ("no ho sé") : U ("escoltant..."),
                            hd.removeFromLeft (162), juce::Justification::centredLeft);
            }
            auto bar = hd.reduced (2, 9).toFloat();
            g.setColour (m32ui::bg); g.fillRect (bar);
            const float lvl = juce::jlimit (0.0f, 1.0f, (float) (heard.db + 60) / 60.0f);
            g.setColour (m32ui::meterOk.withAlpha (0.8f)); g.fillRect (bar.withWidth (bar.getWidth() * lvl));
            r.removeFromLeft (kName);
            if (src == nullptr) return;
            auto cl = r.removeFromLeft (110);
            const auto col = juce::Colour::fromString (juce::String ("ff") + mixer::recon::familyColour (src->fam));
            g.setColour (col); g.fillRoundedRectangle (cl.removeFromLeft (22).reduced (2, 7).toFloat(), 3.0f);
            cl.removeFromLeft (8);
            g.setColour (text); g.setFont (font (11.0f));
            g.drawText (U (mixer::recon::familyLabel (src->fam)), cl, juce::Justification::centredLeft, true);
        }
        // l'instrument, el LO CUT, el GATE, l'EQ, el TRIM i el COMP
        void paintProcess (juce::Graphics& g, juce::Rectangle<int> r)
        {
            auto in = r.removeFromLeft (kInst).reduced (0, 2);
            if (heard.secs <= 0)
            {
                g.setColour (dimText); g.setFont (font (11.0f));
                g.drawText (U ("— no sona"), in, juce::Justification::centredLeft);
                return;
            }
            if (src != nullptr)                        // (l'instrument: el desplegable, al costat)
            {
                const auto col = juce::Colour::fromString (juce::String ("ff") + mixer::recon::familyColour (src->fam));
                g.setColour (col); g.fillRoundedRectangle (in.removeFromLeft (6).reduced (0, 6).toFloat(), 2.0f);
            }
            g.setFont (font (11.0f));
            auto lc = r.removeFromLeft (kLc);
            g.setColour (src != nullptr ? text : dimText);
            g.drawText (src != nullptr && lcHz > 0 ? juce::String (lcHz) + " Hz" : U ("—"), lc, juce::Justification::centredLeft);
            auto ga = r.removeFromLeft (kGate);
            if (heard.gate.ok)
            {
                g.setColour (heard.gate.tight ? m32ui::meterHot : text);
                g.drawText ((heard.gate.ratio == "GATE" ? U ("porta ") : juce::String (heard.gate.ratio) + " ") + juce::String (gateThr, 0) + " dB",
                            ga, juce::Justification::centredLeft, true);
            }
            // l'EQ de partida: la corba (20 Hz - 20 kHz, ±8 dB)
            auto ea = r.removeFromLeft (kEq).reduced (0, 3).withTrimmedRight (8).toFloat();
            auto ca = r.reduced (0, 2);
            if (heard.comp.ok)
            {
                juce::AttributedString t;
                t.append (U ("TRIM ") + sg (comp.trimAdd) + U (" · "), font (11.0f, true), std::abs (comp.trimAdd) >= 0.5f ? m32ui::meterHot : dimText);
                t.append (juce::String (comp.thr, 0) + U (" dB · ") + juce::String (heard.comp.ratio, 1).trimCharactersAtEnd ("0").trimCharactersAtEnd (".") + U (":1 · GAIN ") + sg (comp.gain),
                          font (11.0f), text);
                if (std::abs (comp.miss) >= 0.5f) t.append (U (" · ") + (comp.miss > 0 ? U ("falten ") : U ("sobren ")) + juce::String (std::abs (comp.miss), 0) + " dB", font (11.0f, true), m32ui::meterClip);
                t.setJustification (juce::Justification::centredLeft);
                t.setWordWrap (juce::AttributedString::none);
                juce::Graphics::ScopedSaveState keep (g);
                g.reduceClipRegion (ca.withTrimmedRight (6));
                t.draw (g, ca.toFloat());
            }
            g.setColour (m32ui::graphBg); g.fillRoundedRectangle (ea, 3.0f);
            g.setColour (m32ui::grid); g.drawHorizontalLine ((int) ea.getCentreY(), ea.getX(), ea.getRight());
            if (heard.eq.empty()) { g.setColour (dimText); g.setFont (font (10.0f)); g.drawText (U ("plana"), ea, juce::Justification::centred); return; }
            constexpr double fs = 48000.0;
            std::vector<std::pair<std::array<mixer::pq::Sos, mixer::pq::kMaxSos>, int>> sos;
            for (const auto& b : heard.eq) { std::array<mixer::pq::Sos, mixer::pq::kMaxSos> x; const int n = mixer::pq::design (b, fs, x.data()); sos.push_back ({ x, n }); }
            juce::Path p;
            const int steps = (int) ea.getWidth();
            for (int i = 0; i <= steps; ++i)
            {
                const double f = 20.0 * std::pow (1000.0, (double) i / steps);
                double db = 0.0;
                for (const auto& [x, n] : sos) db += mixer::pq::magDb (x.data(), n, f, fs);
                const float y = ea.getCentreY() - (float) juce::jlimit (-8.0, 8.0, db) / 8.0f * (ea.getHeight() * 0.5f - 1.0f);
                const float xx = ea.getX() + (float) i;
                if (i == 0) p.startNewSubPath (xx, y); else p.lineTo (xx, y);
            }
            g.setColour (m32ui::eq); g.strokePath (p, juce::PathStrokeType (1.5f));
        }
    };

    void timerCallback() override { refresh(); }
    // els canals (en l'ordre de la pàgina TOTS)
    std::vector<int> channels() const
    {
        std::vector<int> v;
        for (int id : ses.model.allOrder()) if (ses.model.kind (id) == Kind::Channel) v.push_back (id);
        return v;
    }
    void layoutRows()
    {
        list.setSize (view.getWidth() - view.getScrollBarThickness(), (int) rows.size() * Row::kH);
        for (size_t k = 0; k < rows.size(); ++k) rows[k]->setBounds (0, (int) k * Row::kH, list.getWidth(), Row::kH);
    }
    bool on (int k) const { return opt[k].getToggleState(); }
    // què es pot aplicar a una fila: el nom i el color, si se sap què és (o s'hi ha escrit un nom: només el nom); el so i
    // la mescla, si sona
    bool usable (const Row& r) const
    {
        if (mode == Names) return r.src != nullptr || (r.nameTouched && r.name.getText().trim().isNotEmpty());
        return r.heard.secs > 0 && (r.heard.comp.ok || r.heard.gate.ok || ! r.heard.eq.empty());
    }
    // S'ha triat un instrument al desplegable: el motor el dona per bo (a les dues finestres i als AUTO); el nom torna a
    // seguir l'instrument. Com ho sent, en un canal que l'instrument el diu el nom: "?" (el classificador, no el nom)
    void pick (Row& r, const std::string& key)
    {
        const std::string k = key.empty() && r.heard.byName() ? std::string ("?") : key;
        r.hasPending = true; r.pending = k;
        r.nameTouched = false;
        ses.setInstrument (r.id, k);
        refresh();
    }
    void refresh()
    {
        ses.syncEqStyle();                                  // (l'EQ i el LO CUT de partida, amb l'estil del nostre perfil)
        const std::string style = ses.eqStyle();
        // els canals d'ara (si n'hi ha de nous o se n'han esborrat, les files es refan; les que hi eren es queden)
        const auto ids = channels();
        std::vector<int> had;
        for (const auto& r : rows) had.push_back (r->id);
        if (had != ids)
        {
            std::map<int, std::unique_ptr<Row>> old;
            for (auto& r : rows) old[r->id] = std::move (r);
            rows.clear();
            for (int id : ids)
            {
                auto r = old.count (id) ? std::move (old[id]) : std::make_unique<Row>();
                r->id = id; r->mode = mode;
                r->name.canType = mode == Names;
                r->name.onPick = [this, raw = r.get()] (const std::string& k) { pick (*raw, k); };
                list.addAndMakeVisible (*r);
                rows.push_back (std::move (r));
            }
            layoutRows();
        }
        // el que ha sentit cada un i els noms proposats (numerats si se'n repeteixen)
        std::vector<std::string> names;
        for (auto& r : rows)
        {
            r->heard = ses.heard (r->id);
            if (r->hasPending && (r->pending.empty() ? ! r->heard.fixed()
                                  : r->pending == "?" ? ! r->heard.fixed() && ! r->heard.byName()
                                  : r->heard.fixed() && r->heard.key == r->pending)) r->hasPending = false;
            r->src = mixer::recon::source (r->key());
            r->lcHz = ! r->hasPending && r->heard.lc > 0 ? r->heard.lc : mixer::recon::lcFor (r->key(), style);
            r->name.current = r->key(); r->name.fixed = r->fixed(); r->name.byName = r->byName();
            r->name.settle();
            names.push_back (r->src != nullptr ? r->src->name : "");
            r->chan = S (ses.model.name (r->id));
            const int l = (int) ses.model.getNum (r->id, "in/l", -1), rr = (int) ses.model.getNum (r->id, "in/r", -1);
            r->input = l < 0 ? juce::String ("-") : "IN " + juce::String (l + 1) + (ses.model.stereo (r->id) && rr >= 0 ? "-" + juce::String (rr + 1) : juce::String());
        }
        names = mixer::recon::numbered (names);
        int found = 0, marked = 0;
        for (size_t k = 0; k < rows.size(); ++k)
        {
            Row& r = *rows[k];
            const bool has = usable (r);
            found += r.src != nullptr ? 1 : 0;
            if (mode == Names)
            {
                if (! r.nameTouched && ! r.name.typing()) r.name.setText (S (names[k]), juce::dontSendNotification);
                r.name.setVisible (true);                  // (sempre: s'hi pot triar l'instrument encara que no soni)
            }
            else
            {
                r.name.setText (r.src != nullptr ? U (r.src->label) : r.heard.top.empty() ? U ("escoltant...") : U ("no ho sé (genèric)"), juce::dontSendNotification);
                r.name.setVisible (r.heard.secs > 0);
            }
            r.check.setEnabled (has);
            if (! r.checkTouched || ! has) r.check.setToggleState (has, juce::dontSendNotification);
            marked += has && r.check.getToggleState() ? 1 : 0;
            juce::String tip;
            auto label = [] (const std::string& k) { const auto* x = mixer::recon::source (k); return x != nullptr ? U (x->label) : juce::String(); };
            if (r.fixed()) tip << U ("L'instrument s'ha triat a mà (al desplegable, Com ho sent ho torna a deixar al classificador).");
            else if (r.byName())
            {
                tip << U ("L'instrument, pel nom del canal (") << S (ses.model.name (r.id)) << U ("): no canvia mentre escolta. Al desplegable se'n pot triar "
                                                                                                 "un altre, o Com ho sent (el classificador).");
                if (r.heard.heardKey != r.heard.key && label (r.heard.heardKey).isNotEmpty()) tip << U (" El classificador hi sent: ") << label (r.heard.heardKey) << ".";
            }
            else if (mode == Names && r.heard.byName() && r.heard.heardKey != r.heard.key && label (r.heard.key).isNotEmpty())
                tip << U ("El nom del canal diu ") << label (r.heard.key) << U ("; hi sent ") << (label (r.heard.heardKey).isNotEmpty() ? label (r.heard.heardKey) : U ("no se sap què")) << ".";
            if (! r.heard.top.empty()) tip << (tip.isEmpty() ? "" : "\n") << U ("El classificador: ") << S (r.heard.top) << ((mode == Names ? r.heard.heardWhy : r.heard.why) == "espectre" ? U ("  ·  la peça de la bateria, per l'espectre") : juce::String());
            r.comp = {};
            r.gateThr = r.heard.gate.thr;
            if (mode == Process && has)
            {
                if (r.src == nullptr) tip << (tip.isEmpty() ? "" : "\n") << U ("No se sap què és: les receptes genèriques, sense LO CUT.");
                if (r.src != nullptr && r.lcHz > 0) tip << (tip.isEmpty() ? "" : "\n") << U ("LO CUT: ") << juce::String (r.lcHz) << U (" Hz (") << U (r.src->label) << U (", ") << S (style) << ")";
                tip << (tip.isEmpty() ? "" : "\n") << U ("EQ de partida (") << S (style) << U ("): ") << (r.heard.eq.empty() ? U ("plana (no hi ha res a tocar)") : eqText (r.heard.eq));
                if (r.heard.comp.ok)
                {
                    const auto& p = r.heard.comp;
                    r.comp = mixer::recon::compApply (p, (float) targetDb(), (float) ses.model.getNum (r.id, "trim", 0), on (OptTrim));
                    tip << "\n" << U ("TRIM: els pics dels moments forts són a ") << juce::String (p.peak, 1) << U (" dBFS; ");
                    if (! on (OptTrim)) tip << U ("el TRIM no es toca (desmarcat).");
                    else if (std::abs (r.comp.trimAdd) < 0.5f) tip << U ("ja són al NIVELL.");
                    else tip << U ("el TRIM passa a ") << juce::String (r.comp.trim, 1) << U (" dB (") << (r.comp.trimAdd > 0 ? "+" : "") << juce::String (r.comp.trimAdd, 1)
                             << U (") i els deixa a ") << juce::String (targetDb()) << " dBFS.";
                    if (std::abs (r.comp.miss) >= 0.5f)
                        tip << U (" El TRIM no hi arriba: ") << (r.comp.miss > 0 ? U ("falten ") : U ("sobren ")) << juce::String (std::abs (r.comp.miss), 1) << U (" dB (cal tocar el previ).");
                    tip << "\n" << U ("COMP: llindar ") << juce::String (r.comp.thr, 1) << U (" dBFS, ") << juce::String (p.ratio, 1) << U (":1, atac ")
                        << juce::String (p.att, 0) << U (" ms, alliberament ") << juce::String (p.rel, 0) << U (" ms, knee ") << juce::String (p.knee, 0)
                        << U (": en treu uns ") << juce::String (p.gr, 1) << U (" dB quan sona fort, i el GAIN ") << (r.comp.gain > 0 ? "+" : "")
                        << juce::String (r.comp.gain, 1) << U (" dB en deixa sortir els pics com hi entren (també el que hi treuen el LO CUT i l'EQ).");
                }
                if (r.heard.gate.ok)
                {
                    const auto& gp = r.heard.gate;
                    r.gateThr = juce::jlimit (-80.0f, 0.0f, gp.thr + r.comp.trimAdd);
                    tip << "\n" << U ("GATE: ") << (gp.ratio == "GATE" ? U ("porta") : U ("expansor ") + juce::String (gp.ratio)) << U (", RANGE ")
                        << juce::String (gp.range, 0) << U (" dB, llindar ") << juce::String (r.gateThr, 1) << U (" dB (els cops a ") << juce::String (gp.hits + r.comp.trimAdd, 0)
                        << (gp.bleed > -119.0f ? U (", la sang a ") + juce::String (gp.bleed + r.comp.trimAdd, 0) : U (", sense prou moments fluixos per mesurar la sang")) << ")"
                        << (gp.tight ? U (": poca distància entre la sang i els cops") : juce::String()) << ".";
                }
            }
            r.setTooltip (tip);
        }
        if (mode == Process)                                               // (el perfil: l'estil de l'EQ i la MESCLA AUTO)
            prio.setButtonText (U ("PRIORITATS: ") + S (ses.mixProfileName()) + (ses.mixProfileTouched() ? U (" *") : juce::String()));
        for (auto& r : rows) r->repaint();
        const bool listen = ses.listening();
        const int sec = ses.listenSecs();
        go.setButtonText (listen ? U ("■ PARA") : U ("● ESCOLTA"));
        go.setColour (juce::TextButton::buttonColourId, listen ? juce::Colour (0xffd23a32) : m32ui::panel.brighter (0.15f));
        go.setEnabled (ses.connected() && (listen || ses.canListen()));
        juce::String t;
        if (ses.connected() && ! ses.canListen()) t = U ("Aquest motor no pot reconèixer els sons (cal un Mac amb macOS 12 o més).");
        else
        {
            if (listen) t << U ("Escoltant ") << juce::String (sec / 60) << ":" << juce::String (sec % 60).paddedLeft ('0', 2) << U ("  ·  ");
            else if (found == 0) t << U ("Aturat  ·  ");
            t << found << U (" de ") << (int) rows.size() << ((int) rows.size() == 1 ? U (" canal reconegut") : U (" canals reconeguts"));
        }
        status.setText (t, juce::dontSendNotification);
        bool any = false;
        for (int k = 0; k < nOpts; ++k) any |= on (k);
        apply.setButtonText (U ("APLICA (") + juce::String (marked) + ")");
        apply.setEnabled (marked > 0 && any);
        if (mode == Process)
        {
            int sounding = 0;
            for (auto& r : rows) sounding += usable (*r) ? 1 : 0;
            whole.setEnabled (sounding > 0);
        }
    }
    // PROCESSA-HO TOT: totes les opcions i tots els canals que sonen
    void wholeMix()
    {
        for (int k = 0; k < nOpts; ++k) { opt[k].setToggleState (true, juce::dontSendNotification); ses.settings->setValue (keys[k], true); }
        for (auto& r : rows) { r->checkTouched = false; r->check.setToggleState (usable (*r), juce::dontSendNotification); }
        refresh();
        applyMarked();
    }
    void applyMarked()
    {
        auto& m = ses.model;
        int n = 0;
        for (auto& r : rows)
        {
            if (! usable (*r) || ! r->check.getToggleState()) continue;
            const int id = r->id;
            if (mode == Names)
            {
                if (on (OptName) && r->name.getText().trim().isNotEmpty()) m.setText (id, "name", r->name.getText().trim().toStdString());
                if (on (OptColour) && r->src != nullptr) m.setColour (id, mixer::recon::familyColour (r->src->fam));
            }
            else
            {
                const auto& h = r->heard;
                if (on (OptLc) && r->src != nullptr && r->lcHz > 0) { m.setFlagAlone (id, "lc/on", true); m.setNumAlone (id, "lc/f", r->lcHz); }
                if (on (OptGate) && h.gate.ok)                                  // (el GATE de la WING; el llindar, amb el TRIM nou)
                {
                    const auto& g = h.gate;
                    if (m.getText (id, "gate/mdl") != "GATE") m.dynModelOne (id, "gate", "GATE");
                    m.setNumAlone (id, "gate/thr", r->gateThr); m.setNumAlone (id, "gate/range", g.range); m.setTextAlone (id, "gate/ratio", g.ratio);
                    m.setNumAlone (id, "gate/att", g.att); m.setNumAlone (id, "gate/hld", g.hold); m.setNumAlone (id, "gate/rel", g.rel);
                    m.setFlagAlone (id, "gate/on", true);
                }
                if (on (OptEq) && ! h.eq.empty())                               // (substitueix les bandes que hi havia)
                {
                    while (m.eqBandCount (id) > 0) m.removeEqBand (id, m.eqBandCount (id) - 1);
                    for (const auto& b : h.eq) m.addEqBand (id, b.shape, b.f, b.g, b.q, b.slope);
                    m.setFlagAlone (id, "eq/on", true);
                }
                if (on (OptTrim) && h.comp.ok && std::abs (r->comp.trimAdd) >= 0.5f) m.setNumAlone (id, "trim", r->comp.trim);
                if (on (OptComp) && h.comp.ok)                                  // (el compressor de la WING, amb la recepta)
                {
                    const auto& p = h.comp;
                    if (m.getText (id, "dyn/mdl") != "COMP") m.dynModelOne (id, "dyn", "COMP");
                    m.setNumAlone (id, "dyn/thr", r->comp.thr);
                    m.setNumAlone (id, "dyn/ratio", p.ratio);
                    m.setNumAlone (id, "dyn/knee", p.knee);
                    m.setNumAlone (id, "dyn/att", p.att);
                    m.setNumAlone (id, "dyn/rel", p.rel);
                    m.setNumAlone (id, "dyn/gain", r->comp.gain);
                    m.setNumAlone (id, "dyn/mix", 100);
                    m.setTextAlone (id, "dyn/det", "RMS");
                    m.setTextAlone (id, "dyn/env", "LOG");
                    m.setFlagAlone (id, "dyn/auto", false);
                    m.setFlagAlone (id, "dyn/on", true);
                }
            }
            r->checkTouched = true;
            r->check.setToggleState (false, juce::dontSendNotification);      // (fet: no es torna a aplicar sense voler)
            ++n;
        }
        ses.changed();
        note.setText (U ("Aplicat a ") + juce::String (n) + (n == 1 ? U (" canal") : U (" canals")) + U (". Es pot desfer (Edita → Desfés)."),
                      juce::dontSendNotification);
        refresh();
    }

    Session& ses;
    Mode mode;
    static inline int openPanels = 0;                // (les finestres obertes: l'última que es tanca para d'escoltar)
    juce::Label help, status, applyTitle, note;
    juce::TextButton go, apply, whole, close, prio;
    int nOpts = 0;
    const char* const* keys = nullptr;
    juce::ToggleButton opt[6];
    juce::Label targetTitle;
    juce::ComboBox target;
    int targetDb() const { return mode == Process ? target.getSelectedId() - 100 : juce::jlimit (-24, -6, ses.settings->getIntValue ("reconPeak", -12)); }
    juce::Viewport view;
    juce::Component list;
    juce::Rectangle<int> head;
    std::vector<std::unique_ptr<Row>> rows;
};
void openReconDialog (Session& s, ReconPanel::Mode mode)
{
    auto* p = new ReconPanel (s, mode);
    const auto sz = ReconPanel::idealSize (mode);
    p->setSize (sz.x, sz.y);
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (p);
    o.dialogTitle = mode == ReconPanel::Names ? U ("Reconeix les entrades") : U ("Processa els canals");
    o.dialogBackgroundColour = m32ui::panel;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = true;
    o.launchAsync();
}
// El botó de la barra de dalt: clic, grava o para; clic dret, el diàleg. Gravant: vermell, amb el temps.
class RecButton : public juce::TextButton
{
public:
    explicit RecButton (Session& s) : ses (s)
    {
        onClick = [this]
        {
            if (ses.recording) ses.stopRecording();
            else if (const auto e = ses.startRecording(); e.isNotEmpty()) juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, U ("Gravar"), e);
            tick();
        };
        tick();
    }
    void mouseDown (const juce::MouseEvent& e) override { if (e.mods.isPopupMenu()) { openRecordDialog (ses); return; } juce::TextButton::mouseDown (e); }
    void tick()
    {
        const bool rec = ses.recording;
        juce::String t = U ("● GRAVA");
        if (rec)
        {
            const int sec = (int) (juce::Time::getCurrentTime() - ses.recStarted).inSeconds();
            t = U ("■ ") + juce::String (sec / 3600) + ":" + juce::String ((sec / 60) % 60).paddedLeft ('0', 2) + ":" + juce::String (sec % 60).paddedLeft ('0', 2);
        }
        if (t != getButtonText()) setButtonText (t);
        setColour (juce::TextButton::buttonColourId, rec ? juce::Colour (0xffd23a32) : m32ui::panel.brighter (0.1f));
        setColour (juce::TextButton::textColourOffId, rec ? juce::Colours::white : juce::Colour (0xffe8655c));
        juce::String tip = rec ? U ("Gravant a ") + ses.recTake.getFullPathName() + U (". Clic: para.") : U ("Clic: grava. Clic dret: les fonts, la carpeta i el format.");
        for (const auto& x : ses.model.recSources()) tip << "\n" << S (ses.model.name (x.strip)) << " (" << Session::tapLabel (x.tap) << ")";
        if (rec && ses.recorder.drops.load() > 0) tip << U ("\nCOMPTE: el disc no arriba (") << ses.recorder.drops.load() << U (" blocs perduts)");
        setTooltip (tip);
    }
private:
    Session& ses;
};

// La MESCLA AUTOMÀTICA (barra de dalt; MotorSession.h, mixer/AutoMix.h): clic, l'engega o l'apaga; clic dret, les opcions
// (la velocitat, el pas, el marge, oblidar els retocs a mà) i com va. Engegada: verda, amb quants canals es mesclen.
class AutoMixButton : public juce::TextButton
{
public:
    explicit AutoMixButton (Session& s) : ses (s)
    {
        onClick = [this] { ses.setAutoMix (! ses.autoMixOn()); tick(); };
        tick();
    }
    void mouseDown (const juce::MouseEvent& e) override { if (e.mods.isPopupMenu()) { menu(); return; } juce::TextButton::mouseDown (e); }
    // Quants canals hi ha en cada estat, i quants no se sap què són (es mesclen amb el genèric)
    struct Count { int mixing = 0, waiting = 0, closed = 0, away = 0, generic = 0; };
    Count count() const
    {
        Count c;
        for (int id : ses.model.stripIds())
        {
            if (ses.model.kind (id) != Kind::Channel) continue;
            const auto a = ses.autoMixCh (id);
            if (a.state == 1) ++c.mixing; else if (a.state == 2) ++c.closed; else if (a.state == 3) ++c.away; else ++c.waiting;
            if (a.state == 1 && a.key.empty()) ++c.generic;
        }
        return c;
    }
    void tick()
    {
        if (++ticks % 15 == 0) ses.syncAutoMix();
        const bool on = ses.autoMixOn();
        const auto c = count();
        const juce::String t = on ? U ("● MESCLA AUTO  ") + juce::String (c.mixing) : U ("MESCLA AUTO");
        if (t != getButtonText()) setButtonText (t);
        const juce::Colour green (0xff3fbf6a);
        setColour (juce::TextButton::buttonColourId, on ? green.darker (0.45f) : m32ui::panel.brighter (0.1f));
        setColour (juce::TextButton::textColourOffId, on ? juce::Colours::white : green);
        juce::String tip = U ("Mescla automàtica: mentre sona, el motor mou els faders dels canals a poc a poc (com a molt 1 dB cada ")
                           + juce::String (ses.autoMixSpeed(), 0) + U (" s, cada ") + juce::String (ses.autoMixStepSecs(), 0)
                           + U (" s, i com a molt ±") + juce::String (ses.autoMixRange(), 0) + U (" dB) perquè cada instrument quedi al seu volum "
                           "respecte de la veu (Canal → Prioritats de la mescla...), tal com sona al main: escolta el main i hi busca "
                           "cada canal (amb el pan, els envios, els busos i el que hi facin). Un fader que toqueu es queda on el "
                           "deixeu, i el retoc es guarda (surt sota el fader); el fader d'un bus o un envio, també. Un canal sona quan "
                           "la seva porta obriria (el llindar de la porta, encara que sigui apagada): poseu-lo per sobre de la sang. "
                           "No toca els canals en mute, tancats, que no sonen o que no arriben al main (A×). I mentre la veu canta, "
                           "mira que la banda no la tapi (a 1-4 kHz, on s'entén la lletra): si cal, baixa la banda (la veu no la puja: "
                           "l'acoblament). Clic: ") + (on ? U ("l'apaga") : U ("l'engega"))
                           + U (". Clic dret: les opcions.");
        if (on)
        {
            tip << "\n" << c.mixing << U (" canals es mesclen, ") << c.waiting << U (" no sonen prou, ") << c.closed << U (" en mute o tancats.");
            if (c.away > 0) tip << "\n" << c.away << U (" no arriben al main.");
            tip << "\n" << voiceText();
            if (c.generic > 0) tip << "\n" << c.generic << U (" sense instrument (genèric): Canal → Reconeix les entrades...");
        }
        setTooltip (tip);
    }
private:
    // Com va la veu dins la banda (el que diu el motor)
    juce::String voiceText() const
    {
        const double vm = ses.autoMixVoiceMargin(), vb = ses.autoMixVoiceDb(), dk = ses.autoMixDuck();
        auto db = [] (double x) { return (x >= 0.0 ? "+" : "") + juce::String (x, 1) + " dB"; };
        if (std::isnan (vm)) return U ("La veu dins la banda: no es mira.");
        juce::String t = std::isnan (vb) ? U ("La veu dins la banda: encara no ha cantat prou (ha d'estar ") + db (vm) + U (" per sobre a 1-4 kHz).")
                                         : U ("La veu, ") + db (vb) + U (" per sobre de la banda a 1-4 kHz (ha d'estar ") + db (vm) + ").";
        if (dk <= -0.05) t << U (" La banda, ") << juce::String (dk, 1) << " dB.";
        return t;
    }
    void menu()
    {
        juce::PopupMenu m, spd, stp, rng, voc;
        const double sp = ses.autoMixSpeed(), st = ses.autoMixStepSecs(), rg = ses.autoMixRange();
        for (int v : { 10, 20, 40, 60 }) spd.addItem (U ("1 dB cada ") + juce::String (v) + " s", true, std::abs (sp - v) < 0.5, [this, v] { set ("autoMixSecsPerDb", v); });
        for (int v : { 3, 5 }) stp.addItem (U ("Cada ") + juce::String (v) + " s", true, std::abs (st - v) < 0.5, [this, v] { set ("autoMixStep", v); });
        for (int v : { 3, 6, 10 }) rng.addItem (U ("±") + juce::String (v) + " dB", true, std::abs (rg - v) < 0.5, [this, v] { set ("autoMixRange", v); });
        {
            const auto vs = ses.autoMixVoiceSetting();
            const double pv = ses.autoMixVoiceProfile();
            voc.addItem (U ("Segons el perfil (") + (std::isnan (pv) ? U ("no es mira") : (pv >= 0 ? "+" : "") + juce::String (pv, 0) + " dB") + ")", true, vs.isEmpty(),
                         [this] { setText ("autoMixVoice", {}); });
            for (int v : { 0, 3, 6, 10 })
                voc.addItem ((v > 0 ? "+" : "") + juce::String (v) + " dB", true, vs.isNotEmpty() && vs != "off" && std::abs (vs.getDoubleValue() - v) < 0.5,
                             [this, v] { setText ("autoMixVoice", juce::String (v)); });
            voc.addItem (U ("No ho miris"), true, vs == "off", [this] { setText ("autoMixVoice", "off"); });
        }
        m.addItem (ses.autoMixOn() ? U ("Apaga-la") : U ("Engega-la"), [this] { ses.setAutoMix (! ses.autoMixOn()); tick(); });
        m.addSeparator();
        m.addSubMenu (U ("Velocitat (com a molt)"), spd);
        m.addSubMenu (U ("Els canvis"), stp);
        m.addSubMenu (U ("Marge (on era el fader)"), rng);
        m.addSubMenu (U ("La veu per sobre de la banda (1-4 kHz)"), voc);
        m.addItem (U ("Oblida els retocs a mà"), ses.autoMixOn(), false, [this] { ses.autoMixForget(); });
        m.addItem (U ("Prioritats de la mescla..."), [this] { openMixPrioDialog (ses); });
        if (ses.autoMixOn())
        {
            const auto c = count();
            m.addSeparator();
            m.addItem (juce::String (c.mixing) + U (" es mesclen · ") + juce::String (c.waiting) + U (" no sonen prou · ") + juce::String (c.closed) + U (" en mute o tancats")
                           + (c.away > 0 ? U (" · ") + juce::String (c.away) + U (" no arriben al main") : juce::String()), false, false, [] {});
            if (c.generic > 0) m.addItem (juce::String (c.generic) + U (" sense instrument (genèric): Canal → Reconeix les entrades..."), false, false, [] {});
            m.addItem (voiceText(), false, false, [] {});
        }
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
    }
    void set (const char* key, int v)
    {
        ses.settings->setValue (key, v);
        if (ses.autoMixOn() && ses.autoMixMine()) ses.setAutoMix (true);             // (si l'hem engegada nosaltres, ja)
        tick();
    }
    void setText (const char* key, const juce::String& v)
    {
        ses.settings->setValue (key, v);
        if (ses.autoMixOn() && ses.autoMixMine()) ses.setAutoMix (true);
        tick();
    }
    Session& ses;
    int ticks = 0;
};

#include "ScenesWindow.h"                        // les escenes: la finestra i l'indicador de la barra (fa servir Session)

// ============================================================================================================
// Encongeix el contingut (l'escala) si la finestra és més petita que el mínim que necessita: tot hi cap, en petit (una
// segona pantalla de 1024 x 768, o d'una altra proporció, a pantalla completa). Més gran: s'hi estira com sempre.
// ============================================================================================================
class FitView : public juce::Component
{
public:
    FitView (juce::Component& c, int minW, int minH) : content (c), least (minW, minH) { addAndMakeVisible (c); }
    FitView (std::unique_ptr<juce::Component> c, int minW, int minH) : FitView (*c, minW, minH) { owned = std::move (c); }
    ~FitView() override { removeChildComponent (&content); content.setTransform ({}); }
    juce::Component& inner() { return content; }
    void resized() override
    {
        const float s = std::min ({ 1.0f, (float) getWidth() / (float) least.x, (float) getHeight() / (float) least.y });
        content.setTransform (s < 1.0f ? juce::AffineTransform::scale (s) : juce::AffineTransform());
        content.setBounds (0, 0, juce::roundToInt ((float) getWidth() / s), juce::roundToInt ((float) getHeight() / s));
    }
private:
    juce::Component& content;
    std::unique_ptr<juce::Component> owned;
    juce::Point<int> least;
};

// ============================================================================================================
// La finestra: barra (nom, xou, escena, CPU), pestanyes, botons per crear tires, i la pàgina. Cada pàgina (CANALS,
// CANAL, E/S) pot anar en una finestra a part (clic dret a la pestanya, o Visualització): s'hi mou tal com és, i en
// tancar-la torna aquí. Les que són a part (i on són) es recorden d'una vegada per l'altra.
// ============================================================================================================
// El mesurador de CPU: ÀUDIO, BUFFER i els talls són els del motor (l'estat que envia); INTERF., la d'aquí
inline CpuSource cpuSource (Session& s)
{
    CpuSource c;
    c.audio = [&s] { return s.cpu.audio; };
    c.worst = [&s] { return s.cpu.buffer; };
    c.talls = [&s] { return s.cpu.talls; };
    c.lastLost = [&s] { return s.cpu.lastLost; };
    c.maxLost = [&s] { return s.cpu.maxLost; };
    c.small = [&s] { return s.cpu.small; };
    c.timed = [&s] { return s.cpu.timed; };
    c.driver = [&s] { return s.cpu.driver; };
    c.xruns = [&s] { return s.cpu.xruns; };
    c.combined = [&s] { return s.cpu.combined; };
    c.clear = [&s] { s.clearTalls(); };
    return c;
}

class MixerView : public juce::Component, private juce::Timer
{
public:
    static constexpr const char* kNames[3] = { "CANALS", "CANAL", "E/S" };

    explicit MixerView (Session& s) : ses (s), cpu (cpuSource (s)), mon (s)
    {
        setLookAndFeel (&laf);
        pages.push_back (std::make_unique<StripsPage> (s));
        pages.push_back (std::make_unique<StripPage> (s));
        pages.push_back (std::make_unique<IoPage> (s));
        for (int k = 0; k < 3; ++k)
        {
            tabs[k].setButtonText (kNames[k]);
            tabs[k].setColour (juce::TextButton::buttonOnColourId, wingAccent);
            tabs[k].onLeft = [this, k] { setPage (k); };
            tabs[k].onRight = [this, k] { tabMenu (k); };
            addAndMakeVisible (tabs[k]);
            addChildComponent (*pages[(size_t) k]);
            // (clic al nom d'un canal a CANALS) CANAL: aquí, o la seva finestra al davant (sense treure el teclat a CANALS)
            pages[(size_t) k]->openStrip = [this] (int)
            {
                if (! isApart (1)) { setPage (1); return; }
                if (wins[1]->isMinimised()) wins[1]->setMinimised (false);
                wins[1]->toFront (false);
            };
        }
        addAndMakeVisible (cpu);
        addAndMakeVisible (mon);
        addAndMakeVisible (lat);
        addAndMakeVisible (recBtn);
        addAndMakeVisible (autoBtn);
        addAndMakeVisible (cueBar);
        tips.setLookAndFeel (&laf);
        ses.onChanged = [this] { pendingSync = true; };
        // la finestra d'un efecte nostre (una per efecte; si ja és oberta, al davant)
        ses.openFx = [this] (int strip, const std::string& uid)
        {
            if (auto it = fxWindows.find (uid); it != fxWindows.end()) { it->second->toFront (true); return; }
            fxWindows[uid] = std::make_unique<fxkit::ui::FxWindow> (U ("Efecte  ·  ") + S (ses.model.name (strip)), fxBinding (ses, strip, uid),
                                                                [this, uid] { juce::MessageManager::callAsync ([this, uid] { fxWindows.erase (uid); }); });
        };
        setPage (0);
        startTimerHz (30);
    }
    ~MixerView() override
    {
        stopTimer();
        saveApart();
        for (auto& w : wins) w = nullptr;                    // (abans que les pàgines: les tenen sense ser-ne amos)
        ses.onChanged = nullptr; ses.openFx = nullptr; fxWindows.clear(); tips.setLookAndFeel (nullptr); setLookAndFeel (nullptr);
    }

    // Una pàgina: aquí (la que es veu), o, si és a part, la seva finestra al davant
    void setPage (int k)
    {
        if (isApart (k))
        {
            if (wins[k]->isMinimised()) wins[k]->setMinimised (false);
            wins[k]->toFront (true);
            return;
        }
        page = k;
        for (int i = 0; i < 3; ++i) if (! isApart (i)) pages[(size_t) i]->setVisible (i == k);
        updateTabs();
        pages[(size_t) k]->sync();
    }
    bool isApart (int k) const { return wins[k] != nullptr; }
    Page& pageAt (int k) { return *pages[(size_t) k]; }
    // Treu la pàgina a una finestra a part (state: on era, getWindowStateAsString), o la torna aquí
    void setApart (int k, bool on, const juce::String& state = {})
    {
        if (on == isApart (k)) { if (on) setPage (k); return; }
        Page& p = *pages[(size_t) k];
        if (on)
        {
            removeChildComponent (&p);
            // (el mínim de cada pàgina: si la finestra és més petita, s'encongeix)
            const juce::Point<int> least[3] = { { 500, 400 }, { 1200, 650 }, { 700, 400 } };
            wins[k] = std::make_unique<PageWindow> (kNames[k], p, least[k], laf, [sp = juce::Component::SafePointer<MixerView> (this), k]
                                                    { juce::MessageManager::callAsync ([sp, k] { if (sp != nullptr) sp->setApart (k, false); }); });
            if (state.isEmpty() || ! wins[k]->restoreWindowStateFromString (state))
                wins[k]->centreWithSize (std::max (least[k].x, getWidth()), std::max (least[k].y, getHeight() - 68));
            if (keys != nullptr) wins[k]->addKeyListener (keys);
            p.setVisible (true);
            wins[k]->setVisible (true);
            p.sync();
            // aquí, la primera de les que hi queden (cap: un avís)
            if (page == k)
            {
                page = -1;
                for (int i = 0; i < 3; ++i) if (! isApart (i)) { setPage (i); break; }
            }
        }
        else
        {
            wins[k] = nullptr;                               // (la treu de la finestra, sense esborrar-la: FitView)
            addChildComponent (p);
            resized();
            setPage (k);
        }
        updateTabs();
        saveApart();
        repaint();
    }
    void setKeys (juce::KeyListener* k) { keys = k; }       // (les dreceres de l'app, també a les finestres a part)
    void step() { pendingSync = true; timerCallback(); }       // (les captures: sense esperar el temporitzador)
    void revealNew() { if (auto* sp = dynamic_cast<StripsPage*> (pages[0].get())) sp->reveal (ses.selected); }
    void setBank (int b) { if (auto* sp = dynamic_cast<StripsPage*> (pages[0].get())) sp->setBank (b); }
    void setOrdering (bool on) { if (auto* sp = dynamic_cast<StripsPage*> (pages[0].get())) sp->setOrdering (on); }
    void setSof (int target) { if (auto* sp = dynamic_cast<StripsPage*> (pages[0].get())) sp->setSof (target); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (bg);
        if (page < 0)
        {
            g.setColour (dimText); g.setFont (font (14.0f));
            g.drawText (U ("Les tres pàgines són en finestres a part. Clic a una pestanya per portar-la al davant; tanca-la per tornar-la aquí."),
                        getLocalBounds().withTrimmedTop (68), juce::Justification::centred);
        }
        g.setColour (wingAccent); g.setFont (font (18.0f, true));
        g.drawText ("MIXER", 12, 4, 80, 26, juce::Justification::centredLeft);
        g.setColour (dimText); g.setFont (font (11.0f));
        g.drawText (ses.sceneName() + (ses.unsaved ? U ("  (canvis sense desar)") : juce::String()) + U ("   ·   ") + juce::String ((int) ses.model.stripIds().size()) + " canals"
                    + U ("   ·   ") + juce::String (ses.sampleRate() / 1000.0, 1) + " kHz",
                    92, 4, std::max (100, autoBtn.getX() - 100), 26, juce::Justification::centredLeft);
    }
    void resized() override
    {
        auto r = getLocalBounds();
        auto top = r.removeFromTop (34);
        auto tabRow = r.removeFromTop (34);
        cpu.setBounds (top.removeFromRight (290).reduced (6, 3));
        lat.setBounds (tabRow.removeFromRight (290).reduced (6, 3));            // (la latència, sota el rendiment)
        mon.setBounds (top.removeFromRight (360).reduced (6, 3));
        recBtn.setBounds (top.removeFromRight (100).reduced (6, 4));
        autoBtn.setBounds (top.removeFromRight (150).reduced (6, 4));
        cueBar.setBounds (tabRow.removeFromRight (460).reduced (6, 2));       // (les escenes, sota GRAVA, SOLO, DIM i MON)
        tabRow = tabRow.reduced (10, 3);
        for (int k = 0; k < 3; ++k) { tabs[k].setBounds (tabRow.removeFromLeft (106)); tabRow.removeFromLeft (4); }
        for (int k = 0; k < 3; ++k) if (! isApart (k)) pages[(size_t) k]->setBounds (r);
    }

private:
    // Una pestanya: clic, la pàgina; clic dret (o ctrl-clic), el menú per treure-la a part o tornar-la. Si és a part, un
    // petit símbol de finestra a la dreta
    struct Tab : public juce::TextButton
    {
        std::function<void()> onLeft, onRight;
        bool apart = false;
        void clicked (const juce::ModifierKeys& m) override
        {
            if (m.isPopupMenu()) { if (onRight) onRight(); }
            else if (onLeft) onLeft();
        }
        void paintButton (juce::Graphics& g, bool over, bool down) override
        {
            juce::TextButton::paintButton (g, over, down);
            if (! apart) return;
            const auto b = getLocalBounds().toFloat();
            const juce::Rectangle<float> w (b.getRight() - 17.0f, b.getCentreY() - 5.0f, 10.0f, 8.0f);
            g.setColour (m32ui::text.withAlpha (0.8f));
            g.drawRect (w.translated (-2.5f, 2.5f), 1.0f);
            g.setColour (findColour (juce::TextButton::buttonColourId).darker (0.2f));
            g.fillRect (w);
            g.setColour (m32ui::text.withAlpha (0.8f));
            g.drawRect (w, 1.0f);
        }
    };
    // Una pàgina en una finestra seva (la pàgina no és seva: en tancar-se, torna a MixerView; FitView la hi deixa anar)
    class PageWindow : public juce::DocumentWindow
    {
    public:
        PageWindow (const juce::String& name, Page& p, juce::Point<int> least, juce::LookAndFeel& lf, std::function<void()> onClose)
            : juce::DocumentWindow (U ("Console Lab Mixer  ·  ") + name, bg, juce::DocumentWindow::allButtons), closed (std::move (onClose))
        {
            setLookAndFeel (&lf);
            setUsingNativeTitleBar (true);
            setContentOwned (new FitView (p, least.x, least.y), false);     // (més petita que el mínim: la pàgina, encongida)
            setResizable (true, true);
            setResizeLimits (400, 300, 10000, 10000);
        }
        ~PageWindow() override { clearContentComponent(); setLookAndFeel (nullptr); }
        void closeButtonPressed() override { if (closed) closed(); }
    private:
        std::function<void()> closed;
    };

    void tabMenu (int k)
    {
        juce::PopupMenu m;
        m.addItem (1, isApart (k) ? U ("Torna-la a la finestra principal") : U ("En una finestra a part"));
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&tabs[k]),
                         [sp = juce::Component::SafePointer<MixerView> (this), k] (int r) { if (r == 1 && sp != nullptr) sp->setApart (k, ! sp->isApart (k)); });
    }
    void updateTabs()
    {
        for (int i = 0; i < 3; ++i)
        {
            tabs[i].apart = isApart (i);
            tabs[i].setToggleState (! isApart (i) && i == page, juce::dontSendNotification);
            tabs[i].setTooltip (isApart (i) ? U ("És en una finestra a part: clic per portar-la al davant (clic dret: tornar-la aquí)")
                                            : U ("Clic dret: en una finestra a part"));
            tabs[i].repaint();
        }
    }
    // Les que són a part i on són (Session::settings: "pageWindow0".."pageWindow2"; "": aquí)
    void saveApart()
    {
        if (ses.isShot() || ses.settings == nullptr || ! restored) return;
        for (int k = 0; k < 3; ++k) ses.settings->setValue ("pageWindow" + juce::String (k), isApart (k) ? wins[k]->getWindowStateAsString() : juce::String());
        ses.settings->saveIfNeeded();
    }
    void restoreApart()
    {
        restored = true;
        if (ses.isShot() || ses.settings == nullptr) return;
        for (int k = 0; k < 3; ++k)
            if (const auto st = ses.settings->getValue ("pageWindow" + juce::String (k)); st.isNotEmpty()) setApart (k, true, st);
    }
    bool shown (int k) const { return isApart (k) || k == page; }

    void timerCallback() override
    {
        if (! restored && isShowing()) restoreApart();       // (un cop la finestra principal ja és a la pantalla: en engegar,
                                                             //  després de la pantalla de càrrega)
        if (pendingSync)
        {
            pendingSync = false;
            for (int k = 0; k < 3; ++k) if (shown (k)) pages[(size_t) k]->sync();
            mon.refresh(); repaint (0, 0, autoBtn.getX(), 34);
        }
        for (int k = 0; k < 3; ++k) if (shown (k)) pages[(size_t) k]->tick();
        mon.tick();
        lat.tick();
        recBtn.tick();
        autoBtn.tick();
        cueBar.tick();
    }

    Session& ses;
    m32ui::LookAndFeel laf;
    CpuMeter cpu;
    MonitorBar mon;
    LatencyBar lat { ses };
    RecButton recBtn { ses };
    AutoMixButton autoBtn { ses };
    CueBar cueBar { ses };
    juce::TooltipWindow tips { nullptr, 600 };                // (sense, cap setTooltip de l'app no sortia)
    std::map<std::string, std::unique_ptr<fxkit::ui::FxWindow>> fxWindows;
    Tab tabs[3];
    std::vector<std::unique_ptr<Page>> pages;
    std::unique_ptr<PageWindow> wins[3];                     // (després de pages: s'esborren abans)
    juce::KeyListener* keys = nullptr;
    int page = 0;                                            // la que es veu aquí (-1: cap, totes són a part)
    bool pendingSync = false, restored = false;
};

} // namespace

// ▲ / ▼, dibuixats (el text no hi cap): moure una fila dins d'una llista
struct ArrowBtn : public juce::Button
{
    explicit ArrowBtn (bool upwards) : juce::Button ({}), up (upwards) {}
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (juce::Colour (0xff2a2e34).brighter (isEnabled() && (over || down) ? 0.25f : 0.0f));
        g.fillRoundedRectangle (r, 3.0f);
        g.setColour (grid);
        g.drawRoundedRectangle (r, 3.0f, 1.0f);
        const auto a = r.withSizeKeepingCentre (9.0f, 6.0f);
        juce::Path p;
        if (up) p.addTriangle (a.getX(), a.getBottom(), a.getRight(), a.getBottom(), a.getCentreX(), a.getY());
        else    p.addTriangle (a.getX(), a.getY(), a.getRight(), a.getY(), a.getCentreX(), a.getBottom());
        g.setColour (isEnabled() ? m32ui::text : dimText.withAlpha (0.35f));
        g.fillPath (p);
    }
    bool up;
};

// La freqüència i el buffer de la targeta d'ara, en dos desplegables (s'apliquen en triar-los; buffer: mostres i ms)
// ============================================================================================================
// Canal -> Crea una llista de canals...: files (què i quants), en l'ordre que es crearan (▲ ▼), i CREA. Es creen totes
// alhora (un sol pas de desfer), cada una al final del seu grup (Model::addStrip: el model va per grups), així que dins de
// cada grup l'ordre és el de la llista (8 mono, 2 estèreo, 4 mono més). Recorda l'última llista.
// ============================================================================================================
class StripListDialog : public juce::Component
{
public:
    static constexpr int kWidth = 600, kRowH = 30, kMaxRows = 16, kMaxCount = 64;

    StripListDialog (Session& s, std::function<void()> created) : ses (s), onCreated (std::move (created))
    {
        title.setText (U ("Crea una llista de canals"), juce::dontSendNotification);
        title.setFont (font (15.0f, true));
        title.setColour (juce::Label::textColourId, text);
        addAndMakeVisible (title);
        help.setText (U ("Cada fila: què i quants. Es creen en aquest ordre (canvia'l amb ▲ ▼), cada una al final del seu grup "
                         "(canals, busos, matrius, mains). Els canals agafen les entrades físiques lliures següents."),
                      juce::dontSendNotification);
        help.setFont (font (11.0f));
        help.setColour (juce::Label::textColourId, dimText);
        help.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (help);
        addBtn.setButtonText (U ("+ FILA"));
        addBtn.setTooltip (U ("Una fila més al final (la mateixa mena que l'última)"));
        addBtn.onClick = [this] { if (! rows.empty() && (int) rows.size() < kMaxRows) { add (rows.back().type->getSelectedId() - 1, 1); relayout(); } };
        addAndMakeVisible (addBtn);
        createBtn.setButtonText (U ("CREA"));
        createBtn.setColour (juce::TextButton::buttonColourId, wingAccent.withAlpha (0.6f));
        createBtn.onClick = [this] { create(); };
        addAndMakeVisible (createBtn);
        cancelBtn.setButtonText (U ("CANCEL·LA"));
        cancelBtn.onClick = [this] { close(); };
        addAndMakeVisible (cancelBtn);
        info.setFont (font (11.0f));
        info.setColour (juce::Label::textColourId, text);
        addAndMakeVisible (info);
        // l'última llista ("tipus:quants,..."); la primera vegada, 8 canals mono
        for (const auto& item : juce::StringArray::fromTokens (ses.settings->getValue ("stripList", "0:8"), ",", {}))
            if (const int t = item.upToFirstOccurrenceOf (":", false, false).getIntValue(), n = item.fromFirstOccurrenceOf (":", false, false).getIntValue();
                t >= 0 && t < kTypes && n >= 1 && (int) rows.size() < kMaxRows)
                add (t, std::min (n, kMaxCount));
        if (rows.empty()) add (0, 8);
        relayout();
    }
    int idealHeight() const { return 10 + 22 + 34 + 6 + kRowH * (int) rows.size() + 4 + 28 + 10 + 18 + 10 + 30 + 10; }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (m32ui::panel);
        for (const auto& r : rows)
        {
            // el número de la fila i un punt del color del grup
            const auto b = r.type->getBounds();
            g.setColour (dimText); g.setFont (font (11.0f));
            g.drawText (juce::String (r.num) + ".", juce::Rectangle<int> (12, b.getY(), 22, b.getHeight()), juce::Justification::centredLeft);
            g.setColour (kindColour (kType (r.type->getSelectedId() - 1).kind));
            g.fillEllipse (juce::Rectangle<float> (34.0f, (float) b.getCentreY() - 4.0f, 8.0f, 8.0f));
        }
    }
    void resized() override
    {
        auto a = getLocalBounds().reduced (12, 10);
        title.setBounds (a.removeFromTop (22));
        help.setBounds (a.removeFromTop (34));
        a.removeFromTop (6);
        for (auto& r : rows)
        {
            auto line = a.removeFromTop (kRowH).reduced (0, 3);
            line.removeFromLeft (38);
            r.type->setBounds (line.removeFromLeft (170));
            line.removeFromLeft (6);
            r.count->setBounds (line.removeFromLeft (70));
            line.removeFromLeft (10);
            r.del->setBounds (line.removeFromRight (26));
            line.removeFromRight (4);
            r.down->setBounds (line.removeFromRight (26));
            r.up->setBounds (line.removeFromRight (26));
            line.removeFromRight (6);
            r.names->setBounds (line);
        }
        a.removeFromTop (4);
        addBtn.setBounds (a.removeFromTop (28).removeFromLeft (100).withTrimmedLeft (38).withWidth (100));
        a.removeFromTop (10);
        info.setBounds (a.removeFromTop (18));
        a.removeFromTop (10);
        auto b = a.removeFromTop (30);
        createBtn.setBounds (b.removeFromRight (120));
        b.removeFromRight (8);
        cancelBtn.setBounds (b.removeFromRight (120));
    }

private:
    // (el número de cada mena és el que es recorda a "stripList": les noves, al final; a la llista, en l'ordre de kShown)
    struct Type { const char* name; Kind kind; bool stereo; const char* mode; };
    static constexpr int kTypes = 7;
    static constexpr int kShown[kTypes] = { 0, 1, 5, 2, 6, 3, 4 };
    static const Type& kType (int t)
    {
        static const Type ts[kTypes] = { { "Canals mono", Kind::Channel, false, "" }, { "Canals estèreo", Kind::Channel, true, "" },
                                         { "Busos POST", Kind::Bus, true, "post" }, { "Matrius", Kind::Matrix, true, "" },
                                         { "Mains", Kind::Main, true, "" }, { "Busos PRE", Kind::Bus, true, "pre" },
                                         { "Subgrups", Kind::Bus, true, "sub" } };
        return ts[juce::jlimit (0, kTypes - 1, t)];
    }
    struct Row
    {
        int num = 0;
        std::unique_ptr<juce::ComboBox> type, count;
        std::unique_ptr<juce::Label> names;                 // els noms que tindran (CH 9 ... CH 16)
        std::unique_ptr<ArrowBtn> up, down;
        std::unique_ptr<juce::TextButton> del;
    };

    void add (int t, int n)
    {
        Row r;
        r.type = std::make_unique<juce::ComboBox>();
        for (int k : kShown) r.type->addItem (U (kType (k).name), k + 1);
        r.type->setSelectedId (t + 1, juce::dontSendNotification);
        r.count = std::make_unique<juce::ComboBox>();
        for (int k = 1; k <= kMaxCount; ++k) r.count->addItem (juce::String (k), k);
        r.count->setSelectedId (n, juce::dontSendNotification);
        r.type->onChange = r.count->onChange = [this] { refresh(); };
        r.names = std::make_unique<juce::Label>();
        r.names->setFont (font (11.0f));
        r.names->setColour (juce::Label::textColourId, dimText);
        r.up = std::make_unique<ArrowBtn> (true);
        r.up->setTooltip (U ("Puja-la: es crea abans"));
        r.down = std::make_unique<ArrowBtn> (false);
        r.down->setTooltip (U ("Baixa-la: es crea després"));
        r.del = std::make_unique<juce::TextButton> (U ("×"));
        r.del->setTooltip (U ("Treu la fila"));
        juce::Component* row = r.type.get();                // (la fila es troba per la seva combo: l'índex canvia en moure-la)
        r.up->onClick = [this, row] { move (row, -1); };
        r.down->onClick = [this, row] { move (row, +1); };
        // (el SafePointer, fet aquí: MSVC, dins una lambda que captura this, en una altra lambda pren this per la de fora)
        r.del->onClick = [sp = SafePointer<StripListDialog> (this), row] { juce::MessageManager::callAsync ([sp, row] { if (sp != nullptr) sp->remove (row); }); };
        for (juce::Component* c : { (juce::Component*) r.type.get(), (juce::Component*) r.count.get(), (juce::Component*) r.names.get(),
                                    (juce::Component*) r.up.get(), (juce::Component*) r.down.get(), (juce::Component*) r.del.get() })
            addAndMakeVisible (c);
        rows.push_back (std::move (r));
    }
    int indexOf (juce::Component* row) const { for (size_t k = 0; k < rows.size(); ++k) if (rows[k].type.get() == row) return (int) k; return -1; }
    void move (juce::Component* row, int by)
    {
        const int k = indexOf (row), j = k + by;
        if (k < 0 || j < 0 || j >= (int) rows.size()) return;
        std::swap (rows[(size_t) k], rows[(size_t) j]);
        relayout();
    }
    void remove (juce::Component* row)
    {
        const int k = indexOf (row);
        if (k < 0 || rows.size() <= 1) return;
        rows.erase (rows.begin() + k);                      // (els components de la fila s'esborren amb ella)
        relayout();
    }
    // La mida del diàleg (segons les files) i els textos
    void relayout()
    {
        if (auto* w = findParentComponentOfClass<juce::DialogWindow>()) w->setSize (w->getWidth(), idealHeight() + w->getHeight() - getHeight());
        else setSize (getWidth() > 0 ? getWidth() : kWidth, idealHeight());
        resized();
        refresh();
    }
    // Els noms que tindrà cada fila (com Model::addStrip: el prefix i el número següent del seu grup), ▲ ▼ × i el total
    void refresh()
    {
        static const char* prefix[] = { "CH", "BUS", "MTX", "MAIN" };
        int next[4] = { 1, 1, 1, 1 }, total = 0;
        for (int id : ses.model.stripIds()) ++next[(int) ses.model.kind (id)];
        for (size_t k = 0; k < rows.size(); ++k)
        {
            Row& r = rows[k];
            r.num = (int) k + 1;
            const auto& t = kType (r.type->getSelectedId() - 1);
            const int n = r.count->getSelectedId(), first = next[(int) t.kind];
            next[(int) t.kind] += n;
            total += n;
            const juce::String p = prefix[(int) t.kind];
            r.names->setText (n == 1 ? p + " " + juce::String (first) : p + " " + juce::String (first) + U (" … ") + p + " " + juce::String (first + n - 1),
                              juce::dontSendNotification);
            r.up->setEnabled (k > 0);
            r.down->setEnabled (k + 1 < rows.size());
            r.del->setEnabled (rows.size() > 1);
        }
        addBtn.setEnabled ((int) rows.size() < kMaxRows);
        info.setText (U ("Es crearan ") + juce::String (total) + (total == 1 ? U (" tira.") : U (" tires.")), juce::dontSendNotification);
        repaint();
    }
    void create()
    {
        juce::StringArray saved;
        for (const auto& r : rows)
        {
            const int t = r.type->getSelectedId() - 1, n = r.count->getSelectedId();
            saved.add (juce::String (t) + ":" + juce::String (n));
            const Type& ty = kType (t);
            for (int i = 0; i < n; ++i)
                ses.selected = ty.kind == Kind::Bus ? ses.model.addBus (ty.mode, ty.stereo) : ses.model.addStrip (ty.kind, ty.stereo);
        }
        ses.settings->setValue ("stripList", saved.joinIntoString (","));
        ses.changed();
        if (onCreated) onCreated();
        close();
    }
    void close() { if (auto* dw = findParentComponentOfClass<juce::DialogWindow>()) dw->exitModalState (0); }

    Session& ses;
    std::function<void()> onCreated;
    juce::Label title, help, info;
    std::vector<Row> rows;
    juce::TextButton addBtn, createBtn, cancelBtn;
};


// ============================================================================================================
// L'aplicació: finestra i menús
// ============================================================================================================
// ============================================================================================================
// La pantalla de càrrega: en engegar (mentre s'obre la targeta i els plugins del xou) i en obrir un xou. Una finestra
// sense vores, al davant i modal (mentrestant no es pot tocar res). Si no troba el motor, al cap d'una estona hi surten
// els que es poden triar (setChoices): aquest Mac, els de la xarxa i una adreça.
// ============================================================================================================
class LoadingScreen : public juce::Component, private juce::Timer
{
public:
    struct Choice { juce::String label, host; int port; bool now; };     // (now: el que s'està provant)

    LoadingScreen()
    {
        setLookAndFeel (&laf);
        icon = juce::ImageCache::getFromMemory (BinaryData::icona_png, BinaryData::icona_pngSize);
        setOpaque (false);
        setSize (kW, kH);
        setAlwaysOnTop (true);
        hostEd.setTextToShowWhenEmpty (U ("una adreça (IP o nom)"), dimText);
        portEd.setTextToShowWhenEmpty (U ("port"), dimText);
        portEd.setInputRestrictions (5, "0123456789");
        for (auto* e : { &hostEd, &portEd }) { e->setFont (font (13.0f)); e->onReturnKey = [this] { typed(); }; addChildComponent (*e); }
        goBtn.setButtonText (U ("CONNECTA"));
        goBtn.onClick = [this] { typed(); };
        addChildComponent (goBtn);
    }
    ~LoadingScreen() override { if (isCurrentlyModal()) exitModalState (0); setLookAndFeel (nullptr); }
    // centrada a sobre de la finestra (o de la pantalla, si no se'n veu cap)
    void show (const juce::Component* over)
    {
        if (! isOnDesktop()) addToDesktop (juce::ComponentPeer::windowHasDropShadow);
        if (over != nullptr && over->isShowing()) setCentrePosition (over->getScreenBounds().getCentre());
        else centreWithSize (getWidth(), getHeight());
        setVisible (true);
        toFront (false);
        if (! isCurrentlyModal()) enterModalState (false);
        startTimerHz (30);
    }
    // progress: 0..1, o < 0 si no se sap (una franja que va i ve)
    void set (const juce::String& title, const juce::String& status, const juce::String& detail, double progress)
    {
        if (title == t && status == st && detail == dt && progress == pr) return;
        t = title; st = status; dt = detail; pr = progress;
        repaint();
    }
    // Sense motor: un botó per a cada un que es pot triar i, a sota, una adreça a mà (host i port: els d'ara, per
    // corregir-los). pick: l'adreça i el port triats. (Es pot cridar sovint: només es refà si la llista canvia, i el
    // que s'escriu no es toca.)
    void setChoices (const std::vector<Choice>& list, const juce::String& host, int port, std::function<void (const juce::String&, int)> pick)
    {
        onPick = std::move (pick);
        juce::String sig;
        for (const auto& c : list) sig << c.label << "|" << c.host << ":" << c.port << (c.now ? "*" : "") << "\n";
        if (choosing && sig == choiceSig) return;
        choiceSig = sig;
        if (! choosing)
        {
            hostEd.setText (host, false);
            portEd.setText (juce::String (port), false);
        }
        choosing = true;
        buttons.clear();
        for (const auto& c : list)
        {
            if ((int) buttons.size() >= kMaxChoices) break;
            auto b = std::make_unique<juce::TextButton> (c.label + (c.now ? U ("   ·   ho estic provant") : juce::String()));
            b->setColour (juce::TextButton::buttonColourId, c.now ? panel : wingAccent.withAlpha (0.28f));
            b->setColour (juce::TextButton::textColourOffId, c.now ? dimText : text);
            b->setTooltip (c.host + ":" + juce::String (c.port));
            b->onClick = [this, h = c.host, pt = c.port] { picked (h, pt); };
            addAndMakeVisible (*b);
            buttons.push_back (std::move (b));
        }
        for (auto* c : std::initializer_list<juce::Component*> { &hostEd, &portEd, &goBtn }) c->setVisible (true);
        resize (kChooseTop + (int) buttons.size() * kRowH + kRowH + 14 + 22);
    }
    void clearChoices()
    {
        if (! choosing) return;
        choosing = false;
        choiceSig.clear();
        buttons.clear();
        for (auto* c : std::initializer_list<juce::Component*> { &hostEd, &portEd, &goBtn }) c->setVisible (false);
        resize (kH);
    }
    bool isChoosing() const { return choosing; }

    void resized() override
    {
        if (! choosing) return;
        auto r = juce::Rectangle<int> (kX, kChooseTop, getWidth() - kX - 32, getHeight() - kChooseTop);
        for (auto& b : buttons) { b->setBounds (r.removeFromTop (kRowH).withTrimmedBottom (4)); }
        r.removeFromTop (14);
        auto row = r.removeFromTop (kRowH).withTrimmedBottom (4);
        goBtn.setBounds (row.removeFromRight (96));
        row.removeFromRight (6);
        portEd.setBounds (row.removeFromRight (64));
        row.removeFromRight (6);
        hostEd.setBounds (row);
    }

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (bg); g.fillRoundedRectangle (r, 14.0f);
        g.setColour (panelEdge); g.drawRoundedRectangle (r, 14.0f, 1.0f);
        g.drawImage (icon, juce::Rectangle<float> (24.0f, 28.0f, 184.0f, 184.0f), juce::RectanglePlacement::centred);

        const int x = kX, w = getWidth() - x - 32;
        g.setColour (wingAccent); g.setFont (font (24.0f, true));
        g.drawText ("CONSOLE LAB MIXER", x, 38, w, 30, juce::Justification::centredLeft);
        g.setColour (dimText); g.setFont (font (11.0f));
        g.drawText (U ("versió ") + JUCE_APPLICATION_VERSION_STRING, x, 66, w, 16, juce::Justification::centredLeft);
        g.setColour (text); g.setFont (font (16.0f, true));
        g.drawFittedText (t, x, 98, w, 22, juce::Justification::centredLeft, 1);
        g.setColour (dimText); g.setFont (font (12.0f));
        g.drawFittedText (st, x, choosing ? 124 : 132, w, 18, juce::Justification::centredLeft, 1);

        const auto bar = barArea();
        g.setColour (graphBg); g.fillRoundedRectangle (bar, bar.getHeight() * 0.5f);
        g.setColour (wingAccent);
        if (pr >= 0.0) g.fillRoundedRectangle (bar.withWidth (std::max (6.0f, bar.getWidth() * (float) std::min (1.0, pr))), 3.0f);
        else
        {
            const float seg = bar.getWidth() * 0.25f, pos = (float) (0.5 - 0.5 * std::cos (phase)) * (bar.getWidth() - seg);
            g.fillRoundedRectangle (bar.withX (bar.getX() + pos).withWidth (seg), bar.getHeight() * 0.5f);
        }
        g.setColour (dimText); g.setFont (font (11.0f));
        g.drawFittedText (dt, x, choosing ? 156 : 172, w, 18, juce::Justification::centredLeft, 1);
    }

private:
    static constexpr int kW = 600, kH = 240, kX = 226, kChooseTop = 182, kRowH = 30, kMaxChoices = 8;
    juce::Rectangle<float> barArea() const
    {
        return choosing ? juce::Rectangle<float> ((float) kX, 148.0f, (float) (getWidth() - kX - 32), 4.0f)
                        : juce::Rectangle<float> ((float) kX, 158.0f, (float) (getWidth() - kX - 32), 6.0f);
    }
    void timerCallback() override { if (pr < 0.0) { phase += 0.12; repaint (barArea().toNearestInt().expanded (1)); } }
    // (la mida nova, amb el mateix centre)
    void resize (int h)
    {
        if (h == getHeight()) { resized(); repaint(); return; }
        const auto c = getBounds().getCentre();
        setSize (kW, h);
        if (isOnDesktop()) setCentrePosition (c);
        repaint();
    }
    void typed()
    {
        const auto h = hostEd.getText().trim();
        const int pt = portEd.getText().getIntValue();
        if (h.isNotEmpty()) picked (h, pt > 0 ? pt : clink::kPort);
    }
    // (després: triar-ne un refà els botons, i el clic ve d'un d'ells)
    void picked (const juce::String& h, int pt)
    {
        juce::MessageManager::callAsync ([sp = SafePointer<LoadingScreen> (this), h, pt] { if (sp != nullptr && sp->onPick) sp->onPick (h, pt); });
    }

    m32ui::LookAndFeel laf;
    juce::Image icon;
    juce::String t, st, dt;
    double pr = -1.0, phase = 0.0;
    bool choosing = false;
    juce::String choiceSig;
    std::vector<std::unique_ptr<juce::TextButton>> buttons;
    juce::TextEditor hostEd, portEd;
    juce::TextButton goBtn;
    std::function<void (const juce::String&, int)> onPick;
};

// Un motor dins d'aquesta app, per a les captures i les proves: el motor (sense targeta), el seu servidor (en un port
// lliure, sense anunciar-se) i un control connectat per TCP. Són al mateix fil: mentre el control espera, el fa córrer.
struct LocalMotor
{
    motor::Session motor { true };
    std::unique_ptr<motor::Server> serverPtr = std::make_unique<motor::Server> (motor, "prova", 0, false);
    motor::Server& server = *serverPtr;
    Session ses { true };
    bool ok = false;
    LocalMotor() { ok = server.listening() && ses.connectNow ("127.0.0.1", server.port(), [this] { if (serverPtr != nullptr) serverPtr->pump(); }); }
    // Tot el que és en camí, d'anada i tornada (una ordre que no fa res: la resposta arriba després de tot)
    void sync() { ses.call ("ping"); }
    // El pla nou al motor (els mesuradors, la latència), i l'estat que en surt
    void publish() { sync(); motor.publishNow(); sync(); }
};

class MixerApp : public juce::JUCEApplication, public juce::MenuBarModel
{
public:
    const juce::String getApplicationName() override    { return "Console Lab Mixer"; }
    const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
    // (les captures i les proves poden córrer amb el control obert: porten el seu motor i no desen res)
    bool moreThanOneInstanceAllowed() override
    {
        const auto p = getCommandLineParameters();
        return p.contains ("--shot") || p.contains ("--template-test") || p.contains ("--link-test") || p.contains ("--view-test") || p.contains ("--front-test")
            || p.contains ("--connect-test");
    }

    void initialise (const juce::String& cmd) override
    {
       #if JUCE_WINDOWS
        winAppStart();                                      // (el monitor sona per ASIO: Windows no sap que sona)
       #endif
        // --shot carpeta: captures de la finestra (per revisar el disseny) i surt
        const auto args = juce::StringArray::fromTokens (cmd, true);
        const int k = args.indexOf ("--shot");
        if (k >= 0) { shots (juce::File::getCurrentWorkingDirectory().getChildFile (args[k + 1].unquoted())); quit(); return; }
        // --template-test: les plantilles (en una carpeta temporal): desar-ne una no toca el xou, el xou nou que en surt no
        // té fitxer (Desa no la trepitja), i "Obre..." d'una plantilla fa el mateix
        if (args.contains ("--template-test")) { setApplicationReturnValue (templateTest() ? 0 : 1); quit(); return; }
        // --link-test: un motor i dos controls (aquí mateix, per TCP): el que fa un arriba a l'altre, les ordres, els
        // mesuradors i l'estat
        if (args.contains ("--link-test")) { linkTest(); return; }
        // --front-test: les finestres del motor d'aquest Mac, al davant (cal engegar-lo amb open, perquè sigui l'app activa)
        if (args.contains ("--front-test")) { frontTest(); return; }
        // --connect-test adreça [port]: es connecta a un motor com el control (sense desar res) i diu si ho aconsegueix o
        // per què no (cal engegar-lo amb open: el permís de Xarxa local del Mac és el de l'app, no el del terminal)
        if (const int ct = args.indexOf ("--connect-test"); ct >= 0)
        {
            connectTest (args[ct + 1].unquoted(), args[ct + 2].isNotEmpty() && ! args[ct + 2].startsWith ("--") ? args[ct + 2].getIntValue() : clink::kPort);
            return;
        }
        // --view-test [carpeta]: la finestra d'un plugin compartida per la xarxa (com si el motor fos en un altre
        // ordinador); amb una carpeta, hi desa el que veu el control (mirall_plugin.png)
        if (const int vt = args.indexOf ("--view-test"); vt >= 0)
        {
            viewTest (args[vt + 1].isEmpty() || args[vt + 1].startsWith ("--") ? juce::File() : juce::File::getCurrentWorkingDirectory().getChildFile (args[vt + 1].unquoted()));
            return;
        }
        // (les proves del motor: --plugin-selftest, --record-test, --scene-test... són a l'app del motor)
        // la pantalla de càrrega primer; la finestra es veu quan el motor ha enviat el xou
        starting = true;
        loadingSince = juce::Time::getMillisecondCounterHiRes();
        loading = std::make_unique<LoadingScreen>();
        loading->set (U ("Console Lab Mixer"), U ("Connectant amb el motor..."), {}, -1.0);
        loading->show (nullptr);
        juce::Timer::callAfterDelay (60, [this] { startSession(); });
    }
    void startSession()
    {
        ses = std::make_unique<Session>();
        waitTimer.f = [this] { updateWaiting(); };
        ses->openScenes = [this] { openScenes(); };
        ses->onLoad = [this] { updateLoading(); };
        ses->onConnection = [this] { connectionChanged(); };
        ses->discover (true);                                               // (els motors de la xarxa, per al menú)
        window = std::make_unique<Window> (*ses, false);                    // (es veu quan el xou és a punt)
        // les dreceres de teclat (⌘N, ⌘O, ⌘S, ⇧⌘S, ⇧⌘C, ⇧⌘V): ordres de l'app, als menús i a la finestra
        commands.registerAllCommandsForTarget (this);
        window->addKeyListener (commands.getKeyMappings());
        if (auto* v = view()) v->setKeys (commands.getKeyMappings());
        setApplicationCommandManagerToWatch (&commands);
       #if JUCE_MAC
        juce::MenuBarModel::setMacMainMenu (this);
       #else
        window->setMenuBar (this);
       #endif
        ses->connectToLast();
    }
    // La connexió amb el motor ha canviat: connectat, la finestra (i la càrrega dels plugins); si no, la pantalla d'espera
    void connectionChanged()
    {
        if (ses == nullptr) return;
        menuItemsChanged();
        if (window != nullptr) window->setName (U ("Console Lab Mixer") + (ses->connected() ? U ("  ·  motor: ") + ses->motorName() : juce::String()));
        if (ses->connected())
        {
            waitTimer.stopTimer();
            if (loading != nullptr) loading->clearChoices();
            updateLoading (true);
            return;
        }
        ++loadingGen;
        if (loading == nullptr) { loading = std::make_unique<LoadingScreen>(); loadingSince = juce::Time::getMillisecondCounterHiRes(); }
        updateWaiting();
        if (! loading->isShowing()) loading->show (window != nullptr && window->isVisible() ? window.get() : nullptr);
        if (! waitTimer.isTimerRunning()) waitTimer.startTimer (500);
    }
    // Sense motor: la pantalla d'espera. Al cap d'una estona (kWaitMs; el d'aquest Mac, que pot estar engegant-se, més),
    // hi surten els motors que es poden triar. Mentrestant, el d'ara es continua provant: si arriba, s'hi connecta.
    static constexpr double kWaitMs = 10000.0, kWaitLocalMs = 20000.0;
    void updateWaiting()
    {
        if (ses == nullptr || ses->connected() || loading == nullptr) { waitTimer.stopTimer(); return; }
        Session& s = *ses;
        const bool local = s.isLocalMotor();
        if (s.tryingMs() < (local ? kWaitLocalMs : kWaitMs))
        {
            loading->clearChoices();
            loading->set (starting ? U ("Console Lab Mixer") : U ("Sense motor"),
                          local ? U ("Esperant el motor d'aquest Mac...") : U ("Connectant amb el motor de ") + s.host() + "...",
                          s.lastError.isNotEmpty() ? s.lastError : juce::String(), -1.0);
            return;
        }
        std::vector<LoadingScreen::Choice> list;
        list.push_back ({ U ("Aquest Mac"), "127.0.0.1", clink::kPort, local });
        for (const auto& f : s.found())
            list.push_back ({ f.name + U ("   —   ") + f.host, f.host, f.port, ! local && f.host == s.host() && f.port == s.port() });
        loading->set (local ? U ("No trobo el motor d'aquest Mac") : U ("No trobo el motor de ") + s.host(),
                      s.lastError.isNotEmpty() ? s.lastError : U ("El motor no respon"),
                      U ("Ho continuo provant. O tria'n un altre:"), -1.0);
        loading->setChoices (list, local ? juce::String() : s.host(), s.port(), [this] (const juce::String& h, int pt)
        {
            if (ses == nullptr) return;
            const bool here = h == "127.0.0.1" || h == "localhost";
            ses->autoLaunch = here;                                         // (aquest Mac: si no hi és, l'engega)
            ses->connectTo (h, pt);
            updateWaiting();
        });
    }
    void shutdown() override
    {
        waitTimer.stopTimer();
        loading = nullptr;
       #if JUCE_MAC
        juce::MenuBarModel::setMacMainMenu (nullptr);
       #endif
        setApplicationCommandManagerToWatch (nullptr);          // (abans que s'esborri commands)
        if (window != nullptr) window->removeKeyListener (commands.getKeyMappings());
        scenesWindow = nullptr;
        window = nullptr;
        ses = nullptr;
    }
    void systemRequestedQuit() override { quit(); }

    // ---- Les ordres amb drecera de teclat ----------------------------------------------------------------
    enum Cmd { cmdNew = 0x2001, cmdOpen, cmdSave, cmdSaveAs, cmdCopyStrip, cmdPasteStrip, cmdUndo, cmdRedo, cmdRecord, cmdScenes, cmdGo, cmdBack };
    void getAllCommands (juce::Array<juce::CommandID>& c) override
    {
        juce::JUCEApplication::getAllCommands (c);                        // (Surt: ⌘Q)
        c.addArray ({ cmdNew, cmdOpen, cmdSave, cmdSaveAs, cmdCopyStrip, cmdPasteStrip, cmdUndo, cmdRedo, cmdRecord, cmdScenes, cmdGo, cmdBack });
    }
    void getCommandInfo (juce::CommandID id, juce::ApplicationCommandInfo& info) override
    {
        const auto cmd = juce::ModifierKeys::commandModifier, shift = juce::ModifierKeys::shiftModifier;
        switch (id)
        {
            case cmdNew:    info.setInfo (U ("Xou nou"), {}, "Arxiu", 0); info.addDefaultKeypress ('n', cmd); break;
            case cmdScenes: info.setInfo (U ("Escenes..."), {}, "Escenes", 0); info.addDefaultKeypress ('e', cmd); break;
            case cmdGo:
                info.setInfo (U ("GO: la part següent"), {}, "Escenes", 0);
                info.setActive (ses != nullptr && mixer::scenes::count (ses->model) > 0);
                info.addDefaultKeypress ('g', cmd);
                break;
            case cmdBack:
                info.setInfo (U ("La part d'abans"), {}, "Escenes", 0);
                info.setActive (ses != nullptr && ses->cueSong >= 0);
                info.addDefaultKeypress ('g', cmd | shift);
                break;
            case cmdOpen:   info.setInfo (U ("Obre..."), {}, "Arxiu", 0); info.addDefaultKeypress ('o', cmd); break;
            case cmdSave:   info.setInfo ("Desa", {}, "Arxiu", 0); info.addDefaultKeypress ('s', cmd); break;
            case cmdSaveAs: info.setInfo ("Desa com a...", {}, "Arxiu", 0); info.addDefaultKeypress ('s', cmd | shift); break;
            case cmdRecord:
                info.setInfo (ses != nullptr && ses->recording ? U ("Para de gravar") : U ("Grava"), {}, "Arxiu", 0);
                info.addDefaultKeypress ('r', cmd);
                break;
            case cmdUndo:
                info.setInfo (U ("Desfés"), {}, "Edita", 0);
                info.setActive (ses != nullptr && ses->canUndo());
                info.addDefaultKeypress ('z', cmd);
                break;
            case cmdRedo:
                info.setInfo (U ("Refés"), {}, "Edita", 0);
                info.setActive (ses != nullptr && ses->canRedo());
                info.addDefaultKeypress ('z', cmd | shift);
                break;
            case cmdCopyStrip:
                info.setInfo (U ("Copia la tira oberta"), {}, "Canal", 0);
                info.setActive (ses != nullptr && ses->model.strip (ses->selected) != nullptr);
                info.addDefaultKeypress ('c', cmd | shift);
                break;
            case cmdPasteStrip:
                info.setInfo (U ("Enganxa la tira copiada..."), {}, "Canal", 0);
                info.addDefaultKeypress ('v', cmd | shift);
                break;
            default: juce::JUCEApplication::getCommandInfo (id, info); break;
        }
    }
    bool perform (const InvocationInfo& info) override
    {
        if (ses == nullptr) return juce::JUCEApplication::perform (info);
        switch (info.commandID)
        {
            case cmdNew:        menuItemSelected (1, 0); return true;
            case cmdOpen:       menuItemSelected (2, 0); return true;
            case cmdSave:       menuItemSelected (3, 0); return true;
            case cmdSaveAs:     menuItemSelected (4, 0); return true;
            case cmdRecord:
                if (ses->recording) ses->stopRecording();
                else if (const auto e = ses->startRecording(); e.isNotEmpty()) juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, U ("Gravar"), e);
                commands.commandStatusChanged();
                return true;
            case cmdUndo:       ses->undo(); return true;
            case cmdScenes:     openScenes(); return true;
            case cmdGo:         ses->go(); return true;
            case cmdBack:       ses->back(); return true;
            case cmdRedo:       ses->redo(); return true;
            case cmdCopyStrip:  copyStripToClipboard (*ses, ses->selected); return true;
            case cmdPasteStrip: pasteStripDialog (*ses); return true;
            default:            return juce::JUCEApplication::perform (info);
        }
    }

    juce::StringArray getMenuBarNames() override { return { "Arxiu", "Edita", U ("Visualització"), "Canal", "Escenes", "Motor" }; }
    juce::PopupMenu getMenuForIndex (int idx, const juce::String&) override
    {
        juce::PopupMenu m;
        if (idx == 0)
        {
            m.addCommandItem (&commands, cmdNew);
            {
                // les plantilles: cadascuna fa un xou nou (sense fitxer)
                juce::PopupMenu tpl;
                const auto list = ses->templates();
                for (int k = 0; k < std::min (list.size(), kTemplateMax); ++k) tpl.addItem (300 + k, list[k].getFileNameWithoutExtension());
                if (list.isEmpty()) tpl.addItem (297, U ("(cap: Arxiu → Desa com a plantilla...)"), false);
                tpl.addSeparator();
                tpl.addItem (298, U ("Mostra la carpeta de les plantilles"));
                m.addSubMenu (U ("Xou nou des d'una plantilla"), tpl);
            }
            m.addCommandItem (&commands, cmdOpen);
            {
                // els últims xous (els que ja no hi són surten apagats)
                juce::PopupMenu rec;
                const auto list = ses->recentShows();
                for (int k = 0; k < list.size(); ++k)
                {
                    const juce::File f (list[k]);
                    rec.addItem (200 + k, f.getFileNameWithoutExtension() + U ("   —   ") + f.getParentDirectory().getFullPathName().replace (
                                     juce::File::getSpecialLocation (juce::File::userHomeDirectory).getFullPathName(), "~"),
                                 f.existsAsFile(), f == ses->currentFile);
                }
                if (! list.isEmpty()) rec.addSeparator();
                rec.addItem (199, U ("Esborra la llista"), ! list.isEmpty());
                m.addSubMenu (U ("Obre'n un de recent"), rec, ! list.isEmpty());
            }
            m.addSeparator();
            m.addCommandItem (&commands, cmdSave);                   // (sense fitxer: com "Desa com a...")
            m.addCommandItem (&commands, cmdSaveAs);
            m.addItem (6, U ("Desa com a plantilla..."));
            m.addSeparator();
            m.addCommandItem (&commands, cmdRecord);
            m.addItem (5, U ("Gravació..."));
        }
        else if (idx == 1)
        {
            m.addCommandItem (&commands, cmdUndo);
            m.addCommandItem (&commands, cmdRedo);
        }
        else if (idx == 2)
        {
            // les pàgines, cadascuna en una finestra a part (o a la principal)
            for (int k = 0; k < 3; ++k)
                m.addItem (50 + k, juce::String (MixerView::kNames[k]) + U (" en una finestra a part"), view() != nullptr, view() != nullptr && view()->isApart (k));
            m.addSeparator();
            m.addItem (53, U ("Sense gràfics (controls més grans)"), true, ses->noGraphs());
        }
        else if (idx == 3)
        {
            m.addItem (10, "Afegeix un canal mono");
            m.addItem (11, U ("Afegeix un canal estèreo"));
            m.addItem (12, U ("Afegeix un bus PRE"));
            m.addItem (19, U ("Afegeix un bus POST"));
            m.addItem (25, U ("Afegeix un subgrup"));
            m.addItem (13, "Afegeix una matriu");
            m.addItem (14, "Afegeix un main");
            m.addItem (18, U ("Crea una llista de canals..."));
            m.addItem (26, U ("Reconeix les entrades..."), ses->connected());
            m.addItem (27, U ("Processa els canals..."), ses->connected());
            m.addItem (28, U ("Prioritats de la mescla..."));
            m.addSeparator();
            m.addItem (15, "Esborra el canal obert", ses->model.strip (ses->selected) != nullptr);
            m.addSeparator();
            m.addCommandItem (&commands, cmdCopyStrip);
            m.addCommandItem (&commands, cmdPasteStrip);
            m.addSeparator();
            m.addItem (17, U ("Gangs..."));
            m.addSeparator();
            m.addItem (16, "Treu tots els solos", ses->model.anySolo());
        }
        else if (idx == 4)
        {
            m.addCommandItem (&commands, cmdScenes);
            m.addSeparator();
            m.addCommandItem (&commands, cmdGo);
            m.addCommandItem (&commands, cmdBack);
            m.addSeparator();
            m.addItem (40, U ("Escena nova (amb la taula d'ara)"));
            m.addItem (41, U ("Part nova a l'escena d'ara (amb la taula d'ara)"), ses->cueSong >= 0);
            m.addItem (42, U ("Desa la taula a la part d'ara") + (mixer::scenes::valid (ses->model, ses->cueSong, ses->cueSub)
                                                                    ? U (" (") + juce::String (ses->cueSong + 1) + "." + juce::String (ses->cueSub + 1) + ")" : juce::String()),
                       mixer::scenes::valid (ses->model, ses->cueSong, ses->cueSub));
            m.addSeparator();
            m.addItem (43, U ("Segueix el timecode"), true, ses->tcFollow());
            m.addItem (44, U ("MIDI i timecode..."));
        }
        else if (idx == 5)
        {
            // el motor: on és, les seves finestres (s'obren a la seva pantalla), els fils, i connectar-se a un altre
            m.addSectionHeader (ses->connected() ? U ("Motor: ") + ses->motorName() + (ses->isLocalMotor() ? U (" (aquest Mac)") : U (" (") + ses->host() + ")")
                                                 : U ("Sense motor (") + ses->host() + ")");
            if (ses->connected() && ses->controlsConnected > 1) m.addItem (29, juce::String (ses->controlsConnected) + U (" controls connectats"), false);
            m.addItem (23, U ("Mostra la finestra del motor"), ses->connected());
            m.addItem (20, U ("Targetes de so..."), ses->connected());
            m.addItem (22, U ("Cerca plugins..."), ses->connected());
            m.addItem (21, U ("Llista de plugins..."), ses->connected());
            juce::PopupMenu th;
            const int set = ses->threadSetting();
            th.addItem (30, U ("Automàtic (segons la feina: ara ") + juce::String (ses->activeThreads()) + ")", true, set < 0);
            th.addItem (31, U ("Cap (tot al fil de la targeta)"), true, set == 0);
            for (int n : { 1, 2, 4, 6, 8 })
                if (n <= ses->maxThreads()) th.addItem (31 + n, juce::String (n), true, set == n);
            m.addSubMenu (U ("Fils de càlcul"), th, ses->connected());
            m.addSeparator();
            juce::PopupMenu to;
            to.addItem (60, U ("Aquest Mac"), true, ses->isLocalMotor());
            found = ses->found();
            if (! found.empty()) to.addSeparator();
            for (int k = 0; k < (int) found.size() && k < 30; ++k)
                to.addItem (61 + k, found[(size_t) k].name + U ("   —   ") + found[(size_t) k].host, true,
                            found[(size_t) k].host == ses->host() && found[(size_t) k].port == ses->port());
            if (found.empty()) to.addItem (58, U ("(no se'n veu cap altre a la xarxa)"), false);
            to.addSeparator();
            to.addItem (59, U ("Una adreça..."));
            m.addSubMenu (U ("Connecta't a un altre motor"), to);
            m.addSeparator();
            m.addItem (24, U ("Tanca el motor..."), ses->connected());
        }
        return m;
    }
    void menuItemSelected (int id, int) override
    {
        Session& s = *ses;
        if (id >= 200 && id < 200 + Session::kRecentMax)
        {
            const juce::File f (s.recentShows()[id - 200]);
            if (f.existsAsFile()) askToSave ([this, f] { ses->open (f); });
            return;
        }
        if (id >= 61 && id < 61 + (int) found.size())
        {
            const auto f = found[(size_t) (id - 61)];
            s.autoLaunch = false;
            s.connectTo (f.host, f.port);
            return;
        }
        if (id >= 300 && id < 300 + kTemplateMax)
        {
            const juce::File f = s.templates()[id - 300];
            if (f.existsAsFile()) askToSave ([this, f] { ses->openTemplate (f); });
            return;
        }
        switch (id)
        {
            case 298: s.templatesDir().createDirectory(); s.templatesDir().startAsProcess(); break;
            case 6: saveTemplateDialog(); break;
            case 50: case 51: case 52: if (auto* v = view()) v->setApart (id - 50, ! v->isApart (id - 50)); break;
            case 53: s.setNoGraphs (! s.noGraphs()); break;
            case 1: askToSave ([this] { ses->newScene(); }); break;
            case 2:
                chooser = std::make_unique<juce::FileChooser> (U ("Obre un xou"), s.currentFile.existsAsFile() ? s.currentFile.getParentDirectory() : juce::File(), "*.clmix;*.json;*.clmtpl");
                chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                      [this] (const juce::FileChooser& fc)
                                      {
                                          const auto f = fc.getResult();
                                          if (f.existsAsFile()) askToSave ([this, f] { ses->open (f); });
                                      });
                break;
            case 3: if (s.currentFile.existsAsFile()) s.saveTo (s.currentFile); else saveAs(); break;   // (xou nou o fitxer esborrat)
            case 199: s.clearRecent(); break;
            case 4: saveAs(); break;
            case 5: openRecordDialog (s); break;
            case 10: s.selected = s.model.addStrip (Kind::Channel, false); revealNew(); s.changed(); break;
            case 11: s.selected = s.model.addStrip (Kind::Channel, true); revealNew(); s.changed(); break;
            case 12: s.selected = s.model.addBus ("pre"); revealNew(); s.changed(); break;
            case 19: s.selected = s.model.addBus ("post"); revealNew(); s.changed(); break;
            case 25: s.selected = s.model.addBus ("sub"); revealNew(); s.changed(); break;
            case 13: s.selected = s.model.addStrip (Kind::Matrix, true); revealNew(); s.changed(); break;
            case 14: s.selected = s.model.addStrip (Kind::Main, true); revealNew(); s.changed(); break;
            case 15: s.model.removeStrip (s.selected); s.selected = -1; s.changed(); break;
            case 16: s.model.clearSolo(); s.changed(); break;
            case 17: gangsDialog (s, std::max (0, s.model.gangOf (s.selected))); break;
            case 26: openReconDialog (s, ReconPanel::Names); break;
            case 27: openReconDialog (s, ReconPanel::Process); break;
            case 28: openMixPrioDialog (s); break;
            case 18:
            {
                auto* d = new StripListDialog (s, [this] { revealNew(); });
                d->setSize (StripListDialog::kWidth, d->idealHeight());
                juce::DialogWindow::LaunchOptions o;
                o.content.setOwned (d);
                o.dialogTitle = U ("Crea una llista de canals");
                o.dialogBackgroundColour = m32ui::panel;
                o.escapeKeyTriggersCloseButton = true;
                o.useNativeTitleBar = true;
                o.resizable = false;
                o.launchAsync();
                break;
            }
            case 40: s.addSong(); break;
            case 41: s.addPart (s.cueSong, s.cueSub >= 0 ? s.cueSub : mixer::scenes::subCount (s.model, s.cueSong) - 1); break;
            case 42: s.storeCue (s.cueSong, s.cueSub); break;
            case 43: s.setTcFollow (! s.tcFollow()); break;
            case 44: openScenes (2); break;
            case 30: s.setThreadSetting (-1); break;
            case 31: case 32: case 33: case 35: case 37: case 39: s.setThreadSetting (id - 31); break;
            // les finestres del motor (a la pantalla del motor)
            case 20: s.showMotorPanel ("audio"); break;
            case 21: s.showMotorPanel ("pluginList"); break;
            case 22: s.showMotorPanel ("plugins"); break;
            case 23: s.showMotorPanel ("window"); break;
            case 24:
                juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, U ("Tanca el motor"),
                                                    U ("El so s'aturarà (per a tots els controls connectats). El xou es queda desat al motor i, quan torni a engegar, hi serà."),
                                                    U ("Tanca'l"), U ("Cancel·la"), nullptr,
                                                    juce::ModalCallbackFunction::create ([this] (int ok) { if (ok != 0 && ses != nullptr) { ses->autoLaunch = false; ses->quitMotor(); } }));
                break;
            case 60: s.autoLaunch = true; s.connectTo ("127.0.0.1"); break;
            case 59:
            {
                auto* w = new juce::AlertWindow (U ("Connecta't a un motor"), U ("L'adreça de l'ordinador del motor: el nom (Nom.local) o la IP, com diu la finestra del motor; i el port si no és el ") + juce::String (clink::kPort) + ".",
                                                 juce::MessageBoxIconType::NoIcon);
                w->addTextEditor ("host", s.isLocalMotor() ? juce::String() : s.host(), U ("Adreça:"));
                w->addTextEditor ("port", juce::String (s.port()), U ("Port:"));
                w->addButton (U ("Connecta"), 1, juce::KeyPress (juce::KeyPress::returnKey));
                w->addButton (U ("Cancel·la"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
                w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w] (int ok)
                {
                    if (ok != 0 && ses != nullptr)
                    {
                        const auto h = w->getTextEditorContents ("host").trim();
                        const int pt = w->getTextEditorContents ("port").getIntValue();
                        ses->autoLaunch = false;
                        ses->connectTo (h, pt > 0 ? pt : clink::kPort);
                    }
                }), true);
                break;
            }
            default: break;
        }
    }

private:
    // ---- La pantalla de càrrega (Session::load): a cada pas, el plugin que s'obre; en acabar es queda un moment ("A punt")
    // i es tanca (i, en engegar, surt la finestra)
    std::unique_ptr<LoadingScreen> loading;
    double loadingSince = 0.0;
    int loadingGen = 0;
    bool starting = false;                                                   // (en engegar: la finestra encara no es veu)
    struct Every : juce::Timer { std::function<void()> f; void timerCallback() override { if (f) f(); } };
    Every waitTimer;                                                         // (sense motor: updateWaiting)
    void updateLoading (bool justConnected = false)
    {
        if (ses == nullptr || ! ses->connected()) return;
        const auto& l = ses->load;
        if (l.on)
        {
            ++loadingGen;                                                    // (un tancament pendent ja no val)
            if (loading == nullptr)
            {
                loading = std::make_unique<LoadingScreen>();
                loadingSince = juce::Time::getMillisecondCounterHiRes();
            }
            if (l.what.isEmpty()) loading->set (ses->sceneName(), U ("Preparant el xou..."), {}, -1.0);
            else loading->set (ses->sceneName(), U ("Carregant els plugins: ") + juce::String (std::min (l.done + 1, l.total)) + U (" de ") + juce::String (l.total),
                               l.what, (double) l.done / std::max (1, l.total));
            if (! loading->isShowing()) loading->show (window != nullptr && window->isVisible() ? window.get() : nullptr);
            return;
        }
        if (loading == nullptr) { if (justConnected && starting && window != nullptr) { starting = false; window->setVisible (true); window->toFront (true); } return; }
        loading->set (ses->sceneName(), U ("A punt"), {}, 1.0);
        const int gen = ++loadingGen;
        const double minMs = starting ? 1200.0 : 450.0;                      // (que es pugui llegir)
        const int wait = (int) std::max (0.0, minMs - (juce::Time::getMillisecondCounterHiRes() - loadingSince));
        juce::Timer::callAfterDelay (wait, [this, gen]
        {
            if (gen != loadingGen || ses == nullptr || ses->load.on) return;
            loading = nullptr;
            if (starting && window != nullptr) { starting = false; window->setVisible (true); window->toFront (true); }
        });
    }

    static constexpr int kTemplateMax = 90;                              // (els del menú: 300...)
    // Desa com a plantilla: el nom (el del xou d'ara, o el de la plantilla d'on ve); si ja n'hi ha una amb aquest nom,
    // pregunta si la substitueix
    void saveTemplateDialog()
    {
        Session& s = *ses;
        auto* aw = new juce::AlertWindow (U ("Desa com a plantilla"),
                                          U ("La plantilla és el xou d'ara tal com està: en sortirà un xou nou ja configurat "
                                             "(Arxiu → Xou nou des d'una plantilla). El xou d'ara no canvia."),
                                          juce::MessageBoxIconType::NoIcon);
        aw->addTextEditor ("nom", s.currentFile.existsAsFile() ? s.currentFile.getFileNameWithoutExtension() : s.fromTemplate, U ("Nom:"));
        aw->addButton (U ("Desa"), 1, juce::KeyPress (juce::KeyPress::returnKey));
        aw->addButton (U ("Cancel·la"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
        aw->enterModalState (true, juce::ModalCallbackFunction::create ([this, aw] (int r)
        {
            const juce::String name = aw->getTextEditorContents ("nom").trim();
            if (r != 1 || name.isEmpty()) return;
            auto save = [this, name]
            {
                if (! ses->saveTemplate (name))
                    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, U ("Desa com a plantilla"), U ("No s'ha pogut desar la plantilla."));
            };
            if (! ses->templateFile (name).existsAsFile()) { save(); return; }
            juce::AlertWindow::showAsync (juce::MessageBoxOptions::makeOptionsOkCancel (juce::MessageBoxIconType::QuestionIcon, U ("Desa com a plantilla"),
                                              U ("Ja hi ha una plantilla \"") + name + U ("\". La vols substituir?"), U ("Substitueix"), U ("Cancel·la")),
                                          [save] (int k) { if (k == 1) save(); });
        }), true);
    }
    // then: el que es fa si es desa bé (si es cancel·la el diàleg, res)
    void saveAs (std::function<void()> then = {})
    {
        Session& s = *ses;
        chooser = std::make_unique<juce::FileChooser> (U ("Desa el xou"), s.currentFile.existsAsFile() ? s.currentFile : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                                                           .getChildFile (juce::File::createLegalFileName (s.fromTemplate.isNotEmpty() ? s.fromTemplate : juce::String ("xou")) + ".clmix"), "*.clmix");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this, then] (const juce::FileChooser& fc)
                              {
                                  auto f = fc.getResult();
                                  if (f != juce::File() && ses->saveTo (f.withFileExtension (".clmix")) && then) then();
                              });
    }
    // Abans de canviar de xou (nou o obrir-ne un): si hi ha canvis sense desar, pregunta què se'n fa.
    void askToSave (std::function<void()> then)
    {
        Session& s = *ses;
        if (! s.hasUnsaved()) { then(); return; }
        const auto name = s.currentFile.existsAsFile() ? U ("\"") + s.currentFile.getFileNameWithoutExtension() + U ("\"") : U ("El xou d'ara");
        juce::AlertWindow::showAsync (juce::MessageBoxOptions::makeOptionsYesNoCancel (juce::MessageBoxIconType::QuestionIcon, U ("Canvis sense desar"),
                                          name + U (" té canvis sense desar. Els vols desar abans de continuar?"),
                                          U ("Desa"), U ("No desis"), U ("Cancel·la")),
            [this, then] (int r)
            {
                if (r == 2) { then(); return; }                          // no desis: es perden
                if (r != 1) return;                                      // cancel·la: no es fa res
                if (ses->currentFile.existsAsFile())
                {
                    if (ses->saveTo (ses->currentFile)) then();
                    else juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, U ("Desa"), U ("No s'ha pogut desar el xou."));
                }
                else saveAs (then);                                      // (xou nou: tria on)
            });
    }
    MixerView* view() const
    {
        if (auto* f = window != nullptr ? dynamic_cast<FitView*> (window->getContentComponent()) : nullptr) return dynamic_cast<MixerView*> (&f->inner());
        return nullptr;
    }
    void revealNew() { if (auto* v = view()) v->revealNew(); }
    // La finestra de les escenes (una sola; tab: la pestanya, -1 la que hi havia)
    void openScenes (int tab = -1)
    {
        if (scenesWindow == nullptr)
        {
            scenesWindow = std::make_unique<ScenesWindow> (*ses, [this] { juce::MessageManager::callAsync ([this] { scenesWindow = nullptr; }); });
            scenesWindow->addKeyListener (commands.getKeyMappings());
        }
        if (tab >= 0) if (auto* p = dynamic_cast<ScenesPanel*> (scenesWindow->getContentComponent())) p->showTab (tab);
        scenesWindow->toFront (true);
    }

    void shots (const juce::File& dir)
    {
        dir.createDirectory();
        LocalMotor lm;
        if (! lm.ok) { std::printf ("No s'ha pogut engegar el motor de les captures\n"); return; }
        Session& s = lm.ses;
        auto& m = s.model;
        std::vector<int> ids;                                             // (el main primer, i després els canals)
        for (int id : m.stripIds()) if (m.kind (id) == Kind::Main) ids.push_back (id);
        for (int id : m.stripIds()) if (m.kind (id) != Kind::Main) ids.push_back (id);
        const int bus = m.addStrip (Kind::Bus, true), mtx = m.addStrip (Kind::Matrix, true);
        m.addSend (ids[1], bus, -6.0f); m.addSend (ids[2], bus, -3.0f); m.addSend (ids[0], mtx);
        m.setText (ids[1], "name", "Kick"); m.setText (ids[2], "name", "Caixa");
        m.setFlag (ids[1], "dyn/on", true); m.setFlag (ids[1], "gate/on", true);
        // (la primera, la triada: una campana dinàmica, amb el llindar a mà)
        m.addEqBand (ids[1], mixer::pq::Bell, 400, -2, 2, 12); m.addEqBand (ids[1], mixer::pq::LowCut, 60, 0, 1, 24);
        m.addEqBand (ids[1], mixer::pq::Bell, 3500, 5, 1.2, 12); m.addEqBand (ids[1], mixer::pq::HighShelf, 9000, 3, 0.8, 12);
        m.setNum (ids[1], "eq/bands/0/range", -6); m.setFlag (ids[1], "eq/bands/0/auto", false); m.setNum (ids[1], "eq/bands/0/thr", -24);
        m.setNum (ids[1], "eq/bands/2/range", 4);
        m.setFlag (ids[1], "eq/bands/0/dyn", true); m.setFlag (ids[1], "eq/bands/2/dyn", true);
        m.setFlag (ids[1], "lc/on", true);
        m.setDynModel (ids[2], "dyn", "LA2A-C"); m.setFlag (ids[2], "dyn/on", true);
        m.setNum (ids[3], "fdr", -12); m.setNum (ids[4], "pan", -60); m.setFlag (ids[5], "mute", true);
        m.setSolo (ids[2], true);
        m.addFxInsert (ids[2], "shot-fx", "HALL");
        m.addFxInsert (ids[2], "shot-fx2", "ST-DL");
        lm.publish();
        MixerView v (s);
        v.setSize (1400, 820);
        auto snap = [&] (const juce::String& name)
        {
            v.step();
            juce::File f = dir.getChildFile (name + ".png");
            f.deleteFile();
            juce::FileOutputStream out (f);
            juce::PNGImageFormat().writeImageToStream (v.createComponentSnapshot (v.getLocalBounds(), true, 1.0f), out);
        };
        {   // les escenes del xou (la barra de dalt i, més avall, la finestra), amb el timecode corrent
            namespace sc = mixer::scenes;
            auto song = [&] (const char* name, std::initializer_list<std::pair<const char*, const char*>> parts)
            {
                const int k = s.addSong();
                sc::setSongName (m, k, name);
                int j = 0;
                for (const auto& [pn, t] : parts)
                {
                    if (j > 0) s.addPart (k, j - 1);
                    sc::setSubName (m, k, j, pn); sc::setTc (m, k, j, t);
                    ++j;
                }
                return k;
            };
            song ("Obertura", { { "Intro", "01:00:00:00" }, { "Entra la banda", "01:00:32:00" }, { "Final", "01:03:10:00" } });
            const int b2 = song ("Balada", { { "Piano sol", "02:00:00:00" }, { "Tornada", "02:01:05:12" } });
            sc::setProgram (m, b2, 12);
            song ("Bis", { { U ("Tot a punt").toRawUTF8(), "" } });
            using MM = mixer::Model;
            MM::Scope only; only.mods = MM::ModMute;
            for (int id : { ids[1], ids[2], bus }) only.strips[id] = MM::ModFader | MM::ModSends;
            sc::setScope (m, 1, 1, only);
            m.setSafe (ids[5], true);
            m.setSafeMods (ids[3], MM::ModEq | MM::ModMute);
            m.setGlobalSafeMods (MM::ModName);
            s.recallCue (0, 1);
            lm.sync();
            lm.motor.prepareLtc (48000.0);
            mixer::tc::Time t0; mixer::tc::parse ("01:00:40:00", t0);
            const auto x = mixer::tc::ltcSignal (t0, 5, 48000.0, 0.3f);
            lm.motor.feedLtc (x.data(), (int) x.size());
            lm.motor.pollCues();
            lm.publish();
        }
        s.selected = ids[1];
        m.setColour (ids[1], "E0412B"); m.setColour (ids[2], "3F6FE0"); m.setColour (bus, "3FBF6A");
        m.setColourStrong (ids[1], true);                                  // (el Kick, FORT; el canal 3, vermell matisat)
        m.setColour (ids[3], softColour (juce::Colour (0xffe0412b)).toDisplayString (false).toStdString());
        {   // GANGS: les veus (fader, mute, EQ i envios) i els toms (fader i mute)
            using MM = mixer::Model;
            const int gv = m.addGang ("VEUS", "4FB3E8", MM::ModFader | MM::ModMute | MM::ModEq | MM::ModSends);
            m.setGangStrips (gv, { ids[4], ids[5] });
            const int gt = m.addGang ("TOMS", "8F6BD8", MM::ModFader | MM::ModMute);
            m.setGangStrips (gt, { ids[6], ids[7] });
        }
        v.setPage (0); v.setBank (0); snap ("mixer_canals");
        {   // la MESCLA AUTOMÀTICA engegada: el Kick i el 3 es mesclen (el Kick baixa; el 3, on toca), el 4 no sona prou i
            // el 8 no arriba al main
            auto& mo = lm.motor;
            mo.autoMixOn = true;
            auto put = [&mo] (int id, int st, double want, const char* key) { auto& c = mo.autoCh[id]; c.state = st; c.want = want; c.key = key; };
            put (ids[1], 1, -3.0, "kick"); put (ids[2], 1, 0.2, "snare"); put (ids[3], 1, -12.0, ""); put (ids[4], 0, std::nan (""), "vox");
            put (ids[8], 3, std::nan (""), ""); mo.autoCh[ids[8]].path = -150.0;
            mo.autoCh[ids[3]].offset = -4.5;                                 // (el 3, retocat a mà)
            lm.publish(); v.step();
            snap ("mixer_canals_automix");
            mo.autoMixOn = false; mo.autoCh.clear();
            lm.publish(); v.step();
        }
        m.moveInAll (bus, 2); m.moveInAll (mtx, 4); lm.publish();       // TOTS: busos i matrius entre els canals
        v.setOrdering (true); snap ("mixer_canals_tots_lliure"); v.setOrdering (false);
        m.clearAllOrder(); lm.publish();
        v.setOrdering (true); snap ("mixer_canals_ordena"); v.setOrdering (false);
        m.setFlag (mixer::kMonitorId, "sofCue", true);                     // SOF › CUE: el SOLO del bus del SOF
        v.setSof (bus); snap ("mixer_canals_sof");
        {
            const int sub = m.addStrip (Kind::Bus, true);
            m.setText (sub, "name", "SUBGRUP BAT."); m.setText (sub, "mode", "sub");
            m.addSend (ids[1], sub, -144.0f); m.addSend (ids[2], sub, -144.0f); m.setFlag (ids[2], m.sendPath (ids[2], sub) + "/on", false);
            lm.publish(); v.step();
            v.setSof (sub); snap ("mixer_canals_sof_subgrup");
            m.removeStrip (sub); lm.publish();
        }
        v.setSof (-1);
        m.setFlag (mixer::kMonitorId, "sofCue", false);
        v.setBank (2); snap ("mixer_canals_busos");
        v.setBank (0);
        v.setPage (1); snap ("mixer_canal");
        {   // un AUTOAJUST a mig fer: el GATE s'hi està posant (el llindar es mou: encès) i el COMP encara escolta (3 de 6 s)
            using MS = motor::Session;
            const int id = s.selected;
            lm.motor.autos[id] = { MS::AutoComp, -12.0f, 3.0 };
            auto& g = lm.motor.glides[id];
            MS::GlideStep st;
            st.mod = MS::AutoGate; st.to = { { "gate/thr", -30.0 } }; st.ms = MS::kGlideMs;
            g.steps.push_back (st);
            g.t0 = juce::Time::getMillisecondCounterHiRes();
            g.run.push_back ({ "gate/thr", m.getNum (id, "gate/thr"), -30.0, m.getNum (id, "gate/thr"), false });
            lm.sync(); snap ("mixer_canal_autoajust");
            lm.motor.autos.clear(); lm.motor.glides.clear(); lm.sync();
        }
        s.setNoGraphs (true); snap ("mixer_canal_sense_grafics"); s.setNoGraphs (false);
        s.selected = ids[2]; s.changed(); snap ("mixer_canal_la2a");
        s.selected = bus; s.changed(); snap ("mixer_canal_bus");
        {   // el Wave Designer al COMP i el Transient Designer (circuit) al GATE (fxkit/dyn)
            m.setDynModel (ids[3], "dyn", "WAVE"); m.setFlag (ids[3], "dyn/on", true); m.setNum (ids[3], "dyn/att", 60);
            m.setDynModel (ids[3], "gate", "SPLTD-C"); m.setFlag (ids[3], "gate/on", true); m.setNum (ids[3], "gate/sust", -40);
            lm.publish(); s.selected = ids[3]; s.changed(); snap ("mixer_canal_wave");
        }
        {   // un plugin al GATE (abans de l'EQ) i un altre a la DINÀMICA (aquí no s'obren: no hi ha descripció)
            m.setDynPlugin (ids[4], "gate", { { "uid", "shot-g" }, { "type", "plugin" }, { "name", "Pro-Q 3" }, { "maker", "FabFilter" }, { "format", "VST3" } });
            m.setDynPlugin (ids[4], "dyn", { { "uid", "shot-d" }, { "type", "plugin" }, { "name", "UADx LA-2A Gray Compressor" }, { "maker", "Universal Audio" }, { "format", "VST3" } });
            m.setFlag (ids[4], "gate/on", true); m.setFlag (ids[4], "dyn/on", true);
            lm.publish(); s.selected = ids[4]; s.changed(); snap ("mixer_canal_plugin_llocs");
        }
        v.setPage (2); snap ("mixer_es");
        {   // CANAL en una finestra a part: aquí, CANALS (a la pestanya de CANAL, el símbol); a la finestra, el canal triat
            v.setPage (0);
            v.setApart (1, true);
            s.selected = ids[2]; s.changed(); snap ("mixer_a_part");
            auto& cp = v.pageAt (1);
            juce::File f = dir.getChildFile ("mixer_a_part_canal.png");
            f.deleteFile();
            juce::FileOutputStream out (f);
            juce::PNGImageFormat().writeImageToStream (cp.createComponentSnapshot (cp.getLocalBounds(), true, 1.0f), out);
            v.setApart (1, false);                                          // (torna aquí, i es veu)
            snap ("mixer_a_part_tornada");
        }
        {   // Canal -> Crea una llista de canals... (la primera vegada: 8 canals mono; aquí, tres files)
            StripListDialog d (s, {});
            d.setSize (StripListDialog::kWidth, d.idealHeight());
            juce::TextButton* addRow = nullptr;
            for (auto* c : d.getChildren()) if (auto* b = dynamic_cast<juce::TextButton*> (c); b != nullptr && b->getButtonText() == U ("+ FILA")) addRow = b;
            if (addRow != nullptr) { addRow->onClick(); addRow->onClick(); }   // (triggerClick és asíncron)
            std::vector<juce::ComboBox*> combos;
            for (auto* c : d.getChildren()) if (auto* cb = dynamic_cast<juce::ComboBox*> (c)) combos.push_back (cb);
            const auto now = juce::sendNotificationSync;
            if (combos.size() >= 6) { combos[2]->setSelectedId (2, now); combos[3]->setSelectedId (2, now); combos[4]->setSelectedId (3, now); combos[5]->setSelectedId (4, now); }
            juce::File f = dir.getChildFile ("mixer_llista_canals.png");
            f.deleteFile();
            juce::FileOutputStream out (f);
            juce::PNGImageFormat().writeImageToStream (d.createComponentSnapshot (d.getLocalBounds(), true, 1.0f), out);
        }
        {   // una pantalla de 1024 x 768 (a pantalla completa): la finestra, encongida perquè hi càpiga tot
            FitView fv (v, 1200, 720);
            fv.setSize (1024, 768);
            v.step();
            juce::File f = dir.getChildFile ("mixer_1024.png");
            f.deleteFile();
            juce::FileOutputStream out (f);
            juce::PNGImageFormat().writeImageToStream (fv.createComponentSnapshot (fv.getLocalBounds(), true, 1.0f), out);
        }
        v.setSize (1400, 820);
        {
            // Escenes...: les tres pestanyes (a ESCENES, una part amb timecode i una amb un abast de tres tires)
            ScenesPanel sp (s);
            sp.setSize (1000, 660);
            auto shotOf = [&] (const char* name)
            {
                juce::File f = dir.getChildFile (juce::String (name) + ".png");
                f.deleteFile();
                juce::FileOutputStream out (f);
                juce::PNGImageFormat().writeImageToStream (sp.createComponentSnapshot (sp.getLocalBounds(), true, 1.0f), out);
            };
            sp.selectCue (0, 1); shotOf ("mixer_escenes");
            sp.selectCue (1, 1); shotOf ("mixer_escenes_abast");
            sp.selectCue (1, -1); shotOf ("mixer_escenes_escena");
            sp.showTab (1); shotOf ("mixer_escenes_safe");
            sp.showTab (2); shotOf ("mixer_escenes_midi");
        }
        {
            // Motor -> Targetes de so (la part de diverses targetes; la targeta de la captura no s'obre)
            motor::CardsPanel cp (lm.motor);
            // (a ENTRADES, dues targetes, la segona primer; a SORTIDES, una altra, i després la primera; no s'hi fa l'agregat)
            std::vector<juce::ToggleButton*> ins, outs;
            for (auto* c : cp.getChildren())
                if (auto* t = dynamic_cast<juce::ToggleButton*> (c))
                    (t->getComponentID().startsWith ("in:") ? ins : outs).push_back (t);
            if (ins.size() >= 2) for (auto* t : { ins[1], ins[0] }) t->setToggleState (true, juce::sendNotificationSync);
            if (outs.size() >= 2) for (auto* t : { outs[outs.size() - 1], outs[0] }) t->setToggleState (true, juce::sendNotificationSync);
            cp.setSize (motor::CardsPanel::kWidth, cp.idealHeight());
            juce::File f = dir.getChildFile ("mixer_targetes.png");
            f.deleteFile();
            juce::FileOutputStream out (f);
            juce::PNGImageFormat().writeImageToStream (cp.createComponentSnapshot (cp.getLocalBounds(), true, 1.0f), out);
        }
        {
            // el de Windows (el controlador i la targeta; aquí, els controladors d'aquest sistema)
            motor::DriverPanel dp (lm.motor);
            dp.setSize (motor::DriverPanel::kWidth, dp.idealHeight());
            juce::File f = dir.getChildFile ("mixer_controlador.png");
            f.deleteFile();
            juce::FileOutputStream out (f);
            juce::PNGImageFormat().writeImageToStream (dp.createComponentSnapshot (dp.getLocalBounds(), true, 1.0f), out);
        }
        {
            // Arxiu -> Gravació... (el main i dos canals)
            m.setRecSources ({ { ids[0], mixer::TapPost }, { ids[1], mixer::TapInput }, { ids[2], mixer::TapInput } });
            RecordPanel rp (s);
            rp.setSize (560, 520);
            juce::File f = dir.getChildFile ("mixer_gravacio.png");
            f.deleteFile();
            juce::FileOutputStream out (f);
            juce::PNGImageFormat().writeImageToStream (rp.createComponentSnapshot (rp.getLocalBounds(), true, 1.0f), out);
        }
        {
            // Canal -> Reconeix les entrades... i Processa els canals... (el motor escoltant fa 42 s; el que hauria sentit cada canal;
            // el 3 encara no sona i se n'ha triat l'instrument a mà: el baix)
            const char* keys[] = { "kick", "snare", "bass", "speech", "vox", "tom", "tom", "agtr" };
            const float confs[] = { 0.55f, 0.82f, 1.0f, 0.97f, 0.61f, 0.48f, 0.41f, 0.68f };
            const float secs[] = { 30, 34, 0, 21, 25, 9, 7, 38 };
            std::vector<int> chans;
            for (int id : m.allOrder()) if (m.kind (id) == Kind::Channel) chans.push_back (id);
            lm.motor.heard.clear();
            for (size_t k = 0; k < chans.size() && k < 8; ++k)
            {
                Escolta::Result r;
                r.id = chans[k]; r.guess.key = keys[k]; r.guess.conf = confs[k]; r.secs = secs[k]; r.peakDb = secs[k] > 0 ? -18.0f - 2.0f * (float) k : -120.0f;
                r.guess.why = k == 0 || (k >= 5 && k <= 6) ? "espectre" : k == 1 ? "snare_drum" : k == 2 ? "triat" : "";
                if (k == 1) r.top = { { "percussion", 0.86f }, { "drum", 0.83f }, { "snare_drum", 0.82f }, { "drum_kit", 0.69f }, { "bass_drum", 0.64f } };
                r.sense = r.guess;                                         // (el que se sent; el Kick, a més, pel nom del canal)
                if (k == 0) r.guess.why = "nom";
                // l'EQ de partida (la del multipista del concert: Recon.h, eqFor)
                auto bell = [] (double f, double g, double q) { mixer::pq::Band b; b.f = f; b.g = g; b.q = q; return b; };
                auto shelf = [] (double f, double g) { mixer::pq::Band b; b.shape = mixer::pq::HighShelf; b.f = f; b.g = g; return b; };
                const std::vector<mixer::pq::Band> eqs[8] = {
                    { bell (60, 2, 1.4), bell (540, -4, 2) }, { bell (530, -4, 3), bell (5000, 2, 1) }, {},
                    { bell (230, -4, 1.5), bell (2600, -3, 4) }, { bell (310, -4, 1.5), bell (800, -3, 3), bell (3900, -3, 4), shelf (10000, 2) },
                    { bell (4000, 2, 1.4) }, { bell (450, -3, 2), bell (4000, 2, 1.4) }, { bell (300, -5, 2), bell (1200, -3, 2), shelf (10000, 2) } };
                r.eq = eqs[k];
                // el TRIM i el COMP de partida (llindar, ràtio, atac, alliberament, knee, reducció, pic, GAIN); el canal 7,
                // molt fluix: el TRIM no hi arriba
                const float comps[8][8] = { { -29, 4, 20, 100, 1, 4, -14, 3 }, { -31, 4, 10, 120, 1, 4, -12, 4 }, {},
                                            { -30, 3, 10, 200, 2, 6, -16, 5 }, { -27, 3, 10, 150, 2, 5, -9, 4.5f },
                                            { -35, 4, 15, 150, 1, 3, -22, 2.5f }, { -54, 4, 15, 150, 1, 3, -41, 2.5f }, { -33, 3, 15, 200, 2, 4, -18, 3.5f } };
                if (comps[k][1] > 0)
                {
                    auto& c = r.comp;
                    c.ok = true; c.thr = comps[k][0]; c.ratio = comps[k][1]; c.att = comps[k][2]; c.rel = comps[k][3]; c.knee = comps[k][4];
                    c.gr = comps[k][5]; c.peak = comps[k][6]; c.gain = comps[k][7];
                    // (la mescla) el volum dels moments forts abans i després del compressor, el canvi de l'EQ, i la ponderació K
                    c.in = c.peak - 12.0f - (float) k; c.out = c.in - c.gr; c.shift = -1.0f;
                    r.kw = k == 0 ? -2.5f : k == 7 ? 0.5f : 1.0f;
                }
                // el GATE de partida (porta al bombo, la caixa i els toms; expansor a la resta)
                if (secs[k] > 0)
                {
                    auto& g = r.gate;
                    const bool door = k <= 1 || k == 5 || k == 6;
                    g.ok = true; g.ratio = door ? "GATE" : "1:2"; g.range = door ? 40.0f : 10.0f; g.hits = -12.0f - (float) k;
                    g.bleed = k == 3 ? -120.0f : g.hits - 18.0f; g.thr = door ? g.hits - 10.0f : g.hits - 15.0f; g.tight = k == 6;
                }
                lm.motor.heard.push_back (r);
            }
            lm.motor.listening = true;
            lm.motor.listenStarted = juce::Time::getCurrentTime() - juce::RelativeTime::seconds (42);
            lm.motor.eqStyle = s.eqStyle();                                // (l'estil d'aquest control: el motor no ho torna a fer amb el que ha sentit de debò)
            lm.sync();
            {   // (totes dues obertes: la que es tanca primer no para d'escoltar)
                ReconPanel names (s, ReconPanel::Names), proc (s, ReconPanel::Process);
                for (auto* rp : { &names, &proc })
                {
                    const bool n = rp == &names;
                    rp->setSize (ReconPanel::idealSize (n ? ReconPanel::Names : ReconPanel::Process).x, 470);
                    juce::File f = dir.getChildFile (n ? "mixer_reconeix.png" : "mixer_processa.png");
                    f.deleteFile();
                    juce::FileOutputStream out (f);
                    juce::PNGImageFormat().writeImageToStream (rp->createComponentSnapshot (rp->getLocalBounds(), true, 1.0f), out);
                }
            }
            lm.motor.listening = false;
            lm.motor.heard.clear();
            lm.sync();
        }
        {   // Canal -> Prioritats de la mescla... (les de cada control: no se'n toca cap)
            MixPrioPanel mp (s);
            mp.setSize (600, 700);
            juce::File f = dir.getChildFile ("mixer_prioritats.png");
            f.deleteFile();
            juce::FileOutputStream out (f);
            juce::PNGImageFormat().writeImageToStream (mp.createComponentSnapshot (mp.getLocalBounds(), true, 1.0f), out);
        }
        {
            GangsDialog gd (s, 0);
            juce::File f = dir.getChildFile ("mixer_gangs.png");
            f.deleteFile();
            juce::FileOutputStream out (f);
            juce::PNGImageFormat().writeImageToStream (gd.createComponentSnapshot (gd.getLocalBounds(), true, 1.0f), out);
        }
        {
            // Enganxar una tira: el diàleg (quins mòduls i a on)
            s.selected = ids[1];
            PasteStripDialog pd (s, m.copyStrip (ids[2]), m.name (ids[2]), ids[2]);
            juce::File f = dir.getChildFile ("mixer_enganxa_tira.png");
            f.deleteFile();
            juce::FileOutputStream out (f);
            juce::PNGImageFormat().writeImageToStream (pd.createComponentSnapshot (pd.getLocalBounds(), true, 1.0f), out);
        }
        {
            // La finestra d'un plugin: la barra (ON / OFF, MIX) sobre l'editor (aquí, el de JUCE de l'AUPeakLimiter d'Apple)
            juce::OwnedArray<juce::PluginDescription> found;
            for (auto* fmt : lm.motor.rack->formats.getFormats())
                if (fmt->getName() == "AudioUnit")
                    for (const auto& pid : fmt->searchPathsForPlugins ({}, true, false))
                        if (pid.contains ("appl") && pid.contains ("lmtr")) fmt->findAllTypesForFile (found, pid);
            if (! found.isEmpty())
            {
                m.addInsert (ids[1], PluginRack::fieldsFor (*found[0]));
                const int k = m.insertCount (ids[1]) - 1;
                const std::string uid = m.getText (ids[1], "ins/" + std::to_string (k) + "/uid");
                m.setNum (ids[1], "ins/" + std::to_string (k) + "/mix", 65);
                lm.publish();
                lm.motor.rack->openEditor (uid, true);
                if (auto* c = lm.motor.rack->editorContent (uid))
                {
                    juce::File f = dir.getChildFile ("mixer_plugin_finestra.png");
                    f.deleteFile();
                    juce::FileOutputStream out (f);
                    juce::PNGImageFormat().writeImageToStream (c->createComponentSnapshot (c->getLocalBounds(), true, 1.0f), out);
                }
                lm.motor.rack->closeEditors();
                m.removeInsert (ids[1], k);
                lm.publish();
            }
        }
        // La finestra d'un efecte (fxkit): uns quants models, un de cada mena de pantalla
        for (const char* code : { "HALL", "ST-DL", "C5-CMB", "GEQ", "*EVEN*", "RACKAMP", "PSA1-C", "LA2A-C", "1176-C", "SPLTD-C", "CHORUS" })
        {
            m.setFxModel (ids[2], 0, code);
            lm.publish();
            fxkit::ui::FxEditor fe (fxBinding (s, ids[2], "shot-fx"));
            const auto w = fe.wanted();
            fe.setSize (w.x, w.y);
            std::string name = code;
            name.erase (std::remove (name.begin(), name.end(), '*'), name.end());
            juce::File f = dir.getChildFile (std::string (code) == "HALL" ? juce::String ("mixer_efecte.png") : "mixer_efecte_" + juce::String (name).toLowerCase() + ".png");
            f.deleteFile();
            juce::FileOutputStream out (f);
            juce::PNGImageFormat().writeImageToStream (fe.createComponentSnapshot (fe.getLocalBounds(), true, 1.0f), out);
        }
        m.setFxModel (ids[2], 0, "HALL");
        s.fetchPlugins();
        for (const char* q : { "", "pro q" })                              // "+ PLUGIN": la llista sencera i una cerca
        {
            juce::PropertiesFile::Options po;                             // (una còpia: no toca els recents de l'app)
            juce::PropertiesFile tmp (juce::File::createTempFile ("settings"), po);
            PluginBrowser pb (*s.rack, tmp, {}, {});
            pb.setSize (820, 560);
            pb.setSearch (q);
            juce::File f = dir.getChildFile (*q != 0 ? "mixer_plugins_cerca.png" : "mixer_plugins.png");
            f.deleteFile();
            juce::FileOutputStream out (f);
            juce::PNGImageFormat().writeImageToStream (pb.createComponentSnapshot (pb.getLocalBounds(), true, 1.0f), out);
        }
        {
            LoadingScreen ls;                                             // la pantalla de càrrega, a mig carregar
            ls.set ("Gira 2026 - Palau", U ("Carregant els plugins: 3 de 8"), U ("Pro-Q 3   ·   Veu Pep"), 0.25);
            juce::File f = dir.getChildFile ("mixer_carregant.png");
            f.deleteFile();
            juce::FileOutputStream out (f);
            juce::PNGImageFormat().writeImageToStream (ls.createComponentSnapshot (ls.getLocalBounds(), true, 2.0f), out);
        }
        {
            LoadingScreen ls;                                             // sense motor: al cap d'una estona, triar-ne un altre
            ls.set (U ("No trobo el motor de 192.168.1.40"), U ("No hi ha cap motor a 192.168.1.40:") + juce::String (clink::kPort),
                    U ("Ho continuo provant. O tria'n un altre:"), -1.0);
            ls.setChoices ({ { U ("Aquest Mac"), "127.0.0.1", clink::kPort, false },
                             { U ("Motor FOH   —   192.168.1.40"), "192.168.1.40", clink::kPort, true },
                             { U ("Motor Monitors   —   192.168.1.41"), "192.168.1.41", clink::kPort, false } },
                           "192.168.1.40", clink::kPort, {});
            juce::File f = dir.getChildFile ("mixer_sense_motor.png");
            f.deleteFile();
            juce::FileOutputStream out (f);
            juce::PNGImageFormat().writeImageToStream (ls.createComponentSnapshot (ls.getLocalBounds(), true, 2.0f), out);
        }
        {
            PluginScanView sv (*lm.motor.rack, {});                       // (sense cercar: només l'aspecte)
            sv.setSize (820, 560);
            juce::File f = dir.getChildFile ("mixer_cerca_plugins.png");
            f.deleteFile();
            juce::FileOutputStream out (f);
            juce::PNGImageFormat().writeImageToStream (sv.createComponentSnapshot (sv.getLocalBounds(), true, 1.0f), out);
        }
    }

    // Prova dels plugins: els AU d'Apple (sempre hi són al Mac). Escriu el resultat i torna si tot és correcte.
    // Un plugin de la llista de l'app, obert per mesurar-lo (--render, --render-batch, --params)
    bool templateTest()
    {
        int fails = 0;
        auto check = [&] (bool ok, const juce::String& what) { std::printf ("%s  %s\n", ok ? "ok   " : "FALLA", what.toRawUTF8()); if (! ok) ++fails; };
        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("clmixer_template_test");
        dir.deleteRecursively();
        dir.createDirectory();
        {
            LocalMotor lm;
            check (lm.ok, "el motor de la prova");
            Session& s = lm.ses;
            s.tplDir = dir.getChildFile ("Plantilles");
            auto& m = s.model;
            const auto recents = s.recentShows();
            s.newScene();
            m.addStrip (Kind::Bus, true);
            const int n = (int) m.stripIds().size();
            const juce::File show = dir.getChildFile ("xou.clmix");
            check (s.saveTo (show), "desa el xou");
            m.addStrip (Kind::Matrix, true);                               // (un canvi sense desar)
            check (s.saveTemplate (U ("Bolo amb matriu")), "desa la plantilla");
            check (s.currentFile == show && s.hasUnsaved(), "el xou d'ara no canvia (el fitxer i els canvis sense desar)");
            check (s.templates().size() == 1 && s.templates()[0].getFileNameWithoutExtension() == U ("Bolo amb matriu"), "surt a la llista");
            s.newScene();
            check (s.openTemplate (s.templates()[0]), "xou nou des de la plantilla");
            check ((int) m.stripIds().size() == n + 1, U ("té les tires de la plantilla: ") + juce::String ((int) m.stripIds().size()));
            check (s.currentFile == juce::File() && ! s.hasUnsaved() && s.sceneName().contains (U ("Bolo amb matriu")), "sense fitxer: " + s.sceneName());
            s.newScene();
            check (s.open (s.templates()[0]) && s.currentFile == juce::File() && s.fromTemplate.isNotEmpty(), U ("\"Obre...\" d'una plantilla: també sense fitxer"));
            check (s.recentShows() == recents, "no va als recents");
        }
        dir.deleteRecursively();
        std::printf ("%s\n", fails == 0 ? "TOT CORRECTE" : "HI HA ERRORS");
        return fails == 0;
    }

    // Un motor i dos controls per TCP (aquí mateix): el que fa un arriba a l'altre (també en canviar l'estructura), les
    // ordres, els mesuradors i l'estat del motor, i el que passa quan un control se'n va
    // (després, amb el bucle de missatges de l'app: un control que es connecta sol, i que es torna a connectar quan el
    // motor cau i torna)
    struct LinkStage : juce::Timer
    {
        std::function<bool()> step;                   // true: ja està
        void timerCallback() override { if (step()) stopTimer(); }
    };
    std::unique_ptr<LinkStage> linkStage;
    std::unique_ptr<LocalMotor> linkMotor;
    std::unique_ptr<Session> linkC;
    int linkFails = 0;
    void linkTest()
    {
        linkFails = 0;
        auto check = [this] (bool ok, const juce::String& what) { std::printf ("%s  %s\n", ok ? "ok   " : "FALLA", what.toRawUTF8()); if (! ok) ++linkFails; };
        linkMotor = std::make_unique<LocalMotor>();
        LocalMotor& lm = *linkMotor;
        check (lm.ok && lm.ses.connected(), U ("el control A es connecta al motor (port ") + juce::String (lm.server.port()) + ")");
        Session& a = lm.ses;
        auto b = std::make_unique<Session> (true);
        check (b->connectNow ("127.0.0.1", lm.server.port(), [&] { lm.server.pump(); }), "el control B es connecta al mateix motor");
        auto both = [&] { lm.sync(); b->call ("ping"); a.pumpOnce(); b->pumpOnce(); };
        both();
        check (b->model.stripIds() == a.model.stripIds() && (int) a.model.stripIds().size() == (int) lm.motor.model.stripIds().size(),
               U ("tots tres tenen el mateix xou (") + juce::String ((int) a.model.stripIds().size()) + " tires)");
        const int ch = a.model.stripIds()[1];
        a.model.setNum (ch, "fdr", -12.5); a.changed();
        both();
        check (lm.motor.model.getNum (ch, "fdr") == -12.5 && b->model.getNum (ch, "fdr") == -12.5, "un fader d'A arriba al motor i a B");
        const int bus = b->model.addStrip (Kind::Bus, true); b->model.addSend (ch, bus, -6.0f); b->changed();
        both();
        check (a.model.strip (bus) != nullptr && a.model.sendIndex (ch, bus) >= 0 && lm.motor.model.strip (bus) != nullptr, "un bus i un envio fets a B arriben a A i al motor");
        a.model.setNum (ch, "pan", -30); b->model.setNum (ch, "pan", 40); a.flushOps(); b->flushOps();
        both(); both();
        const double pm = lm.motor.model.getNum (ch, "pan");
        check (a.model.getNum (ch, "pan") == pm && b->model.getNum (ch, "pan") == pm, U ("el mateix pan des dels dos alhora: tots acaben igual (") + juce::String (pm) + ")");
        const int song = a.addSong();
        both();
        check (song == 0 && mixer::scenes::count (b->model) == 1 && b->cueSong == 0 && a.cueSong == 0, U ("una ordre (escena nova, a A): B veu l'escena i que és l'actual"));
        mixer::scenes::setScope (b->model, 0, 0, {});                      // (l'abast: tot; des de B, com a la finestra d'escenes)
        b->model.setNum (ch, "fdr", -40); b->changed(); b->call ("ping");   // (que arribi al motor abans de cridar-la)
        a.recallCue (0, 0);
        both();
        check (a.model.getNum (ch, "fdr") == -12.5 && b->model.getNum (ch, "fdr") == -12.5, U ("cridar-la (des d'A) torna el fader a tots dos"));
        check (a.hasUnsaved() && b->hasUnsaved(), "els dos saben que hi ha canvis sense desar");
        lm.publish();
        if (auto mt = lm.motor.engine.meters (ch)) { mt->postL = 0.5f; mt->dynGr = 3.0f; }
        lm.server.tickNow();
        both();
        auto ma = a.engine.meters (ch), mb = b->engine.meters (ch);
        check (ma != nullptr && mb != nullptr && ma->postL.load() >= 0.49f && mb->dynGr.load() >= 2.9f, "els mesuradors arriben als dos controls");
        check (a.controlsConnected == 2, U ("l'estat del motor: ") + juce::String (a.controlsConnected) + " controls connectats");

        // ---- el monitor de cada control: A fa un SOLO i el sent; B no en sap res i sent el seu (sense font: res)
        a.monitorOut().forceAudio = true; b->monitorOut().forceAudio = true;      // (com si tinguessin una targeta oberta)
        b->model.setNum (mixer::kMonitorId, "src", -1); b->changed();
        a.model.setSolo (ch, true); a.changed();
        both();
        check (a.model.solo (ch) && ! b->model.anySolo() && ! lm.motor.model.anySolo(), U ("un SOLO d'A: B no el veu, ni el xou del motor"));
        {
            const auto mons = lm.motor.monitors ? lm.motor.monitors() : std::vector<mixer::MonCfg>();
            bool monA = false, monB = false;
            for (const auto& mc : mons)
            {
                monA |= mc.src.size() == 1 && mc.src[0].strip == ch && mc.src[0].tap == mixer::TapPre && mc.out != nullptr;
                monB |= mc.src.empty() && mc.out != nullptr;
            }
            check (mons.size() == 2 && monA && monB, U ("el motor fa dos monitors: el d'A (el seu solo, PFL) i el de B (sense font)"));
        }
        lm.publish();
        // el motor sona (blocs de 256): l'entrada del canal, a 0,5; mOut, les dues sortides
        std::vector<std::vector<float>> mOut (2, std::vector<float> (256, 0.0f));
        auto runMotor = [&] (int blocks)
        {
            const int inCh = (int) lm.motor.model.getNum (ch, "in/l", 0);
            std::vector<std::vector<float>> inBuf (8, std::vector<float> (256, 0.0f));
            if (inCh >= 0 && inCh < 8) std::fill (inBuf[(size_t) inCh].begin(), inBuf[(size_t) inCh].end(), 0.5f);
            const float* ins[8]; float* outs[2];
            for (int k = 0; k < 8; ++k) ins[k] = inBuf[(size_t) k].data();
            for (int k = 0; k < 2; ++k) outs[k] = mOut[(size_t) k].data();
            for (int k = 0; k < blocks; ++k) lm.motor.engine.process (ins, 8, outs, 2, 256);
        };
        runMotor (40);
        auto& sa = a.monitorOut().stream();
        auto& sb = b->monitorOut().stream();
        for (int k = 0; k < 300 && (sa.blockCount() < 40 || sb.blockCount() < 40); ++k) juce::Thread::sleep (10);
        {
            std::vector<float> la (256), ra (256), lb (256), rb (256);
            sa.read (la.data(), ra.data(), 256, 48000.0);
            sb.read (lb.data(), rb.data(), 256, 48000.0);
            float bMax = 0.0f;
            for (int i = 0; i < 256; ++i) bMax = std::max ({ bMax, std::abs (lb[(size_t) i]), std::abs (rb[(size_t) i]) });
            check (sa.blockCount() >= 40 && std::abs (la[255] - 0.5f) < 1e-3f && std::abs (ra[255] - 0.5f) < 1e-3f,
                   U ("el so del monitor d'A arriba a A per la xarxa: el seu solo (") + juce::String (la[255], 4) + ", " + juce::String ((int) sa.blockCount()) + U (" trossos)"));
            check (sb.blockCount() >= 40 && bMax < 1e-6f, U ("a B li arriba el seu: res (pic ") + juce::String (bMax, 6) + ")");
        }
        check (a.monitorTransport() == "UDP" && b->monitorTransport() == "UDP" && a.monitorOut().inbox->udpSeen.load() >= 80,
               U ("per UDP, a trossos de 128 (") + juce::String ((int) a.monitorOut().inbox->udpSeen.load()) + U (" datagrames a A)"));
        {
            // un tallafocs no deixa passar l'UDP cap a B: al cap d'udpTimeoutMs sense res (ni els 'P'), el demana per TCP
            b->udpTimeoutMs = 200.0;
            b->monitorOut().inbox->blockUdp = true;
            for (int k = 0; k < 100 && ! b->monitorUdpFailed(); ++k) { juce::Thread::sleep (10); b->checkUdp(); }
            both();
            const auto before = sb.blockCount();
            runMotor (20);
            for (int k = 0; k < 300 && sb.blockCount() < before + 40; ++k) juce::Thread::sleep (10);
            check (b->monitorUdpFailed() && b->monitorTransport() == "TCP" && sb.blockCount() >= before + 40,
                   U ("l'UDP no arriba a B: torna sol al TCP, i el so hi arriba (") + juce::String ((int) (sb.blockCount() - before)) + U (" trossos)"));
            b->monitorOut().inbox->blockUdp = false;
        }
        lm.server.tickNow();
        both();
        check (a.engine.monitorMeters().postL.load() > 0.49f && b->engine.monitorMeters().postL.load() < 1e-6f,
               U ("cada control veu el mesurador del seu monitor (A ") + juce::String (a.engine.monitorMeters().postL.load(), 3)
               + ", B " + juce::String (b->engine.monitorMeters().postL.load(), 3) + ")");
        {
            // A és en aquest ordinador i tria la targeta del motor: el seu monitor surt directe per OUT 1-2 (sense xarxa)
            a.chooseMonitorOut (control::MonitorOut::kMotor, 0);
            a.changed();
            both();
            const auto mons = lm.motor.monitors ? lm.motor.monitors() : std::vector<mixer::MonCfg>();
            bool directA = false, netB = false;
            for (const auto& mc : mons)
            {
                directA |= mc.phys == 0 && mc.out == nullptr && ! mc.src.empty();
                netB |= mc.phys == -1 && mc.out != nullptr;
            }
            check (a.monitorPhys() == 0 && directA && netB, U ("A tria la targeta del motor: el seu monitor hi va directe, sense xarxa; el de B, per la xarxa"));
            lm.publish();
            runMotor (40);
            check (std::abs (mOut[0][255] - 0.5f) < 1e-3f && std::abs (mOut[1][255] - 0.5f) < 1e-3f,
                   U ("OUT 1-2 del motor: el solo d'A (") + juce::String (mOut[0][255], 4) + ", " + juce::String (mOut[1][255], 4) + ")");
            lm.server.tickNow();
            both();
            const auto seenB = b->otherMonitorOuts(), seenA = a.otherMonitorOuts();
            check (seenB.size() == 1 && seenB[0].phys == 0 && seenA.empty(),
                   U ("B veu que el monitor d'A surt per OUT 1-2 del motor (no les triarà sense saber-ho); A no es veu a ell mateix"));
            a.chooseMonitorOut ({}, 0);                                   // (torna a la xarxa: forceAudio)
            a.changed();
            both();
        }
        a.model.clearSolo(); a.changed();
        {
            // la targeta del monitor de debò: la sortida per defecte d'aquest ordinador, amb silenci (no sona res). S'obre
            // i no se li canvia la freqüència (pot ser la mateixa que fa servir el motor)
            juce::PropertiesFile::Options po;
            juce::PropertiesFile tmp (juce::File::createTempFile ("settings"), po);
            control::MonitorOut mo (tmp, false);
            juce::AudioDeviceManager probe;
            auto& types = probe.getAvailableDeviceTypes();
            juce::String name;
            double before = 0.0;
            if (! types.isEmpty())
            {
                types[0]->scanForDevices();
                const auto names = types[0]->getDeviceNames (false);
                if (! names.isEmpty())
                {
                    name = names[std::max (0, types[0]->getDefaultDeviceIndex (false))];
                    if (std::unique_ptr<juce::AudioIODevice> d (types[0]->createDevice (name, {})); d != nullptr) before = d->getCurrentSampleRate();
                }
            }
            if (name.isEmpty()) std::printf ("       (sense cap targeta de sortida: no es prova la del monitor)\n");
            else
            {
                const auto err = mo.open (name, 0, false);
                for (int k = 0; k < 100 && ! mo.isOpen(); ++k) juce::Thread::sleep (10);
                juce::AudioDeviceManager again;
                double after = 0.0;
                if (auto& t2 = again.getAvailableDeviceTypes(); ! t2.isEmpty())
                {
                    t2[0]->scanForDevices();
                    if (std::unique_ptr<juce::AudioIODevice> d (t2[0]->createDevice (name, {})); d != nullptr) after = d->getCurrentSampleRate();
                }
                check (err.isEmpty() && mo.isOpen() && mo.wantsAudio() && mo.deviceName() == name && ! mo.channelPairs().isEmpty() && before > 0 && after == before,
                       U ("la targeta del monitor s'obre (") + name + ", " + juce::String (before, 0) + U (" Hz) i no se li canvia la freqüència")
                       + (err.isNotEmpty() ? U (": ") + err : juce::String()));
                mo.close();
            }
        }

        b = nullptr;
        for (int k = 0; k < 100 && lm.server.controls().size() > 1; ++k) juce::Thread::sleep (10);
        lm.sync();
        check (lm.server.controls().size() == 1 && a.controlsConnected == 1 && lm.motor.monitors().size() == 1, U ("B se'n va: en queda un (i un monitor)"));
        {
            // pel nom de l'ordinador a la xarxa (mDNS: "Nom.local"), com "Connecta't a un altre motor -> Una adreça..."
            const juce::String name = clink::networkName();
            auto n = std::make_unique<Session> (true);
            check (name.isNotEmpty() && n->connectNow (name, lm.server.port(), [&] { lm.server.pump(); }) && n->isLocalMotor(),
                   U ("un control es connecta pel nom de l'ordinador (") + name + U (") i sap que el motor és aquí"));
            n = nullptr;
            for (int k = 0; k < 100 && lm.server.controls().size() > 1; ++k) juce::Thread::sleep (10);
            lm.sync();
        }

        // ---- amb el bucle de missatges: C es connecta sol (connectTo), canvia un fader, el motor cau i torna
        linkC = std::make_unique<Session> (true);
        linkC->autoLaunch = false;
        linkC->pumpLocal = [this] { if (linkMotor != nullptr && linkMotor->serverPtr != nullptr) linkMotor->serverPtr->pump(); };   // (el motor és aquí mateix)
        linkC->connectTo ("127.0.0.1", lm.server.port());
        const int port = lm.server.port();
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        auto stage = std::make_shared<int> (0);
        auto finish = [this]
        {
            std::printf ("%s\n", linkFails == 0 ? "TOT CORRECTE" : "HI HA ERRORS");
            setApplicationReturnValue (linkFails == 0 ? 0 : 1);
            juce::MessageManager::callAsync ([this] { linkStage = nullptr; linkC = nullptr; linkMotor = nullptr; quit(); });
        };
        linkStage = std::make_unique<LinkStage>();
        linkStage->step = [this, check, stage, t0, port, ch, finish]
        {
            LocalMotor& m = *linkMotor;
            Session& c = *linkC;
            const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
            if (*stage == 0)
            {
                if (! c.connected() && ms < 5000) return false;
                check (c.connected() && c.model.stripIds() == m.motor.model.stripIds(), U ("C es connecta sol (en un altre fil) i rep el xou (") + juce::String (ms, 0) + " ms)");
                c.model.setNum (ch, "fdr", -3.0);                           // (sense changed: el temporitzador ho envia)
                *stage = 1;
                return false;
            }
            if (*stage == 1)
            {
                if ((m.motor.model.getNum (ch, "fdr") != -3.0 || m.ses.model.getNum (ch, "fdr") != -3.0) && ms < 8000) return false;
                check (m.motor.model.getNum (ch, "fdr") == -3.0 && m.ses.model.getNum (ch, "fdr") == -3.0, U ("un fader de C arriba al motor i a A sense esperar res"));
                m.serverPtr = nullptr;                                     // el motor cau
                *stage = 2;
                return false;
            }
            if (*stage == 2)
            {
                if (c.connected() && ms < 10000) return false;
                check (! c.connected(), U ("el motor cau: C ho sap"));
                m.serverPtr = std::make_unique<motor::Server> (m.motor, "prova", port, false);
                *stage = 3;
                return false;
            }
            if (! c.connected() && ms < 15000) return false;
            check (c.connected() && c.model.getNum (ch, "fdr") == -3.0, U ("el motor torna: C s'hi torna a connectar sol (") + juce::String (ms / 1000.0, 1) + " s)");
            finish();
            return true;
        };
        linkStage->startTimer (20);
    }

    // Les finestres del motor d'aquest Mac, al davant del control (Natiu.h). Amb el motor de debò (l'app del costat), com
    // quan el control l'engega: engegar-lo no el posa al davant, i demanar-li la seva finestra sí. Després el tanca.
    // S'ha d'engegar amb open (open -n "Console Lab Mixer.app" --stdout fitxer --args --front-test): des d'un terminal,
    // l'app activa és el terminal, i el sistema no deixa que una altra li prengui el lloc.
    std::unique_ptr<Session> frontSes;
    void frontTest()
    {
        linkFails = 0;
        auto check = [this] (bool ok, const juce::String& what)
        {
            std::printf ("%s  %s  (al davant: %s)\n", ok ? "ok   " : "FALLA", what.toRawUTF8(), natiu::frontmostName().toRawUTF8());
            std::fflush (stdout);
            if (! ok) ++linkFails;
        };
        auto finish = [this]
        {
            std::printf ("%s\n", linkFails == 0 ? "TOT CORRECTE" : "HI HA ERRORS");
            std::fflush (stdout);
            setApplicationReturnValue (linkFails == 0 ? 0 : 1);
            juce::MessageManager::callAsync ([this] { linkStage = nullptr; frontSes = nullptr; quit(); });
        };
        juce::StreamingSocket probe;
        if (probe.connect ("127.0.0.1", clink::kPort, 300)) { std::printf ("Ja hi ha un motor obert en aquest Mac: no es prova (no el toco)\n"); finish(); return; }
        juce::Process::makeForegroundProcess();
        frontSes = std::make_unique<Session> (true);
        frontSes->autoLaunch = false;
        check (frontSes->launchMotor(), "engego el motor (amagat)");
        frontSes->connectTo ("127.0.0.1");
        auto stage = std::make_shared<int> (0);
        auto since = std::make_shared<double> (juce::Time::getMillisecondCounterHiRes());
        linkStage = std::make_unique<LinkStage>();
        linkStage->step = [this, check, finish, stage, since]
        {
            Session& c = *frontSes;
            const double now = juce::Time::getMillisecondCounterHiRes(), ms = now - *since;
            auto next = [&] { ++*stage; *since = now; };
            const int motorPid = (int) mixer::Model::num (&c.motorStatus(), "pid", 0);
            if (*stage == 0)
            {
                if (! c.connected() && ms < 30000) return false;
                check (c.connected() && motorPid > 0, U ("es connecta al motor (") + juce::String (ms / 1000.0, 1) + " s)");
                if (! c.connected()) { finish(); return true; }
                check (natiu::frontmostPid() == natiu::processId(), U ("el motor no ha passat al davant del control en engegar-se"));
                c.showMotorPanel ("window");
                next();
                return false;
            }
            if (*stage == 1)
            {
                if (natiu::frontmostPid() != motorPid && ms < 2000) return false;
                check (natiu::frontmostPid() == motorPid, U ("Motor → Mostra la finestra del motor: el motor passa al davant"));
                juce::Process::makeForegroundProcess();
                c.quitMotor();
                next();
                return false;
            }
            if (c.connected() && ms < 20000) return false;
            check (! c.connected(), "el motor es tanca");
            finish();
            return true;
        };
        linkStage->startTimer (50);
    }

    // Es connecta a un motor (adreça i port) i diu si ho aconsegueix (el nom del motor, les tires) o per què no. S'ha
    // d'engegar amb open (open -n "Console Lab Mixer.app" --stdout fitxer --args --connect-test 10.0.1.30): des d'un
    // terminal, el macOS hi aplica el permís de Xarxa local del terminal, no el de l'app.
    std::unique_ptr<Session> probeSes;
    void connectTest (const juce::String& host, int port)
    {
        auto finish = [this] (bool ok)
        {
            std::printf ("%s\n", ok ? "TOT CORRECTE" : "HI HA ERRORS");
            std::fflush (stdout);
            setApplicationReturnValue (ok ? 0 : 1);
            juce::MessageManager::callAsync ([this] { linkStage = nullptr; probeSes = nullptr; quit(); });
        };
        if (host.isEmpty()) { std::printf ("Falta l'adreça: --connect-test 10.0.1.30 [port]\n"); finish (false); return; }
        probeSes = std::make_unique<Session> (true);
        probeSes->autoLaunch = false;
        probeSes->connectTo (host, port);
        std::printf ("Connectant amb %s:%d...\n", host.toRawUTF8(), port);
        std::fflush (stdout);
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        linkStage = std::make_unique<LinkStage>();
        linkStage->step = [this, finish, t0]
        {
            Session& c = *probeSes;
            const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
            if (c.connected())
            {
                std::printf ("ok     connectat al motor %s en %.0f ms (%d tires)\n", c.motorName().toRawUTF8(), ms, (int) c.model.stripIds().size());
                finish (true);
                return true;
            }
            if (ms < 8000) return false;
            std::printf ("FALLA  %s\n", (c.lastError.isNotEmpty() ? c.lastError : U ("el motor no respon")).toRawUTF8());
            finish (false);
            return true;
        };
        linkStage->startTimer (50);
    }

    // La finestra d'un plugin compartida per la xarxa (PluginView.h, PluginMirror.h): un motor i un control aquí mateix
    // (per TCP), com si el motor fos en un altre ordinador. Obre l'AUPeakLimiter d'Apple i mira que arribin les imatges (la
    // mida, la barra al seu lloc), que el ratolí faci anar l'ON, el MIX i la roda, que un desplegable del motor surti al
    // control i s'hi pugui triar, i que tancar-la a un costat la tanqui a l'altre. (Obre finestres i mou el cursor: és el
    // que fa la finestra compartida.)
    std::unique_ptr<LinkStage> viewStage;
    std::unique_ptr<LocalMotor> viewMotor;
    void viewTest (const juce::File& shotDir)
    {
        linkFails = 0;
        auto check = [this] (bool ok, const juce::String& what) { std::printf ("%s  %s\n", ok ? "ok   " : "FALLA", what.toRawUTF8()); if (! ok) ++linkFails; };
        auto finish = [this]
        {
            std::printf ("%s\n", linkFails == 0 ? "TOT CORRECTE" : "HI HA ERRORS");
            setApplicationReturnValue (linkFails == 0 ? 0 : 1);
            juce::MessageManager::callAsync ([this] { viewStage = nullptr; viewMotor = nullptr; quit(); });
        };
        viewMotor = std::make_unique<LocalMotor>();
        LocalMotor& lm = *viewMotor;
        Session& a = lm.ses;
        a.forceMirror = true;
        check (lm.ok, "el control es connecta al motor");
        juce::OwnedArray<juce::PluginDescription> found;
        for (auto* fmt : lm.motor.rack->formats.getFormats())
            if (fmt->getName() == "AudioUnit")
                for (const auto& pid : fmt->searchPathsForPlugins ({}, true, false))
                    if (pid.contains ("appl") && pid.contains ("lmtr")) fmt->findAllTypesForFile (found, pid);
        if (found.isEmpty()) { check (false, "no trobo l'AUPeakLimiter d'Apple"); finish(); return; }
        const int ch = a.model.stripIds()[1];
        a.model.addInsert (ch, PluginRack::fieldsFor (*found[0]));
        const int k = a.model.insertCount (ch) - 1;
        const std::string uid = a.model.getText (ch, "ins/" + std::to_string (k) + "/uid");
        a.model.setNum (ch, "ins/" + std::to_string (k) + "/mix", 65);
        lm.publish();
        check (lm.motor.rack->find (uid) != nullptr, "el motor obre el plugin");
        a.rack->openEditor (uid);
        auto* motorWin = lm.motor.rack->editorWindow (uid);
        check (a.mirrors->isOpen (uid) && motorWin != nullptr && motorWin->isAlwaysOnTop(),
               U ("obrir-la al control: el motor obre la de debò (per sobre de tot) i el control, la seva"));
        if (motorWin == nullptr || ! a.mirrors->isOpen (uid)) { finish(); return; }
        // (una a cada banda de la pantalla: que no es toquin)
        const auto area = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->userArea;
        motorWin->setTopLeftPosition (area.getX() + 40, area.getY() + 60);
        if (auto* mw = a.mirrors->window (uid)) mw->setTopLeftPosition (area.getRight() - mw->getWidth() - 40, area.getY() + 60);
        auto pic = a.mirrors->picture (uid);
        auto input = [&a, uid] (int type, float x, float y, uint32_t sid = 0, float dy = 0.0f)
        {
            natiu::Input e;
            e.type = type; e.x = x; e.y = y; e.dy = dy;
            a.mirrors->input (uid, sid, e);
        };
        struct State { int stage = 0; double t0 = 0, since = 0; int frames = 0, picked = 0; double mix = 0; uint32_t popup = 0; juce::Point<float> item; };
        auto st = std::make_shared<State>();
        st->t0 = st->since = juce::Time::getMillisecondCounterHiRes();
        viewStage = std::make_unique<LinkStage>();
        viewStage->step = [this, check, finish, st, pic, input, uid, ch, k, shotDir]
        {
            LocalMotor& m = *viewMotor;
            Session& c = m.ses;
            auto& host = m.motor.rack->host;
            const double now = juce::Time::getMillisecondCounterHiRes(), ms = now - st->since;
            auto next = [&] { ++st->stage; st->since = now; st->frames = pic->frames.load(); };
            auto surfaces = [&pic] { const std::lock_guard<std::mutex> l (pic->lock); return pic->surfaces; };
            auto* content = m.motor.rack->editorContent (uid);
            switch (st->stage)
            {
                case 0:                                                             // la primera imatge
                {
                    const auto s = surfaces();
                    const bool sized = ! s.empty() && content != nullptr && s[0].at.getWidth() == content->getWidth() && s[0].at.getHeight() == content->getHeight();
                    if (! sized && ms < 5000) return false;
                    check (sized, U ("arriba la finestra, de la mida del contingut (") + (s.empty() ? juce::String ("res") : juce::String (s[0].at.getWidth()) + " x " + juce::String (s[0].at.getHeight()) + " punts, "
                                     + juce::String (s[0].img.getWidth()) + " x " + juce::String (s[0].img.getHeight()) + U (" píxels")) + ")");
                    if (! sized) { finish(); return true; }
                    // la barra (ON, MIX) a dalt de tot: sota la barra de títol, no la barra de títol
                    const float sc = (float) s[0].img.getWidth() / (float) s[0].at.getWidth();
                    float r = 0, g = 0, b = 0; int n = 0;
                    for (int y = (int) (10 * sc); y < (int) (28 * sc); ++y)
                        for (int x = (int) (1 * sc); x < (int) (6 * sc); ++x) { auto px = s[0].img.getPixelAt (x, y); r += px.getFloatRed(); g += px.getFloatGreen(); b += px.getFloatBlue(); ++n; }
                    const auto want = m32ui::panel;
                    const float d = std::max ({ std::abs (r / (float) n - want.getFloatRed()), std::abs (g / (float) n - want.getFloatGreen()), std::abs (b / (float) n - want.getFloatBlue()) });
                    check (d < 0.06f, U ("la barra del plugin és a dalt (el color del fons de la barra; diferència ") + juce::String (d, 3) + ")");
                    const auto stats = m.server.viewStats (uid);
                    std::printf ("       (la primera: %d kB)\n", stats.second / 1024);
                    if (shotDir != juce::File() && shotDir.createDirectory())
                    {
                        const juce::File f = shotDir.getChildFile ("mirall_plugin.png");
                        f.deleteFile();
                        juce::FileOutputStream out (f);
                        juce::PNGImageFormat().writeImageToStream (s[0].img, out);
                    }
                    next();
                    return false;
                }
                case 1:                                                             // clic a l'ON
                    if (ms < 300) return false;                                     // (que s'acabi de pintar)
                    input (natiu::Down, 34, 19); input (natiu::Up, 34, 19);
                    next();
                    return false;
                case 2:
                    if (host.on (uid) != 0 && ms < 3000) return false;
                    check (host.on (uid) == 0, U ("un clic a l'ON (al control) apaga el plugin al motor"));
                    next();
                    return false;
                case 3:
                    if (pic->frames.load() <= st->frames && ms < 3000) return false;
                    check (pic->frames.load() > st->frames, U ("la imatge canvia (diu OFF)"));
                    st->mix = host.mix (uid);
                    input (natiu::Down, 130, 19);
                    for (int x = 150; x <= 230; x += 20) input (natiu::Drag, (float) x, 19);
                    input (natiu::Up, 230, 19);
                    next();
                    return false;
                case 4:
                    if (host.mix (uid) < 70.0 && ms < 3000) return false;
                    check (host.mix (uid) > 70.0, U ("arrossegar el MIX (de ") + juce::String (st->mix, 0) + " a " + juce::String (host.mix (uid), 0) + " %)");
                    st->mix = host.mix (uid);
                    input (natiu::Wheel, 200, 19, 0, -0.5f);
                    next();
                    return false;
                case 5:
                    if (std::abs (host.mix (uid) - st->mix) < 0.5 && ms < 3000) return false;
                    check (std::abs (host.mix (uid) - st->mix) >= 0.5, U ("la roda al MIX (") + juce::String (st->mix, 0) + " -> " + juce::String (host.mix (uid), 0) + " %)");
                    {
                        // un desplegable del motor, sobre la finestra del plugin
                        juce::PopupMenu menu;
                        for (auto* t : { "Un", "Dos", "Tres" }) menu.addItem (menu.getNumItems() + 1, t);
                        menu.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (content->getScreenBounds().withSize (140, 60).translated (110, 40)),
                                            [st] (int r) { st->picked = r; });
                    }
                    next();
                    return false;
                case 6:
                {
                    const auto s = surfaces();
                    if (s.size() < 2 && ms < 3000) return false;
                    check (s.size() >= 2, U ("el desplegable arriba al control, com una finestra a part"));
                    auto* menuWin = juce::Component::getCurrentlyModalComponent();
                    if (s.size() < 2 || menuWin == nullptr || menuWin->getNumChildComponents() < 2) { finish(); return true; }
                    st->popup = natiu::windowOf (*menuWin);
                    st->item = menuWin->getChildComponent (1)->getBounds().getCentre().toFloat();
                    bool placed = false;
                    for (const auto& x : s)
                        if (x.id == st->popup)
                            placed = x.at.getPosition() == menuWin->getScreenPosition() - content->getScreenPosition();
                    check (placed, U ("al mateix lloc respecte de la finestra"));
                    input (natiu::Move, st->item.x, st->item.y, st->popup);
                    next();
                    return false;
                }
                case 7:
                    if (ms < 250) return false;
                    input (natiu::Down, st->item.x, st->item.y, st->popup);
                    input (natiu::Up, st->item.x, st->item.y, st->popup);
                    next();
                    return false;
                case 8:
                    if (st->picked == 0 && ms < 3000) return false;
                    check (st->picked == 2, U ("triar-ne una (al control) la tria al motor (") + juce::String (st->picked) + ")");
                    next();
                    return false;
                case 9:
                {
                    if (surfaces().size() > 1 && ms < 3000) return false;
                    check (surfaces().size() == 1, U ("el desplegable es tanca també al control"));
                    const auto stats = m.server.viewStats (uid);
                    std::printf ("       (%d imatges, %d kB en total)\n", stats.first, stats.second / 1024);
                    c.mirrors->close (uid, true);
                    next();
                    return false;
                }
                case 10:
                    if (m.motor.rack->editorWindow (uid) != nullptr && ms < 3000) return false;
                    check (m.motor.rack->editorWindow (uid) == nullptr, U ("tancar-la al control la tanca al motor"));
                    c.rack->openEditor (uid);
                    next();
                    return false;
                case 11:
                    if (ms < 300) return false;
                    m.motor.rack->closeEditor (uid);
                    next();
                    return false;
                default:
                    if (c.mirrors->isOpen (uid) && ms < 3000) return false;
                    check (! c.mirrors->isOpen (uid), U ("tancar-la al motor la tanca al control"));
                    c.model.removeInsert (ch, k);
                    finish();
                    return true;
            }
        };
        viewStage->startTimer (20);
    }

    class Window : public juce::DocumentWindow
    {
    public:
        explicit Window (Session& s, bool show = true) : juce::DocumentWindow ("Console Lab Mixer", m32ui::bg, juce::DocumentWindow::allButtons)
        {
            setUsingNativeTitleBar (true);
            setContentOwned (new FitView (std::make_unique<MixerView> (s), 1200, 720), false);   // (més petita: encongida)
            setResizable (true, true);
            setResizeLimits (640, 400, 10000, 10000);
            fillScreen();
            setVisible (show);
        }
        // Ocupa tota la pantalla principal (la part útil: sense la barra de menús ni el Dock), amb la barra de títol a
        // dins. No és la pantalla completa del Mac (un escriptori a part): és com un doble clic a la barra de títol.
        void fillScreen()
        {
            const auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
            if (d == nullptr) { centreWithSize (1400, 820); return; }
            const auto frame = getPeer() != nullptr ? getPeer()->getFrameSize() : juce::BorderSize<int>();
            setBounds (frame.subtractedFrom (d->userArea));
        }
        void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
    };
    std::unique_ptr<Session> ses;
    std::unique_ptr<Window> window;
    std::vector<Session::Found> found;                        // (els motors del menú)
    std::unique_ptr<ScenesWindow> scenesWindow;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::ApplicationCommandManager commands;
};

START_JUCE_APPLICATION (MixerApp)
