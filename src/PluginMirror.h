// PluginMirror.h - La finestra d'un plugin al control, quan el motor és en un altre ordinador: ensenya el que envia el
// motor (PluginView.h) i li torna el ratolí i el teclat. Els desplegables del plugin surten com a finestres petites al
// mateix lloc que al motor.
//
// Les imatges es descodifiquen al fil de la xarxa (Inbox::receive, Pipe::onRaw), que hi respon ("vack") quan les ha
// posades; el fil de missatges només pinta.
#pragma once
#include "PluginView.h"
#include "M32LookAndFeel.h"

namespace pview
{

// El que ha enviat el motor d'una finestra (el fil de la xarxa hi escriu; el de missatges ho pinta)
struct Picture
{
    struct Surface { uint32_t id = 0; juce::Rectangle<int> at; juce::Image img; };
    std::mutex lock;
    std::vector<Surface> surfaces;                   // [0]: la finestra; després, els desplegables (del darrere al davant)
    bool resizable = false;
    std::atomic<bool> fresh { false };
    std::atomic<int> frames { 0 };                   // (les proves)
};

// (compartit amb el fil de la xarxa: pot durar més que el control)
struct Inbox
{
    std::mutex lock;
    std::map<std::string, std::shared_ptr<Picture>> pics;
    std::function<void()> wake;                      // (amb lock) hi ha imatges noves

    // (fil de la xarxa) un bloc 'V': es descodifica, es posa i es respon
    bool receive (clink::Pipe& pipe, const juce::MemoryBlock& b)
    {
        if (b.getSize() < 1 || static_cast<const char*> (b.getData())[0] != clink::ViewMsg) return false;
        juce::MemoryInputStream in (b, false);
        in.readByte();
        const std::string uid = in.readString().toStdString();
        const int seq = in.readInt();
        const int flags = in.readByte();
        const int n = in.readInt();
        struct Tile { juce::Rectangle<int> r; juce::Image img; };
        struct Got { Picture::Surface s; int pw = 1, ph = 1; bool full = false; std::vector<Tile> tiles; };
        std::vector<Got> got;
        for (int k = 0; k < n && ! in.isExhausted(); ++k)
        {
            Got g;
            g.s.id = (uint32_t) in.readInt();
            const int x = in.readInt(), y = in.readInt(), w = in.readInt(), h = in.readInt();
            g.s.at = { x, y, w, h };
            g.pw = juce::jlimit (1, 16384, in.readInt()); g.ph = juce::jlimit (1, 16384, in.readInt());
            g.full = in.readByte() != 0;
            const int nt = in.readInt();
            for (int t = 0; t < nt && ! in.isExhausted(); ++t)
            {
                Tile tile;
                const int tx = in.readInt(), ty = in.readInt(), tw = in.readInt(), th = in.readInt(), len = in.readInt();
                tile.r = { tx, ty, tw, th };
                juce::MemoryBlock data;
                if (len <= 0 || in.readIntoMemoryBlock (data, len) != (size_t) len) break;
                tile.img = juce::ImageFileFormat::loadFrom (data.getData(), data.getSize());
                if (tile.img.isValid()) g.tiles.push_back (std::move (tile));
            }
            got.push_back (std::move (g));
        }
        std::shared_ptr<Picture> pic;
        { const std::lock_guard<std::mutex> l (lock); if (auto it = pics.find (uid); it != pics.end()) pic = it->second; }
        if (pic != nullptr)
        {
            const std::lock_guard<std::mutex> l (pic->lock);
            std::vector<Picture::Surface> next;
            for (auto& g : got)
            {
                Picture::Surface s = g.s;
                if (! g.full)
                    for (const auto& old : pic->surfaces)
                        if (old.id == s.id && old.img.getWidth() == g.pw && old.img.getHeight() == g.ph) s.img = old.img;
                if (! s.img.isValid()) s.img = juce::Image (juce::Image::ARGB, g.pw, g.ph, true);
                {
                    juce::Graphics gr (s.img);
                    for (const auto& t : g.tiles) gr.drawImageAt (t.img, t.r.getX(), t.r.getY());
                }
                next.push_back (std::move (s));
            }
            pic->surfaces = std::move (next);
            pic->resizable = (flags & 1) != 0;
            pic->fresh = true;
            pic->frames.fetch_add (1);
        }
        auto ack = clink::msg ("vack");
        clink::put (ack, "uid", mixer::sync::text (uid));
        clink::put (ack, "seq", mixer::sync::number (seq));
        pipe.post (ack);
        const std::lock_guard<std::mutex> l (lock);
        if (wake) wake();
        return true;
    }
};

// ---- Les finestres ---------------------------------------------------------------------------------------------------
class Mirrors : private juce::AsyncUpdater
{
public:
    std::function<JValue (const char* fn, JValue a)> call;      // una ordre al motor (Session::call)
    std::function<void (const char* fn, JValue a)> cast;         // una ordre sense esperar la resposta (Session::cast)
    std::function<void (const JValue&)> send;                    // un missatge al motor
    std::shared_ptr<Inbox> inbox = std::make_shared<Inbox>();

