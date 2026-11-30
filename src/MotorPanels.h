// MotorPanels.h - Les finestres de la targeta de so del motor (Console Lab Mixer Motor): diverses targetes a la vegada
// (CardsPanel, Mac: MultiCard.h) o el controlador i la targeta (DriverPanel, Windows). Abans eren a la interfície; ara
// la targeta és del motor i aquestes finestres surten a la seva pantalla.
#pragma once
#include "MotorSession.h"
#include "WingLook.h"
#include "M32LookAndFeel.h"

namespace motor
{
using namespace wingui;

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

struct RateBuffer
{
    juce::ComboBox rate, buf;
    juce::Array<double> rates;
    juce::Array<int> sizes;

    void fill (juce::AudioDeviceManager& dm)
    {
        rate.clear (juce::dontSendNotification);
        buf.clear (juce::dontSendNotification);
        auto* d = dm.getCurrentAudioDevice();
        rate.setEnabled (d != nullptr);
        buf.setEnabled (d != nullptr);
        if (d == nullptr) { rate.setTextWhenNothingSelected (U ("(cap targeta)")); buf.setTextWhenNothingSelected ({}); return; }
        rates = d->getAvailableSampleRates();
        sizes = d->getAvailableBufferSizes();
        const double now = d->getCurrentSampleRate();
        for (int k = 0; k < rates.size(); ++k)
        {
            const double r = rates[k];
            rate.addItem (juce::String (r / 1000.0, std::abs (r - std::round (r / 1000.0) * 1000.0) < 0.5 ? 0 : 1).replace (".", ",") + " kHz", k + 1);
            if (std::abs (r - now) < 0.5) rate.setSelectedId (k + 1, juce::dontSendNotification);
        }
        const int cur = d->getCurrentBufferSizeSamples();
        for (int k = 0; k < sizes.size(); ++k)
        {
            const int n = sizes[k];
            buf.addItem (juce::String (n) + U (" mostres  (") + juce::String (now > 0 ? 1000.0 * n / now : 0.0, 1).replace (".", ",") + " ms)", k + 1);
            if (n == cur) buf.setSelectedId (k + 1, juce::dontSendNotification);
        }
    }
    // Torna l'error ("": bé)
    juce::String apply (juce::AudioDeviceManager& dm)
    {
        auto setup = dm.getAudioDeviceSetup();
        if (const int r = rate.getSelectedId(); r > 0 && r <= rates.size()) setup.sampleRate = rates[r - 1];
        if (const int b = buf.getSelectedId(); b > 0 && b <= sizes.size()) setup.bufferSize = sizes[b - 1];
        // l'agregat (diverses targetes): abans, totes les targetes a la freqüència nova (l'agregat només canviaria la del
        // rellotge; vegeu multicard::syncRates)
        juce::String warn;
        if (auto* d = dm.getCurrentAudioDevice(); d != nullptr && d->getName() == multicard::kName && setup.sampleRate > 0)
        {
            std::vector<std::string> failed;
            multicard::syncRates (setup.sampleRate, failed);
            for (const auto& n : failed)
                warn << U ("\n") << juce::String::fromUTF8 (n.c_str()) << U (" no pot anar a ") << juce::String (setup.sampleRate / 1000.0, 1) << U (" kHz: l'agregat la convertirà.");
        }
        const auto err = dm.setAudioDeviceSetup (setup, true);
        return (err + warn).trim();
    }
};

// ============================================================================================================
// Configuració -> Targetes de so: les targetes en dues columnes, ENTRADES i SORTIDES, cadascuna amb les seves i en el
// seu ordre (dues o més: un agregat, MultiCard.h; una: aquella), APLICAR; i a sota, la freqüència i el buffer
// ============================================================================================================
class CardsPanel : public juce::Component, private juce::ChangeListener
{
public:
    static constexpr int kWidth = 720, kRowH = 24;

