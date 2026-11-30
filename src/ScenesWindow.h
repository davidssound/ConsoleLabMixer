// ScenesWindow.h - Les escenes del xou (menú Escenes): la finestra i l'indicador de la barra de dalt.
//
//   A dalt, sempre: ◀ ANTERIOR, GO ▶, l'escena d'ara, el timecode que arriba i SEGUEIX EL TIMECODE.
//   ESCENES          la llista (escenes i, a dins, les parts), els botons (+ ESCENA, + PART, DESA AQUÍ, CRIDA, ▲ ▼,
//                    ESBORRA) i, de la triada, el nom, el Program Change (una escena) o el timecode i l'abast (una part:
//                    una graella de tires × mòduls, ModGrid)
//   RECALL SAFE      el que les escenes no toquen: una graella (TOTES i cada tira) i les seccions globals
//   MIDI · TIMECODE  el dispositiu MIDI, el canal, el Program Change i el MSC; l'entrada de l'LTC i on mira el timecode
//
// El que fa el so és a core/mixer/Scenes.h (la llista, cridar, el timecode) i a Session (el MIDI i l'LTC). S'inclou a
// MixerMain.cpp, dins del seu espai de noms, després de Session (en fa servir les eines: U, S, kindName...).
#pragma once

namespace sc = mixer::scenes;

// "2.3  Cançó · Pont" (o "cap")
inline juce::String cueText (const Session& s)
{
    if (! sc::valid (s.model, s.cueSong, s.cueSub)) return U ("cap");
    return juce::String (s.cueSong + 1) + "." + juce::String (s.cueSub + 1) + "  " + S (sc::songName (s.model, s.cueSong)) + U ("  ·  ")
         + S (sc::subName (s.model, s.cueSong, s.cueSub));
}
// "01:02:03:04  25 fps · LTC" (o "sense timecode")
inline juce::String tcText (const Session& s)
{
    if (s.tcSource == 0) return U ("sense timecode");
    return S (mixer::tc::text (s.tcNow)) + "  " + mixer::tc::rateName (s.tcNow.rate) + U (" fps · ") + (s.tcSource == 1 ? "LTC" : "MTC")
         + (s.tcRunning() ? juce::String() : U (" (aturat)"));
}

// Una graella de tires × mòduls (l'abast d'una part o el RECALL SAFE). head: els títols i la fila TOTES (fixa, a dalt);
// si no, una fila per tira (dins d'un Viewport). Clic a una casella: l'encén o l'apaga (arrossegant, les altres igual);
// al nom: la fila sencera; al títol d'una columna: aquell mòdul a TOTES.
//   inherit   (el SAFE) la fila TOTES val per a totes: a les tires es veu més fosc
//   si no     (l'abast) TOTES canvia totes les tires; cada una pot tenir els seus. Si alguna és diferent, la casella de
//             TOTES té un punt
// marked: el que és SAFE (a l'abast: no canviarà), amb una S taronja.
class ModGrid : public juce::Component, public juce::TooltipClient
{
public:
    static constexpr int kNameW = 160, kRowH = 22, kHeadH = 18;
    using M = mixer::Model;
    bool head = false, inherit = false;
    juce::Colour onCol { wingAccent };
    juce::String allName { U ("TOTES LES TIRES") };
    std::vector<int> ids;
    std::function<unsigned()> getAll;
    std::function<void (unsigned)> setAll;
    std::function<unsigned (int)> getRow;
    std::function<void (int, unsigned)> setRow;
    std::function<unsigned (int)> marked;                    // (id 0: el de TOTES)
    std::function<juce::String (int)> rowName;
    std::function<juce::Colour (int)> rowColour;

    int preferredHeight() const { return head ? kHeadH + kRowH : (int) ids.size() * kRowH + 2; }
    int colW() const { return std::clamp ((getWidth() - kNameW) / M::kModules, 26, 70); }
    // Torna a llegir els valors; si han canviat, es repinta
    void refresh()
    {
        std::vector<unsigned> v;
        v.push_back (getAll ? getAll() : 0u);
        v.push_back (marked ? marked (0) : 0u);
        for (int id : ids) { v.push_back (getRow ? getRow (id) : 0u); v.push_back (marked ? marked (id) : 0u); }
        if (v != vals) { vals = std::move (v); repaint(); }
    }

    void paint (juce::Graphics& g) override
    {
        const int cw = colW();
        int y = 0;
        if (head)
        {
            g.setFont (font (9.5f, true));
            g.setColour (dimText);
            for (int k = 0; k < M::kModules; ++k)
                g.drawFittedText (modShort (k), kNameW + k * cw, 0, cw, kHeadH, juce::Justification::centred, 1, 0.7f);
            y = kHeadH;
        }
        const unsigned all = at (0), allMark = at (1);
        const int n = head ? 1 : (int) ids.size();
        for (int r = 0; r < n; ++r, y += kRowH)
        {
            const int id = head ? 0 : ids[(size_t) r];
            const unsigned own = head ? all : at (2 + 2 * (size_t) r), mark = head ? allMark : at (3 + 2 * (size_t) r);
            if (! head && (r & 1) != 0) { g.setColour (juce::Colours::white.withAlpha (0.025f)); g.fillRect (0, y, kNameW + M::kModules * cw, kRowH); }
            g.setColour (head ? text : (rowColour ? rowColour (id) : text));
            g.setFont (font (head ? 11.5f : 11.0f, head));
            g.drawFittedText (head ? allName : (rowName ? rowName (id) : juce::String (id)), 6, y, kNameW - 10, kRowH, juce::Justification::centredLeft, 1, 0.8f);
            unsigned mixed = 0;
            if (head && ! inherit) for (size_t i = 0; i < ids.size(); ++i) mixed |= at (2 + 2 * i) ^ all;
            for (int k = 0; k < M::kModules; ++k)
            {
                const unsigned bit = M::kModOrder[k];
                auto c = juce::Rectangle<float> ((float) (kNameW + k * cw), (float) y, (float) cw, (float) kRowH).reduced (2.0f, 2.5f);
                const bool on = (own & bit) != 0, inh = ! head && inherit && (all & bit) != 0;
                g.setColour (on ? onCol : inh ? onCol.withAlpha (0.38f) : juce::Colours::black.withAlpha (0.28f));
                g.fillRoundedRectangle (c, 2.5f);
                g.setColour (grid.withAlpha (0.8f));
                g.drawRoundedRectangle (c, 2.5f, 1.0f);
                if (mixed & bit) { g.setColour (on ? juce::Colours::black.withAlpha (0.6f) : onCol); g.fillEllipse (c.getRight() - 7.0f, c.getY() + 2.0f, 4.0f, 4.0f); }
                if ((mark & bit) != 0 && (on || inh || inherit))
                {
                    g.setColour (safeCol); g.drawRoundedRectangle (c.reduced (0.5f), 2.5f, 1.6f);
                    if (! inherit) { g.setFont (font (10.0f, true)); g.drawText ("S", c, juce::Justification::centred); }
                }
            }
        }
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        const auto [r, k] = hit (e.getPosition());
        painting = false;
        if (k == -2) return;
        if (head && r < 0 && k >= 0) { if (setAll) setAll (at (0) ^ M::kModOrder[k]); refresh(); return; }  // un títol
        if (r < 0) return;
        const unsigned cur = rowValue (r);
        if (k < 0) { setValue (r, cur != 0 ? 0u : (unsigned) M::ModAll); refresh(); return; }   // el nom
        paintOn = (cur & M::kModOrder[k]) == 0;
        painting = true;
        apply (r, k);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! painting) return;
        const auto [r, k] = hit (e.getPosition());
        if (r >= 0 && k >= 0) apply (r, k);
    }
    void mouseUp (const juce::MouseEvent&) override { painting = false; }
    juce::String getTooltip() override
    {
        const auto [r, k] = hit (getMouseXYRelative());
        if (k == -2 || r == -2) return {};
        if (k < 0) return r >= 0 ? U ("Clic: la fila sencera (tot o res)") : juce::String();
        return modLong (k) + ": " + modTip (k) + (head && r < 0 ? U (". Clic: a TOTES") : juce::String());
    }

