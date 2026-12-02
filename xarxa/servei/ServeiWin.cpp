// ServeiWin.cpp - El servei de les targetes de la xarxa, a Windows (Console Lab Xarxa Servei.exe; vegeu xarxa/Xarxa.h i
// ServeiMain.cpp, el del Mac). Sense finestra: l'engega Windows en entrar (tools\instal_xarxa.ps1 el posa a HKCU\...\Run)
// i treballa sempre, com un aparell de Dante.
//
// Obre les targetes de la configuració amb JUCE (ASIO o WASAPI: cada entrada i cada sortida de Windows és una targeta) i
// passa el so entre elles i la memòria compartida de la xarxa (XarxaComu.h, XarxaWin.h):
//   - La mestra va a la mostra: el seu fil escriu les entrades a l'anell de la targeta i llegeix les seves destinacions,
//     directament, a l'hora de la xarxa (la de la targeta més un offset, amb un retard fix: el buffer i un marge). La
//     xarxa hi va enganxada: el servei passa on és cada 100 ms (Lock).
//   - Les altres, amb correcció de deriva (XarxaPont.h): un pont cap a la xarxa i un de tornada, i un fil del servei al
//     ritme de la xarxa (128 mostres) que els buida i els omple. Si una targeta no pot anar a la freqüència de la xarxa,
//     va a la seva i el pont la converteix (la mestra, no: ha d'anar a la de la xarxa).
// JUCE no dona l'hora del maquinari dels cicles: el servei la treu de l'hora en què arriben (TimeFilter).
//
// Les targetes de l'ordinador (ServiceState::hardware: el gestor i clmxarxa les ofereixen): els ASIO pel nom (obrir-ne un
// per saber-ne els canals el trauria al programa que el fes servir; els canals se saben quan el servei l'obre, i si en
// té menys dels de la configuració, el servei la corregeix); els WASAPI, amb els canals. L'ASIO CLM, no (és la xarxa).
//
// Fils: els de les targetes i el de la xarxa (sense bloquejar ni reservar memòria; troben els ponts a bridges) i el
// principal (el temporitzador: la configuració, el rellotge, l'estat). Un pont que es treu s'allibera 1 s després.
// El registre: %APPDATA%\Console Lab\Xarxa\servei.log.
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "../XarxaPont.h"
#include "../win/XarxaWin.h"
#include <map>
#include <memory>
#include <thread>

namespace servei {

using namespace xarxa;

constexpr int kNetBuffer = 128;                 // el ritme del fil de la xarxa (els ponts amb correcció de deriva)
constexpr int kMaxFrames = 8192;
constexpr double kMargin = 0.003;               // s de més als retards (el soroll dels fils)

inline juce::String U (const char* s) { return juce::String::fromUTF8 (s); }
inline juce::String S (const std::string& s) { return juce::String::fromUTF8 (s.c_str()); }

std::unique_ptr<juce::FileLogger> gLog;
void log (const juce::String& s) { if (gLog != nullptr) gLog->logMessage (s); }

// L'UID d'una targeta: "ASIO:nom", "WASAPI:in:nom" o "WASAPI:out:nom"
struct Uid { bool asio = false, input = false, output = false; juce::String name; };
inline Uid parseUid (const std::string& uid)
{
    Uid u;
    const juce::String s = S (uid);
    if (s.startsWith ("ASIO:")) { u.asio = u.input = u.output = true; u.name = s.substring (5); }
    else if (s.startsWith ("WASAPI:in:")) { u.input = true; u.name = s.substring (10); }
    else if (s.startsWith ("WASAPI:out:")) { u.output = true; u.name = s.substring (11); }
    return u;
}

// ---- Un pont: una targeta a la xarxa ----------------------------------------------------------------------------
class Bridge final : public juce::AudioIODeviceCallback
{
public:
    Card card;
    bool master = false;
    int inBase = 0, outBase = 0, ins = 0, outs = 0;         // (ins, outs: els que es fan servir)
    int devIns = 0, devOuts = 0;                            // (els que té)
    int ringSlot = -1;                                      // l'anell de les seves entrades (comu::cardSlot)
    uint32_t ringGen = 0;
    std::unique_ptr<juce::AudioIODevice> dev;
    comu::Shared* shared = nullptr;
    double cardRate = 48000, netRate = 48000;
    int block = 0;
    // La mestra: a la mostra (l'hora de la xarxa = la de la targeta + offset)
    std::atomic<int64_t> offset { 0 };
    std::atomic<bool> locked { false };
    int64_t delayIn = 0, delayOut = 0;
    double lastSample = 0, lastHost = 0, lastTpf = 0;       // (el principal: l'últim punt del rellotge)
    // Les altres: amb correcció de deriva
    DriftBridge inB, outB;
    std::vector<float> sIn, sOut, sNet, sNetOut;
    std::atomic<bool> failed { false };
    std::string error;

