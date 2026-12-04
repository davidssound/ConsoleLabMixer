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

    // ---- Reconèixer què entra per cada canal (Canal → Reconeix les entrades...; Escolta.h, mixer/Recon.h) ------------
    // El motor escolta l'entrada de tots els canals (Engine::setListen: el fil d'àudio la deixa a un anell per tira) i el
    // temporitzador la passa al classificador (Escolta: en una cua a part). Els controls en veuen el resultat a l'estat
    // ("escolta"); el que s'hi aplica (nom, color, LO CUT) ho fa el control al xou, com qualsevol altre canvi.
    bool listening = false;
    juce::Time listenStarted;
    std::vector<Escolta::Result> heard;              // l'últim resultat (es queda quan s'atura, fins que torna a començar)
    void startListening()
    {
        if (listening || ! Escolta::available()) return;
        escolta.reset();
        heard.clear();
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
    std::vector<int> channelIds() const
    {
        std::vector<int> v;
        for (int id : model.stripIds()) if (model.kind (id) == mixer::Kind::Channel) v.push_back (id);
        return v;
    }
    // (el temporitzador, ~10 per segon; les proves) El so dels anells al classificador; cada ~0,5 s (o all), el resultat
    void pumpListen (bool all)
    {
        constexpr int kMax = 8192;
        listenBuf.resize (2 * kMax); listenMono.resize (kMax);
        for (int id : channelIds())
            if (auto ring = engine.listenRing (id))
                for (int n; (n = ring->read (listenBuf.data(), kMax, listenFirst)) > 0;)
                {
                    for (int i = 0; i < n; ++i) listenMono[(size_t) i] = 0.5f * (listenBuf[(size_t) (2 * i)] + listenBuf[(size_t) (2 * i + 1)]);
                    escolta.feed (id, listenMono.data(), n, rate);
                }
        if (all || listenTick % 15 == 0) heard = escolta.results();
    }
    // (les proves) Espera que el classificador acabi el que té i en pren el resultat
    void finishListening() { escolta.finish(); heard = escolta.results(); }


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
        engine.setListen (listening ? channelIds() : std::vector<int>());
        engine.publish (st);
        rack->endResolve(); fxRack.endResolve();
        published = model.stateVersion() + monitorsVer;
        updateThreads();
    }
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
    void fresh() { cueSong = cueSub = -1; savedVer = model.version(); unsaved = false; resetHistory(); changed(); }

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
        if (! load.on && model.stateVersion() + monitorsVer != published) publishNow();   // (també els monitors)
        if (model.version() != seenVer)                                // l'escena ha canviat (els solos no hi compten)
        {
            seenVer = model.version();
            if (seenVer != savedVer) unsaved = true;
            dirty = true;
        }
        watchHistory();
        pollCues();
        if (listening && ++listenTick % 3 == 0) pumpListen (false);       // (~10 per segon; l'anell en guarda més d'un segon)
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