private:
    std::vector<unsigned> vals;
    bool painting = false, paintOn = true;
    unsigned at (size_t i) const { return i < vals.size() ? vals[i] : 0u; }
    // (fila: 0... les de la graella, -1: els títols; columna: el mòdul, -1: el nom)
    std::pair<int, int> hit (juce::Point<int> p) const
    {
        const int cw = colW();
        int y = p.y;
        auto col = [&] { const int k = (p.x - kNameW) / cw; return p.x < kNameW ? -1 : k < M::kModules ? k : -2; };
        if (head) { if (y < kHeadH) return { -1, col() }; y -= kHeadH; }
        const int r = y / kRowH, n = head ? 1 : (int) ids.size();
        if (y < 0 || r >= n) return { -2, -1 };
        return { r, col() };
    }
    unsigned rowValue (int r) const { return head ? at (0) : at (2 + 2 * (size_t) r); }
    void setValue (int r, unsigned v)
    {
        if (head) { if (setAll) setAll (v); }
        else if (setRow) setRow (ids[(size_t) r], v);
    }
    void apply (int r, int k)
    {
        if (k < 0) return;
        const unsigned cur = rowValue (r), bit = M::kModOrder[k];
        if (((cur & bit) != 0) == paintOn) return;
        setValue (r, paintOn ? cur | bit : cur & ~bit);
        refresh();
    }
};