    explicit CardsPanel (Session& s)
        : ses (s)
    {
        title.setText (U ("Targetes de so"), juce::dontSendNotification);
        title.setFont (font (14.0f, true));
        title.setColour (juce::Label::textColourId, text);
        addAndMakeVisible (title);
        help.setText (U ("Marca les targetes de cada columna: d'on venen les ENTRADES i per on surten les SORTIDES (una targeta pot "
                         "ser a totes dues o només a una) i APLICAR. Els canals van seguits, en l'ordre de la columna: canvia'l amb ▲ ▼. "
                         "Amb dues targetes o més, una fa de rellotge i les altres hi corregeixen la deriva (millor si van "
                         "sincronitzades per word clock o ADAT)."),
                      juce::dontSendNotification);
        help.setFont (font (11.0f));
        help.setColour (juce::Label::textColourId, dimText);
        help.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (help);
        for (auto* c : { &cols[0], &cols[1] })
        {
            c->head.setText (c == &cols[0] ? U ("ENTRADES") : U ("SORTIDES"), juce::dontSendNotification);
            c->head.setFont (font (12.0f, true));
            c->head.setColour (juce::Label::textColourId, text);
            addAndMakeVisible (c->head);
        }
        clockLabel.setText (U ("Rellotge"), juce::dontSendNotification);
        clockLabel.setFont (font (11.0f));
        clockLabel.setColour (juce::Label::textColourId, dimText);
        addAndMakeVisible (clockLabel);
        addAndMakeVisible (clockBox);
        clockBox.onChange = [this] { updateInfo(); };
        joinBtn.setButtonText (U ("APLICAR"));
        joinBtn.setTooltip (U ("Fa sonar les targetes marcades, amb aquest ordre i aquest rellotge"));
        joinBtn.onClick = [this] { join(); };
        addAndMakeVisible (joinBtn);
        // la freqüència i el buffer de la targeta d'ara (s'apliquen en triar-los)
        for (auto* l : { &rateLabel, &bufLabel })
        {
            l->setText (l == &rateLabel ? U ("Freqüència") : U ("Buffer"), juce::dontSendNotification);
            l->setFont (font (11.0f));
            l->setColour (juce::Label::textColourId, dimText);
            addAndMakeVisible (*l);
        }
        addAndMakeVisible (rb.rate);
        addAndMakeVisible (rb.buf);
        rb.rate.onChange = [this] { setRateOrBuffer(); };
        rb.buf.onChange = [this] { setRateOrBuffer(); };
        rescanBtn.setButtonText (U ("TORNA A MIRAR"));
        rescanBtn.setTooltip (U ("Torna a mirar quines targetes hi ha (si n'has connectat una)"));
        rescanBtn.onClick = [this] { rebuild(); };
        addAndMakeVisible (rescanBtn);
        info.setFont (font (11.0f));
        info.setColour (juce::Label::textColourId, text);
        info.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (info);
        ses.dm.addChangeListener (this);
        rebuild();
    }
    ~CardsPanel() override { ses.dm.removeChangeListener (this); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (m32ui::panel);
        g.setColour (grid);
        for (auto& c : cols) g.drawRoundedRectangle (c.box.toFloat().reduced (0.5f), 4.0f, 1.0f);
        g.drawHorizontalLine (rb.rate.getY() - 8, 10.0f, (float) getWidth() - 10.0f);
    }
    void resized() override
    {
        auto a = getLocalBounds().reduced (12, 10);
        title.setBounds (a.removeFromTop (20));
        help.setBounds (a.removeFromTop (44));
        a.removeFromTop (4);
        // les dues columnes: les marcades a dalt, en ordre (amb ▲ ▼); després, les altres
        auto both = a.removeFromTop (colsHeight());
        const int w = (both.getWidth() - 10) / 2;
        for (int ci = 0; ci < 2; ++ci)
        {
            Column& c = cols[ci];
            c.box = (ci == 0 ? both.removeFromLeft (w) : both.removeFromRight (w));
            auto r = c.box.reduced (8, 4);
            c.head.setBounds (r.removeFromTop (22));
            for (const auto& uid : shown (c))
            {
                Row& row = *rowOf (c, uid);
                auto line = r.removeFromTop (kRowH);
                const bool on = isIn (c.order, uid);
                row.down->setVisible (on); row.up->setVisible (on);
                row.down->setBounds (line.removeFromRight (24).reduced (1, 2));
                row.up->setBounds (line.removeFromRight (24).reduced (1, 2));
                row.toggle->setBounds (line);
            }
        }
        a.removeFromTop (8);
        auto row = a.removeFromTop (26);
        clockLabel.setBounds (row.removeFromLeft (60));
        clockBox.setBounds (row.removeFromLeft (260).reduced (0, 1));
        row.removeFromLeft (8);
        rescanBtn.setBounds (row.removeFromRight (110).reduced (0, 1));
        a.removeFromTop (6);
        row = a.removeFromTop (28);
        joinBtn.setBounds (row.removeFromLeft (150).reduced (0, 1));
        a.removeFromTop (4);
        info.setBounds (a.removeFromTop (72));
        a.removeFromTop (16);
        row = a.removeFromTop (26);
        rateLabel.setBounds (row.removeFromLeft (76));
        rb.rate.setBounds (row.removeFromLeft (130).reduced (0, 1));
        row.removeFromLeft (24);
        bufLabel.setBounds (row.removeFromLeft (52));
        rb.buf.setBounds (row.removeFromLeft (190).reduced (0, 1));
        repaint();
    }
    int idealHeight() const { return 10 + 20 + 44 + 4 + colsHeight() + 8 + 26 + 6 + 28 + 4 + 72 + 16 + 26 + 14; }

private:
    // Una targeta en una columna: marcar-la, i ▲ ▼ per moure-la dins de l'ordre
    struct Row
    {
        std::string uid;
        juce::String name, detail;                   // el nom; els canals i la freqüència (si no és marcada)
        std::unique_ptr<juce::ToggleButton> toggle;
        std::unique_ptr<ArrowBtn> up, down;
    };
    struct Column
    {
        bool outs = false;
        juce::Label head;
        std::vector<Row> rows;                       // les targetes que en tenen (entrades o sortides), en l'ordre del sistema
        std::vector<std::string> order;              // les marcades, en ordre
        juce::Rectangle<int> box;
    };

