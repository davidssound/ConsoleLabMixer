// GestorMain.cpp - El gestor de la xarxa d'àudio (Console Lab Xarxa.app; vegeu xarxa/Xarxa.h): la matriu de les fonts
// (les sortides de cada programa que obre CLM i les entrades de les targetes) a les destinacions (les entrades de CLM i
// les sortides de les targetes), els noms dels programes, les targetes de la xarxa (i la font de rellotge de cada una),
// el rellotge de la xarxa (l'intern o una targeta, la mestra) i la freqüència. Llegeix i escriu la configuració del driver (XarxaClient.h) i se n'assabenta quan canvia (l'avisen el
// driver i un temporitzador, per a l'estat dels programes i del servei). És l'app que obre "Configura..." a
// Configuració d'Àudio MIDI. A Windows, la memòria compartida de la xarxa (només el temporitzador), i l'obre el tauler
// de l'ASIO CLM.
//   --shot fitxer.png [amplada alçada]    una captura amb una xarxa d'exemple (sense el driver) i surt
#include <juce_gui_basics/juce_gui_basics.h>
#include "Matrix.h"

namespace gestor {

class Main : public juce::Component, private juce::Timer
{
public:
    explicit Main (bool withExample) : matrix (model)
    {
        title.setText (U ("Xarxa CLM"), juce::dontSendNotification);
        title.setFont (m32ui::font (18.0f, true));
        addAndMakeVisible (title);

        rateLabel.setText (U ("Freqüència"), juce::dontSendNotification);
        clockLabel.setText (U ("Rellotge"), juce::dontSendNotification);
        chansLabel.setText (U ("Canals per programa"), juce::dontSendNotification);
        for (auto* l : { &rateLabel, &clockLabel, &chansLabel })
        {
            l->setColour (juce::Label::textColourId, m32ui::dimText);
            l->setJustificationType (juce::Justification::centredRight);
            addAndMakeVisible (l);
        }
        for (int i = 0; i < (int) std::size (xarxa::kRates); ++i)
            rate.addItem (juce::String (xarxa::kRates[i] / 1000.0, (int) xarxa::kRates[i] % 1000 != 0 ? 1 : 0) + " kHz", i + 1);
        rate.onChange = [this] {
            const int i = rate.getSelectedId() - 1;
            if (i < 0 || i == rateIndex()) return;
            auto c = model.config;
            c.rate = xarxa::kRates[i];
            apply (c);
        };
        addAndMakeVisible (rate);
        clock.onChange = [this] {                   // (1: l'intern; 2...: les targetes, en ordre)
            const int i = clock.getSelectedId() - 2;
            if (i < -1) return;
            const std::string m = i >= 0 && i < (int) model.config.cards.size() ? model.config.cards[(size_t) i].uid : std::string();
            if (m == model.config.master) return;
            auto c = model.config;
            c.master = m;
            apply (c);
        };
        addAndMakeVisible (clock);
        for (int n : { 8, 16, 32, 64 }) chans.addItem (juce::String (n), n);
        chans.setSelectedId (xarxa::kChannels, juce::dontSendNotification);
        chans.onChange = [this] { matrix.setChannelsShown (chans.getSelectedId()); };
        addAndMakeVisible (chans);
        cards.setButtonText (U ("Targetes…"));
        cards.onClick = [this] { cardsMenu(); };
        addAndMakeVisible (cards);

        status.setJustificationType (juce::Justification::centredRight);
        status.setColour (juce::Label::textColourId, m32ui::dimText);
        addAndMakeVisible (status);

        matrix.onChange = [this] (const xarxa::Config& c) { apply (c); };
        matrix.onRename = [this] (const std::string& id) { rename (id); };
        addAndMakeVisible (matrix);

        if (withExample) example();
        else
        {
            model.load();
            listen (true);
            startTimer (kPoll);
        }
        update();
        setSize (1240, 720);
    }
    ~Main() override { listen (false); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (m32ui::bg);
        g.setColour (m32ui::panelEdge);
        g.drawHorizontalLine (kTop - 1, 0.0f, (float) getWidth());
    }
    void resized() override
    {
        auto top = getLocalBounds().removeFromTop (kTop).reduced (12, 8);
        title.setBounds (top.removeFromLeft (130));
        rateLabel.setBounds (top.removeFromLeft (90));
        top.removeFromLeft (6);
        rate.setBounds (top.removeFromLeft (100));
        clockLabel.setBounds (top.removeFromLeft (80));
        top.removeFromLeft (6);
        clock.setBounds (top.removeFromLeft (190));
        chansLabel.setBounds (top.removeFromLeft (150));
        top.removeFromLeft (6);
        chans.setBounds (top.removeFromLeft (60));
        top.removeFromLeft (16);
        cards.setBounds (top.removeFromLeft (100));
        status.setBounds (top);
        matrix.setBounds (getLocalBounds().withTrimmedTop (kTop));
    }

private:
    static constexpr int kTop = 46;
    Model model;
    Matrix matrix;
    juce::Label title, rateLabel, clockLabel, chansLabel, status;
    juce::ComboBox rate, clock, chans;
    juce::String clockItems;                        // (les de la llista del rellotge, per refer-la només si canvien)
    juce::TextButton cards;
   #if JUCE_MAC
    static constexpr int kPoll = 1000;              // (els canvis, els avisa el driver)
    AudioObjectID listening = kAudioObjectUnknown;
   #else
    static constexpr int kPoll = 300;
   #endif