    Mirrors() { const std::lock_guard<std::mutex> l (inbox->lock); inbox->wake = [this] { triggerAsyncUpdate(); }; }
    ~Mirrors() override
    {
        { const std::lock_guard<std::mutex> l (inbox->lock); inbox->wake = nullptr; inbox->pics.clear(); }
        cancelPendingUpdate();
        windows.clear();
    }

    // La finestra del plugin (si ja és oberta, al davant). false: el motor no la pot obrir
    bool open (const std::string& uid, const juce::String& motorName)
    {
        if (auto it = windows.find (uid); it != windows.end()) { it->second->toFront (true); return true; }
        auto pic = std::make_shared<Picture>();
        { const std::lock_guard<std::mutex> l (inbox->lock); inbox->pics[uid] = pic; }     // (abans: la primera pot arribar de seguida)
        const JValue r = call ("viewOpen", mixer::sync::text (uid));
        if (r.type != JValue::Object)
        {
            const std::lock_guard<std::mutex> l (inbox->lock);
            inbox->pics.erase (uid);
            return false;
        }
        auto text = [&r] (const char* k) { const JValue* v = r.child (k); return v != nullptr ? juce::String::fromUTF8 (v->str().c_str()) : juce::String(); };
        auto num = [&r] (const char* k) { const JValue* v = r.child (k); return v != nullptr ? (int) v->number() : 0; };
        juce::String title = text ("name");
        if (text ("where").isNotEmpty()) title << juce::String::fromUTF8 ("  ·  ") << text ("where");
        title << juce::String::fromUTF8 ("  ·  motor: ") << motorName;
        const JValue* rs = r.child ("resizable");
        windows[uid] = std::make_unique<Window> (*this, uid, title, pic, std::max (200, num ("w")), std::max (100, num ("h")), rs != nullptr && rs->boolean());
        return true;
    }
    // La tanca (tell: que el motor ho sàpiga)
    void close (const std::string& uid, bool tell)
    {
        auto it = windows.find (uid);
        if (it == windows.end()) return;
        { const std::lock_guard<std::mutex> l (inbox->lock); inbox->pics.erase (uid); }
        if (tell && cast) cast ("viewClose", mixer::sync::text (uid));
        // (pot ser que siguem dins d'un mètode de la finestra: s'esborra després)
        juce::MessageManager::callAsync ([w = std::shared_ptr<Window> (it->second.release())] {});
        windows.erase (it);
    }
    void closeAll() { while (! windows.empty()) close (windows.begin()->first, false); }
    bool isOpen (const std::string& uid) const { return windows.count (uid) > 0; }
    // (les proves) la finestra, i el que ha arribat
    juce::DocumentWindow* window (const std::string& uid) { auto it = windows.find (uid); return it != windows.end() ? it->second.get() : nullptr; }
    std::shared_ptr<Picture> picture (const std::string& uid) { auto it = windows.find (uid); return it != windows.end() ? it->second->pic : nullptr; }

    // El ratolí o el teclat, al motor
    void input (const std::string& uid, uint32_t sid, const natiu::Input& e) { if (send) send (inputMessage (uid, sid, e)); }

private:
    // Una zona: la finestra (id 0) o un desplegable. Pinta el que ha arribat i envia el que s'hi fa.
    class Surface : public juce::Component
    {
    public:
        Surface (Mirrors& m, std::string u, std::shared_ptr<Picture> p, uint32_t s) : sid (s), mirrors (m), uid (std::move (u)), pic (std::move (p))
        {
            setOpaque (true);
            setWantsKeyboardFocus (sid == 0);
            setMouseClickGrabsKeyboardFocus (sid == 0);
        }
        const uint32_t sid;
        juce::Rectangle<int> at;                                 // (un desplegable) on és, des de dalt a l'esquerra de la finestra
        std::function<uint32_t()> keyTarget;                     // (la finestra) on van les tecles: el desplegable del davant

