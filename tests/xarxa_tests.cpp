// xarxa_tests.cpp - Proves de la xarxa d'àudio, sense instal·lar res:
//  - Al Mac, el driver (xarxa/XarxaDriver.cpp, compilat aquí mateix): un amfitrió de mentida (el que fa el coreaudiod: el
//    magatzem, els avisos, els canvis de configuració, els clients) i cicles d'E/S fets a mà. El dispositiu CLM, els
//    programes (cada client, el seu), el so de les sortides d'un programa a les entrades de CLM (a la mostra, amb buffers
//    diferents; el mateix per a tots els que llegeixen), dos programes per la mateixa sortida, el silenci quan la font
//    s'atura, els canvis de rutes i de freqüència, dos clients del mateix programa, dues còpies d'una app, molts
//    programes al llarg del temps, i el que es desa.
//  - A tot arreu: el pont amb correcció de deriva i el filtre de l'hora dels cicles (XarxaPont.h), la configuració com a
//    text (XarxaText.h) i la xarxa de Windows (XarxaComu.h, en un bloc de memòria normal: el mateix que fan els ASIO de
//    cada programa i el servei a la memòria compartida).
#include "../xarxa/Xarxa.h"
#include "../xarxa/XarxaComu.h"
#include "../xarxa/XarxaPont.h"
#include "../xarxa/XarxaText.h"
#include <clocale>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <random>
#include <vector>
#if defined (__APPLE__)
#include "../xarxa/XarxaCF.h"
#include <CoreAudio/AudioServerPlugIn.h>
#include <mach/mach_time.h>
#include <unistd.h>

extern "C" void* ConsoleLabXarxa_Create (CFAllocatorRef, CFUUIDRef);
extern "C" void ConsoleLabXarxa_ResetForTests();
#endif

static int failures = 0;
#define CHECK(cond, ...) do { const bool ok_ = (cond); std::printf ("%s  ", ok_ ? "ok   " : "FALLA"); std::printf (__VA_ARGS__); std::printf ("\n"); if (! ok_) ++failures; } while (0)

using namespace xarxa;

// El senyal de cada sortida (exacte en float: k / 65536 - 0,5)
static float sig (int salt, int ch, int64_t t) { return (float) ((t * 7919 + ch * 104729 + salt * 15485863) % 65536) / 65536.0f - 0.5f; }

#if defined (__APPLE__)
// ---- L'amfitrió de mentida -------------------------------------------------------------------------------------
namespace host {
CFMutableDictionaryRef storage = nullptr;
std::vector<AudioObjectID> requests;                                        // els canvis de configuració demanats
std::vector<std::pair<AudioObjectID, AudioObjectPropertySelector>> changed; // els avisos
OSStatus propertiesChanged (AudioServerPlugInHostRef, AudioObjectID id, UInt32 n, const AudioObjectPropertyAddress* a)
{
    for (UInt32 i = 0; i < n; ++i) changed.push_back ({ id, a[i].mSelector });
    return noErr;
}
OSStatus copyFromStorage (AudioServerPlugInHostRef, CFStringRef key, CFPropertyListRef* out)
{
    const void* v = CFDictionaryGetValue (storage, key);
    *out = v != nullptr ? CFRetain (v) : nullptr;
    return noErr;
}
OSStatus writeToStorage (AudioServerPlugInHostRef, CFStringRef key, CFPropertyListRef data) { CFDictionarySetValue (storage, key, data); return noErr; }
OSStatus deleteFromStorage (AudioServerPlugInHostRef, CFStringRef key) { CFDictionaryRemoveValue (storage, key); return noErr; }
OSStatus requestChange (AudioServerPlugInHostRef, AudioObjectID dev, UInt64, void*) { requests.push_back (dev); return noErr; }
AudioServerPlugInHostInterface iface { propertiesChanged, copyFromStorage, writeToStorage, deleteFromStorage, requestChange };
bool saw (AudioObjectID id, AudioObjectPropertySelector s)
{
    for (const auto& c : changed) if (c.first == id && c.second == s) return true;
    return false;
}
}

static AudioServerPlugInDriverRef drv = nullptr;
#define DRV (*drv)
static AudioObjectID dev = kAudioObjectUnknown;

static AudioObjectPropertyAddress A (AudioObjectPropertySelector s, AudioObjectPropertyScope sc = kAudioObjectPropertyScopeGlobal)
{
    return { s, sc, kAudioObjectPropertyElementMain };
}
template <typename T> static T get (AudioObjectID o, AudioObjectPropertySelector s, AudioObjectPropertyScope sc = kAudioObjectPropertyScopeGlobal)
{
    T v {};
    UInt32 size = sizeof (T);
    const auto a = A (s, sc);
    DRV->GetPropertyData (drv, o, 0, &a, 0, nullptr, size, &size, &v);
    return v;
}
static std::vector<AudioObjectID> ids (AudioObjectID o, AudioObjectPropertySelector s, AudioObjectPropertyScope sc = kAudioObjectPropertyScopeGlobal)
{
    const auto a = A (s, sc);
    UInt32 size = 0;
    if (DRV->GetPropertyDataSize (drv, o, 0, &a, 0, nullptr, &size) != noErr) return {};
    std::vector<AudioObjectID> v (size / sizeof (AudioObjectID));
    DRV->GetPropertyData (drv, o, 0, &a, 0, nullptr, size, &size, v.data());
    v.resize (size / sizeof (AudioObjectID));
    return v;
}
static std::string textOf (AudioObjectID o, AudioObjectPropertySelector s)
{
    CFStringRef r = get<CFStringRef> (o, s);
    std::string x = cf::string (r);
    if (r != nullptr) CFRelease (r);
    return x;
}
static Config config()
{
    CFPropertyListRef p = get<CFPropertyListRef> (kAudioObjectPlugInObject, kPropConfig);
    Config c;
    cf::fromPlist (p, c);
    if (p != nullptr) CFRelease (p);
    return c;
}
static State state()
{
    CFPropertyListRef p = get<CFPropertyListRef> (kAudioObjectPlugInObject, kPropState);
    State s;
    cf::fromPlist (p, s);
    if (p != nullptr) CFRelease (p);
    return s;
}
static std::string programOf (int pid)
{
    for (const auto& c : state().clients) if (c.pid == pid) return c.program;
    return {};
}
static OSStatus setConfig (const Config& c)
{
    CFPropertyListRef p = cf::toPlist (c);
    const auto a = A (kPropConfig);
    const OSStatus st = DRV->SetPropertyData (drv, kAudioObjectPlugInObject, 0, &a, 0, nullptr, sizeof (p), &p);
    CFRelease (p);
    return st;
}
static AudioObjectID findDevice (const std::string& uid)
{
    CFStringRef u = cf::cfstr (uid);
    AudioObjectID id = kAudioObjectUnknown;
    UInt32 size = sizeof (id);
    const auto a = A (kAudioPlugInPropertyTranslateUIDToDevice);
    DRV->GetPropertyData (drv, kAudioObjectPlugInObject, 0, &a, sizeof (u), &u, size, &size, &id);
    CFRelease (u);
    return id;
}
// El que faria l'amfitrió amb els canvis demanats (amb l'E/S aturada)
static int perform()
{
    auto r = host::requests;
    host::requests.clear();
    for (auto id : r) DRV->PerformDeviceConfigurationChange (drv, id, 0, nullptr);
    return (int) r.size();
}
static AudioObjectID stream (bool input)
{
    const auto v = ids (dev, kAudioDevicePropertyStreams, input ? kAudioObjectPropertyScopeInput : kAudioObjectPropertyScopeOutput);
    return v.size() == 1 ? v[0] : kAudioObjectUnknown;
}

// ---- Els clients: un procés que obre CLM ----------------------------------------------------------------------------
static OSStatus obre (UInt32 client, int pid, const char* bundle)
{
    AudioServerPlugInClientInfo info {};
    info.mClientID = client;
    info.mProcessID = pid;
    info.mIsNativeEndian = true;
    info.mBundleID = bundle != nullptr ? cf::cfstr (bundle) : nullptr;
    const OSStatus st = DRV->AddDeviceClient (drv, dev, &info);
    if (info.mBundleID != nullptr) CFRelease (info.mBundleID);
    if (st == noErr) DRV->StartIO (drv, dev, client);
    return st;
}
static void tanca (UInt32 client)
{
    DRV->StopIO (drv, dev, client);
    AudioServerPlugInClientInfo info {};
    info.mClientID = client;
    DRV->RemoveDeviceClient (drv, dev, &info);
}

// ---- L'E/S: els cicles de l'amfitrió, per a cada client -----------------------------------------------------------
static void processOutput (UInt32 client, int64_t t, int frames, const std::vector<float>& buf)
{
    AudioServerPlugInIOCycleInfo ci {};
    ci.mNominalIOBufferFrameSize = (UInt32) frames;
    ci.mOutputTime.mSampleTime = (Float64) t;
    DRV->DoIOOperation (drv, dev, stream (false), client, kAudioServerPlugInIOOperationProcessOutput, (UInt32) frames, &ci, (void*) buf.data(), nullptr);
    std::vector<float> mix (buf.size(), 0.25f);             // (la barreja de tots: el driver no la fa servir)
    DRV->DoIOOperation (drv, dev, stream (false), client, kAudioServerPlugInIOOperationWriteMix, (UInt32) frames, &ci, mix.data(), nullptr);
}
// Les entrades de CLM (l'amfitrió les llegeix una vegada per a tots, amb l'ID d'un client qualsevol)
static std::vector<float> readInput (UInt32 client, int64_t t, int frames)
{
    std::vector<float> buf ((size_t) (frames * kInputs), 99.0f);
    AudioServerPlugInIOCycleInfo ci {};
    ci.mNominalIOBufferFrameSize = (UInt32) frames;
    ci.mInputTime.mSampleTime = (Float64) t;
    DRV->DoIOOperation (drv, dev, stream (true), client, kAudioServerPlugInIOOperationReadInput, (UInt32) frames, &ci, buf.data(), nullptr);
    return buf;
}
static bool silent (const std::vector<float>& v)
{
    for (float x : v) if (x != 0.0f) return false;
    return true;
}

