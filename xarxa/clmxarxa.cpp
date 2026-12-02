// clmxarxa.cpp - L'eina de la xarxa d'àudio (vegeu Xarxa.h), mentre no hi ha el gestor: l'estat, les rutes, els noms,
// la freqüència i la prova de punta a punta. Cal el driver instal·lat (tools/instal_xarxa.sh).
//   clmxarxa                                    l'estat: els programes (els que tenen CLM obert i els que es recorden)
//                                               i les rutes
//   clmxarxa ruta ORIGEN:CANAL DESTÍ [N]        d'ORIGEN (un programa o una targeta) a DESTÍ: una entrada de CLM ("5")
//                                               o una sortida d'una targeta ("Scarlett:3"); N canals seguits
//   clmxarxa desconnecta DESTÍ [N]
//   clmxarxa targetes                           les targetes de l'ordinador (les que són a la xarxa, marcades)
//   clmxarxa targeta afegeix|treu NOM           una targeta a la xarxa (o fora), pel nom o l'UID
//   clmxarxa mestra NOM|intern                  la targeta que fa de rellotge de la xarxa
//   clmxarxa nom PROGRAMA NOM                   el nom que es veu ("" el treu: torna el de l'app)
//   clmxarxa oblida PROGRAMA                    les seves rutes i el seu nom, fora
//   clmxarxa freq HZ                            la freqüència de tota la xarxa
//   clmxarxa prova                              dos programes de prova, cada un per la seva entrada: TOT CORRECTE
// Els canals es compten des de 1. Un programa es pot dir pel nom (el de l'app o el que li has posat) o pel bundle
// (com.cockos.reaper); pel bundle, també abans que hagi obert CLM. A Windows, pel nom de l'executable (reaper), i la
// prova obre CLM com un programa qualsevol (l'ASIO); les targetes les diu el servei.
#include "XarxaClient.h"
#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>
#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <objbase.h>
 #include <shellapi.h>
 #include "asiosys.h"
 #include "asio.h"
 #include "iasiodrv.h"
 #include "win/XarxaWin.h"
#else
 #include <spawn.h>
 #include <sys/wait.h>
 #include <unistd.h>
extern char** environ;
#endif

using namespace xarxa;