    int rateIndex() const
    {
        for (int i = 0; i < (int) std::size (xarxa::kRates); ++i) if (std::abs (xarxa::kRates[i] - model.config.rate) < 0.5) return i;
        return -1;
    }
    // Una configuració nova: al driver, i es torna a llegir (el driver la valida)
    void apply (const xarxa::Config& c)
    {
        if (! model.driver) { model.config = c; xarxa::normalize (model.config); update(); return; }   // (l'exemple)
        if (! xarxa::client::setConfig (c)) status.setText (U ("El driver no ha acceptat el canvi"), juce::dontSendNotification);
        model.load();
        update();
    }
    void update()
    {
        rate.setSelectedId (rateIndex() + 1, juce::dontSendNotification);
        rate.setEnabled (model.driver);
        cards.setEnabled (model.driver || demo);
        updateClock();
        int open = 0;
        for (const auto& s : model.sources()) if (! xarxa::isCard (s.id) && s.status != Model::Status::Closed) ++open;
        juce::String text = juce::String (open) + U (" programes oberts · ") + juce::String ((int) model.config.routes.size()) + U (" rutes");
        if (! model.config.master.empty() && model.state.clock.empty() && ! demo) text << U (" · el rellotge encara és l'intern (esperant la targeta)");
        if (! model.config.cards.empty() && ! model.serviceAlive() && ! demo) text << U (" · el servei de les targetes no és engegat");
        bool bad = ! model.driver && ! demo;
       #if JUCE_WINDOWS
        if (bad) text = U ("L'ASIO de la xarxa (CLM) no hi és: instal·la'l (tools\\instal_xarxa.ps1, com a administrador)");
       #else
        if (bad) text = U ("El driver de la xarxa no hi és: instal·la'l (tools/instal_xarxa.sh)");
       #endif
        else if (! model.config.cards.empty() && ! model.serviceAlive() && ! demo) bad = true;
        status.setText (text, juce::dontSendNotification);
        status.setColour (juce::Label::textColourId, bad ? m32ui::mute : m32ui::dimText);
        matrix.refresh();
    }
    // El rellotge de la xarxa: l'intern o una de les targetes de la xarxa (la mestra)
    void updateClock()
    {
       #if JUCE_WINDOWS
        juce::StringArray names { U ("Intern (el de l'ordinador)") };
       #else
        juce::StringArray names { U ("Intern (el del Mac)") };
       #endif
        for (const auto& k : model.config.cards) names.add (S (k.name));
        if (const auto key = names.joinIntoString ("\n"); key != clockItems)
        {
            clock.clear (juce::dontSendNotification);
            for (int i = 0; i < names.size(); ++i) clock.addItem (names[i], i + 1);
            clockItems = key;
        }
        int sel = 1;
        for (size_t k = 0; k < model.config.cards.size(); ++k) if (model.config.cards[k].uid == model.config.master) sel = (int) k + 2;
        clock.setSelectedId (sel, juce::dontSendNotification);
        clock.setEnabled (model.driver || demo);
    }
    void timerCallback() override
    {
       #if JUCE_MAC
        if (listening == kAudioObjectUnknown) listen (true);       // (el driver s'acaba d'instal·lar)
       #endif
        if (model.load()) update();
    }

   #if JUCE_MAC

    // El driver avisa quan canvia la configuració o l'estat (des d'un fil seu: es torna a llegir al de missatges)
    static OSStatus changed (AudioObjectID, UInt32, const AudioObjectPropertyAddress*, void* self)
    {
        juce::MessageManager::callAsync ([sp = juce::Component::SafePointer<Main> ((Main*) self)] {
            if (sp != nullptr && sp->model.load()) sp->update();
        });
        return noErr;
    }
    void listen (bool on)
    {
        const AudioObjectPropertyAddress a[] = { xarxa::client::addr (xarxa::kPropConfig), xarxa::client::addr (xarxa::kPropState) };
        if (on && listening == kAudioObjectUnknown)
        {
            listening = xarxa::client::driver();
            if (listening != kAudioObjectUnknown) for (const auto& x : a) AudioObjectAddPropertyListener (listening, &x, changed, this);
        }
        else if (! on && listening != kAudioObjectUnknown)
        {
            for (const auto& x : a) AudioObjectRemovePropertyListener (listening, &x, changed, this);
            listening = kAudioObjectUnknown;
        }
    }
   #else
    void listen (bool) {}
   #endif

