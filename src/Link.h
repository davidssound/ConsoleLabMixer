// Link.h - La connexió entre el motor (Console Lab Mixer Motor) i els controls (Console Lab Mixer): TCP a la xarxa
// local (també al mateix Mac), i el motor s'anuncia per UDP perquè els controls el trobin sols.
//
// Cada missatge és un bloc (InterprocessConnection, amb kMagic al davant). El primer byte diu què és:
//   'J'  un objecte JSON: { "t": "...", ... }  (vegeu el protocol a MotorServer.h i ControlSession.h)
//   'M'  els mesuradors (binari: vegeu Meters a MotorServer.h)
//   'R'  l'espectre de l'RTA (binari)
//   'V'  una imatge de la finestra d'un plugin (binari: PluginView.h)
//   'A'  el so del monitor d'un control, si l'UDP no hi arriba (binari: vegeu audioBlock; normalment va per UDP)
//
// Pipe: una connexió. Enviar no espera mai: els blocs van a una cua que buida un fil seu (si la xarxa va lenta, un
// bloc de mesuradors substitueix el que encara no havia sortit). El so ('A') passa al davant de la resta (darrere del
// so que ja hi era) i, si se n'acumula massa, el més vell es llença. El que arriba va a una altra cua, que l'amo buida al
// fil de missatges (onReceive avisa que n'hi ha; waitNext espera, per a les crides que volen resposta).
#pragma once
#include <juce_events/juce_events.h>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <vector>
#include "mixer/Sync.h"
#if ! JUCE_WINDOWS
 #include <cerrno>
 #include <cstring>
 #include <fcntl.h>
 #include <netdb.h>
 #include <poll.h>
 #include <sys/socket.h>
 #include <unistd.h>
#endif

#if JUCE_WINDOWS
std::vector<std::string> winAdreces (bool all);         // (WinAdreces.cpp)
std::string winNomXarxa();
#elif JUCE_MAC
std::string macNomXarxa();                              // (Natiu.mm)
#endif

