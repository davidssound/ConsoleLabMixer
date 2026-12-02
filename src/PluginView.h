// PluginView.h - La finestra d'un plugin, compartida per la xarxa: un control que no és al Mac del motor veu la finestra
// del plugin (la de debò, que el motor obre a la seva pantalla) en una finestra seva, i hi fa anar el ratolí i el teclat.
//
//  - El motor (Sharer, un fil seu) captura la finestra unes 30 vegades per segon (Natiu.h: la de l'app mateixa, sense
//    permisos), la talla per sota la barra de títol i la compara amb l'última que ha enviat, a trossos de 64 x 64. Només
//    envia els que han canviat (en JPEG, units per files). Si no ha canviat res, no envia res.
//  - Mentre es comparteix, la finestra del plugin està per sobre de les altres a la pantalla del motor (flotant): JUCE, per
//    saber si el ratolí és a sobre d'un component, mira quina finestra hi ha en aquell punt de la pantalla.
//  - Els desplegables i els menús del plugin són finestres a part (de l'app del motor, per sobre de les flotants): les
//    que toquen la del plugin s'envien també, cadascuna amb el seu lloc. El control les fa sortir al mateix lloc.
//  - Control de flux: com a molt kInFlight imatges sense resposta (el control respon "vack" quan l'ha posada). Si la xarxa
//    no arriba, se'n salten: la següent porta tot el que ha canviat des de l'última que ha arribat.
//  - El ratolí i el teclat tornen al motor ("vin") i hi arriben com si fossin de debò (natiu::inject).
//
// Protocol (Link.h; MotorServer.h el serveix, PluginMirror.h és el control):
//   control -> motor   call "viewOpen" uid -> { name, where, w, h, resizable } (o res: no hi ha el plugin)
//                      call "viewClose" uid
//                      { "t": "vack", "uid", "seq" }   { "t": "vin", "uid", "s": finestra, ... }   { "t": "vsize", "uid", "w", "h" }
//   motor -> control   'V' (binari, vegeu Sharer::pass)    { "t": "vend", "uid" } (la finestra s'ha tancat al motor)
#pragma once
#include "Link.h"
#include "Natiu.h"
#include <map>
#include <mutex>

namespace pview
{
using wing::JValue;
inline constexpr int kTile = 64;                    // els trossos que es comparen (píxels)
inline constexpr int kInFlight = 2;                 // imatges enviades sense resposta
inline constexpr float kQuality = 0.85f;            // el JPEG

// ---- L'entrada (ratolí i teclat), en JSON ----------------------------------------------------------------------------
inline JValue inputMessage (const std::string& uid, uint32_t sid, const natiu::Input& e)
{
    using namespace mixer::sync;
    JValue m = clink::msg ("vin");
    clink::put (m, "uid", text (uid));
    clink::put (m, "s", number ((double) sid));
    clink::put (m, "e", number (e.type));
    clink::put (m, "x", number (std::round (e.x * 100.0f) / 100.0));
    clink::put (m, "y", number (std::round (e.y * 100.0f) / 100.0));
    if (e.button != 0) clink::put (m, "b", number (e.button));
    if (e.mods != 0) clink::put (m, "m", number (e.mods));
    if (e.clicks != 1) clink::put (m, "c", number (e.clicks));
    if (std::abs (e.dx) > 0.0f) clink::put (m, "dx", number (e.dx));
    if (std::abs (e.dy) > 0.0f) clink::put (m, "dy", number (e.dy));
    if (e.smooth) clink::put (m, "sm", number (1));
    if (e.key.isNotEmpty()) clink::put (m, "k", text (e.key.toStdString()));
    if (e.text.isNotEmpty()) clink::put (m, "ch", text (e.text.toStdString()));
    return m;
}
inline natiu::Input inputOf (const JValue& m)
{
    auto num = [&m] (const char* k, double def) { const JValue* v = m.child (k); return v != nullptr ? v->number (def) : def; };
    auto str = [&m] (const char* k) { const JValue* v = m.child (k); return v != nullptr ? juce::String::fromUTF8 (v->str().c_str()) : juce::String(); };
    natiu::Input e;
    e.type = (int) num ("e", 0);
    e.x = (float) num ("x", 0); e.y = (float) num ("y", 0);
    e.button = (int) num ("b", 0); e.mods = (int) num ("m", 0); e.clicks = (int) num ("c", 1);
    e.dx = (float) num ("dx", 0); e.dy = (float) num ("dy", 0); e.smooth = num ("sm", 0) > 0.5;
    e.key = str ("k"); e.text = str ("ch");
    return e;
}

// ---- El motor: el que s'envia ----------------------------------------------------------------------------------------
class Sharer : private juce::Thread
{
public:
    // Una finestra que mira un control
    struct View
    {
        const void* owner = nullptr;                // el control (Server::Peer)
        clink::Pipe* pipe = nullptr;                // (vàlid mentre la vista hi és: remove espera que acabi la passada)
        std::string uid;
        std::atomic<uint32_t> win { 0 };            // la finestra del plugin (el fil de missatges la posa al dia)
        std::atomic<int> top { 0 };                 // l'alçada de la seva barra de títol (punts)
        std::atomic<bool> resizable { false };
        std::atomic<int> acked { 0 };
        std::atomic<bool> reset { true };           // la propera, sencera
        int seq = 0;
        struct Sent { juce::Image img; juce::Rectangle<int> at; };
        std::map<uint32_t, Sent> sent;              // el que té el control (0: la finestra; si no, la d'un desplegable)
        // (les proves)
        std::atomic<int> frames { 0 }, bytes { 0 };
    };

