// ServeiMain.cpp - El servei de les targetes de la xarxa (Console Lab Xarxa Servei.app; vegeu xarxa/Xarxa.h). Sense
// finestra: l'engega el launchd en entrar (tools/instal_xarxa.sh l'hi deixa) i treballa sempre, com un aparell de Dante.
//
// Obre les targetes de la configuració del driver i el dispositiu amagat "CLM Targetes" (el seu), i passa el so entre
// ells: les entrades de cada targeta van a les sortides del dispositiu amagat (des de la seva base: el driver les fa
// fonts de la xarxa), i les entrades del dispositiu amagat (el que la xarxa envia a la targeta) van a les sortides de la
// targeta.
//   - La targeta mestra va a la mostra: el servei passa al driver el seu rellotge (kPropClock, cada 100 ms: on és i quants
//     ticks fa cada mostra) i la xarxa hi va enganxada, amb un offset fix. El so passa per dos TxRing indexats per l'hora,
//     amb un retard fix (el que cal perquè arribi a temps).
//   - Les altres, amb correcció de deriva (XarxaPont.h): un remostreig que segueix la diferència entre els rellotges.
// Cada mig segon mira la configuració (targetes noves, que ja no hi són, la freqüència) i cada segon escriu el seu estat
// al driver (kPropService: el gestor el mostra).
//
// Fils: els d'E/S de cada targeta i del dispositiu amagat (sense bloquejar ni reservar memòria; troben els ponts a
// gBridges) i el principal (el temporitzador: la configuració, el rellotge, l'estat). Un pont que es treu s'allibera 1 s
// després.
#include "../XarxaClient.h"
#include "../XarxaPont.h"
#include "../XarxaRing.h"
#include <dispatch/dispatch.h>
#include <fcntl.h>
#include <mach/mach_time.h>
#include <os/log.h>
#include <sys/file.h>
#include <unistd.h>
#include <atomic>
#include <cmath>
#include <csignal>
#include <map>
#include <memory>

using namespace xarxa;