    void setNominal (double tpf) { tTpf.store (tpf); }
    // On és la targeta (l'escriu el seu fil): les mostres que han passat, a l'hora host, i els ticks per mostra
    bool timing (int64_t& count, double& host, double& tpf) const
    {
        for (int tries = 0; tries < 16; ++tries)
        {
            const uint32_t s1 = tSeq.load (std::memory_order_acquire);
            if (s1 & 1u) continue;
            count = tCount.load (std::memory_order_relaxed);
            host = tHost.load (std::memory_order_relaxed);
            tpf = tTpf.load (std::memory_order_relaxed);
            std::atomic_thread_fence (std::memory_order_acquire);
            if (tSeq.load (std::memory_order_relaxed) == s1) return count > 0;
        }
        return false;
    }
    double cardTpf() const { return tTpf.load (std::memory_order_relaxed); }

    void audioDeviceAboutToStart (juce::AudioIODevice* d) override { filter.reset (win::ticksPerSecond(), d->getCurrentSampleRate()); }
    void audioDeviceStopped() override {}
    void audioDeviceError (const juce::String&) override { failed = true; }

    // El fil de la targeta
    void audioDeviceIOCallbackWithContext (const float* const* in, int nIn, float* const* out, int nOut, int frames,
                                           const juce::AudioIODeviceCallbackContext&) override
    {
        const double now = (double) win::ticks();
        for (int c = 0; c < nOut; ++c) if (out[c] != nullptr) std::fill (out[c], out[c] + frames, 0.0f);
        frames = std::min (frames, kMaxFrames);
        const int64_t s0 = filter.count();
        const double tEnd = filter.update (now, frames);    // (l'hora del final del bloc: la mostra s0 + frames)
        const double tpf = filter.ticksPerFrame();
        publish (s0 + frames, tEnd, tpf);
        auto& s = *shared;
        if (master)
        {
            if (! locked.load (std::memory_order_acquire)) return;
            const int64_t off = offset.load (std::memory_order_relaxed);
            if (ins > 0)
                comu::writeCard (s, ringSlot, ringGen, s0 + off + delayIn, frames,
                                 [&] (int c, int i) { return c < nIn && in[c] != nullptr ? in[c][i] : 0.0f; });
            if (outs > 0)
                comu::fill (s, kInputs + outBase, outs, s0 + off - delayOut, frames,
                            [&] (int d) { return comu::Out { d < nOut ? out[d] : nullptr, 1 }; });
            return;
        }
        if (ins > 0)
        {
            for (int i = 0; i < frames; ++i)
                for (int c = 0; c < ins; ++c) sIn[(size_t) i * (size_t) ins + (size_t) c] = c < nIn && in[c] != nullptr ? in[c][i] : 0.0f;
            inB.write (sIn.data(), frames, ins, tEnd - frames * tpf, tpf);
        }
        if (outs > 0)
        {
            comu::Clock net;
            const double netTpf = comu::clock (s, net) ? net.tpf : tpf;
            outB.read (sOut.data(), frames, outs, tEnd + frames * tpf, tpf / netTpf);
            for (int c = 0; c < outs && c < nOut; ++c)
                if (out[c] != nullptr)
                    for (int i = 0; i < frames; ++i) out[c][i] = sOut[(size_t) i * (size_t) outs + (size_t) c];
        }
    }

private:
    TimeFilter filter;
    std::atomic<uint32_t> tSeq { 0 };
    std::atomic<int64_t> tCount { 0 };
    std::atomic<double> tHost { 0 }, tTpf { 0 };