class ScenesPanel : public juce::Component, private juce::Timer, private juce::ListBoxModel
{
public:
    explicit ScenesPanel (Session& s) : ses (s)
    {
        setLookAndFeel (&laf);
        // ---- a dalt ----
        backBtn.setButtonText (U ("◀ ANTERIOR"));
        backBtn.setTooltip (U ("La part d'abans (⇧⌘G)"));
        backBtn.onClick = [this] { ses.back(); };
        goBtn.setButtonText (U ("GO ▶"));
        goBtn.setTooltip (U ("La part següent; a l'última, la primera de l'escena següent (⌘G)"));
        goBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2f6b45));
        goBtn.onClick = [this] { ses.go(); };
        followBtn.setButtonText (U ("SEGUEIX EL TIMECODE"));
        followBtn.setClickingTogglesState (true);
        followBtn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff2f6b45));
        followBtn.setTooltip (U ("Encès: quan arriba timecode, les parts que hi tenen hora es criden soles"));
        followBtn.onClick = [this] { ses.setTcFollow (followBtn.getToggleState()); };
        for (auto* b : { &backBtn, &goBtn, &followBtn }) addAndMakeVisible (*b);
        const char* tabNames[] = { "ESCENES", "RECALL SAFE", "MIDI  ·  TIMECODE" };
        for (int k = 0; k < 3; ++k)
        {
            tabs[k].setButtonText (U (tabNames[k]));
            tabs[k].setColour (juce::TextButton::buttonOnColourId, wingAccent);
            tabs[k].onClick = [this, k] { setTab (k); };
            addAndMakeVisible (tabs[k]);
        }

        // ---- ESCENES ----
        list.setModel (this);
        list.setRowHeight (24);
        list.setColour (juce::ListBox::backgroundColourId, m32ui::graphBg);
        addChildComponent (list);
        auto btn = [this] (juce::TextButton& b, const juce::String& t, const juce::String& tip, std::function<void()> f)
        {
            b.setButtonText (t); b.setTooltip (tip); b.onClick = std::move (f); addChildComponent (b); listButtons.push_back (&b);
        };
        btn (addSongBtn, U ("+ ESCENA"), U ("Una escena nova al final (una cançó), amb una part: la taula d'ara, sense res a l'abast (tria què crida)"), [this] { const int k = ses.addSong(); select (k, 0); });
        btn (addPartBtn, U ("+ PART"), U ("Una part nova (sub-escena) després de la triada, amb la taula d'ara i sense res a l'abast (tria què crida)"), [this] { addPart(); });
        btn (storeBtn, U ("DESA AQUÍ"), U ("Desa la taula d'ara a la part triada (substitueix la que hi havia)"), [this] { storeHere(); });
        btn (recallBtn, U ("CRIDA"), U ("Crida la part triada (una escena: la seva primera part). També amb doble clic"), [this] { recallSel(); });
        btn (upBtn, U ("▲"), U ("Puja-la (les que tenen timecode van sempre per l'ordre de l'hora)"), [this] { move (-1); });
        btn (downBtn, U ("▼"), U ("Baixa-la (les que tenen timecode van sempre per l'ordre de l'hora)"), [this] { move (1); });
        btn (delBtn, U ("ESBORRA"), U ("Esborra la part triada (o l'escena sencera)"), [this] { removeSel(); });
        delBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff5a2420));
        recallBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2f6b45));

        auto lbl = [this] (juce::Label& l, const juce::String& t, std::vector<juce::Component*>& group)
        {
            l.setText (t, juce::dontSendNotification);
            l.setFont (font (11.0f, true));
            l.setColour (juce::Label::textColourId, dimText);
            addChildComponent (l); group.push_back (&l);
        };
        lbl (nameLbl, U ("NOM"), detail);
        nameEd.onTextChange = [this]
        {
            if (sel.first < 0) return;
            if (sel.second < 0) sc::setSongName (ses.model, sel.first, nameEd.getText().toStdString());
            else sc::setSubName (ses.model, sel.first, sel.second, nameEd.getText().toStdString());
            ses.changed();
        };
        addChildComponent (nameEd); detail.push_back (&nameEd);
        lbl (pcLbl, U ("PROGRAM CHANGE"), songOnly);
        pcEd.setInputRestrictions (5, "0123456789");
        pcEd.setTextToShowWhenEmpty (U ("la posició"), dimText);
        pcEd.onTextChange = [this] { if (sel.first >= 0) { sc::setProgram (ses.model, sel.first, pcEd.getText().getIntValue()); ses.changed(); showInfo(); } };
        addChildComponent (pcEd); songOnly.push_back (&pcEd);
        pcInfo.setFont (font (11.0f)); pcInfo.setColour (juce::Label::textColourId, dimText);
        pcInfo.setJustificationType (juce::Justification::topLeft);
        addChildComponent (pcInfo); songOnly.push_back (&pcInfo);

        lbl (tcLbl, U ("TIMECODE"), partOnly);
        tcEd.setInputRestrictions (11, "0123456789:;.");
        tcEd.setTextToShowWhenEmpty (U ("hh:mm:ss:ff (buit: sense)"), dimText);
        tcEd.setTooltip (U ("Les parts s'ordenen soles per l'hora (en acabar d'escriure-la); les que no en tenen van darrere de la d'abans"));
        tcEd.onTextChange = [this] { setTcFromEditor(); };
        tcEd.onFocusLost = tcEd.onReturnKey = [this]
        {
            if (! validTc) return;
            tcEd.setText (S (sc::tcText (ses.model, sel.first, sel.second)), false);
            sortList();
        };
        addChildComponent (tcEd); partOnly.push_back (&tcEd);
        tcNowBtn.setButtonText (U ("ARA"));
        tcNowBtn.setTooltip (U ("Posa-hi el timecode que arriba ara"));
        tcNowBtn.onClick = [this] { if (ses.tcSource != 0) { tcEd.setText (S (mixer::tc::text (ses.tcNow)), true); sortList(); } };
        addChildComponent (tcNowBtn); partOnly.push_back (&tcNowBtn);
        tcInfo.setFont (font (11.0f)); tcInfo.setColour (juce::Label::textColourId, dimText);
        addChildComponent (tcInfo); partOnly.push_back (&tcInfo);

        lbl (scopeLbl, U ("ABAST: QUÈ CRIDA"), partOnly);
        auto glob = [this] (juce::ToggleButton& t, const juce::String& name, const juce::String& tip)
        {
            t.setButtonText (name); t.setTooltip (tip); t.onClick = [this] { saveScope(); };
            addChildComponent (t); partOnly.push_back (&t);
        };
        glob (outsT, U ("E/S (SORTIDES)"), U ("Què surt per cada sortida física"));
        glob (monT, U ("MONITOR"), U ("La configuració del monitor (font, nivell, DIM, MONO...)"));
        glob (recT, U ("GRAVACIÓ"), U ("Les fonts de gravar"));
        scopeHelp.setFont (font (11.0f)); scopeHelp.setColour (juce::Label::textColourId, dimText);
        scopeHelp.setText (U ("Què crida de cada tira. TOTES les canvia totes; cada tira pot tenir els seus. S: és SAFE (no canviarà)."),
                           juce::dontSendNotification);
        addChildComponent (scopeHelp); partOnly.push_back (&scopeHelp);
        for (auto* g : { &scopeHead, &scopeBody })
        {
            g->getAll = [this] { return scopeCache.mods; };
            g->setAll = [this] (unsigned v)
            {
                auto nw = scopeCache;
                const unsigned diff = nw.mods ^ v;
                for (auto& e : nw.strips) e.second = (e.second & ~diff) | (v & diff);
                nw.mods = v;
                putScope (nw);
            };
            g->getRow = [this] (int id) { return scopeCache.of (id); };
            g->setRow = [this] (int id, unsigned v) { auto nw = scopeCache; nw.strips[id] = v; putScope (nw); };
            g->marked = [this] (int id) { return id == 0 ? ses.model.globalSafeMods() : ses.model.safeOf (id); };
        }
        for (auto* g : { &scopeHead, &scopeBody }) g->onCol = juce::Colour (0xff3d7fc4);
        scopeHead.head = true;
        addChildComponent (scopeHead); partOnly.push_back (&scopeHead);
        scopeView.setViewedComponent (&scopeBody, false);
        scopeView.setScrollBarsShown (true, false);
        addChildComponent (scopeView); partOnly.push_back (&scopeView);
        songInfo.setFont (font (12.0f)); songInfo.setColour (juce::Label::textColourId, text);
        songInfo.setJustificationType (juce::Justification::topLeft);
        addChildComponent (songInfo); songOnly.push_back (&songInfo);
        empty.setFont (font (13.0f)); empty.setColour (juce::Label::textColourId, dimText);
        empty.setJustificationType (juce::Justification::topLeft);
        empty.setText (U ("Encara no hi ha escenes. + ESCENA en fa una amb la taula d'ara (la seva primera part); + PART, una "
                          "altra part de la mateixa escena.\n\nCada part és una foto de la taula, amb el seu abast (què crida) i, si "
                          "vols, l'hora de timecode que la fa saltar."), juce::dontSendNotification);
        addChildComponent (empty);

        // ---- RECALL SAFE ----
        safeHelp.setFont (font (12.0f)); safeHelp.setColour (juce::Label::textColourId, dimText);
        safeHelp.setJustificationType (juce::Justification::topLeft);
        safeHelp.setText (U ("El que és SAFE no canvia quan es crida una escena, encara que sigui a l'abast. La fila TOTES val per a "
                             "totes les tires (p. ex. tots els MUTE); a sota, cada tira (també el botó SAFE de la pàgina CANAL)."),
                          juce::dontSendNotification);
        addChildComponent (safeHelp); safePage.push_back (&safeHelp);
        auto gsafe = [this] (juce::ToggleButton& t, const juce::String& name, const char* key)
        {
            t.setButtonText (name);
            t.onClick = [this, &t, key] { ses.model.setGlobalSafe (key, t.getToggleState()); ses.changed(); };
            addChildComponent (t); safePage.push_back (&t);
        };
        gsafe (safeOuts, U ("E/S (SORTIDES)"), "outs");
        gsafe (safeMon, U ("MONITOR"), "mon");
        gsafe (safeRec, U ("GRAVACIÓ"), "rec");
        allSafeBtn.setButtonText (U ("TOT SAFE"));
        allSafeBtn.setTooltip (U ("Totes les tires, senceres"));
        allSafeBtn.onClick = [this] { for (int id : ses.model.stripIds()) ses.model.setSafe (id, true); ses.changed(); refreshGrids(); };
        noSafeBtn.setButtonText (U ("CAP SAFE"));
        noSafeBtn.setTooltip (U ("Cap tira ni cap mòdul (les E/S, el monitor i la gravació es queden com són)"));
        noSafeBtn.onClick = [this] { for (int id : ses.model.stripIds()) ses.model.setSafe (id, false); ses.model.setGlobalSafeMods (0); ses.changed(); refreshGrids(); };
        for (auto* b : { &allSafeBtn, &noSafeBtn }) { addChildComponent (*b); safePage.push_back (b); }
        for (auto* g : { &safeHead, &safeBody })
        {
            g->inherit = true;
            g->onCol = safeCol;
            g->getAll = [this] { return ses.model.globalSafeMods(); };
            g->setAll = [this] (unsigned v) { ses.model.setGlobalSafeMods (v); ses.changed(); };
            g->getRow = [this] (int id) { return ses.model.safeMods (id); };
            g->setRow = [this] (int id, unsigned v) { ses.model.setSafeMods (id, v); ses.changed(); };
        }
        safeHead.head = true;
        addChildComponent (safeHead); safePage.push_back (&safeHead);
        safeView.setViewedComponent (&safeBody, false);
        safeView.setScrollBarsShown (true, false);
        addChildComponent (safeView); safePage.push_back (&safeView);

        // ---- MIDI · TIMECODE ----
        auto mlbl = [this] (juce::Label& l, const juce::String& t)
        {
            l.setText (t, juce::dontSendNotification); l.setFont (font (11.0f, true)); l.setColour (juce::Label::textColourId, dimText);
            addChildComponent (l); midiPage.push_back (&l);
        };
        mlbl (midiLbl, U ("ENTRADA MIDI"));
        mlbl (chLbl, U ("CANAL"));
        mlbl (ltcLbl, U ("LTC: ENTRADA DE LA TARGETA"));
        mlbl (chaseLbl, U ("EL TIMECODE MIRA"));
        midiBox.onChange = [this]
        {
            const int i = midiBox.getSelectedItemIndex();
            ses.setMidiInput (i <= 0 ? juce::String() : i == 1 ? juce::String ("*") : midiIds[i - 2]);
        };
        chBox.addItem (U ("Tots"), 1);
        for (int c = 1; c <= 16; ++c) chBox.addItem (juce::String (c), c + 1);
        chBox.onChange = [this] { ses.setMidiChannel (chBox.getSelectedId() - 1); };
        pcT.setButtonText (U ("PROGRAM CHANGE: crida una escena"));
        pcT.onClick = [this] { ses.setPcOn (pcT.getToggleState()); };
        mscT.setButtonText (U ("MSC (MIDI Show Control): GO amb el número de part"));
        mscT.onClick = [this] { ses.setMscOn (mscT.getToggleState()); };
        ltcBox.onChange = [this] { ses.setLtcInput (ltcBox.getSelectedId() - 2); };
        chaseBox.addItem (U ("Les parts de l'escena d'ara"), 1);
        chaseBox.addItem (U ("Tot el xou"), 2);
        chaseBox.onChange = [this] { sc::setWholeShow (ses.model, chaseBox.getSelectedId() == 2); ses.changed(); sortList(); };
        rescanMidi.setButtonText (U ("TORNA A MIRAR"));
        rescanMidi.setTooltip (U ("Torna a mirar quins dispositius MIDI hi ha"));
        rescanMidi.onClick = [this] { fillMidi(); ses.setMidiInput (ses.midiInput()); };
        for (juce::Component* c : std::initializer_list<juce::Component*> { &midiBox, &chBox, &pcT, &mscT, &ltcBox, &chaseBox, &rescanMidi, &midiInfo, &midiHelp })
        { addChildComponent (*c); midiPage.push_back (c); }
        midiInfo.setFont (font (12.0f)); midiInfo.setColour (juce::Label::textColourId, text);
        midiInfo.setJustificationType (juce::Justification::topLeft);
        midiHelp.setFont (font (11.5f)); midiHelp.setColour (juce::Label::textColourId, dimText);
        midiHelp.setJustificationType (juce::Justification::topLeft);
        midiHelp.setText (U ("PROGRAM CHANGE n (1-128; amb el banc, CC 0, de 128 en 128) crida l'escena que té aquest número o, si no "
                             "en té cap de posat, la de la posició n, i en crida la primera part.\n"
                             "MSC GO amb el cue \"3\" crida l'escena 3 (la primera part); \"3.2\", la part 2 de l'escena 3; GO sense número, "
                             "la següent. Serveix qualsevol número de dispositiu.\n"
                             "MTC (quarts de fotograma i fotograma sencer) arriba per la mateixa entrada MIDI; l'LTC, per una entrada "
                             "de la targeta (no la facis servir en cap canal). Es reconeixen 24, 25, 29,97 DF i 30 fps.\n"
                             "Quan corre el timecode i SEGUEIX EL TIMECODE és encès, salta la part amb l'hora més alta que ja ha "
                             "passat: només de l'escena d'ara (cada cançó amb el seu timecode, p. ex. des de 00:00:00:00) o de tot "
                             "el xou (cada cançó a una hora diferent). Cridar una part a mà mana fins que el timecode arriba a la següent."),
                          juce::dontSendNotification);

        setTab (0);
        sync (true);
        startTimerHz (10);
    }
    ~ScenesPanel() override { list.setModel (nullptr); setLookAndFeel (nullptr); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (m32ui::panel);
        // l'escena d'ara i el timecode
        auto a = top;
        g.setColour (dimText); g.setFont (font (10.5f, true));
        g.drawText (U ("ARA"), cueArea.withHeight (14), juce::Justification::topLeft);
        g.drawText (U ("TIMECODE"), tcArea.withHeight (14), juce::Justification::topLeft);
        g.setColour (sc::valid (ses.model, ses.cueSong, ses.cueSub) ? text : dimText); g.setFont (font (17.0f, true));
        g.drawFittedText (cueText (ses), cueArea.withTrimmedTop (14), juce::Justification::centredLeft, 1);
        g.setColour (ses.tcRunning() ? juce::Colour (0xff4cc38a) : dimText);
        g.setFont (juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 17.0f, juce::Font::bold)));
        g.drawFittedText (tcText (ses), tcArea.withTrimmedTop (14), juce::Justification::centredLeft, 1);
        g.setColour (grid);
        g.drawHorizontalLine (a.getBottom() + 4, 8.0f, (float) getWidth() - 8.0f);
        if (tab == 0 && sel.first >= 0)
        {
            g.setColour (grid);
            g.drawVerticalLine (list.getRight() + 9, (float) list.getY(), (float) getHeight() - 10.0f);
        }
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (10, 8);
        top = r.removeFromTop (44);
        auto t = top;
        backBtn.setBounds (t.removeFromLeft (110).reduced (0, 4));
        t.removeFromLeft (6);
        goBtn.setBounds (t.removeFromLeft (110).reduced (0, 4));
        t.removeFromLeft (14);
        followBtn.setBounds (t.removeFromRight (170).reduced (0, 6));
        t.removeFromRight (10);
        tcArea = t.removeFromRight (280);
        cueArea = t;
        r.removeFromTop (10);
        auto tabRow = r.removeFromTop (28);
        for (auto& b : tabs) { b.setBounds (tabRow.removeFromLeft (150).reduced (0, 1)); tabRow.removeFromLeft (4); }
        r.removeFromTop (8);

        // ESCENES
        {
            auto a = r;
            auto left = a.removeFromLeft (390);
            auto b2 = left.removeFromBottom (28);
            auto b1 = left.removeFromBottom (30);
            left.removeFromBottom (4);
            list.setBounds (left);
            const int w1 = (b1.getWidth() - 12) / 4;
            for (auto* b : { &addSongBtn, &addPartBtn, &storeBtn, &recallBtn }) { b->setBounds (b1.removeFromLeft (w1).reduced (0, 2)); b1.removeFromLeft (4); }
            upBtn.setBounds (b2.removeFromLeft (44).reduced (0, 2));
            b2.removeFromLeft (4);
            downBtn.setBounds (b2.removeFromLeft (44).reduced (0, 2));
            delBtn.setBounds (b2.removeFromRight (110).reduced (0, 2));
            a.removeFromLeft (20);
            empty.setBounds (a.removeFromTop (120));
            a = r.withTrimmedLeft (410);
            nameLbl.setBounds (a.removeFromTop (16));
            nameEd.setBounds (a.removeFromTop (26).removeFromLeft (360));
            a.removeFromTop (10);
            auto songA = a, partA = a;
            pcLbl.setBounds (songA.removeFromTop (16));
            pcEd.setBounds (songA.removeFromTop (26).removeFromLeft (120));
            songA.removeFromTop (4);
            pcInfo.setBounds (songA.removeFromTop (34));
            songA.removeFromTop (8);
            songInfo.setBounds (songA.removeFromTop (60));
            tcLbl.setBounds (partA.removeFromTop (16));
            auto tr = partA.removeFromTop (26);
            tcEd.setBounds (tr.removeFromLeft (150));
            tr.removeFromLeft (6);
            tcNowBtn.setBounds (tr.removeFromLeft (60));
            tr.removeFromLeft (10);
            tcInfo.setBounds (tr);
            partA.removeFromTop (14);
            scopeLbl.setBounds (partA.removeFromTop (18));
            auto gr = partA.removeFromTop (24);
            const int gw = gr.getWidth() / 3;
            for (auto* tg : { &outsT, &monT, &recT }) tg->setBounds (gr.removeFromLeft (gw));
            partA.removeFromTop (4);
            scopeHelp.setBounds (partA.removeFromTop (18));
            placeGrid (scopeHead, scopeView, scopeBody, partA);
        }
        // RECALL SAFE
        {
            auto a = r;
            safeHelp.setBounds (a.removeFromTop (34));
            auto gr = a.removeFromTop (26);
            for (auto* tg : { &safeOuts, &safeMon, &safeRec }) tg->setBounds (gr.removeFromLeft (180));
            noSafeBtn.setBounds (gr.removeFromRight (100).reduced (0, 2));
            gr.removeFromRight (6);
            allSafeBtn.setBounds (gr.removeFromRight (110).reduced (0, 2));
            a.removeFromTop (10);
            placeGrid (safeHead, safeView, safeBody, a);
        }
        // MIDI · TIMECODE
        {
            auto a = r.withWidth (std::min (r.getWidth(), 820));
            auto row = [&] (juce::Label& l, juce::Component& c, int w)
            {
                auto x = a.removeFromTop (26);
                l.setBounds (x.removeFromLeft (220));
                c.setBounds (x.removeFromLeft (w).reduced (0, 1));
                a.removeFromTop (6);
                return x;
            };
            auto x = row (midiLbl, midiBox, 300);
            x.removeFromLeft (8);
            rescanMidi.setBounds (x.removeFromLeft (120).reduced (0, 1));
            row (chLbl, chBox, 100);
            pcT.setBounds (a.removeFromTop (24).withTrimmedLeft (220));
            mscT.setBounds (a.removeFromTop (24).withTrimmedLeft (220));
            a.removeFromTop (4);
            midiInfo.setBounds (a.removeFromTop (40).withTrimmedLeft (220));
            a.removeFromTop (10);
            row (ltcLbl, ltcBox, 200);
            row (chaseLbl, chaseBox, 260);
            a.removeFromTop (10);
            midiHelp.setBounds (a);
        }
    }

    void showTab (int k) { setTab (juce::jlimit (0, 2, k)); }
    void selectCue (int k, int j) { setTab (0); select (k, j); }            // (les captures)
    std::pair<int, int> selectedCue() const { return sel; }                 // (les proves)
    void syncForTest() { sync (false); }

