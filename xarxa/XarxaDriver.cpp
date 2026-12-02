// XarxaDriver.cpp - El driver de la xarxa d'àudio (vegeu Xarxa.h): un AudioServerPlugIn de CoreAudio. El carrega el
// coreaudiod des de /Library/Audio/Plug-Ins/HAL/ConsoleLabXarxa.driver (tools/instal_xarxa.sh).
//
// Objectes: el driver (kAudioObjectPlugInObject), el dispositiu "CLM" (kDevice: les 64 entrades, les de tothom, i les 64
// sortides de cada programa) i el dispositiu amagat "CLM Targetes" (kCardDevice: el del servei de les targetes; les
// seves sortides són les entrades de totes les targetes, una darrere l'altra, i les seves entrades, les sortides). La
// configuració (kPropConfig: les rutes, els noms, les targetes, la freqüència) es desa al magatzem del coreaudiod i es
// recupera en carregar-se. I els dispositius propis dels programes que en tenen ("CLM · REAPER": les 64 entrades del
// programa i les seves 64 sortides, com les de CLM), que apareixen i desapareixen amb la configuració.
//
// Els programes: cada procés que obre CLM és un client (AddDeviceClient: el bundle de l'app i el pid) i el driver li
// assigna el seu programa (vegeu Xarxa.h). L'amfitrió crida ProcessOutput per a cada client, amb el que treu aquell
// client (abans de barrejar-lo amb els altres): així cada programa té les seves sortides, encara que tots obrin el
// mateix dispositiu. El coreaudiod dona d'alta tots els processos que veuen CLM, i a StartIO no passa l'ID del client:
// qui hi treu so (i quan) es veu a ProcessOutput. La barreja de tots (WriteMix) no es fa servir. L'entrada, en canvi, l'amfitrió la llegeix una sola
// vegada per a tots (ReadInput, amb l'ID del client que li toqui: no vol dir res), i per això les entrades de CLM són
// les mateixes per a tothom.
//
// El so: cada font té un anell (XarxaRing.h), indexat per l'hora de la xarxa: cada client, per a les seves sortides, i
// cada targeta, per a les seves entrades. ProcessOutput hi escriu, a l'hora de sortida del cicle; ReadInput omple cada
// destinació amb l'anell de la seva font (la suma dels clients d'aquell programa, si n'hi ha més d'un), a l'hora
// d'entrada. Tot va amb el mateix rellotge: el que una font treu a l'hora t és el que arriba a la destinació a l'hora t.
//
// El rellotge: una línia de temps que no s'atura mai (un canvi de freqüència en comença una altra). Sense targeta
// mestra, la del Mac (mach_absolute_time); amb, la de la targeta: el servei passa cada poc (kPropClock) on és la
// targeta (una mostra i la seva hora) i quants ticks fa cada mostra, i l'hora de la xarxa és la de la targeta més un
// offset. Les marques (GetZeroTimeStamp) són sempre a múltiples de kPeriod.
//
// Fils: el d'E/S no bloqueja ni reserva memòria; troba els clients a gClients, les targetes a gCards i les rutes a
// gRoute (atòmics). La resta (propietats, configuració, clients nous) va amb gLock. El que es treu (clients, targetes,
// rellotges) s'allibera 2 s després (algun fil d'E/S encara hi pot ser). Les crides a l'amfitrió (avisos, canvis de
// configuració, desar) es fan sense gLock.
#include "Xarxa.h"
#include "XarxaCF.h"
#include "XarxaRing.h"
#include <CoreAudio/AudioServerPlugIn.h>
#include <libproc.h>
#include <mach/mach_time.h>
#include <os/log.h>
#include <atomic>
#include <cmath>
#include <cstring>
#include <functional>
#include <mutex>

using namespace xarxa;

