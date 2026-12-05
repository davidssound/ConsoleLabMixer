// ControlSession.h - La sessió d'un control (l'app Console Lab Mixer): una còpia del xou que la interfície llegeix i
// canvia com sempre (Sync.h), i el motor (l'app Console Lab Mixer Motor) a l'altra banda de la xarxa (Link.h,
// MotorServer.h).
//
//  - El model és una còpia: les pàgines el llegeixen i l'escriuen directament. Els canvis surten sols (changed(), i el
//    temporitzador 60 vegades per segon si la versió ha canviat) i el que arriba del motor (d'un altre control, d'una
//    escena, del desfer...) s'hi aplica.
//  - Els mesuradors, la latència, l'RTA, l'escena d'ara, el timecode, el MIDI, la gravació, la CPU i la llista de
//    plugins arriben del motor (l'estat "t" i els blocs binaris). engine i rack fan la mateixa cara que el Motor i el
//    PluginRack d'abans.
//  - Les ordres (cridar una escena, gravar, desfer, obrir un xou...) van al motor i s'espera la resposta (call): quan
//    torna, els canvis que ha fet ja hi són.
//  - Els fitxers (obrir, desar, plantilles, recents) són d'aquest ordinador: el xou va en text al motor, i el motor diu
//    on es va desar per últim cop (si el fitxer és aquí, Desa hi escriu).
//  - La connexió: al motor que es va fer servir l'última vegada (per defecte, aquest Mac). Si es talla, s'hi torna a
//    connectar sol. Si és aquest Mac i no hi ha cap motor, l'engega (Console Lab Mixer Motor.app, sense passar al davant).
//  - Les finestres dels plugins: si el motor és aquest Mac, les obre el motor i es posen al davant (Natiu.h); si és un
//    altre ordinador, es veuen aquí, compartides per la xarxa (PluginMirror.h).
//  - El monitor és d'aquest control: els seus solos i els seus valors (el model els guarda a part del xou; els valors,
//    també a la configuració d'aquest ordinador) van al motor ("mon"), que en fa un monitor només per a ell, i el so
//    arriba per la xarxa i surt per la targeta que es tria aquí (MonitorOut.h). Els altres controls no en saben res.
//    El so ve per UDP; si en udpTimeoutMs no n'arriba res (ni els 'P' del motor: un tallafocs, el permís de xarxa local),
//    es demana per la connexió TCP fins que es torni a connectar.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "Link.h"
#include "MonitorOut.h"
#include "Natiu.h"
#include "PluginMirror.h"
#include "PluginRack.h"                                 // PluginCatalog, fieldsFor
#include "mixer/MixerEngine.h"                          // Engine::Meters
#include "mixer/Scenes.h"
#include "mixer/Timecode.h"
#include "mixer/Recon.h"                                // el que sent cada canal (Canal → Reconeix les entrades...)

namespace control
{
inline juce::String U (const char* s) { return juce::String::fromUTF8 (s); }
inline juce::String S (const std::string& s) { return juce::String::fromUTF8 (s.c_str()); }
using wing::JValue;

class Session;

// ---- El motor, vist des del control: mesuradors, latència, RTA ------------------------------------------------------
class EngineView
{
public:
    explicit EngineView (Session& s) : ses (s) {}
    using Meters = mixer::Engine::Meters;
    std::shared_ptr<Meters> meters (int id) const { auto it = strips.find (id); return it != strips.end() ? it->second : nullptr; }
    Meters& monitorMeters() { return mon; }
    int latency() const { return lat; }
    int stripLatency (int id) const { auto it = stripLat.find (id); return it != stripLat.end() ? it->second : 0; }
    double sampleRate() const { return fs; }
    void setRta (int id, bool postEq);
    bool rtaSpectrum (std::vector<float>& db, int bands)
    {
        wantBands = bands;
        if (! rtaFresh) return false;
        rtaFresh = false;
        db = rtaLast;
        db.resize ((size_t) bands, -120.0f);
        return true;
    }

    // (la sessió) un bloc de mesuradors
    void readMeters (const juce::MemoryBlock& b)
    {
        juce::MemoryInputStream s (b, false);
        s.readByte();
        const int n = s.readInt();
        auto peak = [] (std::atomic<float>& a, float v) { if (v > a.load (std::memory_order_relaxed)) a.store (v, std::memory_order_relaxed); };
        for (int k = 0; k < n && ! s.isExhausted(); ++k)
        {
            const int id = s.readInt();
            auto& m = strips[id];
            if (m == nullptr) m = std::make_shared<Meters>();
            float v[6];
            for (auto& x : v) x = s.readFloat();
            peak (m->inL, v[0]); peak (m->inR, v[1]); peak (m->postL, v[2]); peak (m->postR, v[3]);
            m->gateGr.store (v[4], std::memory_order_relaxed);
            peak (m->dynGr, v[5]);
            const int bands = (int) (juce::uint8) s.readByte();
            for (int i = 0; i < (int) m->eqDyn.size(); ++i) m->eqDyn[(size_t) i].store (i < bands ? s.readFloat() : 0.0f, std::memory_order_relaxed);
            for (int i = (int) m->eqDyn.size(); i < bands; ++i) s.readFloat();
        }
        peak (mon.postL, s.readFloat());
        peak (mon.postR, s.readFloat());
    }
    void readRta (const juce::MemoryBlock& b)
    {
        juce::MemoryInputStream s (b, false);
        s.readByte();
        rtaLast.clear();
        while (! s.isExhausted()) rtaLast.push_back (s.readFloat());
        rtaFresh = true;
    }
    void forgetStrips (const std::vector<int>& alive)
    {
        for (auto it = strips.begin(); it != strips.end();)
            it = std::find (alive.begin(), alive.end(), it->first) == alive.end() ? strips.erase (it) : std::next (it);
    }

    int lat = 0;
    double fs = 48000.0;
    std::map<int, int> stripLat;

private:
    Session& ses;
    std::map<int, std::shared_ptr<Meters>> strips;
    Meters mon;
    std::vector<float> rtaLast;
    bool rtaFresh = false;
    int wantBands = 100, rtaId = -2;
    bool rtaPost = true;
};

// ---- Els plugins, vistos des del control: la llista del motor, i on són ---------------------------------------------
class RackView : public PluginCatalog
{
public:
    explicit RackView (Session& s) : ses (s) {}
    double sampleRate() const override;
    double latencyMs (const juce::PluginDescription& d) const override
    {
        auto it = lats.find (d.createIdentifierString());
        return it != lats.end() ? it->second : -1.0;
    }
    int measureLatency (const juce::PluginDescription& d) override;
    juce::String error (const std::string& uid) const { return field (uid, "err"); }
    juce::String note (const std::string& uid) const { return field (uid, "note"); }
    // La latència d'un plugin obert (ms; -1: no se sap)
    double latencyOf (const std::string& uid) const { const JValue* p = plug (uid); const JValue* l = p != nullptr ? p->child ("lat") : nullptr; return l != nullptr ? l->number() : -1.0; }
    void openEditor (const std::string& uid);
    // L'estat dels plugins (de tot el xou, o d'una tira) al model: el motor l'hi posa i els canvis arriben abans de tornar
    void captureStates (mixer::Model&, int only = -1);
    static std::vector<std::pair<std::string, std::string>> fieldsFor (const juce::PluginDescription& d) { return PluginRack::fieldsFor (d); }