    static bool isIn (const std::vector<std::string>& v, const std::string& u) { return std::find (v.begin(), v.end(), u) != v.end(); }
    Row* rowOf (Column& c, const std::string& uid) { for (auto& r : c.rows) if (r.uid == uid) return &r; return nullptr; }
    // L'ordre de les files: les marcades (en ordre) i després les altres
    std::vector<std::string> shown (const Column& c) const
    {
        std::vector<std::string> v = c.order;
        for (const auto& r : c.rows) if (! isIn (v, r.uid)) v.push_back (r.uid);
        return v;
    }
    int colsHeight() const { return 8 + 22 + kRowH * (int) std::max ({ (size_t) 1, cols[0].rows.size(), cols[1].rows.size() }); }
    const multicard::Device* dev (const std::string& uid) const { for (const auto& d : devs) if (d.uid == uid) return &d; return nullptr; }
    // Totes les marcades (les de l'agregat, en el seu ordre: multicard::aggregateOrder)
    std::vector<std::string> all() const { return multicard::aggregateOrder (cols[0].order, cols[1].order); }

    void changeListenerCallback (juce::ChangeBroadcaster*) override { fillDevice(); updateInfo(); }

    void fillDevice() { rb.fill (ses.dm); }
    void setRateOrBuffer()
    {
        report (rb.apply (ses.dm));
        fillDevice();
        updateInfo();
    }