// Un client que envia (tx: escriu, si writing) i un que llegeix les entrades (rx), cada un amb el seu buffer. A cada hora 'now'
// de la xarxa (múltiple de 32), el que toca: tx escriu el seu buffer a now + buffer (l'hora de sortida), rx llegeix el
// seu a now - buffer (l'hora d'entrada). Es queda el que rep rx (per hora) i el tros que ha escrit tx.
struct Sim
{
    UInt32 tx = 0, rx = 0;
    int bufTx = 256, bufRx = 256, salt = 1;
    int64_t firstTx = -1, endTx = -1;                     // el que ha escrit tx: [firstTx, endTx)
    std::vector<int64_t> times;                           // les hores que ha llegit rx
    std::vector<std::vector<float>> got;                  // per a cada entrada de CLM

    void run (int64_t from, int64_t to, bool writing = true)
    {
        got.resize (kInputs);
        for (int64_t now = from; now < to; now += 32)
        {
            if (writing && now % bufTx == 0)
            {
                std::vector<float> buf ((size_t) (bufTx * kChannels));
                for (int i = 0; i < bufTx; ++i)
                    for (int c = 0; c < kChannels; ++c) buf[(size_t) (i * kChannels + c)] = sig (salt, c, now + bufTx + i);
                processOutput (tx, now + bufTx, bufTx, buf);
                if (firstTx < 0) firstTx = now + bufTx;
                endTx = now + 2 * bufTx;
            }
            if (now % bufRx == 0 && now >= bufRx)
            {
                const auto v = readInput (rx, now - bufRx, bufRx);
                for (int i = 0; i < bufRx; ++i)
                {
                    times.push_back (now - bufRx + i);
                    for (int c = 0; c < kInputs; ++c) got[(size_t) c].push_back (v[(size_t) (i * kInputs + c)]);
                }
            }
        }
    }
    // L'entrada c de CLM, comparada amb la sortida txCh de tx (-1: silenci) a cada hora. Torna quantes mostres no
    // quadren; n: quantes n'ha comparat amb so
    int check (int c, int txCh, int& n) const
    {
        int bad = 0;
        n = 0;
        for (size_t i = 0; i < times.size(); ++i)
        {
            const int64_t t = times[i];
            const bool has = txCh >= 0 && t >= firstTx && t < endTx;
            const float want = has ? sig (salt, txCh, t) : 0.0f;
            if (got[(size_t) c][i] != want) ++bad;
            if (has) ++n;
        }
        return bad;
    }
    // Les entrades que no són a la llista, en silenci
    bool silentExcept (std::initializer_list<int> routed) const
    {
        for (int c = 0; c < kInputs; ++c)
        {
            if (std::find (routed.begin(), routed.end(), c) != routed.end()) continue;
            for (float x : got[(size_t) c]) if (x != 0.0f) return false;
        }
        return true;
    }
};


#endif

// ---- El pont amb correcció de deriva (XarxaPont.h): una simulació ------------------------------------------------
// L'escriptor (fsW, que va desviat driftW) i el lector (fsR), cada un amb el seu buffer i, si cal, soroll a l'hora dels
// cicles. L'escriptor treu un sinus (canal 1; el 2, el mateix girat); cada mostra que surt es compara amb el valor
// exacte del sinus a la posició on el pont diu que ha llegit (així es mesura el remostreig, sense el llaç).
struct PontSim
{
    double fsW = 48000, fsR = 48000, driftW = 0, jitter = 0, freq = 997, pauseAt = -1;
    int bufW = 256, bufR = 512;
    bool feedForward = false;
    double maxErr = 0, ratioErr = 0;            // (des de measureFrom)
    int drops = 0, dropsLate = 0;               // (dropsLate: després de measureFrom)

    void run (double seconds, double measureFrom)
    {
        DriftBridge b;
        b.prepare (2, bufW + 2.0 * bufR + 128, fsW, fsR);
        const double tick = 1.0e9, tpfW = tick / (fsW * (1 + driftW)), tpfR = tick / fsR, trueRatio = fsW * (1 + driftW) / fsR;
        std::mt19937 rng (7);
        std::uniform_real_distribution<double> noise (-jitter * tick, jitter * tick);
        std::vector<float> in ((size_t) bufW * 2), out ((size_t) bufR * 2);
        int64_t nW = 0, nR = 0, sW = 0;         // (sW: les mostres escrites de debò; el sinus va per aquestes)
        double nextW = bufW * tpfW, nextR = bufR * tpfR;
        while (std::min (nextW, nextR) < seconds * tick)
        {
            if (nextW <= nextR)
            {
                const bool paused = pauseAt >= 0 && nextW >= pauseAt * tick && nextW < (pauseAt + 1.0) * tick;
                if (! paused)
                {
                    for (int i = 0; i < bufW; ++i)
                    {
                        const auto x = (float) (0.5 * std::sin (2 * M_PI * freq * (double) (sW + i) / fsW));
                        in[(size_t) (2 * i)] = x;
                        in[(size_t) (2 * i + 1)] = -x;
                    }
                    b.write (in.data(), bufW, 2, (double) nW * tpfW + noise (rng), tpfW);
                    sW += bufW;
                }
                nW += bufW;
                nextW += bufW * tpfW;
            }
            else
            {
                const int before = b.dropouts();
                b.read (out.data(), bufR, 2, (double) (nR + 2 * bufR) * tpfR + noise (rng), feedForward ? trueRatio : 1.0);
                const double r = b.ratio(), start = b.position() - bufR * r;
                if (nextR >= measureFrom * tick)
                {
                    dropsLate += b.dropouts() - before;
                    ratioErr = std::max (ratioErr, std::abs (r - trueRatio));
                    for (int i = 0; i < bufR; ++i)
                    {
                        const double ideal = 0.5 * std::sin (2 * M_PI * freq * (start + i * r) / fsW);
                        maxErr = std::max ({ maxErr, std::abs (out[(size_t) (2 * i)] - ideal), std::abs (out[(size_t) (2 * i + 1)] + ideal) });
                    }
                }
                nR += bufR;
                nextR += bufR * tpfR;
            }
        }
        drops = b.dropouts();
    }
};