    // (la sessió) la llista del motor
    void setList (const JValue& v)
    {
        known.clear();
        if (const JValue* x = v.child ("xml"))
            if (auto xml = juce::parseXML (S (x->str()))) known.recreateFromXml (*xml);
        lats.clear();
        if (const JValue* l = v.child ("lat")) for (const auto& [k, ms] : l->members) lats[S (k)] = ms.number();
    }
    const JValue* status = nullptr;                  // (la sessió) l'estat del motor: "plug"

private:
    Session& ses;
    std::map<juce::String, double> lats;
    const JValue* plug (const std::string& uid) const
    {
        const JValue* p = status != nullptr ? status->child ("plug") : nullptr;
        return p != nullptr ? p->child (uid) : nullptr;
    }
    juce::String field (const std::string& uid, const char* k) const { const JValue* p = plug (uid); const JValue* v = p != nullptr ? p->child (k) : nullptr; return v != nullptr ? S (v->str()) : juce::String(); }
};

// ---- La sessió ------------------------------------------------------------------------------------------------------
class Session : private juce::Timer
{
public:
    // shot: les captures i les proves (sense desar res de l'app). own: una configuració a part
    explicit Session (bool shotMode = false, const juce::File& own = {}) : engine (*this), shot (shotMode)
    {
        juce::PropertiesFile::Options opt;
        opt.applicationName = "Console Lab Mixer Control"; opt.filenameSuffix = ".settings"; opt.folderName = "Console Lab Mixer";
        opt.osxLibrarySubFolder = "Application Support";
        settings = own != juce::File() ? std::make_unique<juce::PropertiesFile> (own, opt) : std::make_unique<juce::PropertiesFile> (opt);
        // (la primera vegada: el que la interfície tenia a la configuració d'abans, la de l'app sencera)
        if (own == juce::File() && ! settings->getFile().existsAsFile())
        {
            juce::PropertiesFile::Options old = opt;
            old.applicationName = "Console Lab Mixer";
            juce::PropertiesFile prev (old);
            for (const auto& k : prev.getAllProperties().getAllKeys()) settings->setValue (k, prev.getValue (k));
        }
        rack = std::make_unique<RackView> (*this);
        rack->status = &status.now;
        mirrors = std::make_unique<pview::Mirrors>();
        mirrors->call = [this] (const char* fn, JValue a) { return call (fn, std::move (a)); };
        mirrors->cast = [this] (const char* fn, JValue a) { cast (fn, std::move (a)); };
        mirrors->send = [this] (const JValue& m) { if (pipe != nullptr && ready) pipe->post (m); };
        model.newScene (0);
        // el monitor d'aquest control: els valors de l'última vegada, i la targeta on surt
        if (! shot)
            if (const auto txt = settings->getValue ("monitor"); txt.isNotEmpty())
                if (JValue v; mixer::sync::read (txt.toStdString(), v)) model.setMonitor (v);
        savedMon = model.monitorVersion();
        monOut = std::make_unique<MonitorOut> (*settings, shot);
        if (! shot) monMotor = settings->getValue ("monitorMotor");
        monOut->onChange = [this] { if (onChanged) onChanged(); };
        sync = std::make_unique<mixer::sync::Control> (model);
        startTimerHz (60);
    }
    ~Session() override
    {
        stopTimer();
        closing = true;
        *alive = false;
        if (pipe != nullptr) flushOps();
        mirrors->closeAll();
        pipe = nullptr;
        monOut = nullptr;
    }

    // ---- La connexió ------------------------------------------------------------------------------------------
    // Al motor d'aquesta adreça ("" o "127.0.0.1": aquest Mac). Torna de seguida; onConnection avisa
    void connectTo (const juce::String& host, int port = clink::kPort)
    {
        motorHost = host.isEmpty() ? juce::String ("127.0.0.1") : host;
        motorPort = port;
        if (! shot) { settings->setValue ("motorHost", motorHost); settings->setValue ("motorPort", motorPort); }
        dropPipe();
        launchTries = 0;                                                  // (aquest Mac: si no hi és, es torna a engegar)
        tryingSince = juce::Time::getMillisecondCounterHiRes();
        tryConnect();
    }
    // Quanta estona fa que s'intenta connectar amb el motor d'ara, sense èxit (des de connectTo o des que s'ha tallat)
    double tryingMs() const { return ready ? 0.0 : juce::Time::getMillisecondCounterHiRes() - tryingSince; }
    // (les captures i les proves: un motor dins de la mateixa app) Es connecta ara mateix i espera el xou; pump fa
    // córrer el motor mentre s'espera (són al mateix fil)
    std::function<void()> pumpLocal;
    bool connectNow (const juce::String& host, int port, std::function<void()> pump, int timeoutMs = 5000)
    {
        autoLaunch = false;
        motorHost = host; motorPort = port; pumpLocal = std::move (pump);
        dropPipe();
        auto p = std::make_unique<clink::Pipe>();
        p->onReceive = [this] { drain(); };
        p->onRaw = rawHandler();
        if (! p->connectToSocket (host, port, 1500)) return false;
        pipe = std::move (p);
        auto m = clink::msg ("hello");
        clink::put (m, "name", mixer::sync::text ("prova"));
        clink::put (m, "proto", mixer::sync::number (clink::kProto));
        pipe->post (m);
        const double until = juce::Time::getMillisecondCounterHiRes() + timeoutMs;
        while (! ready && juce::Time::getMillisecondCounterHiRes() < until) pumpOnce (20);
        return ready;
    }
    // (les proves) el que hagi arribat, ara (amb el motor de dins, també el fa córrer)
    void pumpOnce (int waitMs = 0)
    {
        if (pumpLocal) pumpLocal();
        juce::MemoryBlock b;
        if (pipe != nullptr && pipe->waitNext (b, waitMs)) handle (b, nullptr, -1);
        while (pipe != nullptr && pipe->next (b)) handle (b, nullptr, -1);
    }
    // La llista de plugins del motor, ara
    void fetchPlugins() { wantList = false; rack->setList (call ("plugins", {}, 20000)); }
    void connectToLast() { connectTo (settings->getValue ("motorHost", "127.0.0.1"), settings->getIntValue ("motorPort", clink::kPort)); }
    bool isLocalMotor() const { return clink::isOwnAddress (motorHost); }
    // Les finestres dels plugins: aquí, compartides per la xarxa (el motor és en un altre ordinador)
    bool mirrorPlugins() const { return forceMirror || ! isLocalMotor(); }
    bool forceMirror = false;                        // (les proves: també amb el motor d'aquí)
    std::unique_ptr<pview::Mirrors> mirrors;
    // Una ordre que obre una finestra del motor: si el motor és aquest Mac, la finestra es posa al davant (Natiu.h)
    void bringMotorForward (const std::function<void()>& f)
    {
        const int pid = (int) mixer::Model::num (&status.now, "pid", 0);
        const bool other = isLocalMotor() && pid > 0 && pid != natiu::processId();
        if (other) natiu::yieldTo (pid);
        f();
        if (other) natiu::activateApp (pid);
    }
    bool connected() const { return ready; }
    juce::String motorName() const { return motorTitle.isNotEmpty() ? motorTitle : motorHost; }
    juce::String host() const { return motorHost; }
    int port() const { return motorPort; }
    juce::String lastError;                          // per què no s'ha pogut connectar (o el motor no ens vol)
    std::function<void()> onConnection;              // s'ha connectat (connected()) o s'ha tallat
    bool autoLaunch = true;                          // si és aquest Mac i no hi ha motor, engegar-lo
    // Els motors que s'anuncien a la xarxa (nom, adreça, port)
    struct Found { juce::String name, host; int port; };
    std::vector<Found> found() const
    {
        std::vector<Found> v;
        if (discovery != nullptr)
            for (const auto& s : discovery->getServices()) v.push_back ({ s.description, s.address.toString(), s.port });
        return v;
    }
    void discover (bool on)
    {
        if (on && discovery == nullptr) discovery = std::make_unique<juce::NetworkServiceDiscovery::AvailableServiceList> (clink::kService, clink::kDiscoveryPort);
        if (! on) discovery = nullptr;
    }

    // ---- El que la interfície fa servir (com abans) -------------------------------------------------------------
    mixer::Model model;
    EngineView engine;
    std::unique_ptr<RackView> rack;
    std::unique_ptr<juce::PropertiesFile> settings;
    std::function<void (int, const std::string&)> openFx;   // la finestra d'un efecte (tira, uid): la posa la vista
    std::function<void()> openScenes;                // la finestra de les escenes: la posa l'app
    std::function<void()> onChanged;                 // la interfície es refà (estructura o valors)
    std::function<void()> onLoad;                    // la pantalla de càrrega (load)
    int selected = -1;                               // tira oberta a la pàgina TIRA
    std::string copyToken;                           // l'última tira copiada en aquest xou (copyStripToClipboard)

    void changed() { flushOps(); flushMonitor(); if (onChanged) onChanged(); }
    void select (int id) { selected = id; changed(); }
    bool isShot() const { return shot; }

