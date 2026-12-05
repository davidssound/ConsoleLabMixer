// MotorServer.h - El motor escolta els controls (TCP, kPort) i s'anuncia a la xarxa local (UDP). Fil de missatges.
//
// Protocol (Link.h: cada missatge, un objecte JSON { "t": ... } o un bloc binari):
//   control -> motor
//     { "t": "hello", "name": "MacBook", "proto": 1 }     en connectar-se; el motor respon "full"
//     { "t": "ops", "seq": n, "ops": [...] }              els canvis del xou fets al control (Sync.h); el motor respon "ack"
//     { "t": "call", "id": n, "fn": "...", "a": ... }     una ordre (vegeu call()); el motor respon "ret"
//     { "t": "vack" / "vin" / "vsize", ... }              la finestra compartida d'un plugin (PluginView.h)
//     { "t": "mon", "solos": [ ids ], "cfg": {...}, "audio": b, "udp": port, "tok": t, "phys": n }   el seu monitor:
//                                                         els solos, els valors (Model::monitor), si en vol el so (té una
//                                                         targeta on treure'l) i per on (el port UDP del control i el
//                                                         testimoni dels datagrames; 0: per aquesta connexió, 'A') i les
//                                                         sortides de la targeta del motor on el vol directe (n, n + 1;
//                                                         -1: cap)
//   motor -> control
//     { "t": "full", "doc": {...}, "st": {...}, "ack": n, "mon": k }  el xou sencer (Sync.h: Mirror::full), l'estat del
//                                                         motor i la clau del seu monitor (la de "mouts", a l'estat)
//     { "t": "ops", "ops": [...] }                        canvis: del xou (d'un altre control o del motor) i de l'estat ("t")
//     { "t": "ack", "seq": n }                            ja ha aplicat les ops del control fins a la n
//     { "t": "ret", "id": n, "v": ... }                   la resposta d'una ordre (abans hi van els canvis que ha fet)
//     { "t": "bye", "why": "..." }                        no el vol (una altra versió del protocol)
//     'M' ... / 'R' ...                                   els mesuradors (30 per segon, amb el seu monitor) i l'espectre de l'RTA
//     'A' ...                                             el so del seu monitor, si el vol i l'UDP no li arriba
//   motor -> control, per UDP (al port que ha dit el control)
//     [ testimoni ][ 'A' ... ] / [ testimoni ][ 'P' ]     el so del seu monitor (trossos de 128) i, 4 per segon, que hi és
//     'V' ... / { "t": "vend", "uid" }                    la finestra compartida d'un plugin (PluginView.h)
//
// L'estat del motor ("t", status()): el que no és del xou i la interfície vol ensenyar: la targeta, la CPU, els talls,
// la latència, l'escena d'ara, el timecode, el MIDI, la gravació, desfer, els fils, la càrrega dels plugins, el nom del xou,
// el que sent cada canal ("escolta": Canal → Reconeix les entrades... i Processa els canals...) i els monitors que surten per sortides del motor
// ("mouts": de quin control, i per quines).
//
// Cada control té el seu monitor (els seus solos i els seus valors): el motor en fa un per a cadascun (MixState::mons, la
// clau és monKey) i, si el control el vol sentir, un fil (AudioSender) n'agafa el so del MonRing i l'hi envia: per UDP
// (un datagrama cada 128 mostres; si se'n perd un, el control l'amaga) o, si l'UDP no li arriba, per la connexió ('A').
// Un control també el pot demanar directe a dues sortides de la targeta del motor ("phys": des d'aquest ordinador, o des
// d'un altre si el tècnic té, per exemple, uns cascos sense fils connectats al motor): sense xarxa ni coixí, amb el
// retard dels mains. Ningú més no sent ni veu els solos d'un control.
//
// Les finestres que demana un control d'aquest mateix Mac (la d'un plugin, les del motor) es posen al davant del control
// (Natiu.h: el control cedeix el lloc i el motor s'activa).
#pragma once
#include <set>
#include "Link.h"
#include "MotorSession.h"
#include "Natiu.h"
#include "PluginView.h"

namespace motor
{

class Server : private juce::InterprocessConnectionServer, private juce::Timer, private juce::AsyncUpdater
{
public:
    // port 0: el primer lliure a partir de kPort (les proves i les captures)
    Server (Session& s, const juce::String& name, int wantPort = clink::kPort, bool advertise = true)
        : ses (s), hub (s.model), motorName (name)
    {
        for (int p = wantPort > 0 ? wantPort : clink::kPort + 10, tries = 0; tries < 40; ++p, ++tries)
            if (beginWaitingForSocket (p)) { listenPort = p; break; }
            else if (wantPort > 0) break;
        if (listenPort > 0 && advertise)
            advertiser = std::make_unique<juce::NetworkServiceDiscovery::Advertiser> (clink::kService, name, clink::kDiscoveryPort, listenPort);
        rebuildStatus (true);
        statusTree.reset();
        ses.monitors = [this] { return monitorList(); };
        audio.engine = &ses.engine;
        audio.start();
        startTimerHz (30);
    }
    ~Server() override
    {
        stopTimer();
        audio.stopThread (2000);
        ses.monitors = nullptr;
        ses.monitorsChanged();
        sharer.stop();
        advertiser = nullptr;
        stop();
        cancelPendingUpdate();
        { const std::lock_guard<std::mutex> l (newMutex); fresh.clear(); }
        peers.clear();
    }