namespace {

constexpr UInt32 kPeriod = 16384;                   // kAudioDevicePropertyZeroTimeStampPeriod (mostres)
constexpr AudioObjectID kDevice = 2, kInStream = 3, kOutStream = 4;
constexpr AudioObjectID kCardDevice = 5, kCardInStream = 6, kCardOutStream = 7;
constexpr AudioObjectID kFirstOwnId = 16;           // els dispositius propis: id, id + 1 (l'entrada) i id + 2 (la sortida)
constexpr int kOwnBase = kInputs + kCardChannels;   // les destinacions: les entrades de CLM, les sortides de les targetes i
constexpr int kDests = kOwnBase + kMaxDevices * kChannels;     // les entrades dels dispositius propis (per llocs)
constexpr UInt32 kClockDomain = 'CLMX';
constexpr double kRetireSeconds = 2.0;
const char* const kStorageKey = "xarxa";
const char* const kOldStorageKey = "config";        // (la de la primera versió, amb un dispositiu per programa)
const char* const kManufacturer = "Console Lab";
const char* const kModelUid = "ConsoleLabXarxa";
const char* const kCardDeviceName = "CLM Targetes";

// El rellotge de la xarxa: l'hora (mostres) = base + (host - anchor) / ticksPerFrame
struct Clock
{
    UInt64 anchor = 0;
    Float64 base = 0, ticksPerFrame = 1;
    UInt64 seed = 1;
};

struct Client                                       // (un procés en un dispositiu: CLM o un de propi)
{
    AudioObjectID device = 0;
    UInt32 id = 0;
    pid_t pid = 0;
    int program = -1;                               // el seu programa (gProgram); -1: no n'hi ha cap de lliure
    std::string programId;                          // (gLock)
    TxRing ring { kChannels };                      // les seves sortides
    std::atomic<UInt64> lastOut { 0 };              // l'hora (host) de l'últim ProcessOutput (0: encara cap)
};

// Una targeta com a font: les seves entrades, que arriben per les sortides del dispositiu amagat (des de base)
struct CardSource
{
    std::string uid;
    int program = -1, base = 0;
    TxRing ring;
    CardSource (std::string u, int p, int b, int inputs) : uid (std::move (u)), program (p), base (b), ring (inputs) {}
};

// Un dispositiu: CLM (el de tothom), CLM Targetes (el del servei, amagat) o el dispositiu propi d'un programa
struct Dev
{
    AudioObjectID id, in, out;
    bool hidden;
    std::string uid, name;
    int inputs, outputs;
    int slot = -1;                                  // (els propis) el lloc: a gOwnId i a les destinacions
    std::string program;
    // (gLock) La seva freqüència. Canvia només quan l'amfitrió el reconfigura a ell (PerformDeviceConfigurationChange):
    // l'amfitrió compara cada dispositiu abans i després, i si ja la tingués (perquè un altre l'hagués canviat primer)
    // no el refaria (es queda amb el format vell i no torna a engegar)
    Float64 rate = 48000;
};
Dev gMain { kDevice, kInStream, kOutStream, false, kDeviceUid, kDeviceName, kInputs, kChannels };
Dev gCardDev { kCardDevice, kCardInStream, kCardOutStream, true, kCardDeviceUid, kCardDeviceName, kCardChannels, kCardChannels };

std::mutex gLock;
AudioServerPlugInHostRef gHost = nullptr;
std::vector<Dev> gOwn;                              // (gLock) els dispositius propis
AudioObjectID gNextId = kFirstOwnId;                // (gLock) (un ID no es torna a fer servir)
std::atomic<AudioObjectID> gOwnId[kMaxDevices];     // (el fil d'E/S) el dispositiu propi de cada lloc (0: cap)
std::atomic<int> gOwnIo[kMaxDevices];
std::atomic<Client*> gClients[kMaxClients];         // (el fil d'E/S hi busca els clients)
std::atomic<CardSource*> gCards[kMaxCards];         // (i les targetes)
std::string gProgram[kMaxPrograms];                 // (gLock) l'id de cada programa ("": lliure)
std::atomic<uint32_t> gRoute[kDests];               // la font de cada destinació: vegeu routeCode
std::atomic<const Clock*> gClock { nullptr };
std::atomic<int> gIo { 0 }, gCardIo { 0 };          // l'E/S engegada (StartIO - StopIO) de CLM i del dispositiu amagat
int gCardClients = 0;                               // (gLock)
Float64 gRate = 48000, gWantRate = 48000;           // (gLock) la del rellotge (la de la xarxa ara) i la que tindran tots
                                                    // els dispositius després del canvi (la de cada un: Dev::rate)
Config gConfig;                                     // (gLock) la que s'ha demanat (la que es desa)
Lock gLockNow;                                      // (gLock) la targeta que fa de rellotge (uid buit: l'intern)
ServiceState gService;                              // (gLock) el que diu el servei
std::atomic<bool> gInActive { true }, gOutActive { true };
std::vector<std::pair<UInt64, std::function<void()>>> gRetired;   // (gLock)
Float64 gTicksPerSecond = 1.0e9;
std::atomic<UInt32> gRefs { 0 };

// ---- Utilitats (gLock) -----------------------------------------------------------------------------------------

void retire (std::function<void()> f) { gRetired.emplace_back (mach_absolute_time(), std::move (f)); }
void collect (bool all = false)
{
    const UInt64 now = mach_absolute_time();
    const auto limit = (UInt64) (kRetireSeconds * gTicksPerSecond);
    for (size_t i = 0; i < gRetired.size();)
        if (all || now - gRetired[i].first > limit) { gRetired[i].second(); gRetired.erase (gRetired.begin() + (long) i); }
        else ++i;
}

Float64 sampleAt (const Clock& c, UInt64 host) { return c.base + ((Float64) host - (Float64) c.anchor) / c.ticksPerFrame; }
void publish (Clock* c)
{
    const Clock* old = gClock.exchange (c, std::memory_order_acq_rel);
    if (old != nullptr) retire ([old] { delete old; });
}
// El rellotge intern a aquesta freqüència. La línia de temps continua més enllà de l'anterior (i el seed avisa del salt)
void setClock (Float64 rate)
{
    const Clock* old = gClock.load (std::memory_order_acquire);
    auto* c = new Clock;
    c->anchor = mach_absolute_time();
    c->ticksPerFrame = gTicksPerSecond / rate;
    if (old != nullptr)
    {
        c->base = (std::floor (sampleAt (*old, c->anchor) / kPeriod) + 2) * kPeriod;
        c->seed = old->seed + 1;
    }
    gLockNow = {};
    publish (c);
}
// El rellotge de la targeta mestra (vegeu Lock). Un salt d'offset (o una altra targeta) és una línia de temps nova
bool follow (const Lock& l)
{
    const Float64 nominal = gTicksPerSecond / gRate;
    if (l.uid.empty()) { if (! gLockNow.uid.empty()) setClock (gRate); return true; }
    if (l.host <= 0 || std::abs (l.ticksPerFrame / nominal - 1.0) > 0.01) return false;     // (una deriva de més de l'1%: no)
    const Clock* old = gClock.load (std::memory_order_acquire);
    auto* c = new Clock;
    c->anchor = (UInt64) l.host;
    c->base = l.sample + l.offset;
    c->ticksPerFrame = l.ticksPerFrame;
    c->seed = old == nullptr ? 1 : (l.uid != gLockNow.uid || l.offset != gLockNow.offset ? old->seed + 1 : old->seed);
    gLockNow = l;
    publish (c);
    return true;
}

// ---- Els programes (gLock) ---------------------------------------------------------------------------------------

template <typename F> void eachClient (F f)
{
    for (auto& s : gClients) if (Client* c = s.load (std::memory_order_acquire)) f (*c);
}
// El programa d'un client nou: el del mateix procés, si ja hi és; si no, el bundle de l'app (o el nom del procés). Si
// un altre procés ja el fa servir (dues còpies de l'app), "... #2", "... #3"...
std::string programFor (const AudioServerPlugInClientInfo& info)
{
    std::string same;
    eachClient ([&] (const Client& c) { if (c.pid == info.mProcessID) same = c.programId; });
    if (! same.empty()) return same;
    std::string base = cf::string (info.mBundleID);
    if (base.empty())
    {
        char name[2 * MAXCOMLEN + 1] = {};
        if (proc_name (info.mProcessID, name, sizeof (name)) > 0) base = name;
    }
    if (base.empty()) base = "pid " + std::to_string (info.mProcessID);
    auto taken = [] (const std::string& id) {
        bool t = false;
        eachClient ([&] (const Client& c) { t = t || c.programId == id; });
        return t;
    };
    std::string id = base;
    for (int k = 2; taken (id); ++k) id = base + " #" + std::to_string (k);
    return id;
}
// Si un programa encara fa falta: té clients, rutes o nom (o és una targeta de la xarxa)
bool needed (int p, const Config& c)
{
    const std::string& id = gProgram[p];
    bool live = false;
    eachClient ([&] (const Client& x) { live = live || x.program == p; });
    if (live || ! c.nameOf (id).empty() || (isCard (id) && c.card (cardUid (id)) != nullptr)) return true;
    return std::any_of (c.routes.begin(), c.routes.end(), [&] (const Route& r) { return r.tx == id; });
}
// El número d'un programa (el fa nou si cal; si no n'hi ha cap de lliure, en recupera un que ja no fa falta). -1: cap
int programIndex (const std::string& id, const Config& c)
{
    int free = -1;
    for (int p = 0; p < kMaxPrograms; ++p)
    {
        if (gProgram[p] == id) return p;
        if (free < 0 && gProgram[p].empty()) free = p;
    }
    for (int p = 0; p < kMaxPrograms && free < 0; ++p) if (! needed (p, c)) free = p;
    if (free >= 0) gProgram[free] = id;
    return free;
}
// La font d'una destinació: el programa (més 1, perquè 0 vol dir cap) i el canal
uint32_t routeCode (int program, int ch) { return ((uint32_t) (program + 1) << 8) | (uint32_t) ch; }

// On comencen, al dispositiu amagat, les entrades i les sortides de cada targeta (en l'ordre de la configuració)
struct Bases { std::vector<int> in, out; };
Bases bases (const Config& c)
{
    Bases b;
    int i = 0, o = 0;
    for (const auto& k : c.cards) { b.in.push_back (i); b.out.push_back (o); i += k.inputs; o += k.outputs; }
    return b;
}
// L'índex d'una destinació a gRoute (-1: no hi és)
int destIndex (const Config& c, const Bases& b, const std::string& rx, int in)
{
    if (rx.empty()) return in;
    if (! isCard (rx))
    {
        for (const auto& d : gOwn) if (d.program == rx) return kOwnBase + d.slot * kChannels + in;
        return -1;
    }
    for (size_t k = 0; k < c.cards.size(); ++k) if (cardId (c.cards[k].uid) == rx) return kInputs + b.out[k] + in;
    return -1;
}

// ---- El fil d'E/S (sense bloquejar) --------------------------------------------------------------------------

// El lloc d'un dispositiu propi (-1: no ho és)
int slotOf (AudioObjectID id)
{
    if (id < kFirstOwnId) return -1;
    for (int s = 0; s < kMaxDevices; ++s) if (gOwnId[s].load (std::memory_order_acquire) == id) return s;
    return -1;
}
bool isDevice (AudioObjectID id) { return id == kDevice || id == kCardDevice || slotOf (id) >= 0; }
// L'E/S engegada d'un dispositiu (StartIO - StopIO)
std::atomic<int>& ioOf (AudioObjectID id)
{
    static std::atomic<int> none { 0 };
    if (id == kDevice) return gIo;
    if (id == kCardDevice) return gCardIo;
    const int s = slotOf (id);
    return s >= 0 ? gOwnIo[s] : none;
}
Client* findClient (AudioObjectID device, UInt32 id)
{
    for (auto& s : gClients)
        if (Client* c = s.load (std::memory_order_acquire); c != nullptr && c->id == id && c->device == device) return c;
    return nullptr;
}
// Les destinacions [first, first + count) (les entrades de CLM, o les sortides de les targetes): cada una, de la seva
// font (la suma dels clients d'aquell programa, o la targeta); si no en té, silenci
void fill (Float32* out, int frames, int64_t t0, int first, int count)
{
    const TxRing* rings[kMaxClients + kMaxCards];
    int programs[kMaxClients + kMaxCards];
    int n = 0;
    for (auto& s : gClients) if (const Client* c = s.load (std::memory_order_acquire)) { rings[n] = &c->ring; programs[n++] = c->program; }
    for (auto& s : gCards) if (const CardSource* c = s.load (std::memory_order_acquire)) { rings[n] = &c->ring; programs[n++] = c->program; }
    for (int d = 0; d < count; ++d)
    {
        const uint32_t code = gRoute[first + d].load (std::memory_order_acquire);
        bool any = false;
        if (code != 0)
        {
            const int tp = (int) (code >> 8) - 1, tc = (int) (code & 0xFF);
            for (int k = 0; k < n; ++k)
                if (programs[k] == tp && tc < rings[k]->channels) { rings[k]->read (tc, t0, frames, out + d, count, any); any = true; }
        }
        if (! any) for (int i = 0; i < frames; ++i) out[(size_t) i * (size_t) count + (size_t) d] = 0.0f;
    }
}

// ---- La configuració (gLock) ------------------------------------------------------------------------------------

// El que cal dir a l'amfitrió després d'un canvi (sense gLock)
struct Notes
{
    bool config = false, state = false, service = false, devices = false;
    std::vector<AudioObjectID> reconfigure, renamed;    // (els dispositius: la freqüència; el nom)
    CFDictionaryRef save = nullptr;                 // la configuració per desar

