// Matrix.h - La matriu del gestor de la xarxa (com la del Dante Controller): les fonts a dalt (les sortides de cada
// programa i les entrades de cada targeta) i les destinacions a l'esquerra (les entrades de CLM, les dels programes que
// tenen dispositiu propi i les sortides de cada targeta), totes en grups que es poden plegar. Un clic en una casella
// connecta aquella font a aquella destinació (o la desconnecta, si ja hi era); amb majúscules, tota la diagonal des
// d'aquí fins al final (fins a l'últim canal que es veu). Una font plegada ensenya, a cada destinació, quin canal del grup hi arriba; una destinació plegada, a
// cada canal de font, a quina entrada (o sortida) del grup va. El model (Model) és la configuració i l'estat del driver
// (i del servei); la matriu només el llegeix i en demana canvis (onChange).
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "../XarxaClient.h"
#include "M32LookAndFeel.h"
#include <set>

namespace gestor {

inline juce::String U (const char* s) { return juce::String::fromUTF8 (s); }
inline juce::String S (const std::string& s) { return juce::String::fromUTF8 (s.c_str()); }

// La configuració i l'estat de la xarxa, com els dona el driver
struct Model
{
    bool driver = false;
    xarxa::Config config;
    xarxa::State state;
    xarxa::ServiceState service;

    enum class Status { Closed, Open, Running, Error };
    struct Source { std::string id; juce::String name; Status status = Status::Closed; int channels = xarxa::kChannels; };
    struct Dest { std::string rx; juce::String name; int channels = 0; Status status = Status::Running; };

    bool load()                                     // (torna si ha canviat res)
    {
        xarxa::Config c;
        xarxa::State s;
        xarxa::ServiceState v;
        const bool d = xarxa::client::available() && xarxa::client::getConfig (c) && xarxa::client::getState (s);
        if (d) xarxa::client::getService (v);
        const bool alive = serviceAlive();
        const bool changed = d != driver || ! same (c, config) || ! same (s, state) || ! same (v, service);
        driver = d;
        if (d) { config = c; state = s; service = v; }
        return changed || alive != serviceAlive();
    }
    // El servei escriu el seu estat cada segon: si fa més de 3 s, no hi és
    bool serviceAlive() const { return service.time > 0 && xarxa::client::now() - service.time < 3.0; }
    const xarxa::CardState* cardState (const std::string& uid) const
    {
        if (! serviceAlive()) return nullptr;
        for (const auto& c : service.cards) if (c.uid == uid) return &c;
        return nullptr;
    }
    Status cardStatus (const std::string& uid) const
    {
        const auto* c = cardState (uid);
        if (c == nullptr || ! c->present) return Status::Closed;
        if (! c->error.empty()) return Status::Error;
        return c->running ? Status::Running : Status::Open;
    }

