// MotorSession.h - El motor del Console Lab Mixer (l'app Console Lab Mixer Motor): el xou (model), el so (motor i
// fils), la targeta, els plugins i els efectes, el MIDI i el timecode, la gravació, les escenes i el desfer. Els
// controls (la interfície, l'app Console Lab Mixer) s'hi connecten per la xarxa: MotorServer.h.
#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <set>
#include "mixer/MixerModel.h"
#include "mixer/MixerEngine.h"
#include "mixer/FxInsert.h"
#include "mixer/Scenes.h"
#include "mixer/AutoMix.h"
#include "AudioBlockLoad.h"
#include "TallsLog.h"
#include "PluginRack.h"
#include "MultiCard.h"
#include "Escolta.h"
#if JUCE_MAC
 #include <pthread.h>
 #include <sys/qos.h>
 #include <mach/mach.h>
 #include <mach/mach_time.h>
 #include <mach/thread_policy.h>
#endif
#if JUCE_WINDOWS
void winMakeRealtime (double periodMs);                  // (WinRealtime.cpp)
void winAppStart();                                      // (WinRealtime.cpp: en engegar, que Windows no freni l'app)
void winPreferFastCores();                               // (WinRealtime.cpp: el fil que crida, als nuclis ràpids)
#endif

namespace motor
{
inline juce::String U (const char* s) { return juce::String::fromUTF8 (s); }
inline juce::String S (const std::string& s) { return juce::String::fromUTF8 (s.c_str()); }

// Un fil de les tires en temps real, com el de la targeta: cada "periodMs" pot fer servir fins al 80 % del període
// (també mentre gira esperant feina). Sense període (la targeta encara no ha arrencat): prioritat alta normal.
inline void makeRealtime (double periodMs)
{
   #if JUCE_MAC
    if (periodMs <= 0.0) { pthread_set_qos_class_self_np (QOS_CLASS_USER_INTERACTIVE, 0); return; }
    mach_timebase_info_data_t tb {};
    mach_timebase_info (&tb);
    auto abs = [&] (double ms) { return (uint32_t) (ms * 1.0e6 * tb.denom / tb.numer); };
    const double constraint = std::min (periodMs, 50.0), computation = std::min (0.8 * periodMs, 40.0);
    thread_time_constraint_policy_data_t p {};
    p.period = abs (periodMs); p.computation = abs (computation); p.constraint = abs (std::max (constraint, computation)); p.preemptible = 1;
    thread_policy_set (pthread_mach_thread_np (pthread_self()), THREAD_TIME_CONSTRAINT_POLICY, (thread_policy_t) &p, THREAD_TIME_CONSTRAINT_POLICY_COUNT);
   #elif JUCE_WINDOWS
    winMakeRealtime (periodMs);
   #else
    juce::ignoreUnused (periodMs);
   #endif
}

// ============================================================================================================
// Sessió: l'escena (model), el motor, els fils, la targeta i els plugins
// ============================================================================================================
class Session : private juce::Timer, public juce::AudioIODeviceCallback, private juce::MidiInputCallback
{
public:
    // shot: per a les captures i les proves (--shot): sense targeta i sense desar res. own: una configuració a part (les
    // proves que en canvien coses: no toquen la de l'app)
    explicit Session (bool shotMode = false, const juce::File& own = {}) : shot (shotMode)
    {
        juce::PropertiesFile::Options opt;
        opt.applicationName = "Console Lab Mixer"; opt.filenameSuffix = ".settings"; opt.folderName = "Console Lab Mixer";
        opt.osxLibrarySubFolder = "Application Support";
        settings = own != juce::File() ? std::make_unique<juce::PropertiesFile> (own, opt) : std::make_unique<juce::PropertiesFile> (opt);
        rack = std::make_unique<PluginRack> (*settings);
        // la barra de la finestra d'un plugin (ON / OFF i MIX): a l'escena, com si es toqués a la tira
        rack->host.on = [this] (const std::string& uid) { int id; std::string p; return findPlugin (uid, id, p) ? (model.getFlag (id, pluginOnPath (p)) ? 1 : 0) : -1; };
        rack->host.setOn = [this] (const std::string& uid, bool v) { int id; std::string p; if (findPlugin (uid, id, p)) { model.setFlag (id, pluginOnPath (p), v); changed(); } };
        rack->host.mix = [this] (const std::string& uid) { int id; std::string p; return findPlugin (uid, id, p) ? model.getNum (id, p + "/mix", 100.0) : 100.0; };
        rack->host.setMix = [this] (const std::string& uid, double v)
        {
            int id; std::string p;
            if (! findPlugin (uid, id, p)) return;
            model.setNum (id, p + "/mix", v);
            if (auto* pl = rack->find (uid)) pl->setMix ((float) (v / 100.0));         // (ara mateix; el pla nou diu el mateix)
            changed();
        };
        rack->host.where = [this] (const std::string& uid)
        {
            int id; std::string p;
            if (! findPlugin (uid, id, p)) return U ("(ja no és a l'escena)");
            const juce::String at = p.rfind ("ins/", 0) == 0 ? U ("insert ") + juce::String (std::stoi (p.substr (4)) + 1)
                                  : p.rfind ("gate", 0) == 0 ? U ("al lloc del GATE") : U ("al lloc de la DINÀMICA");
            return S (model.name (id)) + U ("  ·  ") + at;
        };

        // Fils per a les tires: els nuclis menys dos (un per a l'àudio, un per a la resta), fins a 8. Quants hi
        // treballen depèn de la feina (updateThreads). Cada fil: temps real amb el període de la targeta, i al
        // workgroup d'àudio del Mac (perquè el sistema el tracti com el fil de la targeta: nuclis ràpids, a temps).
        const int hw = (int) std::thread::hardware_concurrency();
        pool = std::make_unique<mixer::TaskPool> (juce::jlimit (1, 8, hw - 2), [this] (int)
        {
            juce::AudioWorkgroup wg;
            double period = 0.0;
            {
                const std::lock_guard<std::mutex> l (threadMutex);
                wg = workgroup; period = periodMs;
            }
            makeRealtime (period);
            static thread_local juce::WorkgroupToken token;          // (es destrueix al mateix fil, quan acaba)
            if (wg) wg.join (token); else token.reset();
            juce::FloatVectorOperations::disableDenormalisedNumberSupport();
        });
        engine.setRunner (pool.get());

        // L'últim xou (o un de nou): el motor el desa sol (autosaveFile) i el torna a obrir en engegar
        showPath = settings->getValue ("mixerFile");
        const juce::File last = autosaveFile();
        if (shot || ! (last.existsAsFile() && model.load (last.loadFileAsString().toStdString()))) { model.newScene (8); showPath.clear(); }
        unsaved = ! shot && settings->getBoolValue ("mixerUnsaved", false);
        if (! shot && showPath.isEmpty()) fromTemplate = settings->getValue ("mixerTemplate");
        savedVer = seenVer = model.version();
        resetHistory();

        if (! shot)
        {
            // diverses targetes: l'agregat es torna a fer abans d'obrir la targeta (la configuració el diu pel nom)
            cards = splitCards (settings->getValue ("multiCards"));
            clockCard = settings->getValue ("multiClock").toStdString();
            // (les configuracions d'abans: entrades i sortides de totes, en l'ordre de l'agregat)
            inOrder = settings->containsKey ("multiIns") ? splitCards (settings->getValue ("multiIns")) : cards;
            outOrder = settings->containsKey ("multiOuts") ? splitCards (settings->getValue ("multiOuts")) : cards;
            if (cards.size() >= 2)
            {
                std::string err;
                if (! multicard::create (cards, clockCard, err)) std::printf ("Diverses targetes: %s\n", err.c_str());
                updateRemap();
            }
            auto xml = settings->getXmlValue ("audioDevice");
            dm.initialise (mixer::Engine::kMaxPhys, mixer::Engine::kMaxPhys, xml.get(), true);
           #if JUCE_WINDOWS
            if (xml == nullptr) preferAsio();                       // (la primera vegada)
           #endif
            dm.addAudioCallback (this);
            ltcIn = settings->getIntValue ("ltcIn", -1);
            openMidi();
        }
        beginLoad();                                                      // (els plugins del xou: la pantalla de càrrega)
        startTimerHz (30);
    }
    ~Session() override
    {
        stopTimer();
        midiIns.clear();                                                   // (el fil del MIDI ja no ens crida)
        stopRecording();
        if (! shot) dm.removeAudioCallback (this);
        saveState();
        rack->closeEditors();
        if (! shot && multicard::exists()) { dm.closeAudioDevice(); multicard::destroy(); }
    }