namespace clink {

inline constexpr int kPort = 52710;                 // TCP: el motor escolta aquí
inline constexpr int kDiscoveryPort = 52711;        // UDP: l'anunci del motor (juce::NetworkServiceDiscovery)
inline constexpr const char* kService = "consolelab.mixer.motor";
inline constexpr juce::uint32 kMagic = 0x434c4d31; // "CLM1"
inline constexpr int kProto = 2;                    // la versió del protocol (el motor no accepta controls d'una altra)

enum : char { Json = 'J', MetersMsg = 'M', RtaMsg = 'R', ViewMsg = 'V', AudioMsg = 'A' };

inline juce::MemoryBlock pack (const wing::JValue& v)
{
    std::string s;
    s.reserve (256);
    s += Json;
    mixer::sync::write (v, s);
    return juce::MemoryBlock (s.data(), s.size());
}
// Un missatge JSON: { "t": tipus, ...camps }
inline wing::JValue msg (const char* type)
{
    wing::JValue o = mixer::sync::object();
    o.members.emplace_back ("t", mixer::sync::text (type));
    return o;
}
inline void put (wing::JValue& o, const char* key, wing::JValue v) { o.members.emplace_back (key, std::move (v)); }
inline bool unpack (const juce::MemoryBlock& b, wing::JValue& v)
{
    if (b.getSize() < 2 || static_cast<const char*> (b.getData())[0] != Json) return false;
    return mixer::sync::read (std::string (static_cast<const char*> (b.getData()) + 1, b.getSize() - 1), v);
}
inline std::string typeOf (const wing::JValue& v) { const wing::JValue* t = v.child ("t"); return t != nullptr ? t->str() : std::string(); }

// ---- Les adreces d'aquest ordinador -------------------------------------------------------------------------------
// Les IPv4 per on el troben els controls (sense 127.0.0.1). all: totes les connectades (per saber si una adreça és
// d'aquí); si no, les que es mostren (a Windows, si n'hi ha de targetes de xarxa de debò, només aquestes). JUCE, a
// Windows, hi barreja les de multidifusió (224.0.0.1, 239.255.255.250...) i les que no estan connectades: WinAdreces.cpp.
inline juce::StringArray ownAddresses (bool all = false)
{
    juce::StringArray ips;
   #if JUCE_WINDOWS
    for (const auto& s : winAdreces (all)) ips.addIfNotAlreadyThere (juce::String (s));
   #else
    juce::ignoreUnused (all);
    for (const auto& a : juce::IPAddress::getAllAddresses())
        if (! a.isIPv6 && ! a.isNull() && a.address[0] != 127 && a.address[0] < 224) ips.addIfNotAlreadyThere (a.toString());
   #endif
    return ips;
}
// El nom d'aquest ordinador a la xarxa local (mDNS): "Nom.local" (buit: no en té). El Mac l'anuncia sempre (Bonjour: el
// "nom local" de Compartir); Windows 10 i 11, el servei Client DNS (el nom de l'equip), si la xarxa no és pública o el
// tallafoc deixa passar "mDNS (UDP-In)". Els controls s'hi poden connectar pel nom ("Una adreça...").
inline juce::String networkName()
{
   #if JUCE_WINDOWS
    const juce::String n = juce::String::fromUTF8 (winNomXarxa().c_str());
   #elif JUCE_MAC
    const juce::String n = juce::String::fromUTF8 (macNomXarxa().c_str());
   #else
    const juce::String n = juce::SystemStats::getComputerName();
   #endif
    return n.isEmpty() ? juce::String() : n + ".local";
}
// Una adreça (IP o nom) d'aquest mateix ordinador
inline bool isOwnAddress (const juce::String& ip)
{
    if (ip == "127.0.0.1" || ip == "::1" || ip.equalsIgnoreCase ("localhost")) return true;
    if (ip.endsWithIgnoreCase (".local")) return ip.equalsIgnoreCase (networkName());
    return ownAddresses (true).contains (ip);
}

// Per què no es pot connectar a host:port (després que connectar hagi fallat; en un altre fil: pot trigar fins a ms).
// Buit: no se sap (a Windows, encara no ho mira). Al Mac, "no s'hi arriba" a una adreça de la xarxa local sol ser el
// permís de Xarxa local de l'app (el macOS no la deixa sortir: ni hi intenta connectar)
inline juce::String whyNoConnect (const juce::String& host, int port, int ms = 1500)
{
    auto u = [] (const char* s) { return juce::String::fromUTF8 (s); };
   #if JUCE_WINDOWS
    juce::ignoreUnused (host, port, ms, u);
    return {};
   #else
    addrinfo hints {}, *res = nullptr;
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo (host.toRawUTF8(), juce::String (port).toRawUTF8(), &hints, &res) != 0 || res == nullptr)
        return u ("No trobo l'ordinador ") + host + u (" a la xarxa (el nom no es resol)");
    int err = ETIMEDOUT;
    for (auto* a = res; a != nullptr; a = a->ai_next)
    {
        const int fd = ::socket (a->ai_family, a->ai_socktype, a->ai_protocol);
        if (fd < 0) { err = errno; continue; }
        ::fcntl (fd, F_SETFL, ::fcntl (fd, F_GETFL, 0) | O_NONBLOCK);
        if (::connect (fd, a->ai_addr, a->ai_addrlen) == 0) err = 0;
        else if (errno == EINPROGRESS)
        {
            pollfd p { fd, POLLOUT, 0 };
            if (::poll (&p, 1, ms) > 0) { int e = 0; socklen_t l = sizeof (e); ::getsockopt (fd, SOL_SOCKET, SO_ERROR, &e, &l); err = e; }
            else err = ETIMEDOUT;
        }
        else err = errno;
        ::close (fd);
        if (err == 0) break;
    }
    freeaddrinfo (res);
    const juce::String where = host + ":" + juce::String (port);
    switch (err)
    {
        case 0:            return {};                             // (ara sí: ja ho tornarà a provar)
        case ECONNREFUSED: return u ("L'ordinador ") + host + u (" hi és, però no hi ha cap motor al port ") + juce::String (port);
        case ETIMEDOUT:    return host + u (" no respon (apagat, en una altra xarxa o darrere un tallafoc)");
        case EHOSTUNREACH: case ENETUNREACH: case EHOSTDOWN:
           #if JUCE_MAC
            return u ("No s'arriba a ") + host + u (". Si l'ordinador hi és, el Mac no deixa sortir el control a la xarxa local: "
                                                     "Configuració del Sistema → Privadesa i seguretat → Xarxa local → Console Lab Mixer");
           #else
            return u ("No s'arriba a ") + host + u (" (una altra xarxa?)");
           #endif
        default:           return u ("No hi ha cap motor a ") + where + " (" + juce::String (std::strerror (err)) + ")";
    }
   #endif
}