    // Un programa: sona (hi treu so ara), obert (n'hi ha tret i calla) o tancat
    Status programStatus (const std::string& id) const
    {
        Status st = Status::Closed;
        for (const auto& cl : state.clients)
            if (cl.program == id && cl.used) st = cl.running ? Status::Running : std::max (st, Status::Open);
        return st;
    }
    std::vector<Source> sources() const
    {
        std::vector<Source> v;
        for (const auto& id : xarxa::sources (config, state))
        {
            Source src { id, S (xarxa::client::programName (id, config, state)) };
            src.channels = config.sourceChannels (id);
            src.status = xarxa::isCard (id) ? cardStatus (xarxa::cardUid (id)) : programStatus (id);
            if (src.channels > 0) v.push_back (src);
        }
        return v;
    }
    std::vector<Dest> dests() const
    {
        std::vector<Dest> v { { {}, U ("CLM · entrades (les de tothom)"), xarxa::kInputs } };
        for (const auto& p : config.devices)
            v.push_back ({ p, S (config.deviceName (p)) + U (" · entrades"), xarxa::kChannels, programStatus (p) });     // ("CLM · REAPER")
        for (const auto& k : config.cards)
            if (k.outputs > 0) v.push_back ({ xarxa::cardId (k.uid), S (k.name) + U (" · sortides"), k.outputs, cardStatus (k.uid) });
        return v;
    }
    juce::String name (const std::string& id) const { return S (xarxa::client::programName (id, config, state)); }

private:
    static bool same (const xarxa::Config& a, const xarxa::Config& b)
    {
        if (std::abs (a.rate - b.rate) > 0.5 || a.master != b.master || a.devices != b.devices || a.programs.size() != b.programs.size() || a.cards.size() != b.cards.size()
            || a.routes.size() != b.routes.size()) return false;
        for (size_t i = 0; i < a.programs.size(); ++i) if (a.programs[i].id != b.programs[i].id || a.programs[i].name != b.programs[i].name) return false;
        for (size_t i = 0; i < a.cards.size(); ++i)
            if (a.cards[i].uid != b.cards[i].uid || a.cards[i].name != b.cards[i].name || a.cards[i].inputs != b.cards[i].inputs
                || a.cards[i].outputs != b.cards[i].outputs) return false;
        for (size_t i = 0; i < a.routes.size(); ++i)
            if (a.routes[i].in != b.routes[i].in || a.routes[i].rx != b.routes[i].rx || a.routes[i].tx != b.routes[i].tx || a.routes[i].txCh != b.routes[i].txCh)
                return false;
        return true;
    }
    static bool same (const xarxa::State& a, const xarxa::State& b)
    {
        if (std::abs (a.rate - b.rate) > 0.5 || a.clock != b.clock || a.clients.size() != b.clients.size()) return false;
        for (size_t i = 0; i < a.clients.size(); ++i)
            if (a.clients[i].program != b.clients[i].program || a.clients[i].pid != b.clients[i].pid || a.clients[i].running != b.clients[i].running
                || a.clients[i].used != b.clients[i].used) return false;
        return true;
    }
    static bool same (const xarxa::ServiceState& a, const xarxa::ServiceState& b)
    {
        if (a.cards.size() != b.cards.size()) return false;
        for (size_t i = 0; i < a.cards.size(); ++i)
            if (a.cards[i].uid != b.cards[i].uid || a.cards[i].present != b.cards[i].present || a.cards[i].running != b.cards[i].running
                || a.cards[i].error != b.cards[i].error || a.cards[i].dropouts != b.cards[i].dropouts) return false;
        return true;
    }
};

inline juce::Colour statusColour (Model::Status s)
{
    switch (s)
    {
        case Model::Status::Running: return m32ui::meterOk;
        case Model::Status::Open:    return m32ui::meterHot;
        case Model::Status::Error:   return m32ui::mute;
        case Model::Status::Closed:  return m32ui::dimText.darker (0.4f);
    }
    return m32ui::dimText;
}

class Matrix : public juce::Component, private juce::ScrollBar::Listener
{
public:
    std::function<void (const xarxa::Config&)> onChange;    // una configuració nova per al driver
    std::function<void (const std::string&)> onRename;      // canviar el nom d'un programa

    explicit Matrix (Model& m) : model (m)
    {
        for (auto* b : { &hbar, &vbar })
        {
            addAndMakeVisible (b);
            b->addListener (this);
            b->setAutoHide (true);
        }
    }

    void setChannelsShown (int n) { shown = n; refresh(); }
    void foldDest (const std::string& rx) { destFolded.insert (rx); refresh(); }   // (plega un grup de destinacions)

    // Després d'un canvi del model
    void refresh()
    {
        layout();
        updateBars();
        repaint();
    }

    void resized() override
    {
        hbar.setBounds (kRowHeadW, getHeight() - kBar, getWidth() - kRowHeadW - kBar, kBar);
        vbar.setBounds (getWidth() - kBar, kHeadH, kBar, getHeight() - kHeadH - kBar);
        updateBars();
    }