    int port() const { return listenPort; }
    bool listening() const { return listenPort > 0; }
    struct PeerInfo { juce::String name, ip; };
    std::vector<PeerInfo> controls() const
    {
        std::vector<PeerInfo> v;
        for (const auto& p : peers) if (p->hello && p->pipe->up.load()) v.push_back ({ p->name, p->ip });
        return v;
    }
    std::function<void()> onControls;                         // els controls connectats han canviat
    std::function<void (const juce::String&)> onPanel;        // un control demana una finestra del motor ("audio", "plugins")
    std::function<void()> onQuit;                             // un control demana tancar el motor
    const wing::JValue& status() const { return statusTree.now; }
    // (les proves: un motor dins de l'app del control, al mateix fil) llegeix ara el que han enviat els controls
    void pump() { adopt(); for (size_t k = 0; k < peers.size(); ++k) drain (*peers[k]); }
    // (les proves) els mesuradors i l'estat, ara (com el temporitzador)
    void tickNow() { timerCallback(); }

    // Ara mateix, els canvis del motor als controls (el temporitzador ja ho fa 30 vegades per segon)
    void flush (bool force = false, bool cpuToo = false)
    {
        wing::JValue ops = hub.local (force);
        rebuildStatus (cpuToo);
        for (auto& o : statusTree.take().items) ops.items.push_back (std::move (o));
        if (ops.items.empty()) return;
        auto m = clink::msg ("ops");
        clink::put (m, "ops", std::move (ops));
        const auto b = clink::pack (m);
        for (auto& p : peers) if (p->hello) p->pipe->post (b);
    }

private:
    struct Peer
    {
        std::unique_ptr<clink::Pipe> pipe;
        juce::String name, ip;
        uint32_t lastSeq = 0;
        bool hello = false, gone = false;
        int rtaBands = 0;
        // el seu monitor
        int monKey = 0;
        std::vector<int> solos;
        wing::JValue mon;                                    // els valors (Model::monitor; Null: els de per defecte)
        bool wantAudio = false;
        std::shared_ptr<mixer::MonRing> ring;                // (si en vol el so)
        int monPhys = -1;                                    // també directe a les sortides monPhys, monPhys + 1 del motor
        int udpPort = 0;                                     // on vol el so per UDP (0: per la connexió TCP)
        juce::uint32 udpTok = 0;                             // (el testimoni que hi va al davant)
        std::shared_ptr<juce::DatagramSocket> udp;
    };

    // El so dels monitors cap als seus controls: cada 2 ms, el que hi ha a cada MonRing, a trossos de kFrames
    struct AudioSender : juce::Thread
    {
        // trossos de 128 mostres (2,7 ms a 48 kHz); per TCP, com a molt 128 a la cua (uns 340 ms)
        static constexpr int kFrames = 128, kMaxQueued = 128;
        static constexpr double kPingMs = 250.0;
        struct Out
        {
            std::shared_ptr<mixer::MonRing> ring;
            clink::Pipe* pipe;
            std::shared_ptr<juce::DatagramSocket> udp;       // nullptr: per TCP (pipe)
            juce::String ip;
            int port = 0;
            juce::uint32 tok = 0;
            double pingAt = 0.0;
        };
        AudioSender() : juce::Thread ("Console Lab Mixer: el so dels monitors") {}
        // (dins seu: a Windows, Server no pot dir juce::Thread, que hereta en privat d'InterprocessConnectionServer)
        void start() { startThread (Priority::high); }
        // (fil de missatges) on va cada un; quan torna, el fil ja no fa servir els d'abans
        void set (std::vector<Out> v) { const std::lock_guard<std::mutex> l (lock); outs = std::move (v); }
        void run() override
        {
            std::vector<float> buf ((size_t) kFrames * 2);
            std::vector<juce::uint8> dg ((size_t) (clink::kUdpHeader + clink::kAudioHeader + kFrames * 6));
            while (! threadShouldExit())
            {
                {
                    const std::lock_guard<std::mutex> l (lock);
                    const double fs = engine != nullptr ? engine->sampleRate() : 48000.0;
                    const double now = juce::Time::getMillisecondCounterHiRes();
                    for (auto& o : outs)
                    {
                        // només trossos sencers (tots fan kFrames: el control veu de seguida si se n'ha perdut algun)
                        while (o.ring->available() >= kFrames)
                        {
                            uint64_t first = 0;
                            const int n = o.ring->read (buf.data(), kFrames, first);
                            if (o.udp != nullptr)
                            {
                                const int sz = clink::udpAudio (dg.data(), o.tok, (int64_t) first, fs, buf.data(), n);
                                if (o.udp->write (o.ip, o.port, dg.data(), sz) != sz) ++udpErrors;
                            }
                            else if (o.pipe->up.load()) lost += o.pipe->postAudio (clink::audioBlock ((int64_t) first, fs, buf.data(), n), kMaxQueued);
                        }
                        if (o.udp != nullptr && now - o.pingAt >= kPingMs)
                        {
                            o.pingAt = now;
                            const int sz = clink::udpPing (dg.data(), o.tok);
                            o.udp->write (o.ip, o.port, dg.data(), sz);
                        }
                    }
                }
                wait (1);
            }
        }
        mixer::Engine* engine = nullptr;
        std::atomic<int> lost { 0 }, udpErrors { 0 };        // (trossos llençats: la xarxa no hi arribava; l'UDP no ha sortit)
    private:
        std::mutex lock;
        std::vector<Out> outs;
    };
    Session& ses;
    mixer::sync::Hub hub;
    juce::String motorName;
    mixer::sync::Tree statusTree;
    std::vector<std::unique_ptr<Peer>> peers;
    std::mutex newMutex;
    std::vector<std::unique_ptr<Peer>> fresh;                // (del fil del servidor al de missatges)
    std::unique_ptr<juce::NetworkServiceDiscovery::Advertiser> advertiser;
    int listenPort = 0, tick = 0, midiSeq = 0;
    juce::String lastMidiSeen;
    double lastMidiAt = 0.0;
    Peer* rtaPeer = nullptr;
    std::vector<float> rtaNow;
    pview::Sharer sharer;                                    // les finestres dels plugins que miren els controls
    std::set<std::string> sharedOpened;                      // (les que s'han obert perquè un control les vol mirar)
    AudioSender audio;
    int nextMonKey = 0;
public:
    // (les proves) el que s'ha enviat d'una finestra compartida: imatges i bytes
    std::pair<int, int> viewStats (const std::string& uid)
    {
        for (auto& v : sharer.all()) if (v->uid == uid) return { v->frames.load(), v->bytes.load() };
        return { 0, 0 };
    }
private:

    // (fil del servidor) un control nou
    juce::InterprocessConnection* createConnectionObject() override
    {
        auto p = std::make_unique<Peer>();
        p->pipe = std::make_unique<clink::Pipe>();
        Peer* raw = p.get();
        p->pipe->onReceive = [this, raw] { adopt(); drain (*raw); };
        p->pipe->onUp = [this] { adopt(); };
        p->pipe->onDown = [this, raw] { raw->gone = true; triggerAsyncUpdate(); };
        auto* c = p->pipe.get();
        { const std::lock_guard<std::mutex> l (newMutex); fresh.push_back (std::move (p)); }
        triggerAsyncUpdate();
        return c;
    }
    void handleAsyncUpdate() override
    {
        adopt();
        const auto n = peers.size();
        bool monGone = false;
        for (auto& p : peers) if (p->gone && rtaPeer == p.get()) { rtaPeer = nullptr; ses.engine.setRta (-1, true); }
        for (auto& p : peers) if (p->gone) for (const auto& uid : sharer.remove (p.get())) closeShared (uid);
        for (auto& p : peers) monGone |= p->gone && p->hello;
        if (monGone)
        {
            audio.set (audioOuts ([] (const Peer& p) { return ! p.gone; }));     // (abans d'esborrar les connexions)
            ses.monitorsChanged();
        }
        peers.erase (std::remove_if (peers.begin(), peers.end(), [] (const auto& p) { return p->gone; }), peers.end());
        if (peers.size() != n && onControls) onControls();
    }

    // ---- Els monitors (un per control) ---------------------------------------------------------------------------
    std::vector<mixer::MonCfg> monitorList() const
    {
        std::vector<mixer::MonCfg> v;
        for (const auto& p : peers)
            if (p->hello && ! p->gone && p->pipe->up.load())          // (una connexió tallada ja no en té)
            {
                auto c = ses.model.monitorCfg (p->solos, p->mon);
                c.key = p->monKey;
                c.out = p->wantAudio ? p->ring : nullptr;
                c.phys = p->monPhys;
                v.push_back (std::move (c));
            }
        return v;
    }
    template <typename F> std::vector<AudioSender::Out> audioOuts (F keep)
    {
        std::vector<AudioSender::Out> v;
        for (const auto& p : peers)
            if (p->hello && p->wantAudio && p->ring != nullptr && keep (*p))
            {
                AudioSender::Out o;
                o.ring = p->ring;
                o.pipe = p->pipe.get();
                if (p->udpPort > 0 && p->ip.isNotEmpty())
                {
                    if (p->udp == nullptr) p->udp = std::make_shared<juce::DatagramSocket> (false);
                    o.udp = p->udp; o.ip = p->ip; o.port = p->udpPort; o.tok = p->udpTok;
                }
                v.push_back (std::move (o));
            }
        return v;
    }
    void updateAudio() { audio.set (audioOuts ([] (const Peer& p) { return ! p.gone; })); }
    void adopt()
    {
        std::vector<std::unique_ptr<Peer>> got;
        { const std::lock_guard<std::mutex> l (newMutex); got.swap (fresh); }
        for (auto& p : got) { p->ip = p->pipe->getConnectedHostName(); peers.push_back (std::move (p)); }
    }

    void send (Peer& p, const wing::JValue& m) { p.pipe->post (m); }
    void sendFull (Peer& p)
    {
        auto m = clink::msg ("full");
        clink::put (m, "doc", hub.full());
        clink::put (m, "st", statusTree.now);
        clink::put (m, "ack", mixer::sync::number (p.lastSeq));
        clink::put (m, "mon", mixer::sync::number (p.monKey));          // (el seu monitor, a "mouts")
        send (p, m);
    }