namespace {

constexpr UInt32 kBuffer = 128;                 // el buffer del servei (a les targetes i al dispositiu amagat)
constexpr int kMaxFrames = 4096;
constexpr double kPeriod = 16384;
constexpr double kMargin = 192;                 // (mostres de més als retards: el soroll dels fils d'E/S)
double gTicksPerSecond = 1.0e9;

void log (const std::string& s) { os_log (OS_LOG_DEFAULT, "ConsoleLabXarxaServei: %{public}s", s.c_str()); }

UInt32 deviceUInt (AudioObjectID dev, AudioObjectPropertySelector sel, AudioObjectPropertyScope scope = kAudioObjectPropertyScopeGlobal)
{
    UInt32 v = 0, size = sizeof (v);
    const auto a = client::addr (sel, scope);
    AudioObjectGetPropertyData (dev, &a, 0, nullptr, &size, &v);
    return v;
}
Float64 deviceRate (AudioObjectID dev)
{
    Float64 r = 0;
    UInt32 size = sizeof (r);
    const auto a = client::addr (kAudioDevicePropertyNominalSampleRate);
    AudioObjectGetPropertyData (dev, &a, 0, nullptr, &size, &r);
    return r;
}
// La targeta a aquesta freqüència (espera que hi sigui, fins a 2 s)
bool setRate (AudioObjectID dev, Float64 rate)
{
    if (std::abs (deviceRate (dev) - rate) < 0.5) return true;
    const auto a = client::addr (kAudioDevicePropertyNominalSampleRate);
    if (AudioObjectSetPropertyData (dev, &a, 0, nullptr, sizeof (rate), &rate) != noErr) return false;
    for (int i = 0; i < 40; ++i)
    {
        if (std::abs (deviceRate (dev) - rate) < 0.5) return true;
        usleep (50000);
    }
    return false;
}
void setBuffer (AudioObjectID dev, UInt32 frames)
{
    const auto a = client::addr (kAudioDevicePropertyBufferFrameSize);
    AudioObjectSetPropertyData (dev, &a, 0, nullptr, sizeof (frames), &frames);
}
bool alive (AudioObjectID dev) { return dev != kAudioObjectUnknown && deviceUInt (dev, kAudioDevicePropertyDeviceIsAlive) != 0; }

// Les mostres d'una AudioBufferList (un o més buffers, cada un intercalat) <-> intercalades en n canals
int framesOf (const AudioBufferList* abl)
{
    if (abl == nullptr || abl->mNumberBuffers == 0 || abl->mBuffers[0].mNumberChannels == 0) return 0;
    return std::min ((int) (abl->mBuffers[0].mDataByteSize / (4u * abl->mBuffers[0].mNumberChannels)), kMaxFrames);
}
void gather (const AudioBufferList* abl, float* dst, int frames, int n)
{
    int c = 0;
    for (UInt32 b = 0; b < abl->mNumberBuffers && c < n; ++b)
    {
        const auto& buf = abl->mBuffers[b];
        const int bc = (int) buf.mNumberChannels;
        const auto* src = (const float*) buf.mData;
        for (int k = 0; k < bc && c < n; ++k, ++c)
            for (int i = 0; i < frames; ++i) dst[(size_t) i * (size_t) n + (size_t) c] = src != nullptr ? src[(size_t) i * (size_t) bc + (size_t) k] : 0.0f;
    }
    for (; c < n; ++c) for (int i = 0; i < frames; ++i) dst[(size_t) i * (size_t) n + (size_t) c] = 0.0f;
}
void scatter (AudioBufferList* abl, const float* src, int frames, int n)
{
    int c = 0;
    for (UInt32 b = 0; b < abl->mNumberBuffers; ++b)
    {
        auto& buf = abl->mBuffers[b];
        const int bc = (int) buf.mNumberChannels;
        auto* dst = (float*) buf.mData;
        for (int k = 0; k < bc; ++k, ++c)
            if (dst != nullptr)
                for (int i = 0; i < frames; ++i) dst[(size_t) i * (size_t) bc + (size_t) k] = c < n ? src[(size_t) i * (size_t) n + (size_t) c] : 0.0f;
    }
}

// ---- Un pont: una targeta a la xarxa ----------------------------------------------------------------------------
struct Bridge
{
    Card card;
    int inBase = 0, outBase = 0, ins = 0, outs = 0;     // (ins, outs: els que es fan servir)
    bool master = false;
    AudioObjectID dev = kAudioObjectUnknown;
    AudioDeviceIOProcID proc = nullptr;
    double nominalTpf = 1;
    std::atomic<double> cardScalar { 1.0 };
    // La mestra: a la mostra (l'hora de la xarxa = la de la targeta + offset)
    std::unique_ptr<TxRing> toNet, toCard;
    std::atomic<int64_t> offset { 0 };
    std::atomic<bool> locked { false };
    int64_t delayIn = 0, delayOut = 0;
    double lastSample = 0, lastHost = 0, lastTpf = 0;   // (el principal: l'últim punt del rellotge)
    // Les altres: amb correcció de deriva
    DriftBridge inB, outB;
    std::vector<float> sIn, sOut, sNet;
    std::string error;
};
std::atomic<Bridge*> gBridges[kMaxCards];
std::atomic<double> gNetScalar { 1.0 };
double gNetTpf = 1;

// El fil d'E/S d'una targeta
OSStatus cardIO (AudioObjectID, const AudioTimeStamp*, const AudioBufferList* in, const AudioTimeStamp* inTime, AudioBufferList* out,
                 const AudioTimeStamp* outTime, void* user)
{
    auto& b = *(Bridge*) user;
    if (in != nullptr && inTime != nullptr && b.ins > 0)
        if (const int frames = framesOf (in); frames > 0)
        {
            if (inTime->mFlags & kAudioTimeStampRateScalarValid) b.cardScalar.store (inTime->mRateScalar, std::memory_order_relaxed);
            gather (in, b.sIn.data(), frames, b.ins);
            if (b.master)
            {
                if (b.locked.load (std::memory_order_acquire))
                    b.toNet->write (std::llround (inTime->mSampleTime) + b.offset.load (std::memory_order_relaxed) + b.delayIn, frames, b.sIn.data(), b.ins);
            }
            else
                b.inB.write (b.sIn.data(), frames, b.ins, (double) inTime->mHostTime, b.nominalTpf * b.cardScalar.load (std::memory_order_relaxed));
        }
    if (out != nullptr && outTime != nullptr)
        if (const int frames = framesOf (out); frames > 0)
        {
            if (outTime->mFlags & kAudioTimeStampRateScalarValid) b.cardScalar.store (outTime->mRateScalar, std::memory_order_relaxed);
            if (b.outs > 0 && b.master && b.locked.load (std::memory_order_acquire))
            {
                const auto t = (int64_t) std::llround (outTime->mSampleTime);
                for (int c = 0; c < b.outs; ++c) b.toCard->read (c, t, frames, b.sOut.data() + c, b.outs);
            }
            else if (b.outs > 0 && ! b.master)
                b.outB.read (b.sOut.data(), frames, b.outs, (double) outTime->mHostTime,
                             b.cardScalar.load (std::memory_order_relaxed) / gNetScalar.load (std::memory_order_relaxed));
            else
                std::fill (b.sOut.begin(), b.sOut.begin() + (long) frames * std::max (b.outs, 1), 0.0f);
            scatter (out, b.sOut.data(), frames, b.outs);
        }
    return noErr;
}

// El fil d'E/S del dispositiu amagat: les seves sortides són les entrades de les targetes; les seves entrades, les
// sortides
OSStatus hiddenIO (AudioObjectID, const AudioTimeStamp*, const AudioBufferList* in, const AudioTimeStamp* inTime, AudioBufferList* out,
                   const AudioTimeStamp* outTime, void*)
{
    if (outTime != nullptr && (outTime->mFlags & kAudioTimeStampRateScalarValid)) gNetScalar.store (outTime->mRateScalar, std::memory_order_relaxed);
    float* o = out != nullptr && out->mNumberBuffers > 0 ? (float*) out->mBuffers[0].mData : nullptr;
    const int oc = o != nullptr ? (int) out->mBuffers[0].mNumberChannels : 0, of = framesOf (out);
    const float* i = in != nullptr && in->mNumberBuffers > 0 ? (const float*) in->mBuffers[0].mData : nullptr;
    const int ic = i != nullptr ? (int) in->mBuffers[0].mNumberChannels : 0, inf = framesOf (in);
    if (o != nullptr) std::fill (o, o + (size_t) of * (size_t) oc, 0.0f);
    const double netScalar = gNetScalar.load (std::memory_order_relaxed);
    for (auto& s : gBridges)
    {
        Bridge* b = s.load (std::memory_order_acquire);
        if (b == nullptr) continue;
        // La targeta → la xarxa
        if (o != nullptr && outTime != nullptr && b->ins > 0 && b->inBase + b->ins <= oc)
        {
            if (b->master)
            {
                if (b->locked.load (std::memory_order_acquire))
                {
                    const auto t = (int64_t) std::llround (outTime->mSampleTime);
                    for (int c = 0; c < b->ins; ++c) b->toNet->read (c, t, of, o + b->inBase + c, oc);
                }
            }
            else
            {
                b->inB.read (b->sNet.data(), of, b->ins, (double) outTime->mHostTime, netScalar / b->cardScalar.load (std::memory_order_relaxed));
                for (int f = 0; f < of; ++f)
                    for (int c = 0; c < b->ins; ++c) o[(size_t) f * (size_t) oc + (size_t) (b->inBase + c)] = b->sNet[(size_t) f * (size_t) b->ins + (size_t) c];
            }
        }
        // La xarxa → la targeta
        if (i != nullptr && inTime != nullptr && b->outs > 0 && b->outBase + b->outs <= ic)
        {
            if (b->master)
            {
                if (b->locked.load (std::memory_order_acquire))
                    b->toCard->write (std::llround (inTime->mSampleTime) - b->offset.load (std::memory_order_relaxed) + b->delayOut, inf, i + b->outBase, ic);
            }
            else
                b->outB.write (i + b->outBase, inf, ic, (double) inTime->mHostTime, gNetTpf * netScalar);
        }
    }
    return noErr;
}

// ---- El principal -------------------------------------------------------------------------------------------------
struct Service
{
    double rate = 0;
    AudioObjectID hidden = kAudioObjectUnknown;
    AudioDeviceIOProcID hiddenProc = nullptr;
    bool lockSent = false;
    std::map<std::string, CardState> status;         // (per UID: el que es diu al driver)
    std::vector<std::pair<double, Bridge*>> retired;

