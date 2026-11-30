// PluginBrowser.h - "+ PLUGIN" (pàgina CANAL → INSERTS): la finestra per triar un plugin.
//
// A dalt, la cerca (busca a tots els fabricants: nom, fabricant, categoria i format; totes les paraules han de sortir)
// i el format (VST3 i AU, VST3 o AU). A l'esquerra, els fabricants (Tots, Recents i cada fabricant, amb quants plugins
// hi ha); a la dreta, els plugins. Doble clic o Retorn: l'afegeix. Amb el teclat: escriu, ↑ ↓ per triar, Retorn.
// Esc tanca. Recorda el fabricant i el format de l'última vegada i els últims plugins fets servir (Recents).
//
// La latència de cada plugin (a la freqüència de la targeta; en vermell si passa de 10 ms): només se sap quan s'ha
// obert alguna vegada (al canal o amb "Mesura la latència", que obre un per un els de la llista que no se saben).
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginRack.h"
#include "WingLook.h"

// La latència en text i en color (el cercador i els inserts del canal)
namespace latui
{
    constexpr double kRedMs = 10.0;                      // per sobre, en vermell (en directe es nota)
    inline juce::String text (double ms)
    {
        if (ms < 0.0) return juce::String::fromUTF8 ("—");
        if (ms < 0.05) return "0 ms";
        return (ms < 10.0 ? juce::String (ms, 1) : juce::String (juce::roundToInt (ms))) + " ms";
    }
    inline juce::Colour colour (double ms)
    {
        return ms > kRedMs ? wingui::meterClip : ms < 0.0 ? wingui::dimText.withAlpha (0.5f) : wingui::dimText;
    }
}

class PluginBrowser : public juce::Component, private juce::KeyListener, private juce::Timer
{
public:
    PluginBrowser (PluginCatalog& r, juce::PropertiesFile& s, std::function<void (const juce::PluginDescription&)> picked,
                   std::function<void()> cancelled)
        : rack (r), settings (s), onPick (std::move (picked)), onCancel (std::move (cancelled))
    {
        setLookAndFeel (&laf);
        all = rack.known.getTypes();
        std::sort (all.begin(), all.end(), [] (const auto& a, const auto& b)
        {
            const int c = a.name.compareNatural (b.name, false);
            return c != 0 ? c < 0 : a.pluginFormatName < b.pluginFormatName;
        });
        recents = juce::StringArray::fromLines (settings.getValue ("recentPlugins"));
        recents.removeEmptyStrings();

        search.setTextToShowWhenEmpty (juce::String::fromUTF8 ("Cerca un plugin (nom, fabricant, categoria)..."), wingui::dimText);
        search.setFont (wingui::font (15.0f));
        search.setIndents (8, 6);
        search.onTextChange = [this] { maker = {}; refresh(); };
        search.onReturnKey = [this] { pickSelected(); };
        search.onEscapeKey = [this] { if (search.isEmpty()) cancel(); else search.clear(), refresh(); };
        search.addKeyListener (this);
        addAndMakeVisible (search);

        // el format: només si n'hi ha més d'un a la llista
        juce::StringArray fmts;
        for (const auto& d : all) fmts.addIfNotAlreadyThere (d.pluginFormatName);
        formatBox.addItem ("VST3 i AU", 1);
        formatBox.addItem ("VST3", 2);
        formatBox.addItem ("AU", 3);
        formatBox.setSelectedId (juce::jlimit (1, 3, settings.getIntValue ("pluginBrowserFormat", 1)), juce::dontSendNotification);
        formatBox.onChange = [this] { settings.setValue ("pluginBrowserFormat", formatBox.getSelectedId()); refresh(); };
        formatBox.setVisible (fmts.size() > 1);
        if (fmts.size() <= 1) formatBox.setSelectedId (1, juce::dontSendNotification);
        addChildComponent (formatBox);

        makerModel.owner = this;
        makers.setModel (&makerModel);
        makers.setRowHeight (24);
        makers.setColour (juce::ListBox::backgroundColourId, wingui::graphBg);
        makers.setOutlineThickness (0);
        addAndMakeVisible (makers);

        plugModel.owner = this;
        plugins.setModel (&plugModel);
        plugins.setRowHeight (26);
        plugins.setColour (juce::ListBox::backgroundColourId, wingui::graphBg);
        plugins.setOutlineThickness (0);
        addAndMakeVisible (plugins);

        count.setFont (wingui::font (11.0f));
        count.setColour (juce::Label::textColourId, wingui::dimText);
        addAndMakeVisible (count);
        addBtn.setButtonText ("Afegeix");
        addBtn.setColour (juce::TextButton::buttonColourId, wingui::wingAccent.withAlpha (0.55f));
        addBtn.onClick = [this] { pickSelected(); };
        addAndMakeVisible (addBtn);
        cancelBtn.setButtonText (juce::String::fromUTF8 ("Cancel·la"));
        cancelBtn.onClick = [this] { cancel(); };
        addAndMakeVisible (cancelBtn);
        measureBtn.setTooltip (juce::String::fromUTF8 ("Obre un per un els plugins de la llista dels quals encara no se sap la latència, "
                                                       "la llegeix (a la freqüència de la targeta) i la recorda. Cada un pot trigar una mica."));
        measureBtn.onClick = [this] { if (measuring) stopMeasure(); else startMeasure(); };
        addAndMakeVisible (measureBtn);

        maker = settings.getValue ("pluginBrowserMaker");
        refresh();
        setSize (820, 560);
    }
    ~PluginBrowser() override
    {
        stopTimer();
        search.removeKeyListener (this);
        makers.setModel (nullptr);
        plugins.setModel (nullptr);
        setLookAndFeel (nullptr);
    }