    // Els missatges d'un control, en ordre
    void drain (Peer& p)
    {
        juce::MemoryBlock b;
        while (! p.gone && p.pipe->next (b))
        {
            wing::JValue m;
            if (! clink::unpack (b, m)) continue;
            const std::string t = clink::typeOf (m);
            if (t == "hello")
            {
                const wing::JValue* proto = m.child ("proto");
                if (proto == nullptr || (int) proto->number() != clink::kProto)
                {
                    auto bye = clink::msg ("bye");
                    clink::put (bye, "why", mixer::sync::text ("El motor i el control són de versions diferents"));
                    send (p, bye);
                    continue;
                }
                if (const wing::JValue* n = m.child ("name")) p.name = S (n->str());
                flush();
                p.hello = true;
                p.monKey = ++nextMonKey;
                ses.monitorsChanged();
                ses.tallsLog.note (U ("es connecta un control: ") + p.name);
                sendFull (p);
                if (onControls) onControls();
            }
            else if (t == "ops" && p.hello)
            {
                const wing::JValue* ops = m.child ("ops");
                const wing::JValue* seq = m.child ("seq");
                if (ops == nullptr || seq == nullptr) continue;
                flush();
                ses.tallsLog.note (U ("canvis d'un control (") + p.name + ")");
                hub.fromControl (*ops);
                p.lastSeq = (uint32_t) seq->number();
                auto fwd = clink::msg ("ops");
                clink::put (fwd, "ops", *ops);
                const auto fb = clink::pack (fwd);
                for (auto& o : peers) if (o.get() != &p && o->hello) o->pipe->post (fb);
                auto ack = clink::msg ("ack");
                clink::put (ack, "seq", *seq);
                send (p, ack);
                ses.changed();
            }
            else if (t == "call" && p.hello)
            {
                const wing::JValue* id = m.child ("id");
                const wing::JValue* fn = m.child ("fn");
                if (id == nullptr || fn == nullptr) continue;
                static const wing::JValue none;
                const wing::JValue* a = m.child ("a");
                flush();
                if (fn->str() != "ping" && fn->str() != "rta") ses.tallsLog.note (U ("ordre d'un control: ") + S (fn->str()));
                bool force = false;
                wing::JValue v = call (p, fn->str(), a != nullptr ? *a : none, force);
                flush (force);
                auto r = clink::msg ("ret");
                clink::put (r, "id", *id);
                clink::put (r, "v", std::move (v));
                send (p, r);
            }
            else if (t == "full?" && p.hello) { flush(); sendFull (p); }
            // el seu monitor: els solos, els valors i si en vol el so
            else if (t == "mon" && p.hello)
            {
                p.solos.clear();
                if (const wing::JValue* so = m.child ("solos")) for (const auto& x : so->items) p.solos.push_back ((int) x.number (-1));
                if (const wing::JValue* c = m.child ("cfg")) p.mon = *c;
                const bool want = mixer::Model::flag (&m, "audio");
                p.monPhys = (int) mixer::Model::num (&m, "phys", -1);
                const int port = (int) mixer::Model::num (&m, "udp", 0);
                const auto tok = (juce::uint32) mixer::Model::num (&m, "tok", 0);
                if (want && ! p.wantAudio) p.ring = std::make_shared<mixer::MonRing>();       // (nou: sense so d'abans)
                if (want != p.wantAudio || port != p.udpPort || tok != p.udpTok) { p.wantAudio = want; p.udpPort = port; p.udpTok = tok; updateAudio(); }
                ses.monitorsChanged();
            }
            // la finestra compartida d'un plugin: el ratolí i el teclat, la resposta a una imatge, la mida
            else if (t == "vin" && p.hello)
            {
                if (auto v = sharer.find (&p, str (m, "uid")))
                {
                    const auto sid = (uint32_t) mixer::Model::num (&m, "s", 0);
                    const natiu::Input e = pview::inputOf (m);
                    if (sid == 0) natiu::inject (v->win.load(), (float) v->top.load(), e);
                    else natiu::inject (sid, 0.0f, e);
                }
            }
            else if (t == "vack" && p.hello)
            {
                if (auto v = sharer.find (&p, str (m, "uid")))
                    v->acked = std::max (v->acked.load(), (int) mixer::Model::num (&m, "seq", 0));
            }
            else if (t == "vsize" && p.hello)
                ses.rack->setEditorSize (str (m, "uid"), (int) mixer::Model::num (&m, "w", 0), (int) mixer::Model::num (&m, "h", 0));
        }
    }