    void tick (int n)
    {
        if (n % 5 == 0) reconcile();
        follow();
        if (n % 10 == 0) report();
        const double now = CFAbsoluteTimeGetCurrent();
        for (size_t k = 0; k < retired.size();)
            if (now - retired[k].first > 1.0) { delete retired[k].second; retired.erase (retired.begin() + (long) k); }
            else ++k;
    }

    // La configuració: els ponts que hi han de ser, i com
    void reconcile()
    {
        Config c;
        if (client::driver() == kAudioObjectUnknown || ! client::getConfig (c)) { stopAll(); status.clear(); return; }
        const AudioObjectID h = client::deviceByUid (kCardDeviceUid);
        if (std::abs (c.rate - rate) > 0.5 || h != hidden) { stopAll(); rate = c.rate; }
        gNetTpf = gTicksPerSecond / rate;
        std::map<std::string, CardState> st;
        int ib = 0, ob = 0;
        for (const auto& k : c.cards)
        {
            const bool master = c.master == k.uid;
            const int inBase = ib, outBase = ob;
            ib += k.inputs;
            ob += k.outputs;
            CardState cs { k.uid };
            int slot = -1;
            for (int s = 0; s < kMaxCards; ++s)
                if (Bridge* b = gBridges[s].load(); b != nullptr && b->card.uid == k.uid) slot = s;
            Bridge* b = slot >= 0 ? gBridges[slot].load() : nullptr;
            const AudioObjectID dev = client::deviceByUid (k.uid);
            cs.present = alive (dev);
            if (b != nullptr && (b->master != master || b->inBase != inBase || b->outBase != outBase || b->card.inputs != k.inputs
                                 || b->card.outputs != k.outputs || b->dev != dev || ! cs.present))
            {
                stop (slot);
                b = nullptr;
            }
            if (b == nullptr && cs.present && (k.inputs > 0 || k.outputs > 0))
            {
                std::string err;
                b = start (k, dev, inBase, outBase, master, err);
                cs.error = err;
                if (! err.empty() && (status.count (k.uid) == 0 || status[k.uid].error != err)) log ("targeta " + k.name + ": " + err);
            }
            cs.running = b != nullptr;
            st[k.uid] = cs;
        }
        // Els que ja no són a la configuració
        for (int s = 0; s < kMaxCards; ++s)
            if (Bridge* b = gBridges[s].load(); b != nullptr && st.count (b->card.uid) == 0) stop (s);
        status = st;
        bool any = false, masterOn = false;
        for (auto& s : gBridges) if (Bridge* b = s.load()) { any = true; masterOn = masterOn || b->master; }
        if (! any) stopHidden();
        if (! masterOn) unlock();
    }