    void publish (int64_t count, double host, double tpf)
    {
        tSeq.fetch_add (1, std::memory_order_acq_rel);
        tCount.store (count, std::memory_order_relaxed);
        tHost.store (host, std::memory_order_relaxed);
        tTpf.store (tpf, std::memory_order_relaxed);
        tSeq.fetch_add (1, std::memory_order_release);
    }
};

// ---- El servei ------------------------------------------------------------------------------------------------------
class Service final : private juce::Timer
{
public:
    bool start()
    {
        if (! net.open()) { log (U ("no s'obre la xarxa: ") + S (net.error())); return false; }
        asio.reset (juce::AudioIODeviceType::createAudioIODeviceType_ASIO());
        wasapi.reset (juce::AudioIODeviceType::createAudioIODeviceType_WASAPI (juce::WASAPIDeviceMode::shared));
        scan();
        log (U ("engegat"));
        startTimer (100);
        return true;
    }
    // Plegar bé: les targetes, aturades, i la xarxa, al rellotge intern
    void stop()
    {
        stopTimer();
        if (! net.isOpen()) return;
        stopAll();
        report();
        stopNetThread();
        for (auto& r : retired) delete r.second;
        retired.clear();
        log (U ("aturat"));
    }

private:
    win::Net net;
    std::unique_ptr<juce::AudioIODeviceType> asio, wasapi;
    double rate = 0;
    bool lockSent = false;
    int n = 0;
    std::map<std::string, CardState> status;                // (per UID: el que es diu al gestor)
    std::map<std::string, std::pair<int, int>> known;       // els canals de cada targeta (els que ja s'han vist)
    std::vector<Card> hardware;
    std::atomic<Bridge*> bridges[kMaxCards] {};
    std::vector<std::pair<double, Bridge*>> retired;
    std::atomic<bool> netRun { false };
    std::thread netThread;

    void timerCallback() override
    {
        if (n % 30 == 0) scan();
        if (n % 5 == 0) reconcile();
        follow();
        if (n % 10 == 0) report();
        ++n;
        const double now = win::seconds();
        for (size_t k = 0; k < retired.size();)
            if (now - retired[k].first > 1.0) { delete retired[k].second; retired.erase (retired.begin() + (long) k); }
            else ++k;
    }

    // Les targetes de l'ordinador (sense l'ASIO de la xarxa)
    void scan()
    {
        hardware.clear();
        if (asio != nullptr)
        {
            asio->scanForDevices();
            for (const auto& name : asio->getDeviceNames())
            {
                if (name == win::kAsioName) continue;
                const std::string uid = "ASIO:" + name.toStdString();
                const auto k = known.find (uid);
                hardware.push_back ({ uid, name.toStdString(), k != known.end() ? k->second.first : -1, k != known.end() ? k->second.second : -1 });
            }
        }
        if (wasapi != nullptr)
        {
            wasapi->scanForDevices();
            for (const bool input : { true, false })
                for (const auto& name : wasapi->getDeviceNames (input))
                {
                    const std::string uid = std::string (input ? "WASAPI:in:" : "WASAPI:out:") + name.toStdString();
                    if (known.count (uid) == 0)             // (els canals: obrir-lo no molesta ningú)
                    {
                        std::unique_ptr<juce::AudioIODevice> d (input ? wasapi->createDevice ({}, name) : wasapi->createDevice (name, {}));
                        known[uid] = { d != nullptr && input ? d->getInputChannelNames().size() : 0, d != nullptr && ! input ? d->getOutputChannelNames().size() : 0 };
                    }
                    const auto& k = known[uid];
                    hardware.push_back ({ uid, name.toStdString(), k.first, k.second });
                }
        }
    }
    bool present (const std::string& uid) const
    {
        return std::any_of (hardware.begin(), hardware.end(), [&] (const Card& h) { return h.uid == uid; });
    }