    void paint (juce::Graphics& g) override
    {
        using namespace m32ui;
        g.fillAll (bg);
        const auto area = cellArea();

        // ---- Les caselles ----
        {
            juce::Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (area);
            for (size_t r = 0; r < rows.size(); ++r)
            {
                const auto& row = rows[r];
                const int y = row.y - scrollY + kHeadH;
                if (y + row.h < area.getY() || y > area.getBottom()) continue;
                if (row.in == kHead)                    // (la capçalera d'un grup de destinacions)
                {
                    g.setColour (bg);
                    g.fillRect (area.getX(), y, area.getWidth(), row.h);
                    continue;
                }
                if (row.in == kFold) { paintFolded (g, row, (int) r, y, area); continue; }
                const xarxa::Route* src = model.config.source (row.in, row.rx);
                for (size_t c = 0; c < cols.size(); ++c)
                {
                    const auto& col = cols[c];
                    const int x = col.x - scrollX + kRowHeadW;
                    if (x + col.w < area.getX() || x > area.getRight()) continue;
                    const juce::Rectangle<int> cell (x, y, col.w, kCell);
                    const bool hot = (int) c == hoverCol || (int) r == hoverRow;
                    g.setColour ((row.in / 8 + col.group) % 2 == 0 ? panel : panel.brighter (0.04f));
                    g.fillRect (cell);
                    if (hot) { g.setColour (eq.withAlpha (0.10f)); g.fillRect (cell); }
                    g.setColour (grid);
                    g.drawRect (cell.withTrimmedRight (-1).withTrimmedBottom (-1), 1);
                    if (src == nullptr || src->tx != col.id) continue;
                    if (col.ch < 0)                     // (plegat: quin canal hi arriba)
                    {
                        g.setColour (meterOk);
                        g.setFont (font (10.0f, true));
                        g.drawText (juce::String (src->txCh + 1), cell, juce::Justification::centred);
                    }
                    else if (src->txCh == col.ch)
                    {
                        g.setColour (meterOk);
                        g.fillRoundedRectangle (cell.toFloat().reduced (3.5f), 2.5f);
                    }
                }
            }
        }

        // ---- Les fonts (a dalt) ----
        {
            juce::Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (juce::Rectangle<int> (kRowHeadW, 0, area.getWidth(), kHeadH));
            for (const auto& grp : groups)
            {
                const int x = grp.x - scrollX + kRowHeadW;
                const juce::Rectangle<int> box (x, 0, grp.w, kGroupH);
                g.setColour (grp.card ? panel.brighter (0.14f) : panel.brighter (0.08f));
                g.fillRect (box.reduced (1, 2));
                g.setColour (statusColour (grp.status));
                g.fillEllipse (juce::Rectangle<float> ((float) x + 6.0f, 8.0f, 8.0f, 8.0f));
                g.setColour (text);
                g.setFont (font (12.0f, true));
                const juce::String tri = grp.collapsed ? U ("▸ ") : U ("▾ ");
                g.drawText (tri + grp.name, box.withTrimmedLeft (18).withTrimmedRight (4), juce::Justification::centredLeft, true);
            }
            g.setFont (font (9.5f));
            for (size_t c = 0; c < cols.size(); ++c)
            {
                const auto& col = cols[c];
                const juce::Rectangle<int> box (col.x - scrollX + kRowHeadW, kGroupH, col.w, kHeadH - kGroupH);
                g.setColour ((int) c == hoverCol ? text : dimText);
                g.drawText (col.ch < 0 ? juce::String ("1-") + juce::String (col.channels) : juce::String (col.ch + 1), box, juce::Justification::centred);
            }
        }

        // ---- Les destinacions (a l'esquerra) ----
        {
            juce::Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (juce::Rectangle<int> (0, kHeadH, kRowHeadW, area.getHeight()));
            for (size_t r = 0; r < rows.size(); ++r)
            {
                const auto& row = rows[r];
                const int y = row.y - scrollY + kHeadH;
                if (y + row.h < kHeadH || y > area.getBottom()) continue;
                const juce::Rectangle<int> box (0, y, kRowHeadW, row.h);
                if (row.in == kHead)
                {
                    g.setColour (bg);
                    g.fillRect (box);
                    g.setColour (statusColour (row.status));
                    g.fillEllipse (juce::Rectangle<float> (8.0f, (float) y + (float) row.h / 2 - 1.0f, 8.0f, 8.0f));
                    g.setColour (text);
                    g.setFont (font (12.0f, true));
                    const juce::String tri = destFolded.count (row.rx) ? U ("▸ ") : U ("▾ ");
                    g.drawText (tri + row.label, box.withTrimmedLeft (22).withTrimmedTop (6), juce::Justification::centredLeft, true);
                    continue;
                }
                if (row.in == kFold)                    // (plegat: quantes n'hi ha de connectades)
                {
                    int n = 0;
                    for (const auto& rt : model.config.routes) n += rt.rx == row.rx ? 1 : 0;
                    g.setColour ((int) r == hoverRow ? panel.brighter (0.1f) : panel);
                    g.fillRect (box);
                    g.setColour ((int) r == hoverRow ? text : dimText);
                    g.setFont (font (11.0f, true));
                    g.drawText (row.label, box.withWidth (78).withTrimmedLeft (8), juce::Justification::centredLeft);
                    g.setColour (n > 0 ? text : dimText);
                    g.setFont (font (11.0f));
                    g.drawText (n == 0 ? U ("cap connexió") : juce::String (n) + (n == 1 ? U (" connectada") : U (" connectades")),
                                box.withTrimmedLeft (78).withTrimmedRight (6), juce::Justification::centredLeft, true);
                    g.setColour (grid);
                    g.drawHorizontalLine (y + kCell - 1, 0.0f, (float) kRowHeadW);
                    continue;
                }
                g.setColour ((int) r == hoverRow ? panel.brighter (0.1f) : panel);
                g.fillRect (box);
                g.setColour ((int) r == hoverRow ? text : dimText);
                g.setFont (font (11.0f, true));
                g.drawText (row.label, box.withWidth (60).withTrimmedLeft (8), juce::Justification::centredLeft);
                if (const xarxa::Route* src = model.config.source (row.in, row.rx))
                {
                    g.setColour (text);
                    g.setFont (font (11.0f));
                    g.drawText (U ("← ") + model.name (src->tx) + " " + juce::String (src->txCh + 1), box.withTrimmedLeft (60).withTrimmedRight (6),
                                juce::Justification::centredLeft, true);
                }
                g.setColour (grid);
                g.drawHorizontalLine (y + kCell - 1, 0.0f, (float) kRowHeadW);
            }
        }

        // ---- La cantonada ----
        g.setColour (bg);
        g.fillRect (0, 0, kRowHeadW, kHeadH);
        g.setColour (dimText);
        g.setFont (font (11.0f));
        g.drawText (U ("Fonts →"), juce::Rectangle<int> (8, 4, kRowHeadW - 12, kGroupH - 4), juce::Justification::centredRight);
        g.setColour (text);
        g.setFont (font (12.0f, true));
        g.drawText (U ("Destinacions ↓"), juce::Rectangle<int> (8, kGroupH, kRowHeadW - 12, kHeadH - kGroupH), juce::Justification::centredLeft);
        g.setColour (panelEdge);
        g.drawVerticalLine (kRowHeadW - 1, 0.0f, (float) getHeight());
        g.drawHorizontalLine (kHeadH - 1, 0.0f, (float) getWidth());

        if (groups.empty())
        {
            g.setColour (dimText);
            g.setFont (font (13.0f));
            g.drawFittedText (U ("Encara no hi ha cap font: els programes apareixen sols quan obren CLM (com una targeta més), i les targetes "
                                 "s'hi afegeixen des de \"Targetes\"."),
                              area.reduced (20), juce::Justification::centredTop, 3);
        }
    }