    Bridge* start (const Card& k, AudioObjectID dev, int inBase, int outBase, bool master, std::string& err)
    {
        // (el dispositiu amagat, ja a la freqüència nova: si l'amfitrió encara l'està reconfigurant, engegar-lo s'encalla)
        const AudioObjectID h = client::deviceByUid (kCardDeviceUid);
        if (h == kAudioObjectUnknown) { err = "no trobo el dispositiu CLM Targetes (el driver)"; return nullptr; }
        if (hiddenProc == nullptr && std::abs (deviceRate (h) - rate) > 0.5) { err = "el driver encara no és a " + std::to_string ((int) rate) + " Hz"; return nullptr; }
        if (! startHidden()) { err = "no s'engega el dispositiu CLM Targetes (el driver)"; return nullptr; }
        int slot = -1;
        for (int s = 0; s < kMaxCards && slot < 0; ++s) if (gBridges[s].load() == nullptr) slot = s;
        if (slot < 0) { err = "massa targetes"; return nullptr; }
        if (! setRate (dev, rate)) { err = "no va a " + std::to_string ((int) rate) + " Hz"; return nullptr; }
        setBuffer (dev, kBuffer);
        auto b = std::make_unique<Bridge>();
        b->card = k;
        b->dev = dev;
        b->master = master;
        b->inBase = inBase;
        b->outBase = outBase;
        b->ins = std::min (k.inputs, client::deviceChannels (dev, kAudioObjectPropertyScopeInput));
        b->outs = std::min (k.outputs, client::deviceChannels (dev, kAudioObjectPropertyScopeOutput));
        b->nominalTpf = gTicksPerSecond / rate;
        b->sIn.assign ((size_t) kMaxFrames * (size_t) std::max (b->ins, 1), 0.0f);
        b->sOut.assign ((size_t) kMaxFrames * (size_t) std::max (b->outs, 1), 0.0f);
        b->sNet.assign ((size_t) kMaxFrames * (size_t) std::max (b->ins, 1), 0.0f);
        const double safeIn = deviceUInt (dev, kAudioDevicePropertySafetyOffset, kAudioObjectPropertyScopeInput)
                            + deviceUInt (dev, kAudioDevicePropertyLatency, kAudioObjectPropertyScopeInput);
        const double safeOut = deviceUInt (dev, kAudioDevicePropertySafetyOffset, kAudioObjectPropertyScopeOutput)
                             + deviceUInt (dev, kAudioDevicePropertyLatency, kAudioObjectPropertyScopeOutput);
        if (master)
        {
            b->toNet = std::make_unique<TxRing> (std::max (b->ins, 1));
            b->toCard = std::make_unique<TxRing> (std::max (b->outs, 1));
            b->delayIn = (int64_t) (2 * kBuffer + safeIn + kMargin);
            b->delayOut = (int64_t) (2 * kBuffer + safeOut + kMargin);
        }
        else
        {
            b->inB.prepare (b->ins, 3 * kBuffer + safeIn + kMargin, rate, rate);
            b->outB.prepare (b->outs, 3 * kBuffer + safeOut + kMargin, rate, rate);
        }
        Bridge* raw = b.get();
        gBridges[slot].store (raw, std::memory_order_release);
        if (AudioDeviceCreateIOProcID (dev, cardIO, raw, &raw->proc) != noErr || AudioDeviceStart (dev, raw->proc) != noErr)
        {
            err = "no s'obre";
            stop (slot);
            b.release();                        // (ara és a retired)
            return nullptr;
        }
        log ("targeta " + k.name + (master ? " (mestra)" : "") + ": " + std::to_string (raw->ins) + " entrades, " + std::to_string (raw->outs) + " sortides");
        b.release();
        return raw;
    }
    void stop (int slot)
    {
        Bridge* b = gBridges[slot].load();
        if (b == nullptr) return;
        if (b->proc != nullptr)
        {
            AudioDeviceStop (b->dev, b->proc);
            AudioDeviceDestroyIOProcID (b->dev, b->proc);
            b->proc = nullptr;
        }
        gBridges[slot].store (nullptr, std::memory_order_release);
        retired.emplace_back (CFAbsoluteTimeGetCurrent(), b);
        log ("targeta " + b->card.name + ": fora");
    }
    void stopAll()
    {
        for (int s = 0; s < kMaxCards; ++s) stop (s);
        stopHidden();
        unlock();
    }
    bool startHidden()
    {
        if (hiddenProc != nullptr) return true;
        hidden = client::deviceByUid (kCardDeviceUid);
        if (hidden == kAudioObjectUnknown) return false;
        setBuffer (hidden, kBuffer);
        if (AudioDeviceCreateIOProcID (hidden, hiddenIO, nullptr, &hiddenProc) != noErr) { hiddenProc = nullptr; return false; }
        if (AudioDeviceStart (hidden, hiddenProc) != noErr)
        {
            AudioDeviceDestroyIOProcID (hidden, hiddenProc);
            hiddenProc = nullptr;
            return false;
        }
        return true;
    }
    void stopHidden()
    {
        if (hiddenProc == nullptr) return;
        AudioDeviceStop (hidden, hiddenProc);
        AudioDeviceDestroyIOProcID (hidden, hiddenProc);
        hiddenProc = nullptr;
    }
    void unlock()
    {
        if (! lockSent) return;
        client::setLock (Lock {});
        lockSent = false;
        log ("rellotge intern");
    }