private:
    // ---- les pestanyes ----
    void setTab (int k)
    {
        tab = k;
        for (int i = 0; i < 3; ++i) tabs[i].setToggleState (i == k, juce::dontSendNotification);
        list.setVisible (k == 0);
        for (auto* b : listButtons) b->setVisible (k == 0);
        for (auto* c : safePage) c->setVisible (k == 1);
        for (auto* c : midiPage) c->setVisible (k == 2);
        if (k == 2) fillMidi();
        showDetails();
        repaint();
    }

    // ---- la llista: les escenes i, a sota de cada una, les seves parts ----
    std::vector<std::pair<int, int>> rows;           // (escena, part; -1: la fila de l'escena)
    std::pair<int, int> sel { -1, -1 };
    int getNumRows() override { return (int) rows.size(); }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        if (row < 0 || row >= (int) rows.size()) return;
        const auto [k, j] = rows[(size_t) row];
        const auto& m = ses.model;
        const bool active = k == ses.cueSong && (j < 0 || j == ses.cueSub);
        if (selected) g.fillAll (wingAccent.withAlpha (0.35f));
        else if (j < 0) g.fillAll (juce::Colour (0xff1d2025));
        if (active && j >= 0) { g.setColour (juce::Colour (0xff4cc38a)); g.fillRect (0, 0, 4, h); }
        if (j < 0)
        {
            g.setColour (active ? juce::Colour (0xff4cc38a) : text); g.setFont (font (13.0f, true));
            g.drawText (juce::String (k + 1) + "   " + S (sc::songName (m, k)), 10, 0, w - 90, h, juce::Justification::centredLeft);
            g.setColour (dimText); g.setFont (font (11.0f));
            g.drawText ("PC " + juce::String (sc::program (m, k)), w - 84, 0, 76, h, juce::Justification::centredRight);
        }
        else
        {
            g.setColour (active ? juce::Colour (0xff4cc38a) : text); g.setFont (font (12.5f, active));
            g.drawText (juce::String (k + 1) + "." + juce::String (j + 1) + "   " + S (sc::subName (m, k, j)), 30, 0, w - 160, h, juce::Justification::centredLeft);
            const std::string t = sc::tcText (m, k, j);
            g.setColour (t.empty() ? dimText.withAlpha (0.5f) : juce::Colour (0xff8fc7ff));
            g.setFont (juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 12.0f, juce::Font::plain)));
            g.drawText (t.empty() ? juce::String (U ("—")) : S (t), w - 128, 0, 120, h, juce::Justification::centredRight);
        }
    }
    void selectedRowsChanged (int row) override
    {
        sel = row >= 0 && row < (int) rows.size() ? rows[(size_t) row] : std::pair<int, int> { -1, -1 };
        showDetails();
    }
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override
    {
        if (row >= 0 && row < (int) rows.size()) { const auto [k, j] = rows[(size_t) row]; ses.recallCue (k, std::max (0, j)); }
    }
    void returnKeyPressed (int) override { recallSel(); }
    void select (int k, int j)
    {
        rebuildRows();
        for (size_t i = 0; i < rows.size(); ++i)
            if (rows[i] == std::pair<int, int> { k, j }) { list.selectRow ((int) i); list.scrollToEnsureRowIsOnscreen ((int) i); return; }
        list.deselectAllRows();
    }
    std::string listSig() const
    {
        std::string s;
        const auto& m = ses.model;
        for (int k = 0; k < sc::count (m); ++k)
        {
            s += sc::songName (m, k) + "\x1f" + std::to_string (sc::program (m, k)) + "\x1e";
            for (int j = 0; j < sc::subCount (m, k); ++j) s += sc::subName (m, k, j) + "\x1f" + sc::tcText (m, k, j) + "\x1e";
            s += "\x1d";
        }
        return s;
    }
    void rebuildRows()
    {
        rows.clear();
        for (int k = 0; k < sc::count (ses.model); ++k)
        {
            rows.push_back ({ k, -1 });
            for (int j = 0; j < sc::subCount (ses.model, k); ++j) rows.push_back ({ k, j });
        }
        list.updateContent();
        list.repaint();
        builtList = listSig();
    }

    // ---- la triada ----
    void showDetails()
    {
        const bool any = tab == 0 && sel.first >= 0 && sc::song (ses.model, sel.first) != nullptr;
        const bool part = any && sel.second >= 0 && sc::valid (ses.model, sel.first, sel.second);
        for (auto* c : detail) c->setVisible (any);
        for (auto* c : songOnly) c->setVisible (any && ! part);
        for (auto* c : partOnly) c->setVisible (part);
        empty.setVisible (tab == 0 && sc::count (ses.model) == 0);
        storeBtn.setEnabled (part);
        recallBtn.setEnabled (any);
        addPartBtn.setEnabled (any);
        delBtn.setEnabled (any);
        upBtn.setEnabled (any); downBtn.setEnabled (any);
        if (! any) { repaint(); return; }
        const auto& m = ses.model;
        // (els camps que s'estan escrivint no es toquen: cada tecla canvia el xou i la llista es refà)
        auto put = [] (juce::TextEditor& e, const juce::String& t) { if (! e.hasKeyboardFocus (true)) e.setText (t, false); };
        put (nameEd, S (part ? sc::subName (m, sel.first, sel.second) : sc::songName (m, sel.first)));
        if (! part)
        {
            put (pcEd, sc::programIsAuto (m, sel.first) ? juce::String() : juce::String (sc::program (m, sel.first)));
            const int n = sc::subCount (m, sel.first);
            songInfo.setText (juce::String (n) + (n == 1 ? U (" part") : U (" parts")) + U (". CRIDA (o doble clic, o el Program Change) crida la primera."),
                              juce::dontSendNotification);
        }
        else
        {
            if (! tcEd.hasKeyboardFocus (true))
            {
                tcEd.setText (S (sc::tcText (m, sel.first, sel.second)), false);
                validTc = true;
                tcEd.applyColourToAllText (text);
            }
            scopeCache = sc::scope (m, sel.first, sel.second);
            outsT.setToggleState (scopeCache.outs, juce::dontSendNotification);
            monT.setToggleState (scopeCache.mon, juce::dontSendNotification);
            recT.setToggleState (scopeCache.rec, juce::dontSendNotification);
            refreshGrids();
        }
        showInfo();
        repaint();
    }
    void showInfo()
    {
        if (sel.first < 0) return;
        if (sel.second < 0)
        {
            const int pc = sc::program (ses.model, sel.first);
            pcInfo.setText (sc::programIsAuto (ses.model, sel.first) ? U ("Ara: ") + juce::String (pc) + U (" (la posició). Escriu-hi un número per fixar-lo.")
                                                                      : U ("Banc ") + juce::String ((pc - 1) / 128) + U (", programa ") + juce::String ((pc - 1) % 128 + 1) + ".",
                            juce::dontSendNotification);
        }
        else
            tcInfo.setText (validTc ? (sc::tcText (ses.model, sel.first, sel.second).empty() ? U ("Sense hora: només es crida a mà o pel MIDI.") : U ("Salta quan el timecode hi arriba."))
                                    : U ("No és una hora (hh:mm:ss:ff)."), juce::dontSendNotification);
        tcInfo.setColour (juce::Label::textColourId, validTc ? dimText : juce::Colour (0xffe5534b));
    }
    bool validTc = true;
    void setTcFromEditor()
    {
        if (sel.first < 0 || sel.second < 0) return;
        validTc = sc::setTc (ses.model, sel.first, sel.second, tcEd.getText().trim().toStdString());
        tcEd.setColour (juce::TextEditor::textColourId, validTc ? text : juce::Colour (0xffe5534b));
        tcEd.applyColourToAllText (validTc ? text : juce::Colour (0xffe5534b));
        if (validTc) ses.changed();
        showInfo();
    }
    // l'abast de la part triada (llegit a showDetails i a cada canvi)
    mixer::Model::Scope scopeCache;
    void saveScope()            // (les seccions globals)
    {
        auto s = scopeCache;
        s.outs = outsT.getToggleState(); s.mon = monT.getToggleState(); s.rec = recT.getToggleState();
        putScope (s);
    }
    void putScope (const mixer::Model::Scope& s)
    {
        if (sel.first < 0 || sel.second < 0 || ! sc::valid (ses.model, sel.first, sel.second)) return;
        sc::setScope (ses.model, sel.first, sel.second, s);
        scopeCache = sc::scope (ses.model, sel.first, sel.second);
        ses.changed();
    }

    // ---- els botons ----
    void addPart()
    {
        if (sel.first < 0) return;
        const int after = sel.second >= 0 ? sel.second : sc::subCount (ses.model, sel.first) - 1;
        const int j = ses.addPart (sel.first, after);
        if (j >= 0) select (sel.first, j);
    }
    void storeHere()
    {
        if (sel.first < 0 || sel.second < 0) return;
        const auto at = sel;
        juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, U ("Desa aquí"),
                                            U ("La taula d'ara substituirà la de la part ") + juce::String (at.first + 1) + "." + juce::String (at.second + 1) + " ("
                                                + S (sc::subName (ses.model, at.first, at.second)) + U ("). L'abast i el timecode es queden."),
                                            U ("Desa"), U ("Cancel·la"), this,
                                            juce::ModalCallbackFunction::create ([this, at] (int ok)
                                            {
                                                if (ok == 0 || ! sc::valid (ses.model, at.first, at.second)) return;
                                                ses.storeCue (at.first, at.second);
                                                ses.setCue (at.first, at.second);
                                                ses.changed();
                                            }));
    }
    // per l'hora de timecode (la triada la segueix)
    void sortList()
    {
        auto keep = sel;
        if (ses.sortCues (&keep)) select (keep.first, keep.second);
    }
    void recallSel() { if (sel.first >= 0) ses.recallCue (sel.first, std::max (0, sel.second)); }
    void move (int d)
    {
        auto& m = ses.model;
        const auto [k, j] = sel;
        if (k < 0) return;
        if (j < 0)
        {
            if (! sc::moveSong (m, k, k + d)) return;
            if (ses.cueSong == k) ses.setCue (k + d, ses.cueSub); else if (ses.cueSong == k + d) ses.setCue (k, ses.cueSub);
            sel = { k + d, -1 };
        }
        else
        {
            if (! sc::moveSub (m, k, j, j + d)) return;
            if (ses.cueSong == k) { if (ses.cueSub == j) ses.setCue (k, j + d); else if (ses.cueSub == j + d) ses.setCue (k, j); }
            sel = { k, j + d };
        }
        ses.changed();
        // (les que tenen timecode van per l'hora: una no passa per davant d'una d'hora més baixa)
        auto keep = sel;
        ses.sortCues (&keep);
        select (keep.first, keep.second);
    }
    void removeSel()
    {
        const auto at = sel;
        if (at.first < 0) return;
        const juce::String what = at.second < 0 ? U ("l'escena ") + juce::String (at.first + 1) + " (" + S (sc::songName (ses.model, at.first)) + U (") i totes les seves parts")
                                                : U ("la part ") + juce::String (at.first + 1) + "." + juce::String (at.second + 1) + " (" + S (sc::subName (ses.model, at.first, at.second)) + ")";
        juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, U ("Esborra"), U ("S'esborrarà ") + what + U (". No es pot desfer."),
                                            U ("Esborra"), U ("Cancel·la"), this,
                                            juce::ModalCallbackFunction::create ([this, at] (int ok)
                                            {
                                                if (ok == 0) return;
                                                auto& c = ses;
                                                if (at.second < 0)
                                                {
                                                    if (! sc::removeSong (c.model, at.first)) return;
                                                    if (c.cueSong == at.first) c.setCue (-1, -1); else if (c.cueSong > at.first) c.setCue (c.cueSong - 1, c.cueSub);
                                                }
                                                else
                                                {
                                                    if (! sc::removeSub (c.model, at.first, at.second)) return;
                                                    if (c.cueSong == at.first) { if (c.cueSub == at.second) c.setCue (-1, -1); else if (c.cueSub > at.second) c.setCue (c.cueSong, c.cueSub - 1); }
                                                }
                                                c.changed();
                                                rebuildRows();
                                                list.deselectAllRows();
                                            }));
    }

    // ---- les tires (a l'abast i a RECALL SAFE) ----
    std::string stripSig() const
    {
        std::string s;
        for (int id : ses.model.allOrder()) s += std::to_string (id) + ":" + ses.model.name (id) + ";";
        return s;
    }
    void rebuildStrips()
    {
        builtStrips = stripSig();
        const auto ids = ses.model.allOrder();
        for (auto* g : { &scopeHead, &scopeBody, &safeHead, &safeBody })
        {
            g->ids = ids;
            g->rowName = [this] (int id) { return kindName (ses.model.kind (id)) + "  " + S (ses.model.name (id)); };
            g->rowColour = [this] (int id) { return kindColour (ses.model.kind (id)).interpolatedWith (text, 0.5f); };
        }
        resized();
        showDetails();
    }
    // els títols i TOTES a dalt; les tires a sota, amb la barra de desplaçar
    static void placeGrid (ModGrid& head, juce::Viewport& view, ModGrid& body, juce::Rectangle<int> a)
    {
        const int w = std::min (a.getWidth(), ModGrid::kNameW + mixer::Model::kModules * 70 + 12);
        head.setBounds (a.removeFromTop (head.preferredHeight()).withWidth (w - 12));
        a.removeFromTop (2);
        view.setBounds (a.withWidth (w));
        body.setSize (w - 12, body.preferredHeight());
    }
    void refreshGrids() { for (auto* g : { &scopeHead, &scopeBody, &safeHead, &safeBody }) g->refresh(); }

    // ---- MIDI ----
    juce::StringArray midiIds;
    void fillMidi()
    {
        midiBox.clear (juce::dontSendNotification);
        midiIds.clear();
        midiBox.addItem (U ("Cap"), 1);
        midiBox.addItem (U ("Tots els dispositius"), 2);
        const juce::String cur = ses.midiInput();
        int pick = cur.isEmpty() ? 1 : cur == "*" ? 2 : 0;
        for (const auto& [id, name] : ses.midiDevices())                  // (els del motor)
        {
            midiIds.add (id);
            midiBox.addItem (name, midiIds.size() + 2);
            if (id == cur) pick = midiIds.size() + 2;
        }
        if (pick == 0) { midiIds.add (cur); midiBox.addItem (U ("(no hi és ara)"), midiIds.size() + 2); pick = midiIds.size() + 2; }
        midiBox.setSelectedId (pick, juce::dontSendNotification);
        chBox.setSelectedId (ses.midiChannel() + 1, juce::dontSendNotification);
        pcT.setToggleState (ses.pcOn(), juce::dontSendNotification);
        mscT.setToggleState (ses.mscOn(), juce::dontSendNotification);
        ltcBox.clear (juce::dontSendNotification);
        ltcBox.addItem (U ("Cap"), 1);
        for (int k = 0; k < std::max (ses.numIns(), ses.ltcInput() + 1); ++k) ltcBox.addItem ("IN " + juce::String (k + 1), k + 2);
        ltcBox.setSelectedId (ses.ltcInput() + 2, juce::dontSendNotification);
        chaseBox.setSelectedId (sc::wholeShow (ses.model) ? 2 : 1, juce::dontSendNotification);
    }

    // ---- cada 1/10 s ----
    void timerCallback() override { sync (false); }
    void sync (bool force)
    {
        if (force || stripSig() != builtStrips) rebuildStrips();
        if (force || listSig() != builtList)
        {
            const auto keep = sel;
            rebuildRows();
            if (keep.first >= 0) select (keep.first, keep.second);
            showDetails();
        }
        followBtn.setToggleState (ses.tcFollow(), juce::dontSendNotification);
        const bool hasCues = sc::count (ses.model) > 0;
        goBtn.setEnabled (hasCues); backBtn.setEnabled (hasCues && ses.cueSong >= 0);
        // un GO / ANTERIOR: la triada passa a la part cridada (DESA AQUÍ hi desa). Si s'estava escrivint un camp, es
        // tanca abans (cada tecla ja s'ha desat a la d'abans)
        if (ses.stepSeq != seenStep)
        {
            seenStep = ses.stepSeq;
            for (auto* e : { &nameEd, &pcEd, &tcEd }) if (e->hasKeyboardFocus (true)) e->giveAwayKeyboardFocus();
            if (sc::valid (ses.model, ses.cueSong, ses.cueSub)) { select (ses.cueSong, ses.cueSub); showDetails(); }
        }
        const auto now = std::make_tuple (ses.cueSong, ses.cueSub);
        if (now != shownCue) { shownCue = now; list.repaint(); }
        if (tab == 0 && sc::valid (ses.model, sel.first, sel.second)) scopeCache = sc::scope (ses.model, sel.first, sel.second);
        refreshGrids();
        safeOuts.setToggleState (ses.model.globalSafe ("outs"), juce::dontSendNotification);
        safeMon.setToggleState (ses.model.globalSafe ("mon"), juce::dontSendNotification);
        safeRec.setToggleState (ses.model.globalSafe ("rec"), juce::dontSendNotification);
        if (tab == 2)
        {
            juce::String t;
            const int n = ses.midiOpen();
            t << (ses.midiInput().isEmpty() ? U ("MIDI apagat.") : juce::String (n) + (n == 1 ? U (" dispositiu obert.") : U (" dispositius oberts.")));
            if (ses.lastMidi.isNotEmpty()) t << U ("  Últim: ") << ses.lastMidi << " (fa " << juce::String ((juce::Time::getMillisecondCounterHiRes() - ses.lastMidiMs) / 1000.0, 0) << " s)";
            t << "\n" << U ("Timecode: ") << tcText (ses);
            midiInfo.setText (t, juce::dontSendNotification);
        }
        repaint (top.withTrimmedLeft (cueArea.getX() - top.getX()));
    }

    Session& ses;
    m32ui::LookAndFeel laf;
    int tab = 0;
    juce::Rectangle<int> top, cueArea, tcArea;
    std::tuple<int, int> shownCue { -2, -2 };
    int seenStep = ses.stepSeq;
    std::string builtList, builtStrips;
    juce::TextButton backBtn, goBtn, followBtn, tabs[3];
    // ESCENES
    juce::ListBox list;
    juce::TextButton addSongBtn, addPartBtn, storeBtn, recallBtn, upBtn, downBtn, delBtn;
    std::vector<juce::Component*> listButtons, detail, songOnly, partOnly, safePage, midiPage;
    juce::Label nameLbl, pcLbl, pcInfo, tcLbl, tcInfo, scopeLbl, songInfo, empty;
    juce::TextEditor nameEd, pcEd, tcEd;
    juce::TextButton tcNowBtn;
    juce::ToggleButton outsT, monT, recT;
    juce::Label scopeHelp;
    ModGrid scopeHead, scopeBody;
    juce::Viewport scopeView;
    // RECALL SAFE
    juce::Label safeHelp;
    juce::ToggleButton safeOuts, safeMon, safeRec;
    juce::TextButton allSafeBtn, noSafeBtn;
    ModGrid safeHead, safeBody;
    juce::Viewport safeView;
    // MIDI · TIMECODE
    juce::Label midiLbl, chLbl, ltcLbl, chaseLbl, midiInfo, midiHelp;
    juce::ComboBox midiBox, chBox, ltcBox, chaseBox;
    juce::ToggleButton pcT, mscT;
    juce::TextButton rescanMidi;
};