    // ---- Les ordres --------------------------------------------------------------------------------------------
    static int num (const wing::JValue& a, int k, int def = -1) { return k < (int) a.items.size() ? (int) a.items[(size_t) k].number (def) : def; }
    static std::string str (const wing::JValue& a, const char* key) { const wing::JValue* v = a.child (key); return v != nullptr ? v->str() : std::string(); }
    wing::JValue call (Peer& p, const std::string& fn, const wing::JValue& a, bool& force)
    {
        using namespace mixer::sync;
        auto pair = [] (int x, int y) { JValue v = array(); v.items.push_back (number (x)); v.items.push_back (number (y)); return v; };
        auto boolean = [] (bool b) { JValue v; v.setBool (b); return v; };
        if (fn == "recall") ses.recallCue (num (a, 0), num (a, 1));
        else if (fn == "store") ses.storeCue (num (a, 0), num (a, 1));
        else if (fn == "addSong") return number (ses.addSong());
        else if (fn == "addPart") return number (ses.addPart (num (a, 0), num (a, 1)));
        else if (fn == "sortCues")
        {
            std::pair<int, int> also { num (a, 0), num (a, 1) };
            const bool moved = ses.sortCues (also.first >= 0 ? &also : nullptr);
            JValue v = pair (also.first, also.second);
            v.items.push_back (boolean (moved));
            return v;
        }
        else if (fn == "ping") return boolean (true);
        else if (fn == "go") ses.go();
        else if (fn == "back") ses.back();
        else if (fn == "cue") { ses.cueSong = num (a, 0); ses.cueSub = num (a, 1); ses.changed(); }
        else if (fn == "rec")
        {
            if (a.boolean()) return text (ses.startRecording().toStdString());
            ses.stopRecording();
        }
        else if (fn == "recFolder") { ses.settings->setValue ("recFolder", S (a.str())); ses.changed(); }
        else if (fn == "recBits") { ses.settings->setValue ("recBits", (int) a.number()); ses.changed(); }
        else if (fn == "undo") ses.undo();
        else if (fn == "redo") ses.redo();
        else if (fn == "tcFollow") ses.setTcFollow (a.boolean());
        else if (fn == "ltcIn") ses.setLtcInput ((int) a.number (-1));
        else if (fn == "midiIn") ses.setMidiInput (S (a.str()));
        else if (fn == "midiCh") ses.setMidiChannel ((int) a.number());
        else if (fn == "pc") ses.setPcOn (a.boolean());
        else if (fn == "msc") ses.setMscOn (a.boolean());
        else if (fn == "threads") ses.setThreadSetting ((int) a.number (-1));
        else if (fn == "new") ses.newScene();
        else if (fn == "open") return text (ses.openText (str (a, "text"), S (str (a, "path")), S (str (a, "tpl"))).toStdString());
        else if (fn == "saved") ses.markSaved (S (a.str()));
        else if (fn == "capture") { ses.captureStates ((int) a.number (-1)); force = true; }
        else if (fn == "editor") { ses.rack->openEditor (a.str()); if (isLocal (p)) natiu::activateSelf(); }
        else if (fn == "viewOpen") return viewOpen (p, a.str());
        else if (fn == "viewClose") { sharer.remove (&p, a.str()); closeShared (a.str()); }
        else if (fn == "clearTalls") ses.blockLoad.clearTalls();
        else if (fn == "listen") { if (a.boolean()) ses.startListening(); else ses.stopListening(); }
        else if (fn == "automix")                 // [ engegada, segons per dB, segons per pas, marge (dB), la taula de prioritats, la veu per sobre de la banda (dB; -999: no) ]
        {
            auto n = [&a] (int k, double d) { return k < (int) a.items.size() ? a.items[(size_t) k].number (d) : d; };
            const double vm = n (5, -999);                                   // (la veu per sobre de la banda; -999: no es mira)
            ses.setAutoMix (n (0, 0) > 0.5, n (1, 20), n (2, 3), n (3, 6), a.items.size() > 4 ? a.items[4].str() : std::string(),
                            vm < -100 ? std::nan ("") : vm);
            force = true;
        }
        else if (fn == "automixForget") { ses.autoMixForget(); force = true; }
        else if (fn == "eqStyle") { ses.setEqStyle (a.str()); force = true; }
        else if (fn == "instrument") { ses.fixInstrument (num (a, 0), a.items.size() > 1 ? a.items[1].str() : std::string()); force = true; }
        else if (fn == "auto") ses.autoAdjust (num (a, 0), num (a, 1, 0), (float) (a.items.size() > 2 ? a.items[2].number (-12) : -12.0));
        else if (fn == "panel") { if (onPanel) onPanel (S (a.str())); if (isLocal (p)) natiu::activateSelf(); }
        else if (fn == "quit") { if (onQuit) juce::MessageManager::callAsync ([q = onQuit] { q(); }); }
        else if (fn == "rta")
        {
            const int id = num (a, 0);
            if (id < 0) { if (rtaPeer == &p) { rtaPeer = nullptr; ses.engine.setRta (-1, true); } }
            else { rtaPeer = &p; p.rtaBands = juce::jlimit (8, 512, num (a, 2, 100)); ses.engine.setRta (id, num (a, 1, 1) != 0); }
        }
        else if (fn == "plugins")
        {
            // la llista de plugins (XML de KnownPluginList) i la latència coneguda de cadascun (ms)
            JValue v = object();
            if (auto xml = ses.rack->known.createXml()) v.members.emplace_back ("xml", text (xml->toString (juce::XmlElement::TextFormat().singleLine()).toStdString()));
            JValue lat = object();
            for (const auto& d : ses.rack->known.getTypes())
                if (const double ms = ses.rack->latencyMs (d); ms >= 0.0) lat.members.emplace_back (d.createIdentifierString().toStdString(), number (ms));
            v.members.emplace_back ("lat", std::move (lat));
            return v;
        }
        else if (fn == "measure")
        {
            // la latència d'un plugin de la llista (l'obre aquí): mostres, -1 si no s'obre
            for (const auto& d : ses.rack->known.getTypes())
                if (d.createIdentifierString().toStdString() == a.str()) return number (ses.rack->measureLatency (d));
            return number (-1);
        }
        else if (fn == "midiDevices")
        {
            JValue v = array();
            for (const auto& d : juce::MidiInput::getAvailableDevices())
            {
                JValue o = object();
                o.members.emplace_back ("id", text (d.identifier.toStdString()));
                o.members.emplace_back ("name", text (d.name.toStdString()));
                v.items.push_back (std::move (o));
            }
            return v;
        }
        return {};
    }

    // Un control d'aquest mateix Mac (les finestres que demana, al davant)
    static bool isLocal (const Peer& p)
    {
        return clink::isOwnAddress (p.ip);
    }

    // ---- La finestra compartida d'un plugin (PluginView.h) ---------------------------------------------------------
    // L'obre (si no ho era) i la comença a enviar a aquest control
    wing::JValue viewOpen (Peer& p, const std::string& uid)
    {
        using namespace mixer::sync;
        if (ses.rack->find (uid) == nullptr) return {};
        if (ses.rack->editorWindow (uid) == nullptr) { ses.rack->openEditor (uid); sharedOpened.insert (uid); }
        auto* w = ses.rack->editorWindow (uid);
        if (w == nullptr || w->getContentComponent() == nullptr) return {};
        w->setAlwaysOnTop (true);                                  // (per sobre de tot a la pantalla del motor: PluginView.h)
        updateView (*sharer.add (&p, p.pipe.get(), uid), *w);
        auto boolean = [] (bool b) { JValue v; v.setBool (b); return v; };
        JValue o = object();
        o.members.emplace_back ("name", text (w->getName().toStdString()));
        o.members.emplace_back ("where", text (ses.rack->host.where ? ses.rack->host.where (uid).toStdString() : std::string()));
        o.members.emplace_back ("w", number (w->getContentComponent()->getWidth()));
        o.members.emplace_back ("h", number (w->getContentComponent()->getHeight()));
        o.members.emplace_back ("resizable", boolean (w->isResizable()));
        return o;
    }
    void updateView (pview::Sharer::View& v, juce::DocumentWindow& w)
    {
        v.win = natiu::windowOf (w);
        v.top = w.getPeer() != nullptr ? w.getPeer()->getFrameSize().getTop() : 0;
        v.resizable = w.isResizable();
    }
    // Ja no la mira ningú: si s'havia obert per a això, es tanca; si no, torna a ser una finestra normal
    void closeShared (const std::string& uid)
    {
        if (sharer.anyFor (uid)) return;
        const bool opened = sharedOpened.erase (uid) > 0;
        juce::MessageManager::callAsync ([this, uid, opened, alive = juce::WeakReference<Server> (this)]
        {
            if (alive == nullptr || sharer.anyFor (uid)) return;
            if (opened) ses.rack->closeEditor (uid);
            else if (auto* w = ses.rack->editorWindow (uid)) w->setAlwaysOnTop (false);
        });
    }
    // (30 vegades per segon) on és cada finestra; les que s'han tancat al motor, s'acaben també al control
    void updateViews()
    {
        for (auto& v : sharer.all())
        {
            if (auto* w = ses.rack->editorWindow (v->uid); w != nullptr && w->isVisible()) { updateView (*v, *w); continue; }
            for (auto& p : peers)
                if (p.get() == v->owner)
                {
                    auto end = clink::msg ("vend");
                    clink::put (end, "uid", mixer::sync::text (v->uid));
                    p->pipe->post (end);
                    sharer.remove (p.get(), v->uid);
                }
            sharedOpened.erase (v->uid);
        }
    }
    JUCE_DECLARE_WEAK_REFERENCEABLE (Server)