    // El rellotge de la mestra, al driver (cada 100 ms). La primera vegada (o si la targeta salta), l'offset: la xarxa
    // salta endavant fins a la targeta
    void follow()
    {
        Bridge* m = nullptr;
        for (auto& s : gBridges) if (Bridge* b = s.load(); b != nullptr && b->master) m = b;
        if (m == nullptr || hiddenProc == nullptr) return;
        AudioTimeStamp ts {};
        if (AudioDeviceGetCurrentTime (m->dev, &ts) != noErr || ! (ts.mFlags & kAudioTimeStampSampleHostTimeValid)) return;
        const double tpf = m->nominalTpf * ((ts.mFlags & kAudioTimeStampRateScalarValid) ? ts.mRateScalar : 1.0);
        if (m->locked.load() && m->lastTpf > 0)
        {
            const double predicted = m->lastSample + ((double) ts.mHostTime - m->lastHost) / m->lastTpf;
            if (std::abs (predicted - ts.mSampleTime) > 1000) { m->locked = false; log ("la mestra ha saltat: es torna a enganxar"); }
        }
        if (! m->locked.load())
        {
            AudioTimeStamp net {};
            if (AudioDeviceGetCurrentTime (hidden, &net) != noErr) return;
            const double cardAtNet = ts.mSampleTime + ((double) net.mHostTime - (double) ts.mHostTime) / tpf;
            m->offset = (int64_t) std::ceil (net.mSampleTime - cardAtNet) + 2 * (int64_t) kPeriod;
            m->locked = true;
            log ("la xarxa segueix " + m->card.name);
        }
        Lock l { m->card.uid, (double) m->offset.load(), ts.mSampleTime, (double) ts.mHostTime, tpf };
        if (client::setLock (l)) lockSent = true;
        else m->error = "el driver no accepta el seu rellotge";
        m->lastSample = ts.mSampleTime;
        m->lastHost = (double) ts.mHostTime;
        m->lastTpf = tpf;
    }