    void rebuild()
    {
        devs = multicard::list();
        const bool active = ses.cards.size() >= 2 && multicard::exists();
        for (int ci = 0; ci < 2; ++ci)
        {
            Column& c = cols[ci];
            c.outs = ci == 1;
            for (auto& r : c.rows) { removeChildComponent (r.toggle.get()); removeChildComponent (r.up.get()); removeChildComponent (r.down.get()); }
            c.rows.clear();
            // l'ordre: el de l'agregat d'ara (les que encara hi són i en tenen)
            c.order.clear();
            if (active)
                for (const auto& u : (c.outs ? ses.outOrder : ses.inOrder))
                    if (const auto* d = dev (u); d != nullptr && (c.outs ? d->outs : d->ins) > 0 && ! isIn (c.order, u)) c.order.push_back (u);
            // sense agregat: la targeta d'entrada i la de sortida d'ara
            if (! active)
            {
                const auto st = ses.dm.getAudioDeviceSetup();
                const juce::String name = c.outs ? st.outputDeviceName : st.inputDeviceName;
                for (const auto& d : devs)
                    if (name.isNotEmpty() && S (d.name) == name && (c.outs ? d.outs : d.ins) > 0) { c.order = { d.uid }; break; }
            }
            for (const auto& d : devs)
            {
                const int n = c.outs ? d.outs : d.ins;
                if (n <= 0) continue;
                Row r;
                r.uid = d.uid;
                r.name = S (d.name);
                r.detail = juce::String (n) + (n == 1 ? U (" canal") : U (" canals"));
                if (d.rate > 0) r.detail << U ("  ·  ") << juce::String (d.rate / 1000.0, std::abs (d.rate - std::round (d.rate / 1000.0) * 1000.0) < 0.5 ? 0 : 1).replace (".", ",") << " kHz";
                r.toggle = std::make_unique<juce::ToggleButton>();
                r.toggle->setToggleState (isIn (c.order, d.uid), juce::dontSendNotification);
                r.toggle->setComponentID ((c.outs ? "out:" : "in:") + S (d.uid));
                const std::string uid = d.uid;
                r.toggle->onClick = [this, ci, uid] { toggled (ci, uid); };
                r.up = std::make_unique<ArrowBtn> (true);
                r.up->setTooltip (U ("Puja-la: els seus canals, abans"));
                r.up->onClick = [this, ci, uid] { move (ci, uid, -1); };
                r.down = std::make_unique<ArrowBtn> (false);
                r.down->setTooltip (U ("Baixa-la: els seus canals, després"));
                r.down->onClick = [this, ci, uid] { move (ci, uid, +1); };
                for (juce::Component* x : { (juce::Component*) r.toggle.get(), (juce::Component*) r.up.get(), (juce::Component*) r.down.get() }) addAndMakeVisible (x);
                c.rows.push_back (std::move (r));
            }
        }
        appliedIn = cols[0].order; appliedOut = cols[1].order;
        refresh();
        appliedClock = clockUid();
        fillDevice();
        updateInfo();
        if (auto* w = findParentComponentOfClass<juce::DialogWindow>()) w->setSize (w->getWidth(), idealHeight() + w->getHeight() - getHeight());
        else setSize (getWidth() > 0 ? getWidth() : kWidth, idealHeight());
        resized();
    }
    // (clic a una targeta d'una columna) entra al final de l'ordre, o en surt
    void toggled (int ci, const std::string& uid)
    {
        Column& c = cols[ci];
        Row* r = rowOf (c, uid);
        c.order.erase (std::remove (c.order.begin(), c.order.end(), uid), c.order.end());
        if (r != nullptr && r->toggle->getToggleState()) c.order.push_back (uid);
        refresh();
        resized();
    }
    // ▲ ▼: la mou un lloc dins de l'ordre de la columna
    void move (int ci, const std::string& uid, int by)
    {
        auto& o = cols[ci].order;
        const auto it = std::find (o.begin(), o.end(), uid);
        if (it == o.end()) return;
        const long k = it - o.begin(), j = k + by;
        if (j < 0 || j >= (long) o.size()) return;
        std::swap (o[(size_t) k], o[(size_t) j]);
        refresh();
        resized();
    }
    // Els textos (el número i els canals que hi tocaran), ▲ ▼, el rellotge i el resum
    void refresh()
    {
        for (auto& c : cols)
        {
            int at = 0;
            for (const auto& uid : shown (c))
            {
                Row& r = *rowOf (c, uid);
                const auto it = std::find (c.order.begin(), c.order.end(), uid);
                const bool on = it != c.order.end();
                const auto* d = dev (uid);
                const int n = d == nullptr ? 0 : (c.outs ? d->outs : d->ins);
                // marcada: el número, el nom i on van els seus canals; si no, el nom, els canals i la freqüència
                juce::String t = r.name + "   " + r.detail;
                if (on)
                {
                    t = juce::String ((int) (it - c.order.begin()) + 1) + U ("  ·  ") + r.name + "   "
                      + (c.outs ? "OUT " : "IN ") + juce::String (at + 1) + (n > 1 ? "-" + juce::String (at + n) : juce::String());
                    at += n;
                }
                r.toggle->setTooltip (r.name + "   " + r.detail);
                r.toggle->setButtonText (t);
                r.up->setEnabled (on && it != c.order.begin());
                r.down->setEnabled (on && it + 1 != c.order.end());
            }
        }
        fillClock();
        updateInfo();
    }
    void fillClock()
    {
        const juce::String was = clockBox.getText();
        clockBox.clear (juce::dontSendNotification);
        int sel = 0;
        for (const auto& uid : all())
            for (size_t k = 0; k < devs.size(); ++k)
                if (devs[k].uid == uid)
                {
                    clockBox.addItem (S (devs[k].name), (int) k + 1);
                    if (devs[k].uid == ses.clockCard || S (devs[k].name) == was) sel = (int) k + 1;
                }
        if (sel == 0 && clockBox.getNumItems() > 0) sel = clockBox.getItemId (0);
        clockBox.setSelectedId (sel, juce::dontSendNotification);
    }
    std::string clockUid() const { const int id = clockBox.getSelectedId(); return id > 0 ? devs[(size_t) id - 1].uid : std::string(); }
    void updateInfo()
    {
        const auto ch = all();
        // APLICAR: si hi ha alguna targeta marcada i ha canviat alguna cosa
        const bool changedNow = cols[0].order != appliedIn || cols[1].order != appliedOut || (ch.size() >= 2 && clockUid() != appliedClock);
        joinBtn.setEnabled (! ch.empty() && changedNow);
        clockBox.setEnabled (ch.size() >= 2);
        clockLabel.setEnabled (ch.size() >= 2);
        const bool active = ses.cards.size() >= 2 && multicard::exists();
        juce::String t;
        std::set<long> rates;
        for (const auto& uid : ch) if (const auto* d = dev (uid)) rates.insert (std::lround (d->rate));
        if (ch.size() >= 2 && rates.size() > 1) t << U ("Compte: no van a la mateixa freqüència; es posaran a la del rellotge (si poden).\n");
        if (ch.empty()) t << U ("(marca'n alguna)\n");
        else if (cols[0].order.empty()) t << U ("(cap a ENTRADES: sense entrades)\n");
        else if (cols[1].order.empty()) t << U ("(cap a SORTIDES: sense sortides)\n");
        if (joinBtn.isEnabled()) t << U ("Hi ha canvis: APLICAR per fer-los sonar.\n");
        // la d'ara
        if (auto* d = ses.dm.getCurrentAudioDevice())
        {
            const auto st = ses.dm.getAudioDeviceSetup();
            t << U ("Ara: ") << (active ? U ("sonen juntes ") + juce::String ((int) ses.cards.size()) + U (" targetes")
                                       : st.inputDeviceName == st.outputDeviceName || st.inputDeviceName.isEmpty() ? d->getName()
                                       : st.inputDeviceName + U (" (entrada) i ") + st.outputDeviceName + U (" (sortida)"))
              << U (", ") << d->getActiveInputChannels().countNumberOfSetBits() << U (" entrades i ")
              << d->getActiveOutputChannels().countNumberOfSetBits() << U (" sortides.");
        }
        else t << U ("Ara: cap targeta.");
        // l'entrada i la sortida, targetes diferents (a sota): JUCE les uneix amb un coixí d'un sol buffer, i fa talls
        // amb poca CPU (--talls-test: una punta d'un bloc al 50 % ja en fa). Un agregat d'aquí no en fa.
        const auto st = ses.dm.getAudioDeviceSetup();
        if (! active && st.inputDeviceName.isNotEmpty() && st.outputDeviceName.isNotEmpty() && st.inputDeviceName != st.outputDeviceName)
            t << U ("\nCompte: l'entrada (") << st.inputDeviceName << U (") i la sortida (") << st.outputDeviceName
              << U (") són targetes diferents. Així fan talls encara que la CPU vagi baixa. Marca ") << st.inputDeviceName
              << U (" a ENTRADES i ") << st.outputDeviceName << U (" a SORTIDES, amb ") << st.outputDeviceName << U (" de rellotge.");
        info.setText (t, juce::dontSendNotification);
    }
    void join()
    {
        report (ses.setCards (cols[0].order, cols[1].order, clockUid()));
        rebuild();
    }
    void report (const juce::String& err)
    {
        if (err.isNotEmpty())
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, U ("Targetes de so"), err);
    }