        void paint (juce::Graphics& g) override
        {
            g.fillAll (m32ui::bg);
            const std::lock_guard<std::mutex> l (pic->lock);
            for (const auto& s : pic->surfaces)
                if (s.id == sid) { g.drawImage (s.img, s.at.withZeroOrigin().toFloat()); break; }
        }
        void mouseDown (const juce::MouseEvent& e) override
        {
            button = e.mods.isRightButtonDown() ? 1 : e.mods.isMiddleButtonDown() ? 2 : 0;
            send (natiu::Down, e);
        }
        void mouseDrag (const juce::MouseEvent& e) override { send (natiu::Drag, e); }
        void mouseUp (const juce::MouseEvent& e) override { send (natiu::Up, e); }
        void mouseMove (const juce::MouseEvent& e) override { send (natiu::Move, e); }
        void mouseExit (const juce::MouseEvent& e) override { send (natiu::Exit, e); }
        void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
        {
            natiu::Input in = inputOf (natiu::Wheel, e);
            in.dx = w.deltaX; in.dy = w.deltaY; in.smooth = w.isSmooth;
            mirrors.input (uid, sid, in);
        }
        bool keyPressed (const juce::KeyPress& k) override
        {
            using KP = juce::KeyPress;
            const std::pair<int, const char*> specials[] = {
                { KP::returnKey, "return" }, { KP::tabKey, "tab" }, { KP::spaceKey, "space" }, { KP::backspaceKey, "backspace" },
                { KP::escapeKey, "escape" }, { KP::deleteKey, "delete" }, { KP::leftKey, "left" }, { KP::rightKey, "right" },
                { KP::upKey, "up" }, { KP::downKey, "down" }, { KP::homeKey, "home" }, { KP::endKey, "end" },
                { KP::pageUpKey, "pageup" }, { KP::pageDownKey, "pagedown" }, { KP::F1Key, "f1" }, { KP::F2Key, "f2" },
                { KP::F3Key, "f3" }, { KP::F4Key, "f4" }, { KP::F5Key, "f5" }, { KP::F6Key, "f6" }, { KP::F7Key, "f7" },
                { KP::F8Key, "f8" }, { KP::F9Key, "f9" }, { KP::F10Key, "f10" }, { KP::F11Key, "f11" }, { KP::F12Key, "f12" } };
            natiu::Input in;
            in.type = natiu::Key;
            in.mods = modsOf (k.getModifiers());
            for (const auto& [code, name] : specials) if (k.getKeyCode() == code) in.key = name;
            if (in.key.isEmpty())
            {
                const auto ch = k.getTextCharacter();
                if (ch == 0) return false;
                in.text = juce::String::charToString (ch);
            }
            mirrors.input (uid, keyTarget ? keyTarget() : sid, in);
            return true;
        }

    private:
        Mirrors& mirrors;
        std::string uid;
        std::shared_ptr<Picture> pic;
        int button = 0;
        static int modsOf (const juce::ModifierKeys& m)
        {
            return (m.isShiftDown() ? natiu::ModShift : 0) | (m.isCtrlDown() ? natiu::ModCtrl : 0)
                 | (m.isAltDown() ? natiu::ModAlt : 0) | (m.isCommandDown() ? natiu::ModCmd : 0);
        }
        natiu::Input inputOf (int type, const juce::MouseEvent& e) const
        {
            natiu::Input in;
            in.type = type;
            in.x = e.position.x; in.y = e.position.y;
            in.button = button;
            in.mods = modsOf (e.mods);
            in.clicks = std::max (1, e.getNumberOfClicks());
            return in;
        }
        void send (int type, const juce::MouseEvent& e) { mirrors.input (uid, sid, inputOf (type, e)); }
    };

    class Window : public juce::DocumentWindow, private juce::Timer
    {
    public:
        Window (Mirrors& m, std::string u, const juce::String& title, std::shared_ptr<Picture> p, int w, int h, bool resizable)
            : juce::DocumentWindow (title, m32ui::bg, juce::DocumentWindow::closeButton), pic (std::move (p)), mirrors (m), uid (std::move (u))
        {
            setUsingNativeTitleBar (true);
            main = new Surface (mirrors, uid, pic, 0);
            main->keyTarget = [this] { return popups.empty() ? 0u : popups.back()->sid; };
            main->setSize (w, h);
            setContentOwned (main, true);
            setResizable (resizable, false);
            if (resizable) setResizeLimits (200, 100, 8000, 8000);
            centreWithSize (getWidth(), getHeight());
            setVisible (true);
        }
        ~Window() override { popups.clear(); }
        std::shared_ptr<Picture> pic;