    // ---- Gravar (Arxiu -> Grava, ⌘R; el botó de la barra de dalt) ---------------------------------------------
    // Les fonts són de l'escena (Model::recSources). Cada una, un WAV (estèreo; mono si la presa és mono) a una carpeta
    // nova per presa, dins de la carpeta de gravar. El motor hi passa l'àudio al fil d'àudio (RecordSink) i un
    // ThreadedWriter per fitxer l'escriu al disc des d'un altre fil (amb 4 s de coixí).
    class Recorder : public mixer::Engine::RecordSink
    {
    public:
        Recorder() { thread.startThread(); }
        ~Recorder() override { close(); thread.stopThread (4000); }
        // (fil de missatges; el motor encara no hi escriu)
        void open (std::vector<std::unique_ptr<juce::AudioFormatWriter>> ws, double rate)
        {
            close();
            for (auto& w : ws)
                writers.push_back (w != nullptr ? std::make_unique<juce::AudioFormatWriter::ThreadedWriter> (w.release(), thread, (int) (rate * 4.0)) : nullptr);
            drops = 0;
        }
        // (fil de missatges; el motor ja no hi escriu: setRecordSink (nullptr) abans) Els fitxers es tanquen
        void close() { writers.clear(); }
        void record (int k, const float* L, const float* R, int n) override
        {
            if (k < 0 || k >= (int) writers.size() || writers[(size_t) k] == nullptr) return;
            const float* ch[2] = { L, R != nullptr ? R : L };
            if (! writers[(size_t) k]->write (ch, n)) drops.fetch_add (1, std::memory_order_relaxed);   // (el disc no arriba)
        }
        std::atomic<int> drops { 0 };
    private:
        juce::TimeSliceThread thread { "Console Lab Mixer: grava" };
        std::vector<std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter>> writers;
    };
    Recorder recorder;
    bool recording = false;
    juce::File recTake;                              // la carpeta de la presa d'ara (o de l'última)
    juce::Time recStarted;
    juce::File recDir;                               // (les proves: una carpeta a part, sense tocar la configuració)
    juce::File recFolder() const
    {
        if (recDir.getFullPathName().isNotEmpty()) return recDir;
        const juce::File f (settings->getValue ("recFolder"));
        return f.getFullPathName().isNotEmpty() ? f : juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Console Lab Mixer");
    }
    int recBits() const { return settings->getIntValue ("recBits", 24) == 32 ? 32 : 24; }
    static juce::String tapLabel (int tap) { return tap == mixer::TapInput ? U ("entrada") : tap == mixer::TapPre ? U ("pre") : U ("post"); }
    // Comença (torna l'error, o "")
    juce::String startRecording()
    {
        if (recording) return {};
        const auto src = model.recSources();
        if (src.empty()) return U ("No hi ha res per gravar: tria les fonts a Arxiu → Gravació...");
        std::vector<mixer::Engine::RecSrc> es;
        for (const auto& x : src) es.push_back ({ x.strip, x.tap });
        engine.setRecord (es);
        publishNow();                                                       // (ara el motor sap quines són mono)
        auto fail = [this] (const juce::String& e) { engine.setRecord ({}); publishNow(); return e; };
        const juce::File dir = recFolder().getChildFile (juce::File::createLegalFileName (sceneName() + " " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H.%M.%S")));
        if (! dir.createDirectory()) return fail (U ("No es pot crear la carpeta ") + dir.getFullPathName());
        std::vector<std::unique_ptr<juce::AudioFormatWriter>> ws;
        juce::WavAudioFormat wav;
        for (size_t k = 0; k < src.size(); ++k)
        {
            const unsigned ch = engine.recordMono ((int) k) ? 1u : 2u;
            juce::String name = juce::String ((int) k + 1).paddedLeft ('0', 2) + " " + S (model.name (src[k].strip));
            if (src[k].tap != mixer::TapPost) name << " (" << tapLabel (src[k].tap) << ")";
            const juce::File f = dir.getChildFile (juce::File::createLegalFileName (name) + ".wav");
            auto* os = new juce::FileOutputStream (f);
            if (os->failedToOpen()) { delete os; return fail (U ("No es pot escriure ") + f.getFullPathName()); }
            std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (os, rate, ch, recBits(), {}, 0));
            if (w == nullptr) { delete os; return fail (U ("No es pot fer el WAV ") + f.getFullPathName()); }
            ws.push_back (std::move (w));
        }
        recorder.open (std::move (ws), rate);
        engine.setRecordSink (&recorder);
        recording = true; recTake = dir; recStarted = juce::Time::getCurrentTime();
        changed();
        return {};
    }
    void stopRecording()
    {
        if (! recording) return;
        engine.setRecordSink (nullptr);
        recorder.close();                                                   // (el que quedava a la cua s'escriu i es tanca)
        engine.setRecord ({});
        publishNow();
        recording = false;
        changed();
    }

    // ---- Reconèixer què entra per cada canal (Reconeix les entrades... i Processa els canals...) -----
    // El motor escolta l'entrada de tots els canals (Engine::setListen: el fil d'àudio la deixa a un anell per tira) i el
    // temporitzador la passa al classificador (Escolta: en una cua a part). Els controls en veuen el resultat a l'estat
    // ("escolta"); el que s'hi aplica (nom, color, LO CUT) ho fa el control al xou, com qualsevol altre canvi.
    bool listening = false;
    juce::Time listenStarted;
    std::vector<Escolta::Result> heard;              // l'últim resultat (es queda quan s'atura, fins que torna a començar)
    void startListening()
    {
        if (listening || ! Escolta::available()) return;
        syncNames();
        escolta.reset();
        heard.clear();
        listenSig.clear();
        listenSkip.clear();
        for (auto& [id, j] : autos) j.fed = 0.0;                         // (els AUTO també tornen a començar)
        listening = true; listenStarted = juce::Time::getCurrentTime(); listenTick = 0;
        publishNow();
        changed();
    }
    void stopListening()
    {
        if (! listening) return;
        listening = false;
        pumpListen (true);                                                  // (el que quedava als anells; i el resultat)
        publishNow();
        changed();
    }
    // L'instrument d'un canal, triat a mà en un control (el desplegable de Reconeix les entrades; "": el que se sent;
    // "?": el que se sent, encara que el nom del canal digui un instrument). Val per a tot (les dues finestres i els
    // AUTO) fins que es canvia o s'obre un altre xou (fresh)
    void fixInstrument (int id, const std::string& key)
    {
        if (model.kind (id) != mixer::Kind::Channel || model.strip (id) == nullptr || ! Escolta::available()) return;
        syncNames();
        escolta.fix (id, key);
        escolta.update (true);
        heard = escolta.results();
        changed();
    }
    // L'estil de l'EQ de partida (el perfil de la mescla del control que l'ha enviat l'últim: Recon.h, eqStyles)
    std::string eqStyle;
    void setEqStyle (const std::string& profile)
    {
        if (profile == eqStyle) return;
        eqStyle = profile;
        escolta.setStyle (profile);
        syncNames();
        if (! Escolta::available() || heard.empty()) { changed(); return; }
        escolta.update (true);                                             // (el que ja s'ha sentit, amb l'estil nou)
        heard = escolta.results();
        changed();
    }
    // L'instrument que diu el nom de cada canal (BOMBO, CAIXA, VEU 2...: Recon.h, keyFromName): un canal anomenat no
    // canvia d'instrument mentre se l'escolta (Escolta::setNames). Torna si ha canviat
    std::map<int, std::string> namedKeys;
    bool syncNames()
    {
        std::map<int, std::string> k;
        for (int id : channelIds()) if (auto key = mixer::recon::keyFromName (model.name (id)); ! key.empty()) k[id] = key;
        if (k == namedKeys) return false;
        namedKeys = std::move (k);
        escolta.setNames (namedKeys);
        return true;
    }
    // (el temporitzador, si l'escena ha canviat; les proves) Un nom nou: l'instrument del canal, el que diu; el que ja
    // s'ha sentit, amb aquest (mentre s'escolta, ja ho fa pumpListen)
    void refreshNames()
    {
        if (Escolta::available() && syncNames() && ! listening && ! heard.empty()) { escolta.update (true); heard = escolta.results(); changed(); }
    }
    void forgetInstruments()
    {
        escolta.forgetFixed();
        heard.erase (std::remove_if (heard.begin(), heard.end(), [] (const Escolta::Result& r) { return r.guess.why == "triat"; }), heard.end());
    }
    std::vector<int> channelIds() const
    {
        std::vector<int> v;
        for (int id : model.stripIds()) if (model.kind (id) == mixer::Kind::Channel) v.push_back (id);
        return v;
    }
    // Els canals que s'escolten: tots (les finestres Reconeix les entrades i Processa els canals) o els dels AUTO
    bool listenActive() const { return listening || ! autos.empty(); }
    std::vector<int> listenList() const
    {
        if (listening) return channelIds();
        std::vector<int> v;
        for (const auto& [id, j] : autos) v.push_back (id);
        return v;
    }

    // ---- La MESCLA AUTOMÀTICA (el botó de dalt de la finestra principal; core/mixer/AutoMix.h) -----------------------
    // Mentre és engegada, el motor escolta tots els canals abans del fader (Engine::setPreListen) i, cada autoStepSecs
    // segons, mou una mica els faders perquè cada instrument quedi al seu volum respecte de la veu (la taula de les
    // prioritats del control que l'ha engegada: mixTarget). La referència (el volum de la mescla) es pren durant els
    // primers kAutoWarmSecs (sense canviar-lo: la mitjana dels canvis, zero) i després es queda: cada canal només es
    // mou pels seus canvis (si el cantant canta més fort, baixa la veu, i no puja la resta). Com a molt 1 dB cada
    // autoSecsPerDb segons, res si hi falta menys de mig dB, i cap fader a més de ±autoRange dB d'on era quan es va
    // engegar. Un fader que algú mou es queda on l'ha deixat (el retoc: offset; autoMixForget els oblida). Els canals en
    // mute, tancats (-60 dB o menys) o que no sonen no es toquen: un canal sona quan la seva porta obriria (el pic de
    // l'entrada arriba al llindar de la porta, gate/thr, encara que sigui apagada). L'instrument: el reconegut o triat (Reconeix les
    // entrades) o, si no, el nom de la tira (BOMBO, TOM 2...); si no se sap, el genèric. Els seus moviments no fan passos
    // de desfer. Obrir un xou l'apaga.
    // Escolta també el main (la seva entrada) i hi busca cada canal (AutoMix.h, MixFit): el volum de cada canal és el que
    // té al main (el seu més el camí: el pan, l'envio, els busos i el que hi facin). Un canal que no hi arriba (a menys de
    // kAutoAwayDb) no es toca. Si algú canvia per on hi arriba (el fader o el mute d'un bus, un envio, un pan: autoRoute),
    // el camí es torna a mesurar i el canvi és un retoc (com moure el fader): la mescla automàtica no el desfà.
    // I la veu dins la banda (MixFit::voice): mentre la veu principal canta, si queda menys de autoVoiceMargin dB per
    // sobre de la resta del main a 1-4 kHz (on s'entén la lletra), la banda (tots els canals que no són la veu) baixa a
    // poc a poc (autoDuck, com a molt kAutoMaxDuck dB, a la mateixa velocitat que els faders); si la veu en té de sobres,
    // torna a pujar. La veu no es puja mai (l'acoblament). Mentre la veu no canta, es queda com està. Després dels
    // primers kAutoWarmSecs (la referència ja presa). autoVoiceMargin NaN: no es mira (el control el tria pel perfil).
    struct AutoMixCh
    {
        mixer::automix::Meter meter;
        std::string sig;                             // (inputSig: si canvia, el volum es torna a mesurar)
        double lastSet = std::nan (""), home0 = std::nan (""), home = 0.0, offset = 0.0, want = std::nan ("");
        bool rebase = false;                         // l'han mogut a mà: es queda on l'han deixat (AutoMix.h, step)
        int state = 0;                               // 0: no sona prou, 1: es mescla, 2: en mute o tancat, 3: no arriba al main
        std::string key;
        float lufs = -120.0f;
        double path = std::nan ("");                 // el camí fins al main (dB, sense el fader; NaN: encara no se sap)
        std::string route;                           // per on hi arriba (autoRoute: si canvia, l'han canviat)
        bool reroute = false;                        // l'han canviat: s'espera a tornar-lo a mesurar (i és un retoc)
        std::vector<float> bL, bR, iL, iR;           // (pumpAutoMix) el so d'abans del fader i l'entrada, per a MixFit
    };
    bool autoMixOn = false;
    double autoSecsPerDb = 20.0, autoStepSecs = 3.0, autoRange = 6.0;
    mixer::recon::MixTargets autoTargets;
    std::map<int, AutoMixCh> autoCh;
    double autoClock = 0.0, autoNext = 0.0;
    double autoK = std::nan ("");                    // la referència (AutoMix.h, step: k0), un cop presa
    static constexpr double kAutoWarmSecs = 30.0;
    static constexpr int kAutoPathMin = 3;           // (estimacions de MixFit) per donar el camí d'un canal per sabut
    static constexpr double kAutoAwayDb = -40.0;     // un camí per sota: el canal no arriba al main
    double autoVoiceMargin = std::nan ("");          // (dB) la veu per sobre de la banda a 1-4 kHz; NaN: no es mira
    double autoDuck = 0.0;                           // (dB, <= 0) quant s'ha baixat la banda perquè no tapi la veu
    double autoVoiceDb = std::nan ("");              // l'última mesura de la veu dins la banda (MixFit::voice)
    uint64_t autoVoiceSeen = 0;                      // (autoMixStep) els blocs de la veu que ja s'han vist
    static constexpr double kAutoMaxDuck = 6.0, kAutoVoiceDead = 1.0;   // (dB) com a molt; res si és a menys d'1 dB del marge
    static constexpr int kAutoVoiceMin = 5;          // (estimacions) per donar la veu dins la banda per sabuda
    mixer::automix::MixFit autoFit;
    std::vector<const void*> autoRings;              // (pumpAutoMix) els anells que es llegeixen: si són uns altres, de nou
    uint64_t autoDropped = 0;                        // (pumpAutoMix) les mostres que s'hi han perdut
    int firstMain() const { for (int id : model.stripIds()) if (model.kind (id) == mixer::Kind::Main) return id; return -1; }
    void setAutoMix (bool on, double secsPerDb, double stepSecs, double range, const std::string& targets, double voiceMargin = std::nan (""))
    {
        autoVoiceMargin = std::isnan (voiceMargin) ? voiceMargin : std::clamp (voiceMargin, -20.0, 30.0);
        if (std::isnan (autoVoiceMargin)) autoDuck = 0.0;
        autoSecsPerDb = std::clamp (secsPerDb, 2.0, 600.0);
        autoStepSecs = std::clamp (stepSecs, 1.0, 30.0);
        autoRange = std::clamp (range, 1.0, 30.0);
        autoTargets = mixer::recon::parseMixTargets (targets);
        if (on != autoMixOn)
        {
            autoMixOn = on;
            autoCh.clear(); autoClock = 0.0; autoNext = autoStepSecs; autoK = std::nan ("");
            autoFit.reset(); autoRings.clear();
            autoDuck = 0.0; autoVoiceDb = std::nan (""); autoVoiceSeen = 0;
            publishNow();
        }
        changed();
    }
    void autoMixForget() { for (auto& [id, c] : autoCh) { c.offset = 0.0; c.home = c.home0; c.rebase = false; } changed(); }
    // L'instrument d'un canal: el triat; si no, el que diu el nom de la tira; si no, el reconegut
    std::string instrumentKey (int id) const
    {
        for (const auto& r : heard) if (r.id == id && r.guess.why == "triat") return r.guess.key;
        if (auto k = mixer::recon::keyFromName (model.name (id)); ! k.empty()) return k;
        for (const auto& r : heard) if (r.id == id && ! r.guess.key.empty()) return r.guess.key;
        return {};
    }
    // (el temporitzador, ~10 per segon; les proves) El so de cada canal, als mesuradors, i el del main, a MixFit; i, quan
    // toca, un pas. Tots els anells es llegeixen junts (tantes mostres de l'un com dels altres: són del mateix moment)
    void pumpAutoMix()
    {
        constexpr int kMax = 8192;
        struct Rings { int id; std::shared_ptr<mixer::MonRing> pre, in; };
        std::vector<Rings> rs;
        for (int id : channelIds())
            if (auto a = engine.preRing (id), b = engine.preInRing (id); a != nullptr && b != nullptr) rs.push_back ({ id, a, b });
        const auto mix = engine.mixRing();
        std::vector<const void*> ptrs { mix.get() };
        uint64_t dropped = mix != nullptr ? mix->dropped.load() : 0;
        for (const auto& r : rs) { ptrs.push_back (r.pre.get()); ptrs.push_back (r.in.get()); dropped += r.pre->dropped.load() + r.in->dropped.load(); }
        auto restart = [this] { autoRings.clear(); engine.restartPreListen(); publishNow(); };   // (tots de nou, junts)
        if (ptrs != autoRings) { autoRings = ptrs; autoFit.reset(); autoDropped = dropped; }
        else if (dropped != autoDropped) { restart(); return; }                                   // (se n'han perdut: ja no van junts)
        int avail = rs.empty() ? 0 : mix != nullptr ? mix->available() : std::numeric_limits<int>::max();
        for (const auto& r : rs) avail = std::min ({ avail, r.pre->available(), r.in->available() });
        autoBuf.resize (2 * kMax); autoInBuf.resize (2 * kMax);
        for (auto* v : { &autoMixL, &autoMixR }) v->resize (kMax);
        std::vector<mixer::automix::MixFit::Src> src;
        int got = 0;
        bool apart = false;
        while (avail > 0)
        {
            const int n = std::min (avail, kMax);
            src.clear();
            uint64_t first = 0, f1 = 0, f2 = 0;
            for (size_t k = 0; k < rs.size(); ++k)
            {
                const int id = rs[k].id;
                auto& c = autoCh[id];
                if (const auto sg = inputSig (id); sg != c.sig) { c.meter.reset(); c.sig = sg; }   // (un altre TRIM o una altra entrada: de nou)
                const bool st = model.stereo (id);
                rs[k].pre->read (autoBuf.data(), n, f1);
                rs[k].in->read (autoInBuf.data(), n, f2);
                if (k == 0) first = f1;
                apart = apart || f1 != first || f2 != first;
                for (auto* v : { &c.bL, &c.bR, &c.iL, &c.iR }) v->resize (kMax);
                for (int i = 0; i < n; ++i)
                {
                    c.bL[(size_t) i] = autoBuf[(size_t) (2 * i)]; c.bR[(size_t) i] = autoBuf[(size_t) (2 * i + 1)];
                    c.iL[(size_t) i] = autoInBuf[(size_t) (2 * i)]; c.iR[(size_t) i] = autoInBuf[(size_t) (2 * i + 1)];
                }
                c.meter.feed (c.bL.data(), st ? c.bR.data() : nullptr, c.iL.data(), st ? c.iR.data() : nullptr, n, rate);
                const double f = model.getNum (id, "fdr", 0);
                const bool closed = f <= mixer::automix::kFaderLo || model.getFlag (id, "mute");
                src.push_back ({ id, c.bL.data(), st ? c.bR.data() : nullptr, engine.preDelay (id), closed ? std::nan ("") : f,
                                 mixer::automix::isVoice (c.key), c.iL.data(), st ? c.iR.data() : nullptr, (float) model.getNum (id, "gate/thr", -40) });
            }
            if (mix != nullptr)
            {
                mix->read (autoBuf.data(), n, f1);
                apart = apart || f1 != first;
                for (int i = 0; i < n; ++i) { autoMixL[(size_t) i] = autoBuf[(size_t) (2 * i)]; autoMixR[(size_t) i] = autoBuf[(size_t) (2 * i + 1)]; }
                if (! apart) autoFit.feed (src, autoMixL.data(), autoMixR.data(), n, rate);
            }
            got += n; avail -= n;
        }
        if (apart) restart();
        for (auto it = autoCh.begin(); it != autoCh.end();)
            it = model.strip (it->first) == nullptr || model.kind (it->first) != mixer::Kind::Channel ? autoCh.erase (it) : std::next (it);
        autoClock += got / rate;
        if (autoClock >= autoNext) { autoNext = autoClock + autoStepSecs; autoMixStep(); }
    }
    // Per on arriba un canal al main: el seu pan i els seus envios, i el fader, el mute, el pan, el TRIM, el mode i els
    // envios de les tires per on passa (el processat, no: aquest el segueix la mescla, com el del canal), i el TRIM del
    // main. reach: les tires des d'on s'arriba al main
    std::string autoRoute (int id, int main, const std::set<int>& reach) const
    {
        std::string s = "main " + std::to_string (model.getNum (main, "trim", 0));
        std::vector<int> todo { id };
        std::set<int> seen { id };
        for (size_t h = 0; h < todo.size(); ++h)
        {
            const int k = todo[h];
            const auto* x = model.strip (k);
            if (x == nullptr) continue;
            s += " | " + std::to_string (k) + " " + std::to_string (model.getNum (k, "pan", 0));
            if (k != id)
                s += " " + std::to_string (model.getNum (k, "fdr", 0)) + (model.getFlag (k, "mute") ? " M " : " ") + std::to_string (model.getNum (k, "trim", 0))
                     + " " + model.getText (k, "mode");
            const auto* sends = x->child ("sends");
            if (sends == nullptr) continue;
            for (const auto& e : sends->items)
            {
                const int to = (int) mixer::Model::num (&e, "to", -1);
                if (to != main && reach.count (to) == 0) continue;
                const bool on = e.child ("on") == nullptr || mixer::Model::flag (&e, "on");
                s += " > " + std::to_string (to) + (on ? " on " : " off ") + std::to_string (mixer::Model::num (&e, "lvl", 0)) + " "
                     + mixer::Model::text (&e, "tap") + " " + std::to_string (mixer::Model::num (&e, "pan", 0));
                if (on && to != main && seen.insert (to).second) todo.push_back (to);
            }
        }
        return s;
    }
    // Les tires des d'on s'arriba al main (pels envios encesos)
    std::set<int> reachMain (int main) const
    {
        std::set<int> r;
        for (bool more = true; more;)
        {
            more = false;
            for (int id : model.stripIds())
            {
                if (id == main || r.count (id) > 0) continue;
                const auto* x = model.strip (id);
                const auto* sends = x != nullptr ? x->child ("sends") : nullptr;
                if (sends == nullptr) continue;
                for (const auto& e : sends->items)
                {
                    const int to = (int) mixer::Model::num (&e, "to", -1);
                    if ((e.child ("on") == nullptr || mixer::Model::flag (&e, "on")) && (to == main || r.count (to) > 0)) { r.insert (id); more = true; break; }
                }
            }
        }
        return r;
    }
    void autoMixStep()
    {
        using namespace mixer::automix;
        std::vector<int> ids;
        std::vector<Chan> v;
        const int main = firstMain();
        const auto reach = reachMain (main);
        const bool warming = autoClock < kAutoWarmSecs || std::isnan (autoK);            // (la referència, encara no presa)
        const double maxMove = autoStepSecs / autoSecsPerDb;
        // la veu dins la banda: si ha cantat des de l'últim pas, la banda baixa (o torna a pujar) un pas
        const auto vo = autoFit.voice();
        autoVoiceDb = vo.n >= kAutoVoiceMin ? vo.db : std::nan ("");
        if (! warming && ! std::isnan (autoVoiceMargin) && ! std::isnan (autoVoiceDb) && vo.blocks != autoVoiceSeen)
        {
            const double e = autoVoiceDb - autoVoiceMargin;
            if (e < -kAutoVoiceDead) autoDuck = std::max (-kAutoMaxDuck, autoDuck - maxMove);
            else if (e > kAutoVoiceDead) autoDuck = std::min (0.0, autoDuck + maxMove);
        }
        autoVoiceSeen = vo.blocks;
        for (auto& [id, c] : autoCh)
        {
            const double f = model.getNum (id, "fdr", 0);
            const bool open = f > kFaderLo, wasOpen = ! std::isnan (c.lastSet) && c.lastSet > kFaderLo;
            if (std::isnan (c.home0) || (open && ! wasOpen)) { c.home0 = c.home = f; c.offset = 0.0; c.rebase = false; }   // (en engegar, o un canal que s'obre)
            else if (open && std::abs (f - c.lastSet) > 0.01) { c.home = f; c.rebase = true; }                         // l'han mogut: es queda on l'han deixat
            c.lastSet = f;
            // per on arriba al main: si l'han canviat, el camí es torna a mesurar i, quan se sap, el canvi és un retoc
            if (const auto r = autoRoute (id, main, reach); r != c.route)
            {
                if (! c.route.empty()) { autoFit.forget (id); c.reroute = true; c.path = std::nan (""); }
                c.route = r;
            }
            if (const auto p = autoFit.path (id); p.n >= kAutoPathMin) c.path = p.db;     // (si no, el d'abans, si se sap)
            if (c.reroute && ! std::isnan (c.path)) { c.reroute = false; c.rebase = true; }
            const auto lv = c.meter.level ((float) model.getNum (id, "gate/thr", -40));
            c.lufs = lv.lufs;
            c.key = instrumentKey (id);
            Chan x;
            x.fader = f; x.offset = c.offset; x.home = c.home; x.rebase = c.rebase;
            x.lufs = lv.lufs + (std::isnan (c.path) ? 0.0 : c.path);                         // com sona al main
            x.target = mixer::recon::mixTarget (c.key, autoTargets) + (isVoice (c.key) ? 0.0 : autoDuck);   // (la banda, el que s'ha baixat)
            const bool closed = ! open || model.getFlag (id, "mute"), away = ! std::isnan (c.path) && c.path < kAutoAwayDb;
            x.use = ! closed && ! away && ! c.reroute && lv.playing >= kMinPlaying;
            c.state = closed ? 2 : away ? 3 : x.use ? 1 : 0;
            ids.push_back (id); v.push_back (x);
        }
        const auto st = step (v, maxMove, autoRange, 0.5, warming ? std::nan ("") : autoK);
        if (warming && ! std::isnan (st.k0)) autoK = st.k0;
        const bool clean = ! pendingStep && model.version() == histVer;      // (cap pas de desfer a mig fer)
        bool moved = false;
        for (size_t k = 0; k < ids.size(); ++k)
        {
            auto& c = autoCh[ids[k]];
            c.want = st.want[k];
            if (v[k].use) { c.offset = st.offset[k]; c.rebase = false; }     // (el retoc nou, si se n'ha pogut fer el compte)
            if (st.next[k] == v[k].fader) continue;
            model.setNumAlone (ids[k], "fdr", st.next[k]);
            c.lastSet = st.next[k];
            moved = true;
        }
        if (moved && clean) { histBase = model.snapshot(); histVer = model.version(); }   // (no fan passos de desfer)
        changed();
    }

    // ---- Els botons AUTOAJUST de la pàgina CANAL (TRIM, GATE, EQ, COMP) -------------------------------------------
    // Prémer-ne un: el motor escolta el canal de nou i, quan n'ha sentit kAutoSecs segons de so, ajusta aquell mòdul ell
    // mateix (al xou: els controls ho veuen com qualsevol canvi; es pot desfer). Amb el TRIM, primer el TRIM (els pics al
    // NIVELL); com que canvia el que entra, els altres tornen a escoltar. El GATE, l'EQ i el COMP, amb l'instrument que
    // s'ha reconegut (si no, les receptes genèriques), i el COMP amb el LO CUT i l'EQ que el canal té (o la que s'hi
    // acaba de posar). Tornar-lo a prémer abans, el cancel·la.
    // No hi va de cop: cada paràmetre es mou fins al seu valor, d'un en un (kGlideMs; el TRIM, el doble), i als controls
    // es veu com s'hi van posant (i se sent). Mentre es mou, tornar-lo a prémer l'acaba ja; si algú toca el paràmetre que
    // s'està movent, mana ell. Tot plegat és un sol pas de desfer (els canvis van seguits).
    // El canal sencer (AutoAll, el botó AUTOAJUST DEL CANAL): per etapes i per ordre, el TRIM (i torna a escoltar amb el
    // TRIM nou), el GATE, el LO CUT (AutoLc: el de l'instrument i l'estil, Recon.h, lcFor; si no se sap què és, el que hi
    // ha), l'EQ (calculada amb aquest LO CUT) i el COMP.
    enum AutoMod { AutoTrim = 1, AutoGate = 2, AutoEq = 4, AutoComp = 8, AutoLc = 16, AutoAll = 31 };
    static constexpr double kAutoSecs = 6.0, kGlideMs = 350.0;
    struct AutoJob { int mods = 0; float target = -12.0f; double fed = 0.0; };    // fed: segons de so passats des que comença
    std::map<int, AutoJob> autos;
    std::map<int, juce::String> autoMsg;             // el que ha fet l'últim AUTO de cada canal (els botons ho diuen)
    // Un pas: en començar (start: el que canvia de cop; pot triar els camins, p. ex. la banda nova de l'EQ), els números
    // de to es mouen alhora fins al seu valor en ms; en acabar, end
    struct GlideStep
    {
        int mod = 0;
        std::function<void (GlideStep&)> start;
        std::function<void()> end;
        std::vector<std::pair<std::string, double>> to;
        double ms = 0.0;
    };
    struct Glide
    {
        std::vector<GlideStep> steps;
        size_t at = 0;                                   // el pas d'ara
        double t0 = -1.0;                                // quan ha començat (ms; -1: encara no)
        struct Run { std::string path; double from = 0.0, to = 0.0, last = 0.0; bool log = false; };
        std::vector<Run> run;                            // (els números del pas d'ara, i l'últim valor que s'hi ha posat)
        int mods() const { int m = 0; for (size_t k = at; k < steps.size(); ++k) m |= steps[k].mod; return m; }
        std::string path() const { return at < steps.size() && ! run.empty() && t0 >= 0.0 ? run.front().path : std::string(); }
    };
    std::map<int, Glide> glides;                     // els AUTO que s'estan posant
    void autoAdjust (int id, int mod, float targetPeak)
    {
        if (model.kind (id) != mixer::Kind::Channel || model.strip (id) == nullptr || ! Escolta::available()) return;
        if (auto g = glides.find (id); g != glides.end() && (g->second.mods() & mod) != 0)
        {
            stepGlides (0.0, id);                                           // (s'està posant: s'acaba ja)
            publishNow();
            changed();
            return;
        }
        auto it = autos.find (id);
        if (it != autos.end() && (it->second.mods & mod) != 0)
        {
            it->second.mods &= ~mod;                                        // (cancel·lat)
            if (it->second.mods == 0) { autos.erase (it); escolta.keep (id, false); }
        }
        else
        {
            auto& j = autos[id];
            if (j.mods == 0) { escolta.reset (id); escolta.keep (id, true); j.fed = 0.0; autoMsg.erase (id); }   // (de nou: el que se sent des d'ara; i se'n guarda el so, per al COMP)
            j.mods |= mod;
            j.target = targetPeak;
        }
        publishNow();
        changed();
    }
    // (el temporitzador, ~10 per segon; les proves) El so dels anells al classificador; cada ~0,5 s (o all), el resultat
    void pumpListen (bool all)
    {
        constexpr int kMax = 8192;
        listenBuf.resize (2 * kMax); listenMono.resize (kMax);
        const auto ids = listenList();
        for (int id : ids)
        {
            // si li han canviat l'entrada (el TRIM, la fase, les entrades), el que havia sentit ja no val: de nou
            if (auto it = listenSig.find (id); it != listenSig.end() && it->second != inputSig (id)) restartListen (id);
            listenSig[id] = inputSig (id);
        }
        for (int id : ids)
            if (auto ring = engine.listenRing (id))
                for (int n; (n = ring->read (listenBuf.data(), kMax, listenFirst)) > 0;)
                {
                    // (el so que encara era d'abans d'un canvi a l'entrada: es llença)
                    int from = 0;
                    if (auto sk = listenSkip.find (id); sk != listenSkip.end())
                    {
                        from = std::min (n, sk->second);
                        if ((sk->second -= from) <= 0) listenSkip.erase (sk);
                    }
                    for (int i = from; i < n; ++i) listenMono[(size_t) (i - from)] = 0.5f * (listenBuf[(size_t) (2 * i)] + listenBuf[(size_t) (2 * i + 1)]);
                    if (n - from <= 0) continue;
                    escolta.feed (id, listenMono.data(), n - from, rate);
                    if (auto a = autos.find (id); a != autos.end()) a->second.fed += (n - from) / rate;
                }
        if (all || listenTick % 30 == 0) { escolta.update (all); heard = escolta.results(); }   // (cada ~1 s; el resultat es fa a la cua)
        runAutos();
    }
    // (les proves) Espera que el classificador acabi el que té i en pren el resultat
    void finishListening() { escolta.finish(); heard = escolta.results(); }
    // Un canal torna a començar a escoltar (li han canviat l'entrada): el que havia sentit ja no val, i el so que encara
    // és a l'anell o al pla vell (uns 0,3 s) tampoc
    void restartListen (int id)
    {
        escolta.reset (id);
        listenSkip[id] = (int) (0.3 * rate);
        listenSig[id] = inputSig (id);
        if (auto a = autos.find (id); a != autos.end()) a->second.fed = 0.0;
    }
    std::string inputSig (int id) const
    {
        return std::to_string (model.getNum (id, "trim")) + (model.getFlag (id, "inv") ? "i" : "")
               + std::to_string (model.getNum (id, "in/l", -1)) + "/" + std::to_string (model.getNum (id, "in/r", -1));
    }
    // (el temporitzador, 30 per segon; les proves) Els AUTO que s'estan posant, fins a nowMs (cada número, de l'un a
    // l'altre amb una corba suau; les freqüències, els temps i la ràtio, en escala logarítmica). finish: aquest canal,
    // s'acaba ja. Torna si ha canviat alguna cosa.
    bool stepGlides (double nowMs, int finish = -1)
    {
        auto logish = [] (const std::string& p)
        {
            for (const char* e : { "/f", "/q", "/ratio", "/att", "/hld", "/rel" })
                if (p.size() > std::strlen (e) && p.compare (p.size() - std::strlen (e), std::string::npos, e) == 0) return true;
            return false;
        };
        auto there = [this] (int id, const std::string& p)                // (una banda de l'EQ que algú ha tret: ja no)
        {
            return p.rfind ("eq/bands/", 0) != 0 || std::atoi (p.c_str() + 9) < model.eqBandCount (id);
        };
        auto near = [] (double a, double b) { return std::abs (a - b) <= 1e-6 * std::max (1.0, std::abs (b)); };
        bool any = false;
        for (auto it = glides.begin(); it != glides.end();)
        {
            const int id = it->first;
            auto& g = it->second;
            if (model.strip (id) == nullptr) { it = glides.erase (it); continue; }
            if (finish >= 0 && id != finish) { ++it; continue; }
            while (g.at < g.steps.size())
            {
                auto& st = g.steps[g.at];
                if (g.t0 < 0.0)                                             // un pas nou: el que va de cop, i d'on surt cada número
                {
                    if (st.start) st.start (st);
                    g.run.clear();
                    for (const auto& [p, v] : st.to)
                        if (! p.empty() && there (id, p))
                            if (const double from = model.getNum (id, p, v); ! near (from, v))
                                g.run.push_back ({ p, from, v, from, logish (p) && from > 0.0 && v > 0.0 });
                    g.t0 = nowMs;
                    any = true;
                }
                const double u = finish >= 0 || g.run.empty() || st.ms <= 0.0 ? 1.0 : std::clamp ((nowMs - g.t0) / st.ms, 0.0, 1.0);
                const double e = u * u * (3.0 - 2.0 * u);
                for (auto& r : g.run)
                {
                    if (r.path.empty()) continue;
                    if (! there (id, r.path) || ! near (model.getNum (id, r.path, r.last), r.last)) { r.path.clear(); continue; }   // (l'han tocat: mana qui l'ha tocat)
                    r.last = u >= 1.0 ? r.to : r.log ? r.from * std::pow (r.to / r.from, e) : r.from + e * (r.to - r.from);
                    model.setNumAlone (id, r.path, r.last);
                    any = true;
                }
                if (u < 1.0) break;
                if (st.end) { st.end(); any = true; }
                ++g.at; g.t0 = -1.0; g.run.clear();
            }
            if (g.at < g.steps.size()) { ++it; continue; }
            it = glides.erase (it);
            if (autos.count (id) != 0) restartListen (id);                // (el TRIM ja hi és: la resta torna a escoltar, amb el nou)
            changed();
        }
        return any;
    }
    // Els AUTO que ja han sentit prou: s'apliquen
    void runAutos()
    {
        bool due = false;
        for (const auto& [id, j] : autos) due |= j.fed >= kAutoSecs && glides.count (id) == 0;
        if (! due) return;
        escolta.update (true);                                             // (el resultat d'ara: l'instrument)
        heard = escolta.results();
        bool any = false, relisten = false;
        auto& m = model;
        auto fmt = [] (double v, int dec = 1) { return (v > 0 ? "+" : "") + juce::String (v, std::fmod (std::abs (v), 1.0) < 0.01 ? 0 : dec); };
        for (auto it = autos.begin(); it != autos.end();)
        {
            const int id = it->first;
            auto& j = it->second;
            if (m.strip (id) == nullptr) { escolta.keep (id, false); it = autos.erase (it); relisten = true; continue; }
            if (j.fed < kAutoSecs || glides.count (id) != 0) { ++it; continue; }    // (el TRIM encara s'hi està posant)
            std::string key;
            for (const auto& r : heard) if (r.id == id) key = r.guess.key;
            std::vector<mixer::pq::Band> eqNow;
            for (int k = 0; k < m.eqBandCount (id); ++k)
            {
                const std::string b = "eq/bands/" + std::to_string (k) + "/";
                if (! m.getFlag (id, b + "on")) continue;
                mixer::pq::Band x;
                x.shape = mixer::pq::shapeOf (m.getText (id, b + "shape")); x.f = m.getNum (id, b + "f", 1000); x.g = m.getNum (id, b + "g", 0);
                x.q = m.getNum (id, b + "q", 1); x.slope = (int) m.getNum (id, b + "slope", 12);
                eqNow.push_back (x);
            }
            if (! m.getFlag (id, "eq/on")) eqNow.clear();
            // (el LO CUT: el d'ara o, amb AutoLc, el de l'instrument: l'EQ i el COMP es calculen amb aquest)
            const int lcNew = (j.mods & AutoLc) != 0 ? mixer::recon::lcFor (key, eqStyle) : 0;
            const float lc = lcNew > 0 ? (float) lcNew : m.getFlag (id, "lc/on") ? (float) m.getNum (id, "lc/f", 80) : 0.0f;
            const auto p = escolta.plan (id, key, lc, eqNow, (j.mods & AutoEq) != 0);
            if (! p.ok || p.secs < kAutoSecs) { j.fed = kAutoSecs - 1.0; ++it; continue; }   // (encara no ha sonat prou: un segon més)
            juce::StringArray done;
            const auto* src = mixer::recon::source (key);
            auto& gl = glides[id];                                         // (s'hi posa a poc a poc: stepGlides)
            auto knob = [&gl] (int mod, std::string path, double to, std::function<void (GlideStep&)> start = {})
            {
                GlideStep s;
                s.mod = mod; s.start = std::move (start); s.to = { { std::move (path), to } }; s.ms = kGlideMs;
                gl.steps.push_back (std::move (s));
            };
            if (j.mods & AutoTrim)
            {
                const double now = m.getNum (id, "trim", 0), want = now + (j.target - p.peak);
                const double t = std::round (2.0 * std::clamp (want, -24.0, 24.0)) / 2.0;
                knob (AutoTrim, "trim", t);
                gl.steps.back().ms = 2.0 * kGlideMs;
                juce::String d = U ("TRIM ") + fmt (t - now) + U (" dB (queda a ") + juce::String (t, 1) + U ("): els pics, a ") + juce::String (j.target, 0) + " dBFS";
                if (std::abs (want - t) >= 0.5) d << U (" (en falten ") << juce::String (std::abs (want - t), 1) << U (" dB: cal tocar el previ)");
                done.add (d);
                j.mods &= ~AutoTrim;
                if (j.mods != 0)                                           // (la resta, amb el TRIM nou: torna a escoltar quan s'hi ha posat)
                {
                    autoMsg[id] = done.joinIntoString (U ("  ·  "));
                    any = true; ++it; continue;
                }
            }
            if (j.mods & AutoGate)
            {
                const auto& g = p.gate;
                // el model, la ràtio (és una opció) i ON, de cop; després els números, d'un en un
                knob (AutoGate, "gate/thr", g.thr, [this, id, ratio = g.ratio] (GlideStep&)
                {
                    if (model.getText (id, "gate/mdl") != "GATE") model.dynModelOne (id, "gate", "GATE");
                    model.setTextAlone (id, "gate/ratio", ratio);
                    model.setFlagAlone (id, "gate/on", true);
                });
                knob (AutoGate, "gate/range", g.range);
                knob (AutoGate, "gate/att", g.att);
                knob (AutoGate, "gate/hld", g.hold);
                knob (AutoGate, "gate/rel", g.rel);
                juce::String d = U ("GATE (") + (g.ratio == "GATE" ? U ("porta") : U ("expansor ") + juce::String (g.ratio)) + U (", ") + juce::String (g.range, 0)
                                 + U (" dB): llindar ") + juce::String (g.thr, 1) + U (" dB (els cops a ") + juce::String (g.hits, 0);
                d << (g.bleed > -119.0f ? U (", la sang a ") + juce::String (g.bleed, 0) : U (", sense prou moments fluixos per mesurar la sang")) << ")";
                if (g.tight) d << U (": poca distància entre la sang i els cops");
                done.add (d);
            }
            if ((j.mods & AutoLc) && lcNew > 0)
            {
                // el LO CUT: s'encén on era (o, si era apagat, a baix de tot) i va cap al seu lloc
                knob (AutoLc, "lc/f", lcNew, [this, id] (GlideStep&)
                {
                    if (! model.getFlag (id, "lc/on")) { model.setNumAlone (id, "lc/f", 20.0); model.setFlagAlone (id, "lc/on", true); }
                });
                done.add (U ("LO CUT a ") + juce::String (lcNew) + " Hz");
            }
            if (j.mods & AutoEq)
            {
                // les bandes d'ara: si l'EQ sonava, baixen a 0 dB totes alhora i se'n van; si no, se'n van de cop
                GlideStep clear;
                clear.mod = AutoEq; clear.ms = kGlideMs;
                if (m.getFlag (id, "eq/on"))
                    for (int k = 0; k < m.eqBandCount (id); ++k)
                        if (const std::string b = "eq/bands/" + std::to_string (k); m.getFlag (id, b + "/on") && mixer::pq::hasGain (mixer::pq::shapeOf (m.getText (id, b + "/shape"))))
                            clear.to.emplace_back (b + "/g", 0.0);
                clear.end = [this, id]
                {
                    while (model.eqBandCount (id) > 0) model.removeEqBand (id, model.eqBandCount (id) - 1);
                    model.setFlagAlone (id, "eq/on", true);
                };
                gl.steps.push_back (std::move (clear));
                // les noves, d'una en una: entra plana (0 dB; el HI CUT, a dalt de tot) i va cap al seu lloc
                for (const auto& b : p.eq)
                {
                    const bool cut = b.shape == mixer::pq::HighCut;
                    knob (AutoEq, {}, cut ? b.f : b.g, [this, id, b, cut] (GlideStep& s)
                    {
                        const int k = model.addEqBand (id, b.shape, cut ? 20000.0 : b.f, cut ? b.g : 0.0, b.q, b.slope);
                        if (k < 0) { s.to.clear(); return; }
                        s.to[0].first = "eq/bands/" + std::to_string (k) + (cut ? "/f" : "/g");
                    });
                }
                done.add (U ("EQ (") + (src != nullptr ? U (src->label) : U ("genèrica")) + U ("): ") + (p.eq.empty() ? U ("plana") : juce::String (p.eq.size()) + U (" bandes")));
            }
            if ((j.mods & AutoComp) && p.comp.ok)
            {
                const auto& c = p.comp;
                const double thr = std::round (2.0 * std::clamp ((double) c.thr, -60.0, 0.0)) / 2.0;
                // el model, el detector, l'envolupant, sense AUTO, MIX 100 i ON, de cop; després els números (el GAIN, l'últim)
                knob (AutoComp, "dyn/thr", thr, [this, id] (GlideStep&)
                {
                    if (model.getText (id, "dyn/mdl") != "COMP") model.dynModelOne (id, "dyn", "COMP");
                    model.setNumAlone (id, "dyn/mix", 100); model.setTextAlone (id, "dyn/det", "RMS"); model.setTextAlone (id, "dyn/env", "LOG");
                    model.setFlagAlone (id, "dyn/auto", false); model.setFlagAlone (id, "dyn/on", true);
                });
                knob (AutoComp, "dyn/ratio", c.ratio);
                knob (AutoComp, "dyn/knee", c.knee);
                knob (AutoComp, "dyn/att", c.att);
                knob (AutoComp, "dyn/rel", c.rel);
                knob (AutoComp, "dyn/gain", c.gain);
                done.add (U ("COMP (") + (src != nullptr ? U (src->label) : U ("genèric")) + U ("): llindar ") + juce::String (thr, 1) + " dB, "
                          + juce::String (c.ratio, 1) + U (":1, en treu ") + juce::String (c.gr, 1) + U (" dB, GAIN ") + fmt (c.gain));
            }
            const juce::String before = autoMsg.count (id) ? autoMsg[id] + U ("  ·  ") : juce::String();
            autoMsg[id] = before + done.joinIntoString (U ("  ·  "));
            any = true;
            escolta.keep (id, false);
            it = autos.erase (it);
            relisten = true;
        }
        if (relisten || any) publishNow();                                 // (el TRIM i la resta, ja; i els canals que ja no s'escolten)
        if (any) changed();
    }


    // ---- Escenes (Scenes.h): cridar-les, GO, el MIDI i el timecode ---------------------------------------------
    // cueSong, cueSub: l'última cridada (-1: cap). Pel MIDI, el Program Change (amb el banc, CC 0) crida una escena (la
    // seva primera part) i el GO del MIDI Show Control, una part ("3.2") o la següent. El timecode (LTC per una entrada
    // de la targeta, MTC pel MIDI) fa saltar les parts que tenen hora: quan canvia la que toca (scenes::cueAt), mentre
    // arriba timecode i SEGUEIX EL TIMECODE és encès.
    int cueSong = -1, cueSub = -1;
    void recallCue (int k, int j, bool manual = true)
    {
        if (! mixer::scenes::valid (model, k, j)) return;
        closeStep();                                                        // (el que s'havia fet abans és un altre pas)
        tallsLog.note ("escena " + juce::String (k + 1) + "." + juce::String (j + 1) + U (": l'estat dels plugins"));
        rack->applyStates (model, mixer::scenes::recall (model, k, j));
        cueSong = k; cueSub = j;
        // a mà, mentre corre el timecode: mana la triada fins que el timecode arribi a una altra part
        if (manual && tcRunning()) tcTarget = mixer::scenes::cueAt (model, cueSong, tcNow, mixer::scenes::wholeShow (model));
        changed();
    }
    // Desa la taula d'ara a la part (k, j), amb l'estat dels plugins
    void storeCue (int k, int j) { rack->captureStates (model); mixer::scenes::store (model, k, j); changed(); }
    // Una escena nova (al final) o una part nova (després de la j), amb la taula d'ara; passa a ser l'actual
    int addSong()
    {
        rack->captureStates (model);
        const int n = mixer::scenes::count (model);
        const int k = mixer::scenes::addSong (model, (U ("Escena ") + juce::String (n + 1)).toStdString(), "Part 1");
        cueSong = k; cueSub = 0; changed();
        return k;
    }
    int addPart (int k, int after)
    {
        if (mixer::scenes::song (model, k) == nullptr) return -1;
        rack->captureStates (model);
        const int j = mixer::scenes::addSub (model, k, (U ("Part ") + juce::String (mixer::scenes::subCount (model, k) + 1)).toStdString(), after + 1);
        cueSong = k; cueSub = j; changed();
        return j;
    }
    // Ordena les parts (i, si el timecode mira tot el xou, les escenes) per l'hora de timecode: l'actual (i also) les
    // segueix
    bool sortCues (std::pair<int, int>* also = nullptr)
    {
        std::pair<int, int> cur { cueSong, cueSub };
        if (! mixer::scenes::sortByTc (model, { &cur, &tcTarget, also })) return false;
        cueSong = cur.first; cueSub = cur.second;
        changed();
        return true;
    }
    // GO / ANTERIOR (els botons, ⌘G, l'MSC GO sense número): stepSeq hi puja, i la finestra d'escenes hi mou la triada
    int stepSeq = 0;
    void go()   { const auto n = mixer::scenes::next (model, cueSong, cueSub); if (n.first >= 0) { recallCue (n.first, n.second); ++stepSeq; } }
    void back() { const auto n = mixer::scenes::prev (model, cueSong, cueSub); if (n.first >= 0) { recallCue (n.first, n.second); ++stepSeq; } }

    // El timecode: l'últim que ha arribat (de l'LTC o de l'MTC), i si corre (n'ha arribat fa menys de 300 ms)
    mixer::tc::Time tcNow;
    int tcSource = 0;                                // 1: LTC, 2: MTC
    bool tcRunning() const { return tcMs > 0.0 && juce::Time::getMillisecondCounterHiRes() - tcMs < 300.0; }
    bool tcFollow() const { return settings->getBoolValue ("tcFollow", true); }
    void setTcFollow (bool on) { settings->setValue ("tcFollow", on); tcTarget = { -1, -1 }; changed(); }
    // L'LTC: l'entrada de la targeta per on arriba (0 = IN 1; -1: cap)
    int ltcInput() const { return ltcIn.load(); }
    void setLtcInput (int k) { settings->setValue ("ltcIn", k); ltcIn = k; changed(); }
    // (les proves: el que entraria per l'entrada de l'LTC)
    void feedLtc (const float* x, int n) { ltc.process (x, n); }
    void prepareLtc (double sr) { ltc.prepare (sr); }
    // El MIDI: el dispositiu ("*": tots; "": cap), el canal del Program Change (0: tots) i què s'hi escolta
    juce::String midiInput() const { return settings->getValue ("midiIn", ""); }
    void setMidiInput (const juce::String& id) { settings->setValue ("midiIn", id); openMidi(); changed(); }
    int midiChannel() const { return midiCh.load(); }
    void setMidiChannel (int ch) { settings->setValue ("midiCh", ch); midiCh = ch; }
    bool pcOn() const { return settings->getBoolValue ("midiPc", true); }
    void setPcOn (bool on) { settings->setValue ("midiPc", on); }
    bool mscOn() const { return settings->getBoolValue ("midiMsc", true); }
    void setMscOn (bool on) { settings->setValue ("midiMsc", on); }
    int midiOpen() const { return (int) midiIns.size(); }
    juce::String lastMidi;                           // l'últim missatge que ha fet alguna cosa (per a la finestra)
    double lastMidiMs = 0.0;
    // (fil de missatges, cada 1/30 s; i les proves) el MIDI que ha arribat i el timecode
    void pollCues()
    {
        std::vector<MidiEvt> ev;
        { const std::lock_guard<std::mutex> l (midiMutex); ev.swap (midiQueue); }
        for (const auto& e : ev)
        {
            if (e.kind == MidiEvt::Program && pcOn())
            {
                const int k = mixer::scenes::songForProgram (model, e.n);
                lastMidi = "Program Change " + juce::String (e.n) + (k >= 0 ? U (" → escena ") + juce::String (k + 1) : U (" (cap escena)"));
                if (k >= 0 && mixer::scenes::subCount (model, k) > 0) recallCue (k, 0);
            }
            else if (e.kind == MidiEvt::Go && mscOn())
            {
                if (e.cue.empty()) { lastMidi = U ("MSC GO"); go(); }
                else
                {
                    const auto c = mixer::scenes::cue (model, e.cue);
                    lastMidi = U ("MSC GO ") + S (e.cue) + (c.first >= 0 ? juce::String() : U (" (no hi és)"));
                    if (c.first >= 0) recallCue (c.first, c.second);
                }
            }
            else continue;
            lastMidiMs = juce::Time::getMillisecondCounterHiRes();
        }
        // el timecode: el més nou de l'LTC i de l'MTC
        for (int src = 0; src < 2; ++src)
        {
            mixer::tc::Time t; uint32_t seq = 0;
            if (mixer::tc::unpack ((src == 0 ? ltc.out : mtc.out).load (std::memory_order_acquire), t, seq) && seq != tcSeq[src])
            {
                tcSeq[src] = seq; tcNow = t; tcSource = src + 1; tcMs = juce::Time::getMillisecondCounterHiRes();
            }
        }
        if (! tcRunning()) { tcTarget = { -1, -1 }; return; }
        if (! tcFollow()) return;
        const auto target = mixer::scenes::cueAt (model, std::max (0, cueSong), tcNow, mixer::scenes::wholeShow (model));
        if (target == tcTarget) return;
        tcTarget = target;
        if (target.first >= 0 && target != std::pair<int, int> { cueSong, cueSub }) recallCue (target.first, target.second, false);
    }
    // (les proves) un missatge MIDI, com si arribés d'un dispositiu
    void midiForTest (const juce::MidiMessage& m) { handleIncomingMidiMessage (nullptr, m); }

    // ---- Diverses targetes a la vegada (MultiCard.h) --------------------------------------------------------
    std::vector<std::string> cards;                  // les de l'agregat (UID, en ordre); menys de dues: una sola
    std::string clockCard;                           // la del rellotge
    // Les entrades i les sortides, cadascuna amb les seves targetes i en el seu ordre (UID). L'agregat les porta totes
    // (multicard::aggregateOrder) i, a l'agregat, entrades i sortides van en l'ordre de 'cards' (el CoreAudio no ho
    // separa): l'app les renumera (inRemap / outRemap, multicard::channelMap). Un canal d'una targeta que no és a la
    // columna no es fa servir (-1).
    std::vector<std::string> inOrder, outOrder;
    std::vector<int> inRemap, outRemap;              // canal de l'agregat -> el del mesclador, o -1 (buit: els mateixos)
    // (les proves) on va cada entrada / sortida de la targeta d'ara: el número del mesclador (-1: no es fa servir)
    const std::vector<int>& inputsNow() const { return physIn; }
    const std::vector<int>& outputsNow() const { return physOut; }
    void updateRemap()
    {
        inRemap.clear(); outRemap.clear();
        if (cards.size() < 2) return;
        const auto devs = multicard::list();
        std::vector<std::pair<std::string, int>> ins, outs;
        for (const auto& c : cards)
            for (const auto& d : devs) if (d.uid == c) { ins.push_back ({ c, d.ins }); outs.push_back ({ c, d.outs }); }
        if (ins.size() != cards.size()) return;
        auto build = [] (std::vector<int> m)
        {
            bool same = true;
            for (size_t k = 0; k < m.size(); ++k) same = same && m[k] == (int) k;
            return same ? std::vector<int>() : m;
        };
        inRemap = build (multicard::channelMap (ins, inOrder));
        outRemap = build (multicard::channelMap (outs, outOrder));
    }
    static std::vector<std::string> splitCards (const juce::String& s)
    {
        std::vector<std::string> v;
        for (const auto& t : juce::StringArray::fromLines (s)) if (t.trim().isNotEmpty()) v.push_back (t.trim().toStdString());
        return v;
    }
    // L'ASIO, si n'hi ha cap (Windows: és el que va amb menys latència); si no s'obre, el controlador d'abans. El de la
    // targeta: CLM (l'ASIO de la xarxa d'àudio) només si no n'hi ha cap altre
    void preferAsio()
    {
        for (auto* t : dm.getAvailableDeviceTypes())
            if (t->getTypeName() == "ASIO")
            {
                t->scanForDevices();
                const auto names = t->getDeviceNames();
                if (names.isEmpty()) return;
                juce::String pick = names[0];
                for (const auto& n : names) if (n != "CLM") { pick = n; break; }
                const auto was = dm.getCurrentAudioDeviceType();
                dm.setCurrentAudioDeviceType ("ASIO", true);
                auto setup = dm.getAudioDeviceSetup();
                if (setup.outputDeviceName != pick)
                {
                    setup.outputDeviceName = setup.inputDeviceName = pick;
                    dm.setAudioDeviceSetup (setup, true);
                }
                if (dm.getCurrentAudioDevice() == nullptr) dm.setCurrentAudioDeviceType (was, true);
                return;
            }
    }
    // Obre a dm l'agregat (ja fet; name: el de les proves, multicard::kTestName). Torna l'error ("": bé)
    static juce::String openAggregate (juce::AudioDeviceManager& d, const char* name = multicard::kName)
    {
        if (d.getCurrentAudioDeviceType() != "CoreAudio") d.setCurrentAudioDeviceType ("CoreAudio", true);
        for (auto* t : d.getAvailableDeviceTypes()) if (t->getTypeName() == "CoreAudio") t->scanForDevices();
        auto setup = d.getAudioDeviceSetup();
        setup.inputDeviceName = setup.outputDeviceName = name;
        setup.useDefaultInputChannels = setup.useDefaultOutputChannels = true;
        return d.setAudioDeviceSetup (setup, true);
    }
    // Les entrades d'aquestes targetes i les sortides d'aquestes altres, cadascuna en aquest ordre (UID). Si entre totes
    // n'hi ha dues o més, en fa l'agregat; si n'hi ha una, l'obre (només les columnes on és); sense cap, la del rellotge.
    // Torna l'error ("": bé)
    juce::String setCards (const std::vector<std::string>& ins, const std::vector<std::string>& outs, const std::string& clock)
    {
        juce::String err;
        const auto all = multicard::aggregateOrder (ins, outs);
        if (all.size() >= 2)
        {
            dm.closeAudioDevice();
            std::string e;
            if (! multicard::create (all, clock, e)) { err = S (e); dm.restartLastAudioDevice(); return err; }
            cards = all; clockCard = clock; inOrder = ins; outOrder = outs;
            updateRemap();                                                  // (abans d'obrir-lo: audioDeviceAboutToStart)
            err = openAggregate (dm);
            if (err.isNotEmpty()) return err;
        }
        else
        {
            // una sola: l'entrada de la d'ENTRADES i la sortida de la de SORTIDES (és la mateixa; si una columna és buida,
            // sense entrada o sense sortida). Sense cap: la del rellotge (o la primera de les que hi havia), entrada i sortida.
            auto nameOf = [] (const std::string& uid) { for (const auto& d : multicard::list()) if (d.uid == uid) return S (d.name); return juce::String(); };
            juce::String inName, outName;
            if (all.empty())
            {
                const std::string one = ! clock.empty() ? clock : ! cards.empty() ? cards.front() : std::string();
                inName = outName = nameOf (one);
            }
            else
            {
                if (! ins.empty()) inName = nameOf (ins.front());
                if (! outs.empty()) outName = nameOf (outs.front());
            }
            dm.closeAudioDevice();
            multicard::destroy();
            for (auto* t : dm.getAvailableDeviceTypes()) if (t->getTypeName() == "CoreAudio") t->scanForDevices();
            auto setup = dm.getAudioDeviceSetup();
            setup.inputDeviceName = inName;                                     // ("" i "": les del sistema)
            setup.outputDeviceName = outName;
            setup.useDefaultInputChannels = setup.useDefaultOutputChannels = true;
            cards.clear(); inOrder.clear(); outOrder.clear(); inRemap.clear(); outRemap.clear();
            if (! all.empty()) clockCard = all.front();
            err = dm.setAudioDeviceSetup (setup, true);
            if (err.isNotEmpty() && inName.isNotEmpty()) { setup.inputDeviceName = {}; err = dm.setAudioDeviceSetup (setup, true); }   // (sortida sola)
        }
        juce::StringArray list;
        for (const auto& c : cards) list.add (S (c));
        settings->setValue ("multiCards", list.joinIntoString ("\n"));
        settings->setValue ("multiClock", S (clockCard));
        auto join = [] (const std::vector<std::string>& v) { juce::StringArray a; for (const auto& c : v) a.add (S (c)); return a.joinIntoString ("\n"); };
        settings->setValue ("multiIns", join (inOrder));
        settings->setValue ("multiOuts", join (outOrder));
        saveState();
        changed();
        return err;
    }

    mixer::Model model;
    mixer::Engine engine;
    juce::AudioDeviceManager dm;
    AudioBlockLoad blockLoad;
    juce::AudioIODevice* xrunDev = nullptr;           // (la targeta oberta i els avisos que ja hem vist: la xarxa CLM)
    int xrunsSeen = 0;
    TallsLog tallsLog;                               // el registre de talls (talls.log)
    juce::File tallsFile() const { return settings->getFile().getSiblingFile ("talls.log"); }
    std::unique_ptr<juce::PropertiesFile> settings;
    std::unique_ptr<PluginRack> rack;
    mixer::FxRack fxRack;                            // els efectes nostres dels inserts
    juce::String showPath;                           // on és el xou (el camí que ha dit el control que l'ha obert o desat; "": cap)
    juce::String fromTemplate;                       // xou nou des d'una plantilla (sense fitxer): el nom de la plantilla
    bool unsaved = false;
    std::function<void()> onChanged;                 // ha canviat alguna cosa (el servidor ho fa saber als controls)

    int numIns() const { return physIns.load(); }
    // Quantes entrades mostrar als desplegables: les de la targeta, i fins a la més alta que fa servir alguna tira
    int inChoices() const
    {
        int n = std::max (2, numIns());
        for (int id : model.stripIds()) n = std::max (n, 1 + (int) std::max (model.getNum (id, "in/l", -1), model.getNum (id, "in/r", -1)));
        return n;
    }
    int numOuts() const { return physOuts.load(); }
    // Quantes sortides mostrar: les de la targeta, i fins a la més alta que fa servir l'escena
    int outChoices() const
    {
        int n = std::max (2, numOuts());
        for (const auto& o : model.outs()) n = std::max (n, o.phys + 1);
        return n;
    }
    double sampleRate() const { return rate; }
    juce::String sceneName() const
    {
        if (showPath.isNotEmpty()) return juce::File (showPath).getFileNameWithoutExtension();
        return fromTemplate.isNotEmpty() ? U ("xou nou (plantilla \"") + fromTemplate + U ("\")") : U ("xou sense desar");
    }

    void changed() { if (onChanged) onChanged(); }
    // On és un plugin a l'escena, pel uid: la tira i el camí ("ins/2", "gate/plugin", "dyn/plugin")
    bool findPlugin (const std::string& uid, int& id, std::string& path) const
    {
        if (uid.empty()) return false;
        for (int s : model.stripIds())
            for (const std::string& p : model.pluginPaths (s))
                if (model.getText (s, p + "/uid") == uid) { id = s; path = p; return true; }
        return false;
    }
    // L'ON / OFF d'un plugin: el de l'insert, o el del lloc GATE / COMP
    static std::string pluginOnPath (const std::string& p) { return p.rfind ("ins/", 0) == 0 ? p + "/on" : p.substr (0, p.find ('/')) + "/on"; }

    // ---- Arxiu (els fitxers són del control: aquí arriba el text i el camí, per mostrar-lo) -------------------------
    // Hi ha canvis sense desar? (`unsaved` el posa el temporitzador: la versió compta pel canvi d'ara mateix)
    bool hasUnsaved() const { return unsaved || model.version() != savedVer; }
    void newScene() { rack->closeEditors(); model.newScene (8); showPath.clear(); fromTemplate.clear(); fresh(); }
    // Un xou (o una plantilla: template = el nom; el xou nou no té fitxer). Torna l'error ("": bé)
    juce::String openText (const std::string& text, const juce::String& path, const juce::String& templateName = {})
    {
        std::string err;
        rack->closeEditors();
        if (! model.load (text, &err)) return S (err);
        mixer::scenes::sortByTc (model);                                   // (els xous d'abans)
        rack->forgetAll();
        beginLoad();
        showPath = templateName.isNotEmpty() ? juce::String() : path;
        fromTemplate = templateName;
        fresh();
        return {};
    }
    // Un control ha desat el xou (path; "": una plantilla, el xou no canvia)
    void markSaved (const juce::String& path) { showPath = path; fromTemplate.clear(); unsaved = false; savedVer = model.version(); saveState(); changed(); }
    // L'estat dels plugins, al xou (abans de desar-lo o de copiar una tira; id: només aquella tira)
    void captureStates (int id = -1) { if (id >= 0) rack->captureStates (model, id); else rack->captureStates (model); }
    bool isShot() const { return shot; }               // (les captures: no es desa res)
    void saveState()
    {
        if (shot) return;
        tallsLog.note (U ("desa el xou (amb l'estat dels plugins)"));
        rack->captureStates (model);
        autosaveFile().replaceWithText (S (model.save()), false, false, "\n");
        settings->setValue ("mixerFile", showPath);
        settings->setValue ("mixerUnsaved", unsaved);
        settings->setValue ("mixerTemplate", fromTemplate);
        if (auto xml = dm.createStateXml()) settings->setValue ("audioDevice", xml.get());
        settings->saveIfNeeded();
    }

    // ---- CARREGANT (la pantalla de càrrega: en engegar i en obrir un xou) ---------------------------------------------
    // Els plugins del xou s'obren d'un en un, un a cada volta del temporitzador (al fil de missatges: els de Waves no es
    // deixen obrir des d'un altre), perquè la pantalla es pugui pintar entre l'un i l'altre. Mentrestant no es fa el pla
    // nou (sona el d'abans); en acabar, el pla nou els troba tots oberts. onLoad: a cada pas i en acabar (load.on = false).
    struct Load { bool on = false; int done = 0, total = 0; juce::String what; };
    Load load;
    std::function<void()> onLoad;
    void beginLoad (bool evenInShot = false)                 // (les proves: evenInShot, i stepLoad a mà)
    {
        if (shot && ! evenInShot) return;
        loadTried.clear();
        loadNext = {};
        load = { true, 0, (int) missingPlugins().size(), {} };
        if (onLoad) onLoad();
    }
    // Un pas: obre el que es va anunciar a la volta d'abans (la pantalla ja el diu) i anuncia el següent
    void stepLoad()
    {
        if (loadNext.second.size() > 0)
        {
            if (const auto* v = mixer::Model::node (model.strip (loadNext.first), loadNext.second))
            {
                loadTried.insert (mixer::Model::text (v, "uid"));
                tallsLog.note (U ("obre el plugin ") + load.what);
                rack->resolve (loadNext.first, 0, *v);
            }
            loadNext = {};
            ++load.done;
        }
        const auto miss = missingPlugins();
        if (miss.empty()) { load = {}; loadTried.clear(); publishNow(); }
        else
        {
            loadNext = miss.front();
            load.total = std::max (load.total, load.done + (int) miss.size());
            load.what = S (model.getText (loadNext.first, loadNext.second + "/name")) + U ("   ·   ") + S (model.name (loadNext.first));
        }
        if (onLoad) onLoad();
    }

    // ---- Desfer / refer (⌘Z, ⇧⌘Z) ---------------------------------------------------------------------------
    // Cada pas és l'escena sencera (Model::snapshot, JSON compacte). Els canvis seguits (moure un fader, girar un
    // potenciòmetre, escriure) fan un sol pas: es tanca quan fa kSettleMs que no canvia res i no hi ha cap botó del
    // ratolí premut. Els solos no hi compten (no són de l'escena), ni els paràmetres de dins dels plugins (cada plugin té
    // el seu desfer); un plugin tret i tornat a posar recupera el seu estat (PluginRack: closedStates).
    static constexpr int kSettleMs = 400, kMaxUndo = 200;
    bool canUndo() const { return pendingStep || model.version() != histVer || ! undoStack.empty(); }
    bool canRedo() const { return ! pendingStep && model.version() == histVer && ! redoStack.empty(); }
    void undo()
    {
        closeStep();
        if (undoStack.empty()) return;
        redoStack.push_back (histBase);
        histBase = undoStack.back(); undoStack.pop_back();
        restoreStep();
    }
    void redo()
    {
        closeStep();
        if (redoStack.empty()) return;
        undoStack.push_back (histBase);
        histBase = redoStack.back(); redoStack.pop_back();
        restoreStep();
    }
    // (cada 1/30 s) l'escena ha canviat? quan fa estona que no, es tanca el pas
    void watchHistory()
    {
        const double now = juce::Time::getMillisecondCounterHiRes();
        if (model.version() != histVer) { histVer = model.version(); pendingStep = true; lastChangeMs = now; }
        if (pendingStep && now - lastChangeMs > kSettleMs && ! juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown()) closeStep();
    }
    void resetHistory() { undoStack.clear(); redoStack.clear(); histBase = model.snapshot(); histVer = model.version(); pendingStep = false; rack->forgetClosed(); }

    // ---- Àudio --------------------------------------------------------------------------------------------
    void audioDeviceAboutToStart (juce::AudioIODevice* dev) override
    {
        const auto ai = dev->getActiveInputChannels(), ao = dev->getActiveOutputChannels();
        physIn.clear(); physOut.clear();
        // l'agregat: les entrades i les sortides, cadascuna en el seu ordre (inRemap / outRemap; -1: no es fa servir), si
        // és el nostre i té els canals que s'esperen
        const bool ours = dev->getName() == multicard::kName || dev->getName() == multicard::kTestName;
        const bool remapIn = ! inRemap.empty() && ours && dev->getInputChannelNames().size() == (int) inRemap.size();
        const bool remapOut = ! outRemap.empty() && ours && dev->getOutputChannelNames().size() == (int) outRemap.size();
        for (int k = 0; k < mixer::Engine::kMaxPhys; ++k)
        {
            if (ai[k]) physIn.push_back (remapIn && k < (int) inRemap.size() ? inRemap[(size_t) k] : k);
            if (ao[k]) physOut.push_back (remapOut && k < (int) outRemap.size() ? outRemap[(size_t) k] : k);
        }
        nIn = physIn.empty() ? 0 : *std::max_element (physIn.begin(), physIn.end()) + 1;
        nOut = physOut.empty() ? 0 : *std::max_element (physOut.begin(), physOut.end()) + 1;
        physIns = nIn; physOuts = nOut;
        newRate = dev->getCurrentSampleRate() > 0 ? dev->getCurrentSampleRate() : 48000.0;
        ltc.prepare (newRate.load());
        blockLoad.restart();                          // (l'hora dels blocs torna a començar)
        // la xarxa CLM a Windows compta ella mateixa els talls (algú ha llegit un bloc nostre abans que hi fos) i n'avisa
        // (kAsioOverload): els talls són els seus avisos. (Un CLM vell no n'avisa: -1, i valen els blocs tard)
        xrunDev = dev;
        xrunsSeen = juce::jmax (0, dev->getXRunCount());
        blockLoad.driver = dev->getTypeName() == "ASIO" && dev->getName() == "CLM" && dev->getXRunCount() >= 0;
        needPrepare = true;                           // (el pla nou es fa al fil de missatges)
        // els fils de les tires: el període d'aquesta targeta, el seu workgroup, i quanta estona giren (un 35 % del
        // període, fins a 300 us: si giren més, se'ls acaba el temps de temps real i el sistema els fa esperar)
        const double period = 1000.0 * juce::jmax (16, dev->getCurrentBufferSizeSamples()) / newRate.load();
        {
            const std::lock_guard<std::mutex> l (threadMutex);
            workgroup = dev->getWorkgroup();
            periodMs = period;
        }
        pool->setSpin (juce::jlimit (50, 300, (int) (350.0 * period)));
        pool->refreshThreads();
    }
    void audioDeviceStopped() override {}
    void audioDeviceIOCallbackWithContext (const float* const* input, int numInputChannels, float* const* output, int numOutputChannels,
                                           int numSamples, const juce::AudioIODeviceCallbackContext& context) override
    {
       #if JUCE_WINDOWS
        // el fil de la targeta (és del controlador), als nuclis ràpids com els de les tires: un cop per fil (WinRealtime.cpp)
        static thread_local bool fastCores = false;
        if (! fastCores) { fastCores = true; winPreferFastCores(); }
       #endif
        const juce::int64 t0 = juce::Time::getHighResolutionTicks();
        int lost = blockLoad.timeline (context.hostTimeNs, numSamples, newRate.load (std::memory_order_relaxed));   // (els talls que se senten)
        juce::ScopedNoDenormals noDenormals;
        std::fill (inPtr.begin(), inPtr.end(), nullptr);
        std::fill (outPtr.begin(), outPtr.end(), nullptr);
        for (int i = 0; i < numInputChannels && i < (int) physIn.size(); ++i)
            if (const int k = physIn[(size_t) i]; k >= 0) inPtr[(size_t) k] = input[i];
        for (int i = 0; i < numOutputChannels && i < (int) physOut.size(); ++i)
        {
            if (const int k = physOut[(size_t) i]; k >= 0) outPtr[(size_t) k] = output[i];
            else juce::FloatVectorOperations::clear (output[i], numSamples);        // (una targeta que no és a SORTIDES)
        }
        if (const int li = ltcIn.load (std::memory_order_relaxed); li >= 0 && li < mixer::Engine::kMaxPhys && inPtr[(size_t) li] != nullptr)
            ltc.process (inPtr[(size_t) li], numSamples);                  // (el timecode: Timecode.h, sense memòria nova)
        engine.process (inPtr.data(), nIn, outPtr.data(), nOut, numSamples);
        for (int i = (int) physOut.size(); i < numOutputChannels; ++i) juce::FloatVectorOperations::clear (output[i], numSamples);
        const juce::int64 t1 = juce::Time::getHighResolutionTicks();
        // els fils de les tires: si fins al bloc següent falta més del que girarien, a dormir ara (TaskPool::rest)
        static const double usPerTick = 1.0e6 / (double) juce::Time::getHighResolutionTicksPerSecond();
        const double periodUs = numSamples * 1.0e6 / std::max (1.0, newRate.load (std::memory_order_relaxed));
        if (periodUs - (double) (t1 - t0) * usPerTick > pool->spin()) pool->rest();
        if (numSamples > 0)
            blockLoad.report ((float) (juce::Time::highResolutionTicksToSeconds (t1 - t0) * newRate.load() / numSamples));
        // sense l'hora de la targeta (Windows): un bloc que ha trigat més del que dura és un tall (amb la xarxa CLM, no)
        if (const int over = blockLoad.overrun ((double) (t1 - t0) * usPerTick > periodUs, numSamples); over > 0) lost = over;
        // la xarxa CLM: els seus avisos (els talls d'uns blocs abans: el registre ho mira)
        int warned = 0;
        if (blockLoad.driver.load (std::memory_order_relaxed) && xrunDev != nullptr)
            if (const int x = xrunDev->getXRunCount(); x > xrunsSeen) { warned = blockLoad.warned (x - xrunsSeen); xrunsSeen = x; }
        // el registre de talls (TallsLog.h): com ha anat aquest bloc
        static const double nsPerTick = 1.0e9 / (double) juce::Time::getHighResolutionTicksPerSecond();
        TallsLog::Block b;
        b.at = TallsLog::nowNs();
        if (context.hostTimeNs != nullptr)
            if (const double slack = ((double) *context.hostTimeNs - (double) t0 * nsPerTick) / 1000.0; std::abs (slack) < 1.0e6)
                b.slackUs = (int) slack;                   // (la mateixa base: mach_absolute_time al Mac)
        b.durUs = (int) ((double) (t1 - t0) * nsPerTick / 1000.0);
        b.waitUs = (int) (pool->takeWaitNs() / 1000);
        std::tie (b.slowId, b.slowUs) = engine.takeSlowest();
        b.lost = lost;
        b.warned = warned;
        b.threads = pool->active();
        b.samples = numSamples;
        tallsLog.block (b, std::abs (lost) >= AudioBlockLoad::kAudible || warned > 0, b.durUs > periodUs);
    }

    // El pla nou ara mateix (també per a les captures)
    void publishNow()
    {
        tallsLog.note ("pla nou");
        rack->beginResolve(); fxRack.beginResolve();
        auto st = model.state ([this] (int id, int k, const wing::JValue& v) -> std::shared_ptr<mixer::InsertProcessor>
        {
            if (mixer::Model::text (&v, "type") == "fx") return fxRack.resolve (v);          // efecte nostre
            return rack->resolve (id, k, v);                                                 // plugin
        });
        if (monitors) st.mons = monitors();
        engine.setListen (listenList());
        engine.setPreListen (autoMixOn ? channelIds() : std::vector<int> {}, autoMixOn ? firstMain() : -1);
        engine.publish (st);
        rack->endResolve(); fxRack.endResolve();
        published = model.stateVersion() + monitorsVer;
        updateThreads();
    }
    // (les proves) El pla nou, si el xou ha canviat (com fa el temporitzador)
    void publishIfChanged() { if (model.stateVersion() + monitorsVer != published) publishNow(); }
    // Els monitors: un per control (els seus solos i els seus valors: els hi posa el servidor). monitorsChanged: cal un
    // pla nou (algun ha canviat, o un control ha arribat o se n'ha anat)
    std::function<std::vector<mixer::MonCfg>()> monitors;
    void monitorsChanged() { ++monitorsVer; }

    // Fils de les tires: -1 = automàtic (segons l'escena), 0 = cap (tot al fil de la targeta), n = n fils
    int threadSetting() const { return settings->getIntValue ("audioThreads", -1); }
    void setThreadSetting (int n) { settings->setValue ("audioThreads", n); downFor = 0; updateThreads (true); }
    int maxThreads() const { return pool->workers(); }
    int activeThreads() const { return pool->active(); }
    // Els fils que hi treballen (a part del de la targeta). Automàtic: segons el que costa de debò cada tira
    // (Engine::bestThreads, amb el que s'ha mesurat); si encara no s'ha mesurat res (la targeta no sona), un fil per
    // cada 8 unitats de feina del nivell més ample (una tira = 1, un plugin = 4 més). Per pujar, de seguida; per
    // baixar, quan fa ~2 s que en sobren (now: sense esperar, en triar-ho al menú). Sense reiniciar res.
    void updateThreads (bool now = false)
    {
        const int set = threadSetting();
        int cap = pool->workers(), block = 512;
        {
            const std::lock_guard<std::mutex> l (threadMutex);
            if (workgroup) if (const auto mx = (int) workgroup.getMaxParallelThreadCount(); mx > 1) cap = std::min (cap, mx - 1);
            if (periodMs > 0) block = (int) std::lround (periodMs * engine.sampleRate() / 1000.0);
        }
        auto setActive = [this] (int k)
        {
            if (const int was = pool->active(); was != juce::jlimit (0, pool->workers(), k))
                tallsLog.note (U ("fils de les tires: ") + juce::String (was) + U (" → ") + juce::String (juce::jlimit (0, pool->workers(), k)));
            pool->setActive (k);
        };
        if (set >= 0) { setActive (juce::jlimit (0, cap, set)); return; }
        const auto costs = engine.levelCosts();
        const int want = juce::jlimit (0, cap, costs.empty() ? (engine.parallelWork() + 7) / 8 - 1 : mixer::Engine::bestThreads (costs, block, cap));
        const int cur = pool->active();
        if (want >= cur || now) { downFor = 0; downMax = 0; setActive (want); return; }
        downMax = downFor == 0 ? want : std::max (downMax, want);          // (el màxim que ha calgut mentre en sobren)
        if (++downFor >= 4) { downFor = 0; setActive (downMax); }
    }

private:
    juce::File autosaveFile() const { return settings->getFile().getSiblingFile ("mixer_actual.json"); }
    // Els plugins del xou que encara no són oberts (tira, camí), sense els que ja s'han provat (els que no s'obren)
    std::vector<std::pair<int, std::string>> missingPlugins() const
    {
        std::vector<std::pair<int, std::string>> r;
        for (int id : model.stripIds())
            for (const std::string& p : model.pluginPaths (id))
                if (const std::string uid = model.getText (id, p + "/uid"); ! uid.empty() && ! rack->isOpen (uid) && loadTried.count (uid) == 0)
                    r.emplace_back (id, p);
        return r;
    }
    std::set<std::string> loadTried;
    std::pair<int, std::string> loadNext;

    // Després de canviar de xou: res seleccionat, cap canvi sense desar, desfer de nou
    void fresh() { cueSong = cueSub = -1; savedVer = model.version(); unsaved = false; resetHistory(); forgetInstruments(); autoMixOn = false; autoCh.clear(); changed(); }

    // ---- El MIDI i el timecode (fils: el de la targeta escriu l'LTC, el del MIDI l'MTC i la cua) ----------------
    struct MidiEvt { enum Kind { Program, Go } kind = Program; int n = 0; std::string cue; };
    mixer::tc::LtcReader ltc;
    mixer::tc::MtcReader mtc;
    std::atomic<int> ltcIn { -1 }, midiCh { 0 }, midiBank { 0 };
    uint32_t tcSeq[2] = { 0, 0 };
    double tcMs = 0.0;
    std::pair<int, int> tcTarget { -1, -1 };         // la part que tocava a l'últim timecode (salta quan canvia)
    std::mutex midiMutex;
    std::vector<MidiEvt> midiQueue;
    std::vector<std::unique_ptr<juce::MidiInput>> midiIns;
    void openMidi()
    {
        midiIns.clear();
        midiCh = settings->getIntValue ("midiCh", 0);
        const juce::String want = midiInput();
        if (want.isEmpty()) return;
        for (const auto& d : juce::MidiInput::getAvailableDevices())
            if (want == "*" || d.identifier == want)
                if (auto in = juce::MidiInput::openDevice (d.identifier, this)) { in->start(); midiIns.push_back (std::move (in)); }
    }
    // (fil del MIDI) l'MTC, aquí mateix; el Program Change i el GO, a la cua (pollCues)
    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& m) override
    {
        if (m.isQuarterFrame()) { mtc.quarter ((uint8_t) (m.getQuarterFrameSequenceNumber() << 4 | m.getQuarterFrameValue())); return; }
        if (m.isSysEx())
        {
            const auto* d = m.getRawData();
            const int n = m.getRawDataSize();
            if (mtc.sysex (d, n)) return;
            std::string cue;
            if (mixer::tc::mscGo (d, n, cue)) { const std::lock_guard<std::mutex> l (midiMutex); midiQueue.push_back ({ MidiEvt::Go, 0, cue }); }
            return;
        }
        const int ch = midiCh.load();
        if (ch > 0 && m.getChannel() != ch) return;
        if (m.isController() && m.getControllerNumber() == 0) { midiBank = m.getControllerValue(); return; }
        if (m.isProgramChange())
        {
            const std::lock_guard<std::mutex> l (midiMutex);
            midiQueue.push_back ({ MidiEvt::Program, midiBank.load() * 128 + m.getProgramChangeNumber() + 1, {} });
        }
    }