#if defined (__APPLE__)
static void driverTests()
{
    host::storage = CFDictionaryCreateMutable (kCFAllocatorDefault, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    {
        const CFStringRef k = CFSTR ("config");                 // (la configuració de la primera versió: fora)
        CFDictionarySetValue (host::storage, k, k);
    }
    drv = (AudioServerPlugInDriverRef) ConsoleLabXarxa_Create (kCFAllocatorDefault, kAudioServerPlugInTypeUUID);
    CHECK (drv != nullptr && DRV->Initialize (drv, &host::iface) == noErr, "el driver es crea i s'inicia");
    CHECK (ConsoleLabXarxa_Create (kCFAllocatorDefault, kAudioServerPlugInDriverInterfaceUUID) == nullptr, "la fàbrica només fa drivers d'AudioServerPlugIn");
    CHECK (CFDictionaryGetCount (host::storage) == 0, "la configuració de la primera versió (un dispositiu per programa), fora");

    // ---- El dispositiu CLM ----
    dev = findDevice (kDeviceUid);
    const auto list = ids (kAudioObjectPlugInObject, kAudioPlugInPropertyDeviceList);
    const AudioObjectID cardDev = findDevice (kCardDeviceUid);
    CHECK (list.size() == 2 && list[0] == dev && list[1] == cardDev && dev != kAudioObjectUnknown, "CLM i el dispositiu del servei");
    CHECK (get<UInt32> (cardDev, kAudioDevicePropertyIsHidden) == 1 && get<UInt32> (dev, kAudioDevicePropertyIsHidden) == 0
               && get<UInt32> (cardDev, kAudioDevicePropertyDeviceCanBeDefaultDevice) == 0,
           "el del servei (CLM Targetes) és amagat i no pot ser el de sortida");
    CHECK (textOf (dev, kAudioObjectPropertyName) == "CLM" && textOf (dev, kAudioDevicePropertyDeviceUID) == kDeviceUid, "es diu CLM");
    CHECK (findDevice ("un altre") == kAudioObjectUnknown, "cap altre UID");
    CHECK (ids (kAudioObjectPlugInObject, kAudioObjectPropertyCustomPropertyInfoList).size() * sizeof (AudioObjectID)
               == 4 * sizeof (AudioServerPlugInCustomPropertyInfo), "quatre propietats pròpies (configuració, estat, rellotge i servei)");
    CHECK (get<UInt32> (dev, kAudioDevicePropertyTransportType) == kAudioDeviceTransportTypeVirtual && get<UInt32> (dev, kAudioDevicePropertyClockDomain) != 0,
           "virtual i amb domini de rellotge");
    {
        const auto fi = get<AudioStreamBasicDescription> (stream (true), kAudioStreamPropertyVirtualFormat);
        const auto fo = get<AudioStreamBasicDescription> (stream (false), kAudioStreamPropertyVirtualFormat);
        CHECK (fi.mChannelsPerFrame == kInputs && fo.mChannelsPerFrame == kChannels && fo.mSampleRate == 48000 && fo.mFormatID == kAudioFormatLinearPCM
                   && (fo.mFormatFlags & kAudioFormatFlagIsFloat) && fo.mBitsPerChannel == 32,
               "64 entrades i 64 sortides, float de 32 bits a 48 kHz");
        CHECK (get<UInt32> (stream (true), kAudioStreamPropertyDirection) == 1 && get<UInt32> (stream (false), kAudioStreamPropertyDirection) == 0,
               "la direcció dels streams");
        Boolean s1 = false, s2 = true, s3 = false;
        auto a1 = A (kPropConfig), a2 = A (kAudioObjectPropertyName), a3 = A (kAudioDevicePropertyNominalSampleRate);
        DRV->IsPropertySettable (drv, kAudioObjectPlugInObject, 0, &a1, &s1);
        DRV->IsPropertySettable (drv, dev, 0, &a2, &s2);
        DRV->IsPropertySettable (drv, dev, 0, &a3, &s3);
        CHECK (s1 && ! s2 && s3, "es poden canviar la configuració i la freqüència (el nom, no)");
    }

    // ---- La configuració validada (normalize) ----
    {
        Config c;
        c.rate = 12345;
        c.programs = { { "a", "A" }, { "a", "repetit" }, { "", "buit" }, { "b", "" } };
        c.routes = { { 0, "r", 5 }, { 0, "r", 70 }, { 1, "", 1 }, { 64, "r", 1 }, { 2, "r", 1 }, { 2, "s", 4 } };
        normalize (c);
        CHECK (c.rate == 48000, "una freqüència que no és de la llista: 48 kHz");
        CHECK (c.programs.size() == 1 && c.nameOf ("a") == "A", "els noms: sense programes buits ni repetits");
        CHECK (c.routes.size() == 2 && c.source (0)->txCh == 5 && c.source (2)->tx == "s",
               "les rutes a canals que no hi són o sense programa, fora; una sola font per entrada (la darrera)");
    }

    {
        Config c;
        c.devices = { "a", "a", cardId ("x"), "" };
        c.routes = { { 3, "r", 0, "a" }, { 3, "r", 0, "b" }, { 64, "r", 0, "a" } };
        normalize (c);
        CHECK (c.devices.size() == 1 && c.devices[0] == "a" && c.routes.size() == 1 && c.routes[0].rx == "a",
               "els dispositius propis: de programes i sense repetir; les rutes, només a les entrades que hi són");
    }

    // ---- Els programes: cada client, el seu ----
    const UInt32 cR = 1, cM = 2;                           // el REAPER i el motor del mesclador
    const int pR = 101, pM = 202;
    host::changed.clear();
    CHECK (obre (cR, pR, "com.cockos.reaper") == noErr && obre (cM, pM, "com.davidssound.consolelabmixer.motor") == noErr, "dos programes obren CLM");
    const std::string R = programOf (pR), M = programOf (pM);
    CHECK (R == "com.cockos.reaper" && M == "com.davidssound.consolelabmixer.motor" && state().clients.size() == 2,
           "cada un és un programa (pel bundle de l'app)");
    CHECK (host::saw (kAudioObjectPlugInObject, kPropState), "avisa l'amfitrió (l'estat)");
    CHECK (get<UInt32> (dev, kAudioDevicePropertyDeviceIsRunning) == 1 && ! state().clients[0].used && sources (Config(), state()).empty(),
           "l'E/S engegada; mentre no hi treuen res, no són fonts");

    // ---- El so: les sortides del REAPER a les entrades de CLM, a la mostra ----
    Config c;
    c.connect (R, 2, 0);                        // CLM IN 1 ← REAPER OUT 3
    c.connect (R, 0, 3);                        // CLM IN 4 ← REAPER OUT 1
    c.connect (M, 1, 1);                        // CLM IN 2 ← motor OUT 2
    host::changed.clear();
    CHECK (setConfig (c) == noErr && config().routes.size() == 3 && host::requests.empty(), "les rutes s'apliquen al moment (sense aturar res)");
    CHECK (host::saw (kAudioObjectPlugInObject, kPropConfig) && CFDictionaryGetCount (host::storage) == 1, "avisa l'amfitrió i es desa");
    {
        Sim s;
        s.tx = cR; s.rx = cM; s.salt = 1;
        s.run (1000000, 1000000 + 48000);
        int n0 = 0, n3 = 0;
        const int b0 = s.check (0, 2, n0), b3 = s.check (3, 0, n3);
        CHECK (b0 == 0 && b3 == 0 && n0 > 46000 && n3 > 46000, "CLM IN 1 = REAPER OUT 3 i IN 4 = OUT 1, a la mostra (%d i %d mostres; %d i %d errors)", n0, n3, b0, b3);
        CHECK (s.silentExcept ({ 0, 3 }), "les altres 62 entrades, en silenci");
    }
    {
        Sim s;                                  // buffers diferents: envia amb 1024, llegeix amb 64
        s.tx = cR; s.rx = cM; s.bufTx = 1024; s.bufRx = 64; s.salt = 2;
        s.run (2000000, 2000000 + 48000);
        int n = 0;
        const int b = s.check (0, 2, n);
        CHECK (b == 0 && n > 45000, "amb buffers diferents (1024 i 64), també a la mostra (%d mostres, %d errors)", n, b);
    }
    {
        Sim s;                                  // el motor envia (64) i el REAPER llegeix (512)
        s.tx = cM; s.rx = cR; s.bufTx = 64; s.bufRx = 512; s.salt = 3;
        s.run (3000000, 3000000 + 48000);
        int n = 0;
        const int b = s.check (1, 1, n);
        CHECK (b == 0 && n > 46000 && s.silentExcept ({ 1 }), "i a l'inrevés: CLM IN 2 = motor OUT 2, i res més (%d mostres, %d errors)", n, b);
    }

    // ---- Dos programes per la mateixa sortida: cada un a la seva entrada, i tothom llegeix el mateix ----
    {
        c.connect (M, 0, 4);                    // CLM IN 5 ← motor OUT 1 (i IN 4 ← REAPER OUT 1)
        setConfig (c);
        const int64_t t0 = 3500000;
        std::vector<float> a ((size_t) (256 * kChannels)), b ((size_t) (256 * kChannels));
        for (int i = 0; i < 256; ++i)
            for (int ch = 0; ch < kChannels; ++ch)
            {
                a[(size_t) (i * kChannels + ch)] = sig (10, ch, t0 + i);
                b[(size_t) (i * kChannels + ch)] = sig (11, ch, t0 + i);
            }
        CHECK (obre (9, 909, "com.apple.controlcenter") == noErr, "un altre procés veu CLM (sense treure-hi res)");
        processOutput (cR, t0, 256, a);
        processOutput (cM, t0, 256, b);
        const auto st = state();
        const std::vector<std::string> both { R, M };
        CHECK (st.clients.size() == 3 && st.clients[0].used && st.clients[0].running && sources (c, st) == both,
               "sona; les fonts són els que hi treuen so (el que només el veu, no)");
        tanca (9);
        const auto v = readInput (cM, t0, 256);
        int bad = 0;
        for (int i = 0; i < 256; ++i)
            if (v[(size_t) (i * kInputs + 3)] != sig (10, 0, t0 + i) || v[(size_t) (i * kInputs + 4)] != sig (11, 0, t0 + i)) ++bad;
        CHECK (bad == 0, "el REAPER i el motor treuen per la sortida 1: cada un arriba a la seva entrada (%d errors)", bad);
        CHECK (readInput (cR, t0, 256) == v && readInput (99, t0, 256) == v, "les entrades són les mateixes per a tots (també si l'ID és d'un altre)");
        c.disconnect (4);
        setConfig (c);
    }

    // ---- La font s'atura: silenci, sense repetir l'anell ----
    {
        Sim s;
        s.tx = cR; s.rx = cM; s.salt = 4;
        s.run (4000000, 4000000 + 9600);
        const int64_t end = s.endTx;
        s.run (4000000 + 9600, 4000000 + 9600 + 96000, false);   // (2 s sense escriure: l'anell fa 32768)
        int n = 0;
        const int b = s.check (0, 2, n);
        bool quiet = true;
        for (size_t i = 0; i < s.times.size(); ++i) if (s.times[i] >= end && s.got[0][i] != 0.0f) quiet = false;
        CHECK (b == 0 && quiet, "quan la font s'atura, silenci (no es repeteix l'últim tros)");
        Sim r;                                  // torna a començar al cap d'una estona curta: el forat, en silenci
        r.tx = cR; r.rx = cM; r.salt = 5;
        const int64_t again = (end + 3000) / 1024 * 1024;
        r.run (again, again + 9600);
        int rn = 0;
        CHECK (r.check (0, 2, rn) == 0 && rn > 8000, "torna a sonar, i el forat d'abans és silenci (%d mostres)", rn);
    }

    // ---- Una ruta que canvia mentre sona ----
    {
        c.connect (R, 3, 0);                    // CLM IN 1 ← REAPER OUT 4 (en lloc de la 3)
        setConfig (c);
        int sources = 0;
        for (const auto& r : config().routes) if (r.in == 0) ++sources;
        Sim s;
        s.tx = cR; s.rx = cM; s.salt = 6;
        s.run (5000000, 5000000 + 9600);
        int n = 0;
        CHECK (sources == 1 && s.check (0, 3, n) == 0 && n > 8000, "una entrada canvia de font mentre sona (n'hi ha una sola)");
    }

    // ---- Dos clients del mateix procés: el mateix programa, i se sumen ----
    {
        const UInt32 cR2 = 3;
        obre (cR2, pR, "com.cockos.reaper");
        CHECK (programOf (pR) == R && state().clients.size() == 3, "un segon client del REAPER: el mateix programa");
        const int64_t t0 = 5500000;
        for (int64_t t = t0; t < t0 + 4096; t += 256)
        {
            std::vector<float> a ((size_t) (256 * kChannels)), b ((size_t) (256 * kChannels));
            for (int i = 0; i < 256; ++i)
                for (int ch = 0; ch < kChannels; ++ch)
                {
                    a[(size_t) (i * kChannels + ch)] = sig (10, ch, t + i);
                    b[(size_t) (i * kChannels + ch)] = sig (11, ch, t + i);
                }
            processOutput (cR, t, 256, a);
            processOutput (cR2, t, 256, b);
        }
        const auto v = readInput (cM, t0, 4096);
        int bad = 0;
        for (int i = 0; i < 4096; ++i) if (v[(size_t) (i * kInputs)] != sig (10, 3, t0 + i) + sig (11, 3, t0 + i)) ++bad;
        CHECK (bad == 0, "el que treuen tots dos arriba sumat (%d errors)", bad);
        tanca (cR2);
    }

    // ---- Una segona còpia de l'app (un altre procés): un altre programa ----
    {
        obre (4, 303, "com.cockos.reaper");
        CHECK (programOf (303) == "com.cockos.reaper #2", "una segona còpia del REAPER és \"... #2\"");
        std::vector<float> buf ((size_t) (256 * kChannels), 0.5f);
        processOutput (4, 5600000, 256, buf);
        CHECK (silent (readInput (cM, 5600000, 256)), "i el que treu no va per les rutes de la primera");
    }

    // ---- El REAPER es tanca i torna: les rutes hi són ----
    {
        tanca (cR);
        CHECK (silent (readInput (cM, 5700000, 256)) && programOf (pR).empty() && config().routes.size() == 3,
               "es tanca: el que treia ja no arriba (silenci); les rutes es queden");
        obre (5, 404, "com.cockos.reaper");
        Sim s;
        s.tx = 5; s.rx = cM; s.salt = 7;
        s.run (6000000, 6000000 + 9600);
        int n = 0;
        CHECK (programOf (404) == R && s.check (0, 3, n) == 0 && n > 8000, "torna a obrir CLM: és el mateix programa, i les seves sortides tornen a anar on anaven");
        tanca (5);
        obre (cR, pR, "com.cockos.reaper");
    }
    {
        obre (9, getpid(), nullptr);
        CHECK (programOf (getpid()) == "xarxa_tests", "un procés sense bundle: pel nom del procés");
        tanca (9);
    }

    // ---- Molts programes al llarg del temps (més dels que hi caben alhora): els que ja no hi són deixen lloc ----
    {
        for (int i = 0; i < 300; ++i)
        {
            obre ((UInt32) (100 + i), 1000 + i, ("app.n" + std::to_string (i)).c_str());
            tanca ((UInt32) (100 + i));
        }
        obre (500, 2000, "app.final");
        c.connect ("app.final", 0, 5);           // CLM IN 6 ← app.final OUT 1
        setConfig (c);
        Sim s;
        s.tx = 500; s.rx = cM; s.salt = 8;
        s.run (6500000, 6500000 + 9600);
        int n = 0;
        Sim r;
        r.tx = cR; r.rx = cM; r.salt = 9;
        r.run (6600000, 6600000 + 9600);
        int rn = 0;
        CHECK (s.check (5, 0, n) == 0 && n > 8000 && r.check (0, 3, rn) == 0 && rn > 8000,
               "després de 300 programes, un de nou sona per la seva ruta, i el REAPER, per la seva");
        tanca (500);
        c.disconnect (5);
        setConfig (c);
    }

    // ---- El nom d'un programa ----
    {
        c.setName (R, "Reproductor");
        setConfig (c);
        CHECK (config().nameOf (R) == "Reproductor" && config().routes.size() == 3, "un nom per al REAPER (les rutes, igual)");
    }

    // ---- El rellotge i la freqüència ----
    {
        Float64 s1 = 0, s2 = 0;
        UInt64 h1 = 0, h2 = 0, seed = 0, seed2 = 0;
        DRV->GetZeroTimeStamp (drv, dev, cR, &s1, &h1, &seed);
        DRV->GetZeroTimeStamp (drv, dev, cM, &s2, &h2, &seed2);
        if (s2 != s1) DRV->GetZeroTimeStamp (drv, dev, cR, &s1, &h1, &seed);      // (si just ha passat una marca)
        CHECK (s1 == s2 && h1 == h2 && seed == seed2 && std::fmod (s1, 16384) == 0 && h1 <= mach_absolute_time(),
               "el rellotge: la mateixa marca per a tots els clients");
        const Float64 rate = 96000;
        const auto a = A (kAudioDevicePropertyNominalSampleRate);
        const Float64 bad = 12345;
        CHECK (DRV->SetPropertyData (drv, dev, 0, &a, 0, nullptr, sizeof (bad), &bad) != noErr, "una freqüència que no hi és, no");
        CHECK (DRV->SetPropertyData (drv, dev, 0, &a, 0, nullptr, sizeof (rate), &rate) == noErr && host::requests.size() == 2 && host::requests[0] == dev && host::requests[1] == cardDev,
               "canviar la freqüència es demana a l'amfitrió (per als dos dispositius)");
        // L'amfitrió els reconfigura d'un en un, i compara cada un abans i després: el que encara no ha fet no ha de
        // tenir ja la nova (si no, no el refaria i es quedaria amb el format vell: el servei no hi podia tornar a engegar)
        const Float64 old = get<Float64> (cardDev, kAudioDevicePropertyNominalSampleRate);
        DRV->PerformDeviceConfigurationChange (drv, dev, 0, nullptr);
        host::requests.erase (host::requests.begin());
        CHECK (get<Float64> (dev, kAudioDevicePropertyNominalSampleRate) == 96000 && old != 96000
                   && get<Float64> (cardDev, kAudioDevicePropertyNominalSampleRate) == old,
               "cada dispositiu canvia de freqüència quan l'amfitrió el reconfigura a ell (no abans)");
        perform();
        Float64 s3 = 0;
        UInt64 h3 = 0, seed3 = 0;
        DRV->GetZeroTimeStamp (drv, dev, cR, &s3, &h3, &seed3);
        CHECK (get<Float64> (dev, kAudioDevicePropertyNominalSampleRate) == 96000 && config().rate == 96000
                   && get<AudioStreamBasicDescription> (stream (true), kAudioStreamPropertyVirtualFormat).mSampleRate == 96000,
               "a 96 kHz (i el format dels streams)");
        CHECK (seed3 > seed && s3 > s1, "el rellotge nou avisa del salt (seed) i l'hora no torna enrere");
    }

    // ---- El que es desa: com si el coreaudiod tornés a carregar el driver ----
    {
        const Config before = config();
        ConsoleLabXarxa_ResetForTests();
        const Config after = config();
        bool same = after.routes.size() == before.routes.size() && after.rate == 96000 && after.nameOf (R) == "Reproductor";
        for (size_t i = 0; same && i < after.routes.size(); ++i)
            same = after.routes[i].in == before.routes[i].in && after.routes[i].tx == before.routes[i].tx && after.routes[i].txCh == before.routes[i].txCh;
        CHECK (same && state().clients.empty(), "en tornar a carregar-se, les mateixes rutes, noms i freqüència");
        obre (cR, pR, "com.cockos.reaper");
        obre (cM, pM, "com.davidssound.consolelabmixer.motor");
        Sim s;
        s.tx = cR; s.rx = cM; s.salt = 10;
        s.run (9000000, 9000000 + 9600);
        int n = 0;
        CHECK (s.check (0, 3, n) == 0 && n > 8000, "i quan els programes tornen a obrir CLM, sonen");
    }

    // ---- Oblidar un programa ----
    {
        c = config();
        c.forget (R);
        setConfig (c);
        CHECK (config().routes.size() == 1 && config().source (1)->tx == M && config().programs.empty(),
               "oblidar el REAPER: les seves rutes i el seu nom, fora (les del motor es queden)");
        std::vector<float> buf ((size_t) (256 * kChannels), 0.5f);
        processOutput (cR, 9100000, 256, buf);
        CHECK (silent (readInput (cM, 9100000, 256)), "i ja no arriba enlloc");
    }

    // ---- Les targetes: la configuració validada ----
    {
        Config k;
        k.cards = { { "a", "", 70, 2 }, { "a", "repetida", 1, 1 }, { "", "buida", 1, 1 }, { "b", "B", 64, 64 }, { "c", "C", 64, 64 },
                    { "d", "D", 64, 64 }, { "e", "E", 64, 64 } };
        k.master = "e";
        k.routes = { { 0, cardId ("e"), 0 }, { 0, cardId ("a"), 63 }, { 2, "r", 0, cardId ("a") }, { 1, "r", 0, cardId ("a") } };
        normalize (k);
        CHECK (k.cards.size() == 4 && k.cards[0].inputs == 64 && k.cards[0].name == "a" && k.master.empty(),
               "les targetes: sense UID buits ni repetits, de 0 a 64 canals, les que hi caben (256 en total); la mestra, una d'aquestes");
        CHECK (k.routes.size() == 2 && k.source (0)->tx == cardId ("a") && k.source (1, cardId ("a")) != nullptr,
               "les rutes de targetes que no hi són o a canals que no tenen, fora");
    }

    // ---- Les targetes a la xarxa: el servei les passa pel dispositiu amagat ----
    const std::string uA = "TARGETA-A", uB = "TARGETA-B", KA = cardId (uA), KB = cardId (uB);
    {
        c = config();
        c.cards = { { uA, "Scarlett", 4, 6 }, { uB, "Babyface", 2, 2 } };
        c.connect (KA, 2, 9);                   // CLM IN 10 ← Scarlett IN 3
        c.connect (M, 0, 0, KA);                // Scarlett OUT 1 ← motor OUT 1
        c.connect (KB, 1, 1, KA);               // Scarlett OUT 2 ← Babyface IN 2
        c.connect (KA, 0, 1, KB);               // Babyface OUT 2 ← Scarlett IN 1
        CHECK (setConfig (c) == noErr && config().cards.size() == 2 && config().routes.size() == 5, "dues targetes a la xarxa, amb rutes d'anada i de tornada");
        const UInt32 cS = 900;                  // (el servei)
        AudioServerPlugInClientInfo info {};
        info.mClientID = cS;
        info.mProcessID = 950;
        DRV->AddDeviceClient (drv, cardDev, &info);
        DRV->StartIO (drv, cardDev, cS);
        const auto ins = ids (cardDev, kAudioDevicePropertyStreams, kAudioObjectPropertyScopeInput);
        const auto outs = ids (cardDev, kAudioDevicePropertyStreams, kAudioObjectPropertyScopeOutput);
        CHECK (state().clients.size() == 2 && get<UInt32> (cardDev, kAudioDevicePropertyDeviceIsRunning) == 1 && ins.size() == 1 && outs.size() == 1
                   && get<AudioStreamBasicDescription> (ins[0], kAudioStreamPropertyVirtualFormat).mChannelsPerFrame == 256,
               "el servei no és cap programa; el dispositiu amagat té 256 entrades i 256 sortides, i sona");
        // El servei treu les entrades de les targetes (la Scarlett, des de la 1; la Babyface, des de la 5), i el motor, la seva sortida 1
        const int64_t t0 = 12000000;
        std::vector<float> svc ((size_t) (256 * 256), 0.0f), mot ((size_t) (256 * kChannels), 0.0f);
        for (int i = 0; i < 256; ++i)
        {
            for (int ch = 0; ch < 4; ++ch) svc[(size_t) (i * 256 + ch)] = sig (20, ch, t0 + i);
            for (int ch = 0; ch < 2; ++ch) svc[(size_t) (i * 256 + 4 + ch)] = sig (21, ch, t0 + i);
            mot[(size_t) (i * kChannels)] = sig (22, 0, t0 + i);
        }
        AudioServerPlugInIOCycleInfo ci {};
        ci.mOutputTime.mSampleTime = (Float64) t0;
        ci.mInputTime.mSampleTime = (Float64) t0;
        DRV->DoIOOperation (drv, cardDev, outs[0], cS, kAudioServerPlugInIOOperationProcessOutput, 256, &ci, svc.data(), nullptr);
        processOutput (cM, t0, 256, mot);
        const auto v = readInput (cM, t0, 256);
        std::vector<float> h ((size_t) (256 * 256), 99.0f);
        DRV->DoIOOperation (drv, cardDev, ins[0], cS, kAudioServerPlugInIOOperationReadInput, 256, &ci, h.data(), nullptr);
        int bad = 0, badH = 0, loud = 0;
        for (int i = 0; i < 256; ++i)
        {
            if (v[(size_t) (i * kInputs + 9)] != sig (20, 2, t0 + i)) ++bad;
            if (h[(size_t) (i * 256)] != sig (22, 0, t0 + i) || h[(size_t) (i * 256 + 1)] != sig (21, 1, t0 + i)
                || h[(size_t) (i * 256 + 6 + 1)] != sig (20, 0, t0 + i)) ++badH;
            for (int ch = 0; ch < 256; ++ch) if (ch != 0 && ch != 1 && ch != 7 && h[(size_t) (i * 256 + ch)] != 0.0f) ++loud;
        }
        CHECK (bad == 0, "les entrades d'una targeta, a les entrades de CLM (Scarlett IN 3 → CLM IN 10), a la mostra");
        CHECK (badH == 0 && loud == 0, "i a les sortides de les targetes: d'un programa, d'una altra targeta i de la mateixa (la resta, silenci)");
        auto k = config();
        k.removeCard (uB);
        setConfig (k);
        CHECK (config().cards.size() == 1 && config().routes.size() == 3, "treure una targeta: les seves rutes, fora");
        DRV->StopIO (drv, cardDev, cS);
        DRV->RemoveDeviceClient (drv, cardDev, &info);
    }

    // ---- El dispositiu propi d'un programa: les seves entrades ----
    {
        host::changed.clear();
        c = config();
        c.setName (R, "REAPER");
        c.setDevice (R, true);
        c.connect (M, 0, 2, R);                 // REAPER IN 3 ← motor OUT 1 (pel dispositiu del REAPER)
        c.connect (R, 1, 5);                    // CLM IN 6 ← REAPER OUT 2
        CHECK (setConfig (c) == noErr && config().hasDevice (R) && config().source (2, R) != nullptr, "el REAPER, amb dispositiu propi, i una ruta a les seves entrades");
        const AudioObjectID own = findDevice (ownDeviceUid (R));
        const auto ins = ids (own, kAudioDevicePropertyStreams, kAudioObjectPropertyScopeInput);
        const auto outs = ids (own, kAudioDevicePropertyStreams, kAudioObjectPropertyScopeOutput);
        CHECK (own != kAudioObjectUnknown && ids (kAudioObjectPlugInObject, kAudioPlugInPropertyDeviceList).size() == 3
                   && textOf (own, kAudioObjectPropertyName) == "CLM · REAPER" && ins.size() == 1 && outs.size() == 1
                   && get<AudioStreamBasicDescription> (ins[0], kAudioStreamPropertyVirtualFormat).mChannelsPerFrame == (UInt32) kChannels
                   && host::saw (kAudioObjectPlugInObject, kAudioPlugInPropertyDeviceList),
               "apareix el dispositiu «CLM · REAPER» (64 entrades i 64 sortides), i l'amfitrió se n'assabenta");
        // El REAPER l'obre (el mateix procés que té CLM obert: el mateix programa) i hi treu la sortida 2
        const UInt32 cO = 30;
        AudioServerPlugInClientInfo info {};
        info.mClientID = cO;
        info.mProcessID = pR;
        info.mIsNativeEndian = true;
        info.mBundleID = cf::cfstr ("com.cockos.reaper");
        DRV->AddDeviceClient (drv, own, &info);
        CFRelease (info.mBundleID);
        DRV->StartIO (drv, own, cO);
        int ofR = 0;
        for (const auto& cl : state().clients) if (cl.pid == pR && cl.program == R) ++ofR;
        CHECK (ofR == 2 && get<UInt32> (own, kAudioDevicePropertyDeviceIsRunning) == 1, "el REAPER, des dels dos dispositius, és el mateix programa");
        const int64_t t0 = 13000000;
        std::vector<float> mot ((size_t) (256 * kChannels), 0.0f), rea ((size_t) (256 * kChannels), 0.0f);
        for (int i = 0; i < 256; ++i)
        {
            mot[(size_t) (i * kChannels)] = sig (30, 0, t0 + i);
            rea[(size_t) (i * kChannels + 1)] = sig (31, 1, t0 + i);
        }
        AudioServerPlugInIOCycleInfo ci {};
        ci.mOutputTime.mSampleTime = (Float64) t0;
        ci.mInputTime.mSampleTime = (Float64) t0;
        processOutput (cM, t0, 256, mot);
        DRV->DoIOOperation (drv, own, outs[0], cO, kAudioServerPlugInIOOperationProcessOutput, 256, &ci, rea.data(), nullptr);
        std::vector<float> h ((size_t) (256 * kChannels), 99.0f);
        DRV->DoIOOperation (drv, own, ins[0], cO, kAudioServerPlugInIOOperationReadInput, 256, &ci, h.data(), nullptr);
        const auto v = readInput (cM, t0, 256);
        int bad = 0, loud = 0;
        for (int i = 0; i < 256; ++i)
        {
            if (h[(size_t) (i * kChannels + 2)] != sig (30, 0, t0 + i) || v[(size_t) (i * kInputs + 5)] != sig (31, 1, t0 + i)) ++bad;
            for (int ch = 0; ch < kChannels; ++ch) if (ch != 2 && h[(size_t) (i * kChannels + ch)] != 0.0f) ++loud;
        }
        CHECK (bad == 0 && loud == 0, "les seves entrades: el motor a la 3 (la resta, silenci); i el que treu pel seu dispositiu, a CLM IN 6");
        host::changed.clear();
        c = config();
        c.setName (R, "DAW");
        setConfig (c);
        CHECK (textOf (own, kAudioObjectPropertyName) == "CLM · DAW" && host::saw (own, kAudioObjectPropertyName), "si el programa canvia de nom, el dispositiu també");
        c.setDevice (R, false);
        c.setName (R, {});
        setConfig (c);
        ofR = 0;
        for (const auto& cl : state().clients) if (cl.pid == pR) ++ofR;
        CHECK (findDevice (ownDeviceUid (R)) == kAudioObjectUnknown && ids (kAudioObjectPlugInObject, kAudioPlugInPropertyDeviceList).size() == 2
                   && config().source (2, R) == nullptr && ofR == 1,
               "treure-li el dispositiu: desapareix, amb les rutes a les seves entrades i el client que l'havia obert");
    }

    // ---- El rellotge de la targeta mestra ----
    {
        auto setPlist = [] (AudioObjectPropertySelector sel, CFPropertyListRef p) {
            const auto a = A (sel);
            const OSStatus st = DRV->SetPropertyData (drv, kAudioObjectPlugInObject, 0, &a, 0, nullptr, sizeof (p), &p);
            CFRelease (p);
            return st;
        };
        mach_timebase_info_data_t tb {};
        mach_timebase_info (&tb);
        const double nominal = 1.0e9 * tb.denom / tb.numer / 96000.0;
        Float64 z0 = 0;
        UInt64 h0 = 0, seed0 = 0;
        DRV->GetZeroTimeStamp (drv, dev, cM, &z0, &h0, &seed0);
        Lock l { uA, 7000000, 123456, (double) mach_absolute_time(), nominal * (1.0 + 50.0e-6) };
        CHECK (setPlist (kPropClock, cf::toPlist (l)) == noErr && state().clock == uA, "la xarxa segueix la targeta mestra");
        Float64 z = 0;
        UInt64 h = 0, seed = 0;
        DRV->GetZeroTimeStamp (drv, dev, cM, &z, &h, &seed);
        const double want = l.host + (z - (l.sample + l.offset)) * l.ticksPerFrame;
        CHECK (seed == seed0 + 1 && std::fmod (z, 16384) == 0 && std::abs ((double) h - want) <= 1.0 && h <= mach_absolute_time(),
               "les marques: a múltiples de 16384, a l'hora de la targeta (+ offset), i una línia de temps nova");
        l.sample += 4800;
        l.host += 4800 * l.ticksPerFrame;
        Float64 z2 = 0;
        UInt64 h2 = 0, seed2 = 0;
        setPlist (kPropClock, cf::toPlist (l));
        DRV->GetZeroTimeStamp (drv, dev, cM, &z2, &h2, &seed2);
        CHECK (seed2 == seed, "les correccions de cada poc no la tornen a començar");
        Lock bad = l;
        bad.ticksPerFrame = nominal * 1.02;
        CHECK (setPlist (kPropClock, cf::toPlist (bad)) != noErr, "una deriva de més de l'1%%, no");
        Float64 z3 = 0;
        UInt64 h3 = 0, seed3 = 0;
        CHECK (setPlist (kPropClock, cf::toPlist (Lock {})) == noErr && state().clock.empty(), "sense mestra: el rellotge intern");
        DRV->GetZeroTimeStamp (drv, dev, cM, &z3, &h3, &seed3);
        CHECK (seed3 == seed + 1 && z3 >= z2, "(una línia de temps nova, que no torna enrere)");

        ServiceState sv;
        sv.time = 1234;
        sv.cards = { { uA, true, true, 1.00002, 3, "" } };
        host::changed.clear();
        CFPropertyListRef p = get<CFPropertyListRef> (kAudioObjectPlugInObject, kPropService);
        CFRelease (p);
        setPlist (kPropService, cf::toPlist (sv));
        p = get<CFPropertyListRef> (kAudioObjectPlugInObject, kPropService);
        ServiceState back;
        cf::fromPlist (p, back);
        CFRelease (p);
        CHECK (back.time == 1234 && back.cards.size() == 1 && back.cards[0].dropouts == 3 && host::saw (kAudioObjectPlugInObject, kPropService),
               "l'estat del servei: el desa el driver i n'avisa (per al gestor)");
    }

}
#endif

// ---- El filtre de l'hora dels cicles (XarxaPont.h: TimeFilter) ------------------------------------------------------
// Una targeta (desviada drift) que fa cicles de n mostres, i l'hora en què arriben: la de debò, més una latència fixa i
// soroll (±jitter). El filtre n'ha de treure la recta: l'hora de cada cicle i els ticks per mostra.
struct FilterSim
{
    double tps = 1.0e7, rate = 48000, drift = 0, jitter = 0, gapAt = -1;
    int n = 480;
    double maxErr = 0, tpfMean = 0, tpfMax = 0; // (des de measureFrom) l'hora (s); els ticks per mostra (relatiu): la
    int restarts = 0;                           // mitjana (si s'hi acosta) i el pitjor (com balla)

    void run (double seconds, double measureFrom)
    {
        TimeFilter f;
        f.reset (tps, rate);
        std::mt19937 rng (11);
        std::uniform_real_distribution<double> noise (-jitter * tps, jitter * tps);
        const double tpf = tps / (rate * (1 + drift)), latency = 0.003 * tps, start = 123.0 * tps;
        int64_t count = 0;
        double gap = 0, sum = 0;
        int measured = 0;
        bool gapped = false;
        while ((double) count * tpf / tps < seconds)
        {
            count += n;
            const double secs = (double) count * tpf / tps;
            if (gapAt >= 0 && ! gapped && secs >= gapAt) { gap = 0.2 * tps; gapped = true; }     // (la targeta s'atura 200 ms)
            const double truth = start + (double) count * tpf + gap + latency;
            const double t = f.update (truth + noise (rng), n);
            if (secs >= measureFrom)
            {
                maxErr = std::max (maxErr, std::abs (t - truth) / tps);
                const double e = f.ticksPerFrame() / tpf - 1.0;
                tpfMax = std::max (tpfMax, std::abs (e));
                sum += e;
                ++measured;
            }
        }
        tpfMean = measured > 0 ? std::abs (sum / measured) : 1.0;
        restarts = f.restartCount();
    }
};

// (El ball dels ticks per mostra, unes desenes de ppm amb molt soroll, no fa res: el servei passa el rellotge cada
// 100 ms, i 50 ppm en 100 ms són 5 µs. El que compta és l'hora, i que la mitjana no se n'allunyi)
static void timeFilterTests()
{
    FilterSim z;                                // sense soroll: exacte
    z.drift = 80.0e-6;
    z.run (30, 10);
    CHECK (z.restarts == 0 && z.maxErr < 1.0e-6 && z.tpfMax < 1.0e-7, "el filtre de l'hora: sense soroll, la recta exacta (+80 ppm)");
    FilterSim a;                                // WASAPI: 10 ms, ±1 ms de soroll, +80 ppm
    a.drift = 80.0e-6;
    a.jitter = 1.0e-3;
    a.run (60, 20);
    CHECK (a.restarts == 0 && a.maxErr < 2.5e-4 && a.tpfMean < 5.0e-6 && a.tpfMax < 1.0e-4,
           "cicles de 10 ms amb ±1 ms de soroll i +80 ppm → l'hora a %.0f µs com a molt; el rellotge, %.1f ppm de mitjana (balla %.0f)",
           a.maxErr * 1e6, a.tpfMean * 1e6, a.tpfMax * 1e6);
    FilterSim b;                                // ASIO: 128 mostres, ±150 µs, -200 ppm
    b.n = 128;
    b.drift = -200.0e-6;
    b.jitter = 150.0e-6;
    b.run (40, 15);
    CHECK (b.restarts == 0 && b.maxErr < 3.0e-5 && b.tpfMean < 2.0e-6 && b.tpfMax < 1.0e-5,
           "cicles de 128 mostres amb ±150 µs i -200 ppm → %.0f µs; %.1f ppm (balla %.1f)", b.maxErr * 1e6, b.tpfMean * 1e6, b.tpfMax * 1e6);
    FilterSim c;                                // la targeta s'atura: torna a començar, i es retroba
    c.drift = 30.0e-6;
    c.jitter = 0.5e-3;
    c.gapAt = 10;
    c.run (60, 30);
    CHECK (c.restarts == 1 && c.maxErr < 2.5e-4 && c.tpfMean < 5.0e-6, "si la targeta s'atura, el filtre torna a començar (%d) i es retroba (%.0f µs)",
           c.restarts, c.maxErr * 1e6);
}

// ---- La configuració com a text (XarxaText.h) ---------------------------------------------------------------------
static void textTests()
{
    Config c;
    c.rate = 96000;
    c.programs = { { "reaper", "REAPER \"x64\" · gravació" }, { "Console Lab Mixer Motor", "Motor\\1\n" } };
    c.cards = { { "ASIO:Focusrite USB ASIO", "Scarlett 18i20", 18, 20 }, { "WASAPI:out:Altaveus (Realtek)", "Altaveus", 0, 2 } };
    c.master = "ASIO:Focusrite USB ASIO";
    c.devices = { "reaper" };
    c.connect ("reaper", 3, 7);
    c.connect (cardId ("ASIO:Focusrite USB ASIO"), 0, 1, cardId ("WASAPI:out:Altaveus (Realtek)"));
    c.connect ("Console Lab Mixer Motor", 1, 2, "reaper");
    const char* const locales[] = { "ca_ES.UTF-8", "de_DE.UTF-8", "fr_FR.UTF-8", "de_DE", "German" };
    bool comma = false;
    for (const char* l : locales) if (std::setlocale (LC_NUMERIC, l) != nullptr) { comma = true; break; }     // (una coma decimal)
    const std::string t = text::toText (c);
    Config b;
    const bool ok = text::fromText (t, b);
    std::setlocale (LC_NUMERIC, "C");
    bool same = ok && b.rate == c.rate && b.master == c.master && b.devices == c.devices && b.programs.size() == 2 && b.cards.size() == 2
             && b.routes.size() == 3;
    for (size_t i = 0; same && i < 2; ++i)
        same = b.programs[i].id == c.programs[i].id && b.programs[i].name == c.programs[i].name && b.cards[i].uid == c.cards[i].uid
            && b.cards[i].name == c.cards[i].name && b.cards[i].inputs == c.cards[i].inputs && b.cards[i].outputs == c.cards[i].outputs;
    for (size_t i = 0; same && i < 3; ++i)
        same = b.routes[i].in == c.routes[i].in && b.routes[i].tx == c.routes[i].tx && b.routes[i].txCh == c.routes[i].txCh && b.routes[i].rx == c.routes[i].rx;
    CHECK (same, "la configuració com a text: va i torna igual (accents, cometes, salts de línia%s)", comma ? ", amb un locale de coma decimal" : "");

    ServiceState s;
    s.time = 12345.678;
    s.cards = { { "ASIO:X", true, true, 1.0000234, 7, "no va a 96000 Hz" } };
    s.hardware = { { "ASIO:X", "X", -1, -1 }, { "WASAPI:in:Micro", "Micro", 2, 0 } };
    ServiceState v;
    CHECK (text::fromText (text::toText (s), v) && std::abs (v.time - s.time) < 1e-9 && v.cards.size() == 1 && std::abs (v.cards[0].ratio - s.cards[0].ratio) < 1e-12
           && v.cards[0].dropouts == 7 && v.cards[0].error == s.cards[0].error && v.hardware.size() == 2 && v.hardware[0].inputs == -1 && v.hardware[1].inputs == 2,
           "l'estat del servei com a text, amb les targetes de l'ordinador (-1 canals: no se sap)");

    Config x;
    std::string deep (100, '[');
    CHECK (! text::fromText ("{\"rate\": 48000, \"routes\": [", x) && ! text::fromText ("no", x) && ! text::fromText (deep, x)
           && text::fromText ("{\"rate\":4.41e4,\"programs\":[{\"id\":\"a\\u00e0\\ud83c\\udfb5\",\"name\":\"n\"}]}", x) && x.rate == 44100
           && x.programs.size() == 1 && x.programs[0].id == "a\xC3\xA0\xF0\x9F\x8E\xB5",
           "un text dolent no es llegeix (ni un de massa fondo); els \\u i els exponents, sí");
}

// ---- La xarxa de Windows (XarxaComu.h), en un bloc de memòria normal ----------------------------------------------
// Els clients escriuen les seves sortides a now + buffer i el que llegeix, les seves entrades a now - buffer (com
// l'ASIO: cada un al seu ritme, a múltiples del seu buffer).
struct ComuSim
{
    comu::Shared& s;
    struct Writer { int slot; int buf; int salt; int64_t first = -1, end = -1; bool writing = true; };
    std::vector<Writer*> writers;
    int readBase = 0, bufR = 256, count = kInputs;
    std::vector<int64_t> times;
    std::vector<std::vector<float>> got;

    void run (int64_t from, int64_t to)
    {
        got.assign ((size_t) count, {});
        times.clear();
        std::vector<float> buf;
        for (int64_t now = from; now < to; now += 32)
        {
            for (auto* w : writers)
                if (w->writing && now % w->buf == 0)
                {
                    const int64_t t0 = now + w->buf;
                    comu::write (s, w->slot, t0, w->buf, 1000, [&] (int c, int i) { return sig (w->salt, c, t0 + i); });
                    if (w->first < 0) w->first = t0;
                    w->end = t0 + w->buf;
                }
            if (now % bufR == 0 && now - bufR >= from)
            {
                buf.assign ((size_t) bufR * (size_t) count, 99.0f);
                comu::fill (s, readBase, count, now - bufR, bufR, [&] (int d) { return comu::Out { buf.data() + d, count }; });
                for (int i = 0; i < bufR; ++i)
                {
                    times.push_back (now - bufR + i);
                    for (int c = 0; c < count; ++c) got[(size_t) c].push_back (buf[(size_t) i * (size_t) count + (size_t) c]);
                }
            }
        }
    }
    // L'entrada c, comparada amb el que hi havien d'enviar (la suma de les fonts: escriptor, canal). Torna quantes no
    // quadren; n, quantes n'ha comparat amb so
    int check (int c, std::vector<std::pair<const Writer*, int>> from, int& n) const
    {
        int bad = 0;
        n = 0;
        for (size_t i = 0; i < times.size(); ++i)
        {
            const int64_t t = times[i];
            float want = 0;
            bool has = false;
            for (const auto& [w, ch] : from)
                if (t >= w->first && t < w->end) { want += sig (w->salt, ch, t); has = true; }
            if (got[(size_t) c][i] != want) ++bad;
            if (has) ++n;
        }
        return bad;
    }
    bool silentExcept (std::initializer_list<int> routed) const
    {
        for (int c = 0; c < count; ++c)
        {
            if (std::find (routed.begin(), routed.end(), c) != routed.end()) continue;
            for (float x : got[(size_t) c]) if (x != 0.0f) return false;
        }
        return true;
    }
};

static void comuTests()
{
    using namespace comu;
    const double tps = 1.0e7;
    double now = 5000.0 * tps;
    std::unique_ptr<void, decltype (&std::free)> mem (std::calloc (1, kSize), &std::free);
    auto& s = *(Shared*) mem.get();
    Config saved;
    saved.rate = 48000;
    saved.connect ("reaper", 0, 5);             // (una ruta d'una altra vegada: REAPER OUT 1 → CLM IN 6)
    const bool first = attach (mem.get(), saved, now, tps);
    const bool again = attach (mem.get(), Config {}, now, tps);
    Clock c0;
    CHECK (first && again && config (s).routes.size() == 1 && clock (s, c0) && c0.seed == 1 && c0.rate == 48000,
           "Windows: el primer que obre la xarxa la prepara (amb la configuració desada); els altres la troben feta (%.1f MB)", kSize / 1048576.0);
    {
        std::unique_ptr<void, decltype (&std::free)> other (std::calloc (1, sizeof (uint32_t) * 2), &std::free);
        ((uint32_t*) other.get())[0] = kMagic;
        ((uint32_t*) other.get())[1] = kVersion + 1;
        CHECK (! attach (other.get(), saved, now, tps), "la d'una altra versió, no");
    }

    // Tres processos: el REAPER (dos clients: dos ASIO dins el mateix procés), el motor i una segona còpia del REAPER
    uint64_t gA = 0, gA2 = 0, gB = 0, gC = 0;
    const int a = open (s, 100, 7, "reaper", gA), a2 = open (s, 100, 7, "reaper", gA2), b = open (s, 200, 7, "Console Lab Mixer Motor", gB),
              cc = open (s, 300, 9, "reaper", gC);
    State st = state (s, now, tps);
    auto programOf = [&] (int pid) { for (const auto& x : state (s, now, tps).clients) if (x.pid == pid) return x.program; return std::string(); };
    CHECK (a >= 0 && a2 >= 0 && b >= 0 && cc >= 0 && st.clients.size() == 4 && programOf (100) == "reaper" && programOf (200) == "Console Lab Mixer Motor"
           && programOf (300) == "reaper #2" && s.slots[a].program.load() == s.slots[a2].program.load(),
           "cada procés és un programa (el nom de l'executable; la segona còpia, \"reaper #2\"), i dos clients del mateix procés, el mateix");

    // El so: el REAPER (buffer de 128) i el motor (512) cap a les entrades de CLM; qui llegeix, amb 256
    Config cfg = config (s);
    cfg.connect ("Console Lab Mixer Motor", 0, 0);
    cfg.connect ("Console Lab Mixer Motor", 1, 1);
    cfg.connect ("reaper #2", 2, 9);
    const std::string saveText = apply (s, cfg, now, tps);
    Config back;
    CHECK (! saveText.empty() && text::fromText (saveText, back) && back.routes.size() == 4 && s.configGen.load() == 2, "les rutes s'apliquen (i el text que es desa)");
    ComuSim sim { s };
    ComuSim::Writer wA { a, 128, 1 }, wA2 { a2, 128, 2 }, wB { b, 512, 3 }, wC { cc, 64, 4 };
    sim.writers = { &wA, &wA2, &wB, &wC };
    sim.run (100000, 140000);
    int n5 = 0, n0 = 0, n1 = 0, n9 = 0;
    const int b5 = sim.check (5, { { &wA, 0 }, { &wA2, 0 } }, n5), b0 = sim.check (0, { { &wB, 0 } }, n0), b1 = sim.check (1, { { &wB, 1 } }, n1),
              b9 = sim.check (9, { { &wC, 2 } }, n9);
    CHECK (b5 == 0 && n5 > 30000, "REAPER OUT 1 → CLM IN 6: els dos clients del procés, sumats, a la mostra (%d mostres, %d que no quadren)", n5, b5);
    CHECK (b0 == 0 && b1 == 0 && n0 > 30000 && n1 > 30000 && b9 == 0 && n9 > 30000 && sim.silentExcept ({ 0, 1, 5, 9 }),
           "el motor (buffer de 512) → CLM IN 1-2 i la segona còpia (64) → CLM IN 10, cada un el seu; la resta, silenci");

    // La font s'atura: silenci (no es repeteix l'anell); i torna
    wB.writing = false;
    sim.run (140000, 160000);
    int nb = 0;
    const int bb = sim.check (0, { { &wB, 0 } }, nb);
    CHECK (bb == 0 && nb < 1024, "si el motor s'atura, a CLM IN 1 hi ha silenci (%d mostres del final)", nb);
    wB.writing = true;
    wB.first = -1;
    sim.run (160000, 180000);
    nb = 0;
    CHECK (sim.check (0, { { &wB, 0 } }, nb) == 0 && nb > 18000, "i quan torna, torna a sonar (el forat, silenci)");

    // Els talls (lose): només mentre el client sona (begin, com l'ASIO en engegar). Només el motor (els altres, a la
    // seva hora: les proves de després tornen a 180000)
    const bool none = s.slots[b].talls.load() == 0 && s.slots[b].lost.load() == 0;
    ComuSim late { s };
    late.writers = { &wB };
    begin (s, b);
    late.run (180000, 200000);
    const bool clean = s.slots[b].talls.load() == 0;
    wB.writing = false;                                     // fa tard: salta dos cicles (com l'ASIO quan va massa tard)
    late.run (200000, 201024);
    wB.writing = true;
    late.run (201024, 210016);
    const uint32_t t1 = s.slots[b].talls.load();
    const int64_t l1 = s.slots[b].lost.load();
    CHECK (none && clean && t1 == 1 && l1 == 1024,
           "talls: abans de sonar i sonant bé, cap; si el motor fa tard, un tall amb les mostres del forat (%u, %lld; qui llegeix i ell, sense repetir-les)",
           t1, (long long) l1);
    end (s, b);
    wB.writing = false;
    late.run (210016, 220000);
    CHECK (s.slots[b].talls.load() == 1, "aturat (end), ja no es compta");
    wB.writing = true;
    wB.first = -1;

    // Entrades pròpies: el motor en té; REAPER OUT 2 → les entrades 1 del motor. Els altres segueixen amb les de CLM
    cfg = config (s);
    cfg.setDevice ("Console Lab Mixer Motor", true);
    cfg.connect ("reaper", 1, 0, "Console Lab Mixer Motor");
    apply (s, cfg, now, tps);
    const int baseB = inputBase (s, s.slots[b].program.load()), baseA = inputBase (s, s.slots[a].program.load());
    ComuSim own { s };
    own.writers = { &wA, &wA2 };
    own.readBase = baseB;
    own.run (180000, 200000);
    int no = 0;
    const int bo = own.check (0, { { &wA, 1 }, { &wA2, 1 } }, no);
    CHECK (baseB >= kOwnBase && baseA == 0 && bo == 0 && no > 18000 && own.silentExcept ({ 0 }),
           "entrades pròpies: el motor llegeix les seves (REAPER OUT 2 → IN 1), i el REAPER, les de CLM");

    // Una targeta: les seves entrades són una font (Scarlett IN 3 → CLM IN 11) i les seves sortides, destinacions
    // (REAPER OUT 1 → Scarlett OUT 2)
    cfg = config (s);
    cfg.cards = { { "WASAPI:out:Altaveus", "Altaveus", 0, 2 }, { "ASIO:Scarlett", "Scarlett", 8, 4 } };
    cfg.connect (cardId ("ASIO:Scarlett"), 2, 10);
    cfg.connect ("reaper", 0, 1, cardId ("ASIO:Scarlett"));
    apply (s, cfg, now, tps);
    uint32_t kgen = 0;
    const int ks = cardSlot (s, "ASIO:Scarlett", kgen);
    int64_t cFirst = -1, cEnd = -1;
    std::vector<float> outs;
    std::vector<int64_t> outTimes;
    for (int64_t t = 200000; t < 220000; t += 256)
    {
        if (ks >= 0) writeCard (s, ks, kgen, t + 256, 256, [&] (int ch, int i) { return sig (9, ch, t + 256 + i); });
        if (cFirst < 0) cFirst = t + 256;
        cEnd = t + 512;
        comu::write (s, a, t + 256, 256, 1000, [&] (int ch, int i) { return sig (1, ch, t + 256 + i); });
        comu::write (s, a2, t + 256, 256, 1000, [&] (int, int) { return 0.0f; });
        if (t - 256 >= 200256)                  // (abans, un forat de quan el REAPER escrivia amb el seu buffer)
        {
            std::vector<float> o (256 * 4, 99.0f);
            fill (s, kInputs + 2, 4, t - 256, 256, [&] (int d) { return Out { o.data() + d, 4 }; });     // (les sortides de la Scarlett: després de les 2 dels altaveus)
            for (int i = 0; i < 256; ++i) { outTimes.push_back (t - 256 + i); outs.push_back (o[(size_t) i * 4 + 1]); }
        }
    }
    std::vector<float> in11 (256);
    fill (s, 0, kInputs, 210000, 256, [&] (int d) { return Out { d == 10 ? in11.data() : nullptr, 1 }; });
    bool cardIn = ks >= 0, cardOut = ! outs.empty();
    for (int i = 0; i < 256; ++i) cardIn = cardIn && in11[(size_t) i] == sig (9, 2, 210000 + i);
    for (size_t i = 0; i < outs.size(); ++i) cardOut = cardOut && outs[i] == sig (1, 0, outTimes[i]);
    CHECK (cardIn && cardOut, "una targeta: les seves entrades són una font (Scarlett IN 3 → CLM IN 11) i les sortides, destinacions (REAPER OUT 1 → Scarlett OUT 2)");

    // La Scarlett surt i n'entra una altra (al mateix lloc): el pont vell de la Scarlett ja no hi pot escriure
    cfg = config (s);
    cfg.removeCard ("ASIO:Scarlett");
    apply (s, cfg, now, tps);
    cfg.cards.push_back ({ "ASIO:Altra", "Altra", 4, 0 });
    cfg.connect (cardId ("ASIO:Altra"), 0, 11);
    apply (s, cfg, now, tps);
    uint32_t ogen = 0;
    const int ko = cardSlot (s, "ASIO:Altra", ogen);
    writeCard (s, ks, kgen, 230000, 256, [] (int, int) { return 0.75f; });
    std::vector<float> in12 (256, 99.0f);
    fill (s, 0, kInputs, 230000, 256, [&] (int dd) { return Out { dd == 11 ? in12.data() : nullptr, 1 }; });
    CHECK (ko == ks && ogen != kgen && std::all_of (in12.begin(), in12.end(), [] (float x) { return x == 0.0f; }),
           "una targeta nova al lloc d'una altra: el pont vell ja no hi escriu");

    // La freqüència: una línia de temps nova, endavant i a un múltiple de kPeriod
    Clock c1, c2;
    clock (s, c1);
    now += 10.0 * tps;
    cfg = config (s);
    cfg.rate = 96000;
    apply (s, cfg, now, tps);
    clock (s, c2);
    CHECK (c2.seed == c1.seed + 1 && c2.rate == 96000 && std::fmod (c2.base, kPeriod) == 0 && c2.base > c1.sampleAt (now) && state (s, now, tps).rate == 96000,
           "la freqüència (96 kHz): per a tots, amb una línia de temps nova que no torna enrere");

    // La mestra (el servei): enganxa el rellotge; les correccions de cada poc no el tornen a començar
    Lock l { "ASIO:Scarlett", 3.0 * kPeriod, 1000.0, now, tps / 96000.0 * (1 + 20e-6) };
    Clock c3, c4, c5;
    const bool f1 = follow (s, l, now, tps);
    clock (s, c3);
    l.sample += 9600;
    l.host += 0.1 * tps;
    const bool f2 = follow (s, l, now, tps);
    clock (s, c4);
    Lock bad = l;
    bad.ticksPerFrame *= 1.02;
    CHECK (f1 && f2 && c3.seed == c2.seed + 1 && c4.seed == c3.seed && std::abs (c4.sampleAt (l.host) - (l.sample + l.offset)) < 1e-6
           && state (s, now, tps).clock == "ASIO:Scarlett" && ! follow (s, bad, now, tps),
           "la targeta mestra: la xarxa hi va enganxada (les correccions no la tornen a començar; una deriva de més de l'1%%, no)");
    CHECK (follow (s, Lock {}, now, tps) && clock (s, c5) && c5.seed == c4.seed + 1 && state (s, now, tps).clock.empty(), "sense mestra: el rellotge intern");

    // Els processos que han petat (sense tancar CLM): fora. I un client vell no treu el nou del mateix lloc
    const int gone = reap (s, [] (uint32_t pid, uint64_t) { return pid != 300; });
    uint64_t gD = 0;
    const int d = open (s, 300, 10, "reaper", gD);
    close (s, cc, gC);                          // (el client vell d'aquell lloc: no ha de treure el nou)
    CHECK (gone == 1 && d == cc && programOf (300) == "reaper #2" && state (s, now, tps).clients.size() == 4,
           "un procés que ha petat surt de la xarxa; si torna, és el mateix programa (i el tancament vell no el treu)");
    close (s, a2, gA2);
    CHECK (state (s, now, tps).clients.size() == 3 && programOf (100) == "reaper", "un client que tanca: fora (el seu procés hi segueix)");

    // Molts programes al llarg del temps: els números es reaprofiten, i els que tenen rutes o entrades pròpies es queden
    bool allOpen = true;
    for (int i = 0; i < 300; ++i)
    {
        uint64_t g = 0;
        const int k = open (s, 1000 + (uint32_t) i, 1, "app" + std::to_string (i), g);
        allOpen = allOpen && k >= 0 && s.slots[k].program.load() >= 0;
        close (s, k, g);
    }
    cfg = config (s);
    ComuSim later { s };
    later.writers = { &wA };
    wA.first = -1;
    later.run (300000, 320000);
    int nl = 0;
    CHECK (allOpen && later.check (5, { { &wA, 0 } }, nl) == 0 && nl > 18000 && inputBase (s, s.slots[b].program.load()) >= kOwnBase,
           "300 programes més, l'un darrere l'altre: tots hi caben, i les rutes i les entrades pròpies d'abans hi són");

    // L'estat del servei (el gestor el llegeix)
    ServiceState sv;
    sv.time = 77;
    sv.hardware = { { "ASIO:Scarlett", "Scarlett", 18, 20 } };
    ServiceState sb;
    CHECK (setService (s, sv) && (sb = service (s)).time == 77 && sb.hardware.size() == 1, "l'estat del servei, a la memòria compartida");
}

int main()
{
#if defined (__APPLE__)
    driverTests();
#endif

    // ---- El pont amb correcció de deriva ----
    {
        PontSim a;                              // +100 ppm, sense saber-ho: el llaç ho ha de trobar sol
        a.driftW = 100.0e-6;
        a.run (120, 60);
        CHECK (a.drops == 0 && a.ratioErr < 2.0e-6 && a.maxErr < 3.0e-5,
               "una targeta desviada +100 ppm, sense saber-ho: cap tall, el llaç la segueix (%.2f ppm) i el remostreig és net (%.1f dB)",
               a.ratioErr * 1e6, 20 * std::log10 (a.maxErr / 0.5));
        PontSim b;                              // -300 ppm, sabent-ho, amb soroll a l'hora dels cicles i buffers girats
        b.driftW = -300.0e-6;
        b.feedForward = true;
        b.jitter = 100.0e-6;
        b.bufW = 512;
        b.bufR = 128;
        b.run (60, 20);
        CHECK (b.drops == 0 && b.maxErr < 3.0e-5, "-300 ppm, amb soroll de ±100 µs a l'hora dels cicles i buffers de 512 i 128: cap tall (%.1f dB)",
               20 * std::log10 (b.maxErr / 0.5));
        PontSim c;                              // un sinus agut, a 96 kHz
        c.fsW = c.fsR = 96000;
        c.freq = 15000;
        c.driftW = 50.0e-6;
        c.feedForward = true;
        c.run (40, 20);
        CHECK (c.drops == 0 && c.maxErr < 3.0e-5, "a 15 kHz (a 96 kHz), també net (%.1f dB)", 20 * std::log10 (c.maxErr / 0.5));
        PontSim d;                              // l'escriptor s'atura 1 s: un tall, i torna sol
        d.driftW = 20.0e-6;
        d.feedForward = true;
        d.pauseAt = 10;
        d.run (40, 20);
        CHECK (d.drops >= 1 && d.dropsLate == 0 && d.maxErr < 3.0e-5, "si l'escriptor s'atura: un tall (%d), i després torna sol, net", d.drops);
    }

    timeFilterTests();
    textTests();
    comuTests();

    std::printf (failures == 0 ? "TOT CORRECTE\n" : "HI HA ERRORS (%d)\n", failures);
    return failures == 0 ? 0 : 1;
}