    // Les targetes: quines són a la xarxa (de les del Mac) i la font de rellotge de cada una (la seva: interna, word
    // clock, ADAT...; com a Configuració d'Àudio MIDI), si en tenen per triar
    void cardsMenu()
    {
        auto hw = demo ? std::vector<xarxa::client::Hardware> { { "DEMO-A", "Scarlett 18i20", 18, 20 }, { "DEMO-B", "Babyface Pro", 12, 12 },
                                                               { "DEMO-C", "MacBook Pro (altaveus)", 0, 2 } }
                       : xarxa::client::hardware();
        juce::PopupMenu m;
        std::vector<std::function<void()>> actions;
        auto add = [&] (juce::PopupMenu& menu, const juce::String& text, bool ticked, std::function<void()> f) {
            actions.push_back (std::move (f));
            menu.addItem ((int) actions.size(), text, true, ticked);
        };
        auto change = [this] (std::function<void (xarxa::Config&)> f) {
            return [this, f] { auto c = model.config; f (c); apply (c); };
        };
        m.addSectionHeader (U ("Les targetes a la xarxa"));
       #if JUCE_WINDOWS
        if (hw.empty() && ! demo) m.addItem (-1, U ("(les diu el servei de les targetes, i no és engegat)"), false);
       #endif
        for (const auto& h : hw)
        {
            const bool in = model.config.card (h.uid) != nullptr;
            // (-1 canals: un ASIO que el servei encara no ha obert; s'hi posen tots, i el servei hi deixa els que té)
            const juce::String what = S (h.name) + (h.inputs < 0 ? U ("  (ASIO)") : "  (" + juce::String (h.inputs) + " in, " + juce::String (h.outputs) + " out)");
            add (m, what, in, change ([h, in] (xarxa::Config& c) {
                if (in) c.removeCard (h.uid);
                else c.cards.push_back ({ h.uid, h.name, h.inputs < 0 ? xarxa::kChannels : std::min (h.inputs, xarxa::kChannels),
                                         h.outputs < 0 ? xarxa::kChannels : std::min (h.outputs, xarxa::kChannels) });
            }));
        }
        for (const auto& k : model.config.cards)
            if (std::none_of (hw.begin(), hw.end(), [&] (const auto& h) { return h.uid == k.uid; }))
                add (m, S (k.name) + U ("  (no hi és: treu-la)"), true, change ([uid = k.uid] (xarxa::Config& c) { c.removeCard (uid); }));
        bool header = false;
        for (const auto& k : model.config.cards)
        {
            const auto sources = demo ? (k.uid == "DEMO-B" ? std::vector<xarxa::client::ClockSource> { { 1, "Internal", true }, { 2, "Word Clock" }, { 3, "ADAT" } }
                                                           : std::vector<xarxa::client::ClockSource>())
                                      : xarxa::client::clockSources (k.uid);
            if (sources.empty()) continue;
            if (! header) { m.addSeparator(); m.addSectionHeader (U ("La font de rellotge de cada targeta")); header = true; }
            juce::PopupMenu sub;
            juce::String now;
            for (const auto& src : sources)
            {
                if (src.current) now = S (src.name);
                add (sub, S (src.name), src.current, [this, uid = k.uid, id = src.id] {
                    if (! demo && ! xarxa::client::setClockSource (uid, id))
                        status.setText (U ("La targeta no ha acceptat la font de rellotge"), juce::dontSendNotification);
                });
            }
            m.addSubMenu (S (k.name) + (now.isEmpty() ? juce::String() : "  (" + now + ")"), sub);
        }
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&cards), [actions] (int r) {
            if (r >= 1 && r <= (int) actions.size()) actions[(size_t) r - 1]();
        });
    }

    void rename (const std::string& id)
    {
        auto* w = new juce::AlertWindow (U ("Nom del programa"), S (id), juce::MessageBoxIconType::NoIcon, this);
        w->addTextEditor ("nom", model.name (id));
        w->addButton (U ("D'acord"), 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton (U ("Cancel·la"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
        w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, id] (int r) {
            if (r == 1)
            {
                auto c = model.config;
                c.setName (id, w->getTextEditorContents ("nom").trim().toStdString());
                apply (c);
            }
        }), true);
    }

    // ---- L'exemple de les captures (sense el driver) ----
    bool demo = false;
    void example()
    {
        demo = true;
        model.driver = false;
        auto& c = model.config;
        c.programs = { { "com.cockos.reaper", "REAPER" }, { "com.davidssound.consolelabmixer.motor", "Console Lab Mixer Motor" } };
        c.routes.clear();
        for (int i = 0; i < 16; ++i) c.connect ("com.cockos.reaper", i, i);
        c.connect ("com.apple.Safari", 0, 16);
        c.connect ("com.apple.Safari", 1, 17);
        for (int i = 0; i < 8; ++i) c.connect ("com.davidssound.consolelabmixer.motor", i, 32 + i);
        c.setDevice ("com.cockos.reaper", true);                                          // (el REAPER, amb entrades pròpies:
        c.connect ("com.davidssound.consolelabmixer.motor", 0, 0, "com.cockos.reaper");   //  motor OUT 1-2 → REAPER IN 1-2)
        c.connect ("com.davidssound.consolelabmixer.motor", 1, 1, "com.cockos.reaper");
        c.cards = { { "DEMO-A", "Scarlett 18i20", 18, 20 }, { "DEMO-B", "Babyface Pro", 12, 12 } };
        c.master = "DEMO-A";
        for (int i = 0; i < 8; ++i) c.connect (xarxa::cardId ("DEMO-A"), i, 40 + i);      // (Scarlett IN 1-8 → CLM IN 41-48)
        c.connect ("com.davidssound.consolelabmixer.motor", 0, 0, xarxa::cardId ("DEMO-A"));   // (motor OUT 1-2 → Scarlett OUT 1-2)
        c.connect ("com.davidssound.consolelabmixer.motor", 1, 1, xarxa::cardId ("DEMO-A"));
        c.connect (xarxa::cardId ("DEMO-A"), 0, 0, xarxa::cardId ("DEMO-B"));              // (Scarlett IN 1 → Babyface OUT 1)
        model.state.clients = { { "com.cockos.reaper", 999901, true, true }, { "com.davidssound.consolelabmixer.motor", 999902, false, true },
                                { "com.apple.controlcenter", 999903, false, false } };      // (aquest no hi treu res: no surt)
        model.state.clock = "DEMO-A";
        model.service.time = 1.0e12;                // (perquè el servei hi sigui)
        model.service.cards = { { "DEMO-A", true, true, 1.0, 0, "" }, { "DEMO-B", true, true, 1.00002, 0, "" } };
        matrix.foldDest ("com.cockos.reaper");      // (les entrades del REAPER, plegades)
    }
};