    void send()
    {
        if (gHost == nullptr) { if (save != nullptr) CFRelease (save); save = nullptr; return; }
        if (save != nullptr)
        {
            CFStringRef k = cf::cfstr (kStorageKey);
            gHost->WriteToStorage (gHost, k, save);
            CFRelease (k);
            CFRelease (save);
            save = nullptr;
        }
        for (auto id : reconfigure) gHost->RequestDeviceConfigurationChange (gHost, id, 0, nullptr);
        for (auto id : renamed)
        {
            const AudioObjectPropertyAddress n { kAudioObjectPropertyName, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain };
            gHost->PropertiesChanged (gHost, id, 1, &n);
        }
        std::vector<AudioObjectPropertyAddress> a;
        if (devices)
        {
            a.push_back ({ kAudioPlugInPropertyDeviceList, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain });
            a.push_back ({ kAudioObjectPropertyOwnedObjects, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain });
        }
        if (config) a.push_back ({ kPropConfig, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain });
        if (config || state) a.push_back ({ kPropState, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain });
        if (service) a.push_back ({ kPropService, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain });
        if (! a.empty()) gHost->PropertiesChanged (gHost, kAudioObjectPlugInObject, (UInt32) a.size(), a.data());
    }
};

// Tots els dispositius (els fixos i els propis)
std::vector<AudioObjectID> deviceIds()
{
    std::vector<AudioObjectID> v { kDevice, kCardDevice };
    for (const auto& d : gOwn) v.push_back (d.id);
    return v;
}
// Els dispositius propis: els que ja hi eren es queden (amb el seu ID i el seu lloc; si el programa ha canviat de nom,
// el dispositiu també); els que ja no hi són, fora (i els seus clients); els nous, amb un ID nou i un lloc lliure
void applyDevices (const Config& want, Notes& n)
{
    for (auto it = gOwn.begin(); it != gOwn.end();)
    {
        if (want.hasDevice (it->program)) { ++it; continue; }
        gOwnId[it->slot].store (0, std::memory_order_release);
        gOwnIo[it->slot].store (0);
        for (auto& s : gClients)
            if (Client* c = s.load(); c != nullptr && c->device == it->id)
            {
                s.store (nullptr, std::memory_order_release);
                retire ([c] { delete c; });
                n.state = true;
            }
        os_log (OS_LOG_DEFAULT, "ConsoleLabXarxa: treu el dispositiu %{public}s", it->name.c_str());
        it = gOwn.erase (it);
        n.devices = true;
    }
    for (const auto& p : want.devices)
    {
        const std::string name = want.deviceName (p);
        auto f = std::find_if (gOwn.begin(), gOwn.end(), [&] (const Dev& d) { return d.program == p; });
        if (f != gOwn.end())
        {
            if (f->name != name) { f->name = name; n.renamed.push_back (f->id); }
            continue;
        }
        int slot = -1;
        for (int k = 0; k < kMaxDevices && slot < 0; ++k)
            if (std::none_of (gOwn.begin(), gOwn.end(), [&] (const Dev& d) { return d.slot == k; })) slot = k;
        if (slot < 0) continue;
        Dev d { gNextId, gNextId + 1, gNextId + 2, false, ownDeviceUid (p), name, kChannels, kChannels, slot, p, gWantRate };
        gNextId += 3;
        gOwnIo[slot].store (0);
        gOwnId[slot].store (d.id, std::memory_order_release);
        gOwn.push_back (d);
        os_log (OS_LOG_DEFAULT, "ConsoleLabXarxa: dispositiu %{public}s", name.c_str());
        n.devices = true;
    }
}

// Les targetes com a fonts: les que hi eren i no canvien es queden (amb el seu anell); les altres, noves
void applyCards (const Config& want, const Bases& b)
{
    CardSource* keep[kMaxCards] = {};
    for (size_t k = 0; k < want.cards.size(); ++k)
    {
        const auto& w = want.cards[k];
        CardSource* found = nullptr;
        for (auto& s : gCards)
            if (CardSource* c = s.load(); c != nullptr && c->uid == w.uid && c->base == b.in[k] && c->ring.channels == w.inputs) found = c;
        if (found == nullptr && w.inputs > 0) found = new CardSource (w.uid, programIndex (cardId (w.uid), want), b.in[k], w.inputs);
        keep[k] = found;
    }
    for (auto& s : gCards)
        if (CardSource* c = s.load(); c != nullptr && std::find (std::begin (keep), std::end (keep), c) == std::end (keep))
        {
            s.store (nullptr, std::memory_order_release);
            retire ([c] { delete c; });
        }
    for (int k = 0; k < kMaxCards; ++k)
        if (gCards[k].load() != keep[k]) gCards[k].store (keep[k], std::memory_order_release);
}

// Fa que les rutes i les targetes siguin les de la configuració (al moment). La freqüència, quan l'amfitrió ho permet
// (PerformDeviceConfigurationChange). Les rutes dels programes que no hi caben (més de kMaxPrograms), fora
Notes apply (Config want)
{
    Notes n;
    collect();
    normalize (want);
    applyDevices (want, n);
    const Bases b = bases (want);
    applyCards (want, b);
    uint32_t codes[kDests] = {};
    std::vector<Route> kept;
    for (const auto& r : want.routes)
    {
        const int tp = programIndex (r.tx, want), d = destIndex (want, b, r.rx, r.in);
        if (tp < 0 || d < 0) continue;
        codes[d] = routeCode (tp, r.txCh);
        kept.push_back (r);
    }
    if (kept.size() != want.routes.size())
        os_log (OS_LOG_DEFAULT, "ConsoleLabXarxa: massa programes; %d rutes fora", (int) (want.routes.size() - kept.size()));
    want.routes = kept;
    for (int d = 0; d < kDests; ++d) gRoute[d].store (codes[d], std::memory_order_release);
    if (want.rate != gWantRate) { gWantRate = want.rate; n.reconfigure = deviceIds(); }
    gConfig = want;
    n.config = true;
    n.save = cf::toPlist (gConfig);
    os_log (OS_LOG_DEFAULT, "ConsoleLabXarxa: %d rutes, %d noms, %d targetes, %.0f Hz", (int) gConfig.routes.size(), (int) gConfig.programs.size(),
            (int) gConfig.cards.size(), gConfig.rate);
    return n;
}

State state()
{
    State s;
    s.rate = gRate;
    const UInt64 now = mach_absolute_time(), recent = (UInt64) (0.5 * gTicksPerSecond);
    eachClient ([&] (const Client& c) {
        const UInt64 t = c.lastOut.load (std::memory_order_relaxed);
        s.clients.push_back ({ c.programId, (int) c.pid, t != 0 && now - t < recent, t != 0 });
    });
    s.clock = gLockNow.uid;
    return s;
}

// ---- Les propietats (gLock) -------------------------------------------------------------------------------------

// El valor d'una propietat: bytes (un valor o una llista de valors de mida elem) o un objecte CF (el rep l'amfitrió)
struct Value
{
    bool ok = false;
    std::vector<uint8_t> bytes;
    size_t elem = 0;                                // 0: un sol valor (no es pot retallar)
    CFTypeRef cf = nullptr;