    Session& ses;
    juce::Label title, help, clockLabel, info;
    Column cols[2];                                  // ENTRADES, SORTIDES
    juce::ComboBox clockBox;
    RateBuffer rb;
    juce::Label rateLabel, bufLabel;
    juce::TextButton joinBtn, rescanBtn;
    std::vector<multicard::Device> devs;
    std::vector<std::string> appliedIn, appliedOut;  // el que sona ara (APLICAR s'encén si canvia)
    std::string appliedClock;
};

// ============================================================================================================
// Configuració -> Targetes de so, a Windows (on no hi ha l'agregat de CoreAudio): el controlador (ASIO, WASAPI,
// DirectSound), la targeta (o l'entrada i la sortida, si el controlador les separa), el tauler de la targeta (a l'ASIO,
// el buffer sovint només es tria allà) i, a sota, la freqüència i el buffer. Tots els canals de la targeta, oberts.
// ============================================================================================================
class DriverPanel : public juce::Component, private juce::ChangeListener
{
public:
    static constexpr int kWidth = 620;

    explicit DriverPanel (Session& s)
        : ses (s)
    {
        title.setText (U ("Targeta de so"), juce::dontSendNotification);
        title.setFont (font (14.0f, true));
        title.setColour (juce::Label::textColourId, text);
        addAndMakeVisible (title);
        help.setText (U ("Tria el controlador i la targeta. ASIO és el que va amb menys latència: el de la targeta (o ASIO4ALL, si "
                         "no en té). Amb ASIO, l'entrada i la sortida són la mateixa targeta i el buffer sovint es tria al tauler "
                         "de la targeta."),
                      juce::dontSendNotification);
        help.setFont (font (11.0f));
        help.setColour (juce::Label::textColourId, dimText);
        help.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (help);
        for (auto* l : { &typeLabel, &outLabel, &inLabel, &rateLabel, &bufLabel })
        {
            l->setFont (font (11.0f));
            l->setColour (juce::Label::textColourId, dimText);
            addAndMakeVisible (*l);
        }
        typeLabel.setText (U ("Controlador"), juce::dontSendNotification);
        inLabel.setText (U ("Entrada"), juce::dontSendNotification);
        rateLabel.setText (U ("Freqüència"), juce::dontSendNotification);
        bufLabel.setText (U ("Buffer"), juce::dontSendNotification);
        for (auto* b : { &typeBox, &outBox, &inBox, &rb.rate, &rb.buf }) addAndMakeVisible (*b);
        typeBox.onChange = [this] { setType(); };
        outBox.onChange = [this] { setDevices(); };
        inBox.onChange = [this] { setDevices(); };
        rb.rate.onChange = [this] { report (rb.apply (ses.dm)); done(); };
        rb.buf.onChange = [this] { report (rb.apply (ses.dm)); done(); };
        panelBtn.setButtonText (U ("TAULER DE LA TARGETA"));
        panelBtn.setTooltip (U ("Obre el tauler del controlador de la targeta (buffer, rellotge, entrades...)"));
        panelBtn.onClick = [this] { openPanel(); };
        addAndMakeVisible (panelBtn);
        rescanBtn.setButtonText (U ("TORNA A MIRAR"));
        rescanBtn.setTooltip (U ("Torna a mirar quines targetes hi ha (si n'has connectat una)"));
        rescanBtn.onClick = [this] { if (auto* t = ses.dm.getCurrentDeviceTypeObject()) t->scanForDevices(); fill(); };
        addAndMakeVisible (rescanBtn);
        info.setFont (font (11.0f));
        info.setColour (juce::Label::textColourId, text);
        info.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (info);
        ses.dm.addChangeListener (this);
        fill();
    }
    ~DriverPanel() override { ses.dm.removeChangeListener (this); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (m32ui::panel);
        g.setColour (grid);
        g.drawHorizontalLine (rb.rate.getY() - 8, 10.0f, (float) getWidth() - 10.0f);
    }
    void resized() override
    {
        auto a = getLocalBounds().reduced (12, 10);
        title.setBounds (a.removeFromTop (20));
        help.setBounds (a.removeFromTop (44));
        a.removeFromTop (4);
        auto line = [&] (juce::Label& l, juce::ComboBox& b)
        {
            auto r = a.removeFromTop (26);
            l.setBounds (r.removeFromLeft (90));
            b.setBounds (r.removeFromLeft (340).reduced (0, 1));
            a.removeFromTop (6);
        };
        line (typeLabel, typeBox);
        line (outLabel, outBox);
        inLabel.setVisible (separate);
        inBox.setVisible (separate);
        if (separate) line (inLabel, inBox);
        auto row = a.removeFromTop (28);
        panelBtn.setBounds (row.removeFromLeft (190).reduced (0, 1));
        rescanBtn.setBounds (row.removeFromRight (110).reduced (0, 1));
        a.removeFromTop (6);
        info.setBounds (a.removeFromTop (58));
        a.removeFromTop (16);
        row = a.removeFromTop (26);
        rateLabel.setBounds (row.removeFromLeft (76));
        rb.rate.setBounds (row.removeFromLeft (130).reduced (0, 1));
        row.removeFromLeft (24);
        bufLabel.setBounds (row.removeFromLeft (52));
        rb.buf.setBounds (row.removeFromLeft (190).reduced (0, 1));
        repaint();
    }
    int idealHeight() const { return 10 + 20 + 44 + 4 + (separate ? 3 : 2) * 32 + 28 + 6 + 58 + 16 + 26 + 14; }

private:
    // El nom de cada controlador, com el diu JUCE i com el diem aquí
    static juce::String typeName (const juce::String& t)
    {
        if (t == "Windows Audio") return U ("WASAPI (compartit)");
        if (t == "Windows Audio (Exclusive Mode)") return U ("WASAPI (exclusiu)");
        if (t == "Windows Audio (Low Latency Mode)") return U ("WASAPI (baixa latència)");
        return t;
    }
    void changeListenerCallback (juce::ChangeBroadcaster*) override { fill(); }

