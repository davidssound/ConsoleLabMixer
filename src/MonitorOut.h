// MonitorOut.h - El monitor d'aquest control, a la targeta d'aquest ordinador (els cascos de l'operador, on sigui). El
// so arriba del motor per la xarxa (Link.h: per UDP, a un fil seu, o per la connexió TCP si l'UDP no hi arriba) i va
// a mixer::MonitorStream; surt per la targeta i els canals que es triïn (E/S → MONITOR → SORTIDA). Només sortides: no
// demana el micròfon.
//
// UDP: un port qualsevol (udpPort(), el control el diu al motor) i un testimoni (Inbox::tok, nou a cada connexió): el
// que no el porta no hi entra. Inbox::udpSeen compta els datagrames bons (també els 'P', que el motor envia encara que no
// hi hagi so): si no en compta cap, l'UDP no hi arriba (ControlSession torna al TCP).
//
// La targeta s'obre a la freqüència que ja té (si és la mateixa que fa servir el motor en aquest Mac, no la toca) i el
// MonitorStream remostreja des de la del motor. Sense cap targeta triada no s'obre res i el control no demana el so.
// També es poden triar dues sortides del motor (kMotor; des d'aquest ordinador o des d'un altre: p. ex. uns cascos sense
// fils connectats al motor): llavors no s'obre res aquí ni arriba so per la xarxa; el motor el treu directe per les
// sortides firstChannel() i +1, amb el retard dels mains. La tria es desa a la configuració del control
// ("monitorDevice", "monitorFirst"; de quin motor són les sortides, "monitorMotor": ControlSession::chooseMonitorOut).
#pragma once
#include <juce_audio_devices/juce_audio_devices.h>
#include <mutex>
#include "Link.h"
#include "mixer/MonitorStream.h"

namespace control
{

class MonitorOut : private juce::AudioIODeviceCallback
{
public:
    // shot: les proves (no obre cap targeta ni desa res)
    MonitorOut (juce::PropertiesFile& s, bool shotMode) : settings (s), shot (shotMode)
    {
        udp.startThread (juce::Thread::Priority::high);
        if (! shot) open (settings.getValue ("monitorDevice"), settings.getIntValue ("monitorFirst", 0), false);
    }
    ~MonitorOut() override { close(); udp.stop(); }

    // El que arriba de la xarxa: compartit (la connexió el pot fer servir encara un moment després que se'n vagi la sessió)
    struct Inbox
    {
        mixer::MonitorStream stream;
        std::atomic<juce::uint32> tok { 1 };              // (el dels datagrames d'ara)
        std::atomic<uint64_t> udpSeen { 0 };              // datagrames bons que han arribat
        std::atomic<bool> blockUdp { false };             // (les proves: com si un tallafocs no el deixés passar)
        // (el fil de la connexió TCP) un bloc 'A': al coixí. Torna si ho era
        bool receive (const juce::MemoryBlock& b)
        {
            if (b.getSize() < 1 || static_cast<const char*> (b.getData())[0] != clink::AudioMsg) return false;
            put (static_cast<const juce::uint8*> (b.getData()), b.getSize(), tcpL, tcpR);
            return true;
        }
        // (el fil de l'UDP) un datagrama
        void receiveUdp (const juce::uint8* d, int size)
        {
            if (blockUdp.load() || clink::udpToken (d, size) != tok.load()) return;
            udpSeen.fetch_add (1);
            if (d[clink::kUdpHeader] == (juce::uint8) clink::AudioMsg) put (d + clink::kUdpHeader, (size_t) (size - clink::kUdpHeader), udpL, udpR);
        }

    private:
        std::vector<float> tcpL = std::vector<float> (65536), tcpR = std::vector<float> (65536);
        std::vector<float> udpL = std::vector<float> (65536), udpR = std::vector<float> (65536);
        std::mutex writing;                               // (TCP i UDP poden coincidir un moment, en canviar)
        void put (const juce::uint8* d, size_t size, std::vector<float>& L, std::vector<float>& R)
        {
            int64_t index = 0;
            double rate = 0.0;
            if (const int n = clink::readAudio (d, size, index, rate, L.data(), R.data()); n > 0)
            {
                const std::lock_guard<std::mutex> l (writing);
                stream.write (index, rate, L.data(), R.data(), n);
            }
        }
    };
    const std::shared_ptr<Inbox> inbox = std::make_shared<Inbox>();
    mixer::MonitorStream& stream() const { return inbox->stream; }
    // El port UDP on escolta (0: no se n'ha pogut obrir cap)
    int udpPort() const { return udp.port; }