    Sharer() : juce::Thread ("Console Lab Mixer: finestres") {}
    ~Sharer() override { stop(); }
    void stop() { stopThread (3000); }

    std::shared_ptr<View> add (const void* owner, clink::Pipe* pipe, const std::string& uid)
    {
        const std::lock_guard<std::mutex> l (lock);
        for (auto& v : views)
            if (v->owner == owner && v->uid == uid) { v->reset = true; return v; }
        auto v = std::make_shared<View>();
        v->owner = owner; v->pipe = pipe; v->uid = uid;
        views.push_back (v);
        if (! isThreadRunning()) startThread();
        return v;
    }
    // Les treu (uid buit: totes les d'aquest control) i diu quines eren. Espera que acabi la passada d'ara.
    std::vector<std::string> remove (const void* owner, const std::string& uid = {})
    {
        std::vector<std::string> gone;
        const std::lock_guard<std::mutex> l (lock);
        for (auto it = views.begin(); it != views.end();)
            if ((*it)->owner == owner && (uid.empty() || (*it)->uid == uid)) { gone.push_back ((*it)->uid); it = views.erase (it); }
            else ++it;
        return gone;
    }
    std::shared_ptr<View> find (const void* owner, const std::string& uid)
    {
        const std::lock_guard<std::mutex> l (lock);
        for (auto& v : views) if (v->owner == owner && v->uid == uid) return v;
        return nullptr;
    }
    std::vector<std::shared_ptr<View>> all() { const std::lock_guard<std::mutex> l (lock); return views; }
    bool anyFor (const std::string& uid) { const std::lock_guard<std::mutex> l (lock); for (auto& v : views) if (v->uid == uid) return true; return false; }

private:
    std::mutex lock;                                // la llista, i cada passada sencera
    std::vector<std::shared_ptr<View>> views;

    void run() override
    {
        while (! threadShouldExit())
        {
            wait (33);
            const std::lock_guard<std::mutex> l (lock);
            bool want = false;
            for (auto& v : views) want |= v->win.load() != 0 && v->seq - v->acked.load() < kInFlight;
            if (! want) continue;
            const auto wins = natiu::ownWindows();
            for (auto& v : views) pass (*v, wins);
        }
    }

    struct Surface { uint32_t id; juce::Rectangle<int> at; juce::Image img; };