    // Els desplegables, tal com és ara la targeta
    void fill()
    {
        auto& dm = ses.dm;
        typeBox.clear (juce::dontSendNotification);
        const auto& types = dm.getAvailableDeviceTypes();
        for (int k = 0; k < types.size(); ++k)
        {
            typeBox.addItem (typeName (types[k]->getTypeName()), k + 1);
            if (types[k]->getTypeName() == dm.getCurrentAudioDeviceType()) typeBox.setSelectedId (k + 1, juce::dontSendNotification);
        }
        auto* t = dm.getCurrentDeviceTypeObject();
        const bool wasSeparate = separate;
        separate = t != nullptr && t->hasSeparateInputsAndOutputs();
        outLabel.setText (separate ? U ("Sortida") : U ("Targeta"), juce::dontSendNotification);
        const auto st = dm.getAudioDeviceSetup();
        // (amb entrada i sortida a part, la primera opció és "cap": només sortides, o només entrades)
        auto list = [&] (juce::ComboBox& b, juce::StringArray& names, bool inputs, const juce::String& cur)
        {
            b.clear (juce::dontSendNotification);
            names.clear();
            if (t == nullptr) return;
            if (separate) names.add ({});
            names.addArray (t->getDeviceNames (inputs));
            for (int k = 0; k < names.size(); ++k)
            {
                b.addItem (names[k].isEmpty() ? U ("(cap)") : names[k], k + 1);
                if (names[k] == cur) b.setSelectedId (k + 1, juce::dontSendNotification);
            }
            b.setTextWhenNothingSelected (U ("(cap targeta)"));
            b.setTextWhenNoChoicesAvailable (U ("(no n'hi ha cap)"));
        };
        list (outBox, outNames, false, st.outputDeviceName);
        list (inBox, inNames, true, st.inputDeviceName);
        auto* d = dm.getCurrentAudioDevice();
        panelBtn.setEnabled (d != nullptr && d->hasControlPanel());
        rb.fill (dm);
        updateInfo();
        if (separate != wasSeparate)
        {
            if (auto* w = findParentComponentOfClass<juce::DialogWindow>()) w->setSize (w->getWidth(), idealHeight() + w->getHeight() - getHeight());
            else setSize (getWidth() > 0 ? getWidth() : kWidth, idealHeight());
        }
        resized();
    }
    void updateInfo()
    {
        juce::String t;
        const auto& dm = ses.dm;
        if (dm.getCurrentAudioDeviceType() == "ASIO" && outNames.isEmpty())
            t << U ("No hi ha cap controlador ASIO instal·lat: el de la targeta (de la web del fabricant) o ASIO4ALL.\n");
        if (auto* d = dm.getCurrentAudioDevice())
        {
            const auto st = dm.getAudioDeviceSetup();
            const double rate = d->getCurrentSampleRate();
            const int lat = d->getInputLatencyInSamples() + d->getOutputLatencyInSamples();
            t << U ("Ara: ") << (separate && st.inputDeviceName.isNotEmpty() && st.inputDeviceName != st.outputDeviceName
                                     ? st.inputDeviceName + U (" (entrada) i ") + st.outputDeviceName + U (" (sortida)") : d->getName())
              << U (", ") << d->getActiveInputChannels().countNumberOfSetBits() << U (" entrades i ")
              << d->getActiveOutputChannels().countNumberOfSetBits() << U (" sortides");
            if (rate > 0 && lat > 0) t << U (". Latència d'anada i tornada: ") << juce::String (1000.0 * lat / rate, 1).replace (".", ",") << " ms";
            t << ".";
            if (separate && st.inputDeviceName.isNotEmpty() && st.outputDeviceName.isNotEmpty() && st.inputDeviceName != st.outputDeviceName)
                t << U ("\nCompte: l'entrada i la sortida són targetes diferents. Així fan talls encara que la CPU vagi baixa.");
            if (rb.sizes.size() == 1 && d->hasControlPanel()) t << U ("\nEl buffer d'aquesta targeta es tria al seu tauler.");
        }
        else t << U ("Ara: cap targeta.");
        info.setText (t, juce::dontSendNotification);
    }
    void setType()
    {
        const auto& types = ses.dm.getAvailableDeviceTypes();
        const int id = typeBox.getSelectedId();
        if (id <= 0 || id > types.size()) return;
        types[id - 1]->scanForDevices();
        ses.dm.setCurrentAudioDeviceType (types[id - 1]->getTypeName(), true);     // (obre la targeta de sempre d'aquest)
        done();
    }
    void setDevices()
    {
        auto name = [] (const juce::ComboBox& b, const juce::StringArray& names) { const int id = b.getSelectedId(); return id > 0 && id <= names.size() ? names[id - 1] : juce::String(); };
        auto setup = ses.dm.getAudioDeviceSetup();
        setup.outputDeviceName = name (outBox, outNames);
        setup.inputDeviceName = separate ? name (inBox, inNames) : setup.outputDeviceName;
        setup.useDefaultInputChannels = setup.useDefaultOutputChannels = true;
        report (ses.dm.setAudioDeviceSetup (setup, true));
        done();
    }
    // El tauler del controlador (és del sistema: mentre és obert, l'app no respon). Si hi ha canviat res, la targeta es
    // torna a obrir (com fa el selector de JUCE)
    void openPanel()
    {
        auto* d = ses.dm.getCurrentAudioDevice();
        if (d == nullptr || ! d->hasControlPanel()) return;
        bool reopen = false;
        {
            juce::Component modal;
            modal.setOpaque (true);
            modal.addToDesktop (0);
            modal.enterModalState();
            reopen = d->showControlPanel();
        }
        if (reopen) { ses.dm.closeAudioDevice(); ses.dm.restartLastAudioDevice(); }
        if (auto* top = getTopLevelComponent()) top->toFront (true);
        done();
    }
    void done() { ses.saveState(); fill(); }
    void report (const juce::String& err)
    {
        if (err.isNotEmpty())
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, U ("Targeta de so"), err);
    }

    Session& ses;
    juce::Label title, help, typeLabel, outLabel, inLabel, rateLabel, bufLabel, info;
    juce::ComboBox typeBox, outBox, inBox;
    juce::StringArray outNames, inNames;             // (les de outBox i inBox; "" és "cap")
    RateBuffer rb;
    juce::TextButton panelBtn, rescanBtn;
    bool separate = false;                           // el controlador té entrades i sortides a part (WASAPI, DirectSound)
};

// A Windows (i on no hi ha l'agregat), el panell del controlador
#if JUCE_MAC
using SoundCardPanel = CardsPanel;
#else
using SoundCardPanel = DriverPanel;
#endif

} // namespace motor