    // ---- La targeta ---------------------------------------------------------------------------------------------
    // Les targetes amb sortides d'aquest ordinador (les torna a buscar: se n'hi pot haver connectat una)
    juce::StringArray devices()
    {
        if (auto* t = type()) { t->scanForDevices(); return t->getDeviceNames (false); }
        return {};
    }
    // Les sortides del motor: first és la primera
    static constexpr const char* kMotor = "@motor";
    bool direct() const { return want == kMotor; }
    // Obre la targeta ("": cap; kMotor: la del motor, directe) amb els canals first, first + 1. Torna l'error ("" si va bé)
    juce::String open (const juce::String& name, int first, bool save = true)
    {
        close();
        error.clear();
        want = name;
        firstCh = std::max (0, first);
        if (save && ! shot) { settings.setValue ("monitorDevice", name); settings.setValue ("monitorFirst", firstCh); settings.saveIfNeeded(); }
        if (name.isEmpty() || name == kMotor || shot) { changed(); return {}; }
        juce::AudioDeviceManager::AudioDeviceSetup st;
        st.outputDeviceName = name;
        st.inputDeviceName.clear();
        st.useDefaultInputChannels = false;
        st.useDefaultOutputChannels = false;
        st.inputChannels.clear();
        st.outputChannels.clear();
        st.outputChannels.setBit (firstCh);
        st.outputChannels.setBit (firstCh + 1);              // (si la targeta només en té un, JUCE el treu)
        st.sampleRate = 0;                                   // (la que ja té)
        st.bufferSize = 128;                                 // (o la més propera)
        if (! inited) { error = dm.initialise (0, 2, nullptr, false, {}, &st); inited = true; }
        else error = dm.setAudioDeviceSetup (st, true);
        if (error.isEmpty() && dm.getCurrentAudioDevice() == nullptr) error = juce::String::fromUTF8 ("No s'ha pogut obrir ") + name;
        if (error.isEmpty()) dm.addAudioCallback (this);
        else dm.closeAudioDevice();
        changed();
        return error;
    }
    void close()
    {
        dm.removeAudioCallback (this);
        dm.closeAudioDevice();
        open_ = false;
    }
    // La que s'ha triat (pot ser que no s'hagi pogut obrir: error) i la que és oberta
    juce::String chosen() const { return want; }
    int firstChannel() const { return firstCh; }
    bool isOpen() const { return open_; }
    // Si en vol el so (el motor només l'envia als que el volen): si té la targeta oberta (o, a les proves, forceAudio)
    bool wantsAudio() const { return ! direct() && (open_ || forceAudio); }
    bool forceAudio = false;
    juce::String deviceName() const { auto* d = dm.getCurrentAudioDevice(); return d != nullptr ? d->getName() : juce::String(); }
    // Els parells de canals de la targeta oberta ("1-2", "3-4"...; la primera de cada parell: k * 2)
    juce::StringArray channelPairs() const
    {
        juce::StringArray a;
        if (auto* d = dm.getCurrentAudioDevice())
        {
            const int n = d->getOutputChannelNames().size();
            for (int k = 0; k < n; k += 2) a.add (k + 1 < n ? juce::String (k + 1) + "-" + juce::String (k + 2) : juce::String (k + 1));
        }
        return a;
    }
    // El retard del monitor: el coixí de la xarxa, el buffer i el de la targeta (ms; -1: no sona)
    double latencyMs() const
    {
        auto* d = dm.getCurrentAudioDevice();
        if (d == nullptr || ! stream().playing()) return -1.0;
        const double r = d->getCurrentSampleRate();
        return stream().latencyMs() + (r > 0 ? 1000.0 * (d->getCurrentBufferSizeSamples() + d->getOutputLatencyInSamples()) / r : 0.0);
    }
    juce::String error;
    std::function<void()> onChange;                      // (fil de missatges) s'ha obert o tancat

private:
    juce::PropertiesFile& settings;
    bool shot = false, inited = false;
    std::atomic<bool> open_ { false };
    juce::String want;
    int firstCh = 0;
    juce::AudioDeviceManager dm;

    // El fil que escolta l'UDP
    struct UdpIn : juce::Thread
    {
        explicit UdpIn (std::shared_ptr<Inbox> in) : juce::Thread ("Console Lab Mixer: el so del monitor (UDP)"), inbox (std::move (in))
        {
            if (sock.bindToPort (0)) port = sock.getBoundPort();
        }
        void stop() { signalThreadShouldExit(); sock.shutdown(); stopThread (1000); }
        void run() override
        {
            std::vector<juce::uint8> buf (65536);
            while (! threadShouldExit() && port > 0)
            {
                if (sock.waitUntilReady (true, 100) != 1) continue;
                const int n = sock.read (buf.data(), (int) buf.size(), false);
                if (n > 0) inbox->receiveUdp (buf.data(), n);
                else if (n < 0) wait (10);
            }
        }
        std::shared_ptr<Inbox> inbox;
        juce::DatagramSocket sock { false };
        int port = 0;
    };
    UdpIn udp { inbox };

    juce::AudioIODeviceType* type()
    {
        auto& types = dm.getAvailableDeviceTypes();
        for (auto* t : types) if (t->getTypeName() == dm.getCurrentAudioDeviceType()) return t;
        return types.isEmpty() ? nullptr : types[0];
    }
    void changed() { if (onChange) onChange(); }

    std::atomic<double> fsNow { 0.0 };                   // (la freqüència de la targeta oberta)
    void audioDeviceAboutToStart (juce::AudioIODevice* d) override { inbox->stream.restart(); fsNow = d->getCurrentSampleRate(); open_ = true; }
    void audioDeviceStopped() override { open_ = false; }
    void audioDeviceIOCallbackWithContext (const float* const*, int, float* const* out, int numOut, int n,
                                           const juce::AudioIODeviceCallbackContext&) override
    {
        if (numOut <= 0) return;
        inbox->stream.read (out[0], numOut > 1 ? out[1] : nullptr, n, fsNow.load (std::memory_order_relaxed));
        for (int k = 2; k < numOut; ++k) juce::FloatVectorOperations::clear (out[k], n);
    }
};

} // namespace control