    // Visualització -> Sense gràfics (de l'app, no del xou)
    bool noGraphs() const { return shot ? shotNoGraphs : settings->getBoolValue ("noGraphs", false); }
    void setNoGraphs (bool v)
    {
        if (shot) shotNoGraphs = v;
        else { settings->setValue ("noGraphs", v); settings->saveIfNeeded(); }
        changed();
    }
    bool shotNoGraphs = false;

    int numIns() const { return physIns; }
    int numOuts() const { return physOuts; }
    int inChoices() const
    {
        int n = std::max (2, numIns());
        for (int id : model.stripIds()) n = std::max (n, 1 + (int) std::max (model.getNum (id, "in/l", -1), model.getNum (id, "in/r", -1)));
        return n;
    }
    int outChoices() const
    {
        int n = std::max (2, numOuts());
        for (const auto& o : model.outs()) n = std::max (n, o.phys + 1);
        return n;
    }
    double sampleRate() const { return rate; }

    // ---- L'estat del motor (es posa al dia sol) ---------------------------------------------------------------------
    int cueSong = -1, cueSub = -1, stepSeq = 0;
    mixer::tc::Time tcNow;
    int tcSource = 0;
    juce::String lastMidi;
    double lastMidiMs = 0.0;
    bool recording = false;
    juce::File recTake;
    juce::Time recStarted;
    struct { std::atomic<int> drops { 0 }; } recorder;
    bool unsaved = false;
    struct Load { bool on = false; int done = 0, total = 0; juce::String what; };
    Load load;
    // la CPU i els talls del motor (CpuMeter)
    struct Cpu { float audio = 0, buffer = 0; int talls = 0, lastLost = 0, maxLost = 0, small = 0, xruns = -1; bool combined = false, timed = true, driver = false; };
    Cpu cpu;
    // la targeta (LatencyBar): -1 sense targeta
    double cardInMs = -1.0, cardOutMs = -1.0, cardBufMs = 0.0;
    juce::String cardName;
    int controlsConnected = 0;
    const JValue& motorStatus() const { return status.now; }