    void mouseMove (const juce::MouseEvent& e) override { setHover (colAt (e.x), rowAt (e.y)); }
    void mouseExit (const juce::MouseEvent&) override { setHover (-1, -1); }

    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
    {
        const float k = w.isSmooth ? 220.0f : 120.0f;
        const bool shift = juce::ModifierKeys::currentModifiers.isShiftDown();
        const float dx = w.deltaX != 0.0f ? w.deltaX : (shift ? w.deltaY : 0.0f);
        const float dy = w.deltaX == 0.0f && shift ? 0.0f : w.deltaY;
        scrollTo (scrollX - (int) std::round (dx * k), scrollY - (int) std::round (dy * k));
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const int c = colAt (e.x), r = rowAt (e.y);
        // La capçalera d'una font: plegar o desplegar; amb el botó dret, el menú
        if (e.y < kHeadH && e.x >= kRowHeadW)
        {
            const int gi = groupAt (e.x);
            if (gi < 0) return;
            const auto id = groups[(size_t) gi].id;
            if (e.mods.isPopupMenu()) { sourceMenu (id); return; }
            if (e.y < kGroupH) { toggle (id); return; }
        }
        // El nom d'una destinació: el del grup (o el grup plegat) la plega o la desplega; amb el botó dret, el menú
        if (e.x < kRowHeadW && r >= 0)
        {
            if (e.mods.isPopupMenu()) destMenu (rows[(size_t) r]);
            else if (rows[(size_t) r].in < 0) toggleDest (rows[(size_t) r].rx);
            return;
        }
        if (c < 0 || r < 0 || rows[(size_t) r].in == kHead) return;
        const auto& col = cols[(size_t) c];
        const auto& row = rows[(size_t) r];
        if (row.in == kFold) { toggleDest (row.rx); return; }    // (un grup plegat: el desplega)
        if (col.ch < 0) { toggle (col.id); return; }
        auto cfg = model.config;
        const xarxa::Route* src = cfg.source (row.in, row.rx);
        const bool on = src != nullptr && src->tx == col.id && src->txCh == col.ch;
        if (e.mods.isShiftDown())
        {
            // Amb majúscules, tota la diagonal des d'aquí fins al final (fins a l'últim canal que es veu de la font o
            // l'última destinació del grup): la connecta, o la desconnecta si aquesta casella ja hi era
            const int n = cfg.destChannels (row.rx), m = std::min (shown, col.channels);
            for (int k = 0; row.in + k < n && col.ch + k < m; ++k)
            {
                const int in = row.in + k, ch = col.ch + k;
                if (! on) cfg.connect (col.id, ch, in, row.rx);
                else if (const auto* s = cfg.source (in, row.rx); s != nullptr && s->tx == col.id && s->txCh == ch) cfg.disconnect (in, row.rx);
            }
        }
        else if (on) cfg.disconnect (row.in, row.rx);
        else cfg.connect (col.id, col.ch, row.in, row.rx);
        if (onChange) onChange (cfg);
    }

private:
    static constexpr int kCell = 18, kRowHeadW = 240, kGroupH = 26, kHeadH = 48, kBar = 10, kGap = 6, kCollapsedW = 44, kDestHeadH = 30;