namespace {

int fail (const std::string& msg) { std::fprintf (stderr, "%s\n", msg.c_str()); return 1; }
void wait (double s) { std::this_thread::sleep_for (std::chrono::duration<double> (s)); }

bool load (Config& c, State& s)
{
#if defined (_WIN32)
    if (! client::available()) { fail ("L'ASIO de la xarxa (CLM) no hi és: instal·la'l (tools\\instal_xarxa.ps1, com a administrador)"); return false; }
#else
    if (! client::available()) { fail ("El driver de la xarxa no hi és: instal·la'l (tools/instal_xarxa.sh)"); return false; }
#endif
    if (! client::getConfig (c) || ! client::getState (s)) { fail ("No puc llegir la configuració de la xarxa"); return false; }
    return true;
}
bool save (const Config& c)
{
    if (client::setConfig (c)) return true;
    fail ("El driver no ha acceptat la configuració");
    return false;
}
bool number (const char* s, int& v, int lo, int hi)
{
    char* e = nullptr;
    const long x = std::strtol (s, &e, 10);
    if (e == s || *e != 0 || x < lo || x > hi) return false;
    v = (int) x;
    return true;
}
std::string lower (std::string s)
{
    for (auto& ch : s) ch = (char) std::tolower ((unsigned char) ch);
    return s;
}

// Un programa pel nom (el que es veu, o el final del bundle) o pel bundle sencer
bool program (const Config& c, const State& s, const std::string& name, std::string& id)
{
    std::vector<std::string> found;
    for (const auto& p : sources (c, s))
    {
        const auto dot = p.rfind ('.');
        if (p == name || lower (client::programName (p, c, s)) == lower (name) || (dot != std::string::npos && lower (p.substr (dot + 1)) == lower (name)))
            found.push_back (p);
    }
    if (found.size() == 1) { id = found[0]; return true; }
    if (found.size() > 1) { fail ("N'hi ha més d'un que es diu \"" + name + "\": digues-lo pel bundle (" + found[0] + ", " + found[1] + "...)"); return false; }
    if (name.find ('.') != std::string::npos && name.find (' ') == std::string::npos) { id = name; return true; }   // (un bundle que encara no hi és)
    std::string known;
    for (const auto& p : sources (c, s)) known += (known.empty() ? "" : ", ") + client::programName (p, c, s);
    fail ("No hi ha cap programa que es digui \"" + name + "\""
          + (known.empty() ? std::string (" (encara no n'hi ha cap: apareixen quan treuen so per CLM)") : " (n'hi ha: " + known + ")"));
    return false;
}
// "PROGRAMA:CANAL" (el canal, des de 1; torna des de 0)
bool port (const Config& c, const State& s, const std::string& arg, std::string& id, int& ch)
{
    const auto p = arg.rfind (':');
    if (p == std::string::npos || ! number (arg.c_str() + p + 1, ch, 1, kChannels)) { fail ("\"" + arg + "\": ha de ser PROGRAMA:CANAL"); return false; }
    --ch;
    return program (c, s, arg.substr (0, p), id);
}
// Una targeta de la xarxa pel nom o l'UID
const Card* cardNamed (const Config& c, const std::string& name)
{
    for (const auto& k : c.cards) if (k.uid == name || lower (k.name) == lower (name)) return &k;
    return nullptr;
}
// Una destinació: una entrada de CLM ("5", "CLM:5"), una sortida d'una targeta ("Scarlett:3") o una entrada del
// dispositiu propi d'un programa ("REAPER:3"); des de 1, torna des de 0
bool dest (const Config& c, const State& s, const std::string& arg, std::string& rx, int& in)
{
    const auto p = arg.rfind (':');
    const std::string who = p == std::string::npos ? "" : arg.substr (0, p);
    rx.clear();
    if (! who.empty() && lower (who) != "clm")
    {
        if (const Card* k = cardNamed (c, who)) rx = cardId (k->uid);
        else
        {
            if (! program (c, s, who, rx)) return false;
            if (! c.hasDevice (rx)) { fail (client::programName (rx, c, s) + " no té entrades pròpies (clmxarxa entrades " + who + " si)"); return false; }
        }
    }
    const int n = c.destChannels (rx);
    if (number (arg.c_str() + (p == std::string::npos ? 0 : p + 1), in, 1, std::max (n, 1)) && n > 0) { --in; return true; }
    fail ("\"" + arg + "\": ha de ser una entrada de CLM (de 1 a " + std::to_string (kInputs) + "), TARGETA:SORTIDA o PROGRAMA:ENTRADA");
    return false;
}
std::string destName (const Config& c, const State& s, const std::string& rx)
{
    return rx.empty() ? std::string (kDeviceName) + " IN" : client::programName (rx, c, s) + (isCard (rx) ? " OUT" : " IN");
}
std::string range (int from, int n) { return n == 1 ? std::to_string (from + 1) : std::to_string (from + 1) + "-" + std::to_string (from + n); }

void print (const Config& c, const State& s)
{
    std::printf ("Xarxa de Console Lab · dispositiu %s · %.0f Hz · %d sortides per programa · %d entrades (les de tothom)\n",
                 kDeviceName, c.rate, kChannels, kInputs);
    auto ps = sources (c, s);
    ps.erase (std::remove_if (ps.begin(), ps.end(), [] (const std::string& p) { return isCard (p); }), ps.end());   // (a sota)
    if (ps.empty()) std::printf ("Encara no hi ha cap programa (apareixen quan treuen so per %s)\n", kDeviceName);
    else std::printf ("Programes:\n");
    for (const auto& p : ps)
    {
        bool open = false, running = false;
        for (const auto& cl : s.clients) if (cl.program == p && cl.used) { open = true; running = running || cl.running; }
        std::printf ("  %-28s %-8s %s%s\n", client::programName (p, c, s).c_str(), running ? "sona" : open ? "obert" : "tancat", p.c_str(),
                     c.hasDevice (p) ? (" · dispositiu \"" + c.deviceName (p) + "\"").c_str() : "");
    }
    if (! c.cards.empty())
    {
        ServiceState sv;
        client::getService (sv);
        const bool alive = sv.time > 0 && client::now() - sv.time < 3.0;
        std::printf ("Targetes (rellotge: %s%s)%s:\n", c.master.empty() ? "intern" : cardNamed (c, c.master)->name.c_str(),
                     ! c.master.empty() && s.clock.empty() ? ", encara no" : "", alive ? "" : " · el servei de les targetes no és engegat");
        for (const auto& k : c.cards)
        {
            std::string st = alive ? "no hi és" : "?";
            for (const auto& cs : sv.cards)
                if (alive && cs.uid == k.uid)
                {
                    st = ! cs.present ? "no hi és" : ! cs.error.empty() ? "error: " + cs.error : cs.running ? "sona" : "aturada";
                    if (cs.running && k.uid != c.master) st += " · deriva " + std::to_string ((int) std::lround ((cs.ratio - 1.0) * 1e6)) + " ppm";
                    if (cs.dropouts > 0) st += " · " + std::to_string (cs.dropouts) + " talls";
                }
            std::printf ("  %-28s %2d in · %2d out · %s\n", k.name.c_str(), k.inputs, k.outputs, st.c_str());
        }
    }
    if (c.routes.empty()) { std::printf ("Cap ruta\n"); return; }
    std::printf ("Rutes:\n");
    auto rs = c.routes;
    std::sort (rs.begin(), rs.end(), [] (const Route& a, const Route& b) { return std::make_pair (a.rx, a.in) < std::make_pair (b.rx, b.in); });
    for (size_t i = 0; i < rs.size();)          // en trossos seguits: REAPER 1-16 → CLM IN 1-16
    {
        size_t j = i + 1;
        while (j < rs.size() && rs[j].tx == rs[i].tx && rs[j].rx == rs[i].rx && rs[j].in == rs[j - 1].in + 1 && rs[j].txCh == rs[j - 1].txCh + 1) ++j;
        const int n = (int) (j - i);
        std::printf ("  %s %s → %s %s\n", client::programName (rs[i].tx, c, s).c_str(), range (rs[i].txCh, n).c_str(), destName (c, s, rs[i].rx).c_str(),
                     range (rs[i].in, n).c_str());
        i = j;
    }
}

// ---- La prova de punta a punta ----------------------------------------------------------------------------------
// Dos programes de prova: aquest (A) i una còpia d'aquesta eina (B, un altre procés: "clmxarxa prova-b"). Tots dos obren
// CLM, cada un amb el seu buffer, i tots dos treuen un senyal per la sortida 1 (cada un el seu: depèn de l'hora, la
// mostra). Les rutes: CLM IN 1 ← A OUT 1 i CLM IN 2 ← B OUT 1. Tots dos han de rebre el mateix: per l'entrada 1, el
// d'A, i per la 2, el de B, exactes i a la mateixa hora (amb el mateix rellotge, el que A treu a l'hora t arriba a
// l'hora t); i per la 3 (sense ruta), res. Així es veu que el driver distingeix el que treu cada programa, encara que
// tots dos escriguin la mateixa sortida del mateix dispositiu.
constexpr uint32_t kSalt[2] = { 0x1234, 0xABCD };         // A, B
constexpr double kSecondsB = 4.5;

float sig (double t, uint32_t salt)
{
    uint64_t x = (uint64_t) (int64_t) t * 0x9E3779B97F4A7C15ull + salt;
    x ^= x >> 31;
    x *= 0xBF58476D1CE4E5B9ull;
    x ^= x >> 29;
    return (float) ((int) (x & 0xFFFF) - 32768) / 65536.0f;
}
struct Side
{
    uint32_t salt = 0;
    std::vector<double> t;
    std::vector<float> v[2];                                // el que arriba per les entrades 1 i 2
    std::atomic<size_t> n { 0 };
    std::atomic<bool> otherHeard { false };                 // l'entrada 3