    void focusSearch() { search.grabKeyboardFocus(); }
    void setSearch (const juce::String& t) { search.setText (t, false); maker = {}; refresh(); }     // (captures)

    void paint (juce::Graphics& g) override
    {
        g.fillAll (wingui::bg);
        g.setColour (wingui::dimText);
        g.setFont (wingui::font (11.0f, true));
        g.drawText ("FABRICANTS", makersTitle, juce::Justification::centredLeft);
        g.drawText ("PLUGINS", pluginsTitle, juce::Justification::centredLeft);
        {
            // a sobre de la columna de la latència (la fila: marge 10, format 42, latència 70; i la barra de desplaçament)
            auto h = pluginsTitle.withTrimmedRight (10 + 42 + plugins.getViewport()->getScrollBarThickness());
            g.drawText (juce::String::fromUTF8 ("LATÈNCIA"), h.removeFromRight (70), juce::Justification::centredRight);
        }
        if (shown.empty())
        {
            g.setFont (wingui::font (13.0f));
            g.drawFittedText (all.isEmpty() ? juce::String::fromUTF8 ("No hi ha plugins: Motor → Cerca plugins...")
                                            : juce::String::fromUTF8 ("Cap plugin no hi coincideix."),
                              plugins.getBounds().reduced (16), juce::Justification::centredTop, 2);
        }
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (12);
        auto top = r.removeFromTop (32);
        if (formatBox.isVisible()) { formatBox.setBounds (top.removeFromRight (120).reduced (0, 2)); top.removeFromRight (8); }
        search.setBounds (top);
        r.removeFromTop (10);
        auto bottom = r.removeFromBottom (30);
        cancelBtn.setBounds (bottom.removeFromRight (100).reduced (0, 2));
        bottom.removeFromRight (8);
        addBtn.setBounds (bottom.removeFromRight (110).reduced (0, 2));
        measureBtn.setBounds (bottom.removeFromLeft (220).reduced (0, 2));
        bottom.removeFromLeft (10);
        count.setBounds (bottom);
        r.removeFromBottom (8);
        auto left = r.removeFromLeft (juce::jlimit (170, 240, r.getWidth() / 4));
        makersTitle = left.removeFromTop (18);
        makers.setBounds (left);
        r.removeFromLeft (10);
        pluginsTitle = r.removeFromTop (18);
        plugins.setBounds (r);
    }

private:
    static constexpr const char* kRecents = "\x01recents";