    // ---- Les ordres al motor ------------------------------------------------------------------------------------
    // Escenes
    void recallCue (int k, int j, bool = true) { call ("recall", pair (k, j)); }
    void storeCue (int k, int j) { call ("store", pair (k, j)); }
    int addSong() { return (int) call ("addSong").number (-1); }
    int addPart (int k, int after) { return (int) call ("addPart", pair (k, after)).number (-1); }
    bool sortCues (std::pair<int, int>* also = nullptr)
    {
        const JValue r = call ("sortCues", also != nullptr ? pair (also->first, also->second) : pair (-1, -1));
        if (r.items.size() < 3) return false;
        if (also != nullptr) *also = { (int) r.items[0].number(), (int) r.items[1].number() };
        return r.items[2].boolean();
    }
    void go() { call ("go"); }
    void back() { call ("back"); }
    // (la finestra d'escenes, en moure o esborrar-ne) quina és l'actual
    void setCue (int k, int j) { cueSong = k; cueSub = j; call ("cue", pair (k, j)); }
    // Gravar
    juce::String startRecording() { return S (call ("rec", boolean (true)).str()); }
    void stopRecording() { call ("rec", boolean (false)); }
    juce::File recFolder() const { return juce::File (statusText ("rec", "folder")); }
    static juce::String tapLabel (int tap) { return tap == mixer::TapInput ? U ("entrada") : tap == mixer::TapPre ? U ("pre") : U ("post"); }
    int recBits() const { return (int) statusNum ("rec", "bits", 24); }
    void setRecFolder (const juce::File& f) { call ("recFolder", mixer::sync::text (f.getFullPathName().toStdString())); }
    void setRecBits (int b) { call ("recBits", mixer::sync::number (b)); }
    // Reconèixer què entra (Canal → Reconeix les entrades... i Processa els canals...): el motor escolta tots els canals (MotorSession.h)
    void setListening (bool on) { call ("listen", boolean (on)); }
    bool listening() const { return statusFlag ("escolta", "on"); }
    bool canListen() const { return statusFlag ("escolta", "ok"); }
    int listenSecs() const { return (int) statusNum ("escolta", "secs", 0); }
    // L'instrument d'un canal, triat a mà (el desplegable de Reconeix les entrades; "": el que se sent): el motor el dona
    // per bo a tot arreu (les dues finestres i els AUTO) fins que es canvia o s'obre un altre xou
    void setInstrument (int id, const std::string& key)
    {
        JValue a = mixer::sync::array();
        a.items.push_back (mixer::sync::number (id));
        a.items.push_back (mixer::sync::text (key));
        call ("instrument", std::move (a));
    }
    // El que ha sentit a un canal (key buida: res encara; fixed: l'instrument s'ha triat a mà)
    // key: l'instrument (el triat, el que diu el nom del canal o el que se sent: why "triat", "nom" o el del
    // classificador), amb el qual es fan les propostes; heardKey: el que se sent (amb els triats, sense el nom)
    struct Heard
    {
        std::string key, why, top, heardKey, heardWhy; int conf = 0, heardConf = 0, secs = 0, db = -120, lc = 0;
        std::vector<mixer::pq::Band> eq; mixer::recon::CompPlan comp; mixer::recon::GatePlan gate; float kw = 0.0f;
        bool fixed() const { return why == "triat"; }
        bool byName() const { return why == "nom"; }
    };
    Heard heard (int id) const
    {
        Heard h;
        const JValue* ch = statusNode ("escolta", "ch");
        const JValue* o = ch != nullptr ? ch->child (std::to_string (id)) : nullptr;
        if (o == nullptr) return h;
        h.key = Model::text (o, "k"); h.why = Model::text (o, "why"); h.top = Model::text (o, "top");
        h.conf = (int) Model::num (o, "c", 0); h.secs = (int) Model::num (o, "s", 0); h.db = (int) Model::num (o, "db", -120);
        if (o->child ("hk") != nullptr) { h.heardKey = Model::text (o, "hk"); h.heardWhy = Model::text (o, "hw"); h.heardConf = (int) Model::num (o, "hc", 0); }
        else { h.heardKey = h.key; h.heardWhy = h.why; h.heardConf = h.conf; }                 // (un motor d'abans)
        h.lc = (int) Model::num (o, "lc", 0);
        if (const JValue* eq = o->child ("eq"))
            for (const auto& x : eq->items)
                if (x.items.size() == 5)
                {
                    mixer::pq::Band b;
                    b.shape = (int) x.items[0].number(); b.f = x.items[1].number(); b.g = x.items[2].number();
                    b.q = x.items[3].number(); b.slope = (int) x.items[4].number();
                    h.eq.push_back (b);
                }
        if (const JValue* c = o->child ("comp"); c != nullptr && c->items.size() >= 8)
        {
            auto& p = h.comp;
            float* v[13] = { &p.thr, &p.ratio, &p.att, &p.rel, &p.knee, &p.gr, &p.peak, &p.gain, &p.in, &p.out, &p.shift, &p.inAll, &p.outAll };
            for (size_t k = 0; k < std::min ((size_t) 13, c->items.size()); ++k) *v[k] = (float) c->items[k].number();
            if (c->items.size() < 13) { p.inAll = p.in; p.outAll = p.out; }      // (un motor d'abans: només els últims 60 s)
            p.ok = true;
        }
        if (const JValue* g = o->child ("gate"); g != nullptr && g->items.size() == 8)
        {
            auto& p = h.gate;
            float* v[7] = { &p.thr, &p.range, &p.att, &p.hold, &p.rel, &p.hits, &p.bleed };
            for (size_t k = 0; k < 7; ++k) *v[k] = (float) g->items[k].number();
            p.tight = g->items[7].number() > 0.5;
            p.ratio = Model::text (o, "gr");
            p.ok = true;
        }
        h.kw = (float) Model::num (o, "kw", 0);
        return h;
    }
    // Els botons AUTO de la pàgina CANAL: el motor escolta el canal i ajusta el mòdul (1 TRIM, 2 GATE, 4 EQ, 8 COMP) quan
    // n'ha sentit prou; tornar-lo a prémer el cancel·la. El NIVELL (pics, per al TRIM) és el de Processa els canals.
    enum AutoMod { AutoTrim = 1, AutoGate = 2, AutoEq = 4, AutoComp = 8, AutoLc = 16, AutoAll = 31 };   // (AutoAll: el canal sencer)
    int autoPeak() const { return juce::jlimit (-24, -6, settings->getIntValue ("reconPeak", -12)); }
    // Les prioritats de la mescla (Canal → Prioritats de la mescla...): on va cada instrument respecte de la veu, amb els
    // canvis d'aquest control (la resta, els de Recon.h, mixTarget). Valen per a tots els xous.
    mixer::recon::MixTargets mixTargets() const { return mixer::recon::parseMixTargets (settings->getValue ("mixTargets").toStdString()); }
    void setMixTargets (const mixer::recon::MixTargets& m) { settings->setValue ("mixTargets", juce::String (mixer::recon::mixTargetsText (mixer::recon::withoutDefaults (m)))); }
    // Els perfils: els de fàbrica (Rock, Jazz, Xerrada...: Recon.h, mixProfiles) i els desats en aquest control. La taula
    // d'ara surt del perfil triat (useMixProfile) i s'hi pot tocar (mixProfileTouched: ja no és la del perfil).
    mixer::recon::UserProfiles userProfiles() const { return mixer::recon::parseUserProfiles (settings->getValue ("mixProfiles").toStdString()); }
    void setUserProfiles (const mixer::recon::UserProfiles& v) { settings->setValue ("mixProfiles", S (mixer::recon::userProfilesText (v))); }
    bool isUserProfile (const std::string& name) const
    {
        for (const auto& [n, m] : userProfiles()) if (n == name) return true;
        return false;
    }
    std::string mixProfileName() const
    {
        const std::string n = settings->getValue ("mixProfile").toStdString();
        return mixer::recon::mixProfile (n) != nullptr || isUserProfile (n) ? n : std::string (mixer::recon::mixProfiles().front().name);
    }
    mixer::recon::MixTargets profileTargets (const std::string& name) const
    {
        if (const auto* p = mixer::recon::mixProfile (name)) return mixer::recon::parseMixTargets (p->targets);
        for (const auto& [n, m] : userProfiles()) if (n == name) return m;
        return {};
    }
    void useMixProfile (const std::string& name) { settings->setValue ("mixProfile", S (name)); setMixTargets (profileTargets (name)); syncEqStyle(); }
    // L'estil de l'EQ de partida i del LO CUT: el del perfil de la mescla (un de fàbrica, el seu; un de teu, el del perfil
    // de què parteix: profileBase). El motor el fa servir a les dues finestres i als AUTO (Recon.h, eqStyles)
    std::string profileBase (const std::string& name) const
    {
        if (mixer::recon::mixProfile (name) != nullptr) return name;
        for (const auto& l : juce::StringArray::fromLines (settings->getValue ("mixProfileBases")))
            if (l.upToFirstOccurrenceOf ("\t", false, false).toStdString() == name)
                if (const auto b = l.fromFirstOccurrenceOf ("\t", false, false).toStdString(); mixer::recon::mixProfile (b) != nullptr) return b;
        return mixer::recon::mixProfiles().front().name;
    }
    void setProfileBase (const std::string& name, const std::string& base)          // (base "": se n'oblida)
    {
        juce::StringArray v;
        for (const auto& l : juce::StringArray::fromLines (settings->getValue ("mixProfileBases")))
            if (l.isNotEmpty() && l.upToFirstOccurrenceOf ("\t", false, false).toStdString() != name) v.add (l);
        if (! base.empty()) v.add (S (name) + "\t" + S (base));
        settings->setValue ("mixProfileBases", v.joinIntoString ("\n"));
    }
    std::string eqStyle() const { return profileBase (mixProfileName()); }
    // (en connectar, en canviar de perfil, a les finestres i abans d'un AUTO) Si el motor no té el nostre estil, l'hi diu
    void syncEqStyle()
    {
        if (pipe == nullptr || ! ready) return;
        const auto st = eqStyle();
        if (st == sentEqStyle) return;
        sentEqStyle = st;
        call ("eqStyle", mixer::sync::text (st));
    }
    bool mixProfileTouched() const { return mixer::recon::withoutDefaults (mixTargets()) != mixer::recon::withoutDefaults (profileTargets (mixProfileName())); }
    // La MESCLA AUTOMÀTICA (el botó de dalt; MotorSession.h, mixer/AutoMix.h): el motor mou els faders a poc a poc cap a
    // la taula de les prioritats d'aquest control. La velocitat (segons per dB), el pas (s) i el marge (dB) es desen aquí
    bool autoMixOn() const { return statusFlag ("automix", "on"); }
    double autoMixSpeed() const { return settings->getDoubleValue ("autoMixSecsPerDb", 20.0); }
    double autoMixStepSecs() const { return settings->getDoubleValue ("autoMixStep", 3.0); }
    double autoMixRange() const { return settings->getDoubleValue ("autoMixRange", 6.0); }
    // La veu per sobre de la banda (dB, a 1-4 kHz, mentre canta; NaN: no es mira): la del perfil (Recon.h, voiceOverBand;
    // un perfil desat, la del perfil de què parteix) o la que s'hi triï ("autoMixVoice": "" el perfil, "off" no, o un número)
    juce::String autoMixVoiceSetting() const { return settings->getValue ("autoMixVoice"); }
    double autoMixVoiceProfile() const { return mixer::recon::voiceOverBand (eqStyle()); }
    double autoMixVoice() const
    {
        const auto v = autoMixVoiceSetting();
        return v.isEmpty() ? autoMixVoiceProfile() : v == "off" ? std::nan ("") : v.getDoubleValue();
    }
    // (el motor) el marge que fa servir (NaN: no es mira), l'última mesura de la veu dins la banda (NaN: encara no) i quant
    // ha baixat la banda (dB)
    double autoMixVoiceMargin() const { return statusNode ("automix", "vm") != nullptr ? statusNum ("automix", "vm", 0) : std::nan (""); }
    double autoMixVoiceDb() const { return statusNode ("automix", "vb") != nullptr ? statusNum ("automix", "vb", 0) : std::nan (""); }
    double autoMixDuck() const { return statusNum ("automix", "duck", 0); }
    void setAutoMix (bool on)
    {
        JValue a = mixer::sync::array();
        for (double v : { on ? 1.0 : 0.0, autoMixSpeed(), autoMixStepSecs(), autoMixRange() }) a.items.push_back (mixer::sync::number (v));
        a.items.push_back (mixer::sync::text (mixer::recon::mixTargetsText (mixTargets())));
        const double vm = autoMixVoice();
        a.items.push_back (mixer::sync::number (std::isnan (vm) ? -999.0 : vm));
        call ("automix", std::move (a));
        sentAutoMix = on ? autoMixSig() : std::string();
        sentAutoMixMs = juce::Time::getMillisecondCounterHiRes();
    }
    // (el botó, de tant en tant) Si l'ha engegada aquest control i n'ha canviat res (les prioritats, la velocitat...), el
    // motor ho sap; si algú l'ha apagada (o s'ha obert un altre xou), ja no
    void syncAutoMix()
    {
        if (sentAutoMix.empty() || ! ready || juce::Time::getMillisecondCounterHiRes() - sentAutoMixMs < 2000.0) return;
        if (! autoMixOn()) { sentAutoMix.clear(); return; }
        if (autoMixSig() != sentAutoMix) setAutoMix (true);
    }
    void autoMixForget() { call ("automixForget"); }
    bool autoMixMine() const { return ! sentAutoMix.empty(); }      // (l'ha engegada aquest control)
    // Com va cada canal: l'estat (-1 no se'n sap res; 0 no sona prou, 1 es mescla, 2 en mute o tancat, 3 no arriba al
    // main), on hauria d'anar el fader (NaN: no se sap), el retoc a mà, l'instrument ("": el genèric), el volum (LUFS,
    // abans del fader) i el camí fins al main (dB, sense el fader: el pan, l'envio, els busos; NaN: encara no se sap)
    struct AutoMixCh { int state = -1; double want = std::nan (""), offset = 0.0, lufs = -120.0, path = std::nan (""); std::string key; };
    AutoMixCh autoMixCh (int id) const
    {
        AutoMixCh c;
        const JValue* ch = statusNode ("automix", "ch");
        const JValue* o = ch != nullptr ? ch->child (std::to_string (id)) : nullptr;
        if (o == nullptr) return c;
        c.state = (int) Model::num (o, "s", 0);
        if (o->child ("w") != nullptr) c.want = Model::num (o, "w", 0);
        c.offset = Model::num (o, "o", 0); c.lufs = Model::num (o, "l", -120); c.key = Model::text (o, "k");
        if (o->child ("p") != nullptr) c.path = Model::num (o, "p", 0);
        return c;
    }
    void autoAdjust (int id, int mod)
    {
        syncEqStyle();
        JValue a = mixer::sync::array();
        for (double v : { (double) id, (double) mod, (double) autoPeak() }) a.items.push_back (mixer::sync::number (v));
        call ("auto", std::move (a));
    }
    int autoMods (int id) const { const JValue* o = autoNode ("auto", id); return o != nullptr ? (int) Model::num (o, "m", 0) : 0; }
    int autoSecs (int id) const { const JValue* o = autoNode ("auto", id); return o != nullptr ? (int) Model::num (o, "s", 0) : 0; }
    // El que s'hi està posant (els paràmetres es mouen d'un en un): els mòduls, i el camí del que es mou ara ("": cap)
    int autoGlide (int id) const { const JValue* o = autoNode ("auto", id); return o != nullptr ? (int) Model::num (o, "g", 0) : 0; }
    std::string autoPath (int id) const { const JValue* o = autoNode ("auto", id); return o != nullptr ? Model::text (o, "p") : std::string(); }
    int autoNeed() const { return (int) statusNum ("escolta", "need", 6); }
    juce::String autoMsg (int id) const { const JValue* o = autoNode ("msg", id); return o != nullptr ? S (o->str()) : juce::String(); }
    // Timecode i MIDI
    bool tcRunning() const { return statusFlag ("tc", "run"); }
    bool tcFollow() const { return statusFlag ("tc", "follow"); }
    void setTcFollow (bool on) { call ("tcFollow", boolean (on)); }
    int ltcInput() const { return (int) statusNum ("tc", "ltcIn", -1); }
    void setLtcInput (int k) { call ("ltcIn", mixer::sync::number (k)); }
    juce::String midiInput() const { return statusText ("midi", "in"); }
    void setMidiInput (const juce::String& id) { call ("midiIn", mixer::sync::text (id.toStdString())); }
    int midiChannel() const { return (int) statusNum ("midi", "ch", 0); }
    void setMidiChannel (int ch) { call ("midiCh", mixer::sync::number (ch)); }
    bool pcOn() const { return statusFlag ("midi", "pc"); }
    void setPcOn (bool on) { call ("pc", boolean (on)); }
    bool mscOn() const { return statusFlag ("midi", "msc"); }
    void setMscOn (bool on) { call ("msc", boolean (on)); }
    int midiOpen() const { return (int) statusNum ("midi", "open", 0); }
    // Els dispositius MIDI del motor (identificador, nom)
    std::vector<std::pair<juce::String, juce::String>> midiDevices()
    {
        std::vector<std::pair<juce::String, juce::String>> v;
        for (const auto& d : call ("midiDevices").items) v.push_back ({ S (Model::text (&d, "id")), S (Model::text (&d, "name")) });
        return v;
    }
    // Fils
    int threadSetting() const { return (int) statusNum ("thr", "set", -1); }
    void setThreadSetting (int n) { call ("threads", mixer::sync::number (n)); }
    int maxThreads() const { return (int) statusNum ("thr", "max", 0); }
    int activeThreads() const { return (int) statusNum ("thr", "active", 0); }
    // Desfer
    bool canUndo() const { const JValue* u = status.now.child ("undo"); return u != nullptr && u->items.size() == 2 && u->items[0].boolean(); }
    bool canRedo() const { const JValue* u = status.now.child ("undo"); return u != nullptr && u->items.size() == 2 && u->items[1].boolean(); }
    void undo() { call ("undo"); if (model.strip (selected) == nullptr) selected = -1; changed(); }
    void redo() { call ("redo"); if (model.strip (selected) == nullptr) selected = -1; changed(); }
    // Les finestres del motor (a la seva pantalla): "window", "audio", "plugins"
    void showMotorPanel (const juce::String& which) { bringMotorForward ([&] { call ("panel", mixer::sync::text (which.toStdString())); }); }
    void quitMotor() { call ("quit"); }
    void clearTalls() { call ("clearTalls"); }