    void resize (size_t frames)
    {
        t.resize (frames);
        v[0].resize (frames);
        v[1].resize (frames);
    }
    // Un cicle del programa de prova: el seu senyal per la sortida 1, a l'hora de sortida (out (i, c): on va la mostra i
    // del canal c), i el que arriba per les entrades 1-3, a l'hora d'entrada (in (i, c))
    template <typename Out> void produce (double outTime, int frames, int channels, Out&& out) const
    {
        for (int i = 0; i < frames; ++i)
            for (int c = 0; c < channels; ++c) out (i, c) = c == 0 ? sig (outTime + i, salt) : 0.0f;
    }
    template <typename In> void record (double inTime, int frames, int channels, In&& in)
    {
        size_t k = n.load (std::memory_order_relaxed);
        for (int i = 0; i < frames && k < t.size() && channels >= 3; ++i, ++k)
        {
            t[k] = inTime + i;
            v[0][k] = in (i, 0);
            v[1][k] = in (i, 1);
            if (in (i, 2) != 0.0f) otherHeard = true;
        }
        n.store (k, std::memory_order_release);
    }
};
// El que r ha rebut per l'entrada k (del primer so a l'últim), comparat amb el senyal salt. Torna quantes mostres; bad,
// les que no quadren
int compare (const Side& r, int k, uint32_t salt, int& bad, int offset = 0)
{
    const size_t total = r.n.load();
    const auto& v = r.v[k];
    size_t a = 0, e = total;
    while (a < total && v[a] == 0.0f) ++a;
    while (e > a && v[e - 1] == 0.0f) --e;
    bad = 0;
    for (size_t i = a; i < e; ++i) if (v[i] != sig (r.t[i] - offset, salt)) ++bad;
    return (int) (e - a);
}
// Si no quadren a la mateixa hora: quantes mostres de diferència fan quadrar més (per saber què passa)
int bestOffset (const Side& r, int k, uint32_t salt)
{
    int best = 0, bestHits = -1;
    const size_t total = r.n.load(), from = total / 2, to = std::min (total, from + 512);
    for (int off = -8192; off <= 8192; ++off)
    {
        int hits = 0;
        for (size_t i = from; i < to; ++i) if (r.v[k][i] == sig (r.t[i] - off, salt)) ++hits;
        if (hits > bestHits) { bestHits = hits; best = off; }
    }
    return best;
}

#if ! defined (_WIN32)
// ---- Mac: CLM és un dispositiu de CoreAudio ----
OSStatus io (AudioObjectID, const AudioTimeStamp*, const AudioBufferList* in, const AudioTimeStamp* inTime, AudioBufferList* out,
             const AudioTimeStamp* outTime, void* user)
{
    auto& s = *(Side*) user;
    if (out != nullptr && outTime != nullptr && out->mNumberBuffers > 0)
    {
        auto& b = out->mBuffers[0];
        const int ch = (int) b.mNumberChannels, frames = ch > 0 ? (int) (b.mDataByteSize / (4u * (UInt32) ch)) : 0;
        auto* d = (float*) b.mData;
        s.produce (outTime->mSampleTime, frames, ch, [&] (int i, int c) -> float& { return d[i * ch + c]; });
    }
    if (in != nullptr && inTime != nullptr && in->mNumberBuffers > 0)
    {
        const auto& b = in->mBuffers[0];
        const int ch = (int) b.mNumberChannels, frames = ch > 0 ? (int) (b.mDataByteSize / (4u * (UInt32) ch)) : 0;
        const auto* d = (const float*) b.mData;
        s.record (inTime->mSampleTime, frames, ch, [&] (int i, int c) { return d[i * ch + c]; });
    }
    return noErr;
}
double rateOf (AudioObjectID dev)
{
    Float64 rate = 48000;
    UInt32 size = sizeof (rate);
    const auto a = client::addr (kAudioDevicePropertyNominalSampleRate);
    AudioObjectGetPropertyData (dev, &a, 0, nullptr, &size, &rate);
    return rate;
}
// Un programa de prova: obre CLM amb el seu buffer i hi fa sonar io
struct Run
{
    AudioObjectID dev = kAudioObjectUnknown;
    AudioDeviceIOProcID proc = nullptr;
    bool start (Side& s, double seconds, int buffer)
    {
        dev = client::device();
        if (dev == kAudioObjectUnknown) return false;
        s.resize ((size_t) (rateOf (dev) * seconds));
        const auto a = client::addr (kAudioDevicePropertyBufferFrameSize);
        const auto frames = (UInt32) buffer;
        AudioObjectSetPropertyData (dev, &a, 0, nullptr, sizeof (frames), &frames);
        return AudioDeviceCreateIOProcID (dev, io, &s, &proc) == noErr && AudioDeviceStart (dev, proc) == noErr;
    }
    void stop()
    {
        if (proc != nullptr) { AudioDeviceStop (dev, proc); AudioDeviceDestroyIOProcID (dev, proc); }
        proc = nullptr;
    }
    double rate() const { return rateOf (dev); }
};
// L'altre programa de prova: aquesta eina, un altre procés ("clmxarxa prova-b")
struct Child
{
    pid_t child = 0;
    bool start()
    {
        char self[PROC_PIDPATHINFO_MAXSIZE] = {};
        proc_pidpath (getpid(), self, sizeof (self));
        char* args[] = { self, (char*) "prova-b", nullptr };
        return posix_spawn (&child, self, nullptr, nullptr, args, environ) == 0;
    }
    int pid() const { return (int) child; }
    bool finishedOk()
    {
        int status = 0;
        waitpid (child, &status, 0);
        return WIFEXITED (status) && WEXITSTATUS (status) == 0;
    }
};
int selfPid() { return (int) getpid(); }
constexpr const char* kNothingArrives = "       (no hi arriba res: si el terminal no té permís per al micròfon, dona-li'l a Configuració del "
                                        "Sistema → Privacitat i seguretat → Micròfon)\n";
#else
// ---- Windows: CLM és un ASIO (el programa de prova el carrega com qualsevol altre) ----
struct Run
{
    IASIO* asio = nullptr;
    ASIOBufferInfo infos[4] {};
    ASIOCallbacks cb {};
    Side* side = nullptr;
    long buffer = 0;
    double sr = 48000;
    bool com = false;
    static inline Run* current = nullptr;