    void release() { if (cf != nullptr) CFRelease (cf); cf = nullptr; }
    UInt32 size() const { return cf != nullptr ? (UInt32) sizeof (CFTypeRef) : (UInt32) bytes.size(); }
};
template <typename T> Value pod (const T& v)
{
    Value r;
    r.ok = true;
    r.bytes.resize (sizeof (T));
    std::memcpy (r.bytes.data(), &v, sizeof (T));
    return r;
}
template <typename T> Value pods (const std::vector<T>& v)
{
    Value r;
    r.ok = true;
    r.elem = sizeof (T);
    r.bytes.resize (v.size() * sizeof (T));
    if (! v.empty()) std::memcpy (r.bytes.data(), v.data(), r.bytes.size());
    return r;
}
Value object (CFTypeRef t) { Value r; r.ok = true; r.cf = t; return r; }
Value text (const std::string& s) { return object (cf::cfstr (s)); }

// La propietat OwnedObjects pot demanar només unes classes (qualifier: una llista d'AudioClassID)
bool wanted (UInt32 qs, const void* q, AudioClassID cls)
{
    if (q == nullptr || qs < sizeof (AudioClassID)) return true;
    const auto* ids = (const AudioClassID*) q;
    for (UInt32 i = 0; i < qs / sizeof (AudioClassID); ++i) if (ids[i] == cls || ids[i] == kAudioObjectClassID) return true;
    return false;
}

// Tots els dispositius (gLock)
template <typename F> void eachDev (F f)
{
    f (gMain);
    f (gCardDev);
    for (const auto& d : gOwn) f (d);
}
Dev* devOf (AudioObjectID id)
{
    if (id == kDevice) return &gMain;
    if (id == kCardDevice) return &gCardDev;
    for (auto& d : gOwn) if (d.id == id) return &d;
    return nullptr;
}

std::vector<AudioObjectID> streamIds (const Dev& d, AudioObjectPropertyScope scope)
{
    std::vector<AudioObjectID> v;
    if (scope != kAudioObjectPropertyScopeOutput) v.push_back (d.in);
    if (scope != kAudioObjectPropertyScopeInput) v.push_back (d.out);
    return v;
}
AudioStreamBasicDescription format (Float64 rate, int ch)
{
    AudioStreamBasicDescription f {};
    f.mSampleRate = rate;
    f.mFormatID = kAudioFormatLinearPCM;
    f.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagsNativeEndian | kAudioFormatFlagIsPacked;
    f.mBytesPerPacket = (UInt32) (4 * ch);
    f.mFramesPerPacket = 1;
    f.mBytesPerFrame = (UInt32) (4 * ch);
    f.mChannelsPerFrame = (UInt32) ch;
    f.mBitsPerChannel = 32;
    return f;
}

Value plugInValue (const AudioObjectPropertyAddress& a, UInt32 qs, const void* q)
{
    const std::vector<AudioObjectID> devices = deviceIds();
    switch (a.mSelector)
    {
        case kAudioObjectPropertyBaseClass:          return pod<AudioClassID> (kAudioObjectClassID);
        case kAudioObjectPropertyClass:              return pod<AudioClassID> (kAudioPlugInClassID);
        case kAudioObjectPropertyOwner:              return pod<AudioObjectID> (kAudioObjectUnknown);
        case kAudioObjectPropertyManufacturer:       return text (kManufacturer);
        case kAudioObjectPropertyOwnedObjects:       return pods (wanted (qs, q, kAudioDeviceClassID) ? devices : std::vector<AudioObjectID>());
        case kAudioPlugInPropertyDeviceList:         return pods (devices);
        case kAudioPlugInPropertyBoxList:            return pods (std::vector<AudioObjectID>());
        case kAudioPlugInPropertyTranslateUIDToBox:  return pod<AudioObjectID> (kAudioObjectUnknown);
        case kAudioPlugInPropertyResourceBundle:     return text ("");
        case kAudioPlugInPropertyTranslateUIDToDevice:
        {
            AudioObjectID id = kAudioObjectUnknown;
            if (q != nullptr && qs >= sizeof (CFStringRef))
            {
                const std::string uid = cf::string (*(const CFStringRef*) q);
                eachDev ([&] (const Dev& d) { if (d.uid == uid) id = d.id; });
            }
            return pod (id);
        }
        case kAudioObjectPropertyCustomPropertyInfoList:
        {
            std::vector<AudioServerPlugInCustomPropertyInfo> v;
            for (UInt32 p : { kPropConfig, kPropState, kPropClock, kPropService })
                v.push_back ({ p, kAudioServerPlugInCustomPropertyDataTypeCFPropertyList, kAudioServerPlugInCustomPropertyDataTypeNone });
            return pods (v);
        }
        case kPropConfig:                            return object (cf::toPlist (gConfig));
        case kPropState:                             return object (cf::toPlist (state()));
        case kPropClock:                             return object (cf::toPlist (gLockNow));
        case kPropService:                           return object (cf::toPlist (gService));
        default:                                     return {};
    }
}

Value deviceValue (const Dev& d, const AudioObjectPropertyAddress& a, UInt32 qs, const void* q)
{
    switch (a.mSelector)
    {
        case kAudioObjectPropertyBaseClass:                     return pod<AudioClassID> (kAudioObjectClassID);
        case kAudioObjectPropertyClass:                         return pod<AudioClassID> (kAudioDeviceClassID);
        case kAudioObjectPropertyOwner:                         return pod<AudioObjectID> (kAudioObjectPlugInObject);
        case kAudioObjectPropertyName:                          return text (d.name);
        case kAudioObjectPropertyManufacturer:                  return text (kManufacturer);
        case kAudioObjectPropertyOwnedObjects:                  return pods (wanted (qs, q, kAudioStreamClassID) ? streamIds (d, a.mScope) : std::vector<AudioObjectID>());
        case kAudioDevicePropertyDeviceUID:                     return text (d.uid);
        case kAudioDevicePropertyModelUID:                      return text (kModelUid);
        case kAudioDevicePropertyTransportType:                 return pod<UInt32> (kAudioDeviceTransportTypeVirtual);
        case kAudioDevicePropertyRelatedDevices:                return pods (std::vector<AudioObjectID> { d.id });
        case kAudioDevicePropertyClockDomain:                   return pod<UInt32> (kClockDomain);
        case kAudioDevicePropertyDeviceIsAlive:                 return pod<UInt32> (1);
        case kAudioDevicePropertyDeviceIsRunning:              return pod<UInt32> (ioOf (d.id).load() > 0 ? 1 : 0);
        case kAudioDevicePropertyDeviceCanBeDefaultDevice:      return pod<UInt32> (d.hidden ? 0 : 1);
        case kAudioDevicePropertyDeviceCanBeDefaultSystemDevice:return pod<UInt32> (0);
        case kAudioDevicePropertyLatency:                       return pod<UInt32> (0);
        case kAudioDevicePropertyStreams:                       return pods (streamIds (d, a.mScope));
        case kAudioObjectPropertyControlList:                   return pods (std::vector<AudioObjectID>());
        case kAudioDevicePropertySafetyOffset:                  return pod<UInt32> (0);
        case kAudioDevicePropertyNominalSampleRate:             return pod<Float64> (d.rate);
        case kAudioDevicePropertyAvailableNominalSampleRates:
        {
            std::vector<AudioValueRange> v;
            for (double r : kRates) v.push_back ({ r, r });
            return pods (v);
        }
        case kAudioDevicePropertyIsHidden:                      return pod<UInt32> (d.hidden ? 1 : 0);
        case kAudioDevicePropertyPreferredChannelsForStereo:    return pods (std::vector<UInt32> { 1, 2 });
        case kAudioDevicePropertyZeroTimeStampPeriod:           return pod<UInt32> (kPeriod);
        case kAudioDevicePropertyClockIsStable:                 return pod<UInt32> (1);
        case kAudioDevicePropertyConfigurationApplication:      return text (kManagerBundleId);
        default:                                                return {};
    }
}

Value streamValue (const Dev& d, bool input, const AudioObjectPropertyAddress& a)
{
    const int ch = input ? d.inputs : d.outputs;
    switch (a.mSelector)
    {
        case kAudioObjectPropertyBaseClass:             return pod<AudioClassID> (kAudioObjectClassID);
        case kAudioObjectPropertyClass:                 return pod<AudioClassID> (kAudioStreamClassID);
        case kAudioObjectPropertyOwner:                 return pod<AudioObjectID> (d.id);
        case kAudioObjectPropertyOwnedObjects:          return pods (std::vector<AudioObjectID>());
        case kAudioStreamPropertyIsActive:              return pod<UInt32> (d.id != kDevice || (input ? gInActive : gOutActive).load() ? 1 : 0);
        case kAudioStreamPropertyDirection:             return pod<UInt32> (input ? 1 : 0);
        case kAudioStreamPropertyTerminalType:          return pod<UInt32> (kAudioStreamTerminalTypeLine);
        case kAudioStreamPropertyStartingChannel:       return pod<UInt32> (1);
        case kAudioStreamPropertyLatency:               return pod<UInt32> (0);
        case kAudioStreamPropertyVirtualFormat:
        case kAudioStreamPropertyPhysicalFormat:        return pod (format (d.rate, ch));
        case kAudioStreamPropertyAvailableVirtualFormats:
        case kAudioStreamPropertyAvailablePhysicalFormats:
        {
            std::vector<AudioStreamRangedDescription> v;
            for (double r : kRates) v.push_back ({ format (r, ch), { r, r } });
            return pods (v);
        }
        default:                                        return {};
    }
}

// Què és cada objecte: el driver, un dispositiu o un stream (d'entrada o de sortida)
enum class Kind { None, PlugIn, Device, InStream, OutStream };
Kind kind (AudioObjectID id, const Dev** dev = nullptr)
{
    if (id == kAudioObjectPlugInObject) return Kind::PlugIn;
    Kind k = Kind::None;
    eachDev ([&] (const Dev& d) {
        if (k != Kind::None) return;
        k = id == d.id ? Kind::Device : id == d.in ? Kind::InStream : id == d.out ? Kind::OutStream : Kind::None;
        if (k != Kind::None && dev != nullptr) *dev = &d;
    });
    return k;
}

Value value (AudioObjectID id, const AudioObjectPropertyAddress* a, UInt32 qs, const void* q)
{
    if (a == nullptr) return {};
    const Dev* d = nullptr;
    switch (kind (id, &d))
    {
        case Kind::PlugIn:    return plugInValue (*a, qs, q);
        case Kind::Device:    return deviceValue (*d, *a, qs, q);
        case Kind::InStream:  return streamValue (*d, true, *a);
        case Kind::OutStream: return streamValue (*d, false, *a);
        case Kind::None:      return {};
    }
    return {};
}

bool settable (AudioObjectID id, AudioObjectPropertySelector s)
{
    switch (kind (id))
    {
        case Kind::PlugIn:    return s == kPropConfig || s == kPropClock || s == kPropService;
        case Kind::Device:    return s == kAudioDevicePropertyNominalSampleRate;
        case Kind::InStream:
        case Kind::OutStream: return s == kAudioStreamPropertyIsActive || s == kAudioStreamPropertyVirtualFormat || s == kAudioStreamPropertyPhysicalFormat;
        case Kind::None:      return false;
    }
    return false;
}

// ---- L'interfície del driver ------------------------------------------------------------------------------------

HRESULT QueryInterface (void* driver, REFIID uuid, LPVOID* out);
ULONG AddRef (void*) { return ++gRefs; }
ULONG Release (void*)
{
    UInt32 r = gRefs.load();
    while (r > 0 && ! gRefs.compare_exchange_weak (r, r - 1)) {}
    return r > 0 ? r - 1 : 0;
}

OSStatus Initialize (AudioServerPlugInDriverRef, AudioServerPlugInHostRef host)
{
    std::lock_guard<std::mutex> l (gLock);
    gHost = host;
    mach_timebase_info_data_t tb {};
    mach_timebase_info (&tb);
    gTicksPerSecond = 1.0e9 * (Float64) tb.denom / (Float64) tb.numer;
    Config c;
    if (host != nullptr)
    {
        CFStringRef k = cf::cfstr (kStorageKey);
        CFPropertyListRef p = nullptr;
        if (host->CopyFromStorage (host, k, &p) == noErr && p != nullptr) { cf::fromPlist (p, c); CFRelease (p); }
        CFRelease (k);
        CFStringRef old = cf::cfstr (kOldStorageKey);
        host->DeleteFromStorage (host, old);
        CFRelease (old);
    }
    normalize (c);
    gRate = gWantRate = gMain.rate = gCardDev.rate = c.rate;
    setClock (c.rate);
    Notes n = apply (c);                            // (no cal dir res a l'amfitrió: encara no ha preguntat)
    if (n.save != nullptr) CFRelease (n.save);
    return noErr;
}

OSStatus CreateDevice (AudioServerPlugInDriverRef, CFDictionaryRef, const AudioServerPlugInClientInfo*, AudioObjectID*) { return kAudioHardwareUnsupportedOperationError; }
OSStatus DestroyDevice (AudioServerPlugInDriverRef, AudioObjectID) { return kAudioHardwareUnsupportedOperationError; }

// Un procés obre CLM: el seu programa i el seu anell (aquí, fora del fil d'E/S). El dispositiu amagat només el compta
OSStatus AddDeviceClient (AudioServerPlugInDriverRef, AudioObjectID id, const AudioServerPlugInClientInfo* info)
{
    if (! isDevice (id)) return kAudioHardwareBadObjectError;
    if (info == nullptr) return noErr;
    Notes n;
    {
        std::lock_guard<std::mutex> l (gLock);
        collect();
        if (id == kCardDevice) { ++gCardClients; return noErr; }
        if (findClient (id, info->mClientID) != nullptr) return noErr;
        int slot = -1;
        for (int s = 0; s < kMaxClients && slot < 0; ++s) if (gClients[s].load() == nullptr) slot = s;
        if (slot < 0) { os_log (OS_LOG_DEFAULT, "ConsoleLabXarxa: massa clients (pid %d, sense xarxa)", info->mProcessID); return noErr; }
        auto* c = new Client;
        c->device = id;
        c->id = info->mClientID;
        c->pid = info->mProcessID;
        c->programId = programFor (*info);
        c->program = programIndex (c->programId, gConfig);
        gClients[slot].store (c, std::memory_order_release);
        os_log (OS_LOG_DEFAULT, "ConsoleLabXarxa: obre CLM %{public}s (pid %d)", c->programId.c_str(), c->pid);
        n.state = true;
    }
    n.send();
    return noErr;
}
OSStatus RemoveDeviceClient (AudioServerPlugInDriverRef, AudioObjectID id, const AudioServerPlugInClientInfo* info)
{
    if (! isDevice (id)) return kAudioHardwareBadObjectError;
    if (info == nullptr) return noErr;
    Notes n;
    {
        std::lock_guard<std::mutex> l (gLock);
        collect();
        if (id == kCardDevice) { gCardClients = std::max (0, gCardClients - 1); return noErr; }
        for (auto& s : gClients)
            if (Client* c = s.load(); c != nullptr && c->id == info->mClientID && c->device == id)
            {
                s.store (nullptr, std::memory_order_release);
                retire ([c] { delete c; });
                n.state = true;
            }
    }
    n.send();
    return noErr;
}

OSStatus PerformDeviceConfigurationChange (AudioServerPlugInDriverRef, AudioObjectID id, UInt64, void*)
{
    std::lock_guard<std::mutex> l (gLock);
    Dev* d = devOf (id);
    if (d == nullptr) return kAudioHardwareBadObjectError;
    collect();
    d->rate = gWantRate;                            // (aquest; els altres, quan l'amfitrió els hi arribi)
    if (gRate != gWantRate) { gRate = gWantRate; setClock (gRate); }     // (el rellotge, amb el primer; el servei hi tornarà a enganxar la mestra)
    return noErr;
}
OSStatus AbortDeviceConfigurationChange (AudioServerPlugInDriverRef, AudioObjectID, UInt64, void*) { return noErr; }

OSStatus missing (AudioObjectID id) { return kind (id) == Kind::None ? kAudioHardwareBadObjectError : kAudioHardwareUnknownPropertyError; }

Boolean HasProperty (AudioServerPlugInDriverRef, AudioObjectID id, pid_t, const AudioObjectPropertyAddress* a)
{
    std::lock_guard<std::mutex> l (gLock);
    Value v = value (id, a, 0, nullptr);
    v.release();
    return v.ok;
}
OSStatus IsPropertySettable (AudioServerPlugInDriverRef, AudioObjectID id, pid_t, const AudioObjectPropertyAddress* a, Boolean* out)
{
    std::lock_guard<std::mutex> l (gLock);
    Value v = value (id, a, 0, nullptr);
    v.release();
    if (! v.ok) return missing (id);
    if (out != nullptr) *out = settable (id, a->mSelector);
    return noErr;
}
OSStatus GetPropertyDataSize (AudioServerPlugInDriverRef, AudioObjectID id, pid_t, const AudioObjectPropertyAddress* a, UInt32 qs, const void* q, UInt32* out)
{
    std::lock_guard<std::mutex> l (gLock);
    Value v = value (id, a, qs, q);
    if (! v.ok) return missing (id);
    if (out != nullptr) *out = v.size();
    v.release();
    return noErr;
}
OSStatus GetPropertyData (AudioServerPlugInDriverRef, AudioObjectID id, pid_t, const AudioObjectPropertyAddress* a, UInt32 qs, const void* q,
                          UInt32 inSize, UInt32* outSize, void* out)
{
    std::lock_guard<std::mutex> l (gLock);
    Value v = value (id, a, qs, q);
    if (! v.ok) return missing (id);
    if (out == nullptr || outSize == nullptr) { v.release(); return kAudioHardwareIllegalOperationError; }
    if (v.cf != nullptr)
    {
        if (inSize < sizeof (CFTypeRef)) { v.release(); return kAudioHardwareBadPropertySizeError; }
        std::memcpy (out, &v.cf, sizeof (CFTypeRef));          // (ara és de l'amfitrió)
        *outSize = sizeof (CFTypeRef);
        return noErr;
    }
    size_t n = v.bytes.size();
    if (inSize < n)
    {
        if (v.elem == 0) return kAudioHardwareBadPropertySizeError;
        n = (inSize / v.elem) * v.elem;                       // (una llista: els que hi caben)
    }
    if (n > 0) std::memcpy (out, v.bytes.data(), n);
    *outSize = (UInt32) n;
    return noErr;
}

OSStatus SetPropertyData (AudioServerPlugInDriverRef, AudioObjectID id, pid_t, const AudioObjectPropertyAddress* a, UInt32, const void*,
                          UInt32 inSize, const void* in)
{
    if (a == nullptr || in == nullptr) return kAudioHardwareIllegalOperationError;
    Notes n;
    {
        std::lock_guard<std::mutex> l (gLock);
        auto setRate = [&] (Float64 r) -> OSStatus {
            if (! rateOk (r)) return kAudioDeviceUnsupportedFormatError;
            if (r != gWantRate) { Config c = gConfig; c.rate = r; n = apply (c); }
            return noErr;
        };
        const Dev* d = nullptr;
        const Kind k = kind (id, &d);
        switch (k)
        {
            case Kind::None: return kAudioHardwareBadObjectError;
            case Kind::PlugIn:
            {
                if (inSize < sizeof (CFPropertyListRef)) return kAudioHardwareBadPropertySizeError;
                const auto p = *(const CFPropertyListRef*) in;
                if (a->mSelector == kPropConfig)
                {
                    Config c;
                    if (! cf::fromPlist (p, c)) return kAudioHardwareIllegalOperationError;
                    n = apply (c);
                }
                else if (a->mSelector == kPropClock)
                {
                    Lock lk;
                    collect();
                    const std::string before = gLockNow.uid;
                    if (! cf::fromPlist (p, lk) || ! follow (lk)) return kAudioHardwareIllegalOperationError;
                    n.state = gLockNow.uid != before;
                }
                else if (a->mSelector == kPropService)
                {
                    if (! cf::fromPlist (p, gService)) return kAudioHardwareIllegalOperationError;
                    n.service = true;
                }
                else return kAudioHardwareUnknownPropertyError;
                break;
            }
            case Kind::Device:
            {
                if (a->mSelector != kAudioDevicePropertyNominalSampleRate) return kAudioHardwareUnknownPropertyError;
                if (inSize < sizeof (Float64)) return kAudioHardwareBadPropertySizeError;
                if (const OSStatus st = setRate (*(const Float64*) in); st != noErr) return st;
                break;
            }
            case Kind::InStream:
            case Kind::OutStream:
            {
                const bool input = k == Kind::InStream;
                if (a->mSelector == kAudioStreamPropertyIsActive)
                {
                    if (inSize < sizeof (UInt32)) return kAudioHardwareBadPropertySizeError;
                    if (d->id == kDevice) (input ? gInActive : gOutActive).store (*(const UInt32*) in != 0);
                    break;
                }
                if (a->mSelector != kAudioStreamPropertyVirtualFormat && a->mSelector != kAudioStreamPropertyPhysicalFormat) return kAudioHardwareUnknownPropertyError;
                if (inSize < sizeof (AudioStreamBasicDescription)) return kAudioHardwareBadPropertySizeError;
                const auto& f = *(const AudioStreamBasicDescription*) in;
                if (f.mFormatID != kAudioFormatLinearPCM || (f.mFormatFlags & kAudioFormatFlagIsFloat) == 0 || f.mBitsPerChannel != 32
                    || f.mChannelsPerFrame != (UInt32) (input ? d->inputs : d->outputs)) return kAudioDeviceUnsupportedFormatError;
                if (const OSStatus st = setRate (f.mSampleRate); st != noErr) return st;
                break;
            }
        }
    }
    n.send();
    return noErr;
}

OSStatus StartIO (AudioServerPlugInDriverRef, AudioObjectID id, UInt32)
{
    if (! isDevice (id)) return kAudioHardwareBadObjectError;
    ++ioOf (id);
    return noErr;
}
OSStatus StopIO (AudioServerPlugInDriverRef, AudioObjectID id, UInt32)
{
    if (! isDevice (id)) return kAudioHardwareBadObjectError;
    auto& io = ioOf (id);
    int v = io.load();
    while (v > 0 && ! io.compare_exchange_weak (v, v - 1)) {}
    return noErr;
}

// L'última marca de la línia de temps (a un múltiple de kPeriod mostres) abans d'ara. La mateixa per als dos dispositius
OSStatus GetZeroTimeStamp (AudioServerPlugInDriverRef, AudioObjectID id, UInt32, Float64* sampleTime, UInt64* hostTime, UInt64* seed)
{
    const Clock* c = gClock.load (std::memory_order_acquire);
    if (c == nullptr || ! isDevice (id)) return kAudioHardwareBadObjectError;
    const Float64 zero = std::floor (sampleAt (*c, mach_absolute_time()) / kPeriod) * kPeriod;
    *sampleTime = zero;
    *hostTime = (UInt64) std::llround ((Float64) c->anchor + (zero - c->base) * c->ticksPerFrame);
    *seed = c->seed;
    return noErr;
}

// Les entrades: ReadInput (una per a tots). Les sortides: ProcessOutput (el que treu cada client, abans de la barreja).
// WriteMix (la barreja): res
OSStatus WillDoIOOperation (AudioServerPlugInDriverRef, AudioObjectID, UInt32, UInt32 op, Boolean* willDo, Boolean* inPlace)
{
    if (willDo != nullptr)
        *willDo = op == kAudioServerPlugInIOOperationReadInput || op == kAudioServerPlugInIOOperationProcessOutput
               || op == kAudioServerPlugInIOOperationWriteMix;
    if (inPlace != nullptr) *inPlace = true;
    return noErr;
}
OSStatus BeginIOOperation (AudioServerPlugInDriverRef, AudioObjectID, UInt32, UInt32, UInt32, const AudioServerPlugInIOCycleInfo*) { return noErr; }
OSStatus EndIOOperation (AudioServerPlugInDriverRef, AudioObjectID, UInt32, UInt32, UInt32, const AudioServerPlugInIOCycleInfo*) { return noErr; }

OSStatus DoIOOperation (AudioServerPlugInDriverRef, AudioObjectID id, AudioObjectID stream, UInt32 client, UInt32 op, UInt32 frames,
                        const AudioServerPlugInIOCycleInfo* cycle, void* main, void*)
{
    if (! isDevice (id)) return kAudioHardwareBadObjectError;
    if (main == nullptr || cycle == nullptr) return noErr;
    const auto tIn = (int64_t) std::llround (cycle->mInputTime.mSampleTime), tOut = (int64_t) std::llround (cycle->mOutputTime.mSampleTime);
    const int slot = slotOf (id);                   // (un dispositiu propi: les seves entrades, i les sortides com les de CLM)
    if (op == kAudioServerPlugInIOOperationReadInput)
    {
        if (stream == kInStream) fill ((Float32*) main, (int) frames, tIn, 0, kInputs);
        else if (stream == kCardInStream) fill ((Float32*) main, (int) frames, tIn, kInputs, kCardChannels);
        else if (slot >= 0 && stream == id + 1) fill ((Float32*) main, (int) frames, tIn, kOwnBase + slot * kChannels, kChannels);
    }
    else if (op == kAudioServerPlugInIOOperationProcessOutput)
    {
        if (stream == kOutStream || (slot >= 0 && stream == id + 2))
        {
            if (Client* c = findClient (id, client))
            {
                c->ring.write (tOut, (int) frames, (const Float32*) main, kChannels);
                c->lastOut.store (mach_absolute_time(), std::memory_order_relaxed);
            }
        }
        else if (stream == kCardOutStream)
            for (auto& s : gCards)
                if (CardSource* c = s.load (std::memory_order_acquire))
                    c->ring.write (tOut, (int) frames, (const Float32*) main + c->base, kCardChannels);
    }
    return noErr;
}

AudioServerPlugInDriverInterface gInterface = {
    nullptr, QueryInterface, AddRef, Release,
    Initialize, CreateDevice, DestroyDevice, AddDeviceClient, RemoveDeviceClient,
    PerformDeviceConfigurationChange, AbortDeviceConfigurationChange,
    HasProperty, IsPropertySettable, GetPropertyDataSize, GetPropertyData, SetPropertyData,
    StartIO, StopIO, GetZeroTimeStamp, WillDoIOOperation, BeginIOOperation, DoIOOperation, EndIOOperation
};
AudioServerPlugInDriverInterface* gInterfacePtr = &gInterface;
AudioServerPlugInDriverRef gDriverRef = &gInterfacePtr;

HRESULT QueryInterface (void* driver, REFIID uuid, LPVOID* out)
{
    if (driver != gDriverRef || out == nullptr) return kAudioHardwareBadObjectError;
    CFUUIDRef req = CFUUIDCreateFromUUIDBytes (kCFAllocatorDefault, uuid);
    const bool ok = req != nullptr && (CFEqual (req, IUnknownUUID) || CFEqual (req, kAudioServerPlugInDriverInterfaceUUID));
    if (req != nullptr) CFRelease (req);
    if (! ok) { *out = nullptr; return E_NOINTERFACE; }
    ++gRefs;
    *out = gDriverRef;
    return S_OK;
}

} // namespace

// La fàbrica (Info.plist: CFPlugInFactories)
extern "C" __attribute__ ((visibility ("default"))) void* ConsoleLabXarxa_Create (CFAllocatorRef, CFUUIDRef type)
{
    return CFEqual (type, kAudioServerPlugInTypeUUID) ? gDriverRef : nullptr;
}

#if XARXA_TESTS
// Proves: com si el coreaudiod tornés a carregar el driver (amb el mateix magatzem; els clients han de tornar a obrir)
extern "C" void ConsoleLabXarxa_ResetForTests()
{
    {
        std::lock_guard<std::mutex> l (gLock);
        for (auto& s : gClients) delete s.exchange (nullptr);
        for (auto& s : gCards) delete s.exchange (nullptr);
        for (auto& p : gProgram) p.clear();
        for (auto& d : gOwnId) d.store (0);
        gOwn.clear();
        collect (true);
        delete gClock.exchange (nullptr);
        gConfig = {};
        gLockNow = {};
        gService = {};
        gCardClients = 0;
    }
    Initialize (gDriverRef, gHost);
}
#endif