    // ---- Arxiu (aquí: els fitxers d'aquest ordinador) ----------------------------------------------------------------
    juce::File currentFile;
    juce::String fromTemplate;
    juce::File tplDir;                               // (les proves: una carpeta de plantilles a part)
    juce::String sceneName() const
    {
        if (currentFile.existsAsFile()) return currentFile.getFileNameWithoutExtension();
        const juce::String n = statusText ("show", "name");
        return n.isNotEmpty() ? n : U ("xou sense desar");
    }
    bool hasUnsaved() const { flushOpsConst(); return unsaved; }
    void newScene() { call ("new"); selected = -1; currentFile = juce::File(); fromTemplate.clear(); copyToken.clear(); changed(); }
    bool open (const juce::File& f)
    {
        if (isTemplate (f)) return openTemplate (f);
        if (! loadFile (f, {})) return false;
        currentFile = f; fromTemplate.clear();
        addRecent (f);
        return true;
    }
    static constexpr const char* kTemplateExt = ".clmtpl";
    static bool isTemplate (const juce::File& f) { return f.hasFileExtension (kTemplateExt); }
    juce::File templatesDir() const
    {
        if (tplDir.getFullPathName().isNotEmpty()) return tplDir;
        return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Console Lab Mixer").getChildFile ("Plantilles");
    }
    juce::Array<juce::File> templates() const
    {
        auto list = templatesDir().findChildFiles (juce::File::findFiles, false, juce::String ("*") + kTemplateExt);
        std::sort (list.begin(), list.end(), [] (const juce::File& a, const juce::File& b)
                   { return a.getFileNameWithoutExtension().compareNatural (b.getFileNameWithoutExtension()) < 0; });
        return list;
    }
    juce::File templateFile (const juce::String& name) const { return templatesDir().getChildFile (juce::File::createLegalFileName (name.trim()) + kTemplateExt); }
    bool saveTemplate (const juce::String& name)
    {
        const juce::File f = templateFile (name);
        if (name.trim().isEmpty() || ! templatesDir().createDirectory()) return false;
        rack->captureStates (model);
        return f.replaceWithText (S (model.save()), false, false, "\n");
    }
    bool openTemplate (const juce::File& f)
    {
        if (! loadFile (f, f.getFileNameWithoutExtension())) return false;
        currentFile = juce::File(); fromTemplate = f.getFileNameWithoutExtension();
        return true;
    }
    juce::StringArray recentShows() const { return juce::StringArray::fromTokens (settings->getValue ("recentShows"), "\n", ""); }
    void addRecent (const juce::File& f)
    {
        if (shot) return;
        auto list = recentShows();
        list.removeString (f.getFullPathName());
        list.insert (0, f.getFullPathName());
        list.removeEmptyStrings();
        while (list.size() > kRecentMax) list.remove (kRecentMax);
        settings->setValue ("recentShows", list.joinIntoString ("\n"));
        juce::RecentlyOpenedFilesList::registerRecentFileNatively (f);
    }
    void clearRecent() { settings->removeValue ("recentShows"); juce::RecentlyOpenedFilesList::clearRecentFilesNatively(); }
    static constexpr int kRecentMax = 10;
    bool saveTo (const juce::File& f)
    {
        rack->captureStates (model);
        if (! f.replaceWithText (S (model.save()), false, false, "\n")) return false;
        currentFile = f; fromTemplate.clear();
        call ("saved", mixer::sync::text (f.getFullPathName().toStdString()));
        addRecent (f);
        changed();
        return true;
    }
    void saveState() { if (! shot) settings->saveIfNeeded(); }