// ---- Una connexió --------------------------------------------------------------------------------------------------
class Pipe : public juce::InterprocessConnection, private juce::AsyncUpdater
{
public:
    Pipe() : juce::InterprocessConnection (false, kMagic), sender (*this) { sender.startThread(); }
    ~Pipe() override
    {
        sender.signalThreadShouldExit();
        { const std::lock_guard<std::mutex> l (outMutex); outCv.notify_all(); }
        sender.stopThread (3000);
        cancelPendingUpdate();
        disconnect();
    }

    // Envia (qualsevol fil). replace: un bloc d'aquesta mena que encara és a la cua es treu (els mesuradors d'abans)
    void post (juce::MemoryBlock b, char replace = 0)
    {
        const std::lock_guard<std::mutex> l (outMutex);
        if (replace != 0)
            for (auto it = out.begin(); it != out.end(); ++it)
                if (it->getSize() > 0 && static_cast<const char*> (it->getData())[0] == replace) { out.erase (it); break; }
        out.push_back (std::move (b));
        outCv.notify_all();
    }
    void post (const wing::JValue& v) { post (pack (v)); }
    // El so (AudioMsg): davant de tot el que no és so; si n'hi ha més de maxQueued a la cua, el més vell es llença
    // (torna quants se n'han llençat)
    int postAudio (juce::MemoryBlock b, int maxQueued)
    {
        const std::lock_guard<std::mutex> l (outMutex);
        auto isAudio = [] (const juce::MemoryBlock& x) { return x.getSize() > 0 && static_cast<const char*> (x.getData())[0] == AudioMsg; };
        int n = 0, lost = 0;
        for (const auto& x : out) n += isAudio (x) ? 1 : 0;
        for (auto it = out.begin(); n >= maxQueued && it != out.end();)
            if (isAudio (*it)) { it = out.erase (it); --n; ++lost; } else ++it;
        auto at = out.begin();
        while (at != out.end() && isAudio (*at)) ++at;
        out.insert (at, std::move (b));
        outCv.notify_all();
        return lost;
    }

    // (fil de missatges) El següent que ha arribat, en ordre
    bool next (juce::MemoryBlock& b)
    {
        const std::lock_guard<std::mutex> l (inMutex);
        if (in.empty()) return false;
        b = std::move (in.front());
        in.pop_front();
        return true;
    }
    // Com next, però espera fins a ms (false: no n'ha arribat cap, o s'ha tallat)
    bool waitNext (juce::MemoryBlock& b, int ms)
    {
        std::unique_lock<std::mutex> l (inMutex);
        inCv.wait_for (l, std::chrono::milliseconds (ms), [this] { return ! in.empty() || ! up.load(); });
        if (in.empty()) return false;
        b = std::move (in.front());
        in.pop_front();
        return true;
    }

    std::function<void()> onReceive;                 // (fil de missatges) hi ha blocs per llegir (next)
    std::function<void()> onUp, onDown;              // (fil de missatges) s'ha connectat, s'ha tallat
    // (el fil de la xarxa, abans de la cua) true: ja està, no va a la cua. Es posa abans de connectar-se i no es toca més
    // (el control: les imatges de les finestres dels plugins es descodifiquen aquí, fora del fil de missatges)
    std::function<bool (Pipe&, const juce::MemoryBlock&)> onRaw;
    std::atomic<bool> up { false };
    std::atomic<int> queued { 0 };                   // blocs per enviar (per saber si la xarxa no arriba)

private:
    struct Sender : juce::Thread
    {
        explicit Sender (Pipe& p) : juce::Thread ("Console Lab Mixer: xarxa"), pipe (p) {}
        void run() override
        {
            while (! threadShouldExit())
            {
                juce::MemoryBlock b;
                {
                    std::unique_lock<std::mutex> l (pipe.outMutex);
                    pipe.outCv.wait_for (l, std::chrono::milliseconds (200), [this] { return ! pipe.out.empty() || threadShouldExit(); });
                    pipe.queued = (int) pipe.out.size();
                    if (pipe.out.empty()) continue;
                    b = std::move (pipe.out.front());
                    pipe.out.pop_front();
                }
                if (pipe.up.load()) pipe.sendMessage (b);
            }
        }
        Pipe& pipe;
    };
    Sender sender;
    std::mutex outMutex, inMutex;
    std::condition_variable outCv, inCv;
    std::deque<juce::MemoryBlock> out, in;
    enum : int { Got = 1, Up = 2, Down = 4 };
    std::atomic<int> flags { 0 };