    // La configuració: els ponts que hi han de ser, i com
    void reconcile()
    {
        const Config c = net.locked ([] (comu::Shared& s) { return comu::config (s); });
        if (std::abs (c.rate - rate) > 0.5) { stopAll(); rate = c.rate; }
        std::map<std::string, CardState> st;
        Config fixed = c;
        bool fix = false;
        int ib = 0, ob = 0;
        for (size_t i = 0; i < c.cards.size(); ++i)
        {
            const auto& k = c.cards[i];
            const bool master = c.master == k.uid;
            const int inBase = ib, outBase = ob;
            ib += k.inputs;
            ob += k.outputs;
            CardState cs { k.uid };
            int slot = -1;
            for (int s = 0; s < kMaxCards; ++s)
                if (Bridge* b = bridges[s].load(); b != nullptr && b->card.uid == k.uid) slot = s;
            Bridge* b = slot >= 0 ? bridges[slot].load() : nullptr;
            cs.present = present (k.uid);
            if (b != nullptr && (b->master != master || b->inBase != inBase || b->outBase != outBase || b->card.inputs != k.inputs
                                 || b->card.outputs != k.outputs || ! cs.present || b->failed.load()))
            {
                if (b->failed.load()) log (S (k.name) + U (": la targeta ha fallat; es torna a obrir"));
                stop (slot);
                b = nullptr;
            }
            if (b == nullptr && cs.present && (k.inputs > 0 || k.outputs > 0))
            {
                std::string err;
                b = start (k, inBase, outBase, master, err);
                cs.error = err;
                if (! err.empty() && (status.count (k.uid) == 0 || status[k.uid].error != err)) log (S (k.name) + ": " + S (err));
                // (si en té menys de les que diu la configuració: les que té)
                if (b != nullptr && (b->devIns < k.inputs || b->devOuts < k.outputs))
                {
                    fixed.cards[i].inputs = std::min (k.inputs, b->devIns);
                    fixed.cards[i].outputs = std::min (k.outputs, b->devOuts);
                    fix = true;
                }
            }
            cs.running = b != nullptr;
            st[k.uid] = cs;
        }
        // Les que ja no són a la configuració
        for (int s = 0; s < kMaxCards; ++s)
            if (Bridge* b = bridges[s].load(); b != nullptr && st.count (b->card.uid) == 0) stop (s);
        status = st;
        bool masterOn = false, drift = false;
        for (auto& s : bridges) if (Bridge* b = s.load()) { masterOn = masterOn || b->master; drift = drift || ! b->master; }
        if (! masterOn) unlock();
        if (drift) startNetThread(); else stopNetThread();
        if (fix && net.setConfig (fixed)) log (U ("els canals de les targetes, corregits (els que tenen de debò)"));
    }