    // ---- Cridar el motor ----------------------------------------------------------------------------------------
    // Una ordre i la resposta (Null si no n'hi ha, o el motor no hi és). Mentre s'espera, el que arriba s'aplica.
    JValue call (const char* fn, JValue a = {}, int timeoutMs = 8000)
    {
        if (pipe == nullptr || ! ready) return {};
        flushOps();
        auto m = clink::msg ("call");
        const int id = ++callSeq;
        clink::put (m, "id", mixer::sync::number (id));
        clink::put (m, "fn", mixer::sync::text (fn));
        if (a.type != JValue::Null) clink::put (m, "a", std::move (a));
        pipe->post (m);
        const double until = juce::Time::getMillisecondCounterHiRes() + timeoutMs;
        while (pipe != nullptr && pipe->up.load())
        {
            const double left = until - juce::Time::getMillisecondCounterHiRes();
            if (left <= 0) break;
            if (pumpLocal) pumpLocal();
            juce::MemoryBlock b;
            if (! pipe->waitNext (b, pumpLocal ? 2 : (int) std::min (left, 200.0))) continue;
            JValue r;
            if (handle (b, &r, id)) return r;
        }
        return {};
    }
    // Una ordre sense esperar: la resposta, quan arribi, a done (fil de missatges; si es talla abans, no arriba)
    void callLater (const char* fn, JValue a, std::function<void (const JValue&)> done)
    {
        if (pipe == nullptr || ! ready) return;
        flushOps();
        auto m = clink::msg ("call");
        const int id = ++callSeq;
        later[id] = std::move (done);
        clink::put (m, "id", mixer::sync::number (id));
        clink::put (m, "fn", mixer::sync::text (fn));
        if (a.type != JValue::Null) clink::put (m, "a", std::move (a));
        pipe->post (m);
    }
    // (el que no espera) una ordre sense resposta
    void cast (const char* fn, JValue a = {})
    {
        if (pipe == nullptr || ! ready) return;
        flushOps();
        auto m = clink::msg ("call");
        clink::put (m, "id", mixer::sync::number (0));
        clink::put (m, "fn", mixer::sync::text (fn));
        if (a.type != JValue::Null) clink::put (m, "a", std::move (a));
        pipe->post (m);
    }

    // ---- El monitor d'aquest control ------------------------------------------------------------------------------
    MonitorOut& monitorOut() { return *monOut; }
    // On surt el monitor: una targeta d'aquest ordinador ("": cap) o les sortides del motor (MonitorOut::kMotor; first:
    // la primera sortida). Les del motor es recorden amb el nom del motor: en un altre motor no surten enlloc fins que
    // s'hi tornin a triar (allà, aquelles sortides poden ser el PA). Torna l'error ("" si va bé)
    juce::String chooseMonitorOut (const juce::String& name, int first)
    {
        if (name == MonitorOut::kMotor)
        {
            monMotor = motorKey();
            if (! shot) settings->setValue ("monitorMotor", monMotor);
        }
        return monOut->open (name, first);
    }
    // La primera sortida del motor on va directe el monitor (-1: no hi va; també si es van triar en un altre motor)
    int monitorPhys() const { return monOut->direct() && monMotor == motorKey() ? monOut->firstChannel() : -1; }
    // El motor on es van triar les sortides
    juce::String monitorMotor() const { return monMotor; }
    // Els monitors dels altres controls que surten per sortides del motor (l'estat del motor: "mouts")
    struct MonOutUse { juce::String name; int phys = 0; };
    std::vector<MonOutUse> otherMonitorOuts() const
    {
        std::vector<MonOutUse> v;
        if (const JValue* a = status.now.child ("mouts"))
            for (const auto& o : a->items)
                if ((int) mixer::Model::num (&o, "key", 0) != myMonKey)
                    v.push_back ({ S (mixer::Model::text (&o, "name")), (int) mixer::Model::num (&o, "phys", -1) });
        return v;
    }
    // Els solos, els valors i si en vol el so, cap al motor, si han canviat (també ho fa el temporitzador)
    void flushMonitor (bool force = false)
    {
        if (! shot && model.monitorVersion() != savedMon)
        {
            savedMon = model.monitorVersion();
            // (una tira concreta com a font sense solo només val per a aquest xou: les altres vegades, el primer main)
            JValue keep = model.monitor();
            if (mixer::Model::num (&keep, "src", 0) > 0) keep.make ("src")->setNumber (0);
            settings->setValue ("monitor", S (mixer::sync::write (keep)));
        }
        if (pipe == nullptr || ! ready) return;
        const bool audio = monOut->wantsAudio();
        const int phys = monitorPhys();
        const int udp = audio && ! udpFailed ? monOut->udpPort() : 0;
        if (! force && model.soloVersion() == sentSolo && model.monitorVersion() == sentMon && audio == sentAudio && phys == sentPhys && udp == sentUdp) return;
        if (udp > 0 && sentUdp <= 0) { udpWatch = juce::Time::getMillisecondCounterHiRes(); udpSeenCount = monOut->inbox->udpSeen.load(); }
        sentSolo = model.soloVersion(); sentMon = model.monitorVersion(); sentAudio = audio; sentPhys = phys; sentUdp = udp;
        JValue m = clink::msg ("mon");
        JValue ids = mixer::sync::array();
        for (int id : model.soloed()) ids.items.push_back (mixer::sync::number (id));
        clink::put (m, "solos", std::move (ids));
        clink::put (m, "cfg", model.monitor());
        clink::put (m, "audio", boolean (audio));
        clink::put (m, "phys", mixer::sync::number (phys));
        clink::put (m, "udp", mixer::sync::number (udp));
        clink::put (m, "tok", mixer::sync::number ((double) monOut->inbox->tok.load()));
        pipe->post (m);
    }
    // Per on arriba el so del monitor: "UDP", "TCP" (l'UDP no hi arriba: monitorUdpFailed) o buit (no se'n demana)
    juce::String monitorTransport() const { return ! ready || sentUdp < 0 || ! monOut->wantsAudio() ? juce::String() : sentUdp > 0 ? "UDP" : "TCP"; }
    bool monitorUdpFailed() const { return udpFailed; }
    double udpTimeoutMs = 2000.0;                                         // (les proves el fan més curt)
    // (el temporitzador; les proves) si es demana el so per UDP i fa udpTimeoutMs que no n'arriba res: per TCP
    void checkUdp()
    {
        if (sentUdp <= 0 || udpFailed) return;
        const auto seen = monOut->inbox->udpSeen.load();
        const double now = juce::Time::getMillisecondCounterHiRes();
        if (seen != udpSeenCount) { udpSeenCount = seen; udpWatch = now; return; }
        if (now - udpWatch < udpTimeoutMs) return;
        udpFailed = true;
        flushMonitor();
        if (onChanged) onChanged();
    }

    // Els canvis del model d'aquí, cap al motor (també ho fa el temporitzador)
    void flushOps()
    {
        if (pipe == nullptr || ! ready) return;
        JValue o = sync->outgoing();
        if (o.type == JValue::Null) return;
        JValue m = clink::msg ("ops");
        for (auto& kv : o.members) m.members.push_back (std::move (kv));
        pipe->post (m);
    }

private:
    friend class EngineView;
    friend class RackView;
    using Model = mixer::Model;
    bool shot = false, closing = false, ready = false;
    std::string sentEqStyle;                         // l'estil de l'EQ que s'ha dit al motor (syncEqStyle)
    std::string sentAutoMix;                         // la mescla automàtica que hi ha engegat aquest control ("": cap)
    double sentAutoMixMs = 0.0;
    std::string autoMixSig() const
    {
        return mixer::recon::mixTargetsText (mixTargets()) + "|" + std::to_string (autoMixSpeed()) + "|" + std::to_string (autoMixStepSecs())
               + "|" + std::to_string (autoMixRange()) + "|" + std::to_string (autoMixVoice());
    }
    std::unique_ptr<clink::Pipe> pipe;
    std::unique_ptr<mixer::sync::Control> sync;
    mixer::sync::Tree status;
    std::unique_ptr<juce::NetworkServiceDiscovery::AvailableServiceList> discovery;
    std::unique_ptr<MonitorOut> monOut;
    uint64_t sentSolo = ~0ull, sentMon = ~0ull, savedMon = 0;
    bool sentAudio = false;
    int sentPhys = -1, sentUdp = -1;
    bool udpFailed = false;
    double udpWatch = 0.0;
    uint64_t udpSeenCount = 0;
    juce::String monMotor;                                                // (chooseMonitorOut)
    int myMonKey = 0;                                                     // la clau del nostre monitor al motor
    juce::String motorKey() const { return motorTitle.isNotEmpty() ? motorTitle : motorHost; }
    juce::String motorHost { "127.0.0.1" }, motorTitle;
    int motorPort = clink::kPort, callSeq = 0, physIns = 2, physOuts = 2, retryIn = 0, launchTries = 0, plugListSeen = -1, midiSeqSeen = -1;
    double rate = 48000.0, tryingSince = 0.0;
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);