    void connectionMade() override { up = true; flags |= Up; triggerAsyncUpdate(); }
    void connectionLost() override
    {
        up = false;
        { const std::lock_guard<std::mutex> l (outMutex); out.clear(); }
        { const std::lock_guard<std::mutex> l (inMutex); inCv.notify_all(); }
        flags |= Down; triggerAsyncUpdate();
    }
    void messageReceived (const juce::MemoryBlock& b) override
    {
        if (onRaw && onRaw (*this, b)) return;
        { const std::lock_guard<std::mutex> l (inMutex); in.push_back (b); inCv.notify_all(); }
        flags |= Got; triggerAsyncUpdate();
    }
    void handleAsyncUpdate() override
    {
        const int f = flags.exchange (0);
        if ((f & Up) && onUp) onUp();
        if ((f & Got) && onReceive) onReceive();
        if ((f & Down) && onDown) onDown();
    }
};

inline juce::uint32 floatBits (float f) { juce::uint32 u; std::memcpy (&u, &f, 4); return u; }

// ---- Els mesuradors, en binari ---------------------------------------------------------------------------------------
// [ 'M' ][ int32 n ] n × [ int32 id, float inL, inR, postL, postR, gateGr, dynGr, uint8 bandes, float × bandes ]
// i al final el monitor del control que el rep [ float postL, postR ] (id kMonitorId no hi va: finish, per a cada control)
struct MeterWriter
{
    juce::MemoryOutputStream s;
    int n = 0;
    MeterWriter() { s.writeByte (MetersMsg); s.writeInt (0); }
    void strip (int id, const float v[6], const float* eq, int bands)
    {
        s.writeInt (id);
        for (int k = 0; k < 6; ++k) s.writeFloat (v[k]);
        s.writeByte ((char) juce::jlimit (0, 255, bands));
        for (int b = 0; b < bands; ++b) s.writeFloat (eq[b]);
        ++n;
    }
    // (es pot cridar diverses vegades: un bloc per a cada control, amb el seu monitor)
    juce::MemoryBlock finish (float monL, float monR)
    {
        auto b = s.getMemoryBlock();
        const juce::int32 le = juce::ByteOrder::swapIfBigEndian ((juce::int32) n);
        std::memcpy (static_cast<char*> (b.getData()) + 1, &le, 4);
        const float tail[2] = { monL, monR };
        for (float v : tail)
        {
            const juce::uint32 bits = juce::ByteOrder::swapIfBigEndian (floatBits (v));
            b.append (&bits, 4);
        }
        return b;
    }
};