    void timerCallback() override
    {
        if (needPrepare.exchange (false))
        {
            if (recording && std::abs (newRate.load() - rate) > 0.5) stopRecording();    // (una altra freqüència: la presa s'acaba)
            rate = newRate.load();
            // l'agregat: les targetes que no fan de rellotge, a la mateixa freqüència (si no, l'agregat les convertiria i,
            // p. ex., el BlackHole es quedaria a 44,1 kHz amb la taula a 96 kHz). En engegar i si algú la canvia a fora.
            if (! shot)
                if (auto* d = dm.getCurrentAudioDevice(); d != nullptr && d->getName() == multicard::kName)
                {
                    std::vector<std::string> failed;
                    if (multicard::syncRates (rate, failed) > 0) std::printf ("Diverses targetes: freqüència igualada a %.0f Hz\n", rate);
                    for (const auto& n : failed) std::printf ("Diverses targetes: %s no pot anar a %.0f Hz\n", n.c_str(), rate);
                }
            engine.prepare (rate);
            if (! shot)
                if (auto* d = dm.getCurrentAudioDevice())
                    TallsLog::line (tallsFile(), U ("la targeta comença: ") + d->getName() + ", " + juce::String (rate, 0) + " Hz, bloc de "
                                                 + juce::String (d->getCurrentBufferSizeSamples()) + U (" mostres · fils: ") + juce::String (pool->active()));
            tallsLog.note (U ("la targeta comença"));
            rack->setRate (rate);
            fxRack.setRate (rate);
            published = 0;
            changed();
        }
        if (load.on) stepLoad();                                       // (la pantalla de càrrega: el pla, en acabar)
        if (rack->latencyChanged()) published = 0;                    // un plugin ha canviat de latència: pla nou
        if (! glides.empty()) stepGlides (juce::Time::getMillisecondCounterHiRes());   // (els AUTOAJUST que s'estan posant)
        if (! load.on && model.stateVersion() + monitorsVer != published) publishNow();   // (també els monitors)
        if (model.version() != seenVer)                                // l'escena ha canviat (els solos no hi compten)
        {
            seenVer = model.version();
            refreshNames();
            if (seenVer != savedVer) unsaved = true;
            dirty = true;
        }
        watchHistory();
        pollCues();
        if (listenActive() && ++listenTick % 3 == 0) pumpListen (false);  // (~10 per segon; l'anell en guarda més d'un segon)
        if (autoMixOn && ++autoTick % 3 == 0) pumpAutoMix();             // (la mescla automàtica: igual)
        if (++threadTick % 15 == 0) updateThreads();                    // (cada ~0,5 s: la feina pot canviar sense pla nou)
        engine.collect();
        if (! shot) tallsLog.drain (tallsFile(), rate, [this] (int id) { return model.strip (id) != nullptr ? S (model.name (id)) : "tira " + juce::String (id); });
        if (dirty && ++tick % 300 == 0) { dirty = false; saveState(); }   // (l'escena actual es desa cada ~10 s si hi ha canvis)
    }