    // ---- L'estat del motor -------------------------------------------------------------------------------------
    void rebuildStatus (bool cpuToo)
    {
        using namespace mixer::sync;
        JValue& t = statusTree.now;
        auto set = [] (JValue& o, const char* k, JValue v) { if (JValue* c = o.child (k)) *c = std::move (v); else o.members.emplace_back (k, std::move (v)); };
        auto boolean = [] (bool b) { JValue v; v.setBool (b); return v; };
        auto str = [] (const juce::String& s) { return text (s.toStdString()); };
        // el xou
        JValue show = object();
        set (show, "name", str (ses.sceneName()));
        set (show, "path", str (ses.showPath));
        set (show, "tpl", str (ses.fromTemplate));
        set (show, "unsaved", boolean (ses.hasUnsaved()));
        set (t, "show", std::move (show));
        // la targeta
        JValue dev = object();
        set (dev, "rate", number (ses.sampleRate()));
        set (dev, "ins", number (ses.numIns()));
        set (dev, "outs", number (ses.numOuts()));
        if (auto* d = ses.dm.getCurrentAudioDevice(); d != nullptr && d->getCurrentSampleRate() > 0)
        {
            const double r = d->getCurrentSampleRate();
            set (dev, "name", str (d->getName()));
            set (dev, "inMs", number (1000.0 * d->getInputLatencyInSamples() / r));
            set (dev, "outMs", number (1000.0 * d->getOutputLatencyInSamples() / r));
            set (dev, "bufMs", number (1000.0 * d->getCurrentBufferSizeSamples() / r));
        }
        set (dev, "lat", number (ses.engine.latency()));
        set (dev, "fs", number (ses.engine.sampleRate()));
        set (t, "dev", std::move (dev));
        // la CPU (unes 6 vegades per segon)
        if (cpuToo || t.child ("cpu") == nullptr)
        {
            JValue cpu = object();
            const auto st = ses.dm.getAudioDeviceSetup();
            const bool combined = st.inputDeviceName.isNotEmpty() && st.outputDeviceName.isNotEmpty() && st.inputDeviceName != st.outputDeviceName;
            set (cpu, "audio", number (std::round (ses.dm.getCpuUsage() * 1000.0) / 1000.0));
            set (cpu, "buffer", number (std::round (ses.blockLoad.take() * 1000.0f) / 1000.0));
            set (cpu, "talls", number (ses.blockLoad.audible.load()));
            set (cpu, "lastLost", number (ses.blockLoad.lastLost.load()));
            set (cpu, "maxLost", number (ses.blockLoad.maxLost.load()));
            set (cpu, "small", number (ses.blockLoad.small.load()));
            set (cpu, "timed", boolean (ses.blockLoad.timed.load()));
            set (cpu, "driver", boolean (ses.blockLoad.driver.load()));
            set (cpu, "xruns", number (ses.dm.getXRunCount()));
            set (cpu, "combined", boolean (combined));
            set (t, "cpu", std::move (cpu));
        }
        // les escenes, el timecode i el MIDI
        JValue cue = array();
        cue.items.push_back (number (ses.cueSong)); cue.items.push_back (number (ses.cueSub));
        set (t, "cue", std::move (cue));
        set (t, "step", number (ses.stepSeq));
        JValue tc = object();
        set (tc, "h", number (ses.tcNow.h)); set (tc, "m", number (ses.tcNow.m)); set (tc, "s", number (ses.tcNow.s));
        set (tc, "f", number (ses.tcNow.f)); set (tc, "rate", number (ses.tcNow.rate));
        set (tc, "src", number (ses.tcSource));
        set (tc, "run", boolean (ses.tcRunning()));
        set (tc, "follow", boolean (ses.tcFollow()));
        set (tc, "ltcIn", number (ses.ltcInput()));
        set (t, "tc", std::move (tc));
        if (ses.lastMidi != lastMidiSeen || ses.lastMidiMs != lastMidiAt) { lastMidiSeen = ses.lastMidi; lastMidiAt = ses.lastMidiMs; ++midiSeq; }
        JValue midi = object();
        set (midi, "in", str (ses.midiInput()));
        set (midi, "ch", number (ses.midiChannel()));
        set (midi, "pc", boolean (ses.pcOn()));
        set (midi, "msc", boolean (ses.mscOn()));
        set (midi, "open", number (ses.midiOpen()));
        set (midi, "last", str (ses.lastMidi));
        set (midi, "seq", number (midiSeq));
        set (t, "midi", std::move (midi));
        // gravar
        JValue rec = object();
        set (rec, "on", boolean (ses.recording));
        set (rec, "take", str (ses.recTake.getFullPathName()));
        set (rec, "start", number ((double) ses.recStarted.toMilliseconds()));
        set (rec, "drops", number (ses.recorder.drops.load()));
        set (rec, "folder", str (ses.recFolder().getFullPathName()));
        set (rec, "bits", number (ses.recBits()));
        set (t, "rec", std::move (rec));
        // reconèixer què entra (Canal → Reconeix les entrades... i Processa els canals...): per canal, l'instrument (Recon.h), la confiança (%),
        // l'etiqueta que ho ha decidit, quant ha sonat (s), el nivell més alt (dBFS), les etiquetes més altes, l'EQ, i el
        // pic i el COMP de partida
        JValue esc = object();
        set (esc, "ok", boolean (Escolta::available()));
        set (esc, "on", boolean (ses.listening));
        set (esc, "secs", number (ses.listening ? (double) (int) (juce::Time::getCurrentTime() - ses.listenStarted).inSeconds() : 0.0));
        JValue chans = object();
        for (const auto& r : ses.heard)
        {
            if (ses.model.strip (r.id) == nullptr) continue;
            JValue o = object();
            set (o, "k", text (r.guess.key));
            set (o, "c", number (std::round (r.guess.conf * 100.0f)));
            set (o, "why", text (r.guess.why));
            set (o, "hk", text (r.sense.key));                       // el que se sent (sense el nom del canal)
            set (o, "hc", number (std::round (r.sense.conf * 100.0f)));
            set (o, "hw", text (r.sense.why));
            set (o, "lc", number (r.lc));
            set (o, "s", number (std::floor (r.secs)));
            set (o, "db", number (std::round (r.peakDb)));
            juce::String top;
            for (const auto& [l, x] : r.top) top << (top.isEmpty() ? "" : ", ") << juce::String (l) << " " << juce::roundToInt (x * 100.0f);
            set (o, "top", text (top.toStdString()));
            JValue eq = array();                                     // l'EQ de partida: [ forma, f, g, q, pendent ] per banda
            for (const auto& b : r.eq)
            {
                JValue x = array();
                for (double v : { (double) b.shape, b.f, b.g, b.q, (double) b.slope }) x.items.push_back (number (v));
                eq.items.push_back (std::move (x));
            }
            set (o, "eq", std::move (eq));
            if (r.comp.ok)                                           // el TRIM i el COMP de partida: [ llindar, ràtio, atac,
            {                                                        //   alliberament, knee, reducció, pic, GAIN, i (la mescla)
                JValue c = array();                                  //   el volum abans i després, el canvi del LO CUT i l'EQ, i
                                                                     //   el volum abans i després de tota l'escolta ]
                for (float v : { r.comp.thr, r.comp.ratio, r.comp.att, r.comp.rel, r.comp.knee, r.comp.gr, r.comp.peak, r.comp.gain,
                                 r.comp.in, r.comp.out, r.comp.shift, r.comp.inAll, r.comp.outAll })
                    c.items.push_back (number (std::round (v * 10.0f) / 10.0));
                set (o, "comp", std::move (c));
            }
            if (r.gate.ok)                                           // el GATE: la ràtio (GATE: porta) i [ llindar, RANGE,
            {                                                        //   atac, hold, alliberament, els cops, la sang, just ]
                JValue gv = array();
                for (float v : { r.gate.thr, r.gate.range, r.gate.att, r.gate.hold, r.gate.rel, r.gate.hits, r.gate.bleed, r.gate.tight ? 1.0f : 0.0f })
                    gv.items.push_back (number (std::round (v * 10.0f) / 10.0));
                set (o, "gate", std::move (gv));
                set (o, "gr", text (r.gate.ratio));
            }
            set (o, "kw", number (std::round (r.kw * 10.0f) / 10.0));
            chans.members.emplace_back (std::to_string (r.id), std::move (o));
        }
        set (esc, "ch", std::move (chans));
        // els botons AUTO: el que espera cada canal (els mòduls, i els segons de so que n'ha sentit), el que s'hi està posant
        // (g: els mòduls; p: el paràmetre que es mou ara) i el que ha fet l'últim
        JValue au = object(), am = object();
        std::set<int> autoIds;
        for (const auto& [id, j] : ses.autos) autoIds.insert (id);
        for (const auto& [id, g] : ses.glides) autoIds.insert (id);
        for (int id : autoIds)
        {
            JValue o = object();
            const auto j = ses.autos.find (id);
            const auto g = ses.glides.find (id);
            set (o, "m", number (j != ses.autos.end() ? j->second.mods : 0));
            set (o, "s", number (j != ses.autos.end() ? std::floor (std::min (j->second.fed, Session::kAutoSecs)) : 0.0));
            set (o, "g", number (g != ses.glides.end() ? g->second.mods() : 0));
            set (o, "p", text (g != ses.glides.end() ? g->second.path() : std::string()));
            au.members.emplace_back (std::to_string (id), std::move (o));
        }
        for (const auto& [id, t] : ses.autoMsg) if (ses.model.strip (id) != nullptr) am.members.emplace_back (std::to_string (id), str (t));
        set (esc, "auto", std::move (au));
        set (esc, "msg", std::move (am));
        set (esc, "need", number (Session::kAutoSecs));
        set (t, "escolta", std::move (esc));
        // la mescla automàtica: engegada, la velocitat (segons per dB), el pas (s), el marge (dB) i, per canal, l'estat (0 no
        // sona prou, 1 es mescla, 2 en mute o tancat, 3 no arriba al main), on hauria d'anar el fader, el retoc a mà,
        // l'instrument, el volum i el camí fins al main (si se sap)
        JValue amx = object();
        set (amx, "on", boolean (ses.autoMixOn));
        set (amx, "spd", number (ses.autoSecsPerDb));
        set (amx, "step", number (ses.autoStepSecs));
        set (amx, "range", number (ses.autoRange));
        // la veu dins la banda: el marge que es vol (si es mira), l'última mesura (si n'hi ha) i quant s'ha baixat la banda
        if (! std::isnan (ses.autoVoiceMargin)) set (amx, "vm", number (ses.autoVoiceMargin));
        if (! std::isnan (ses.autoVoiceDb)) set (amx, "vb", number (std::round (ses.autoVoiceDb * 10.0) / 10.0));
        set (amx, "duck", number (std::round (ses.autoDuck * 10.0) / 10.0));
        JValue amc = object();
        for (const auto& [id, c] : ses.autoCh)
        {
            JValue o = object();
            set (o, "s", number (c.state));
            if (! std::isnan (c.want)) set (o, "w", number (std::round (c.want * 10.0) / 10.0));
            set (o, "o", number (std::round (c.offset * 10.0) / 10.0));
            set (o, "k", text (c.key));
            set (o, "l", number (std::round (c.lufs * 10.0f) / 10.0));
            if (! std::isnan (c.path)) set (o, "p", number (std::round (std::max (c.path, -99.0) * 10.0) / 10.0));
            amc.members.emplace_back (std::to_string (id), std::move (o));
        }
        set (amx, "ch", std::move (amc));
        set (t, "automix", std::move (amx));
        // desfer, els fils i la càrrega
        JValue undo = array();
        undo.items.push_back (boolean (ses.canUndo())); undo.items.push_back (boolean (ses.canRedo()));
        set (t, "undo", std::move (undo));
        JValue thr = object();
        set (thr, "set", number (ses.threadSetting()));
        set (thr, "max", number (ses.maxThreads()));
        set (thr, "active", number (ses.activeThreads()));
        set (t, "thr", std::move (thr));
        JValue load = object();
        set (load, "on", boolean (ses.load.on));
        set (load, "done", number (ses.load.done));
        set (load, "total", number (ses.load.total));
        set (load, "what", str (ses.load.what));
        set (t, "load", std::move (load));
        // la latència de cada tira (mostres) i els plugins (l'error i l'avís de cada un)
        JValue lat = object(), plug = object();
        for (int id : ses.model.stripIds())
        {
            if (const int l = ses.engine.stripLatency (id); l > 0) lat.members.emplace_back (std::to_string (id), number (l));
            for (const std::string& path : ses.model.pluginPaths (id))
            {
                const std::string uid = ses.model.getText (id, path + "/uid");
                const juce::String err = ses.rack->error (uid), note = ses.rack->note (uid);
                const auto* pl = ses.rack->find (uid);
                if (uid.empty() || (err.isEmpty() && note.isEmpty() && pl == nullptr)) continue;
                JValue o = object();
                if (err.isNotEmpty()) o.members.emplace_back ("err", str (err));
                if (note.isNotEmpty()) o.members.emplace_back ("note", str (note));
                if (pl != nullptr && pl->rate > 0) o.members.emplace_back ("lat", number (std::round (1.0e5 * pl->latency() / pl->rate) / 100.0));
                plug.members.emplace_back (uid, std::move (o));
            }
        }
        set (t, "lat", std::move (lat));
        set (t, "plug", std::move (plug));
        set (t, "plugList", number (ses.rack->known.getNumTypes() * 7919 + ses.rack->listVersion));
        set (t, "controls", number ((double) controls().size()));
        // els monitors que surten per sortides del motor (de qui són: perquè dos controls no triïn les mateixes)
        JValue mouts = mixer::sync::array();
        for (const auto& p : peers)
            if (p->hello && ! p->gone && p->monPhys >= 0)
            {
                JValue o = object();
                o.members.emplace_back ("key", number (p->monKey));
                o.members.emplace_back ("name", str (p->name));
                o.members.emplace_back ("phys", number (p->monPhys));
                mouts.items.push_back (std::move (o));
            }
        set (t, "mouts", std::move (mouts));
        set (t, "name", str (motorName));
        set (t, "pid", number (natiu::processId()));                // (el control d'aquest Mac: per posar-lo al davant)
    }