    struct Group { std::string id; juce::String name; Model::Status status; bool collapsed, card; int x, w; };
    struct Col { std::string id; int ch, channels, x, w, group; };
    static constexpr int kHead = -1, kFold = -2;   // (les files que no són una destinació: la capçalera d'un grup, un grup plegat)
    struct Row { std::string rx; int in; juce::String label, group; Model::Status status; int y, h; };

    Model& model;
    int shown = xarxa::kChannels;               // (els canals que es veuen de cada font)
    std::set<std::string> folded;               // les fonts plegades
    std::set<std::string> destFolded;           // les destinacions plegades (pel seu rx: "", les entrades de CLM)
    std::vector<Group> groups;
    std::vector<Col> cols;
    std::vector<Row> rows;
    int contentW = 0, contentH = 0, scrollX = 0, scrollY = 0, hoverCol = -1, hoverRow = -1;
    juce::ScrollBar hbar { false }, vbar { true };

    juce::Rectangle<int> cellArea() const { return { kRowHeadW, kHeadH, getWidth() - kRowHeadW - kBar, getHeight() - kHeadH - kBar }; }

    void layout()
    {
        groups.clear();
        cols.clear();
        int x = 0, gi = 0;
        for (const auto& s : model.sources())
        {
            const bool collapsed = folded.count (s.id) > 0;
            const int n = std::min (shown, s.channels);
            const int w = std::max (collapsed ? kCollapsedW : n * kCell, kCollapsedW);
            groups.push_back ({ s.id, s.name, s.status, collapsed, xarxa::isCard (s.id), x, w });
            if (collapsed) cols.push_back ({ s.id, -1, s.channels, x, kCollapsedW, gi });
            else for (int c = 0; c < n; ++c) cols.push_back ({ s.id, c, s.channels, x + c * kCell, kCell, gi });
            x += w + kGap;
            ++gi;
        }
        contentW = x;
        rows.clear();
        int y = 0;
        for (const auto& d : model.dests())
        {
            const juce::String kind = xarxa::isCard (d.rx) ? "OUT " : "IN ";
            rows.push_back ({ d.rx, kHead, d.name, d.name, d.status, y, kDestHeadH });
            y += kDestHeadH;
            if (destFolded.count (d.rx))
            {
                rows.push_back ({ d.rx, kFold, kind + "1-" + juce::String (d.channels), d.name, d.status, y, kCell });
                y += kCell;
                continue;
            }
            for (int i = 0; i < d.channels; ++i)
            {
                rows.push_back ({ d.rx, i, kind + juce::String (i + 1), d.name, d.status, y, kCell });
                y += kCell;
            }
        }
        contentH = y;
    }
    void updateBars()
    {
        const auto a = cellArea();
        scrollTo (scrollX, scrollY);
        hbar.setRangeLimits (0.0, (double) std::max (contentW, a.getWidth()));
        hbar.setCurrentRange ((double) scrollX, (double) a.getWidth());
        vbar.setRangeLimits (0.0, (double) std::max (contentH, a.getHeight()));
        vbar.setCurrentRange ((double) scrollY, (double) a.getHeight());
    }
    void scrollTo (int x, int y)
    {
        const auto a = cellArea();
        scrollX = juce::jlimit (0, std::max (0, contentW - a.getWidth()), x);
        scrollY = juce::jlimit (0, std::max (0, contentH - a.getHeight()), y);
        hbar.setCurrentRangeStart ((double) scrollX, juce::dontSendNotification);
        vbar.setCurrentRangeStart ((double) scrollY, juce::dontSendNotification);
        repaint();
    }
    void scrollBarMoved (juce::ScrollBar* b, double start) override
    {
        if (b == &hbar) scrollTo ((int) start, scrollY);
        else scrollTo (scrollX, (int) start);
    }