// ---- El so del monitor, en binari --------------------------------------------------------------------------------------
// [ 'A' ][ int64 index ][ float freqüència ][ uint16 n ] n × [ int24 L, int24 R ]   (index: el número de la primera mostra)
// Va per UDP (un datagrama per tros, amb el testimoni del control al davant: udpAudio) o, si l'UDP no hi arriba, per la
// connexió TCP (audioBlock). Per UDP, el motor també hi envia 'P' (udpPing) 4 vegades per segon: així el control sap
// que l'UDP li arriba encara que no hi hagi so.
inline constexpr int kAudioHeader = 1 + 8 + 4 + 2;
inline constexpr int kUdpHeader = 4;                // el testimoni (uint32)
enum : char { PingMsg = 'P' };
// Escriu un bloc 'A' a d (hi ha de cabre kAudioHeader + n * 6 bytes); torna quants
inline int writeAudio (juce::uint8* d, int64_t index, double rate, const float* lr, int n)
{
    d[0] = (juce::uint8) AudioMsg;
    const juce::int64 ix = juce::ByteOrder::swapIfBigEndian ((juce::int64) index);
    std::memcpy (d + 1, &ix, 8);
    const juce::uint32 rb = juce::ByteOrder::swapIfBigEndian (floatBits ((float) rate));
    std::memcpy (d + 9, &rb, 4);
    d[13] = (juce::uint8) (n & 0xff); d[14] = (juce::uint8) ((n >> 8) & 0xff);
    juce::uint8* o = d + kAudioHeader;
    for (int i = 0; i < 2 * n; ++i)
    {
        const int v = (int) std::lrint (juce::jlimit (-1.0f, 1.0f, lr[i]) * 8388607.0f);
        o[0] = (juce::uint8) (v & 0xff); o[1] = (juce::uint8) ((v >> 8) & 0xff); o[2] = (juce::uint8) ((v >> 16) & 0xff);
        o += 3;
    }
    return kAudioHeader + n * 6;
}
inline juce::MemoryBlock audioBlock (int64_t index, double rate, const float* lr, int n)
{
    juce::MemoryBlock b ((size_t) (kAudioHeader + n * 6));
    writeAudio (static_cast<juce::uint8*> (b.getData()), index, rate, lr, n);
    return b;
}
// Llegeix un bloc 'A' (L i R han de tenir lloc per a 65535 mostres); torna n (0: no és un bloc d'àudio bo)
inline int readAudio (const juce::uint8* d, size_t size, int64_t& index, double& rate, float* L, float* R)
{
    if (size < (size_t) kAudioHeader || d[0] != (juce::uint8) AudioMsg) return 0;
    juce::int64 ix; std::memcpy (&ix, d + 1, 8);
    juce::uint32 rb; std::memcpy (&rb, d + 9, 4);
    index = (int64_t) juce::ByteOrder::swapIfBigEndian (ix);
    rb = juce::ByteOrder::swapIfBigEndian (rb);
    float fr; std::memcpy (&fr, &rb, 4);
    rate = (double) fr;
    const int n = (int) d[13] | ((int) d[14] << 8);
    if (size < (size_t) (kAudioHeader + n * 6)) return 0;
    const juce::uint8* o = d + kAudioHeader;
    auto get = [&o]
    {
        int v = (int) o[0] | ((int) o[1] << 8) | ((int) o[2] << 16);
        if (v & 0x800000) v -= 0x1000000;
        o += 3;
        return (float) v / 8388607.0f;
    };
    for (int i = 0; i < n; ++i) { L[i] = get(); R[i] = get(); }
    return n;
}
inline int readAudio (const juce::MemoryBlock& b, int64_t& index, double& rate, float* L, float* R)
{
    return readAudio (static_cast<const juce::uint8*> (b.getData()), b.getSize(), index, rate, L, R);
}
// Un datagrama: [ uint32 testimoni ][ 'A' ... ] o [ uint32 testimoni ][ 'P' ]. A d hi ha de cabre kUdpHeader + 1 +
// (n > 0: kAudioHeader + n * 6); torna quants bytes
inline int udpAudio (juce::uint8* d, juce::uint32 tok, int64_t index, double rate, const float* lr, int n)
{
    const juce::uint32 t = juce::ByteOrder::swapIfBigEndian (tok);
    std::memcpy (d, &t, 4);
    return kUdpHeader + writeAudio (d + kUdpHeader, index, rate, lr, n);
}
inline int udpPing (juce::uint8* d, juce::uint32 tok)
{
    const juce::uint32 t = juce::ByteOrder::swapIfBigEndian (tok);
    std::memcpy (d, &t, 4);
    d[kUdpHeader] = (juce::uint8) PingMsg;
    return kUdpHeader + 1;
}
// El testimoni d'un datagrama (0: massa curt)
inline juce::uint32 udpToken (const juce::uint8* d, int size)
{
    if (size < kUdpHeader + 1) return 0;
    juce::uint32 t; std::memcpy (&t, d, 4);
    return juce::ByteOrder::swapIfBigEndian (t);
}

} // namespace clink