        // Ha arribat una imatge: la mida, els desplegables, i es pinta
        void refresh()
        {
            if (! pic->fresh.exchange (false)) return;
            std::vector<std::pair<uint32_t, juce::Rectangle<int>>> geo;
            bool resizable = false;
            {
                const std::lock_guard<std::mutex> l (pic->lock);
                for (const auto& s : pic->surfaces) geo.push_back ({ s.id, s.at });
                resizable = pic->resizable;
            }
            if (geo.empty() || geo[0].first != 0) return;
            const auto size = geo[0].second;
            if (resizable != isResizable()) { setResizable (resizable, false); if (resizable) setResizeLimits (200, 100, 8000, 8000); }
            // (si qui la fa més gran és d'aquí, no es torna enrere mentre el motor no ha fet la mida nova)
            const bool userSizing = juce::Time::getMillisecondCounterHiRes() - sizedAt < 600.0;
            if (! userSizing && (main->getWidth() != size.getWidth() || main->getHeight() != size.getHeight()))
            {
                const juce::ScopedValueSetter<bool> s (applying, true);
                setContentComponentSize (size.getWidth(), size.getHeight());
            }
            main->repaint();
            // els desplegables: els que ja no hi són fora, els nous a la pantalla, i l'ordre (el darrer, al davant)
            for (auto it = popups.begin(); it != popups.end();)
            {
                const bool still = std::any_of (geo.begin() + 1, geo.end(), [&] (const auto& g) { return g.first == (*it)->sid; });
                it = still ? std::next (it) : popups.erase (it);
            }
            for (size_t k = 1; k < geo.size(); ++k)
            {
                Surface* s = nullptr;
                for (auto& p : popups) if (p->sid == geo[k].first) s = p.get();
                if (s == nullptr)
                {
                    popups.push_back (std::make_unique<Surface> (mirrors, uid, pic, geo[k].first));
                    s = popups.back().get();
                    s->setAlwaysOnTop (true);
                    s->setBounds (geo[k].second + main->getScreenPosition());
                    s->addToDesktop (juce::ComponentPeer::windowIsTemporary | juce::ComponentPeer::windowIgnoresKeyPresses);
                    s->setVisible (true);
                }
                s->at = geo[k].second;
                s->setBounds (s->at + main->getScreenPosition());
                s->repaint();
            }
            // (l'ordre del motor: el darrer de la llista, al davant)
            std::sort (popups.begin(), popups.end(), [&geo] (const auto& a, const auto& b)
                       { auto at = [&geo] (uint32_t id) { for (size_t k = 0; k < geo.size(); ++k) if (geo[k].first == id) return k; return geo.size(); };
                         return at (a->sid) < at (b->sid); });
            for (auto& p : popups) p->toFront (false);
        }
        void closeButtonPressed() override { mirrors.close (uid, true); }
        void moved() override
        {
            juce::DocumentWindow::moved();
            if (main != nullptr) for (auto& p : popups) p->setBounds (p->at + main->getScreenPosition());
        }
        void resized() override
        {
            juce::DocumentWindow::resized();
            if (applying || main == nullptr || ! isResizable()) return;
            sizedAt = juce::Time::getMillisecondCounterHiRes();
            startTimer (60);                                                 // (la mida nova al motor, no a cada píxel)
        }

    private:
        Mirrors& mirrors;
        std::string uid;
        Surface* main = nullptr;
        std::vector<std::unique_ptr<Surface>> popups;
        bool applying = false;
        double sizedAt = 0.0;
        void timerCallback() override
        {
            stopTimer();
            JValue m = clink::msg ("vsize");
            clink::put (m, "uid", mixer::sync::text (uid));
            clink::put (m, "w", mixer::sync::number (main->getWidth()));
            clink::put (m, "h", mixer::sync::number (main->getHeight()));
            if (mirrors.send) mirrors.send (m);
        }
    };

    std::map<std::string, std::unique_ptr<Window>> windows;
    void handleAsyncUpdate() override { for (auto& [u, w] : windows) w->refresh(); }
};

} // namespace pview