    Bridge* start (const Card& k, int inBase, int outBase, bool master, std::string& err)
    {
        int slot = -1;
        for (int s = 0; s < kMaxCards && slot < 0; ++s) if (bridges[s].load() == nullptr) slot = s;
        if (slot < 0) { err = "massa targetes"; return nullptr; }
        const Uid u = parseUid (k.uid);
        juce::AudioIODeviceType* type = u.asio ? asio.get() : wasapi.get();
        if (type == nullptr || u.name.isEmpty()) { err = "no sé obrir aquesta targeta"; return nullptr; }
        std::unique_ptr<juce::AudioIODevice> dev (u.asio ? type->createDevice (u.name, u.name)
                                                         : type->createDevice (u.output ? u.name : juce::String(), u.input ? u.name : juce::String()));
        if (dev == nullptr) { err = "no s'obre"; return nullptr; }
        auto b = std::make_unique<Bridge>();
        b->devIns = u.input ? dev->getInputChannelNames().size() : 0;
        b->devOuts = u.output ? dev->getOutputChannelNames().size() : 0;
        known[k.uid] = { b->devIns, b->devOuts };
        b->ins = std::min (k.inputs, b->devIns);
        b->outs = std::min (k.outputs, b->devOuts);
        // La freqüència de la xarxa, si la pot fer; si no (i no és la mestra), la que s'hi acosti més (el pont la converteix)
        const auto rates = dev->getAvailableSampleRates();
        double r = rate;
        if (! rates.isEmpty() && ! rates.contains (rate))
        {
            if (master) { err = "no va a " + std::to_string ((int) rate) + " Hz"; return nullptr; }
            r = rates[0];
            for (double x : rates) if (std::abs (x - rate) < std::abs (r - rate)) r = x;
        }
        // El buffer: a l'ASIO, 128 (o el més proper per sobre); al WASAPI, el seu
        int buffer = dev->getDefaultBufferSize();
        if (u.asio)
        {
            int best = 0;
            for (int x : dev->getAvailableBufferSizes()) if (x >= 128 && (best == 0 || x < best)) best = x;
            if (best > 0) buffer = best;
        }
        juce::BigInteger inBits, outBits;
        inBits.setRange (0, b->ins, true);
        outBits.setRange (0, b->outs, true);
        const juce::String e = dev->open (inBits, outBits, r, buffer);
        if (e.isNotEmpty()) { err = e.toStdString(); return nullptr; }
        b->cardRate = dev->getCurrentSampleRate();
        b->block = dev->getCurrentBufferSizeSamples();
        b->netRate = rate;
        if (master && std::abs (b->cardRate - rate) > 0.5) { err = "no va a " + std::to_string ((int) rate) + " Hz"; dev->close(); return nullptr; }
        b->card = k;
        b->master = master;
        b->inBase = inBase;
        b->outBase = outBase;
        b->shared = &net.shared();
        b->ringSlot = net.locked ([&] (comu::Shared& s) { return comu::cardSlot (s, k.uid, b->ringGen); });
        const size_t nIn = (size_t) std::max (b->ins, 1), nOut = (size_t) std::max (b->outs, 1);
        b->sIn.assign ((size_t) kMaxFrames * nIn, 0.0f);
        b->sOut.assign ((size_t) kMaxFrames * nOut, 0.0f);
        b->sNet.assign ((size_t) kNetBuffer * nIn, 0.0f);
        b->sNetOut.assign ((size_t) kNetBuffer * nOut, 0.0f);
        const double n = b->block;
        if (master)
            b->delayIn = b->delayOut = (int64_t) (n + kMargin * rate);
        else
        {
            b->inB.prepare (b->ins, 2.0 * n + 2.0 * kNetBuffer * b->cardRate / rate + DriftBridge::kTaps + kMargin * b->cardRate, b->cardRate, rate);
            b->outB.prepare (b->outs, 2.0 * n * rate / b->cardRate + 2.0 * kNetBuffer + DriftBridge::kTaps + kMargin * rate, rate, b->cardRate);
        }
        b->setNominal (win::ticksPerSecond() / b->cardRate);
        Bridge* raw = b.get();
        raw->dev = std::move (dev);
        bridges[slot].store (raw, std::memory_order_release);
        raw->dev->start (raw);
        log (S (k.name) + (master ? U (" (mestra)") : juce::String()) + ": " + juce::String (raw->ins) + U (" entrades, ") + juce::String (raw->outs)
             + U (" sortides, ") + juce::String (raw->cardRate, 0) + " Hz, buffer de " + juce::String (raw->block));
        b.release();
        return raw;
    }
    void stop (int slot)
    {
        Bridge* b = bridges[slot].load();
        if (b == nullptr) return;
        bridges[slot].store (nullptr, std::memory_order_release);      // (el fil de la xarxa el deixa; el pot estar fent servir: 1 s)
        if (b->dev != nullptr) { b->dev->stop(); b->dev->close(); }
        retired.emplace_back (win::seconds(), b);
        log (S (b->card.name) + U (": fora"));
    }
    void stopAll()
    {
        for (int s = 0; s < kMaxCards; ++s) stop (s);
        unlock();
    }
    void unlock()
    {
        if (! lockSent) return;
        net.locked ([] (comu::Shared& s) { return comu::follow (s, Lock {}, (double) win::ticks(), win::ticksPerSecond()); });
        lockSent = false;
        log (U ("rellotge intern"));
    }

    // El rellotge de la mestra, a la xarxa (cada 100 ms). La primera vegada (o si la targeta salta), l'offset: la xarxa
    // salta endavant fins a la targeta
    void follow()
    {
        Bridge* m = nullptr;
        for (auto& s : bridges) if (Bridge* b = s.load(); b != nullptr && b->master) m = b;
        if (m == nullptr) return;
        int64_t count = 0;
        double host = 0, tpf = 0;
        if (! m->timing (count, host, tpf) || tpf <= 0) return;
        if (m->locked.load() && m->lastTpf > 0)
        {
            const double predicted = m->lastSample + (host - m->lastHost) / m->lastTpf;
            if (std::abs (predicted - (double) count) > 1000) { m->locked = false; log (U ("la mestra ha saltat: es torna a enganxar")); }
        }
        if (! m->locked.load())
        {
            comu::Clock c;
            if (! comu::clock (net.shared(), c)) return;
            const double now = (double) win::ticks();
            const double cardNow = (double) count + (now - host) / tpf;
            m->offset = (int64_t) std::ceil (c.sampleAt (now) - cardNow) + 2 * (int64_t) comu::kPeriod;
            m->locked = true;
            log (U ("la xarxa segueix ") + S (m->card.name));
        }
        const Lock l { m->card.uid, (double) m->offset.load(), (double) count, host, tpf };
        const bool ok = net.locked ([&] (comu::Shared& s) { return comu::follow (s, l, (double) win::ticks(), win::ticksPerSecond()); });
        if (ok) lockSent = true;
        else m->error = "la xarxa no accepta el seu rellotge";
        m->lastSample = (double) count;
        m->lastHost = host;
        m->lastTpf = tpf;
    }