    bool shot = false;
    int threadTick = 0, downFor = 0, downMax = 0;   // (updateThreads: cada quan, i quantes vegades seguides en sobren)
    std::mutex threadMutex;                          // (workgroup i periodMs: el fil de la targeta els escriu, els fils els llegeixen)
    juce::AudioWorkgroup workgroup;
    double periodMs = 0.0;
    std::unique_ptr<mixer::TaskPool> pool;
    Escolta escolta;
    int listenTick = 0;
    std::vector<float> listenBuf, listenMono;
    uint64_t listenFirst = 0;
    int autoTick = 0;                                // (la mescla automàtica)
    std::vector<float> autoBuf, autoInBuf, autoMixL, autoMixR;
    std::map<int, std::string> listenSig;            // (l'entrada de cada canal: si canvia, el que havia sentit no val)
    std::map<int, int> listenSkip;                   // (les mostres que encara s'han de llençar d'un canal: restartListen)
    uint64_t published = 0, savedVer = 0, seenVer = 0, monitorsVer = 0;
    // desfer / refer
    std::vector<std::string> undoStack, redoStack;
    std::string histBase;                            // l'escena del final de l'últim pas
    uint64_t histVer = 0;
    bool pendingStep = false;
    double lastChangeMs = 0.0;
    void closeStep()
    {
        if (model.version() != histVer) { histVer = model.version(); pendingStep = true; }   // (un canvi que encara no s'havia vist)
        if (! pendingStep) return;
        pendingStep = false;
        std::string now = model.snapshot();
        if (now == histBase) return;
        undoStack.push_back (std::move (histBase));
        if ((int) undoStack.size() > kMaxUndo) undoStack.erase (undoStack.begin());
        redoStack.clear();
        histBase = std::move (now);
    }
    void restoreStep()
    {
        model.restore (histBase);
        histVer = model.version();
        changed();
    }
    int tick = 0;
    bool dirty = false;
    std::atomic<bool> needPrepare { false };
    std::atomic<int> physIns { 2 }, physOuts { 2 };
    std::atomic<double> newRate { 48000.0 };
    double rate = 48000.0;
    std::vector<int> physIn, physOut;
    int nIn = 0, nOut = 0;
    std::array<const float*, mixer::Engine::kMaxPhys> inPtr {};
    std::array<float*, mixer::Engine::kMaxPhys> outPtr {};
};

} // namespace motor