    int colAt (int px) const
    {
        if (px < kRowHeadW || px >= getWidth() - kBar) return -1;
        const int x = px - kRowHeadW + scrollX;
        for (size_t c = 0; c < cols.size(); ++c) if (x >= cols[c].x && x < cols[c].x + cols[c].w) return (int) c;
        return -1;
    }
    int groupAt (int px) const
    {
        const int x = px - kRowHeadW + scrollX;
        for (size_t i = 0; i < groups.size(); ++i) if (x >= groups[i].x && x < groups[i].x + groups[i].w) return (int) i;
        return -1;
    }
    int rowAt (int py) const
    {
        if (py < kHeadH || py >= getHeight() - kBar) return -1;
        const int y = py - kHeadH + scrollY;
        for (size_t r = 0; r < rows.size(); ++r) if (y >= rows[r].y && y < rows[r].y + rows[r].h) return (int) r;
        return -1;
    }
    void setHover (int c, int r)
    {
        if (c == hoverCol && r == hoverRow) return;
        hoverCol = c;
        hoverRow = r;
        repaint();
    }
    void toggle (const std::string& id)
    {
        if (! folded.erase (id)) folded.insert (id);
        refresh();
    }
    void toggleDest (const std::string& rx)
    {
        if (! destFolded.erase (rx)) destFolded.insert (rx);
        refresh();
    }

    // Les caselles d'un grup de destinacions plegat: a cada canal de font, a quina entrada del grup va (la primera, i
    // "+" si va a més d'una); a una font plegada, quantes rutes hi ha d'un grup a l'altre
    void paintFolded (juce::Graphics& g, const Row& row, int r, int y, juce::Rectangle<int> area) const
    {
        using namespace m32ui;
        for (size_t c = 0; c < cols.size(); ++c)
        {
            const auto& col = cols[c];
            const int x = col.x - scrollX + kRowHeadW;
            if (x + col.w < area.getX() || x > area.getRight()) continue;
            const juce::Rectangle<int> cell (x, y, col.w, kCell);
            g.setColour (col.group % 2 == 0 ? panel : panel.brighter (0.04f));
            g.fillRect (cell);
            if ((int) c == hoverCol || r == hoverRow) { g.setColour (eq.withAlpha (0.10f)); g.fillRect (cell); }
            g.setColour (grid);
            g.drawRect (cell.withTrimmedRight (-1).withTrimmedBottom (-1), 1);
            int first = -1, n = 0;
            for (const auto& rt : model.config.routes)
                if (rt.rx == row.rx && rt.tx == col.id && (col.ch < 0 || rt.txCh == col.ch))
                {
                    first = first < 0 ? rt.in : std::min (first, rt.in);
                    ++n;
                }
            if (n == 0) continue;
            if (col.ch < 0)
            {
                g.setColour (meterOk.withAlpha (0.3f));
                g.fillRoundedRectangle (cell.toFloat().reduced (3.5f), 2.5f);
                g.setColour (text);
                g.setFont (font (10.0f, true));
                g.drawText (juce::String (n), cell, juce::Justification::centred);
                continue;
            }
            g.setColour (meterOk);
            g.setFont (font (n > 1 || first >= 9 ? 9.0f : 10.0f, true));
            g.drawText (juce::String (first + 1) + (n > 1 ? "+" : ""), cell, juce::Justification::centred, false);
        }
    }