    // ---- El filtre --------------------------------------------------------------------------------------
    bool formatOk (const juce::PluginDescription& d) const
    {
        const int f = formatBox.getSelectedId();
        return f <= 1 || (f == 2 && d.pluginFormatName == "VST3") || (f == 3 && d.pluginFormatName == "AudioUnit");
    }
    bool matches (const juce::PluginDescription& d, const juce::StringArray& words) const
    {
        if (words.isEmpty()) return true;
        const juce::String hay = d.name + " " + d.manufacturerName + " " + d.category + " " + formatName (d);
        for (const auto& w : words) if (! hay.containsIgnoreCase (w)) return false;
        return true;
    }
    static juce::String formatName (const juce::PluginDescription& d) { return d.pluginFormatName == "AudioUnit" ? juce::String ("AU") : d.pluginFormatName; }
    static juce::String makerOf (const juce::PluginDescription& d)
    {
        return d.manufacturerName.trim().isNotEmpty() ? d.manufacturerName.trim() : juce::String::fromUTF8 ("(sense fabricant)");
    }

    void refresh()
    {
        const auto words = juce::StringArray::fromTokens (search.getText().trim(), " ", "\"");
        std::vector<int> ok;                                      // passen la cerca i el format
        for (int i = 0; i < all.size(); ++i)
            if (formatOk (all.getReference (i)) && matches (all.getReference (i), words)) ok.push_back (i);

        // els fabricants (amb quants n'hi ha), per ordre alfabètic
        std::map<juce::String, int> perMaker;
        for (int i : ok) ++perMaker[makerOf (all.getReference (i))];
        std::vector<int> rec;                                     // els recents que passen el filtre, per ordre
        for (const auto& id : recents)
            for (int i : ok) if (all.getReference (i).createIdentifierString() == id) { rec.push_back (i); break; }
        makerRows.clear();
        makerRows.push_back ({ "", "Tots", (int) ok.size() });
        if (! rec.empty()) makerRows.push_back ({ kRecents, juce::String::fromUTF8 ("★ Recents"), (int) rec.size() });
        std::vector<std::pair<juce::String, int>> sorted (perMaker.begin(), perMaker.end());
        std::sort (sorted.begin(), sorted.end(), [] (const auto& a, const auto& b) { return a.first.compareNatural (b.first, false) < 0; });
        for (const auto& [m, n] : sorted) makerRows.push_back ({ m, m, n });
        int sel = 0;
        for (size_t k = 0; k < makerRows.size(); ++k) if (makerRows[k].key == maker) sel = (int) k;
        maker = makerRows[(size_t) sel].key;

        // els plugins del fabricant triat
        shown.clear();
        if (maker == kRecents) shown = rec;
        else for (int i : ok) if (maker.isEmpty() || makerOf (all.getReference (i)) == maker) shown.push_back (i);

        makers.updateContent();
        makers.selectRow (sel, true, true);
        plugins.updateContent();
        plugins.deselectAllRows();
        if (! shown.empty()) plugins.selectRow (0);
        plugins.scrollToEnsureRowIsOnscreen (0);
        countText();
        addBtn.setEnabled (! shown.empty());
        repaint();
    }
    void countText()
    {
        if (! measuring)
            count.setText (juce::String ((int) shown.size()) + (shown.size() == 1 ? " plugin" : " plugins")
                           + (all.size() != (int) shown.size() ? " de " + juce::String (all.size()) : juce::String())
                           + juce::String::fromUTF8 ("  ·  latència a ") + juce::String (rack.sampleRate() / 1000.0, 1) + " kHz",
                           juce::dontSendNotification);
        int unknown = 0;
        for (int i : shown) if (needsMeasure (all.getReference (i))) ++unknown;
        if (! measuring) measureBtn.setButtonText (juce::String::fromUTF8 ("Mesura la latència (") + juce::String (unknown) + ")");
        measureBtn.setEnabled (measuring || unknown > 0);
    }
    bool needsMeasure (const juce::PluginDescription& d) const
    {
        return rack.latencyMs (d) < 0.0 && ! failedIds.contains (d.createIdentifierString());
    }