    bool start (Side& s, double seconds, int buf)
    {
        com = SUCCEEDED (CoInitialize (nullptr));
        const auto& g = win::kAsioClsid;
        const GUID clsid { g.a, g.b, g.c, { g.d[0], g.d[1], g.d[2], g.d[3], g.d[4], g.d[5], g.d[6], g.d[7] } };
        if (CoCreateInstance (clsid, nullptr, CLSCTX_INPROC_SERVER, clsid, (void**) &asio) != S_OK || asio == nullptr) { asio = nullptr; return false; }
        if (! asio->init (GetConsoleWindow()))
        {
            char msg[128] = {};
            asio->getErrorMessage (msg);
            std::printf ("       (l'ASIO diu: %s)\n", msg);
            return false;
        }
        asio->getSampleRate (&sr);
        s.resize ((size_t) (sr * seconds));
        for (int k = 0; k < 3; ++k) { infos[k].isInput = ASIOTrue; infos[k].channelNum = k; }
        infos[3].isInput = ASIOFalse;
        infos[3].channelNum = 0;
        cb.bufferSwitch = &bufferSwitch;
        cb.sampleRateDidChange = &rateChanged;
        cb.asioMessage = &message;
        cb.bufferSwitchTimeInfo = &bufferSwitchTimeInfo;
        side = &s;
        buffer = buf;
        current = this;
        return asio->createBuffers (infos, 4, buf, &cb) == ASE_OK && asio->start() == ASE_OK;
    }
    void stop()
    {
        if (asio != nullptr) { asio->stop(); asio->disposeBuffers(); asio->Release(); }
        asio = nullptr;
        current = nullptr;
        if (com) CoUninitialize();
        com = false;
    }
    double rate() const { return sr; }

private:
    static void bufferSwitch (long index, ASIOBool) { if (current != nullptr) current->cycle (index); }
    static ASIOTime* bufferSwitchTimeInfo (ASIOTime*, long index, ASIOBool) { if (current != nullptr) current->cycle (index); return nullptr; }
    static void rateChanged (ASIOSampleRate) {}
    static long message (long selector, long value, void*, double*)
    {
        if (selector == kAsioSelectorSupported) return value == kAsioEngineVersion ? 1 : 0;
        return selector == kAsioEngineVersion ? 2 : 0;
    }
    // (les hores de la xarxa del cicle: les diu l'ASIO, kAsioTimesSelector)
    void cycle (long index)
    {
        win::CycleTimes t;
        if (asio->future (win::kAsioTimesSelector, &t) != ASE_SUCCESS) return;
        float* out = (float*) infos[3].buffers[index];
        const float* in[3] = { (const float*) infos[0].buffers[index], (const float*) infos[1].buffers[index], (const float*) infos[2].buffers[index] };
        side->produce ((double) t.output, (int) buffer, 1, [&] (int i, int) -> float& { return out[i]; });
        side->record ((double) t.input, (int) buffer, 3, [&] (int i, int c) { return in[c][i]; });
    }
};
struct Child
{
    PROCESS_INFORMATION pi {};
    bool start()
    {
        std::wstring self (32768, L'\0');
        self.resize (GetModuleFileNameW (nullptr, self.data(), (DWORD) self.size()));
        std::wstring cmd = L"\"" + self + L"\" prova-b";
        STARTUPINFOW si {};
        si.cb = sizeof (si);
        return CreateProcessW (self.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi) != 0;
    }
    int pid() const { return (int) pi.dwProcessId; }
    bool finishedOk()
    {
        WaitForSingleObject (pi.hProcess, INFINITE);
        DWORD code = 1;
        GetExitCodeProcess (pi.hProcess, &code);
        CloseHandle (pi.hProcess);
        CloseHandle (pi.hThread);
        return code == 0;
    }
};
int selfPid() { return (int) GetCurrentProcessId(); }
constexpr const char* kNothingArrives = "       (no hi arriba res: el servei o un altre programa té la xarxa en una altra versió?)\n";
#endif

struct Checks
{
    const char* who = "";
    int failures = 0;
    void operator() (bool ok, const std::string& what)
    {
        std::printf ("%s  %s%s\n", ok ? "ok   " : "FALLA", who, what.c_str());
        std::fflush (stdout);
        if (! ok) ++failures;
    }
    // r ha de rebre el senyal d'A per l'entrada 1 i el de B per la 2, almenys 2 s cada un, i res per la 3
    void received (const Side& r, double rate)
    {
        bool none = true;
        for (int k = 0; k < 2; ++k)
        {
            int bad = 0;
            const int n = compare (r, k, kSalt[k], bad);
            none = none && n == 0;
            (*this) (n >= (int) (rate * 2) && bad == 0, std::string (k == 0 ? "A OUT 1 → CLM IN 1: " : "B OUT 1 → CLM IN 2: ") + std::to_string (n)
                                                            + " mostres, " + std::to_string (bad) + " que no quadren");
            if (bad > 0)
            {
                const int off = bestOffset (r, k, kSalt[k]);
                int bad2 = 0;
                const int n2 = compare (r, k, kSalt[k], bad2, off);
                std::printf ("       amb %d mostres de diferència: %d mostres, %d que no quadren\n", off, n2, bad2);
            }
        }
        if (none) std::printf ("%s", kNothingArrives);
        (*this) (! r.otherHeard.load(), "CLM IN 3 (sense ruta), en silenci");
    }
};

// B: l'altre programa de prova (un altre procés). Obre CLM, sona kSecondsB i mira el que ha rebut
int provaB()
{
    Checks check;
    check.who = "B: ";
    Side B;
    B.salt = kSalt[1];
    Run run;
    const bool started = run.start (B, kSecondsB + 1, 512);
    check (started, "obre CLM i sona (buffer de 512)");
    if (started) wait (kSecondsB);
    run.stop();
    if (started) check.received (B, run.rate());
    return check.failures == 0 ? 0 : 1;
}

int prova()
{
    Config orig;
    State st;
    if (! load (orig, st)) return 1;
    Checks check;
    check.who = "A: ";
    Side A;
    A.salt = kSalt[0];
    Run run;
    const bool started = run.start (A, kSecondsB + 8, 128);
    check (started, "obre CLM i sona (buffer de 128)");
    if (! started) { std::printf ("HI HA ERRORS (1)\n"); return 1; }

    Child child;
    const bool spawned = child.start();
    check (spawned, "B (un altre procés) s'engega");

    // Els dos programes a la xarxa: quan hi són, les rutes (les de les entrades 1-3, de moment fora)
    std::string idA, idB;
    for (int i = 0; spawned && i < 100 && (idA.empty() || idB.empty()); ++i)
    {
        wait (0.05);
        if (! client::getState (st)) continue;
        for (const auto& cl : st.clients)
        {
            if (cl.pid == selfPid()) idA = cl.program;
            if (cl.pid == child.pid()) idB = cl.program;
        }
    }
    const bool both = ! idA.empty() && ! idB.empty() && idA != idB;
    check (both, "tots dos apareixen a la xarxa, cada un com a programa (A: \"" + idA + "\", B: \"" + idB + "\")");
    if (both)
    {
        orig.forget (idA);                      // (per si n'havia quedat res d'una prova anterior)
        orig.forget (idB);
        Config c = orig;
        c.connect (idA, 0, 0);                  // CLM IN 1 ← A OUT 1
        c.connect (idB, 0, 1);                  // CLM IN 2 ← B OUT 1
        c.disconnect (2);
        check (client::setConfig (c), "les rutes s'apliquen");
    }
    const bool bOk = spawned && child.finishedOk();
    run.stop();
    save (orig);                                // (les rutes d'abans, com eren)
    if (both)
    {
        check (bOk, "B ha rebut bé el que li toca");
        check.received (A, run.rate());
    }
    std::printf (check.failures == 0 ? "TOT CORRECTE\n" : "HI HA ERRORS (%d)\n", check.failures);
    return check.failures == 0 ? 0 : 1;
}

} // namespace