    static JValue pair (int a, int b) { JValue v = mixer::sync::array(); v.items.push_back (mixer::sync::number (a)); v.items.push_back (mixer::sync::number (b)); return v; }
    static JValue boolean (bool b) { JValue v; v.setBool (b); return v; }
    const JValue* statusNode (const char* a, const char* b) const { const JValue* x = status.now.child (a); return x != nullptr ? x->child (b) : nullptr; }
    const JValue* autoNode (const char* what, int id) const { const JValue* x = statusNode ("escolta", what); return x != nullptr ? x->child (std::to_string (id)) : nullptr; }
    juce::String statusText (const char* a, const char* b) const { const JValue* v = statusNode (a, b); return v != nullptr ? S (v->str()) : juce::String(); }
    double statusNum (const char* a, const char* b, double def) const { const JValue* v = statusNode (a, b); return v != nullptr ? v->number (def) : def; }
    bool statusFlag (const char* a, const char* b) const { const JValue* v = statusNode (a, b); return v != nullptr && v->boolean(); }
    void flushOpsConst() const { const_cast<Session*> (this)->flushOps(); }

    bool loadFile (const juce::File& f, const juce::String& tpl)
    {
        JValue a = mixer::sync::object();
        a.members.emplace_back ("text", mixer::sync::text (f.loadFileAsString().toStdString()));
        a.members.emplace_back ("path", mixer::sync::text (tpl.isEmpty() ? f.getFullPathName().toStdString() : std::string()));
        a.members.emplace_back ("tpl", mixer::sync::text (tpl.toStdString()));
        const JValue r = call ("open", std::move (a), 60000);
        if (r.type == JValue::Null || ! r.str().empty())
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, U ("No s'ha pogut obrir"),
                                                    r.type == JValue::Null ? U ("El motor no respon.") : S (r.str()));
            return false;
        }
        selected = -1; copyToken.clear();
        changed();
        return true;
    }

    // ---- La connexió ----------------------------------------------------------------------------------------
    // (el fil de la xarxa) el so del monitor i les imatges de les finestres dels plugins, fora de la cua
    std::function<bool (clink::Pipe&, const juce::MemoryBlock&)> rawHandler() const
    {
        return [in = mirrors->inbox, au = monOut->inbox] (clink::Pipe& pp, const juce::MemoryBlock& b) { return au->receive (b) || in->receive (pp, b); };
    }
    void dropPipe()
    {
        const bool was = ready;
        ready = false;
        later.clear();
        mirrors->closeAll();
        // (pot ser que siguem dins d'una crida del mateix Pipe: s'esborra després)
        if (pipe != nullptr) juce::MessageManager::callAsync ([p = std::shared_ptr<clink::Pipe> (pipe.release())] {});
        if (was) tryingSince = juce::Time::getMillisecondCounterHiRes();
        if (was && onConnection) onConnection();
    }
    void tryConnect()
    {
        if (closing || pipe != nullptr) return;
        auto p = std::make_unique<clink::Pipe>();
        p->onReceive = [this] { drain(); };
        p->onRaw = rawHandler();
        p->onDown = [this] { lastError = U ("S'ha perdut la connexió amb el motor"); dropPipe(); retryIn = 30; };
        // (connectar pot trigar si l'adreça no hi és: en un altre fil)
        auto* raw = p.release();
        const juce::String h = motorHost;
        const int port = motorPort;
        auto flag = alive;
        juce::Thread::launch ([raw, h, port, flag, this]
        {
            const bool ok = raw->connectToSocket (h, port, 1500);
            const juce::String why = ok ? juce::String() : clink::whyNoConnect (h, port);     // (per dir-ho a la pantalla d'espera)
            juce::MessageManager::callAsync ([raw, ok, why, flag, this]
            {
                std::unique_ptr<clink::Pipe> got (raw);
                if (! flag->load()) return;
                connecting = false;
                if (! ok) { onFailed (why); return; }
                pipe = std::move (got);
                helloAt = juce::Time::getMillisecondCounterHiRes();
                auto m = clink::msg ("hello");
                clink::put (m, "name", mixer::sync::text (juce::SystemStats::getComputerName().toStdString()));
                clink::put (m, "proto", mixer::sync::number (clink::kProto));
                pipe->post (m);
            });
        });
        connecting = true;
    }
    bool connecting = false;
    double helloAt = 0.0;                                                 // (quan s'ha dit hello: el motor hauria de contestar)
    void onFailed (const juce::String& why = {})
    {
        lastError = why.isNotEmpty() ? why : U ("No hi ha cap motor a ") + motorHost + ":" + juce::String (motorPort);
        retryIn = 60;                                                     // (un altre intent d'aquí a un segon)
        if (autoLaunch && ! shot && isLocalMotor() && launchTries++ == 0) launchMotor();
        if (onConnection) onConnection();
    }
public:
    // L'app del motor (al costat d'aquesta, o a Aplicacions; a Windows, l'.exe del costat)
    static juce::File motorApp()
    {
        const juce::File me = juce::File::getSpecialLocation (juce::File::currentApplicationFile);
       #if JUCE_WINDOWS
        const juce::File f = me.getSiblingFile ("Console Lab Mixer Motor.exe");
        return f.existsAsFile() ? f : juce::File();
       #else
        for (const auto& f : { me.getSiblingFile ("Console Lab Mixer Motor.app"),
                               me.getParentDirectory().getParentDirectory().getChildFile ("ConsoleLabMixerMotor_artefacts").getChildFile (me.getParentDirectory().getFileName()).getChildFile ("Console Lab Mixer Motor.app"),
                               juce::File ("/Applications/Console Lab Mixer Motor.app") })
            if (f.exists()) return f;
        return {};
       #endif
    }
    bool launchMotor()
    {
        const juce::File app = motorApp();
        if (! app.exists()) { lastError = U ("No trobo l'app Console Lab Mixer Motor"); return false; }
        // (sense la seva finestra: Motor → Mostra la finestra del motor; i sense passar al davant del control)
        return natiu::launchApp (app, { "--hidden" }, false);
    }