// La finestra (una sola; el menú Escenes la porta al davant)
class ScenesWindow : public juce::DocumentWindow
{
public:
    ScenesWindow (Session& s, std::function<void()> onClose)
        : juce::DocumentWindow (U ("Escenes"), m32ui::panel, juce::DocumentWindow::closeButton), closed (std::move (onClose))
    {
        setUsingNativeTitleBar (true);
        auto* p = new ScenesPanel (s);
        p->setSize (1000, 660);
        setContentOwned (p, true);
        setResizable (true, false);
        setResizeLimits (900, 560, 4000, 3000);
        centreWithSize (getWidth(), getHeight());
        setVisible (true);
    }
    void closeButtonPressed() override { if (closed) closed(); }
private:
    std::function<void()> closed;
};

// A la barra de dalt: l'escena d'ara i el timecode. Clic: la finestra d'escenes
class CueBar : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit CueBar (Session& s) : ses (s) { setTooltip (U ("Les escenes del xou. Clic: la finestra (⌘E)")); }
    void tick()
    {
        const juce::String a = cueText (ses), b = ses.tcSource != 0 ? S (mixer::tc::text (ses.tcNow)) : juce::String();
        const bool run = ses.tcRunning();
        if (a != shownA || b != shownB || run != shownRun) { shownA = a; shownB = b; shownRun = run; repaint(); }
    }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (m32ui::panel.brighter (0.06f)); g.fillRoundedRectangle (r, 4.0f);
        g.setColour (m32ui::panelEdge); g.drawRoundedRectangle (r, 4.0f, 1.0f);
        auto t = getLocalBounds().reduced (8, 2);
        auto l1 = t.removeFromTop (t.getHeight() / 2 + 1), l2 = t;
        g.setColour (dimText); g.setFont (font (9.0f, true));
        g.drawText (U ("ESCENA"), l1.removeFromLeft (44), juce::Justification::centredLeft);
        g.drawText (U ("TC"), l2.removeFromLeft (44), juce::Justification::centredLeft);
        g.setColour (sc::valid (ses.model, ses.cueSong, ses.cueSub) ? text : dimText); g.setFont (font (11.0f, true));
        g.drawFittedText (shownA, l1, juce::Justification::centredLeft, 1, 0.8f);
        g.setColour (shownB.isEmpty() ? dimText : shownRun ? juce::Colour (0xff4cc38a) : dimText);
        g.setFont (juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 10.5f, juce::Font::bold)));
        g.drawText (shownB.isEmpty() ? U ("—") : shownB, l2, juce::Justification::centredLeft);
    }
    void mouseUp (const juce::MouseEvent& e) override { if (getLocalBounds().contains (e.getPosition()) && ses.openScenes) ses.openScenes(); }
private:
    Session& ses;
    juce::String shownA, shownB;
    bool shownRun = false;
};