int run (int argc, char** argv)
{
    const std::string cmd = argc > 1 ? argv[1] : "";
    if (cmd == "prova") return prova();
    if (cmd == "prova-b") return provaB();
    const char* known[] = { "", "estat", "ruta", "desconnecta", "nom", "oblida", "freq", "targetes", "targeta", "mestra", "entrades" };
    const bool isKnown = std::find (std::begin (known), std::end (known), cmd) != std::end (known);
    Config c;
    State s;
    if (isKnown && ! load (c, s)) return 1;
    if (cmd.empty() || cmd == "estat") { print (c, s); return 0; }

    int v = 0;
    if (cmd == "ruta" && (argc == 4 || argc == 5))
    {
        std::string tx, rx;
        int tc = 0, in = 0, n = 1;
        if (! port (c, s, argv[2], tx, tc) || ! dest (c, s, argv[3], rx, in)) return 1;
        if (argc == 5 && ! number (argv[4], n, 1, kChannels)) return fail ("N: de 1 a 64");
        if (tc + n > c.sourceChannels (tx)) return fail (client::programName (tx, c, s) + " té " + std::to_string (c.sourceChannels (tx)) + " canals");
        if (in + n > c.destChannels (rx)) return fail (destName (c, s, rx) + ": n'hi ha " + std::to_string (c.destChannels (rx)));
        for (int k = 0; k < n; ++k) c.connect (tx, tc + k, in + k, rx);
    }
    else if (cmd == "desconnecta" && (argc == 3 || argc == 4))
    {
        std::string rx;
        int in = 0, n = 1;
        if (! dest (c, s, argv[2], rx, in)) return 1;
        if (argc == 4 && ! number (argv[3], n, 1, kInputs)) return fail ("N: de 1 a 64");
        for (int k = 0; k < n && in + k < c.destChannels (rx); ++k) c.disconnect (in + k, rx);
    }
    else if (cmd == "targetes" && argc == 2)
    {
        const auto hw = client::hardware();
        auto count = [] (int n) { return n < 0 ? std::string (" ?") : (n < 10 ? " " : "") + std::to_string (n); };
        for (const auto& h : hw)
            std::printf ("  %s %-32s %s in · %s out   %s\n", c.card (h.uid) != nullptr ? "*" : " ", h.name.c_str(), count (h.inputs).c_str(),
                         count (h.outputs).c_str(), h.uid.c_str());
#if defined (_WIN32)
        if (hw.empty()) std::printf ("(les diu el servei de les targetes, i no és engegat)\n");
        else std::printf ("(? : un ASIO, fins que el servei l'obre)\n");
#endif
        std::printf ("(* a la xarxa: clmxarxa targeta afegeix|treu NOM)\n");
        return 0;
    }
    else if (cmd == "targeta" && argc == 4 && (std::string (argv[2]) == "afegeix" || std::string (argv[2]) == "treu"))
    {
        const std::string name = argv[3];
        if (std::string (argv[2]) == "treu")
        {
            const Card* k = cardNamed (c, name);
            if (k == nullptr) return fail ("No hi ha cap targeta a la xarxa que es digui \"" + name + "\"");
            c.removeCard (k->uid);
        }
        else
        {
            const auto hw = client::hardware();
            auto it = std::find_if (hw.begin(), hw.end(), [&] (const client::Hardware& h) { return h.uid == name || lower (h.name) == lower (name); });
            if (it == hw.end()) return fail ("No hi ha cap targeta a l'ordinador que es digui \"" + name + "\" (mira-les amb: clmxarxa targetes)");
            if (c.card (it->uid) != nullptr) return fail ("Ja és a la xarxa");
            // (els canals que no se saben, tots: el servei hi deixa els que té quan l'obre)
            c.cards.push_back ({ it->uid, it->name, it->inputs < 0 ? kChannels : std::min (it->inputs, kChannels),
                                 it->outputs < 0 ? kChannels : std::min (it->outputs, kChannels) });
        }
    }
    else if (cmd == "mestra" && argc == 3)
    {
        if (lower (argv[2]) == "intern") c.master.clear();
        else if (const Card* k = cardNamed (c, argv[2])) c.master = k->uid;
        else return fail (std::string ("No hi ha cap targeta a la xarxa que es digui \"") + argv[2] + "\"");
    }
    else if (cmd == "entrades" && argc == 4 && (std::string (argv[3]) == "si" || std::string (argv[3]) == "no"))
    {
        std::string id;
        if (! program (c, s, argv[2], id)) return 1;
        if (isCard (id)) return fail ("Les targetes no en tenen");
        const bool on = std::string (argv[3]) == "si";
        if (on && ! c.hasDevice (id) && c.devices.size() >= (size_t) kMaxDevices) return fail ("Ja n'hi ha " + std::to_string (kMaxDevices) + " (el màxim)");
        if (on && c.nameOf (id).empty()) c.setName (id, client::programName (id, c, s));     // (el dispositiu en porta el nom)
        c.setDevice (id, on);
    }
    else if (cmd == "nom" && argc == 4)
    {
        std::string id;
        if (! program (c, s, argv[2], id)) return 1;
        c.setName (id, argv[3]);
    }
    else if (cmd == "oblida" && argc == 3)
    {
        std::string id;
        if (! program (c, s, argv[2], id)) return 1;
        c.forget (id);
    }
    else if (cmd == "freq" && argc == 3)
    {
        if (! number (argv[2], v, 1, 1000000) || ! rateOk (v)) return fail ("La freqüència: 44100, 48000, 88200, 96000, 176400 o 192000");
        c.rate = v;
    }
    else
    {
        std::printf ("clmxarxa: la xarxa d'àudio de Console Lab (el dispositiu %s)\n"
                     "  clmxarxa                                    l'estat\n"
                     "  clmxarxa ruta ORIGEN:CANAL DESTÍ [N]        DESTÍ: una entrada de %s (5), TARGETA:SORTIDA o PROGRAMA:ENTRADA\n"
                     "  clmxarxa desconnecta DESTÍ [N]\n"
                     "  clmxarxa targetes                           les targetes de l'ordinador\n"
                     "  clmxarxa targeta afegeix|treu NOM           una targeta a la xarxa (o fora)\n"
                     "  clmxarxa mestra NOM|intern                  el rellotge de la xarxa\n"
                     "  clmxarxa entrades PROGRAMA si|no            el seu dispositiu (\"CLM · NOM\": entrades pròpies)\n"
                     "  clmxarxa nom PROGRAMA NOM                   (\"\" el treu)\n"
                     "  clmxarxa oblida PROGRAMA                    les seves rutes, el seu nom i el seu dispositiu\n"
                     "  clmxarxa freq HZ                            la de tota la xarxa\n"
                     "  clmxarxa prova                              la prova de punta a punta\n"
                     "Els programes apareixen sols quan hi treuen so (per %s). Es poden dir pel nom o pel bundle (com.cockos.reaper).\n"
                     "Les entrades de %s són les mateixes per a tothom; les d'un programa amb dispositiu propi, només seves.\n",
                     kDeviceName, kDeviceName, kDeviceName, kDeviceName);
        return cmd.empty() ? 0 : 1;
    }
    if (! save (c)) return 1;
    wait (0.1);
    if (load (c, s)) print (c, s);
    return 0;
}

int main (int argc, char** argv)
{
#if defined (_WIN32)
    (void) argc;
    (void) argv;
    // (la consola, en UTF-8; i els arguments, també: els de main vénen en la pàgina de codis del sistema)
    SetConsoleOutputCP (CP_UTF8);
    int n = 0;
    LPWSTR* w = CommandLineToArgvW (GetCommandLineW(), &n);
    std::vector<std::string> args;
    for (int i = 0; i < n; ++i)
    {
        const int len = WideCharToMultiByte (CP_UTF8, 0, w[i], -1, nullptr, 0, nullptr, nullptr);
        std::string a ((size_t) std::max (len, 1), '\0');
        WideCharToMultiByte (CP_UTF8, 0, w[i], -1, a.data(), len, nullptr, nullptr);
        a.resize (std::strlen (a.c_str()));
        args.push_back (a);
    }
    LocalFree (w);
    std::vector<char*> ptrs;
    for (auto& a : args) ptrs.push_back (a.data());
    ptrs.push_back (nullptr);
    return run ((int) args.size(), ptrs.data());
#else
    return run (argc, argv);
#endif
}