    // ---- Mesurar la latència (un plugin per pas, al fil de missatges; entre l'un i l'altre la finestra respon) ----
    void startMeasure()
    {
        queue.clear();
        for (int i : shown) if (needsMeasure (all.getReference (i))) queue.push_back (i);
        if (queue.empty()) return;
        measuring = true;
        qpos = 0;
        measureBtn.setButtonText ("Atura");
        startTimer (10);
    }
    void stopMeasure()
    {
        stopTimer();
        measuring = false;
        queue.clear();
        countText();
        plugins.repaint();
    }
    void timerCallback() override
    {
        if (inStep || ! measuring) return;
        if (qpos >= queue.size()) { stopMeasure(); return; }
        inStep = true;
        const auto d = all.getReference (queue[qpos++]);
        count.setText (juce::String::fromUTF8 ("Mesurant ") + juce::String ((int) qpos) + " de " + juce::String ((int) queue.size()) + ": " + d.name,
                       juce::dontSendNotification);
        if (auto* p = getPeer()) p->performAnyPendingRepaintsNow();
        if (rack.measureLatency (d) < 0) failedIds.add (d.createIdentifierString());
        plugins.repaint();
        inStep = false;
    }

    void chooseMaker (int row)
    {
        if (row < 0 || row >= (int) makerRows.size() || makerRows[(size_t) row].key == maker) return;
        maker = makerRows[(size_t) row].key;
        settings.setValue ("pluginBrowserMaker", maker);
        refresh();
    }

    // ---- Triar ------------------------------------------------------------------------------------------
    void pickSelected()
    {
        if (inStep) return;                            // (mentre s'obre un plugin per mesurar-lo)
        const int row = plugins.getSelectedRow();
        if (row < 0 || row >= (int) shown.size()) return;
        const juce::PluginDescription d = all.getReference (shown[(size_t) row]);
        const auto id = d.createIdentifierString();
        recents.removeString (id);
        recents.insert (0, id);
        while (recents.size() > 16) recents.remove (recents.size() - 1);
        settings.setValue ("recentPlugins", recents.joinIntoString ("\n"));
        settings.saveIfNeeded();
        if (onPick) onPick (d);
    }
    void cancel() { if (! inStep && onCancel) onCancel(); }