    // ---- Els mesuradors i l'RTA (30 per segon) ---------------------------------------------------------------------
    void timerCallback() override
    {
        ++tick;
        adopt();
        updateViews();
        flush (false, tick % 5 == 0);
        bool any = false;
        for (auto& p : peers) any |= p->hello;
        if (! any) return;
        clink::MeterWriter w;
        for (int id : ses.model.stripIds())
            if (auto m = ses.engine.meters (id))
            {
                const float v[6] = { takePeak (m->inL), takePeak (m->inR), takePeak (m->postL), takePeak (m->postR),
                                     m->gateGr.load (std::memory_order_relaxed), takePeak (m->dynGr) };
                float eq[mixer::pq::kMaxBands];
                int bands = 0;
                for (int b = 0; b < (int) m->eqDyn.size(); ++b)
                    if ((eq[b] = m->eqDyn[(size_t) b].load (std::memory_order_relaxed)) != 0.0f) bands = b + 1;
                w.strip (id, v, eq, bands);
            }
        for (auto& p : peers)
            if (p->hello)
            {
                float l = 0.0f, r = 0.0f;
                if (auto mm = ses.engine.monitorMeters (p->monKey)) { l = takePeak (mm->postL); r = takePeak (mm->postR); }
                p->pipe->post (w.finish (l, r), clink::MetersMsg);                 // (cada control, el seu monitor)
            }
        if (rtaPeer != nullptr && rtaPeer->hello && ses.engine.rtaSpectrum (rtaNow, rtaPeer->rtaBands))
        {
            juce::MemoryOutputStream s;
            s.writeByte (clink::RtaMsg);
            for (float x : rtaNow) s.writeFloat (x);
            rtaPeer->pipe->post (s.getMemoryBlock(), clink::RtaMsg);
        }
    }
    static float takePeak (std::atomic<float>& a) { return a.exchange (0.0f, std::memory_order_relaxed); }
};

} // namespace motor