    void report()
    {
        ServiceState s;
        s.time = win::seconds();
        for (auto& [uid, cs] : status)
        {
            CardState c = cs;
            for (auto& sl : bridges)
                if (Bridge* b = sl.load(); b != nullptr && b->card.uid == uid)
                {
                    c.ratio = b->master ? 1.0 : (b->ins > 0 ? b->inB.ratio() : 1.0 / std::max (b->outB.ratio(), 1.0e-6));
                    c.dropouts = b->master ? 0 : b->inB.dropouts() + b->outB.dropouts();
                    if (! b->error.empty()) c.error = b->error;
                }
            s.cards.push_back (c);
        }
        s.hardware = hardware;
        net.locked ([&] (comu::Shared& sh) { return comu::setService (sh, s); });
    }

    // ---- El fil de la xarxa (els ponts amb correcció de deriva) ----
    void startNetThread()
    {
        if (netRun.load()) return;
        netRun = true;
        netThread = std::thread ([this] { netLoop(); });
    }
    void stopNetThread()
    {
        netRun = false;
        if (netThread.joinable()) netThread.join();
    }
    void netLoop()
    {
        win::Realtime rt;
        win::Ticker ticker;
        auto& s = net.shared();
        constexpr int64_t B = kNetBuffer;
        comu::Clock c;
        uint64_t seed = 0;
        int64_t next = 0;
        while (netRun.load (std::memory_order_relaxed))
        {
            if (! comu::clock (s, c)) { ticker.sleep (0.001); continue; }
            if (c.seed != seed)
            {
                seed = c.seed;
                next = ((int64_t) std::floor (c.sampleAt ((double) win::ticks()) / (double) B) + 1) * B;
            }
            if (! ticker.waitUntil (c.hostAt ((double) next), netRun, false)) break;
            if (! comu::clock (s, c) || c.seed != seed) continue;
            const double now = c.sampleAt ((double) win::ticks());
            if (now - (double) next > 2.0 * (double) B) next = (int64_t) std::floor (now / (double) B) * B;
            const int64_t N = next;
            for (auto& sl : bridges)
            {
                Bridge* b = sl.load (std::memory_order_acquire);
                if (b == nullptr || b->master) continue;
                // La targeta → la xarxa (a l'hora de sortida: N + B)
                if (b->ins > 0)
                {
                    b->inB.read (b->sNet.data(), (int) B, b->ins, c.hostAt ((double) (N + B)), c.tpf / b->cardTpf());
                    const float* src = b->sNet.data();
                    const int ins = b->ins;
                    comu::writeCard (s, b->ringSlot, b->ringGen, N + B, (int) B,
                                     [&] (int ch, int i) { return src[(size_t) i * (size_t) ins + (size_t) ch]; });
                }
                // La xarxa → la targeta (a l'hora d'entrada: N - B)
                if (b->outs > 0)
                {
                    float* dst = b->sNetOut.data();
                    const int outs = b->outs;
                    comu::fill (s, kInputs + b->outBase, outs, N - B, (int) B, [&] (int d) { return comu::Out { dst + d, outs }; });
                    b->outB.write (dst, (int) B, outs, c.hostAt ((double) (N - B)), c.tpf);
                }
            }
            next += B;
        }
    }
};

class App final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "Console Lab Xarxa Servei"; }
    const juce::String getApplicationVersion() override { return "0.1.0"; }
    bool moreThanOneInstanceAllowed() override { return false; }

    void initialise (const juce::String&) override
    {
        const juce::File dir = juce::File (S (win::configPath())).getParentDirectory();
        dir.createDirectory();
        gLog = std::make_unique<juce::FileLogger> (dir.getChildFile ("servei.log"), U ("Console Lab Xarxa Servei"), 256 * 1024);
        if (! service.start()) quit();
    }
    void shutdown() override
    {
        service.stop();
        gLog = nullptr;
    }
    void systemRequestedQuit() override { quit(); }
    void anotherInstanceStarted (const juce::String&) override {}

private:
    Service service;
};

} // namespace servei

START_JUCE_APPLICATION (servei::App)