    void report()
    {
        ServiceState s;
        s.time = CFAbsoluteTimeGetCurrent();
        for (auto& [uid, cs] : status)
        {
            CardState c = cs;
            for (auto& sl : gBridges)
                if (Bridge* b = sl.load(); b != nullptr && b->card.uid == uid)
                {
                    c.ratio = b->master ? 1.0 : b->inB.ratio();
                    c.dropouts = b->master ? 0 : b->inB.dropouts() + b->outB.dropouts();
                    if (! b->error.empty()) c.error = b->error;
                }
            s.cards.push_back (c);
        }
        client::setService (s);
    }
};

Service* gService = nullptr;

} // namespace

int main()
{
    // Només un servei alhora
    const std::string lockPath = std::string (getenv ("TMPDIR") != nullptr ? getenv ("TMPDIR") : "/tmp/") + "com.davidssound.consolelabmixer.xarxaservei.lock";
    const int fd = open (lockPath.c_str(), O_CREAT | O_RDWR, 0600);
    if (fd < 0 || flock (fd, LOCK_EX | LOCK_NB) != 0) { std::fprintf (stderr, "El servei ja és engegat\n"); return 0; }

    mach_timebase_info_data_t tb {};
    mach_timebase_info (&tb);
    gTicksPerSecond = 1.0e9 * (double) tb.denom / (double) tb.numer;
    // (el CoreAudio avisa des del fil principal: el temporitzador i els avisos hi van)
    const auto a = client::addr (kAudioHardwarePropertyRunLoop);
    CFRunLoopRef none = nullptr;
    AudioObjectSetPropertyData (kAudioObjectSystemObject, &a, 0, nullptr, sizeof (none), &none);

    static Service service;
    gService = &service;
    log ("engegat");
    static int n = 0;
    CFRunLoopTimerRef timer = CFRunLoopTimerCreateWithHandler (kCFAllocatorDefault, CFAbsoluteTimeGetCurrent() + 0.1, 0.1, 0, 0,
                                                               ^(CFRunLoopTimerRef) { gService->tick (n++); });
    CFRunLoopAddTimer (CFRunLoopGetMain(), timer, kCFRunLoopCommonModes);

    // Plegar bé (launchctl, Ctrl-C): les targetes, aturades, i la xarxa, al rellotge intern
    for (int sig : { SIGTERM, SIGINT })
    {
        signal (sig, SIG_IGN);
        dispatch_source_t src = dispatch_source_create (DISPATCH_SOURCE_TYPE_SIGNAL, (uintptr_t) sig, 0, dispatch_get_main_queue());
        dispatch_source_set_event_handler (src, ^{
            gService->stopAll();
            gService->report();
            log ("aturat");
            exit (0);
        });
        dispatch_resume (src);
    }
    CFRunLoopRun();
    return 0;
}