    // ↑ ↓ (i pàgina amunt / avall) des de la cerca mouen la llista de plugins
    bool keyPressed (const juce::KeyPress& k, juce::Component*) override
    {
        const int n = (int) shown.size();
        if (n == 0) return false;
        int row = plugins.getSelectedRow();
        const int page = std::max (1, plugins.getHeight() / plugins.getRowHeight() - 1);
        if (k == juce::KeyPress::downKey) row = std::min (n - 1, row + 1);
        else if (k == juce::KeyPress::upKey) row = std::max (0, row - 1);
        else if (k == juce::KeyPress::pageDownKey) row = std::min (n - 1, row + page);
        else if (k == juce::KeyPress::pageUpKey) row = std::max (0, row - page);
        else return false;
        plugins.selectRow (row);
        return true;
    }
    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k == juce::KeyPress::escapeKey) { cancel(); return true; }
        return false;
    }

    struct MakerRow { juce::String key, label; int n; };

    struct MakerModel : juce::ListBoxModel
    {
        PluginBrowser* owner = nullptr;
        int getNumRows() override { return (int) owner->makerRows.size(); }
        void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
        {
            if (row < 0 || row >= getNumRows()) return;
            const auto& m = owner->makerRows[(size_t) row];
            if (selected) { g.setColour (wingui::wingAccent.withAlpha (0.45f)); g.fillRect (0, 0, w, h); }
            g.setColour (m.key == kRecents ? wingui::dcaCol : wingui::text);
            g.setFont (wingui::font (13.0f, m.key.isEmpty() || m.key == kRecents));
            g.drawText (m.label, 8, 0, w - 52, h, juce::Justification::centredLeft, true);
            g.setColour (wingui::dimText);
            g.setFont (wingui::font (11.0f));
            g.drawText (juce::String (m.n), w - 46, 0, 38, h, juce::Justification::centredRight);
        }
        void selectedRowsChanged (int row) override { owner->chooseMaker (row); }
    };

    struct PluginModel : juce::ListBoxModel
    {
        PluginBrowser* owner = nullptr;
        int getNumRows() override { return (int) owner->shown.size(); }
        void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
        {
            if (row < 0 || row >= getNumRows()) return;
            const auto& d = owner->all.getReference (owner->shown[(size_t) row]);
            if (selected) { g.setColour (wingui::wingAccent.withAlpha (0.45f)); g.fillRect (0, 0, w, h); }
            else if (row % 2 == 1) { g.setColour (juce::Colours::white.withAlpha (0.025f)); g.fillRect (0, 0, w, h); }
            auto r = juce::Rectangle<int> (0, 0, w, h).reduced (10, 0);
            g.setFont (wingui::font (11.0f, true));
            g.setColour (d.pluginFormatName == "VST3" ? wingui::mtxCol : wingui::busCol);
            g.drawText (formatName (d), r.removeFromRight (42), juce::Justification::centredRight);
            // la latència (si se sap)
            const double ms = owner->rack.latencyMs (d);
            const bool failed = ms < 0.0 && owner->failedIds.contains (d.createIdentifierString());
            g.setColour (failed ? wingui::dimText.withAlpha (0.5f) : latui::colour (ms));
            g.setFont (wingui::font (12.0f, ms > latui::kRedMs));
            g.drawText (failed ? juce::String::fromUTF8 ("no s'obre") : latui::text (ms), r.removeFromRight (70), juce::Justification::centredRight);
            // el fabricant (si no és el que ja hi ha triat) i la categoria
            const bool showMaker = owner->maker.isEmpty() || owner->maker == kRecents;
            juce::String info = showMaker ? makerOf (d) : juce::String();
            if (d.category.isNotEmpty()) info << (info.isNotEmpty() ? juce::String::fromUTF8 ("  ·  ") : juce::String()) << d.category.replace ("|", " / ");
            g.setFont (wingui::font (11.0f));
            g.setColour (wingui::dimText);
            const int iw = std::min (r.getWidth() / 2, 260);
            g.drawText (info, r.removeFromRight (iw), juce::Justification::centredRight, true);
            g.setColour (wingui::text);
            g.setFont (wingui::font (14.0f));
            g.drawText (d.name, r.withTrimmedRight (8), juce::Justification::centredLeft, true);
        }
        void listBoxItemDoubleClicked (int, const juce::MouseEvent&) override { owner->pickSelected(); }
        void returnKeyPressed (int) override { owner->pickSelected(); }
        void selectedRowsChanged (int) override { owner->addBtn.setEnabled (owner->plugins.getSelectedRow() >= 0); }
    };

    PluginCatalog& rack;
    juce::PropertiesFile& settings;
    std::function<void (const juce::PluginDescription&)> onPick;
    std::function<void()> onCancel;
    m32ui::LookAndFeel laf;
    juce::Array<juce::PluginDescription> all;
    juce::StringArray recents;
    std::vector<MakerRow> makerRows;
    std::vector<int> shown;
    juce::String maker;                                    // "" = tots; kRecents; o el nom del fabricant
    juce::TextEditor search;
    juce::ComboBox formatBox;
    MakerModel makerModel;
    PluginModel plugModel;
    juce::ListBox makers, plugins;
    juce::Label count;
    juce::TextButton addBtn, cancelBtn, measureBtn;
    std::vector<int> queue;
    size_t qpos = 0;
    bool measuring = false, inStep = false;
    juce::StringArray failedIds;
    juce::Rectangle<int> makersTitle, pluginsTitle;
};

class PluginBrowserWindow : public juce::DocumentWindow
{
public:
    PluginBrowserWindow (const juce::String& title, PluginCatalog& r, juce::PropertiesFile& s,
                         std::function<void (const juce::PluginDescription&)> picked, std::function<void()> closed)
        : juce::DocumentWindow (title, wingui::bg, juce::DocumentWindow::closeButton), onClosed (std::move (closed))
    {
        setUsingNativeTitleBar (true);
        view = new PluginBrowser (r, s, std::move (picked), [this] { closeButtonPressed(); });
        setContentOwned (view, true);
        setResizable (true, false);
        setResizeLimits (560, 360, 2000, 1600);
        centreWithSize (getWidth(), getHeight());
        setVisible (true);
        toFront (true);
        juce::Component::SafePointer<PluginBrowser> sp (view);
        juce::MessageManager::callAsync ([sp] { if (sp != nullptr) sp->focusSearch(); });
    }
    void closeButtonPressed() override { if (onClosed) onClosed(); }
    void activeWindowStatusChanged() override { if (isActiveWindow() && view != nullptr) view->focusSearch(); }

private:
    PluginBrowser* view = nullptr;
    std::function<void()> onClosed;
};