    // Una imatge per a un control, si ha canviat res. El bloc 'V':
    //   'V', uid (text), seq (int), flags (byte: 1 redimensionable), n (int), i n vegades:
    //     id, x, y, w, h (punts; x, y des de dalt a l'esquerra del contingut de la finestra), pw, ph (píxels),
    //     sencera (byte: 1 la imatge és nova, de pw x ph), trossos (int), i per tros: x, y, w, h (píxels), mida, el JPEG
    // La primera (id 0) és la finestra; les altres, els desplegables (de més al darrere a més al davant).
    void pass (View& v, const std::vector<natiu::Win>& wins)
    {
        const uint32_t wid = v.win.load();
        if (wid == 0 || v.seq - v.acked.load() >= kInFlight) return;
        const natiu::Win* main = nullptr;
        for (const auto& w : wins) if (w.id == wid) main = &w;
        if (main == nullptr) return;                                  // (minimitzada, o encara no es veu)
        const juce::Image whole = natiu::grab (wid);
        if (! whole.isValid()) return;
        const int top = v.top.load();
        const float scale = (float) whole.getWidth() / (float) main->bounds.getWidth();
        const int topPx = juce::roundToInt ((float) top * scale);
        if (whole.getHeight() - topPx < 2) return;
        std::vector<Surface> s;
        const juce::Point<int> origin (main->bounds.getX(), main->bounds.getY() + top);
        s.push_back ({ 0, { 0, 0, main->bounds.getWidth(), main->bounds.getHeight() - top },
                       whole.getClippedImage ({ 0, topPx, whole.getWidth(), whole.getHeight() - topPx }) });
        // els desplegables: finestres d'aquí per sobre de les flotants (com la del plugin mentre es comparteix: 3) que
        // toquen la del plugin (o un altre desplegable): els menús i els desplegables (101), les ajudes...
        std::vector<const natiu::Win*> pops;
        juce::RectangleList<int> area (main->bounds);
        for (bool grew = true; grew;)
        {
            grew = false;
            for (const auto& w : wins)
                if (w.layer > 3 && w.id != wid && std::find (pops.begin(), pops.end(), &w) == pops.end() && area.intersectsRectangle (w.bounds.expanded (4)))
                { pops.push_back (&w); area.add (w.bounds); grew = true; }
        }
        std::sort (pops.begin(), pops.end(), [] (const natiu::Win* a, const natiu::Win* b) { return a > b; });   // (wins: del davant al darrere)
        for (const auto* w : pops)
            if (auto img = natiu::grab (w->id); img.isValid()) s.push_back ({ w->id, w->bounds - origin, img });

        if (v.reset.exchange (false)) v.sent.clear();
        juce::MemoryOutputStream o;
        o.writeByte (clink::ViewMsg);
        o.writeString (juce::String::fromUTF8 (v.uid.c_str()));
        o.writeInt (v.seq + 1);
        o.writeByte (v.resizable.load() ? 1 : 0);
        o.writeInt ((int) s.size());
        bool any = s.size() != v.sent.size();
        std::map<uint32_t, View::Sent> next;
        for (const auto& x : s)
        {
            const auto it = v.sent.find (x.id);
            const bool full = it == v.sent.end() || it->second.img.getBounds() != x.img.getBounds();
            if (full || it->second.at != x.at) any = true;
            for (int k : { (int) x.id, x.at.getX(), x.at.getY(), x.at.getWidth(), x.at.getHeight(), x.img.getWidth(), x.img.getHeight() }) o.writeInt (k);
            o.writeByte (full ? 1 : 0);
            const auto strips = changed (full ? juce::Image() : it->second.img, x.img);
            o.writeInt ((int) strips.size());
            for (const auto& r : strips)
            {
                juce::MemoryOutputStream jpg;
                juce::JPEGImageFormat f;
                f.setQuality (kQuality);
                f.writeImageToStream (x.img.getClippedImage (r), jpg);
                for (int k : { r.getX(), r.getY(), r.getWidth(), r.getHeight(), (int) jpg.getDataSize() }) o.writeInt (k);
                o.write (jpg.getData(), jpg.getDataSize());
            }
            any |= ! strips.empty();
            next[x.id] = { x.img, x.at };
        }
        if (! any) return;
        v.sent = std::move (next);
        ++v.seq;
        v.frames.fetch_add (1);
        v.bytes.fetch_add ((int) o.getDataSize());
        v.pipe->post (o.getMemoryBlock());
    }

    // Els trossos que han canviat, units per files (sense la d'abans: tota)
    static std::vector<juce::Rectangle<int>> changed (const juce::Image& before, const juce::Image& now)
    {
        if (! before.isValid()) return { now.getBounds() };
        std::vector<juce::Rectangle<int>> out;
        const juce::Image::BitmapData a (before, juce::Image::BitmapData::readOnly), b (now, juce::Image::BitmapData::readOnly);
        const int W = now.getWidth(), H = now.getHeight();
        for (int ty = 0; ty < H; ty += kTile)
        {
            const int th = std::min (kTile, H - ty);
            int runFrom = -1;
            for (int tx = 0;; tx += kTile)
            {
                const bool end = tx >= W;
                bool diff = false;
                if (! end)
                {
                    const int tw = std::min (kTile, W - tx);
                    for (int y = ty; y < ty + th && ! diff; ++y)
                        diff = std::memcmp (a.getPixelPointer (tx, y), b.getPixelPointer (tx, y), (size_t) (tw * b.pixelStride)) != 0;
                }
                if (diff && runFrom < 0) runFrom = tx;
                if (! diff && runFrom >= 0)
                {
                    out.push_back ({ runFrom, ty, std::min (tx, W) - runFrom, th });
                    runFrom = -1;
                }
                if (end) break;
            }
        }
        return out;
    }
};

} // namespace pview