private:
    // Els missatges que han arribat
    void drain()
    {
        if (pipe == nullptr) return;
        juce::MemoryBlock b;
        while (pipe != nullptr && pipe->next (b)) handle (b, nullptr, -1);
    }
    // Un missatge. Si és la resposta 'wantId', la torna a *ret i diu true
    bool handle (const juce::MemoryBlock& b, JValue* ret, int wantId)
    {
        if (b.getSize() < 1) return false;
        const char kind = static_cast<const char*> (b.getData())[0];
        if (kind == clink::MetersMsg) { engine.readMeters (b); return false; }
        if (kind == clink::RtaMsg) { engine.readRta (b); return false; }
        JValue m;
        if (! clink::unpack (b, m)) return false;
        const std::string t = clink::typeOf (m);
        if (t == "full")
        {
            status.now = m.child ("st") != nullptr ? *m.child ("st") : mixer::sync::object();
            status.reset();
            if (const JValue* d = m.child ("doc")) sync->full (*d, (uint32_t) (m.child ("ack") != nullptr ? m.child ("ack")->number() : 0));
            const bool was = ready;
            ready = true;
            sentEqStyle.clear();                         // (un motor nou, o que torna: no sap el nostre estil)
            launchTries = 0;
            lastError.clear();
            fromStatus (true);
            // (el motor encara no sap res del nostre monitor; l'UDP es torna a provar, amb un testimoni nou)
            udpFailed = false;
            sentUdp = -1;
            myMonKey = (int) mixer::Model::num (&m, "mon", 0);
            monOut->inbox->tok = (juce::uint32) juce::Random::getSystemRandom().nextInt (0x7ffffffe) + 1u;
            flushMonitor (true);
            if (! was && onConnection) onConnection();
            if (onChanged) onChanged();
        }
        else if (t == "ops")
        {
            const JValue* ops = m.child ("ops");
            if (ops == nullptr) return false;
            flushOps();                                                   // (els d'aquí primer: Control::incoming)
            JValue mine = mixer::sync::array();
            bool st = false;
            for (const auto& o : ops->items)
                if (mixer::sync::treeOf (o) == "t") { status.applyOp (o); st = true; }
                else mine.items.push_back (o);
            if (! mine.items.empty()) sync->incoming (mine);
            if (st) fromStatus (false);
            if (! mine.items.empty())
            {
                if (model.strip (selected) == nullptr) selected = -1;
                if (onChanged) onChanged();
            }
        }
        else if (t == "ack") { if (const JValue* s = m.child ("seq")) sync->acked ((uint32_t) s->number()); }
        else if (t == "vend") { if (const JValue* u = m.child ("uid")) mirrors->close (u->str(), false); }
        else if (t == "ret")
        {
            const JValue* id = m.child ("id");
            if (id != nullptr && (int) id->number() == wantId && ret != nullptr)
            {
                if (const JValue* v = m.child ("v")) *ret = *v;
                return true;
            }
            if (id != nullptr)
                if (auto it = later.find ((int) id->number()); it != later.end())
                {
                    auto done = std::move (it->second);
                    later.erase (it);
                    static const JValue none;
                    if (done) done (m.child ("v") != nullptr ? *m.child ("v") : none);
                }
        }
        else if (t == "bye")
        {
            lastError = m.child ("why") != nullptr ? S (m.child ("why")->str()) : U ("El motor no accepta aquest control");
            autoLaunch = false;
            dropPipe();
            retryIn = 600;
        }
        return false;
    }
    // Els camps d'abans, de l'estat que ha arribat
    void fromStatus (bool all)
    {
        const JValue& t = status.now;
        if (const JValue* c = t.child ("cue"); c != nullptr && c->items.size() == 2) { cueSong = (int) c->items[0].number(); cueSub = (int) c->items[1].number(); }
        stepSeq = (int) mixer::Model::num (&t, "step", stepSeq);
        tcNow.h = (int) statusNum ("tc", "h", 0); tcNow.m = (int) statusNum ("tc", "m", 0); tcNow.s = (int) statusNum ("tc", "s", 0);
        tcNow.f = (int) statusNum ("tc", "f", 0); tcNow.rate = (int) statusNum ("tc", "rate", tcNow.rate);
        tcSource = (int) statusNum ("tc", "src", 0);
        lastMidi = statusText ("midi", "last");
        if (const int seq = (int) statusNum ("midi", "seq", 0); seq != midiSeqSeen) { if (midiSeqSeen >= 0 || all) lastMidiMs = juce::Time::getMillisecondCounterHiRes(); midiSeqSeen = seq; }
        recording = statusFlag ("rec", "on");
        recTake = juce::File (statusText ("rec", "take"));
        recStarted = juce::Time ((juce::int64) statusNum ("rec", "start", 0));
        recorder.drops = (int) statusNum ("rec", "drops", 0);
        unsaved = statusFlag ("show", "unsaved");
        // el fitxer: el que diu el motor, si és en aquest ordinador (si no, Desa demana on)
        const juce::String path = statusText ("show", "path");
        currentFile = path.isNotEmpty() && juce::File::isAbsolutePath (path) && juce::File (path).existsAsFile() ? juce::File (path) : juce::File();
        fromTemplate = statusText ("show", "tpl");
        const Load was = load;
        load.on = statusFlag ("load", "on");
        load.done = (int) statusNum ("load", "done", 0);
        load.total = (int) statusNum ("load", "total", 0);
        load.what = statusText ("load", "what");
        rate = statusNum ("dev", "rate", rate);
        physIns = (int) statusNum ("dev", "ins", physIns);
        physOuts = (int) statusNum ("dev", "outs", physOuts);
        engine.fs = statusNum ("dev", "fs", engine.fs);
        engine.lat = (int) statusNum ("dev", "lat", 0);
        cardName = statusText ("dev", "name");
        cardInMs = statusNode ("dev", "inMs") != nullptr ? statusNum ("dev", "inMs", -1) : -1.0;
        cardOutMs = statusNode ("dev", "outMs") != nullptr ? statusNum ("dev", "outMs", -1) : -1.0;
        cardBufMs = statusNum ("dev", "bufMs", 0);
        engine.stripLat.clear();
        if (const JValue* l = t.child ("lat")) for (const auto& [k, v] : l->members) engine.stripLat[std::atoi (k.c_str())] = (int) v.number();
        cpu.audio = (float) statusNum ("cpu", "audio", 0); cpu.buffer = (float) statusNum ("cpu", "buffer", 0);
        cpu.talls = (int) statusNum ("cpu", "talls", 0); cpu.lastLost = (int) statusNum ("cpu", "lastLost", 0);
        cpu.maxLost = (int) statusNum ("cpu", "maxLost", 0); cpu.small = (int) statusNum ("cpu", "small", 0);
        cpu.xruns = (int) statusNum ("cpu", "xruns", -1); cpu.combined = statusFlag ("cpu", "combined");
        cpu.timed = statusFlag ("cpu", "timed");
        cpu.driver = statusFlag ("cpu", "driver");
        controlsConnected = (int) mixer::Model::num (&t, "controls", 0);
        if (const JValue* n = t.child ("name")) motorTitle = S (n->str());
        if (load.on != was.on || load.done != was.done || load.what != was.what) if (onLoad) onLoad();
        // la llista de plugins: si ha canviat, es torna a demanar (després, fora d'aquí: call espera)
        if (const int pl = (int) mixer::Model::num (&t, "plugList", -1); pl != plugListSeen) { plugListSeen = pl; wantList = true; }
    }
    bool wantList = false;
    std::map<int, std::function<void (const JValue&)>> later;     // les respostes que no s'esperen (callLater)

    void timerCallback() override
    {
        if (pipe == nullptr && ! connecting && ! closing && --retryIn <= 0) tryConnect();
        // (connectat, però el motor no contesta: el sistema de l'altre ordinador accepta la connexió encara que l'app
        // estigui penjada)
        if (pipe != nullptr && ! ready && helloAt > 0.0 && juce::Time::getMillisecondCounterHiRes() - helloAt > 4000.0)
        {
            helloAt = 0.0;
            lastError = U ("El motor de ") + motorHost + U (" accepta la connexió però no contesta (s'ha penjat? Mira'l a l'altre ordinador)");
            if (onConnection) onConnection();
        }
        if (! ready) { flushMonitor(); return; }
        flushOps();
        checkUdp();
        flushMonitor();
        // (la llista pot trigar si el motor és ocupat, p. ex. obrint plugins: no s'espera)
        if (wantList) { wantList = false; callLater ("plugins", {}, [this] (const JValue& v) { rack->setList (v); if (onChanged) onChanged(); }); }
        engine.forgetStrips (model.stripIds());
    }
};

inline void EngineView::setRta (int id, bool postEq)
{
    if (id == rtaId && postEq == rtaPost) return;
    rtaId = id; rtaPost = postEq;
    JValue a = mixer::sync::array();
    a.items.push_back (mixer::sync::number (id));
    a.items.push_back (mixer::sync::number (postEq ? 1 : 0));
    a.items.push_back (mixer::sync::number (wantBands));
    ses.cast ("rta", std::move (a));
}
inline double RackView::sampleRate() const { return ses.sampleRate(); }
inline int RackView::measureLatency (const juce::PluginDescription& d)
{
    const int n = (int) ses.call ("measure", mixer::sync::text (d.createIdentifierString().toStdString()), 60000).number (-1);
    if (n >= 0 && ses.sampleRate() > 0) lats[d.createIdentifierString()] = 1000.0 * n / ses.sampleRate();
    return n;
}
inline void RackView::openEditor (const std::string& uid)
{
    if (ses.mirrorPlugins()) { ses.mirrors->open (uid, ses.motorName()); return; }
    ses.bringMotorForward ([&] { ses.call ("editor", mixer::sync::text (uid)); });
}
inline void RackView::captureStates (mixer::Model&, int only) { ses.call ("capture", mixer::sync::number (only)); }

} // namespace control
