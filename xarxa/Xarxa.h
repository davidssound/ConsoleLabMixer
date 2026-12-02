// Xarxa.h - La xarxa d'àudio de Console Lab: com un Dante dins l'ordinador. El que comparteixen el driver (al Mac,
// XarxaDriver.cpp; a Windows, l'ASIO: win/XarxaAsio.cpp), les apps que el configuren (XarxaClient.h: el gestor, l'eina
// clmxarxa), el servei de les targetes i les proves. Sense CoreAudio ni Windows.
//
// A Windows, "CLM" és un controlador ASIO: cada programa que l'obre el carrega dins seu, i tots es troben a la memòria
// compartida (XarxaComu.h). Allà no hi ha dispositius propis: un programa amb entrades pròpies les rep per les entrades
// del seu ASIO CLM, en lloc de les de tothom.
//
// Hi ha un sol dispositiu, "CLM", i tots els programes l'obren. Les sortides són de cada programa: el driver els
// distingeix (cada programa és com un aparell de Dante a la xarxa: apareix sol quan obre CLM) i cada un té les seves 64
// sortides (les fonts). Les entrades de CLM són compartides: totes les apps que llegeixen de CLM veuen les mateixes
// (el CoreAudio llegeix l'entrada d'un dispositiu una sola vegada per a tots), i cada app fa servir les que vol (el
// mesclador l'1-32, el REAPER el 33-64...).
//
// Les targetes de so també poden ser a la xarxa: les seves entrades són fonts (com les sortides d'un programa) i les
// seves sortides, destinacions (com les entrades de CLM). Les mou el servei (clmxarxad), que les obre i passa el so
// per un dispositiu amagat ("CLM Targetes", només per a ell). Una de les targetes pot ser la mestra: tota la xarxa va
// amb el seu rellotge (el servei l'hi passa al driver) i el so hi va a la mostra; les altres, amb correcció de deriva.
//
// Un programa també pot tenir el seu dispositiu ("CLM · REAPER"): les entrades d'aquest dispositiu són només seves (són
// destinacions de la xarxa, com les de CLM), i les sortides són les mateixes que les de CLM (les del programa que hi
// treu so). Així un programa té entrades pròpies: el triarà en lloc de CLM (o només per a l'entrada).
//
// Les rutes diuen què arriba a cada destinació: com al Dante, cada una rep una sola font, i una font pot anar a moltes
// destinacions. Es desen pel programa (el bundle de l'app) o la targeta (el seu UID): quan tornen, tot torna a anar on
// anava. Tota la xarxa va amb un sol rellotge i a una sola freqüència.
#pragma once
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace xarxa {

inline constexpr const char* kDriverBundleId = "com.davidssound.consolelabmixer.xarxa";        // el .driver
inline constexpr const char* kManagerBundleId = "com.davidssound.consolelabmixer.gestorxarxa"; // el gestor (Configuració d'Àudio MIDI: "Configura...")
inline constexpr const char* kDeviceUid = "CLMXarxa";
inline constexpr const char* kDeviceName = "CLM";
inline constexpr const char* kCardDeviceUid = "CLMXarxaTargetes";   // el dispositiu amagat del servei
inline constexpr int kChannels = 64;            // les sortides de cada programa (i com a molt, les entrades o les sortides d'una targeta)
inline constexpr int kInputs = 64;              // les entrades de CLM (les de tothom)
inline constexpr int kCardChannels = 256;       // les entrades (i les sortides) de totes les targetes juntes
inline constexpr int kMaxCards = 16;
inline constexpr int kMaxClients = 128;         // els que tenen CLM (o un dispositiu propi) obert alhora
inline constexpr int kMaxDevices = 16;          // els programes amb dispositiu propi
inline constexpr int kMaxPrograms = 128;        // els que el driver té presents (oberts, o amb rutes o nom)
inline constexpr double kRates[] = { 44100, 48000, 88200, 96000, 176400, 192000 };
inline bool rateOk (double r) { return std::find (std::begin (kRates), std::end (kRates), r) != std::end (kRates); }

// Propietats pròpies de l'objecte del driver (AudioObjectGetPropertyData / SetPropertyData, un CFPropertyList)
inline constexpr uint32_t kPropConfig = 'xcfg';     // la configuració (Config): es llegeix i s'escriu sencera
inline constexpr uint32_t kPropState = 'xest';      // l'estat (State; només lectura)
inline constexpr uint32_t kPropClock = 'xclk';      // el rellotge de la targeta mestra (Lock; l'escriu el servei)
inline constexpr uint32_t kPropService = 'xsrv';    // l'estat del servei i de les targetes (ServiceState; l'escriu el servei)

// Un programa es coneix pel bundle de l'app (p. ex. "com.cockos.reaper"); sense bundle, pel nom del procés. A Windows,
// pel nom de l'executable sense ".exe" ("reaper"). Si n'hi ha dos d'oberts amb el mateix (dues còpies de l'app), el
// segon és "... #2". Una targeta, com a font, és "card:" + UID
struct Program
{
    std::string id, name;           // name: el que li posa l'usuari (si no, el de l'app)
};
struct Card                         // una targeta de so a la xarxa
{
    std::string uid, name;          // uid: al Mac, el de CoreAudio (kAudioDevicePropertyDeviceUID); a Windows, el
                                    // controlador i el nom ("ASIO:Focusrite USB ASIO", "WASAPI:out:Altaveus (Realtek)")
    int inputs = 0, outputs = 0;    // les que fa servir la xarxa (des de la 1)
};
inline std::string cardId (const std::string& uid) { return "card:" + uid; }
inline bool isCard (const std::string& id) { return id.rfind ("card:", 0) == 0; }
inline std::string cardUid (const std::string& id) { return isCard (id) ? id.substr (5) : std::string(); }
// El dispositiu propi d'un programa: el UID (el de CLM i el programa: no canvia mai) i el nom ("CLM · " i el del programa)
inline std::string ownDeviceUid (const std::string& program) { return std::string (kDeviceUid) + ":" + program; }
inline std::string ownDeviceName (const std::string& name) { return std::string (kDeviceName) + " · " + name; }
// El final d'un id, quan no se'n sap res més ("com.cockos.reaper": "reaper"; "... #2" es queda al final)
inline std::string shortName (const std::string& id)
{
    std::string base = id, copy;
    if (const auto h = id.rfind (" #"); h != std::string::npos) { base = id.substr (0, h); copy = id.substr (h); }
    const auto dot = base.rfind ('.');
    return (dot == std::string::npos ? base : base.substr (dot + 1)) + copy;
}

struct Route                        // la destinació in (de CLM, o de les sortides de la targeta rx) rep la sortida txCh de tx
{
    int in = 0;
    std::string tx; int txCh = 0;   // (canals des de 0)
    std::string rx;                 // "": les entrades de CLM; una targeta (cardId): les seves sortides; un programa: les
                                    // entrades del seu dispositiu
};
struct Config
{
    double rate = 48000;
    std::vector<Program> programs;  // els que tenen nom
    std::vector<Card> cards;
    std::string master;             // la targeta mestra (UID; "": el rellotge intern)
    std::vector<std::string> devices;   // els programes amb dispositiu propi
    std::vector<Route> routes;

    std::string nameOf (const std::string& id) const
    {
        for (const auto& p : programs) if (p.id == id) return p.name;
        return {};
    }
    void setName (const std::string& id, const std::string& name)
    {
        programs.erase (std::remove_if (programs.begin(), programs.end(), [&] (const Program& p) { return p.id == id; }), programs.end());
        if (! name.empty()) programs.push_back ({ id, name });
    }
    const Card* card (const std::string& uid) const
    {
        for (const auto& c : cards) if (c.uid == uid) return &c;
        return nullptr;
    }
    // Quantes sortides té una font (un programa o una targeta) i quantes entrades una destinació (CLM o una targeta)
    int sourceChannels (const std::string& id) const
    {
        if (! isCard (id)) return kChannels;
        const Card* c = card (cardUid (id));
        return c != nullptr ? c->inputs : 0;
    }
    int destChannels (const std::string& rx) const
    {
        if (rx.empty()) return kInputs;
        if (! isCard (rx)) return hasDevice (rx) ? kChannels : 0;
        const Card* c = card (cardUid (rx));
        return c != nullptr ? c->outputs : 0;
    }
    // El dispositiu propi d'un programa: si en té, i posar-l'hi o treure-l'hi (amb les rutes a les seves entrades)
    bool hasDevice (const std::string& id) const { return std::find (devices.begin(), devices.end(), id) != devices.end(); }
    void setDevice (const std::string& id, bool on)
    {
        if (on) { if (! hasDevice (id)) devices.push_back (id); return; }
        devices.erase (std::remove (devices.begin(), devices.end(), id), devices.end());
        routes.erase (std::remove_if (routes.begin(), routes.end(), [&] (const Route& r) { return r.rx == id; }), routes.end());
    }
    // El nom del dispositiu propi: el del programa (el que li ha posat l'usuari, o el final del bundle)
    std::string deviceName (const std::string& id) const
    {
        const std::string n = nameOf (id);
        return ownDeviceName (n.empty() ? shortName (id) : n);
    }
    // La font d'una destinació (nullptr: cap)
    const Route* source (int in, const std::string& rx = {}) const
    {
        for (const auto& r : routes) if (r.in == in && r.rx == rx) return &r;
        return nullptr;
    }
    void disconnect (int in, const std::string& rx = {})
    {
        routes.erase (std::remove_if (routes.begin(), routes.end(), [&] (const Route& r) { return r.in == in && r.rx == rx; }), routes.end());
    }
    // Una destinació només té una font: treu la que hi hagués
    void connect (const std::string& tx, int txCh, int in, const std::string& rx = {})
    {
        disconnect (in, rx);
        routes.push_back ({ in, tx, txCh, rx });
    }
    // Oblidar un programa o una targeta: les seves rutes (d'anada i de tornada), el seu nom i el seu dispositiu
    void forget (const std::string& id)
    {
        routes.erase (std::remove_if (routes.begin(), routes.end(), [&] (const Route& r) { return r.tx == id || r.rx == id; }), routes.end());
        setName (id, {});
        setDevice (id, false);
    }
    // Treure una targeta de la xarxa (i les seves rutes)
    void removeCard (const std::string& uid)
    {
        forget (cardId (uid));
        cards.erase (std::remove_if (cards.begin(), cards.end(), [&] (const Card& c) { return c.uid == uid; }), cards.end());
        if (master == uid) master.clear();
    }
};

// Deixa una configuració vàlida: la freqüència de la llista (si no, 48 kHz); els noms sense programes buits ni
// repetits; les targetes sense UID buits ni repetits, de 0 a 64 canals, i les que hi caben (kMaxCards, kCardChannels);
// la mestra, una d'aquestes (si no, cap); els dispositius propis, de programes (no de targetes), sense repetir i els que
// hi caben (kMaxDevices); les rutes entre fonts i destinacions que hi són, i una sola font per destinació (la darrera)
inline void normalize (Config& c)
{
    if (! rateOk (c.rate)) c.rate = 48000;
    std::vector<Program> ps;
    for (const auto& p : c.programs)
        if (! p.id.empty() && ! p.name.empty() && std::none_of (ps.begin(), ps.end(), [&] (const Program& e) { return e.id == p.id; }))
            ps.push_back (p);
    c.programs = ps;
    std::vector<Card> cards;
    int ins = 0, outs = 0;
    for (auto k : c.cards)
    {
        k.inputs = std::clamp (k.inputs, 0, kChannels);
        k.outputs = std::clamp (k.outputs, 0, kChannels);
        if (k.uid.empty() || (int) cards.size() >= kMaxCards || ins + k.inputs > kCardChannels || outs + k.outputs > kCardChannels
            || std::any_of (cards.begin(), cards.end(), [&] (const Card& e) { return e.uid == k.uid; })) continue;
        if (k.name.empty()) k.name = k.uid;
        ins += k.inputs;
        outs += k.outputs;
        cards.push_back (k);
    }
    c.cards = cards;
    if (c.card (c.master) == nullptr) c.master.clear();
    std::vector<std::string> devs;
    for (const auto& d : c.devices)
        if (! d.empty() && ! isCard (d) && (int) devs.size() < kMaxDevices && std::find (devs.begin(), devs.end(), d) == devs.end()) devs.push_back (d);
    c.devices = devs;
    std::vector<Route> routes;
    for (auto it = c.routes.rbegin(); it != c.routes.rend(); ++it)          // (des del final: la darrera guanya)
    {
        if (it->tx.empty() || it->in < 0 || it->in >= c.destChannels (it->rx) || it->txCh < 0 || it->txCh >= c.sourceChannels (it->tx)) continue;
        if (std::any_of (routes.begin(), routes.end(), [&] (const Route& r) { return r.in == it->in && r.rx == it->rx; })) continue;
        routes.push_back (*it);
    }
    std::reverse (routes.begin(), routes.end());
    c.routes = routes;
}

// L'estat: qui té CLM obert ara, i el rellotge. El CoreAudio dona d'alta a CLM tots els processos que el veuen (el
// coreaudiod, el Centre de control, el navegador...), encara que no hi treguin res: els que compten són els que hi
// treuen so (used: des que l'han obert; running: ara mateix)
struct ClientState
{
    std::string program;
    int pid = 0;
    bool running = false;           // hi treu so ara (sona)
    bool used = false;              // n'hi ha tret (és una font de la xarxa)
};
struct State
{
    double rate = 48000;
    std::vector<ClientState> clients;
    std::string clock;              // la targeta que fa de rellotge (UID; "": l'intern)
};

// Les fonts de la xarxa: els programes que treuen so per CLM (primer), les targetes de la xarxa i els programes que
// tenen rutes o dispositiu propi (encara que siguin tancats: quan tornin, tot tornarà a anar on anava). Els que només
// tenen CLM a la llista (sense treure-hi res), no
inline std::vector<std::string> sources (const Config& c, const State& s)
{
    std::vector<std::string> v;
    auto add = [&] (const std::string& id) { if (std::find (v.begin(), v.end(), id) == v.end()) v.push_back (id); };
    for (const auto& cl : s.clients) if (cl.used) add (cl.program);
    for (const auto& k : c.cards) add (cardId (k.uid));
    for (const auto& d : c.devices) add (d);
    for (const auto& r : c.routes) add (r.tx);
    return v;
}

// El rellotge de la targeta mestra, com el passa el servei al driver: l'hora de la xarxa és la de la targeta més offset.
// Un punt de la línia de temps de la targeta (la mostra sample, a l'hora host del Mac) i quants ticks fa cada mostra.
// Sense targeta (uid buit): el rellotge intern
struct Lock
{
    std::string uid;
    double offset = 0, sample = 0, host = 0, ticksPerFrame = 0;
};

// L'estat del servei (l'escriu cada segon): les targetes, si hi són i si sonen
struct CardState
{
    std::string uid;
    bool present = false, running = false;
    double ratio = 1.0;             // la correcció de deriva (1: cap, la mestra)
    int dropouts = 0;               // els talls (el pont s'ha buidat o desbordat)
    std::string error;
};
struct ServiceState
{
    double time = 0;                // quan l'ha escrit (client::now(): al Mac, CFAbsoluteTime): si fa estona, el servei no hi és
    std::vector<CardState> cards;
    std::vector<Card> hardware;     // (Windows) les targetes de l'ordinador, per afegir-les a la xarxa. -1 canals: no se
                                    // sap (un ASIO que encara no s'ha obert: obrir-lo per saber-ho trauria la targeta
                                    // al programa que l'estigués fent servir)
};

} // namespace xarxa