class Window : public juce::DocumentWindow
{
public:
    Window (bool demo) : juce::DocumentWindow (U ("Console Lab Xarxa"), m32ui::bg, juce::DocumentWindow::allButtons)
    {
        setUsingNativeTitleBar (true);
        setContentOwned (new Main (demo), true);
        setResizable (true, false);
        setResizeLimits (640, 360, 4000, 3000);
        centreWithSize (getWidth(), getHeight());
    }
    void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
};

class App : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "Console Lab Xarxa"; }
    const juce::String getApplicationVersion() override { return "0.1.0"; }
    bool moreThanOneInstanceAllowed() override { return getCommandLineParameters().contains ("--shot"); }   // (les captures, també amb el gestor obert)

    void initialise (const juce::String&) override
    {
        juce::LookAndFeel::setDefaultLookAndFeel (&look);
        const auto args = getCommandLineParameterArray();
        if (const int i = args.indexOf ("--shot"); i >= 0 && i + 1 < args.size())
        {
            Main m (true);
            if (i + 3 < args.size()) m.setSize (args[i + 2].getIntValue(), args[i + 3].getIntValue());
            juce::File out (args[i + 1]);
            out.deleteFile();
            juce::FileOutputStream s (out);
            juce::PNGImageFormat().writeImageToStream (m.createComponentSnapshot (m.getLocalBounds(), true, 1.0f), s);
            s.flush();
            setApplicationReturnValue (s.getStatus().wasOk() ? 0 : 1);
            quit();
            return;
        }
        window = std::make_unique<Window> (false);
        window->setVisible (true);
    }
    void shutdown() override
    {
        window = nullptr;
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    }
    void systemRequestedQuit() override { quit(); }
    void anotherInstanceStarted (const juce::String&) override { if (window != nullptr) window->toFront (true); }

private:
    m32ui::LookAndFeel look;
    std::unique_ptr<Window> window;
};

} // namespace gestor

START_JUCE_APPLICATION (gestor::App)