    void sourceMenu (const std::string& id)
    {
        const bool card = xarxa::isCard (id);
        juce::PopupMenu m;
        m.addSectionHeader (model.name (id) + "  (" + S (card ? xarxa::cardUid (id) : id) + ")");
        if (! card)
        {
            m.addItem (1, U ("Canvia el nom…"));
            m.addItem (2, U ("Torna el nom de l'app"), ! model.config.nameOf (id).empty());
        }
        m.addItem (3, folded.count (id) ? U ("Desplega") : U ("Plega"));
        if (! card)
        {
            m.addSeparator();
            const bool own = model.config.hasDevice (id);
           #if JUCE_WINDOWS
            m.addItem (6, own ? U ("Treu-li les entrades pròpies (tornarà a rebre les de CLM)")
                              : U ("Dona-li entrades pròpies (a l'ASIO CLM, en lloc de les de tothom)"));
           #else
            m.addItem (6, own ? U ("Treu-li les entrades pròpies (el dispositiu «") + S (model.config.deviceName (id)) + U ("»)")
                              : U ("Dona-li entrades pròpies (un dispositiu «CLM · ") + model.name (id) + U ("»)"));
           #endif
        }
        m.addSeparator();
        m.addItem (4, U ("Desconnecta-ho tot"));
        m.addItem (5, card ? U ("Treu la targeta de la xarxa") : U ("Oblida el programa (les rutes i el nom)"));
        m.showMenuAsync (juce::PopupMenu::Options(), [this, id, card] (int r) {
            auto cfg = model.config;
            switch (r)
            {
                case 1: if (onRename) onRename (id); return;
                case 2:
                    cfg.setName (id, {});
                    if (cfg.hasDevice (id)) cfg.setName (id, xarxa::client::programName (id, cfg, model.state));   // (el del dispositiu)
                    break;
                case 3: toggle (id); return;
                case 4:
                    cfg.routes.erase (std::remove_if (cfg.routes.begin(), cfg.routes.end(), [&] (const xarxa::Route& x) { return x.tx == id; }), cfg.routes.end());
                    break;
                case 5: if (card) cfg.removeCard (xarxa::cardUid (id)); else cfg.forget (id); break;
                case 6:
                    if (! cfg.hasDevice (id) && cfg.nameOf (id).empty()) cfg.setName (id, model.name (id).toStdString());   // (el dispositiu en porta el nom)
                    cfg.setDevice (id, ! cfg.hasDevice (id));
                    break;
                default: return;
            }
            if (onChange) onChange (cfg);
        });
    }
    void destMenu (const Row& row)
    {
        const std::string rx = row.rx;
        const int in = row.in;
        juce::PopupMenu m;
        m.addSectionHeader (in < 0 ? row.group : row.label + (rx.empty() ? U (" de CLM") : U (" de ") + model.name (rx)));
        if (in >= 0) m.addItem (1, U ("Desconnecta"), model.config.source (in, rx) != nullptr);
        m.addItem (4, destFolded.count (rx) ? U ("Desplega el grup") : U ("Plega el grup"));
        m.addItem (2, U ("Desconnecta tot el grup"));
        if (! rx.empty() && ! xarxa::isCard (rx))
        {
            m.addSeparator();
           #if JUCE_WINDOWS
            m.addItem (3, U ("Treu-li les entrades pròpies (tornarà a rebre les de CLM)"));
           #else
            m.addItem (3, U ("Treu-li les entrades pròpies (el dispositiu «") + S (model.config.deviceName (rx)) + U ("»)"));
           #endif
        }
        m.showMenuAsync (juce::PopupMenu::Options(), [this, rx, in] (int r) {
            if (r == 4) { toggleDest (rx); return; }
            auto cfg = model.config;
            if (r == 1) cfg.disconnect (in, rx);
            else if (r == 3) cfg.setDevice (rx, false);
            else if (r == 2)
                cfg.routes.erase (std::remove_if (cfg.routes.begin(), cfg.routes.end(), [&] (const xarxa::Route& x) { return x.rx == rx; }), cfg.routes.end());
            else return;
            if (onChange) onChange (cfg);
        });
    }
};

} // namespace gestor
