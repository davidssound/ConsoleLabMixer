// MixerMain.cpp - Console Lab Mixer: un mesclador independent amb la targeta de so, amb l'aspecte de la WING.
//
// Tires sense límit (canals, busos, matrius i mains: totes iguals), envios lliures entre tires (sense bucles), entrades
// físiques a qualsevol tira, qualsevol tira (o sortida directa) a qualsevol sortida física i plugins VST3 / AU als
// inserts. El so és a core/mixer/ (MixerModel: l'escena; MixerEngine: el motor, repartit entre els nuclis).
//
// Pàgines (com la WING): TIRES (totes les tires: fader, pan, mute, mesuradors), TIRA (la tira triada: ENTRADA, GATE,
// EQ, DINÀMICA, ENVIAMENTS, INSERTS i CANAL) i E/S (entrades de cada tira i sortides físiques).
// Menús: Arxiu, Tira, Configuració (targeta, plugins).
#include <juce_audio_utils/juce_audio_utils.h>
#include "mixer/MixerModel.h"
#include "mixer/MixerEngine.h"
#include "mixer/FxInsert.h"
#include "mixer/Shown.h"
#include "mixer/Scenes.h"
#include "../fxkit/ui/FxEditor.h"                // la finestra dels efectes (compartida amb M32Emu)
#include "CpuMeter.h"
#include "WingLook.h"
#include "PluginRack.h"
#include "PluginScan.h"
#include "PluginBrowser.h"
#include "MultiCard.h"
#include "BinaryData.h"                             // (la icona: resources/icona.png)
#if JUCE_MAC
 #include <pthread.h>
 #include <sys/qos.h>
 #include <mach/mach.h>
 #include <mach/mach_time.h>
 #include <mach/thread_policy.h>
#endif
#if JUCE_WINDOWS
void winMakeRealtime (double periodMs);                  // (WinRealtime.cpp)
#endif

using namespace wingui;

namespace
{
juce::String U (const char* s) { return juce::String::fromUTF8 (s); }
juce::String S (const std::string& s) { return juce::String::fromUTF8 (s.c_str()); }
using mixer::Kind;

juce::Colour kindColour (Kind k)
{
    switch (k)
    {
        case Kind::Channel: return wingAccent;
        case Kind::Bus:     return busCol;
        case Kind::Matrix:  return mtxCol;
        case Kind::Main:    return mainCol;
    }
    return dimText;
}
juce::String kindName (Kind k)
{
    switch (k)
    {
        case Kind::Channel: return "CANAL";
        case Kind::Bus:     return "BUS";
        case Kind::Matrix:  return "MATRIU";
        case Kind::Main:    return "MAIN";
    }
    return {};
}
const juce::Colour soloCol { 0xffe8c547 };            // el groc del SOLO
const juce::Colour safeCol { 0xffd9822b };            // el taronja del RECALL SAFE
const juce::Colour delayCol { 0xff4fb8b0 };           // el DELAY de les tires

// Els mòduls d'una tira (en l'ordre de Model::kModOrder): el nom curt (les graelles), el llarg i què són
juce::String modShort (int k)
{
    static const char* n[] = { "ENTRADA", "GATE", "EQ", "DIN", "INS", "DELAY", "ENVIOS", "FADER", "PAN", "MUTE", "NOM" };
    return k >= 0 && k < mixer::Model::kModules ? juce::String (n[k]) : juce::String();
}
juce::String modLong (int k)
{
    static const char* n[] = { "ENTRADA", "GATE", "EQ", "DINÀMICA", "INSERTS", "DELAY", "ENVIOS", "FADER", "PAN", "MUTE", "NOM I COLOR" };
    return k >= 0 && k < mixer::Model::kModules ? U (n[k]) : juce::String();
}
juce::String modTip (int k)
{
    static const char* n[] = { "Trim, fase i filtres LC / HC (l'entrada física i mono / estèreo, no)", "El GATE sencer (també un plugin)", "L'EQ sencera",
                               "La DINÀMICA sencera (també un plugin)", "Els plugins i els efectes de la tira, amb els seus paràmetres",
                               "El DELAY (ON i temps)", "Els envios (i el mode, als busos)", "El fader", "El pan", "El mute", "El nom i el color" };
    return k >= 0 && k < mixer::Model::kModules ? U (n[k]) : juce::String();
}
// "EQ, MUTE" (tots: "tot"; cap: "res")
juce::String modList (unsigned m)
{
    if ((m & mixer::Model::ModAll) == mixer::Model::ModAll) return U ("tot");
    juce::StringArray a;
    for (int k = 0; k < mixer::Model::kModules; ++k) if (m & mixer::Model::kModOrder[k]) a.add (modLong (k));
    return a.isEmpty() ? U ("res") : a.joinIntoString (", ");
}

// On surt el monitor ("OUT 3-4"; buit: enlloc)
juce::String monitorOuts (const mixer::Model& m)
{
    juce::StringArray o;
    for (const auto& c : m.outs()) if (c.strip == mixer::kMonitorId) o.add (juce::String (c.phys + 1));
    return o.isEmpty() ? juce::String() : "OUT " + o.joinIntoString ("-");
}

juce::String hzText (double f) { return f >= 1000.0 ? juce::String (f / 1000.0, 2) + " kHz" : juce::String (f, 1) + " Hz"; }

// Un fil de les tires en temps real, com el de la targeta: cada "periodMs" pot fer servir fins al 80 % del període
// (també mentre gira esperant feina). Sense període (la targeta encara no ha arrencat): prioritat alta normal.
void makeRealtime (double periodMs)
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
    // shot: per a les captures (--shot): sense targeta i sense desar res. own: una configuració a part (les proves que
    // en canvien coses: no toquen la de l'app)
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

        // L'última escena (o una de nova)
        currentFile = juce::File (settings->getValue ("mixerFile"));
        const juce::File last = autosaveFile();
        if (shot || ! (last.existsAsFile() && model.load (last.loadFileAsString().toStdString()))) model.newScene (8);
        unsaved = ! shot && settings->getBoolValue ("mixerUnsaved", false);
        if (! shot && ! currentFile.existsAsFile()) fromTemplate = settings->getValue ("mixerTemplate");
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
        rack->applyStates (model, mixer::scenes::recall (model, k, j));
        cueSong = k; cueSub = j;
        // a mà, mentre corre el timecode: mana la triada fins que el timecode arribi a una altra part
        if (manual && tcRunning()) tcTarget = mixer::scenes::cueAt (model, cueSong, tcNow, mixer::scenes::wholeShow (model));
        if (model.strip (selected) == nullptr) selected = -1;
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
    // L'ASIO, si n'hi ha cap (Windows: és el que va amb menys latència); si no s'obre, el controlador d'abans
    void preferAsio()
    {
        for (auto* t : dm.getAvailableDeviceTypes())
            if (t->getTypeName() == "ASIO")
            {
                t->scanForDevices();
                if (t->getDeviceNames().isEmpty()) return;
                const auto was = dm.getCurrentAudioDeviceType();
                dm.setCurrentAudioDeviceType ("ASIO", true);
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
    std::unique_ptr<juce::PropertiesFile> settings;
    std::unique_ptr<PluginRack> rack;
    mixer::FxRack fxRack;                            // els efectes nostres dels inserts
    std::function<void (int, const std::string&)> openFx;   // la finestra d'un efecte (tira, uid): la posa la vista
    std::function<void()> openScenes;                // la finestra de les escenes: la posa l'app
    juce::File currentFile;
    juce::String fromTemplate;                       // xou nou des d'una plantilla (sense fitxer): el nom de la plantilla
    juce::File tplDir;                               // (les proves: una carpeta de plantilles a part)
    bool unsaved = false;
    std::function<void()> onChanged;                 // la interfície es refà (estructura o valors)
    int selected = -1;                               // tira oberta a la pàgina TIRA
    std::string copyToken;                           // l'última tira copiada en aquesta escena (copyStripToClipboard)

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
        if (currentFile.existsAsFile()) return currentFile.getFileNameWithoutExtension();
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
    void select (int id) { selected = id; changed(); }
    // Visualització -> Sense gràfics: la pàgina CANAL sense els gràfics del GATE, la DINÀMICA i l'EQ (i els controls,
    // més grans). És de l'app, no del xou.
    bool noGraphs() const { return shot ? shotNoGraphs : settings->getBoolValue ("noGraphs", false); }
    void setNoGraphs (bool v)
    {
        if (shot) shotNoGraphs = v;                               // (les captures: sense tocar la configuració)
        else { settings->setValue ("noGraphs", v); settings->saveIfNeeded(); }
        changed();
    }
    bool shotNoGraphs = false;

    // ---- Arxiu --------------------------------------------------------------------------------------------
    // Hi ha canvis sense desar? (`unsaved` el posa el temporitzador: la versió compta pel canvi d'ara mateix)
    bool hasUnsaved() const { return unsaved || model.version() != savedVer; }
    void newScene() { rack->closeEditors(); model.newScene (8); currentFile = juce::File(); fromTemplate.clear(); fresh(); }
    // (una plantilla, encara que arribi per "Obre...", s'obre com a plantilla: així "Desa" no la trepitja)
    bool open (const juce::File& f)
    {
        if (isTemplate (f)) return openTemplate (f);
        if (! loadFile (f)) return false;
        currentFile = f; fromTemplate.clear(); fresh();
        addRecent (f);
        return true;
    }

    // ---- PLANTILLES (Arxiu -> Xou nou des d'una plantilla / Desa com a plantilla...) --------------------------------
    // Una plantilla és un xou sencer (el mateix JSON) desat a part, a la carpeta de les plantilles. En fer-ne un xou nou,
    // el xou no té fitxer: "Desa" demana on (com un xou nou) i la plantilla no es toca mai. Per canviar-la: xou nou des
    // d'ella, els canvis, i "Desa com a plantilla..." amb el mateix nom. No va als recents.
    static constexpr const char* kTemplateExt = ".clmtpl";
    static bool isTemplate (const juce::File& f) { return f.hasFileExtension (kTemplateExt); }
    juce::File templatesDir() const
    {
        if (tplDir.getFullPathName().isNotEmpty()) return tplDir;
        return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Console Lab Mixer").getChildFile ("Plantilles");
    }
    // Les plantilles de la carpeta, per ordre alfabètic
    juce::Array<juce::File> templates() const
    {
        auto list = templatesDir().findChildFiles (juce::File::findFiles, false, juce::String ("*") + kTemplateExt);
        std::sort (list.begin(), list.end(), [] (const juce::File& a, const juce::File& b)
                   { return a.getFileNameWithoutExtension().compareNatural (b.getFileNameWithoutExtension()) < 0; });
        return list;
    }
    juce::File templateFile (const juce::String& name) const
    {
        return templatesDir().getChildFile (juce::File::createLegalFileName (name.trim()) + kTemplateExt);
    }
    // Desa la taula d'ara com a plantilla (el xou d'ara no canvia: ni el fitxer, ni els canvis sense desar)
    bool saveTemplate (const juce::String& name)
    {
        const juce::File f = templateFile (name);
        if (name.trim().isEmpty() || ! templatesDir().createDirectory()) return false;
        rack->captureStates (model);
        return f.replaceWithText (S (model.save()), false, false, "\n");
    }
    // Un xou nou a partir d'una plantilla
    bool openTemplate (const juce::File& f)
    {
        if (! loadFile (f)) return false;
        currentFile = juce::File(); fromTemplate = f.getFileNameWithoutExtension(); fresh();
        return true;
    }
    // RECENTS (Arxiu -> Obre'n un de recent): els últims xous oberts o desats, el primer el més nou (a la configuració
    // de l'app, "recentShows"; també als recents del Mac)
    juce::StringArray recentShows() const { return juce::StringArray::fromTokens (settings->getValue ("recentShows"), "\n", ""); }
    void addRecent (const juce::File& f)
    {
        if (shot) return;
        auto list = recentShows();
        list.removeString (f.getFullPathName());
        list.insert (0, f.getFullPathName());
        list.removeEmptyStrings();
        while (list.size() > kRecentMax) list.remove (kRecentMax);
        settings->setValue ("recentShows", list.joinIntoString ("\n"));
        juce::RecentlyOpenedFilesList::registerRecentFileNatively (f);
    }
    void clearRecent() { settings->removeValue ("recentShows"); juce::RecentlyOpenedFilesList::clearRecentFilesNatively(); }
    static constexpr int kRecentMax = 10;
    bool saveTo (const juce::File& f)
    {
        rack->captureStates (model);
        if (! f.replaceWithText (S (model.save()), false, false, "\n")) return false;
        currentFile = f; fromTemplate.clear(); unsaved = false; savedVer = model.version();
        addRecent (f);
        changed();
        return true;
    }
    bool isShot() const { return shot; }               // (les captures: no es desa res)
    void saveState()
    {
        if (shot) return;
        rack->captureStates (model);
        autosaveFile().replaceWithText (S (model.save()), false, false, "\n");
        settings->setValue ("mixerFile", currentFile.getFullPathName());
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
        blockLoad.fresh = true;                       // (l'hora dels blocs torna a començar)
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
        const juce::int64 t0 = juce::Time::getHighResolutionTicks();
        blockLoad.timeline (context.hostTimeNs, numSamples, newRate.load (std::memory_order_relaxed));   // (els talls que se senten)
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
        if (numSamples > 0)
            blockLoad.report ((float) (juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0) * newRate.load() / numSamples));
    }

    // El pla nou ara mateix (també per a les captures)
    void publishNow()
    {
        rack->beginResolve(); fxRack.beginResolve();
        engine.publish (model.state ([this] (int id, int k, const wing::JValue& v) -> std::shared_ptr<mixer::InsertProcessor>
        {
            if (mixer::Model::text (&v, "type") == "fx") return fxRack.resolve (v);          // efecte nostre
            return rack->resolve (id, k, v);                                                 // plugin
        }));
        rack->endResolve(); fxRack.endResolve();
        published = model.stateVersion();
        updateThreads();
    }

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
        if (set >= 0) { pool->setActive (juce::jlimit (0, cap, set)); return; }
        const auto costs = engine.levelCosts();
        const int want = juce::jlimit (0, cap, costs.empty() ? (engine.parallelWork() + 7) / 8 - 1 : mixer::Engine::bestThreads (costs, block, cap));
        const int cur = pool->active();
        if (want >= cur || now) { downFor = 0; downMax = 0; pool->setActive (want); return; }
        downMax = downFor == 0 ? want : std::max (downMax, want);          // (el màxim que ha calgut mentre en sobren)
        if (++downFor >= 4) { downFor = 0; pool->setActive (downMax); }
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

    // Carrega un xou o una plantilla a la taula (si no pot, ho diu)
    bool loadFile (const juce::File& f)
    {
        std::string err;
        rack->closeEditors();
        if (! model.load (f.loadFileAsString().toStdString(), &err))
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, U ("No s'ha pogut obrir"), S (err));
            return false;
        }
        mixer::scenes::sortByTc (model);                                   // (els xous d'abans)
        rack->forgetAll();
        beginLoad();
        return true;
    }
    // Després de canviar de xou: res seleccionat, cap canvi sense desar, desfer de nou
    void fresh() { selected = -1; cueSong = cueSub = -1; copyToken.clear(); savedVer = model.version(); unsaved = false; resetHistory(); changed(); }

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
            rack->setRate (rate);
            fxRack.setRate (rate);
            published = 0;
            changed();
        }
        if (load.on) stepLoad();                                       // (la pantalla de càrrega: el pla, en acabar)
        if (rack->latencyChanged()) published = 0;                    // un plugin ha canviat de latència: pla nou
        if (! load.on && model.stateVersion() != published) publishNow();   // (també els solos)
        if (model.version() != seenVer)                                // l'escena ha canviat (els solos no hi compten)
        {
            seenVer = model.version();
            if (seenVer != savedVer) unsaved = true;
            dirty = true;
        }
        watchHistory();
        pollCues();
        if (++threadTick % 15 == 0) updateThreads();                    // (cada ~0,5 s: la feina pot canviar sense pla nou)
        engine.collect();
        if (dirty && ++tick % 300 == 0) { dirty = false; saveState(); }   // (l'escena actual es desa cada ~10 s si hi ha canvis)
    }

    bool shot = false;
    int threadTick = 0, downFor = 0, downMax = 0;   // (updateThreads: cada quan, i quantes vegades seguides en sobren)
    std::mutex threadMutex;                          // (workgroup i periodMs: el fil de la targeta els escriu, els fils els llegeixen)
    juce::AudioWorkgroup workgroup;
    double periodMs = 0.0;
    std::unique_ptr<mixer::TaskPool> pool;
    uint64_t published = 0, savedVer = 0, seenVer = 0;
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
        if (model.strip (selected) == nullptr) selected = -1;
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

// ============================================================================================================
// Controls lligats a un valor d'una tira (la funció id diu quina): camí dins la tira
// ============================================================================================================
struct Bound { virtual ~Bound() = default; virtual void refresh() = 0; };
using IdFn = std::function<int()>;

// Potenciòmetre (com els de la WING)
struct MKnob : public Knob, public Bound
{
    MKnob (Session& s, IdFn i, std::string p, const juce::String& title, juce::Colour c, double lo, double hi, double def, const juce::String& unit, bool logScale)
        : Knob (title, c), ses (s), id (std::move (i)), path (std::move (p))
    {
        slider.setRange (lo, hi, 0.0);
        if (logScale && lo > 0) slider.setSkewFactorFromMidPoint (std::sqrt (lo * hi));
        slider.setDoubleClickReturnValue (true, def);
        const juce::String u = unit;
        slider.textFromValueFunction = [u] (double v)
        {
            if (u == "Hz") return hzText (v);
            return juce::String (v, std::abs (v) < 10.0 ? 1 : 0) + (u.isEmpty() ? juce::String() : " " + u);
        };
        slider.onValueChange = [this] { if (! updating) { ses.model.setNum (id(), path, slider.getValue()); ses.changed(); } };
        refresh();
    }
    void refresh() override
    {
        if (slider.isMouseButtonDown()) return;
        updating = true;
        slider.setValue (ses.model.getNum (id(), path, slider.getMinimum()), juce::dontSendNotification);
        slider.updateText();
        updating = false;
    }
    Session& ses; IdFn id; std::string path; bool updating = false;
};

// Botó que s'encén (true / false)
struct MToggle : public juce::TextButton, public Bound
{
    MToggle (Session& s, IdFn i, std::string p, const juce::String& t, juce::Colour on) : juce::TextButton (t), ses (s), id (std::move (i)), path (std::move (p))
    {
        styleToggle (*this, on);
        onClick = [this] { ses.model.setFlag (id(), path, getToggleState()); ses.changed(); };
        refresh();
    }
    void refresh() override { setToggleState (ses.model.getFlag (id(), path), juce::dontSendNotification); }
    Session& ses; IdFn id; std::string path;
};

// El temps del DELAY (dly/ms): fi a prop de 0 (el mig del recorregut, 50 ms). S'hi pot escriure en ms o en metres
// ("3.4 m"; el so: 343 m/s, a uns 20 °C)
constexpr double kSoundMs = 0.343;                     // metres per ms
struct DelayKnob : public MKnob
{
    DelayKnob (Session& s, IdFn i) : MKnob (s, std::move (i), "dly/ms", "TEMPS", delayCol, 0.0, mixer::kMaxDelayMs, 0.0, "ms", false)
    {
        slider.setSkewFactorFromMidPoint (50.0);
        slider.textFromValueFunction = [] (double v) { return juce::String (v, v < 10.0 ? 2 : v < 100.0 ? 1 : 0) + " ms"; };
        slider.valueFromTextFunction = [] (const juce::String& t)
        {
            const auto x = t.trim().toLowerCase();
            const double v = x.getDoubleValue();
            return x.endsWith ("m") && ! x.endsWith ("ms") ? v / kSoundMs : v;
        };
        slider.setTooltip (U ("El retard, en ms (s'hi pot escriure en metres: \"3.4 m\"). Doble clic: 0"));
        refresh();
    }
};
// Els metres i les mostres del DELAY
struct DelayInfo : public juce::Label, public Bound
{
    DelayInfo (Session& s, IdFn i) : ses (s), id (std::move (i))
    {
        setFont (m32ui::font (11.0f));
        setColour (juce::Label::textColourId, m32ui::dimText);
        setJustificationType (juce::Justification::centred);
        refresh();
    }
    void refresh() override
    {
        const double ms = ses.model.getNum (id(), "dly/ms", 0);
        const double fs = ses.engine.sampleRate();
        setText (juce::String (ms * kSoundMs, 2) + " m  ·  " + juce::String ((int) std::lround (ms * 0.001 * fs)) + U (" mostres"), juce::dontSendNotification);
    }
    Session& ses; IdFn id;
};

// Botó petit amb una icona: copiar (dos fulls) o enganxar (un porta-retalls)
struct IconButton : public juce::Button
{
    enum Icon { Copy, Paste };
    IconButton (Icon i, juce::Colour c) : juce::Button ({}), icon (i), col (c) {}
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        if (over || down) { g.setColour (col.withAlpha (down ? 0.35f : 0.2f)); g.fillRoundedRectangle (r, 3.0f); }
        const auto c = isEnabled() ? (over ? col.brighter (0.3f) : col) : dimText.withAlpha (0.4f);
        const auto a = r.withSizeKeepingCentre (12.0f, 13.0f);
        g.setColour (c);
        if (icon == Copy)
        {
            g.drawRoundedRectangle (a.getX(), a.getY(), 8.0f, 9.0f, 1.5f, 1.2f);                       // el full de darrere
            const juce::Rectangle<float> front (a.getX() + 4.0f, a.getY() + 4.0f, 8.0f, 9.0f);
            g.setColour (panel); g.fillRoundedRectangle (front, 1.5f);
            g.setColour (c); g.drawRoundedRectangle (front, 1.5f, 1.2f);
        }
        else
        {
            g.drawRoundedRectangle (a.getX() + 0.5f, a.getY() + 2.0f, 11.0f, 11.0f, 1.5f, 1.2f);       // el porta-retalls
            g.fillRoundedRectangle (a.getX() + 3.5f, a.getY(), 5.0f, 3.5f, 1.0f);                     // la pinça
            g.drawLine (a.getX() + 3.0f, a.getY() + 7.0f, a.getX() + 9.0f, a.getY() + 7.0f, 1.0f);
            g.drawLine (a.getX() + 3.0f, a.getY() + 9.5f, a.getX() + 9.0f, a.getY() + 9.5f, 1.0f);
        }
    }
    Icon icon; juce::Colour col;
};

// El porta-retalls d'una secció (GATE, EQ, COMP): al del Mac, en JSON, perquè serveixi entre escenes i sessions
//   { "type": "consolelab.mixer.section", "section": "dyn", "from": "Caixa", "data": { ...la secció... } }
void copySectionToClipboard (const mixer::Model& m, int id, const std::string& key)
{
    wing::JValue v; v.type = wing::JValue::Object;
    v.make ("type")->setString ("consolelab.mixer.section");
    v.make ("section")->setString (key);
    v.make ("from")->setString (m.name (id));
    *v.make ("data") = m.copySection (id, key);
    juce::SystemClipboard::copyTextToClipboard (S (wing::serialize (v)));
}
// La secció "key" del porta-retalls (false si n'hi ha cap). També la treu d'una tira copiada sencera.
bool sectionFromClipboard (const std::string& key, wing::JValue& data, std::string& from)
{
    const std::string t = juce::SystemClipboard::getTextFromClipboard().toStdString();
    if (t.find ("consolelab.mixer.") == std::string::npos) return false;
    wing::JValue v;
    wing::Parser p (t);
    if (! p.parse (v)) return false;
    const std::string type = mixer::Model::text (&v, "type");
    const wing::JValue* d = nullptr;
    if (type == "consolelab.mixer.section" && mixer::Model::text (&v, "section") == key) d = v.child ("data");
    else if (type == "consolelab.mixer.strip") if (const auto* st = v.child ("data")) d = st->child (key);
    if (d == nullptr || d->type != wing::JValue::Object) return false;
    data = *d; from = mixer::Model::text (&v, "from");
    return true;
}

// ---- Copiar i enganxar una tira sencera -------------------------------------------------------------------
// Al porta-retalls del Mac, en JSON (serveix entre escenes i sessions); els plugins, amb el seu estat:
//   { "type": "consolelab.mixer.strip", "from": "Caixa", "id": 3, "data": { ...la tira... } }
void copyStripToClipboard (Session& ses, int id)
{
    if (ses.model.strip (id) == nullptr) return;
    ses.rack->captureStates (ses.model, id);
    wing::JValue v; v.type = wing::JValue::Object;
    v.make ("type")->setString ("consolelab.mixer.strip");
    v.make ("from")->setString (ses.model.name (id));
    v.make ("id")->setNumber (id);
    ses.copyToken = juce::Uuid().toString().toStdString();
    v.make ("token")->setString (ses.copyToken);            // (per saber si és d'aquesta escena)
    *v.make ("data") = ses.model.copyStrip (id);
    juce::SystemClipboard::copyTextToClipboard (S (wing::serialize (v)));
}
// srcId: la tira d'on s'ha copiat, si és d'aquesta escena (-1: d'una altra o d'una altra sessió)
bool stripFromClipboard (const Session& ses, wing::JValue& data, std::string& from, int& srcId)
{
    const std::string t = juce::SystemClipboard::getTextFromClipboard().toStdString();
    if (t.find ("consolelab.mixer.strip") == std::string::npos) return false;
    wing::JValue v;
    wing::Parser p (t);
    if (! p.parse (v) || mixer::Model::text (&v, "type") != "consolelab.mixer.strip") return false;
    const wing::JValue* d = v.child ("data");
    if (d == nullptr || d->type != wing::JValue::Object) return false;
    data = *d; from = mixer::Model::text (&v, "from");
    const std::string tok = mixer::Model::text (&v, "token");
    srcId = ! tok.empty() && tok == ses.copyToken ? (int) mixer::Model::num (&v, "id", -1) : -1;
    return true;
}

// Enganxar una tira: quins mòduls (un, uns quants o tots) i a quines tires
class PasteStripDialog : public juce::Component
{
public:
    PasteStripDialog (Session& s, wing::JValue d, const std::string& fromName, int src) : ses (s), data (std::move (d)), srcId (src)
    {
        using M = mixer::Model;
        const struct { unsigned bit; const char* name; const char* tip; juce::Colour col; } mods[] = {
            { M::ModInput,   "ENTRADA",    "Trim, fase i filtres LC / HC (l'entrada física i mono / estèreo es queden)", m32ui::input },
            { M::ModGate,    "GATE",       "El model, l'ON i tots els valors", m32ui::gate },
            { M::ModEq,      "EQ",         "L'ON i les bandes", m32ui::eq },
            { M::ModDyn,     "DINÀMICA",   "El model, l'ON i tots els valors", m32ui::dyn },
            { M::ModInserts, "INSERTS",    "Els plugins i els efectes, amb els seus paràmetres (substitueixen els que hi hagi)", juce::Colour (0xff9b7be0) },
            { M::ModDelay,   "DELAY",      "El DELAY: l'ON i el temps", delayCol },
            { M::ModSends,   "ENVIAMENTS", "Els enviaments, amb nivell, pan i presa (substitueixen els que hi hagi; els que farien un bucle, no)", busCol },
            { M::ModFader,   "FADER",      "El fader", wingAccent },
            { M::ModPan,     "PAN",        "El pan", wingAccent },
            { M::ModMute,    "MUTE",       "El mute", wingAccent },
            { M::ModName,    "NOM I COLOR", "El nom i el color de la tira", mainCol },
        };
        unsigned last = (unsigned) ses.settings->getIntValue ("pasteStripModules", (int) (M::ModAll & ~M::ModName));
        if (last < 256u && (last & M::ModFader)) last |= M::ModPan | M::ModMute;     // (abans, el FADER era fader, pan i mute)
        for (const auto& m : mods)
        {
            auto b = std::make_unique<juce::TextButton> (U (m.name));
            styleToggle (*b, m.col);
            b->setTooltip (U (m.tip));
            b->setToggleState ((last & m.bit) != 0, juce::dontSendNotification);
            b->onClick = [this] { update(); };
            bits.push_back (m.bit);
            addAndMakeVisible (*b);
            toggles.push_back (std::move (b));
        }
        allBtn.setButtonText ("TOT");
        allBtn.onClick = [this] { for (auto& b : toggles) b->setToggleState (true, juce::dontSendNotification); update(); };
        noneBtn.setButtonText ("CAP");
        noneBtn.onClick = [this] { for (auto& b : toggles) b->setToggleState (false, juce::dontSendNotification); update(); };
        addAndMakeVisible (allBtn);
        addAndMakeVisible (noneBtn);

        title.setText (U ("Enganxa de ") + S (fromName), juce::dontSendNotification);
        title.setFont (font (15.0f, true));
        addAndMakeVisible (title);
        what.setText (U ("Què hi enganxes:"), juce::dontSendNotification);
        where.setText (U ("A on:"), juce::dontSendNotification);
        for (auto* l : { &what, &where }) { l->setFont (font (12.0f)); l->setColour (juce::Label::textColourId, dimText); addAndMakeVisible (*l); }

        // a on: la tira oberta, els grups i una tira qualsevol
        const auto ids = ses.model.stripIds();
        std::vector<int> chans, buses;
        for (int id : ids) { if (ses.model.kind (id) == Kind::Channel) chans.push_back (id); if (ses.model.kind (id) == Kind::Bus) buses.push_back (id); }
        auto addTarget = [this] (const juce::String& name, std::vector<int> to, bool group)
        {
            if (to.empty()) return;
            targets.push_back ({ std::move (to), group });
            targetBox.addItem (name, (int) targets.size());
        };
        if (ses.model.strip (ses.selected) != nullptr) addTarget (U ("La tira oberta: ") + S (ses.model.name (ses.selected)), { ses.selected }, false);
        addTarget (U ("Tots els canals (") + juce::String ((int) chans.size()) + ")", chans, true);
        addTarget (U ("Tots els busos (") + juce::String ((int) buses.size()) + ")", buses, true);
        addTarget (U ("Totes les tires (") + juce::String ((int) ids.size()) + ")", ids, true);
        targetBox.addSeparator();
        for (int id : ids) addTarget (kindName (ses.model.kind (id)) + "  " + S (ses.model.name (id)), { id }, false);
        targetBox.setSelectedItemIndex (0, juce::dontSendNotification);
        targetBox.onChange = [this] { update(); };
        addAndMakeVisible (targetBox);

        note.setFont (font (11.0f));
        note.setColour (juce::Label::textColourId, dimText);
        note.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (note);
        okBtn.onClick = [this] { paste(); };
        cancelBtn.setButtonText (U ("Cancel·la"));
        cancelBtn.onClick = [this] { close(); };
        addAndMakeVisible (okBtn);
        addAndMakeVisible (cancelBtn);
        update();
        setSize (560, 270);
    }

    void paint (juce::Graphics& g) override { g.fillAll (panel); }
    void resized() override
    {
        auto r = getLocalBounds().reduced (14, 12);
        title.setBounds (r.removeFromTop (24));
        r.removeFromTop (6);
        auto h = r.removeFromTop (22);
        noneBtn.setBounds (h.removeFromRight (54).reduced (0, 1));
        h.removeFromRight (6);
        allBtn.setBounds (h.removeFromRight (54).reduced (0, 1));
        what.setBounds (h);
        r.removeFromTop (6);
        for (int row = 0; row < 2; ++row)
        {
            auto line = r.removeFromTop (30);
            const int w = (line.getWidth() - 5 * 6) / 6;
            for (int c = 0; c < 6 && row * 6 + c < (int) toggles.size(); ++c) { toggles[(size_t) (row * 6 + c)]->setBounds (line.removeFromLeft (w)); line.removeFromLeft (6); }
            r.removeFromTop (6);
        }
        r.removeFromTop (8);
        auto t = r.removeFromTop (26);
        where.setBounds (t.removeFromLeft (50));
        targetBox.setBounds (t);
        r.removeFromTop (8);
        auto b = r.removeFromBottom (30);
        cancelBtn.setBounds (b.removeFromRight (110));
        b.removeFromRight (8);
        okBtn.setBounds (b.removeFromRight (180));
        note.setBounds (r);
    }

private:
    unsigned chosen() const
    {
        unsigned m = 0;
        for (size_t k = 0; k < toggles.size(); ++k) if (toggles[k]->getToggleState()) m |= bits[k];
        return m;
    }
    std::vector<int> to() const
    {
        const int k = targetBox.getSelectedId() - 1;
        if (k < 0 || k >= (int) targets.size()) return {};
        auto list = targets[(size_t) k].ids;
        // a un grup: la tira d'on s'ha copiat (si és d'aquesta escena) ja és com és
        if (targets[(size_t) k].group && srcId >= 0)
            list.erase (std::remove (list.begin(), list.end(), srcId), list.end());
        return list;
    }
    void update()
    {
        const auto n = to().size();
        const unsigned m = chosen();
        okBtn.setButtonText (n == 1 ? U ("Enganxa") : U ("Enganxa a ") + juce::String ((int) n) + U (" tires"));
        okBtn.setEnabled (m != 0 && n > 0);
        juce::String t;
        if (m & mixer::Model::ModInserts) t << U ("Els plugins i els efectes substitueixen els de la tira (s'obren de nou, amb els mateixos paràmetres). ");
        if (m & mixer::Model::ModSends) t << U ("Els enviaments que farien un bucle no s'enganxen. ");
        t << U ("No es pot desfer.");
        note.setText (t, juce::dontSendNotification);
    }
    void paste()
    {
        const unsigned m = chosen();
        const auto list = to();
        if (m == 0 || list.empty()) return;
        ses.settings->setValue ("pasteStripModules", (int) m);
        for (int id : list) ses.model.pasteStrip (id, data, m, [] { return juce::Uuid().toString().toStdString(); });
        ses.changed();
        close();
    }
    void close() { if (auto* dw = findParentComponentOfClass<juce::DialogWindow>()) dw->exitModalState (0); }

    struct Target { std::vector<int> ids; bool group; };
    Session& ses;
    wing::JValue data;
    int srcId;
    std::vector<std::unique_ptr<juce::TextButton>> toggles;
    std::vector<unsigned> bits;
    std::vector<Target> targets;
    juce::TextButton allBtn, noneBtn, okBtn, cancelBtn;
    juce::Label title, what, where, note;
    juce::ComboBox targetBox;
};

// Obre el diàleg d'enganxar (si al porta-retalls hi ha una tira; si no, ho diu)
void pasteStripDialog (Session& ses)
{
    wing::JValue data; std::string from; int src = -1;
    if (! stripFromClipboard (ses, data, from, src))
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, U ("Enganxa una tira"),
                                                U ("No hi ha cap tira copiada. Copia-la primer: COPIA a la pàgina CANAL, o Canal → Copia la tira oberta (⇧⌘C)."));
        return;
    }
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (new PasteStripDialog (ses, std::move (data), from, src));
    o.dialogTitle = U ("Enganxa una tira");
    o.dialogBackgroundColour = m32ui::panel;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.launchAsync();
}

// SOLO d'una tira (no és de l'escena: Model::setSolo)
struct SoloButton : public juce::TextButton, public Bound
{
    SoloButton (Session& s, IdFn i) : juce::TextButton ("SOLO"), ses (s), id (std::move (i))
    {
        styleToggle (*this, soloCol);
        setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        onClick = [this] { ses.model.setSolo (id(), getToggleState()); ses.changed(); };
        refresh();
    }
    void refresh() override { setToggleState (ses.model.solo (id()), juce::dontSendNotification); }
    Session& ses; IdFn id;
};

// Desplegable: opcions de text ("A|B|C") o números (values), amb un títol petit a dalt (si n'hi ha)
struct MChoice : public juce::Component, public Bound
{
    MChoice (Session& s, IdFn i, std::string p, const juce::String& title, juce::StringArray opts, std::vector<double> values = {}, juce::StringArray shown = {})
        : ses (s), id (std::move (i)), path (std::move (p)), options (std::move (opts)), nums (std::move (values))
    {
        caption.setText (title, juce::dontSendNotification);
        caption.setFont (font (11.0f, true)); caption.setColour (juce::Label::textColourId, dimText);
        caption.setJustificationType (juce::Justification::centred);
        if (title.isNotEmpty()) addAndMakeVisible (caption);
        const auto& labels = shown.isEmpty() ? options : shown;
        for (int k = 0; k < labels.size(); ++k) box.addItem (labels[k], k + 1);
        box.onChange = [this]
        {
            if (updating) return;
            const int k = box.getSelectedId() - 1;
            if (k < 0) return;
            if (! nums.empty()) ses.model.setNum (id(), path, nums[(size_t) k]);
            else ses.model.setText (id(), path, options[k].toStdString());
            ses.changed();
        };
        addAndMakeVisible (box);
        refresh();
    }
    void refresh() override
    {
        if (box.isPopupActive()) return;
        updating = true;
        int sel = 0;
        if (! nums.empty())
        {
            const double v = ses.model.getNum (id(), path, -1e9);
            for (size_t k = 0; k < nums.size(); ++k) if (std::abs (nums[k] - v) < 1e-6) sel = (int) k + 1;
        }
        else sel = options.indexOf (S (ses.model.getText (id(), path))) + 1;
        box.setSelectedId (sel, juce::dontSendNotification);
        updating = false;
    }
    void resized() override
    {
        auto r = getLocalBounds();
        if (caption.isVisible()) caption.setBounds (r.removeFromTop (13));
        box.setBounds (r.withSizeKeepingCentre (r.getWidth(), std::min (24, r.getHeight())));
    }
    Session& ses; IdFn id; std::string path;
    juce::StringArray options; std::vector<double> nums;
    juce::Label caption; juce::ComboBox box; bool updating = false;
};

// Barra de nivell (fader de la WING, -oo a +10 dB): l'envio a una tira
struct MLevel : public juce::Slider, public Bound
{
    MLevel (Session& s, IdFn i, std::string p, juce::Colour c) : ses (s), id (std::move (i)), path (std::move (p))
    {
        setSliderStyle (juce::Slider::LinearBar);
        setTextBoxStyle (juce::Slider::TextBoxBelow, true, 60, 18);
        setRange (0.0, 1.0, 0.0);
        setDoubleClickReturnValue (true, 0.75);
        setColour (juce::Slider::trackColourId, c.withAlpha (0.55f));
        textFromValueFunction = [] (double v) { return dbText (posToDb (v)); };
        onValueChange = [this] { if (! updating) { ses.model.setNum (id(), path, posToDb (getValue())); ses.changed(); } };
        refresh();
    }
    void refresh() override
    {
        if (isMouseButtonDown()) return;
        updating = true;
        setValue (dbToPos (ses.model.getNum (id(), path, -144)), juce::dontSendNotification);
        updating = false;
    }
    Session& ses; IdFn id; std::string path; bool updating = false;
};

// ============================================================================================================
// Pàgina: es refà quan canvia l'estructura (sync) i es mou amb els mesuradors (tick)
// ============================================================================================================
class Page : public juce::Component
{
public:
    explicit Page (Session& s) : ses (s) { setOpaque (true); }
    virtual void sync() = 0;
    virtual void tick() {}
    std::function<void (int)> openStrip;              // (TIRES -> TIRA)
    Session& ses;
};

// ---- El color d'una tira (el que tria l'usuari: la tira queda tenyida, translúcida) -------------------------
// Els vius, i cada un matisat (més suau: menys saturat i una mica més fosc). FORT (colorStrong): el tenyit es veu més.
struct StripColour { const char* name; juce::uint32 argb; };
const std::vector<StripColour>& stripColours()
{
    static const std::vector<StripColour> c = {
        { "Vermell", 0xffe0412b }, { "Taronja", 0xffe8862a }, { "Groc", 0xffe8c547 }, { "Llima", 0xffa6d43a },
        { "Verd", 0xff3fbf6a }, { "Turquesa", 0xff3fbfb0 }, { "Cel", 0xff4fb3e8 }, { "Blau", 0xff3f6fe0 },
        { "Lila", 0xff8f6bd8 }, { "Rosa", 0xffe060b0 }, { "Marró", 0xffa0704a }, { "Gris", 0xffb0b4ba } };
    return c;
}
juce::Colour softColour (juce::Colour c) { return c.withMultipliedSaturation (0.5f).withMultipliedBrightness (0.88f); }
// Quant es veu el tenyit: el cos de la tira i la franja del nom (FORT: més)
struct Tint { float body, head; };
Tint stripTint (const mixer::Model& m, int id) { return m.colourStrong (id) ? Tint { 0.36f, 0.58f } : Tint { 0.16f, 0.28f }; }
// El color triat (transparent: cap)
juce::Colour stripColour (const mixer::Model& m, int id)
{
    const std::string c = m.colour (id);
    return c.empty() ? juce::Colours::transparentBlack : juce::Colour::fromString ("ff" + juce::String (c));
}
// El menú per triar-lo (sobre target)
void colourMenu (Session& ses, int id, juce::Component* target)
{
    juce::PopupMenu m;
    m.addSectionHeader (U ("Color de ") + S (ses.model.name (id)));
    const auto& cs = stripColours();
    const std::string now = ses.model.colour (id);
    auto hex = [] (juce::Colour c) { return c.toDisplayString (false).toStdString(); };
    for (int soft = 0; soft < 2; ++soft)
    {
        juce::PopupMenu sub;
        for (size_t k = 0; k < cs.size(); ++k)
        {
            const juce::Colour c = soft ? softColour (juce::Colour (cs[k].argb)) : juce::Colour (cs[k].argb);
            m.addColouredItem (soft * 20 + (int) k + 1, U (cs[k].name) + (soft ? U (" matisat") : juce::String()), c, true, now == hex (c));
        }
        if (soft == 0) m.addSeparator();
    }
    m.addSeparator();
    m.addItem (50, U ("FORT (el color es veu més)"), ! now.empty(), ses.model.colourStrong (id));
    m.addItem (100, U ("Sense color"), ! now.empty());
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target), [&ses, id, hex] (int r)
    {
        if (r <= 0 || ses.model.strip (id) == nullptr) return;
        const auto& cs2 = stripColours();
        if (r == 50) ses.model.setColourStrong (id, ! ses.model.colourStrong (id));
        else if (r == 100) ses.model.setColour (id, std::string());
        else
        {
            const juce::Colour c (cs2[(size_t) (r - 1) % 20].argb);
            ses.model.setColour (id, hex (r > 20 ? softColour (c) : c));
        }
        ses.changed();
    });
}

// ============================================================================================================
// GANGS (Model, "gangs"): tires que es mouen juntes. El diàleg (Canal -> Gangs..., o GANG a la pàgina CANAL): cada
// gang, el nom, el color, l'ON, què lliga i quines tires. Els canvis es fan de seguida (es poden desfer).
// ============================================================================================================
juce::Colour gangColour (const mixer::Model& m, int g)
{
    const std::string c = m.gangColour (g);
    return c.size() == 6 ? juce::Colour::fromString ("ff" + juce::String (c)) : wingAccent;
}
// Un gang nou (amb el següent color de la paleta): torna la posició
int newGang (Session& ses)
{
    const auto& cs = stripColours();
    const int n = ses.model.gangCount();
    static constexpr int order[] = { 6, 8, 1, 4, 9, 2, 5, 0, 7, 3, 10, 11 };        // (Cel, Lila, Taronja, Verd...: ben diferents)
    const juce::Colour c (cs[(size_t) order[n % 12] % cs.size()].argb);
    using M = mixer::Model;
    return ses.model.addGang ("GANG " + std::to_string (n + 1), c.toDisplayString (false).toStdString(), M::ModFader | M::ModMute);
}

class GangsDialog : public juce::Component
{
public:
    GangsDialog (Session& s, int g) : ses (s), sel (g)
    {
        using M = mixer::Model;
        const struct { unsigned bit; const char* name; const char* tip; juce::Colour col; } mods[] = {
            { M::ModInput,   "ENTRADA",    "Trim, fase i filtres LC / HC", m32ui::input },
            { M::ModGate,    "GATE",       "L'ON, el model i els valors (a les tires amb el mateix model)", m32ui::gate },
            { M::ModEq,      "EQ",         "L'ON i les bandes (les que tinguin totes: la banda 1 amb la banda 1...)", m32ui::eq },
            { M::ModDyn,     "DINÀMICA",   "L'ON, el model i els valors (a les tires amb el mateix model)", m32ui::dyn },
            { M::ModInserts, "INSERTS",    "L'ON, el MIX i els valors dels efectes (a les tires amb el mateix efecte o plugin a la mateixa posició)", juce::Colour (0xff9b7be0) },
            { M::ModDelay,   "DELAY",      "L'ON i el temps", delayCol },
            { M::ModSends,   "ENVIAMENTS", "Nivell, pan, ON i presa dels envios al mateix destí", busCol },
            { M::ModFader,   "FADER",      "El fader (en relatiu, com si estiguessin enganxats)", wingAccent },
            { M::ModPan,     "PAN",        "El pan (en relatiu)", wingAccent },
            { M::ModMute,    "MUTE",       "El mute", wingAccent },
        };
        for (const auto& m : mods)
        {
            auto b = std::make_unique<juce::TextButton> (U (m.name));
            styleToggle (*b, m.col);
            b->setTooltip (U (m.tip));
            b->onClick = [this] { if (has()) { ses.model.setGangMods (sel, chosen()); ses.changed(); refreshState(); } };
            bits.push_back (m.bit);
            addAndMakeVisible (*b);
            modBtns.push_back (std::move (b));
        }
        allBtn.setButtonText ("TOT");
        allBtn.onClick = [this] { if (has()) { ses.model.setGangMods (sel, M::kGangMods); ses.changed(); refreshState(); } };
        noneBtn.setButtonText ("CAP");
        noneBtn.onClick = [this] { if (has()) { ses.model.setGangMods (sel, 0); ses.changed(); refreshState(); } };

        title.setText ("GANGS", juce::dontSendNotification);
        title.setFont (font (15.0f, true));
        what.setText (U ("Què lliga:"), juce::dontSendNotification);
        which.setText (U ("Tires (clic: hi entra o en surt; una tira només pot ser d'un gang):"), juce::dontSendNotification);
        for (auto* l : { &what, &which }) { l->setFont (font (12.0f)); l->setColour (juce::Label::textColourId, dimText); }
        note.setText (U ("Quan toques una tira del gang, les altres fan el mateix moviment: els valors continus en relatiu (el fader, "
                         "en recorregut de fader: es mantenen les diferències), els botons i les opcions iguals. Les escenes no toquen els gangs."),
                      juce::dontSendNotification);
        note.setFont (font (11.0f));
        note.setColour (juce::Label::textColourId, dimText);
        note.setJustificationType (juce::Justification::topLeft);
        for (auto* c : std::initializer_list<juce::Component*> { &allBtn, &noneBtn, &title, &what, &which, &note, &addBtn, &delBtn, &nameEd, &colourBtn, &onBtn, &closeBtn, &view })
            addAndMakeVisible (*c);

        addBtn.setButtonText (U ("+ GANG NOU"));
        addBtn.onClick = [this] { sel = newGang (ses); ses.changed(); build(); };
        delBtn.setButtonText (U ("ESBORRA"));
        delBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff5a2420));
        delBtn.setTooltip (U ("Esborra aquest gang (les tires es queden com són)"));
        delBtn.onClick = [this] { if (has()) { ses.model.removeGang (sel); sel = std::min (sel, ses.model.gangCount() - 1); ses.changed(); build(); } };
        nameEd.setTextToShowWhenEmpty (U ("nom del gang"), dimText);
        nameEd.onTextChange = [this] { if (has()) { ses.model.setGangName (sel, nameEd.getText().toStdString()); ses.changed(); buildList(); } };
        colourBtn.setButtonText ("COLOR");
        colourBtn.onClick = [this] { colourMenu(); };
        onBtn.setButtonText ("ON");
        styleToggle (onBtn, wingAccent);
        onBtn.setTooltip (U ("Apagat, cada tira es mou sola (el gang es queda com és)"));
        onBtn.onClick = [this] { if (has()) { ses.model.setGangOn (sel, onBtn.getToggleState()); ses.changed(); buildList(); } };
        closeBtn.setButtonText ("Tanca");
        closeBtn.onClick = [this] { if (auto* dw = findParentComponentOfClass<juce::DialogWindow>()) dw->exitModalState (0); };

        // les tires, en l'ordre de CANALS -> TOTS
        for (int id : ses.model.allOrder())
        {
            auto b = std::make_unique<juce::TextButton> (S (ses.model.name (id)));
            b->onClick = [this, id]
            {
                if (! has()) return;
                auto list = ses.model.gangStrips (sel);
                const auto it = std::find (list.begin(), list.end(), id);
                if (it != list.end()) list.erase (it); else list.push_back (id);
                ses.model.setGangStrips (sel, list);
                ses.changed();
                refreshState();
            };
            grid.addAndMakeVisible (*b);
            stripIds.push_back (id);
            stripBtns.push_back (std::move (b));
        }
        view.setViewedComponent (&grid, false);
        view.setScrollBarsShown (true, false);
        if (ses.model.gangCount() == 0) { sel = newGang (ses); ses.changed(); }      // (sense cap: en fa un, per començar)
        build();
        setSize (800, 560);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (panel);
        g.setColour (juce::Colours::white.withAlpha (0.08f));
        g.fillRect (listArea.getRight() + 10, listArea.getY(), 1, listArea.getHeight());
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (14, 12);
        title.setBounds (r.removeFromTop (24));
        r.removeFromTop (6);
        auto bottom = r.removeFromBottom (30);
        closeBtn.setBounds (bottom.removeFromRight (110));
        r.removeFromBottom (8);
        note.setBounds (r.removeFromBottom (32));
        r.removeFromBottom (6);
        // a l'esquerra, els gangs
        listArea = r.removeFromLeft (170);
        {
            auto l = listArea;
            delBtn.setBounds (l.removeFromBottom (26));
            l.removeFromBottom (6);
            addBtn.setBounds (l.removeFromBottom (26));
            l.removeFromBottom (8);
            for (auto& b : gangBtns) { b->setBounds (l.removeFromTop (28)); l.removeFromTop (4); }
        }
        r.removeFromLeft (21);
        auto top = r.removeFromTop (28);
        nameEd.setBounds (top.removeFromLeft (240).reduced (0, 2));
        top.removeFromLeft (8);
        colourBtn.setBounds (top.removeFromLeft (80).reduced (0, 1));
        top.removeFromLeft (8);
        onBtn.setBounds (top.removeFromLeft (60).reduced (0, 1));
        r.removeFromTop (10);
        auto h = r.removeFromTop (22);
        noneBtn.setBounds (h.removeFromRight (54).reduced (0, 1));
        h.removeFromRight (6);
        allBtn.setBounds (h.removeFromRight (54).reduced (0, 1));
        what.setBounds (h);
        r.removeFromTop (6);
        for (int row = 0; row < 2; ++row)
        {
            auto line = r.removeFromTop (30);
            const int w = (line.getWidth() - 4 * 6) / 5;
            for (int c = 0; c < 5 && row * 5 + c < (int) modBtns.size(); ++c) { modBtns[(size_t) (row * 5 + c)]->setBounds (line.removeFromLeft (w)); line.removeFromLeft (6); }
            r.removeFromTop (6);
        }
        r.removeFromTop (6);
        which.setBounds (r.removeFromTop (20));
        r.removeFromTop (4);
        view.setBounds (r);
        const int cols = 7, gap = 5, bw = (r.getWidth() - 14 - (cols - 1) * gap) / cols, bh = 26;
        for (size_t k = 0; k < stripBtns.size(); ++k)
            stripBtns[k]->setBounds ((int) (k % cols) * (bw + gap), (int) (k / cols) * (bh + gap), bw, bh);
        grid.setSize (r.getWidth() - 14, (int) ((stripBtns.size() + cols - 1) / cols) * (bh + gap));
    }

private:
    bool has() const { return sel >= 0 && sel < ses.model.gangCount(); }
    unsigned chosen() const
    {
        unsigned m = 0;
        for (size_t k = 0; k < modBtns.size(); ++k) if (modBtns[k]->getToggleState()) m |= bits[k];
        return m;
    }
    void build() { buildList(); refreshState(); }
    // la llista de l'esquerra: un botó per gang (el color, el nom i quantes tires)
    void buildList()
    {
        gangBtns.clear();
        for (int g = 0; g < ses.model.gangCount(); ++g)
        {
            const auto c = gangColour (ses.model, g);
            const bool on = ses.model.gangOn (g);
            auto b = std::make_unique<juce::TextButton> (S (ses.model.gangName (g)) + "  (" + juce::String ((int) ses.model.gangStrips (g).size()) + ")"
                                                         + (on ? juce::String() : U ("  OFF")));
            b->setColour (juce::TextButton::buttonColourId, c.withAlpha (g == sel ? 0.85f : on ? 0.3f : 0.12f));
            b->setColour (juce::TextButton::textColourOffId, g == sel ? juce::Colours::black : text);
            b->onClick = [this, g] { sel = g; build(); };
            addAndMakeVisible (*b);
            gangBtns.push_back (std::move (b));
        }
        resized();
        repaint();
    }
    void refreshState()
    {
        const bool h = has();
        for (auto* c : std::initializer_list<juce::Component*> { &nameEd, &colourBtn, &onBtn, &allBtn, &noneBtn, &delBtn, &view })
            c->setEnabled (h);
        for (auto& b : modBtns) b->setEnabled (h);
        if (! h) return;
        if (! nameEd.hasKeyboardFocus (true)) nameEd.setText (S (ses.model.gangName (sel)), false);
        const auto gc = gangColour (ses.model, sel);
        colourBtn.setColour (juce::TextButton::buttonColourId, gc.withAlpha (0.8f));
        onBtn.setToggleState (ses.model.gangOn (sel), juce::dontSendNotification);
        const unsigned m = ses.model.gangMods (sel);
        for (size_t k = 0; k < modBtns.size(); ++k) modBtns[k]->setToggleState ((m & bits[k]) != 0, juce::dontSendNotification);
        for (size_t k = 0; k < stripBtns.size(); ++k)
        {
            const int id = stripIds[k], g = ses.model.gangOf (id);
            auto& b = *stripBtns[k];
            const auto kc = kindColour (ses.model.kind (id));
            if (g == sel)
            {
                b.setColour (juce::TextButton::buttonColourId, gc.withAlpha (0.85f));
                b.setColour (juce::TextButton::textColourOffId, juce::Colours::black);
                b.setTooltip (kindName (ses.model.kind (id)) + U (": és d'aquest gang (clic: en surt)"));
            }
            else
            {
                b.setColour (juce::TextButton::buttonColourId, g >= 0 ? gangColour (ses.model, g).withAlpha (0.22f) : panel.brighter (0.12f));
                b.setColour (juce::TextButton::textColourOffId, g >= 0 ? dimText : kc.brighter (0.3f));
                b.setTooltip (kindName (ses.model.kind (id)) + (g >= 0 ? U (": és de ") + S (ses.model.gangName (g)) + U (" (clic: passa a aquest)")
                                                                     : U (": clic per afegir-la al gang")));
            }
        }
        buildListLabelsOnly();
    }
    // (el nombre de tires de cada gang, sense refer els botons)
    void buildListLabelsOnly()
    {
        for (int g = 0; g < (int) gangBtns.size() && g < ses.model.gangCount(); ++g)
            gangBtns[(size_t) g]->setButtonText (S (ses.model.gangName (g)) + "  (" + juce::String ((int) ses.model.gangStrips (g).size()) + ")"
                                                 + (ses.model.gangOn (g) ? juce::String() : U ("  OFF")));
    }
    void colourMenu()
    {
        if (! has()) return;
        juce::PopupMenu m;
        const auto& cs = stripColours();
        for (int soft = 0; soft < 2; ++soft)
        {
            for (size_t k = 0; k < cs.size(); ++k)
            {
                const juce::Colour c = soft ? softColour (juce::Colour (cs[k].argb)) : juce::Colour (cs[k].argb);
                m.addColouredItem (soft * 20 + (int) k + 1, U (cs[k].name) + (soft ? U (" matisat") : juce::String()), c);
            }
            if (soft == 0) m.addSeparator();
        }
        juce::Component::SafePointer<GangsDialog> self (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&colourBtn), [self] (int r)
        {
            if (self == nullptr || r <= 0 || ! self->has()) return;
            const juce::Colour c (stripColours()[(size_t) (r - 1) % 20].argb);
            self->ses.model.setGangColour (self->sel, (r > 20 ? softColour (c) : c).toDisplayString (false).toStdString());
            self->ses.changed();
            self->build();
        });
    }

    Session& ses;
    int sel;
    std::vector<std::unique_ptr<juce::TextButton>> modBtns, gangBtns, stripBtns;
    std::vector<unsigned> bits;
    std::vector<int> stripIds;
    juce::TextButton allBtn, noneBtn, addBtn, delBtn, colourBtn, onBtn, closeBtn;
    juce::TextEditor nameEd;
    juce::Label title, what, which, note;
    juce::Viewport view;
    juce::Component grid;
    juce::Rectangle<int> listArea;
};

void gangsDialog (Session& ses, int g = 0)
{
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (new GangsDialog (ses, g));
    o.dialogTitle = "GANGS";
    o.dialogBackgroundColour = m32ui::panel;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.launchAsync();
}
// GANG a la pàgina CANAL: a quin gang és la tira (entrar-hi, sortir-ne, un de nou) i el diàleg
void gangMenu (Session& ses, int id, juce::Component* target)
{
    juce::PopupMenu m;
    const int now = ses.model.gangOf (id);
    m.addSectionHeader (U ("Gang de ") + S (ses.model.name (id)));
    for (int g = 0; g < ses.model.gangCount(); ++g)
        m.addColouredItem (g + 1, S (ses.model.gangName (g)) + "  (" + juce::String ((int) ses.model.gangStrips (g).size()) + ")", gangColour (ses.model, g), true, g == now);
    if (ses.model.gangCount() > 0) m.addSeparator();
    m.addItem (1000, U ("Un gang nou amb aquesta tira"));
    m.addItem (1001, U ("Treu-la del gang"), now >= 0);
    m.addSeparator();
    m.addItem (1002, U ("Gangs..."));
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target), [&ses, id] (int r)
    {
        if (r <= 0 || ses.model.strip (id) == nullptr) return;
        const int now2 = ses.model.gangOf (id);
        if (r == 1002) { gangsDialog (ses, std::max (0, now2)); return; }
        if (r == 1001 && now2 >= 0)
        {
            auto list = ses.model.gangStrips (now2);
            list.erase (std::remove (list.begin(), list.end(), id), list.end());
            ses.model.setGangStrips (now2, list);
        }
        else if (r == 1000) ses.model.setGangStrips (newGang (ses), { id });
        else if (r >= 1 && r <= ses.model.gangCount() && r - 1 != now2)
        {
            auto list = ses.model.gangStrips (r - 1);
            list.push_back (id);
            ses.model.setGangStrips (r - 1, list);
        }
        ses.changed();
    });
}

// ============================================================================================================
// TIRES: totes les tires, com la pàgina CANALS de la WING
// ============================================================================================================
class StripsPage : public Page
{
public:
    // Els bancs (com a la WING): tots, o només una mena de canal
    enum Bank { All = 0, Channels, Buses, MainsMtx, NumBanks };

    explicit StripsPage (Session& s) : Page (s)
    {
        bank = juce::jlimit (0, NumBanks - 1, ses.settings->getIntValue ("mixerBank", All));
        for (int k = 0; k < NumBanks; ++k)
        {
            bankBtn[k].setColour (juce::TextButton::buttonOnColourId, wingAccent);
            bankBtn[k].onClick = [this, k] { bank = k; ses.settings->setValue ("mixerBank", k); sync(); };
            addAndMakeVisible (bankBtn[k]);
        }
        // ORDENA: només amb aquest botó encès es pot canviar l'ordre arrossegant (si no, el nom només obre el canal)
        styleToggle (orderBtn, wingAccent);
        orderBtn.setTooltip (U ("Encès: arrossega el nom d'un canal per canviar-ne l'ordre (a TOTS, on vulguis; als altres bancs, dins del seu grup)"));
        orderBtn.onClick = [this] { ordering = orderBtn.getToggleState(); updateHint(); content.repaint(); for (auto& c : strips) c->repaint(); };
        addAndMakeVisible (orderBtn);
        // PER GRUPS: TOTS torna a l'ordre per grups (només amb ORDENA, a TOTS, si se n'ha fet un de lliure)
        groupsBtn.setTooltip (U ("TOTS torna a anar per grups: canals, busos, mains, matrius"));
        groupsBtn.onClick = [this] { juce::MessageManager::callAsync ([this] { ses.model.clearAllOrder(); ses.changed(); }); };
        addChildComponent (groupsBtn);
        // l'scroll de cada banc: es recorda (també entre sessions)
        {
            const auto xs = juce::StringArray::fromTokens (ses.settings->getValue ("mixerScroll"), ",", "");
            for (int k = 0; k < NumBanks && k < xs.size(); ++k) scrollX[k] = std::max (0, xs[k].getIntValue());
        }
        view.moved = [this]
        {
            if (restoring || ! isShowing() || strips.empty()) return;
            const int x = view.getViewPositionX();
            if (x == scrollX[bank]) return;
            scrollX[bank] = x;
            ses.settings->setValue ("mixerScroll", juce::String (scrollX[0]) + "," + juce::String (scrollX[1]) + "," + juce::String (scrollX[2]) + "," + juce::String (scrollX[3]));
        };
        // SOF (Sends On Fader): tria un bus (també els subgrups) o una matriu; els faders passen a ser els seus envios
        // (el botó SOF l'encén o l'apaga amb el bus triat al desplegable; canviar el bus amb el SOF encès hi salta)
        sofBtn.setClickingTogglesState (false);
        sofBtn.setTooltip (U ("SOF (Sends On Fader): els faders de la pàgina fan els envios al bus o la matriu del desplegable. "
                              "En un subgrup, els faders queden bloquejats i només s'encén o s'apaga l'envio."));
        sofBtn.onClick = [this] { setSof (sof >= 0 ? -1 : sofChoice); };
        addAndMakeVisible (sofBtn);
        sofBox.setTextWhenNoChoicesAvailable (U ("(cap bus ni matriu)"));
        sofBox.setTooltip (U ("El bus, subgrup o matriu del SOF"));
        sofBox.onChange = [this]
        {
            if (updatingSof || sofBox.getSelectedId() <= 0) return;
            sofChoice = sofBox.getSelectedId();
            if (sof >= 0) setSof (sofChoice); else fillSofBox();
        };
        addAndMakeVisible (sofBox);
        updateHint();
        hint.setFont (font (11.0f)); hint.setColour (juce::Label::textColourId, dimText);
        hint.setJustificationType (juce::Justification::centredRight);
        addAndMakeVisible (hint);
        view.setViewedComponent (&content, false);
        view.setScrollBarsShown (false, true);
        addAndMakeVisible (view);
    }
    void paint (juce::Graphics& g) override { g.fillAll (bg); }
    void resized() override
    {
        auto r = getLocalBounds().reduced (6, 4);
        auto row = r.removeFromTop (28);
        for (int k = 0; k < NumBanks; ++k) { bankBtn[k].setBounds (row.removeFromLeft (150)); row.removeFromLeft (4); }
        row.removeFromLeft (8);
        orderBtn.setBounds (row.removeFromLeft (96));
        row.removeFromLeft (4);
        groupsBtn.setBounds (row.removeFromLeft (90));
        row.removeFromLeft (8);
        sofBtn.setBounds (row.removeFromLeft (64));
        row.removeFromLeft (4);
        sofBox.setBounds (row.removeFromLeft (190));
        row.removeFromLeft (8);
        hint.setBounds (row);
        r.removeFromTop (4);
        restoring = true;
        view.setBounds (r);
        layout();
        restoreScroll();
    }
    void visibilityChanged() override { if (isVisible()) restoreScroll(); }

    void sync() override
    {
        // els noms dels bancs, amb quants canals hi ha
        int n[NumBanks] {};
        for (int id : ses.model.stripIds()) { ++n[All]; ++n[bankOf (ses.model.kind (id))]; }
        static const char* names[NumBanks] = { "TOTS", "CANALS", "BUSOS", "MAINS · MATRIUS" };
        for (int k = 0; k < NumBanks; ++k)
        {
            bankBtn[k].setButtonText (U (names[k]) + "  (" + juce::String (n[k]) + ")");
            bankBtn[k].setToggleState (k == bank, juce::dontSendNotification);
        }
        std::string sig = std::to_string (bank) + ":";
        for (int id : visible()) sig += std::to_string (id) + ",";
        if (sig != built)
        {
            built = sig;
            strips.clear();
            content.removeAllChildren();
            restoring = true;
            for (int id : visible())
            {
                auto c = std::make_unique<Strip> (*this, id);
                content.addAndMakeVisible (*c);
                strips.push_back (std::move (c));
            }
            layout();
            restoreScroll();
        }
        groupsBtn.setVisible (bank == All && ordering && ses.model.hasAllOrder());
        // un SOF d'una tira que ja no hi és: s'apaga
        if (sof >= 0 && ses.model.strip (sof) == nullptr) sof = -1;
        fillSofBox();
        updateHint();
        for (auto& c : strips) c->refresh();
    }
    void tick() override { for (auto& c : strips) c->tick(); }
    void setBank (int b) { bank = juce::jlimit (0, NumBanks - 1, b); sync(); }
    // SOF: els faders de la pàgina són els envios a aquest bus o matriu (-1: cap)
    void setSof (int target)
    {
        sof = target;
        if (target >= 0) sofChoice = target;
        fillSofBox();
        updateHint();
        for (auto& c : strips) c->refresh();
    }
    // El desplegable del SOF: els busos (els subgrups, marcats) i les matrius (id del desplegable = id de la tira). El
    // botó SOF, encès si n'hi ha un d'actiu, del color del bus.
    void fillSofBox()
    {
        updatingSof = true;
        std::string sig;
        std::vector<int> targets;
        for (int id : ses.model.stripIds())
            if (const Kind k = ses.model.kind (id); k == Kind::Bus || k == Kind::Matrix)
            {
                targets.push_back (id);
                sig += std::to_string (id) + ses.model.name (id) + ses.model.getText (id, "mode") + ",";
            }
        if (sig != sofSig)
        {
            sofSig = sig;
            sofBox.clear (juce::dontSendNotification);
            for (int id : targets)
            {
                const Kind k = ses.model.kind (id);
                const bool sub = k == Kind::Bus && ses.model.getText (id, "mode") == "sub";
                sofBox.addItem (S (ses.model.name (id)) + (sub ? U ("  (subgrup)") : k == Kind::Matrix ? U ("  (matriu)") : juce::String()), id);
            }
        }
        if (std::find (targets.begin(), targets.end(), sofChoice) == targets.end()) sofChoice = targets.empty() ? -1 : targets.front();
        sofBox.setSelectedId (sofChoice > 0 ? sofChoice : 0, juce::dontSendNotification);
        const auto c = sofChoice > 0 ? kindColour (ses.model.kind (sofChoice)) : wingAccent;
        styleToggle (sofBtn, c);
        sofBtn.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        sofBtn.setToggleState (sof >= 0, juce::dontSendNotification);
        sofBtn.setEnabled (sofChoice > 0);
        sofBox.setColour (juce::ComboBox::backgroundColourId, sof >= 0 ? c.withAlpha (0.45f) : panel);
        updatingSof = false;
    }
    void setOrdering (bool on) { orderBtn.setToggleState (on, juce::dontSendNotification); ordering = on; updateHint(); for (auto& c : strips) c->repaint(); }
    int scrollOf (int b) const { return scrollX[b]; }
    // Un canal nou: si el banc d'ara no el mostra, el banc on surt
    void reveal (int id)
    {
        if (ses.model.strip (id) == nullptr || bank == All || bankOf (ses.model.kind (id)) == bank) return;
        bank = bankOf (ses.model.kind (id));
        ses.settings->setValue ("mixerBank", bank);
    }

private:
    static constexpr int kW = 86;
    void updateHint()
    {
        if (sof >= 0 && ! ordering)
        {
            const bool sub = ses.model.kind (sof) == Kind::Bus && ses.model.getText (sof, "mode") == "sub";
            hint.setText (sub ? U ("SOF ") + S (ses.model.name (sof)) + U (" (subgrup): el botó de sota encén o apaga l'envio; el fader és el del canal (bloquejat).")
                              : U ("SOF ") + S (ses.model.name (sof)) + U (": els faders són els envios; el botó de sota els encén, apaga o crea (a -oo). Torna a prémer SOF per acabar."),
                          juce::dontSendNotification);
            hint.setColour (juce::Label::textColourId, kindColour (ses.model.kind (sof)));
            return;
        }
        groupsBtn.setVisible (bank == All && ordering && ses.model.hasAllOrder());
        hint.setText (ordering ? (bank == All ? U ("ORDENA: arrossega el nom d'un canal on vulguis (a TOTS es poden barrejar canals i busos). Torna a prémer ORDENA per acabar.")
                                              : U ("ORDENA: arrossega el nom d'un canal on vulguis (dins del seu grup). Torna a prémer ORDENA per acabar."))
                               : U ("Clic al nom: obre el canal. Clic dret: el color. Per canviar l'ordre, encén ORDENA."), juce::dontSendNotification);
        hint.setColour (juce::Label::textColourId, ordering ? wingAccent : dimText);
    }
    static int bankOf (Kind k) { return k == Kind::Channel ? Channels : k == Kind::Bus ? Buses : MainsMtx; }
    std::vector<int> visible() const
    {
        if (bank == All) return ses.model.allOrder();                 // (TOTS: l'ordre lliure, si n'hi ha)
        std::vector<int> v;
        for (int id : ses.model.stripIds()) if (bankOf (ses.model.kind (id)) == bank) v.push_back (id);
        return v;
    }
    // Torna a l'scroll que tenia el banc (després de refer les tires o de tornar a la pàgina)
    void restoreScroll()
    {
        restoring = true;
        view.setViewPosition (scrollX[bank], 0);
        restoring = false;
    }
    void layout()
    {
        const int h = std::max (300, view.getHeight() - 10);
        int x = 0;
        for (auto& c : strips) { c->setBounds (x, 0, kW - 2, h); x += kW; }
        content.setSize (std::max (x + kW, 10), h);
    }

    // Arrossegar un canal: la línia on anirà (x dins del contingut) i deixar-lo anar
    // (a TOTS, on sigui; als altres bancs, només dins del seu grup: canals, busos, mains o matrius)
    int dropSlot (int id, float x) const
    {
        const auto v = visible();
        if (bank == All) return juce::jlimit (0, (int) v.size(), juce::roundToInt (x / (float) kW));
        const Kind kd = ses.model.kind (id);
        int a = (int) v.size(), b = 0;
        for (int i = 0; i < (int) v.size(); ++i) if (ses.model.kind (v[(size_t) i]) == kd) { a = std::min (a, i); b = i + 1; }
        return juce::jlimit (std::min (a, b), b, juce::roundToInt (x / (float) kW));
    }
    void dragTo (int id, float x) { content.marker = dropSlot (id, x); content.repaint(); }
    void dropAt (int id, float x)
    {
        content.marker = -1; content.repaint();
        const auto v = visible();
        const int k = dropSlot (id, x);
        if (bank == All)
        {
            // TOTS: l'ordre lliure (el del model, per grups, no canvia)
            const int at = (int) (std::find (v.begin(), v.end(), id) - v.begin());
            const int to = at < k ? k - 1 : k;
            if (at >= (int) v.size() || to == at) return;
            juce::MessageManager::callAsync ([this, id, to] { ses.model.moveInAll (id, to); ses.changed(); });
            return;
        }
        const int from = ses.model.indexOf (id);
        if (from < 0 || v.empty()) return;
        int pos = k < (int) v.size() ? ses.model.indexOf (v[(size_t) k]) : ses.model.indexOf (v.back()) + 1;
        if (from < pos) --pos;
        if (pos == from) return;
        juce::MessageManager::callAsync ([this, id, pos] { ses.model.moveStrip (id, pos); ses.changed(); });
    }
    struct Content : public juce::Component
    {
        int marker = -1;
        void paintOverChildren (juce::Graphics& g) override
        {
            if (marker < 0) return;
            g.setColour (wingAccent);
            g.fillRect ((float) (marker * kW) - 2.0f, 0.0f, 3.0f, (float) getHeight());
        }
    };

    class Strip : public juce::Component
    {
    public:
        Strip (StripsPage& p, int i) : page (p), ses (p.ses), id (i)
        {
            fader.setSliderStyle (juce::Slider::LinearVertical);
            fader.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
            fader.setRange (0.0, 1.0, 0.0);
            fader.setDoubleClickReturnValue (true, 0.75);
            // el fader: el del canal o, amb un SOF encès, el nivell del seu envio a aquell bus o matriu (faderPath)
            fader.onValueChange = [this] { if (! updating && ! faderPath.empty()) { ses.model.setNum (id, faderPath, posToDb (fader.getValue())); ses.changed(); repaint (dbArea); } };
            addAndMakeVisible (fader);
            pan.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            pan.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
            pan.setRange (-100.0, 100.0, 1.0);
            pan.setDoubleClickReturnValue (true, 0.0);
            pan.setColour (juce::Slider::rotarySliderFillColourId, wingAccent);
            pan.onValueChange = [this] { if (! updating) { ses.model.setNum (id, "pan", pan.getValue()); ses.changed(); } };
            addAndMakeVisible (pan);
            styleToggle (muteBtn, mute);
            muteBtn.onClick = [this] { ses.model.setFlag (id, "mute", muteBtn.getToggleState()); ses.changed(); repaint(); };
            addAndMakeVisible (muteBtn);
            addAndMakeVisible (soloBtn);
            // SOF: l'envio d'aquesta tira al bus o la matriu triats (encès / apagat; si no n'hi ha, el crea a -oo)
            sendBtn.setClickingTogglesState (false);
            sendBtn.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
            sendBtn.onClick = [this]
            {
                const int t = sofTarget;
                if (t < 0) return;
                const int k = ses.model.sendIndex (id, t);
                if (k < 0) { if (ses.model.canSend (id, t)) ses.model.addSend (id, t, -144.0f, mixer::TapPost); }   // (a -oo: el pujaràs tu)
                else ses.model.setFlag (id, ses.model.sendPath (id, t) + "/on", ! ses.model.getFlag (id, ses.model.sendPath (id, t) + "/on"));
                ses.changed();
            };
            addChildComponent (sendBtn);
        }
        void refresh()
        {
            updating = true;
            // SOF: quin valor fa el fader i què diu el botó de l'envio
            const int sof = page.sof;
            const int before = sofTarget;
            sofTarget = sof >= 0 && sof != id ? sof : -1;
            sofSub = sofTarget >= 0 && ses.model.kind (sofTarget) == Kind::Bus && ses.model.getText (sofTarget, "mode") == "sub";
            sending = sendOn = false;
            locked = false;
            if (sofTarget >= 0)
            {
                const int k = ses.model.sendIndex (id, sofTarget);
                sending = k >= 0;
                sendOn = sending && ses.model.getFlag (id, ses.model.sendPath (id, sofTarget) + "/on");
                if (sofSub) { faderPath = "fdr"; locked = true; }                    // subgrup: el fader del canal, bloquejat
                else faderPath = sending ? ses.model.sendPath (id, sofTarget) + "/lvl" : std::string();
                const auto sc = kindColour (ses.model.kind (sofTarget));
                styleToggle (sendBtn, sc);
                sendBtn.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
                sendBtn.setButtonText (S (ses.model.name (sofTarget)));
                sendBtn.setToggleState (sendOn, juce::dontSendNotification);
                const bool can = sending || ses.model.canSend (id, sofTarget);
                sendBtn.setEnabled (can);
                sendBtn.setTooltip (! can ? U ("No hi pot enviar (faria un bucle)")
                                          : ! sending ? U ("No hi envia: clic per crear l'envio (a -oo; el puges amb el fader)")
                                          : sendOn ? U ("Envio encès: clic per apagar-lo") : U ("Envio apagat: clic per encendre'l"));
            }
            else faderPath = "fdr";
            sendBtn.setVisible (sofTarget >= 0);
            fader.setEnabled (! faderPath.empty() && ! locked);
            fader.setAlpha (faderPath.empty() ? 0.35f : locked ? 0.6f : 1.0f);
            if (before != sofTarget) resized();
            if (! fader.isMouseButtonDown())
                fader.setValue (faderPath.empty() ? 0.0 : dbToPos (ses.model.getNum (id, faderPath, sofTarget >= 0 && ! locked ? -144 : 0)), juce::dontSendNotification);   // (sense envio: a baix)
            if (! pan.isMouseButtonDown()) pan.setValue (ses.model.getNum (id, "pan", 0), juce::dontSendNotification);
            muteBtn.setToggleState (ses.model.getFlag (id, "mute"), juce::dontSendNotification);
            soloBtn.refresh();
            updating = false;
            repaint();
        }
        void tick()
        {
            if (auto m = ses.engine.meters (id))
            {
                hold = std::max (takePeak (m->postL), hold * 0.85f);
                holdR = std::max (takePeak (m->postR), holdR * 0.85f);
                dynGr = std::max (takePeak (m->dynGr), dynGr * 0.85f);
                gateGr = m->gateGr.load (std::memory_order_relaxed);      // (la d'ara: segueix els temps de la porta)
            }
            // només el que ha canviat, cada zona per separat (la unió és gairebé tota la tira: l'escala del fader, el nom i
            // els botons es tornarien a pintar 30 vegades per segon, i el text és el que més costa)
            auto moved = [] (float now, float& shown, float step) { if (std::abs (now - shown) < step) return false; shown = now; return true; };
            const bool m1 = moved (hold, shownHold, 1.0e-5f), m2 = moved (holdR, shownHoldR, 1.0e-5f);
            if (m1 || m2) repaint (meterArea);
            const bool f1 = moved (gateGr, shownGateGr, 0.05f), f2 = moved (dynGr, shownDynGr, 0.05f);
            if (f1 || f2) repaint (flagArea);
        }
        void paint (juce::Graphics& g) override
        {
            const Kind k = ses.model.kind (id);
            const auto col = kindColour (k);
            const bool sel = ses.selected == id;
            g.setColour (panel);
            g.fillRoundedRectangle (getLocalBounds().toFloat(), 5.0f);
            // el color triat: tota la tira tenyida, translúcida (una mica més a dalt, al nom)
            if (const auto uc = stripColour (ses.model, id); ! uc.isTransparent())
            {
                const Tint t = stripTint (ses.model, id);
                g.setColour (uc.withAlpha (t.body));
                g.fillRoundedRectangle (getLocalBounds().toFloat(), 5.0f);
                g.setColour (uc.withAlpha (t.head));
                g.fillRoundedRectangle (getLocalBounds().toFloat().removeFromTop ((float) header.getBottom() + 2.0f), 5.0f);
            }
            if (sel) { g.setColour (col.withAlpha (0.7f)); g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 5.0f, 1.5f); }
            g.setColour (col);
            g.fillRoundedRectangle (getLocalBounds().toFloat().removeFromTop (3.0f), 1.5f);
            auto h = header;
            if (page.ordering)
            {
                // (ORDENA: la vora del color de l'ordre i una nansa per arrossegar)
                g.setColour (wingAccent.withAlpha (0.55f));
                g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 5.0f, 1.2f);
                g.setColour (wingAccent); g.setFont (font (12.0f, true));
                g.drawText (U ("⇆"), header.withHeight (16).removeFromRight (14), juce::Justification::centred);
            }
            g.setColour (text); g.setFont (font (11.0f, true));
            g.drawFittedText (S (ses.model.name (id)), h.removeFromTop (16), juce::Justification::centred, 1);
            g.setColour (col); g.setFont (font (10.0f));
            g.drawText (kindName (k) + (ses.model.stereo (id) ? " ST" : ""), h, juce::Justification::centred);
            // entrades
            g.setColour (dimText); g.setFont (font (10.0f));
            const int l = (int) ses.model.getNum (id, "in/l", -1), r = (int) ses.model.getNum (id, "in/r", -1);
            juce::String src = l < 0 ? juce::String ("-") : "IN " + juce::String (l + 1) + (ses.model.stereo (id) && r >= 0 ? "-" + juce::String (r + 1) : juce::String());
            if (const int gg = ses.model.gangOf (id); gg >= 0)
            {
                // GANG: una etiqueta amb el seu color i el nom, a la dreta de l'entrada
                auto ia = info;
                auto pill = ia.removeFromRight (ia.getWidth() / 2 + 6).reduced (2, 1).toFloat();
                const bool on = ses.model.gangOn (gg);
                g.setColour (gangColour (ses.model, gg).withAlpha (on ? 0.9f : 0.3f));
                g.fillRoundedRectangle (pill, 3.0f);
                g.setColour (on ? juce::Colours::black : dimText); g.setFont (font (9.0f, true));
                g.drawFittedText (S (ses.model.gangName (gg)), pill.toNearestInt().reduced (2, 0), juce::Justification::centred, 1, 0.7f);
                g.setColour (dimText); g.setFont (font (10.0f));
                g.drawText (src, ia, juce::Justification::centred);
            }
            else g.drawText (src, info, juce::Justification::centred);
            paintMini (g);
            drawFaderMeter (g, meterArea.toFloat(), fader, hold, holdR, true, muteBtn.getToggleState());
            if (sofTarget >= 0)
            {
                // SOF: el fader és l'envio (el color del bus o la matriu); en un subgrup, el del canal, bloquejat
                const auto sc = kindColour (ses.model.kind (sofTarget));
                const bool live = sending && sendOn;
                g.setColour (sc.withAlpha (live ? 0.16f : 0.05f));
                g.fillRect (fader.getBounds().expanded (1, 2));
                g.setColour (live ? sc : dimText); g.setFont (font (9.0f, true));
                const juce::String t = ! sending ? U ("no hi envia")
                                     : sofSub ? U ("SUBGRUP") + (sendOn ? juce::String() : U (" (OFF)"))
                                     : dbText (posToDb (fader.getValue())) + (sendOn ? juce::String() : U (" (OFF)"));
                g.drawFittedText (t, dbArea, juce::Justification::centred, 1);
                drawFaderScale (g, fader);
            }
            else
            {
                drawFaderScale (g, fader);
                g.setColour (text); g.setFont (font (10.0f));
                g.drawText (dbText (posToDb (fader.getValue())), dbArea, juce::Justification::centred);
            }
        }
        // La tira en petit: la corba d'EQ (amb els filtres) i GATE / COMP / INS (cada part, només si s'ha de pintar: tick hi
        // repinta el mesurador o les caixetes, i la corba és cara de calcular)
        void paintMini (juce::Graphics& g)
        {
            if (g.clipRegionIntersects (eqArea)) paintMiniEq (g);
            if (g.clipRegionIntersects (flagArea)) paintFlags (g);
        }
        void paintMiniEq (juce::Graphics& g)
        {
            auto& m = ses.model;
            // l'EQ (la Pro-Q 3), en biquads a 48 kHz (per dibuixar-la)
            struct D { mixer::pq::Sos s[mixer::pq::kMaxSos]; int n = 0; };
            std::vector<D> bands;
            if (m.getFlag (id, "eq/on"))
                for (int b = 0; b < m.eqBandCount (id); ++b)
                {
                    const std::string p = "eq/bands/" + std::to_string (b);
                    if (! m.getFlag (id, p + "/on")) continue;
                    mixer::pq::Band bd;
                    bd.shape = mixer::pq::shapeOf (m.getText (id, p + "/shape"));
                    bd.f = m.getNum (id, p + "/f", 1000); bd.g = m.getNum (id, p + "/g", 0); bd.q = m.getNum (id, p + "/q", 1);
                    bd.slope = (int) m.getNum (id, p + "/slope", 12);
                    bands.emplace_back();
                    bands.back().n = mixer::pq::design (bd, 48000.0, bands.back().s);
                }
            m32::Biquad lcq, hcq;
            if (m.getFlag (id, "lc/on")) lcq.setPass (true, 48000.0, m.getNum (id, "lc/f", 80), 0.7071);
            if (m.getFlag (id, "hc/on")) hcq.setPass (false, 48000.0, m.getNum (id, "hc/f", 18000), 0.7071);
            auto e = eqArea.toFloat();
            g.setColour (graphBg);
            g.fillRoundedRectangle (e, 3.0f);
            juce::Path p;
            bool any = false;
            for (int k = 0; k <= 32; ++k)
            {
                const double f = 20.0 * std::pow (1000.0, (double) k / 32.0);
                double db = lcq.magnitudeDb (f, 48000.0) + hcq.magnitudeDb (f, 48000.0);
                for (auto& bd : bands) db += mixer::pq::magDb (bd.s, bd.n, f, 48000.0);
                any = any || std::abs (db) > 0.05;
                const float x = e.getX() + e.getWidth() * (float) k / 32.0f;
                const float y = e.getCentreY() - e.getHeight() * 0.5f * (float) juce::jlimit (-1.0, 1.0, db / 15.0);
                if (k == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
            }
            g.setColour (any ? m32ui::eq : dimText.withAlpha (0.5f));
            g.strokePath (p, juce::PathStrokeType (1.3f));
        }
        void paintFlags (juce::Graphics& g)
        {
            auto& m = ses.model;
            auto f = flagArea.toFloat();
            const float hh = f.getHeight() / 3.0f;
            bool insOn = false;
            for (int k = 0; k < m.insertCount (id); ++k) insOn = insOn || m.getFlag (id, "ins/" + std::to_string (k) + "/on");
            const char* names[3] = { "GATE", "COMP", "INS" };
            const bool on[3] = { m.getFlag (id, "gate/on"), m.getFlag (id, "dyn/on"), insOn };
            const juce::Colour cols[3] = { m32ui::gate, m32ui::dyn, juce::Colour (0xff9b7be0) };
            const float red[3] = { gateGr, dynGr, 0.0f };
            for (int k = 0; k < 3; ++k)
            {
                auto box = f.removeFromTop (hh).reduced (1.0f, 1.0f);
                g.setColour (on[k] ? cols[k].withAlpha (0.25f) : graphBg);
                g.fillRoundedRectangle (box, 2.0f);
                if (on[k] && red[k] > 0.05f)
                {
                    g.setColour (cols[k].withAlpha (0.7f));
                    g.fillRect (box.withWidth (box.getWidth() * juce::jlimit (0.0f, 1.0f, red[k] / (k == 0 ? 60.0f : 30.0f))));
                }
                g.setColour (on[k] ? cols[k] : dimText.withAlpha (0.5f));
                g.setFont (font (9.0f, true));
                g.drawText (names[k], box, juce::Justification::centred);
            }
        }
        void resized() override
        {
            auto r = getLocalBounds().reduced (3);
            header = r.removeFromTop (34);
            info = r.removeFromTop (16);
            r.removeFromTop (2);
            eqArea = r.removeFromTop (34);
            r.removeFromTop (3);
            flagArea = r.removeFromTop (48);
            r.removeFromTop (3);
            pan.setBounds (r.removeFromTop (38).withSizeKeepingCentre (38, 38));
            r.removeFromTop (2);
            soloBtn.setBounds (r.removeFromTop (22).reduced (2, 0));
            r.removeFromTop (3);
            muteBtn.setBounds (r.removeFromTop (22).reduced (2, 0));
            r.removeFromTop (6);
            if (sofTarget >= 0) { sendBtn.setBounds (r.removeFromBottom (22).reduced (2, 0)); r.removeFromBottom (3); }   // (SOF: l'envio)
            dbArea = r.removeFromBottom (16);
            meterArea = r.removeFromRight (10);
            r.removeFromRight (1);
            fader.setBounds (r);
        }
        // Clic al nom (o a la part de dalt): obre el canal. Amb ORDENA encès, arrossegar-lo el canvia de lloc.
        bool onTop (juce::Point<int> p) const { return header.contains (p) || info.contains (p) || eqArea.contains (p) || flagArea.contains (p); }
        void mouseDown (const juce::MouseEvent& e) override
        {
            dragging = false;
            if (e.mods.isPopupMenu() && onTop (e.getPosition())) { pressed = false; colourMenu (ses, id, this); return; }   // clic dret: el color
            pressed = onTop (e.getPosition());
        }
        void mouseMove (const juce::MouseEvent& e) override
        {
            setMouseCursor (page.ordering && onTop (e.getPosition()) ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
        }
        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (! pressed || ! page.ordering) return;
            if (! dragging && e.getDistanceFromDragStart() < 8) return;
            dragging = true;
            setMouseCursor (juce::MouseCursor::DraggingHandCursor);
            page.dragTo (id, e.getEventRelativeTo (&page.content).position.x);
        }
        void mouseUp (const juce::MouseEvent& e) override
        {
            setMouseCursor (juce::MouseCursor::NormalCursor);
            if (dragging) page.dropAt (id, e.getEventRelativeTo (&page.content).position.x);
            else if (pressed && onTop (e.getPosition()))
            {
                ses.select (id);
                if (page.openStrip) page.openStrip (id);
            }
            pressed = dragging = false;
        }

    private:
        StripsPage& page;
        Session& ses;
        int id;
        juce::Slider fader, pan;
        juce::TextButton muteBtn { "MUTE" };
        SoloButton soloBtn { ses, [this] { return id; } };
        juce::TextButton sendBtn;                                 // (SOF) l'envio a la tira triada: ON / OFF, o crear-lo
        int sofTarget = -1;                                       // (SOF d'una altra tira: el fader és l'envio a aquesta)
        bool sofSub = false, sending = false, sendOn = false, locked = false;
        std::string faderPath = "fdr";                            // buit: la tira no hi envia (fader apagat)
        juce::Rectangle<int> header, info, eqArea, flagArea, meterArea, dbArea;
        float hold = 0, holdR = 0, dynGr = 0, gateGr = 0;
        float shownHold = 0, shownHoldR = 0, shownDynGr = 0, shownGateGr = 0;   // (els de l'últim repaint: tick)
        bool updating = false, pressed = false, dragging = false;
    };

    int bank = All;
    juce::TextButton bankBtn[NumBanks];
    juce::TextButton orderBtn { "ORDENA" }, groupsBtn { "PER GRUPS" };
    bool ordering = false;
    int scrollX[NumBanks] {};                                // l'scroll de cada banc
    bool restoring = false;
    int sof = -1, sofChoice = -1;                            // el SOF actiu (-1: cap) i el bus triat al desplegable
    juce::TextButton sofBtn { "SOF" };
    juce::ComboBox sofBox;
    std::string sofSig;
    bool updatingSof = false;
    juce::Label hint;
    struct ScrollView : public juce::Viewport
    {
        std::function<void()> moved;
        void visibleAreaChanged (const juce::Rectangle<int>&) override { if (moved) moved(); }
    };
    ScrollView view;
    Content content;
    std::vector<std::unique_ptr<Strip>> strips;
    std::string built;
};

// ============================================================================================================
// TIRA: la tira oberta, com la pàgina CANAL de la WING
// ============================================================================================================
// Una latència (ms) que es posa al dia sola (en vermell si passa de 10 ms: latui, PluginBrowser.h)
class LatencyLabel : public juce::Component, private juce::Timer
{
public:
    LatencyLabel (std::function<double()> f, juce::String pre = {}) : get (std::move (f)), prefix (std::move (pre))
    {
        setInterceptsMouseClicks (false, false);
        ms = get();
        startTimerHz (3);
    }
    void paint (juce::Graphics& g) override
    {
        g.setColour (latui::colour (ms));
        g.setFont (font (11.0f, ms > latui::kRedMs));
        g.drawText (prefix + latui::text (ms), getLocalBounds(), juce::Justification::centredRight);
    }

private:
    void timerCallback() override { const double v = get(); if (v != ms) { ms = v; repaint(); } }
    std::function<double()> get;
    juce::String prefix;
    double ms = -1.0;
};

class StripPage : public Page
{
public:
    explicit StripPage (Session& s) : Page (s)
    {
        stripBox.onChange = [this] { const int id = stripBox.getSelectedId(); if (id > 0 && id != ses.selected) ses.select (id); };
        addAndMakeVisible (stripBox);
        // ◀ ▶: el canal anterior o el següent (l'ordre de CANALS -> TOTS). L'ordre es canvia a CANALS amb ORDENA.
        for (int k = 0; k < 2; ++k)
        {
            moveBtn[k].setButtonText (U (k == 0 ? "◀" : "▶"));
            moveBtn[k].setTooltip (U (k == 0 ? "El canal anterior" : "El canal següent"));
            moveBtn[k].onClick = [this, k]
            {
                const auto ids = ses.model.allOrder();
                const int i = (int) (std::find (ids.begin(), ids.end(), cur()) - ids.begin()) + (k == 0 ? -1 : 1);
                if (cur() < 0 || i < 0 || i >= (int) ids.size()) return;
                ses.select (ids[(size_t) i]);
            };
            addAndMakeVisible (moveBtn[k]);
        }
        // copiar / enganxar GATE, EQ i COMP (a la capçalera de cada caixa)
        for (int k = 0; k < 3; ++k)
        {
            const juce::Colour c = k == 0 ? m32ui::gate : k == 1 ? m32ui::eq : m32ui::dyn;
            const juce::String what = sectionName (k);
            copyBtn[k] = std::make_unique<IconButton> (IconButton::Copy, c);
            pasteBtn[k] = std::make_unique<IconButton> (IconButton::Paste, c);
            copyBtn[k]->setTooltip (U ("Copia el ") + what + U (" d'aquest canal (el model, l'ON i tots els valors)"));
            pasteBtn[k]->setTooltip (U ("Enganxa el ") + what + U (" copiat: a aquest canal o a uns altres"));
            copyBtn[k]->onClick = [this, k]
            {
                if (cur() < 0) return;
                ses.rack->captureStates (ses.model, cur());           // (un plugin al lloc: amb el seu estat d'ara)
                copySectionToClipboard (ses.model, cur(), sectionKey (k));
            };
            pasteBtn[k]->onClick = [this, k] { pasteMenu (k); };
            addChildComponent (*copyBtn[k]);
            addChildComponent (*pasteBtn[k]);
        }
        title.setFont (font (16.0f, true));
        addAndMakeVisible (title);
        nameEd.setTextToShowWhenEmpty (U ("nom del canal"), dimText);
        nameEd.onReturnKey = nameEd.onFocusLost = [this]
        {
            if (cur() < 0 || nameEd.getText().toStdString() == ses.model.name (cur())) return;
            ses.model.setText (cur(), "name", nameEd.getText().toStdString()); ses.changed();
        };
        addAndMakeVisible (nameEd);
        stereoBtn.setButtonText ("ST");
        styleToggle (stereoBtn, m32ui::input);
        stereoBtn.onClick = [this] { const bool v = stereoBtn.getToggleState(); const int id = cur(); juce::MessageManager::callAsync ([this, id, v] { ses.model.setStereo (id, v); ses.changed(); }); };
        // RTA de l'EQ: encès o no, i abans o després de l'EQ (de la configuració de l'app, no de l'escena)
        rtaBtn.setButtonText ("RTA");
        styleToggle (rtaBtn, m32ui::eq);
        rtaBtn.setToggleState (ses.settings->getBoolValue ("eqRta", true), juce::dontSendNotification);
        rtaBtn.setTooltip (U ("L'analitzador d'espectre de la tira, darrere la corba de l'EQ"));
        rtaBtn.onClick = [this] { ses.settings->setValue ("eqRta", rtaBtn.getToggleState()); rtaPosBtn.setEnabled (rtaBtn.getToggleState()); };
        styleToggle (rtaPosBtn, m32ui::eq.darker (0.4f));
        rtaPosBtn.setToggleState (ses.settings->getBoolValue ("eqRtaPost", true), juce::dontSendNotification);
        rtaPosBtn.setEnabled (rtaBtn.getToggleState());
        rtaPosBtn.setTooltip (U ("On mira l'RTA: abans de l'EQ (després del GATE) o després de l'EQ (abans de la DINÀMICA)"));
        rtaPosBtn.onClick = [this] { ses.settings->setValue ("eqRtaPost", rtaPosBtn.getToggleState()); rtaPosText(); };
        rtaPosText();
        delBtn.setButtonText (U ("ESBORRA EL CANAL"));
        delBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff5a2420));
        delBtn.onClick = [this] { const int id = cur(); juce::MessageManager::callAsync ([this, id] { ses.model.removeStrip (id); ses.selected = -1; ses.changed(); }); };
        addAndMakeVisible (delBtn);
        // copiar la tira sencera i enganxar-ne els mòduls que es vulguin (PasteStripDialog)
        copyStripBtn.setButtonText ("COPIA");
        copyStripBtn.setTooltip (U ("Copia tota la tira: entrada, GATE, EQ, DINÀMICA, inserts (amb els paràmetres), enviaments, fader i nom  (⇧⌘C)"));
        copyStripBtn.onClick = [this] { if (cur() >= 0) copyStripToClipboard (ses, cur()); };
        pasteStripBtn.setButtonText (U ("ENGANXA..."));
        pasteStripBtn.setTooltip (U ("Enganxa la tira copiada: tria quins mòduls (un o tots) i a quines tires  (⇧⌘V)"));
        pasteStripBtn.onClick = [this] { pasteStripDialog (ses); };
        addAndMakeVisible (copyStripBtn);
        addAndMakeVisible (pasteStripBtn);
        colourBtn.setButtonText ("COLOR");
        colourBtn.setTooltip (U ("El color de la tira (queda tenyida, translúcida, aquí i a CANALS)"));
        colourBtn.onClick = [this] { if (cur() >= 0) colourMenu (ses, cur(), &colourBtn); };
        addAndMakeVisible (colourBtn);
        strongBtn.setButtonText ("FORT");
        strongBtn.setTooltip (U ("El color de la tira es veu més (aquí i a CANALS)"));
        strongBtn.setClickingTogglesState (true);
        strongBtn.onClick = [this] { if (cur() >= 0) { ses.model.setColourStrong (cur(), strongBtn.getToggleState()); ses.changed(); } };
        addAndMakeVisible (strongBtn);
        safeBtn.setButtonText ("SAFE");
        safeBtn.setClickingTogglesState (true);
        safeBtn.setColour (juce::TextButton::buttonOnColourId, safeCol.darker (0.25f));
        safeBtn.onClick = [this] { if (cur() >= 0) { ses.model.setSafe (cur(), safeBtn.getToggleState()); ses.changed(); } };
        addAndMakeVisible (safeBtn);
        gangBtn.onClick = [this] { if (cur() >= 0) gangMenu (ses, cur(), &gangBtn); };
        addAndMakeVisible (gangBtn);

        fader.setSliderStyle (juce::Slider::LinearVertical);
        fader.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        fader.setRange (0.0, 1.0, 0.0);
        fader.setDoubleClickReturnValue (true, 0.75);
        fader.onValueChange = [this] { if (! updating && cur() >= 0) { ses.model.setNum (cur(), "fdr", posToDb (fader.getValue())); ses.changed(); repaint (dbArea); } };

        gateGraph.backdrop = dynGraph.backdrop = eqGraph.backdrop = panel;
        gateGraph.colour = m32ui::gate;
        dynGraph.colour = m32ui::dyn;
        auto slotFns = [this] (DynGraph& gph, const char* slot)
        {
            const std::string sl = slot;
            gph.outDb = [this, sl] (float in) { return slotCfg (sl).emulated ? wing::dyn::curveDb (slotCfg (sl).cfg, in) : in; };
            gph.thresholdDb = [this, sl] { return wing::dyn::thresholdDb (slotCfg (sl).cfg); };
            gph.levelDb = [this] { return m32::map::gainToDb (inLevel); };
            gph.enabled = [this, sl] { return cur() >= 0 && ses.model.getFlag (cur(), sl + "/on") && slotCfg (sl).emulated; };
        };
        slotFns (gateGraph, "gate");
        slotFns (dynGraph, "dyn");

        // L'EQ (la Pro-Q 3: mixer::pq): el gràfic llegeix i escriu les bandes de l'escena
        eqGraph.count = [this] { return cur() >= 0 ? ses.model.eqBandCount (cur()) : 0; };
        eqGraph.band = [this] (int b) { return eqBandOf (b); };
        eqGraph.move = [this] (int b, double f, double g)
        {
            if (cur() < 0) return;
            ses.model.setNum (cur(), band (b) + "/f", juce::jlimit (mixer::pq::kMinF, mixer::pq::kMaxF, f));
            if (mixer::pq::hasGain (eqBandOf (b).shape)) ses.model.setNum (cur(), band (b) + "/g", std::round (g * 10.0) / 10.0);
            ses.changed();
        };
        eqGraph.setQ = [this] (int b, double q) { if (cur() >= 0) { ses.model.setNum (cur(), band (b) + "/q", q); ses.changed(); } };
        eqGraph.add = [this] (double f, double g) -> int
        {
            if (cur() < 0) return -1;
            const int k = ses.model.addEqBand (cur(), mixer::pq::Bell, f, std::round (g * 10.0) / 10.0, 1.0, 12);
            if (k >= 0) { eqSel = k; ses.changed(); }
            return k;
        };
        eqGraph.toggle = [this] (int b) { if (cur() >= 0) { ses.model.setFlag (cur(), band (b) + "/on", ! ses.model.getFlag (cur(), band (b) + "/on")); ses.changed(); } };
        eqGraph.remove = [this] (int b) { removeEqBand (b); };
        eqGraph.menu = [this] (int b) { eqBandMenu (b); };
        eqGraph.onSelect = [this] (int b) { if (b != eqSel) { eqSel = b; ses.changed(); } };
        eqGraph.bandDb = [this] (int b, double f) { return b < (int) eqDesign.size() ? mixer::pq::magDb (eqDesign[(size_t) b].s, eqDesign[(size_t) b].n, f, eqRate) : 0.0; };
        eqGraph.rangeDb = [this] (int b, double f, int which)
        {
            const auto& v = which == 0 ? eqLo : eqHi;
            return b < (int) v.size() ? mixer::pq::magDb (v[(size_t) b].s, v[(size_t) b].n, f, eqRate) : 0.0;
        };
        eqGraph.dynDb = [this] (int b) { return b < (int) eqLive.size() ? (double) eqLive[(size_t) b] : 0.0; };
        eqGraph.setRange = [this] (int b, double r)
        {
            if (cur() < 0) return;
            ses.model.setNum (cur(), band (b) + "/range", r);
            ses.model.setFlag (cur(), band (b) + "/dyn", true);                // (⌘ + arrossegar l'encén)
            ses.changed();
        };
        eqGraph.totalDb = [this] (double f)
        {
            double db = lcCurve.magnitudeDb (f, eqRate) + hcCurve.magnitudeDb (f, eqRate);
            if (cur() >= 0 && ses.model.getFlag (cur(), "eq/on"))
                for (const auto& d : eqDesign) if (d.on) db += mixer::pq::magDb (d.s, d.n, f, eqRate);
            return db;
        };
        eqGraph.isOn = [this] { return cur() >= 0 && ses.model.getFlag (cur(), "eq/on"); };
        // LO CUT i HI CUT (de la caixa ENTRADA) com a punts al gràfic
        for (const auto& [key, label, lo, hi, def] : { std::tuple<const char*, const char*, double, double, double> { "lc", "LC", 20.0, 1000.0, 80.0 },
                                                       std::tuple<const char*, const char*, double, double, double> { "hc", "HC", 1000.0, 20000.0, 18000.0 } })
        {
            EqGraph::Cut c;
            const std::string k = key;
            const double d = def;
            c.label = label; c.lo = lo; c.hi = hi;
            c.freq = [this, k, d] { return cur() >= 0 ? ses.model.getNum (cur(), k + "/f", d) : d; };
            c.setFreq = [this, k] (double f) { if (cur() >= 0) { ses.model.setNum (cur(), k + "/f", f); ses.changed(); } };
            c.on = [this, k] { return cur() >= 0 && ses.model.getFlag (cur(), k + "/on"); };
            c.setOn = [this, k] (bool v) { if (cur() >= 0) { ses.model.setFlag (cur(), k + "/on", v); ses.changed(); } };
            eqGraph.cuts.push_back (std::move (c));
        }
        eqGraph.cutColour = m32ui::input;
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (bg);
        if (cur() < 0) { g.setColour (dimText); g.setFont (font (14.0f)); g.drawText (U ("Tria un canal a CANALS (clic al nom) o al desplegable de dalt."), getLocalBounds(), juce::Justification::centred); return; }
        const auto col = kindColour (ses.model.kind (cur()));
        drawBox (g, boxIn, "ENTRADA", m32ui::input);
        drawBox (g, boxGate, "GATE", m32ui::gate);
        drawBox (g, boxEq, "EQ", m32ui::eq);
        drawBox (g, boxDyn, U ("DINÀMICA"), m32ui::dyn);
        drawBox (g, boxSend, "ENVIAMENTS", busCol);
        drawBox (g, boxIns, "INSERTS (plugins i efectes)", juce::Colour (0xff9b7be0));
        drawBox (g, boxDly, "DELAY", delayCol);
        drawBox (g, boxFader, kindName (ses.model.kind (cur())), col);
        // el color triat: la caixa del canal i la franja del nom, tenyides (translúcides)
        if (const auto uc = stripColour (ses.model, cur()); ! uc.isTransparent())
        {
            const Tint t = stripTint (ses.model, cur());
            g.setColour (uc.withAlpha (t.body));
            g.fillRoundedRectangle (boxFader.toFloat(), 6.0f);
            g.setColour (uc.withAlpha (t.head * 0.8f));
            g.fillRoundedRectangle (title.getBounds().getUnion (nameEd.getBounds()).expanded (8, 1).toFloat(), 4.0f);
        }
        if (insNote.isNotEmpty()) { g.setColour (dimText); g.setFont (font (11.0f)); g.drawFittedText (insNote, insNoteArea, juce::Justification::topLeft, 3); }
        drawFaderMeter (g, meterArea.toFloat(), fader, hold, holdR, true, ses.model.getFlag (cur(), "mute"));
        drawFaderScale (g, fader);
        g.setColour (text); g.setFont (font (10.0f));
        g.drawText (dbText (posToDb (fader.getValue())), dbArea, juce::Justification::centred);
        // (amb un plugin al lloc, el gràfic no hi és: tampoc la barra)
        if (gateGraph.isVisible() && gateGraph.getParentComponent() != nullptr) drawGrBar (g, grBarOf (gateGraph), gateOnNow() ? 1.0f - m32::map::dbToGain (-gateGr) : 0.0f, m32ui::gate, 60.0f);
        if (dynGraph.isVisible() && dynGraph.getParentComponent() != nullptr) drawGrBar (g, grBarOf (dynGraph), dynOnNow() ? 1.0f - m32::map::dbToGain (-dynGr) : 0.0f, m32ui::dyn);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8, 6);
        auto top = r.removeFromTop (30);
        stripBox.setBounds (top.removeFromLeft (220).reduced (0, 2));
        top.removeFromLeft (4);
        moveBtn[0].setBounds (top.removeFromLeft (30).reduced (0, 2));
        moveBtn[1].setBounds (top.removeFromLeft (30).reduced (0, 2));
        top.removeFromLeft (14);
        // el títol i el nom s'estrenyen si no hi cap tot (la resta de la línia fa 946 px; a 1400, sobra)
        const int spare = std::max (0, top.getWidth() - 648);              // (el que hi ha després del nom: 308 + 340)
        const int titleW = std::clamp (spare * 160 / 420, 70, 160), nameW = std::clamp (spare - titleW, 100, 260);
        title.setBounds (top.removeFromLeft (titleW));
        nameEd.setBounds (top.removeFromLeft (nameW).reduced (0, 3));
        top.removeFromLeft (6);
        colourBtn.setBounds (top.removeFromLeft (76).reduced (0, 2));
        top.removeFromLeft (4);
        strongBtn.setBounds (top.removeFromLeft (52).reduced (0, 2));
        top.removeFromLeft (4);
        safeBtn.setBounds (top.removeFromLeft (52).reduced (0, 2));
        top.removeFromLeft (4);
        gangBtn.setBounds (top.removeFromLeft (110).reduced (0, 2));
        delBtn.setBounds (top.removeFromRight (150).reduced (0, 2));
        top.removeFromRight (14);
        pasteStripBtn.setBounds (top.removeFromRight (96).reduced (0, 2));
        top.removeFromRight (4);
        copyStripBtn.setBounds (top.removeFromRight (76).reduced (0, 2));
        r.removeFromTop (8);
        auto row1 = r.removeFromTop ((int) ((float) r.getHeight() * 0.6f));
        r.removeFromTop (6);
        boxIn = row1.removeFromLeft (206);   row1.removeFromLeft (6);
        boxGate = row1.removeFromLeft (260); row1.removeFromLeft (6);
        boxDyn = row1.removeFromRight (330); row1.removeFromRight (6);
        boxEq = row1;
        boxFader = r.removeFromRight (120);  r.removeFromRight (6);
        boxDly = r.removeFromRight (130);    r.removeFromRight (6);
        boxIns = r.removeFromRight (300);    r.removeFromRight (6);
        boxSend = r;
        // les icones de copiar i enganxar, a dalt a la dreta de GATE, EQ i DINÀMICA
        const juce::Rectangle<int>* boxes[3] = { &boxGate, &boxEq, &boxDyn };
        for (int k = 0; k < 3; ++k)
        {
            auto h = boxes[k]->reduced (6, 3).removeFromTop (20);
            pasteBtn[k]->setBounds (h.removeFromRight (22));
            h.removeFromRight (2);
            copyBtn[k]->setBounds (h.removeFromRight (22));
        }
        layoutContent();
    }

    void sync() override
    {
        stripsCombo();
        const std::string sig = structure();
        if (sig != built) { built = sig; rebuild(); }
        for (auto* b : bound) b->refresh();
        if (cur() >= 0)
        {
            updating = true;
            if (! fader.isMouseButtonDown()) fader.setValue (dbToPos (ses.model.getNum (cur(), "fdr", 0)), juce::dontSendNotification);
            updating = false;
            if (! nameEd.hasKeyboardFocus (true)) nameEd.setText (S (ses.model.name (cur())), false);
            title.setText (S (ses.model.name (cur())), juce::dontSendNotification);
            title.setColour (juce::Label::textColourId, kindColour (ses.model.kind (cur())));
            const auto uc = stripColour (ses.model, cur());
            colourBtn.setColour (juce::TextButton::buttonColourId, uc.isTransparent() ? m32ui::panel : uc.withAlpha (ses.model.colourStrong (cur()) ? 0.9f : 0.55f));
            strongBtn.setColour (juce::TextButton::buttonOnColourId, uc.isTransparent() ? wingAccent : uc);
            strongBtn.setToggleState (ses.model.colourStrong (cur()), juce::dontSendNotification);
            strongBtn.setEnabled (! uc.isTransparent());
            {
                const unsigned sm = ses.model.safeMods (cur()), gm = ses.model.globalSafeMods();
                safeBtn.setToggleState (sm == mixer::Model::ModAll, juce::dontSendNotification);
                // (només uns mòduls: a mig color)
                if (sm != 0 && sm != mixer::Model::ModAll) safeBtn.setColour (juce::TextButton::buttonColourId, safeCol.withAlpha (0.35f));
                else safeBtn.removeColour (juce::TextButton::buttonColourId);
                juce::String tip = U ("RECALL SAFE: les escenes no toquen aquesta tira. Clic: tota o res; per mòduls, al menú Escenes -> RECALL SAFE.");
                if (sm != 0 && sm != mixer::Model::ModAll) tip << U ("\nSAFE d'aquesta tira: ") << modList (sm);
                if (gm != 0) tip << U ("\nSAFE de totes: ") << modList (gm);
                safeBtn.setTooltip (tip);
            }
            stereoBtn.setToggleState (ses.model.stereo (cur()), juce::dontSendNotification);
            if (const int gg = ses.model.gangOf (cur()); gg >= 0)
            {
                const bool on = ses.model.gangOn (gg);
                gangBtn.setButtonText (U ("GANG: ") + S (ses.model.gangName (gg)) + (on ? juce::String() : U (" (OFF)")));
                gangBtn.setColour (juce::TextButton::buttonColourId, gangColour (ses.model, gg).withAlpha (on ? 0.85f : 0.3f));
                gangBtn.setColour (juce::TextButton::textColourOffId, on ? juce::Colours::black : text);
                gangBtn.setTooltip (U ("Aquesta tira és del gang ") + S (ses.model.gangName (gg)) + U (": lliga ") + modList (ses.model.gangMods (gg))
                                    + U (" amb ") + juce::String ((int) ses.model.gangStrips (gg).size() - 1) + U (" tires més. Clic: canviar-ho"));
            }
            else
            {
                gangBtn.setButtonText ("GANG");
                gangBtn.removeColour (juce::TextButton::buttonColourId);
                gangBtn.removeColour (juce::TextButton::textColourOffId);
                gangBtn.setTooltip (U ("GANGS: tires que es mouen juntes. Clic: posar-la en un gang"));
            }
            curves();
        }
        repaint();
    }
    void tick() override
    {
        if (cur() < 0) return;
        if (auto m = ses.engine.meters (cur()))
        {
            hold = std::max (takePeak (m->postL), hold * 0.85f);
            holdR = std::max (takePeak (m->postR), holdR * 0.85f);
            const float a = takePeak (m->inL), b = takePeak (m->inR);
            inLevel = std::max (std::max (a, b), inLevel * 0.85f);
            dynGr = std::max (takePeak (m->dynGr), dynGr * 0.85f);
            gateGr = m->gateGr.load (std::memory_order_relaxed);          // (la d'ara: segueix els temps de la porta)
            // les bandes dinàmiques de l'EQ: la corba es mou amb el guany d'ara
            for (int b = 0; b < (int) std::min (eqLive.size(), m->eqDyn.size()); ++b)
            {
                const float v = m->eqDyn[(size_t) b].load (std::memory_order_relaxed);
                if (std::abs (v - eqLive[(size_t) b]) < 0.05f) continue;
                const auto bd = eqBandOf (b);
                eqLive[(size_t) b] = mixer::pq::isDynamic (bd) ? v : 0.0f;
                eqBandCurves (b, bd);
            }
        }
        gateGraph.update();
        dynGraph.update();
        tickRta();
        repaint (meterArea);
        repaint (grBarOf (gateGraph).toNearestInt().expanded (1));
        repaint (grBarOf (dynGraph).toNearestInt().expanded (1));
    }

    void visibilityChanged() override { if (! isVisible()) stopRta(); }

private:
    // ---- RTA ----------------------------------------------------------------------------------------------
    static constexpr int kRtaBands = 100;            // com la M32: 100 bandes de 20 Hz a 20 kHz
    void rtaPosText() { rtaPosBtn.setButtonText (rtaPosBtn.getToggleState() ? "POST EQ" : "PRE EQ"); }
    void stopRta()
    {
        if (rtaFor >= 0) ses.engine.setRta (-1, true);
        rtaFor = -1;
        rtaShow.clear();
        eqGraph.update (&rtaShow);
    }
    // (a cada fotograma) Demana l'espectre de la tira al motor i el fa caure a poc a poc (com un mesurador)
    void tickRta()
    {
        const int want = rtaBtn.getToggleState() && eqGraph.isVisible() && eqGraph.getParentComponent() != nullptr && isShowing() ? cur() : -1;
        const bool post = rtaPosBtn.getToggleState();
        if (want != rtaFor || post != rtaPost)
        {
            ses.engine.setRta (want, post);
            rtaFor = want; rtaPost = post;
            rtaShow.clear();
            rtaSkip = 4;                             // els primers espectres encara porten so d'abans (de l'altra tira)
        }
        if (want < 0) { rtaShow.clear(); eqGraph.update (&rtaShow); return; }
        constexpr float fall = 1.5f;                 // dB per fotograma (30 per segon: 45 dB/s)
        const bool fresh = ses.engine.rtaSpectrum (rtaNow, kRtaBands);
        if (fresh && rtaSkip > 0) --rtaSkip;
        else if (fresh)
        {
            if (rtaShow.size() != rtaNow.size()) rtaShow.assign (rtaNow.size(), -120.0f);
            for (size_t i = 0; i < rtaShow.size(); ++i) rtaShow[i] = std::max (rtaNow[i], rtaShow[i] - fall);
        }
        else if (! rtaShow.empty())
        {
            bool any = false;
            for (auto& v : rtaShow) { v -= fall; any = any || v > -90.0f; }
            if (! any) rtaShow.clear();
        }
        eqGraph.update (&rtaShow);
    }
    juce::TextButton rtaBtn, rtaPosBtn;
    std::vector<float> rtaNow, rtaShow;
    int rtaFor = -1, rtaSkip = 0;
    bool rtaPost = true;

    int cur() const { return ses.model.strip (ses.selected) != nullptr ? ses.selected : -1; }
    IdFn idFn() { return [this] { return cur(); }; }
    static std::string band (int b) { return "eq/bands/" + std::to_string (b); }
    mixer::pq::Band eqBandOf (int b) const
    {
        mixer::pq::Band bd;
        const int id = cur();
        if (id < 0) return bd;
        const std::string p = band (b);
        bd.on = ses.model.getFlag (id, p + "/on");
        bd.shape = mixer::pq::shapeOf (ses.model.getText (id, p + "/shape"));
        bd.f = ses.model.getNum (id, p + "/f", 1000); bd.g = ses.model.getNum (id, p + "/g", 0); bd.q = ses.model.getNum (id, p + "/q", 1);
        bd.slope = (int) ses.model.getNum (id, p + "/slope", 12);
        bd.dyn = ses.model.getFlag (id, p + "/dyn");
        bd.range = ses.model.getNum (id, p + "/range", 0);
        bd.autoThr = ! ses.model.has (id, p + "/auto") || ses.model.getFlag (id, p + "/auto");
        bd.thr = ses.model.getNum (id, p + "/thr", -30);
        return bd;
    }
    // Les corbes d'una banda per al gràfic: la d'ara (amb la variació dinàmica) i, si és dinàmica, la del guany de la banda
    // i la del guany + rang
    void eqBandCurves (int b, const mixer::pq::Band& bd)
    {
        namespace pq = mixer::pq;
        if (b < 0 || b >= (int) eqDesign.size()) return;
        auto& d = eqDesign[(size_t) b];
        d.on = bd.on;
        pq::Band now = bd;
        if (pq::isDynamic (bd) && b < (int) eqLive.size()) now.g = bd.g + eqLive[(size_t) b];
        d.n = pq::design (now, eqRate, d.s);
        if (pq::isDynamic (bd) && b < (int) eqLo.size() && b < (int) eqHi.size())
        {
            pq::Band hi = bd;
            hi.g = bd.g + bd.range;
            eqLo[(size_t) b].n = pq::design (bd, eqRate, eqLo[(size_t) b].s);
            eqHi[(size_t) b].n = pq::design (hi, eqRate, eqHi[(size_t) b].s);
        }
    }
    void removeEqBand (int b)
    {
        if (cur() < 0) return;
        ses.model.removeEqBand (cur(), b);
        if (eqSel >= b) eqSel = std::max (-1, eqSel - 1);
        if (eqSel < 0 && ses.model.eqBandCount (cur()) > 0) eqSel = 0;
        ses.changed();
    }
    // Clic dret a una banda del gràfic: la forma, el pendent, ON i esborrar
    void eqBandMenu (int b)
    {
        namespace pq = mixer::pq;
        const int id = cur();
        if (id < 0) return;
        const pq::Band bd = eqBandOf (b);
        juce::PopupMenu m, slopes;
        m.addSectionHeader (U ("Banda ") + juce::String (b + 1));
        for (int sh = 0; sh < pq::kShapes; ++sh) m.addItem (100 + sh, S (pq::shapeName (sh)), true, sh == bd.shape);
        if (pq::hasSlope (bd.shape))
        {
            for (int k = 0; k < pq::kNumSlopes; ++k)
            {
                const int v = pq::kSlopes[k];
                if (v == 0 && bd.shape != pq::LowCut && bd.shape != pq::HighCut) continue;      // (el Brickwall: només els talls)
                slopes.addItem (200 + k, v == 0 ? juce::String ("Brickwall") : juce::String (v) + " dB/oct", true, v == bd.slope);
            }
            m.addSubMenu (U ("Pendent"), slopes);
        }
        m.addSeparator();
        if (pq::hasGain (bd.shape))
        {
            m.addItem (3, bd.dyn ? U ("Apaga la dinàmica") : U ("Fes-la dinàmica"));
        }
        m.addItem (1, bd.on ? U ("Apaga-la") : U ("Encén-la"));
        m.addItem (2, U ("Esborra-la"));
        m.showMenuAsync (juce::PopupMenu::Options(), [this, id, b] (int r)
        {
            if (r <= 0 || cur() != id || b >= ses.model.eqBandCount (id)) return;
            const std::string p = band (b);
            if (r == 1) ses.model.setFlag (id, p + "/on", ! ses.model.getFlag (id, p + "/on"));
            else if (r == 2) { removeEqBand (b); return; }
            else if (r == 3)
            {
                const bool on = ! ses.model.getFlag (id, p + "/dyn");
                ses.model.setFlag (id, p + "/dyn", on);
                if (on && std::abs (ses.model.getNum (id, p + "/range", 0)) < 0.01) ses.model.setNum (id, p + "/range", -6);   // (si no en tenia, -6 dB)
            }
            else if (r >= 200) ses.model.setNum (id, p + "/slope", pq::kSlopes[r - 200]);
            else if (r >= 100)
            {
                const int sh = r - 100;
                ses.model.setText (id, p + "/shape", pq::shapeKey (sh));
                // (el Brickwall és només dels talls)
                if ((int) ses.model.getNum (id, p + "/slope", 12) == 0 && sh != pq::LowCut && sh != pq::HighCut) ses.model.setNum (id, p + "/slope", 96);
            }
            ses.changed();
        });
    }
    // Sota el gràfic: un botó per banda (la tria) i "+", i els controls de la banda triada: ON, forma, pendent, FREQ,
    // GUANY, Q i esborrar (com la Pro-Q: només hi ha els que la forma fa servir)
    void eqControls (int id)
    {
        namespace pq = mixer::pq;
        const int nb = ses.model.eqBandCount (id);
        if (eqSel >= nb) eqSel = nb - 1;
        if (eqSel < 0 && nb > 0) eqSel = 0;
        for (int b = 0; b < nb; ++b)
        {
            auto chip = std::make_unique<juce::TextButton> (juce::String (b + 1));
            const bool on = ses.model.getFlag (id, band (b) + "/on");
            chip->setColour (juce::TextButton::buttonColourId, EqGraph::colourOf (b).withAlpha (b == eqSel ? 0.9f : on ? 0.45f : 0.12f));
            chip->setColour (juce::TextButton::textColourOffId, b == eqSel ? juce::Colours::black : text);
            chip->setTooltip (S (pq::shapeName (pq::shapeOf (ses.model.getText (id, band (b) + "/shape")))) + (on ? juce::String() : U ("  (apagada)")));
            chip->onClick = [this, b] { eqSel = b; ses.changed(); };
            own (std::move (chip), gEqChips);
        }
        if (nb < pq::kMaxBands)
        {
            auto add = std::make_unique<juce::TextButton> ("+");
            add->setTooltip (U ("Una banda nova (també: doble clic al gràfic)"));
            add->onClick = [this, id] { const int k = ses.model.addEqBand (id, pq::Bell, 1000.0, 0.0, 1.0, 12); if (k >= 0) { eqSel = k; ses.changed(); } };
            own (std::move (add), gEqChips);
        }
        if (eqSel < 0)
        {
            auto l = std::make_unique<juce::Label> (juce::String(), U ("Sense bandes. Doble clic al gràfic (o +) per posar-ne una; com la FabFilter Pro-Q 3."));
            l->setFont (font (11.0f));
            l->setColour (juce::Label::textColourId, dimText);
            own (std::move (l), gEq);
            return;
        }
        const std::string p = band (eqSel);
        const int shape = pq::shapeOf (ses.model.getText (id, p + "/shape"));
        const auto col = EqGraph::colourOf (eqSel);
        own (std::make_unique<MToggle> (ses, idFn(), p + "/on", "ON", col), gEq);
        juce::StringArray keys, names;
        for (int sh = 0; sh < pq::kShapes; ++sh) { keys.add (pq::shapeKey (sh)); names.add (S (pq::shapeName (sh))); }
        own (std::make_unique<MChoice> (ses, idFn(), p + "/shape", U ("FORMA"), keys, std::vector<double> {}, names), gEq);
        if (pq::hasSlope (shape))
        {
            juce::StringArray sl; std::vector<double> vals;
            for (int k = 0; k < pq::kNumSlopes; ++k)
            {
                const int v = pq::kSlopes[k];
                if (v == 0 && shape != pq::LowCut && shape != pq::HighCut) continue;
                vals.push_back (v); sl.add (v == 0 ? juce::String ("Brickwall") : juce::String (v) + " dB/oct");
            }
            own (std::make_unique<MChoice> (ses, idFn(), p + "/slope", U ("PENDENT"), sl, vals, sl), gEq);
        }
        own (std::make_unique<MKnob> (ses, idFn(), p + "/f", "FREQ", col, pq::kMinF, pq::kMaxF, 1000, "Hz", true), gEq);
        if (pq::hasGain (shape)) own (std::make_unique<MKnob> (ses, idFn(), p + "/g", "GUANY", col, -pq::kMaxG, pq::kMaxG, 0, "dB", false), gEq);
        if (pq::hasQ (shape)) own (std::make_unique<MKnob> (ses, idFn(), p + "/q", "Q", col, pq::kMinQ, pq::kMaxQ, 1, "", true), gEq);
        if (pq::hasGain (shape))
        {
            // la dinàmica (com la Pro-Q 3): el guany va fins a GUANY + RANG segons el nivell. Per defecte, apagada; en
            // encendre-la, si no té rang, -6 dB. Apagada, no hi ha els altres controls.
            auto dn = std::make_unique<MToggle> (ses, idFn(), p + "/dyn", "DIN", col);
            dn->setTooltip (U ("La dinàmica de la banda (apagada per defecte): amb RANG, el guany es mou de GUANY a GUANY + RANG "
                               "segons el nivell (com la Pro-Q 3). Al gràfic: ⌘ + arrossegar el punt amunt o avall"));
            {
                const int sid = id;
                const std::string pp = p;
                dn->onClick = [this, sid, pp]
                {
                    const bool on = ! ses.model.getFlag (sid, pp + "/dyn");
                    ses.model.setFlag (sid, pp + "/dyn", on);
                    if (on && std::abs (ses.model.getNum (sid, pp + "/range", 0)) < 0.01) ses.model.setNum (sid, pp + "/range", -6);
                    ses.changed();
                };
            }
            const bool dynOn = ses.model.getFlag (id, p + "/dyn");
            own (std::move (dn), gEq);
            if (dynOn)
            {
                auto rg = std::make_unique<MKnob> (ses, idFn(), p + "/range", "RANG", col, -pq::kMaxRange, pq::kMaxRange, 0, "dB", false);
                rg->slider.setTooltip (U ("El rang dinàmic: negatiu, baixa quan el nivell passa del llindar; positiu, puja. 0: estàtica"));
                own (std::move (rg), gEq);
                auto au = std::make_unique<MToggle> (ses, idFn(), p + "/auto", "AUTO", col);
                au->setTooltip (U ("El llindar el posa ella: el rang sencer amb els pics més forts d'ara, que es van oblidant "
                                   "a 1,8 dB/s (com l'Auto de la Pro-Q 3)"));
                own (std::move (au), gEq);
                if (ses.model.has (id, p + "/auto") && ! ses.model.getFlag (id, p + "/auto"))
                    own (std::make_unique<MKnob> (ses, idFn(), p + "/thr", "LLINDAR", col, pq::kMinThr, 0.0, -30, "dB", false), gEq);
            }
        }
        auto rm = std::make_unique<juce::TextButton> (U ("×"));
        rm->setTooltip (U ("Esborra la banda (també: Alt + clic al punt, o clic dret)"));
        const int sel = eqSel;
        rm->onClick = [this, sel] { juce::MessageManager::callAsync ([this, sel] { removeEqBand (sel); }); };
        own (std::move (rm), gEq);
    }
    bool gateOnNow() const { return cur() >= 0 && ses.model.getFlag (cur(), "gate/on"); }
    bool dynOnNow() const { return cur() >= 0 && ses.model.getFlag (cur(), "dyn/on"); }
    juce::Rectangle<float> grBarOf (const juce::Component& gph) const { return { (float) gph.getRight() + 3.0f, (float) gph.getY(), 6.0f, (float) gph.getHeight() }; }

    // La configuració de dinàmica d'un lloc (per als gràfics), feta quan canvien els valors
    const mixer::DynSlotCfg& slotCfg (const std::string& sl) const { return sl == "gate" ? gateCfg : dynCfg; }
    void curves()
    {
        const int id = cur();
        auto make = [&] (const char* sl, mixer::DynSlotCfg& c)
        {
            c = mixer::DynSlotCfg();
            const wing::JValue* v = mixer::Model::node (ses.model.strip (id), sl);
            c.mdl = ses.model.getText (id, std::string (sl) + "/mdl");
            const wing::DynModel* m = mixer::findDyn (c.mdl);
            c.emulated = v != nullptr && m != nullptr && m->make != nullptr && m->make (wing::FxRead { v }, c.cfg);
        };
        make ("gate", gateCfg);
        make ("dyn", dynCfg);
        // l'EQ, als biquads de la freqüència de la targeta (com sona)
        eqRate = ses.engine.sampleRate() > 0 ? ses.engine.sampleRate() : 48000.0;
        const int nb = ses.model.eqBandCount (id);
        eqDesign.resize ((size_t) nb);
        eqLo.resize ((size_t) nb); eqHi.resize ((size_t) nb);
        eqLive.resize ((size_t) nb, 0.0f);
        for (int b = 0; b < nb; ++b)
        {
            const auto bd = eqBandOf (b);
            if (! mixer::pq::isDynamic (bd)) eqLive[(size_t) b] = 0.0f;
            eqBandCurves (b, bd);
        }
        if (eqSel >= nb) eqSel = nb - 1;
        eqGraph.selected = eqSel;
        lcCurve = m32::Biquad(); hcCurve = m32::Biquad();
        if (ses.model.getFlag (id, "lc/on")) lcCurve.setPass (true, eqRate, ses.model.getNum (id, "lc/f", 80), 0.7071);
        if (ses.model.getFlag (id, "hc/on")) hcCurve.setPass (false, eqRate, ses.model.getNum (id, "hc/f", 18000), 0.7071);
        gateGraph.repaint(); dynGraph.repaint(); eqGraph.repaint();
    }

    void stripsCombo()
    {
        std::string sig;
        for (int id : ses.model.stripIds()) sig += std::to_string (id) + ses.model.name (id) + ",";
        if (sig != comboSig)
        {
            comboSig = sig;
            stripBox.clear (juce::dontSendNotification);
            for (int id : ses.model.stripIds()) stripBox.addItem (kindName (ses.model.kind (id)) + "  " + S (ses.model.name (id)), id);
        }
        stripBox.setSelectedId (cur() > 0 ? cur() : 0, juce::dontSendNotification);
        const int i = ses.model.indexOf (cur()), n = (int) ses.model.stripIds().size();
        moveBtn[0].setEnabled (i > 0);
        moveBtn[1].setEnabled (i >= 0 && i < n - 1);
    }

    std::string structure() const
    {
        const int id = cur();
        if (id < 0) return "-";
        std::string s = std::to_string (id) + "|" + ses.model.getText (id, "gate/mdl") + ses.model.getText (id, "gate/plugin/uid") + "|"
                      + ses.model.getText (id, "dyn/mdl") + ses.model.getText (id, "dyn/plugin/uid") + "|"
                      + (ses.model.stereo (id) ? "st" : "mono") + "|" + std::to_string (ses.inChoices()) + "|" + std::to_string (ses.rack->known.getNumTypes());
        for (int t : ses.model.sendTargets (id)) s += "," + std::to_string (t) + ses.model.name (t) + ses.model.getText (t, "mode");
        s += "|" + ses.model.getText (id, "mode");
        for (int o : ses.model.stripIds()) s += ";" + std::to_string (o) + (ses.model.canSend (id, o) ? "y" : "n");
        for (int k = 0; k < ses.model.insertCount (id); ++k) s += "/" + ses.model.getText (id, "ins/" + std::to_string (k) + "/uid");
        // l'EQ: quantes bandes, la triada i la seva forma (els controls de sota canvien)
        s += "|eq" + std::to_string (ses.model.eqBandCount (id)) + ":" + std::to_string (eqSel) + ":"
           + (eqSel >= 0 ? ses.model.getText (id, band (eqSel) + "/shape") + (ses.model.getFlag (id, band (eqSel) + "/auto") ? "A" : "M") + (ses.model.getFlag (id, band (eqSel) + "/dyn") ? "D" : "-") : std::string());
        for (int b = 0; b < ses.model.eqBandCount (id); ++b) s += ses.model.getFlag (id, band (b) + "/on") ? "1" : "0";
        s += ses.noGraphs() ? "|sense" : "|grafics";
        return s;
    }

    // ---- Construcció dels controls de la tira oberta -----------------------------------------------------
    template <typename T> T* own (std::unique_ptr<T> c, std::vector<juce::Component*>& group)
    {
        T* raw = c.get();
        if (auto* b = dynamic_cast<Bound*> (raw)) bound.push_back (b);
        addAndMakeVisible (*raw);
        group.push_back (raw);
        comps.push_back (std::move (c));
        return raw;
    }
    juce::StringArray physNames() const
    {
        juce::StringArray a { U ("—") };
        for (int k = 0; k < ses.inChoices(); ++k) a.add ("IN " + juce::String (k + 1));
        return a;
    }
    std::vector<double> physValues() const
    {
        std::vector<double> v { -1.0 };
        for (int k = 0; k < ses.inChoices(); ++k) v.push_back (k);
        return v;
    }

    // El model d'un lloc de dinàmica (els de la WING i els circuits) i els seus controls
    void dynControls (const char* slot, juce::Colour col, std::vector<juce::Component*>& head, std::vector<juce::Component*>& knobs)
    {
        const int id = cur();
        const std::string sl = slot;
        own (std::make_unique<MToggle> (ses, idFn(), sl + "/on", sl == "gate" ? "GATE" : "COMP", col), head);
        auto box = std::make_unique<juce::ComboBox>();
        // els bàsics de la WING del lloc, els circuits (i el Wave Designer) i, si n'hi ha un altre a l'escena, aquest
        // (mixer::shown: els altres models no surten al menú fins que els fem)
        const std::string curM = ses.model.getText (id, sl + "/mdl");
        std::vector<const wing::DynModel*> basic, ours;
        for (const auto& m : wing::dynLibrary())
            if (mixer::shown::dyn (m.code, sl)) (fxkit::dyn::kindOf (m.code) != fxkit::dyn::kNone ? ours : basic).push_back (&m);
        for (const auto& m : wing::circuitLibrary()) ours.push_back (&m);
        for (const auto& m : fxkit::dyn::circuits()) ours.push_back (&m);
        const wing::DynModel* other = mixer::findDyn (curM);
        for (const auto* m : basic) if (m == other) other = nullptr;
        for (const auto* m : ours) if (m == other) other = nullptr;
        auto codes = std::make_shared<std::vector<std::string>>();
        auto add = [&] (const wing::DynModel* m)
        {
            const bool sounds = m->make != nullptr || fxkit::dyn::kindOf (m->code) != fxkit::dyn::kNone;
            codes->push_back (m->code);
            box->addItem (S (mixer::shown::name (m->name)) + (sounds ? juce::String() : U ("  · sense so")), (int) codes->size());
            if (curM == m->code) box->setSelectedId ((int) codes->size(), juce::dontSendNotification);
        };
        for (const auto* m : basic) add (m);
        box->addSectionHeading (U ("Console Lab"));
        for (const auto* m : ours) add (m);
        if (other != nullptr) { box->addSectionHeading (U ("Del xou")); add (other); }
        // o un plugin (VST3 / AU) en aquest lloc: el GATE és abans de l'EQ
        const bool plug = curM == mixer::kPluginModel;
        const juce::String plugName = S (ses.model.getText (id, sl + "/plugin/name"));
        box->addSectionHeading (U ("Plugin"));
        if (plug) box->addItem (plugName, kPlugNow);
        box->addItem (plug ? U ("Un altre plugin (VST3 / AU)...") : U ("Plugin (VST3 / AU)..."), kPlugPick);
        if (plug) box->setSelectedId (kPlugNow, juce::dontSendNotification);
        auto* b = box.get();
        const int was = box->getSelectedId();
        box->onChange = [this, b, id, sl, codes, was]
        {
            const int sel = b->getSelectedId();
            if (sel == kPlugNow) return;
            if (sel == kPlugPick)
            {
                b->setSelectedId (was, juce::dontSendNotification);    // (fins que se'n triï un: si es cancel·la, es queda el que hi havia)
                juce::MessageManager::callAsync ([this, id, sl] { pluginMenu (id, sl); });
                return;
            }
            if (sel < 1 || sel > (int) codes->size()) return;
            const std::string code = (*codes)[(size_t) sel - 1];
            juce::MessageManager::callAsync ([this, id, sl, code] { ses.model.setDynModel (id, sl, code); ses.changed(); });
        };
        own (std::move (box), head);
        if (plug)
        {
            // el plugin: el nom obre la seva finestra
            const std::string uid = ses.model.getText (id, sl + "/plugin/uid");
            const juce::String err = ses.rack->error (uid), note = ses.rack->note (uid);
            const bool wrong = note.startsWith (U ("ATENCIÓ"));
            auto name = std::make_unique<juce::TextButton> (plugName + (err.isNotEmpty() ? U (" (no s'obre)") : wrong ? U (" (⚠ un altre)") : juce::String()));
            name->setColour (juce::TextButton::buttonColourId, col.withAlpha (0.25f));
            if (wrong) name->setColour (juce::TextButton::textColourOffId, juce::Colour (0xffe0412b));
            name->setTooltip (err.isNotEmpty() ? err : U ("Obre la finestra del plugin  ·  ") + S (ses.model.getText (id, sl + "/plugin/maker")) + " "
                                                         + S (ses.model.getText (id, sl + "/plugin/format")) + U ("\nSona al lloc del ")
                                                         + (sl == "gate" ? U ("GATE (abans de l'EQ)") : U ("COMP")) + U (". La latència es compensa.")
                                                         + (note.isNotEmpty() ? U ("\n") + note : juce::String()));
            name->onClick = [this, uid] { ses.rack->openEditor (uid); };
            own (std::move (name), knobs);
            auto l = std::make_unique<juce::Label> (juce::String(), sl == "gate" ? U ("Plugin al lloc del GATE: sona abans de l'EQ. La latència es compensa.")
                                                                              : U ("Plugin al lloc de la DINÀMICA. La latència es compensa."));
            l->setFont (font (11.0f));
            l->setColour (juce::Label::textColourId, dimText);
            l->setJustificationType (juce::Justification::topLeft);
            own (std::move (l), knobs);
            return;
        }
        if (const wing::DynModel* dm = mixer::findDyn (curM))
            for (const auto& p : dm->params)
            {
                const std::string path = sl + "/" + p.key;
                if (p.isBool) own (std::make_unique<MToggle> (ses, idFn(), path, S (p.label), col), knobs);
                else if (p.opts != nullptr) own (std::make_unique<MChoice> (ses, idFn(), path, S (p.label), juce::StringArray::fromTokens (p.opts, "|", "")), knobs);
                else if (p.specials != nullptr) continue;          // (número o opció especial: encara no)
                else own (std::make_unique<MKnob> (ses, idFn(), path, S (p.label), col, p.lo, p.hi, p.def, S (p.unit ? p.unit : ""), p.log), knobs);
            }
    }

    void rebuild()
    {
        bound.clear(); comps.clear();
        for (auto* g : { &gIn, &gGateHead, &gGate, &gEqHead, &gEq, &gEqChips, &gDynHead, &gDyn, &gSend, &gIns, &gInsAdd, &gFader, &gBus, &gInsLat, &gInsTotal, &gDly }) g->clear();
        addSendBox = addPluginBtn = addFxBtn = busModeBox = nullptr;
        for (auto* c : std::initializer_list<juce::Component*> { &gateGraph, &dynGraph, &eqGraph, &fader, &stereoBtn, &rtaBtn, &rtaPosBtn }) removeChildComponent (c);
        insNote.clear();
        const int id = cur();
        for (auto* c : std::initializer_list<juce::Component*> { &title, &nameEd, &delBtn, &moveBtn[0], &moveBtn[1], &copyStripBtn, &pasteStripBtn, &colourBtn, &strongBtn, &safeBtn }) c->setVisible (id >= 0);
        for (int k = 0; k < 3; ++k) { copyBtn[k]->setVisible (id >= 0); pasteBtn[k]->setVisible (id >= 0); }
        if (id >= 0)
        {
            // ENTRADA
            addAndMakeVisible (stereoBtn);
            gIn.push_back (&stereoBtn);
            own (std::make_unique<MToggle> (ses, idFn(), "inv", U ("Ø"), m32ui::input), gIn);
            own (std::make_unique<MToggle> (ses, idFn(), "lc/on", "LC", m32ui::input), gIn);
            own (std::make_unique<MToggle> (ses, idFn(), "hc/on", "HC", m32ui::input), gIn);
            own (std::make_unique<MChoice> (ses, idFn(), "in/l", ses.model.stereo (id) ? "ENTRADA L" : "ENTRADA", physNames(), physValues()), gIn);
            if (ses.model.stereo (id)) own (std::make_unique<MChoice> (ses, idFn(), "in/r", "ENTRADA R", physNames(), physValues()), gIn);
            own (std::make_unique<MKnob> (ses, idFn(), "trim", "TRIM", m32ui::input, -24, 24, 0, "dB", false), gIn);
            own (std::make_unique<MKnob> (ses, idFn(), "lc/f", "LO CUT", m32ui::input, 20, 1000, 80, "Hz", true), gIn);
            own (std::make_unique<MKnob> (ses, idFn(), "hc/f", "HI CUT", m32ui::input, 1000, 20000, 18000, "Hz", true), gIn);
            // un bus: com hi arriben TOTS els envios (com el mode dels busos de la WING)
            if (ses.model.kind (id) == Kind::Bus)
            {
                auto mb = std::make_unique<MChoice> (ses, idFn(), "mode", U ("ENVIOS AL BUS"), juce::StringArray { "pre", "post", "sub" },
                                                     std::vector<double> {}, juce::StringArray { "PRE (pre-fader)", "POST (post-fader)", "SUBGRUP (sense nivell)" });
                mb->box.setTooltip (U ("Tots els envios que arriben a aquest bus: abans del fader, després, o com a subgrup "
                                   "(després del fader i del pan, a 0 dB: només ON)"));
                busModeBox = own (std::move (mb), gBus);
            }
            // GATE i DINÀMICA (amb un plugin al lloc, sense gràfic)
            // (Visualització -> Sense gràfics: cap gràfic, i l'RTA tampoc: és el fons del gràfic de l'EQ)
            const bool graphs = ! ses.noGraphs();
            dynControls ("gate", m32ui::gate, gGateHead, gGate);
            if (graphs && ses.model.getText (id, "gate/mdl") != mixer::kPluginModel) addAndMakeVisible (gateGraph);
            dynControls ("dyn", m32ui::dyn, gDynHead, gDyn);
            if (graphs && ses.model.getText (id, "dyn/mdl") != mixer::kPluginModel) addAndMakeVisible (dynGraph);
            // EQ
            own (std::make_unique<MToggle> (ses, idFn(), "eq/on", "EQ", m32ui::eq), gEqHead);
            if (graphs)
            {
                for (auto* b : { &rtaBtn, &rtaPosBtn }) { addAndMakeVisible (*b); gEqHead.push_back (b); }
                addAndMakeVisible (eqGraph);
            }
            eqControls (id);
            // ENVIAMENTS: una cel·la per envio (destí, nivell, presa, ON, treu) i "+ Envia a..."
            for (int t : ses.model.sendTargets (id))
            {
                const std::string p = ses.model.sendPath (id, t);
                const juce::Colour kc = kindColour (ses.model.kind (t));
                auto name = std::make_unique<juce::TextButton> (S (ses.model.name (t)));
                name->setColour (juce::TextButton::buttonColourId, kc.withAlpha (0.25f));
                name->setTooltip (U ("Obre ") + S (ses.model.name (t)));
                name->onClick = [this, t] { juce::MessageManager::callAsync ([this, t] { ses.select (t); }); };
                own (std::move (name), gSend);
                // a un bus, mana el mode del bus (PRE, POST o SUBGRUP: post-fader i post-pan a 0 dB, sense nivell, només ON);
                // a la resta, cada envio tria IN, PRE o POST
                const bool toBus = ses.model.kind (t) == Kind::Bus;
                const std::string mode = toBus ? ses.model.getText (t, "mode") : std::string();
                if (mode == "sub")
                {
                    auto l = std::make_unique<juce::Label> (juce::String(), U ("SUBGRUP · 0 dB"));
                    l->setJustificationType (juce::Justification::centred);
                    l->setFont (font (11.0f, true));
                    l->setColour (juce::Label::textColourId, kc);
                    l->setColour (juce::Label::outlineColourId, kc.withAlpha (0.5f));
                    l->setTooltip (U ("Subgrup: hi va el canal després del fader i del pan, a 0 dB. El nivell el porta el fader del canal."));
                    own (std::move (l), gSend);
                }
                else own (std::make_unique<MLevel> (ses, idFn(), p + "/lvl", kc), gSend);
                if (toBus)
                {
                    auto l = std::make_unique<juce::Label> (juce::String(), mode == "sub" ? U ("SUB") : mode == "pre" ? U ("PRE") : U ("POST"));
                    l->setJustificationType (juce::Justification::centred);
                    l->setFont (font (11.0f, true));
                    l->setColour (juce::Label::textColourId, dimText);
                    l->setTooltip (U ("El mode el tria el bus (a la pàgina del bus: ENVIOS AL BUS)"));
                    own (std::move (l), gSend);
                }
                else own (std::make_unique<MChoice> (ses, idFn(), p + "/tap", juce::String(), juce::StringArray { "in", "pre", "post" },
                                                     std::vector<double> {}, juce::StringArray { "IN", "PRE", "POST" }), gSend);
                own (std::make_unique<MToggle> (ses, idFn(), p + "/on", "ON", kc), gSend);
                auto rm = std::make_unique<juce::TextButton> (U ("×"));
                rm->setTooltip (U ("Treu l'envio"));
                rm->onClick = [this, id, t] { juce::MessageManager::callAsync ([this, id, t] { ses.model.removeSend (id, t); ses.changed(); }); };
                own (std::move (rm), gSend);
            }
            {
                auto box = std::make_unique<juce::ComboBox>();
                box->setTextWhenNothingSelected (U ("+ Envia a..."));
                for (int o : ses.model.stripIds())
                    if (ses.model.canSend (id, o)) box->addItem (kindName (ses.model.kind (o)) + "  " + S (ses.model.name (o)), o);
                if (box->getNumItems() == 0) box->setTextWhenNothingSelected (U ("(cap canal on enviar sense fer un bucle)"));
                auto* b = box.get();
                // (un envio nou neix a -oo: el puges tu)
                box->onChange = [this, b, id] { const int to = b->getSelectedId(); juce::MessageManager::callAsync ([this, id, to] { ses.model.addSend (id, to, -144.0f, mixer::TapPost); ses.changed(); }); };
                addSendBox = own (std::move (box), gSend);
            }
            // INSERTS: plugins (ON, nom -> finestra, amunt, treu) i "+ PLUGIN"
            for (int k = 0; k < ses.model.insertCount (id); ++k)
            {
                const std::string p = "ins/" + std::to_string (k);
                const std::string uid = ses.model.getText (id, p + "/uid");
                own (std::make_unique<MToggle> (ses, idFn(), p + "/on", "ON", juce::Colour (0xff9b7be0)), gIns);
                if (ses.model.getText (id, p + "/type") == "fx")
                {
                    // un efecte nostre: el nom obre la finestra amb els paràmetres
                    auto name = std::make_unique<juce::TextButton> (S (ses.model.getText (id, p + "/mdl")) + U ("  ·  ") + S (ses.model.getText (id, p + "/name")));
                    name->setColour (juce::TextButton::buttonColourId, wingAccent.withAlpha (0.22f));
                    name->setTooltip (U ("Efecte de Console Lab (WING): obre'n els paràmetres"));
                    name->onClick = [this, id, uid] { if (ses.openFx) ses.openFx (id, uid); };
                    own (std::move (name), gIns);
                }
                else
                {
                    const juce::String err = ses.rack->error (uid), note = ses.rack->note (uid);
                    const bool wrong = note.startsWith (U ("ATENCIÓ"));       // (s'ha obert un altre plugin: Waves)
                    auto name = std::make_unique<juce::TextButton> (S (ses.model.getText (id, p + "/name"))
                                                                    + (err.isNotEmpty() ? U (" (no s'obre)") : wrong ? U (" (⚠ un altre)") : juce::String()));
                    if (wrong) name->setColour (juce::TextButton::textColourOffId, juce::Colour (0xffe0412b));
                    name->setTooltip (err.isNotEmpty() ? err : U ("Obre la finestra del plugin") + U ("  ·  ") + S (ses.model.getText (id, p + "/maker")) + " " + S (ses.model.getText (id, p + "/format"))
                                                               + (note.isNotEmpty() ? U ("\n") + note : juce::String()));
                    name->onClick = [this, uid] { ses.rack->openEditor (uid); };
                    own (std::move (name), gIns);
                }
                // la seva latència (un efecte nostre: 0; un plugin: la que diu, a la freqüència de la targeta)
                const bool isFx = ses.model.getText (id, p + "/type") == "fx";
                own (std::make_unique<LatencyLabel> ([this, uid, isFx]
                {
                    if (isFx) return 0.0;
                    const auto* pl = ses.rack->find (uid);
                    return pl != nullptr && pl->rate > 0 ? 1000.0 * pl->latency() / pl->rate : -1.0;
                }), gInsLat);
                auto up = std::make_unique<juce::TextButton> (U ("▲"));
                up->setTooltip (U ("Abans (l'ordre dels inserts)"));
                up->setEnabled (k > 0);
                up->onClick = [this, id, k] { juce::MessageManager::callAsync ([this, id, k] { ses.model.moveInsert (id, k, k - 1); ses.changed(); }); };
                own (std::move (up), gIns);
                auto rm = std::make_unique<juce::TextButton> (U ("×"));
                rm->setTooltip (U ("Treu-lo"));
                rm->onClick = [this, id, k, uid] { juce::MessageManager::callAsync ([this, id, k, uid] { removeInsertSoftly (id, k, uid); }); };
                own (std::move (rm), gIns);
            }
            // la latència del canal (GATE / COMP i inserts encesos), al títol
            own (std::make_unique<LatencyLabel> ([this, id]
            {
                const double fs = ses.engine.sampleRate();
                return fs > 0 ? 1000.0 * ses.engine.stripLatency (id) / fs : 0.0;
            }, U ("latència del canal: ")), gInsTotal);
            {
                auto add = std::make_unique<juce::TextButton> ("+ PLUGIN");
                add->onClick = [this, id] { pluginMenu (id); };
                addPluginBtn = own (std::move (add), gIns);
                auto fx = std::make_unique<juce::TextButton> ("+ EFECTE");
                fx->setTooltip (U ("Un efecte de Console Lab: els del rack de la WING (reverbs, delays, modulació, EQ, dinàmica...)"));
                fx->onClick = [this, id] { fxMenu (id); };
                addFxBtn = own (std::move (fx), gInsAdd);
                if (ses.model.insertCount (id) == 0)
                    insNote = U ("Van després del COMP, abans del fader. La latència es compensa.")
                              + (ses.rack->known.getNumTypes() == 0 ? U ("\nEncara no hi ha plugins a la llista: Configuració → Cerca plugins...") : juce::String());
            }
            // DELAY: ON, el temps i els metres
            {
                auto on = std::make_unique<MToggle> (ses, idFn(), "dly/on", "DELAY", delayCol);
                on->setTooltip (U ("Retarda la tira després dels inserts, abans del pre-fader (els envios PRE i POST, les sortides). "
                                   "No es compensa: és per alinear micros o altaveus."));
                own (std::move (on), gDly);
                own (std::make_unique<DelayKnob> (ses, idFn()), gDly);
                own (std::make_unique<DelayInfo> (ses, idFn()), gDly);
            }
            // CANAL: PAN, MUTE i fader
            own (std::make_unique<MKnob> (ses, idFn(), "pan", "PAN", wingAccent, -100, 100, 0, "", false), gFader);
            own (std::make_unique<MToggle> (ses, idFn(), "mute", "MUTE", mute), gFader);
            own (std::make_unique<SoloButton> (ses, idFn()), gFader);
            addAndMakeVisible (fader);
            curves();
        }
        layoutContent();
    }

    // ---- Copiar i enganxar GATE (0), EQ (1) i COMP (2) ---------------------------------------------------
    static std::string sectionKey (int k) { return k == 0 ? "gate" : k == 1 ? "eq" : "dyn"; }
    static juce::String sectionName (int k) { return k == 0 ? juce::String ("GATE") : k == 1 ? juce::String ("EQ") : juce::String ("COMP"); }
    void pasteMenu (int k)
    {
        const std::string key = sectionKey (k);
        wing::JValue data; std::string from;
        juce::PopupMenu m;
        if (! sectionFromClipboard (key, data, from))
        {
            m.addItem (1, U ("No hi ha cap ") + sectionName (k) + U (" copiat: copia'l amb la icona del costat"), false);
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (pasteBtn[k].get()));
            return;
        }
        juce::String what = sectionName (k);
        if (key != "eq") if (const auto* dm = mixer::findDyn (mixer::Model::text (&data, "mdl"))) what += U (" · ") + S (mixer::shown::name (dm->name));
        if (mixer::Model::isPluginSlot (&data)) what += U (" · ") + S (mixer::Model::text (&data, "plugin/name"));
        m.addSectionHeader (what + U (" de ") + S (from));
        const auto ids = ses.model.stripIds();
        std::vector<int> chans, buses;
        for (int id : ids) { if (ses.model.kind (id) == Kind::Channel) chans.push_back (id); if (ses.model.kind (id) == Kind::Bus) buses.push_back (id); }
        m.addItem (1, U ("Enganxa'l a ") + S (ses.model.name (cur())));
        m.addSeparator();
        m.addItem (2, U ("A tots els canals (") + juce::String ((int) chans.size()) + ")", ! chans.empty());
        m.addItem (3, U ("A tots els busos (") + juce::String ((int) buses.size()) + ")", ! buses.empty());
        m.addItem (4, U ("A totes les tires (") + juce::String ((int) ids.size()) + ")");
        juce::PopupMenu one;
        for (size_t i = 0; i < ids.size(); ++i) one.addItem (100 + (int) i, kindName (ses.model.kind (ids[i])) + "  " + S (ses.model.name (ids[i])));
        m.addSubMenu (U ("A una tira"), one);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (pasteBtn[k].get()), [this, key, data, what, ids, chans, buses] (int r)
        {
            std::vector<int> to;
            if (r == 1) to = { cur() };
            else if (r == 2) to = chans;
            else if (r == 3) to = buses;
            else if (r == 4) to = ids;
            else if (r >= 100 && r - 100 < (int) ids.size()) to = { ids[(size_t) r - 100] };
            if (to.empty()) return;
            auto apply = [this, key, data, to]
            {
                for (int id : to) ses.model.pasteSection (id, key, data);
                ses.changed();
            };
            if (to.size() == 1) { apply(); return; }
            // a moltes tires alhora: primer ho pregunta (no es pot desfer)
            juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, U ("Enganxar a ") + juce::String ((int) to.size()) + U (" tires"),
                                                U ("Es canviarà el ") + what + U (" de ") + juce::String ((int) to.size()) + U (" tires. No es pot desfer."),
                                                U ("Enganxa"), U ("Cancel·la"), nullptr,
                                                juce::ModalCallbackFunction::create ([apply] (int ok) { if (ok != 0) apply(); }));
        });
    }

    // Els efectes nostres, per famílies (com la pàgina d'efectes de la WING)
    void fxMenu (int id)
    {
        juce::PopupMenu m;
        const auto& lib = fxkit::catalog();                      // (els de la WING i els circuits de fxkit)
        std::vector<std::string> fams;
        for (const auto& fm : lib) if (mixer::shown::fx (fm) && std::find (fams.begin(), fams.end(), fm.family) == fams.end()) fams.push_back (fm.family);
        for (const auto& f : fams)
        {
            juce::PopupMenu sub;
            for (size_t k = 0; k < lib.size(); ++k)
            {
                if (lib[k].family != f || ! mixer::shown::fx (lib[k])) continue;
                sub.addItem ((int) k + 1, S (lib[k].code) + U ("  ·  ") + S (lib[k].name) + (! lib[k].emulated ? U ("  (encara no s'emula: passa el so)") : juce::String()));
            }
            m.addSubMenu (S (f), sub);
        }
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (addFxBtn), [this, id] (int r)
        {
            if (r <= 0 || r > (int) fxkit::catalog().size()) return;
            const std::string uid = juce::Uuid().toString().toStdString();
            if (ses.model.addFxInsert (id, uid, fxkit::catalog()[(size_t) r - 1].code) < 0) return;
            ses.changed();
            if (ses.openFx) ses.openFx (id, uid);
        });
    }

    // Treu un insert sense clic: si és encès, primer l'apaga (el motor el fon cap al sec, kFadeMs) i el treu una mica
    // després (pel uid: mentrestant l'ordre pot haver canviat)
    void removeInsertSoftly (int id, int k, const std::string& uid)
    {
        const std::string p = "ins/" + std::to_string (k);
        if (uid.empty() || ! ses.model.getFlag (id, p + "/on"))
        {
            ses.model.removeInsert (id, k);
            ses.changed();
            return;
        }
        ses.model.setFlagAlone (id, p + "/on", false);           // (només aquesta: no és un moviment del gang)
        ses.changed();
        juce::Component::SafePointer<StripPage> sp (this);
        juce::Timer::callAfterDelay (150, [sp, id, uid]
        {
            if (sp == nullptr) return;
            auto& m = sp->ses.model;
            for (int j = 0; j < m.insertCount (id); ++j)
                if (m.getText (id, "ins/" + std::to_string (j) + "/uid") == uid) { m.removeInsert (id, j); sp->ses.changed(); return; }
        });
    }

    // "+ PLUGIN": la finestra amb la cerca, els fabricants i els plugins (PluginBrowser.h). Una sola; si ja és oberta,
    // passa a ser per a aquest canal.
    // slot "gate" / "dyn": el plugin va en aquest lloc (en lloc del model de dinàmica), no als inserts
    void pluginMenu (int id, const std::string& slot = {})
    {
        browser.reset();
        const juce::String where = slot.empty() ? U ("Afegeix un plugin") : slot == "gate" ? U ("Plugin al GATE") : U ("Plugin a la DINÀMICA");
        browser = std::make_unique<PluginBrowserWindow> (where + U ("  ·  ") + S (ses.model.name (id)), *ses.rack, *ses.settings,
            [this, id, slot] (const juce::PluginDescription& d)
            {
                if (slot.empty()) ses.model.addInsert (id, PluginRack::fieldsFor (d));
                else ses.model.setDynPlugin (id, slot, PluginRack::fieldsFor (d));
                ses.changed();
                juce::MessageManager::callAsync ([this] { browser.reset(); });
            },
            [this] { juce::MessageManager::callAsync ([this] { browser.reset(); }); });
    }

    // ---- Disposició ---------------------------------------------------------------------------------------
    static void grid (const std::vector<juce::Component*>& cs, juce::Rectangle<int> a, int cols, int h)
    {
        if (cs.empty() || cols <= 0) return;
        const int w = a.getWidth() / cols;
        for (size_t k = 0; k < cs.size(); ++k)
        {
            juce::Rectangle<int> cell (a.getX() + (int) (k % (size_t) cols) * w, a.getY() + (int) (k / (size_t) cols) * h, w, h);
            if (dynamic_cast<juce::Button*> (cs[k]) != nullptr) cell = cell.withSizeKeepingCentre (w - 8, std::min (24, h));   // (un botó, de l'alçada d'un botó)
            cs[k]->setBounds (cell);
        }
    }
    // Controls d'un model de dinàmica: una graella a baix, i el que queda per al gràfic
    static juce::Rectangle<int> knobGrid (const std::vector<juce::Component*>& cs, juce::Rectangle<int> a, int cols)
    {
        const int n = (int) cs.size();
        if (n == 0) return a;
        const int rows = (n + cols - 1) / cols;
        const int kh = juce::jlimit (40, 56, (a.getHeight() - 90) / rows);
        auto g = a.removeFromBottom (std::min (a.getHeight() - 40, rows * kh));
        grid (cs, g, cols, kh);
        return a;
    }
    // Sense gràfics: una graella centrada que omple l'espai (cada cel·la, fins a maxH); els potenciòmetres, grans. Els
    // botons i els desplegables, de la seva alçada, al mig de la cel·la.
    static void bigGrid (const std::vector<juce::Component*>& cs, juce::Rectangle<int> a, int cols, int maxH)
    {
        if (cs.empty() || cols <= 0) return;
        const int rows = ((int) cs.size() + cols - 1) / cols;
        const int h = juce::jlimit (40, maxH, a.getHeight() / rows);
        const int w = std::min (a.getWidth() / cols, maxH);
        const int x0 = a.getX() + (a.getWidth() - w * cols) / 2;
        for (size_t k = 0; k < cs.size(); ++k)
        {
            const juce::Rectangle<int> cell (x0 + (int) (k % (size_t) cols) * w, a.getY() + (int) (k / (size_t) cols) * h, w, h);
            if (auto* kn = dynamic_cast<Knob*> (cs[k])) { kn->setBig (h >= 80); kn->setBounds (cell.reduced (4, 3)); }
            else if (dynamic_cast<juce::Button*> (cs[k]) != nullptr) cs[k]->setBounds (cell.withSizeKeepingCentre (w - 14, 30));
            else cs[k]->setBounds (cell.withSizeKeepingCentre (w - 10, std::min (h, 44)));
        }
    }
    void layoutContent()
    {
        if (cur() < 0) return;
        // ENTRADA: ST, Ø, LC, HC; les entrades; TRIM, LO CUT, HI CUT
        {
            auto a = boxIn.reduced (8).withTrimmedTop (22);
            auto tg = a.removeFromTop (26);
            const int w = tg.getWidth() / 4;
            for (int k = 0; k < 4 && k < (int) gIn.size(); ++k) gIn[(size_t) k]->setBounds (tg.removeFromLeft (w).reduced (2, 0));
            a.removeFromTop (6);
            size_t k = 4;
            const int nIn = ses.model.stereo (cur()) ? 2 : 1;
            for (int i = 0; i < nIn && k < gIn.size(); ++i, ++k) gIn[k]->setBounds (a.removeFromTop (40));
            a.removeFromTop (6);
            std::vector<juce::Component*> kn (gIn.begin() + (long) k, gIn.end());
            grid (kn, a.removeFromTop (64), 3, 64);
            a.removeFromTop (10);
            if (busModeBox != nullptr) busModeBox->setBounds (a.removeFromTop (42));
        }
        // GATE / DINÀMICA: el botó i el model a dalt, el gràfic al mig, els controls a baix
        const bool graphs = ! ses.noGraphs();
        auto dynBox = [this, graphs] (juce::Rectangle<int> box, std::vector<juce::Component*>& head, std::vector<juce::Component*>& knobs, DynGraph& gph, int cols,
                                      const char* slot)
        {
            auto a = box.reduced (8).withTrimmedTop (22);
            auto h = a.removeFromTop (26);
            if (head.size() >= 2) { head[0]->setBounds (h.removeFromLeft (70)); h.removeFromLeft (6); head[1]->setBounds (h); }
            a.removeFromTop (6);
            const bool plugin = ses.model.getText (cur(), std::string (slot) + "/mdl") == mixer::kPluginModel;
            if (! graphs && ! plugin)                                 // sense gràfic: els controls ocupen tota la caixa, més grans
            {
                a.removeFromTop (4);
                bigGrid (knobs, a, cols, 120);
                return;
            }
            if (plugin)                                               // un plugin al lloc: el nom (obre la finestra), gran
            {
                if (! knobs.empty()) knobs[0]->setBounds (a.removeFromTop (40));
                a.removeFromTop (4);
                if (knobs.size() > 1) knobs[1]->setBounds (a.removeFromTop (40));
                return;
            }
            auto g = knobGrid (knobs, a, cols);
            g.removeFromRight (12);
            const int s = std::min (g.getWidth(), g.getHeight());
            gph.setBounds (g.withSizeKeepingCentre (s, s));
            gph.setVisible (s >= 40);
        };
        dynBox (boxGate, gGateHead, gGate, gateGraph, 3, "gate");
        dynBox (boxDyn, gDynHead, gDyn, dynGraph, 4, "dyn");
        // EQ: botó, gràfic i una columna per banda (tipus, G, F, Q)
        {
            auto a = boxEq.reduced (8).withTrimmedTop (22);
            if (! gEqHead.empty())
            {
                auto h = a.removeFromTop (26);
                gEqHead[0]->setBounds (h.removeFromLeft (70));
                if (gEqHead.size() >= 3)                                       // (RTA i POST EQ: només amb el gràfic)
                {
                    gEqHead[2]->setBounds (h.removeFromRight (64));
                    h.removeFromRight (4);
                    gEqHead[1]->setBounds (h.removeFromRight (48));
                }
            }
            a.removeFromTop (6);
            if (! graphs)
            {
                // sense gràfic: els botons de les bandes, grans; a sota, els botons i desplegables de la triada, i a sota
                // de tot, els seus potenciòmetres, grans
                auto chips = a.removeFromTop (34);
                for (auto* c : gEqChips) c->setBounds (chips.removeFromLeft (44).withTrimmedRight (4));
                a.removeFromTop (12);
                if (gEq.size() == 1) gEq[0]->setBounds (a.removeFromTop (40));                         // (sense bandes: el text)
                else if (! gEq.empty())
                {
                    std::vector<juce::Component*> small, knobs;
                    for (auto* c : gEq) (dynamic_cast<Knob*> (c) != nullptr ? knobs : small).push_back (c);
                    auto row = a.removeFromTop (44);
                    int units = 0, fixed = 0;
                    auto btnW = [] (juce::Component* c) { return dynamic_cast<MToggle*> (c) != nullptr ? 60 : dynamic_cast<juce::TextButton*> (c) != nullptr ? 34 : 0; };
                    for (auto* c : small) { fixed += btnW (c) + 6; units += btnW (c) > 0 ? 0 : 1; }
                    const int u = std::min (170, std::max (0, row.getWidth() - fixed) / std::max (1, units));
                    for (auto* c : small)
                    {
                        const int bw = btnW (c);
                        auto cell = row.removeFromLeft (bw > 0 ? bw : u);
                        row.removeFromLeft (6);
                        c->setBounds (bw > 0 ? cell.withSizeKeepingCentre (cell.getWidth(), 30) : cell);
                    }
                    a.removeFromTop (14);
                    bigGrid (knobs, a, std::max (1, (int) knobs.size()), 140);
                }
            }
            else
            {
                // a baix: els botons de les bandes i els controls de la triada; la resta, el gràfic
                auto ctl = a.removeFromBottom (std::min (a.getHeight() / 2, 66));
                auto chips = a.removeFromBottom (22);
                eqGraph.setBounds (a.withTrimmedBottom (4));
                for (auto* c : gEqChips) { c->setBounds (chips.removeFromLeft (26).withTrimmedRight (3)); }
                ctl.removeFromTop (4);
                if (gEq.size() == 1) gEq[0]->setBounds (ctl);                       // (sense bandes: el text)
                else if (! gEq.empty())
                {
                    // ON, DIN, AUTO i × d'amplada fixa; FORMA i PENDENT, desplegables (3 parts); FREQ, GUANY, Q, RANG i
                    // LLINDAR, potenciòmetres (2 parts)
                    auto btnW = [] (juce::Component* c) { return dynamic_cast<MToggle*> (c) != nullptr ? 44 : dynamic_cast<juce::TextButton*> (c) != nullptr ? 26 : 0; };
                    int units = 0, fixed = 0;
                    for (auto* c : gEq) { fixed += btnW (c); units += btnW (c) > 0 ? 0 : dynamic_cast<MChoice*> (c) != nullptr ? 3 : 2; }
                    const int u = std::max (0, ctl.getWidth() - fixed) / std::max (1, units);
                    for (auto* c : gEq)
                    {
                        const int bw = btnW (c);
                        const int w = bw > 0 ? bw : dynamic_cast<MChoice*> (c) != nullptr ? 3 * u : 2 * u;
                        auto cell = ctl.removeFromLeft (w).reduced (2, 0);
                        c->setBounds (bw > 0 ? cell.withSizeKeepingCentre (cell.getWidth(), 24) : cell);
                    }
                }
            }
        }
        // ENVIAMENTS: cel·les de 5 controls (nom, nivell, presa, ON, ×) i el "+"
        {
            auto a = boxSend.reduced (8).withTrimmedTop (24);
            const int cellW = 124, cellH = 96, cols = std::max (1, a.getWidth() / cellW);
            const int n = gSend.empty() ? 0 : (int) (gSend.size() - 1) / 5;
            for (int c = 0; c < n; ++c)
            {
                auto cell = juce::Rectangle<int> (a.getX() + (c % cols) * cellW, a.getY() + (c / cols) * cellH, cellW - 6, cellH - 6);
                gSend[(size_t) c * 5]->setBounds (cell.removeFromTop (22));
                cell.removeFromTop (3);
                gSend[(size_t) c * 5 + 1]->setBounds (cell.removeFromTop (24));
                cell.removeFromTop (3);
                auto row = cell.removeFromTop (24);
                gSend[(size_t) c * 5 + 2]->setBounds (row.removeFromLeft (58));
                row.removeFromLeft (3);
                gSend[(size_t) c * 5 + 4]->setBounds (row.removeFromRight (24));
                row.removeFromRight (3);
                gSend[(size_t) c * 5 + 3]->setBounds (row);
            }
            if (addSendBox != nullptr)
                addSendBox->setBounds (juce::Rectangle<int> (a.getX() + (n % cols) * cellW, a.getY() + (n / cols) * cellH, std::min (a.getWidth(), cellW * 2 - 6), 24));
        }
        // INSERTS: una fila per plugin (ON, nom, latència, ▲, ×) i el "+"; la latència del canal, al títol
        {
            if (! gInsTotal.empty()) gInsTotal[0]->setBounds (boxIns.reduced (8, 5).removeFromTop (16).removeFromRight (200));
            auto a = boxIns.reduced (8).withTrimmedTop (24);
            const int n = gIns.empty() ? 0 : (int) (gIns.size() - 1) / 4;
            for (int k = 0; k < n; ++k)
            {
                auto row = a.removeFromTop (26);
                a.removeFromTop (4);
                gIns[(size_t) k * 4]->setBounds (row.removeFromLeft (40));
                row.removeFromLeft (4);
                gIns[(size_t) k * 4 + 3]->setBounds (row.removeFromRight (26));
                row.removeFromRight (2);
                gIns[(size_t) k * 4 + 2]->setBounds (row.removeFromRight (26));
                row.removeFromRight (4);
                if ((size_t) k < gInsLat.size()) { gInsLat[(size_t) k]->setBounds (row.removeFromRight (58)); row.removeFromRight (6); }
                gIns[(size_t) k * 4 + 1]->setBounds (row);
            }
            {
                auto row = a.removeFromTop (26);
                if (addPluginBtn != nullptr) addPluginBtn->setBounds (row.removeFromLeft (110));
                row.removeFromLeft (6);
                if (addFxBtn != nullptr) addFxBtn->setBounds (row.removeFromLeft (110));
            }
            a.removeFromTop (6);
            insNoteArea = a.removeFromTop (48);
        }
        // DELAY
        if (gDly.size() >= 3)
        {
            auto a = boxDly.reduced (8).withTrimmedTop (24);
            gDly[0]->setBounds (a.removeFromTop (26));
            a.removeFromTop (8);
            gDly[1]->setBounds (a.removeFromTop (64).withSizeKeepingCentre (80, 64));
            a.removeFromTop (4);
            gDly[2]->setBounds (a.removeFromTop (16));
        }
        // CANAL
        {
            auto a = boxFader.reduced (8).withTrimmedTop (22);
            if (gFader.size() >= 3)
            {
                gFader[0]->setBounds (a.removeFromTop (64).withSizeKeepingCentre (80, 64));
                a.removeFromTop (4);
                gFader[2]->setBounds (a.removeFromTop (24).reduced (4, 0));       // SOLO
                a.removeFromTop (4);
                gFader[1]->setBounds (a.removeFromTop (24).reduced (4, 0));       // MUTE
            }
            a.removeFromTop (8);
            dbArea = a.removeFromBottom (16);
            // el fader (amb l'escala a l'esquerra) i el mesurador enganxat a la dreta, junts i al mig (com a CANALS)
            a = a.withSizeKeepingCentre (std::min (a.getWidth(), 72), a.getHeight());
            meterArea = a.removeFromRight (12);
            a.removeFromRight (1);
            fader.setBounds (a);
        }
        repaint();
    }

    juce::ComboBox stripBox;
    juce::TextButton moveBtn[2];
    std::unique_ptr<IconButton> copyBtn[3], pasteBtn[3];
    juce::Label title;
    juce::TextEditor nameEd;
    juce::TextButton stereoBtn, delBtn, copyStripBtn, pasteStripBtn, colourBtn, strongBtn, safeBtn, gangBtn;
    juce::Slider fader;
    DynGraph gateGraph, dynGraph;
    EqGraph eqGraph;
    struct EqDesign { mixer::pq::Sos s[mixer::pq::kMaxSos]; int n = 0; bool on = true; };
    std::vector<EqDesign> eqDesign;                          // (les bandes, en biquads, per al gràfic; amb el guany d'ara)
    std::vector<EqDesign> eqLo, eqHi;                        // (les dinàmiques: al guany de la banda i al guany + rang)
    std::vector<float> eqLive;                               // (la variació d'ara de cada banda dinàmica, del motor)
    double eqRate = 48000.0;
    int eqSel = -1;                                          // la banda triada (els controls de sota)
    std::vector<juce::Component*> gEqChips;
    m32::Biquad lcCurve, hcCurve;
    mixer::DynSlotCfg gateCfg, dynCfg;
    std::vector<std::unique_ptr<juce::Component>> comps;
    std::vector<Bound*> bound;
    std::vector<juce::Component*> gIn, gGateHead, gGate, gEqHead, gEq, gDynHead, gDyn, gSend, gIns, gInsAdd, gFader, gBus, gInsLat, gInsTotal, gDly;
    juce::Component* addSendBox = nullptr;
    juce::Component* addPluginBtn = nullptr;
    juce::Component* addFxBtn = nullptr;
    juce::Component* busModeBox = nullptr;
    juce::Rectangle<int> boxIn, boxGate, boxEq, boxDyn, boxSend, boxIns, boxDly, boxFader, meterArea, dbArea, insNoteArea;
    juce::String insNote;
    std::string built, comboSig;
    float hold = 0, holdR = 0, inLevel = 0, dynGr = 0, gateGr = 0;
    bool updating = false;
    static constexpr int kPlugPick = 9000, kPlugNow = 9001;      // (al desplegable del GATE / COMP: triar un plugin, el que hi ha)
    std::unique_ptr<PluginBrowserWindow> browser;              // (l'últim: es tanca abans que la resta)
};

// ============================================================================================================
// E/S: les entrades de cada tira i què surt per cada sortida física
// ============================================================================================================
class IoPage : public Page
{
public:
    explicit IoPage (Session& s) : Page (s)
    {
        inView.setViewedComponent (&inContent, false);
        outView.setViewedComponent (&outContent, false);
        addAndMakeVisible (inView);
        addAndMakeVisible (outView);
    }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (bg);
        drawBox (g, boxIn, U ("ENTRADES: les entrades físiques de cada canal"), m32ui::input);
        drawBox (g, boxOut, U ("SORTIDES FÍSIQUES: què surt per cada una"), wingAccent);
        drawBox (g, boxMon, U ("MONITOR: el que se sent als cascos (els SOLO o, sense cap solo, la font)"), soloCol);
        if (monitorOuts (ses.model).isEmpty())
        {
            g.setColour (dimText); g.setFont (font (11.0f));
            g.drawFittedText (U ("Encara no surt enlloc: tria MONITOR L i MONITOR R a dues sortides de dalt."), monNote, juce::Justification::centredLeft, 1);
        }
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (8, 6);
        boxIn = r.removeFromLeft (r.getWidth() / 2 - 3);
        r.removeFromLeft (6);
        boxMon = r.removeFromBottom (168);
        r.removeFromBottom (6);
        boxOut = r;
        inView.setBounds (boxIn.reduced (8).withTrimmedTop (24));
        outView.setBounds (boxOut.reduced (8).withTrimmedTop (24));
        layout();
    }
    void sync() override
    {
        std::string sig = std::to_string (ses.inChoices()) + "/" + std::to_string (ses.outChoices());
        for (int id : ses.model.stripIds()) sig += "," + std::to_string (id) + ses.model.name (id) + (ses.model.stereo (id) ? "s" : "m");
        if (sig != built) { built = sig; rebuild(); }
        for (auto* b : bound) b->refresh();
        updating = true;
        for (size_t k = 0; k < outBoxes.size(); ++k)
        {
            int sel = 1;
            if (const auto* o = ses.model.findOut ((int) k))
            {
                const int strip = (int) mixer::Model::num (o, "strip", -1), tap = mixer::tapOf (mixer::Model::text (o, "tap")), side = mixer::Model::text (o, "side") == "R" ? 1 : 0;
                for (size_t i = 0; i < codes.size(); ++i) if (codes[i].strip == strip && codes[i].tap == tap && codes[i].side == side) sel = (int) i + 1;
            }
            if (! outBoxes[k]->isPopupActive()) outBoxes[k]->setSelectedId (sel, juce::dontSendNotification);
        }
        updating = false;
        repaint (boxMon);
    }

private:
    struct Code { int strip, tap, side; };
    void rebuild()
    {
        for (auto& c : monComps) removeChildComponent (c.get());
        monComps.clear();
        bound.clear(); inRows.clear(); inContent.removeAllChildren();
        outBoxes.clear(); outLabels.clear(); outContent.removeAllChildren(); codes.clear(); items.clear();
        juce::StringArray phys { U ("—") };
        std::vector<double> vals { -1.0 };
        for (int k = 0; k < ses.inChoices(); ++k) { phys.add ("IN " + juce::String (k + 1)); vals.push_back (k); }
        for (int id : ses.model.stripIds())
        {
            auto l = std::make_unique<juce::Label> (juce::String(), kindName (ses.model.kind (id)) + "  " + S (ses.model.name (id)));
            l->setColour (juce::Label::textColourId, kindColour (ses.model.kind (id)));
            inContent.addAndMakeVisible (*l);
            inRows.push_back (std::move (l));
            for (const char* side : { "in/l", "in/r" })
            {
                const bool use = std::string (side) == "in/l" || ses.model.stereo (id);
                auto c = std::make_unique<MChoice> (ses, [id] { return id; }, side, juce::String(), phys, vals);
                bound.push_back (c.get());
                if (use) inContent.addAndMakeVisible (*c); else inContent.addChildComponent (*c);
                inRows.push_back (std::move (c));
            }
        }
        items.add (U ("—")); codes.push_back ({ -1, 0, 0 });
        items.add ("MONITOR L"); codes.push_back ({ mixer::kMonitorId, mixer::TapPost, 0 });
        items.add ("MONITOR R"); codes.push_back ({ mixer::kMonitorId, mixer::TapPost, 1 });
        for (int id : ses.model.stripIds())
        {
            const juce::String n = S (ses.model.name (id));
            const bool st = ses.model.stereo (id);
            items.add (n + "  post L"); codes.push_back ({ id, mixer::TapPost, 0 });
            items.add (n + "  post R"); codes.push_back ({ id, mixer::TapPost, 1 });
            items.add (n + (st ? "  pre L" : "  pre")); codes.push_back ({ id, mixer::TapPre, 0 });
            if (st) { items.add (n + "  pre R"); codes.push_back ({ id, mixer::TapPre, 1 }); }
            items.add (n + (st ? "  entrada L" : "  entrada")); codes.push_back ({ id, mixer::TapInput, 0 });
            if (st) { items.add (n + "  entrada R"); codes.push_back ({ id, mixer::TapInput, 1 }); }
        }
        for (int k = 0; k < ses.outChoices(); ++k)
        {
            auto l = std::make_unique<juce::Label> (juce::String(), "OUT " + juce::String (k + 1));
            l->setColour (juce::Label::textColourId, dimText);
            outContent.addAndMakeVisible (*l);
            outLabels.push_back (std::move (l));
            auto b = std::make_unique<juce::ComboBox>();
            for (int i = 0; i < items.size(); ++i) b->addItem (items[i], i + 1);
            auto* raw = b.get();
            b->onChange = [this, raw, k]
            {
                const int i = raw->getSelectedId() - 1;
                if (i < 0 || updating) return;
                const auto c = codes[(size_t) i];
                if (c.strip == -1) ses.model.clearOut (k); else ses.model.setOut (k, c.strip, c.tap, c.side);   // (-1: "—"; el monitor és kMonitorId = -2)
                ses.changed();
            };
            outContent.addAndMakeVisible (*b);
            outBoxes.push_back (std::move (b));
        }
        // MONITOR: la font sense solo, PFL / AFL, EXCLUSIU, MONO, DIM i el nivell
        {
            const IdFn mon = [] { return mixer::kMonitorId; };
            juce::StringArray srcNames { U ("—") };
            std::vector<double> srcIds { -1.0 };
            for (int id : ses.model.stripIds()) { srcNames.add (kindName (ses.model.kind (id)) + "  " + S (ses.model.name (id))); srcIds.push_back (id); }
            const juce::StringArray taps { "pre", "post" }, tapNames { "PFL (pre-fader)", "AFL (post-fader)" };
            auto add = [this] (std::unique_ptr<juce::Component> c)
            {
                if (auto* b = dynamic_cast<Bound*> (c.get())) bound.push_back (b);
                addAndMakeVisible (*c);
                monComps.push_back (std::move (c));
            };
            add (std::make_unique<MChoice> (ses, mon, "src", U ("FONT SENSE SOLO"), juce::StringArray(), srcIds, srcNames));
            add (std::make_unique<MChoice> (ses, mon, "chTap", U ("SOLO DELS CANALS"), taps, std::vector<double> {}, tapNames));
            add (std::make_unique<MChoice> (ses, mon, "busTap", U ("SOLO DE BUSOS · MAINS · MATRIUS"), taps, std::vector<double> {}, tapNames));
            add (std::make_unique<MToggle> (ses, mon, "excl", "EXCLUSIU", soloCol));
            add (std::make_unique<MToggle> (ses, mon, "mono", "MONO", soloCol));
            add (std::make_unique<MToggle> (ses, mon, "dim", "DIM", wingAccent));
            add (std::make_unique<MKnob> (ses, mon, "dimDb", "DIM", wingAccent, -40, 0, -20, "dB", false));
            add (std::make_unique<MKnob> (ses, mon, "lvl", "NIVELL", soloCol, -60, 10, 0, "dB", false));
            if (auto* b = dynamic_cast<juce::TextButton*> (monComps[3].get())) b->setTooltip (U ("Encendre un solo apaga els altres"));
        }
        layout();
    }
    void layout()
    {
        const int wi = std::max (300, inView.getWidth() - 14);
        int y = 0;
        for (size_t k = 0; k + 2 < inRows.size(); k += 3)
        {
            inRows[k]->setBounds (0, y, wi - 240, 26);
            inRows[k + 1]->setBounds (wi - 236, y + 1, 112, 24);
            inRows[k + 2]->setBounds (wi - 118, y + 1, 112, 24);
            y += 30;
        }
        inContent.setSize (wi, y);
        const int wo = std::max (300, outView.getWidth() - 14);
        y = 0;
        for (size_t k = 0; k < outBoxes.size(); ++k)
        {
            outLabels[k]->setBounds (0, y, 70, 26);
            outBoxes[k]->setBounds (74, y + 1, std::min (360, wo - 74), 24);
            y += 30;
        }
        outContent.setSize (wo, y);
        // MONITOR: els tres desplegables a dalt; els botons i els potenciòmetres a baix
        if (monComps.size() >= 8)
        {
            auto a = boxMon.reduced (10).withTrimmedTop (22);
            auto row = a.removeFromTop (42);
            const int w = row.getWidth() / 3;
            for (int k = 0; k < 3; ++k) monComps[(size_t) k]->setBounds (row.removeFromLeft (w).reduced (4, 0));
            a.removeFromTop (6);
            auto row2 = a.removeFromTop (64);
            monNote = a;
            for (int k = 3; k < 6; ++k) { monComps[(size_t) k]->setBounds (row2.removeFromLeft (92).withSizeKeepingCentre (84, 24)); row2.removeFromLeft (4); }
            for (int k = 6; k < 8; ++k) { monComps[(size_t) k]->setBounds (row2.removeFromLeft (80)); row2.removeFromLeft (4); }
        }
    }
    juce::Rectangle<int> boxIn, boxOut, boxMon, monNote;
    std::vector<std::unique_ptr<juce::Component>> monComps;
    juce::Viewport inView, outView;
    juce::Component inContent, outContent;
    std::vector<std::unique_ptr<juce::Component>> inRows;
    std::vector<Bound*> bound;
    std::vector<std::unique_ptr<juce::ComboBox>> outBoxes;
    std::vector<std::unique_ptr<juce::Label>> outLabels;
    juce::StringArray items;
    std::vector<Code> codes;
    std::string built;
    bool updating = false;
};

// ============================================================================================================
// Un efecte nostre (insert): la finestra és la de fxkit (compartida amb M32Emu), lligada a l'escena (ins/<k>/<clau>).
// L'insert es busca pel uid (l'ordre pot canviar mentre la finestra és oberta).
// ============================================================================================================
inline fxkit::ui::Binding fxBinding (Session& ses, int strip, const std::string& uid)
{
    auto index = [&ses, strip, uid]
    {
        for (int i = 0; i < ses.model.insertCount (strip); ++i) if (ses.model.getText (strip, "ins/" + std::to_string (i) + "/uid") == uid) return i;
        return -1;
    };
    auto base = [index] { return "ins/" + std::to_string (index()) + "/"; };
    fxkit::ui::Binding b;
    b.showModel = [] (const fxkit::Info& i) { return mixer::shown::fx (i); };
    b.state = [&ses, strip, index] () -> const wing::JValue*
    {
        const int k = index();
        const wing::JValue* s = ses.model.strip (strip);
        const wing::JValue* ins = s != nullptr ? s->child ("ins") : nullptr;
        return k >= 0 && ins != nullptr && k < (int) ins->items.size() ? &ins->items[(size_t) k] : nullptr;
    };
    b.set = [&ses, strip, index, base] (const std::string& key, const wing::JValue& v)
    {
        if (index() < 0) return;
        const std::string path = base() + key;
        if (v.type == wing::JValue::Bool) ses.model.setFlag (strip, path, v.boolean());
        else if (v.type == wing::JValue::Number) ses.model.setNum (strip, path, v.number (0.0));
        else ses.model.setText (strip, path, v.str());
        ses.changed();
    };
    b.setModel = [&ses, strip, index] (const std::string& code) { if (ses.model.setFxModel (strip, index(), code)) ses.changed(); };
    b.unit = [&ses, uid] () -> fxkit::Unit* { auto* fx = ses.fxRack.find (uid); return fx != nullptr ? &fx->unit : nullptr; };
    b.where = [&ses, strip, index] { return "INSERT " + std::to_string (index() + 1) + "  ·  " + ses.model.name (strip); };
    b.isOn = [&ses, strip, base] { return ses.model.getFlag (strip, base() + "on"); };
    b.setOn = [&ses, strip, index, base] (bool on) { if (index() >= 0) { ses.model.setFlag (strip, base() + "on", on); ses.changed(); } };
    return b;
}

// ============================================================================================================
// MONITOR (a la barra de dalt): SOLO (s'encén si n'hi ha algun; clic: els treu), DIM, el nivell, el mesurador i on surt
// ============================================================================================================
// LATÈNCIA (a la barra de dalt): el total de l'entrada a la sortida i, a sota, de què surt: la targeta (entrada i
// sortida, cadascuna amb el seu buffer, la latència del dispositiu i el marge de seguretat; amb dues targetes
// diferents, JUCE hi afegeix un buffer per sincronitzar-les) i el mesclador (plugins, 1176 i la compensació).
// En vermell si passa de 10 ms. (--latency-info: la de la targeta de la configuració, sense obrir el mesclador.)
class LatencyBar : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit LatencyBar (Session& s) : ses (s) {}
    void tick()
    {
        const double fs = ses.engine.sampleRate();
        const double mix = fs > 0 ? 1000.0 * ses.engine.latency() / fs : 0.0;
        double cardIn = -1.0, cardOut = -1.0, buf = 0.0;
        juce::String dev;
        if (auto* d = ses.dm.getCurrentAudioDevice())
            if (const double r = d->getCurrentSampleRate(); r > 0)
            {
                cardIn = 1000.0 * d->getInputLatencyInSamples() / r;
                cardOut = 1000.0 * d->getOutputLatencyInSamples() / r;
                buf = 1000.0 * d->getCurrentBufferSizeSamples() / r;
                dev = d->getName();
            }
        // quants plugins (VST3 / AU) i efectes nostres hi ha encesos als inserts
        int plugs = 0, fx = 0;
        for (int id : ses.model.stripIds())
        {
            for (const char* sl : { "gate", "dyn" })                    // (un plugin al lloc GATE / COMP)
                if (ses.model.getText (id, std::string (sl) + "/mdl") == mixer::kPluginModel && ses.model.getFlag (id, std::string (sl) + "/on")) ++plugs;
            for (int k = 0; k < ses.model.insertCount (id); ++k)
            {
                const std::string p = "ins/" + std::to_string (k);
                if (! ses.model.getFlag (id, p + "/on")) continue;
                if (ses.model.getText (id, p + "/type") == "fx") ++fx; else ++plugs;
            }
        }
        if (mix == mixMs && cardIn == inMs && cardOut == outMs && plugs == nPlugs && fx == nFx && buf == bufMs) return;
        bufMs = buf;
        mixMs = mix; inMs = cardIn; outMs = cardOut; nPlugs = plugs; nFx = fx;
        const juce::String inserts = juce::String (plugs) + (plugs == 1 ? U (" plugin") : U (" plugins")) + U (" (VST3 / AU) i ")
                                     + juce::String (fx) + (fx == 1 ? U (" efecte nostre") : U (" efectes nostres")) + U (" encesos als inserts");
        setTooltip (cardIn < 0.0 ? U ("Sense targeta. Mesclador (plugins i compensació): ") + latui::text (mixMs) + "\n" + inserts
                                 : U ("De l'entrada a la sortida: ") + latui::text (total()) + U ("\nTargeta (") + dev + U ("): entrada ") + latui::text (inMs)
                                       + U (" + sortida ") + latui::text (outMs) + U (" (cadascuna: el buffer, ") + latui::text (bufMs)
                                       + U (", i la del dispositiu, tal com la diu el driver: entrada ") + latui::text (std::max (0.0, inMs - bufMs))
                                       + U (", sortida ") + latui::text (std::max (0.0, outMs - bufMs))
                                       + U (")\nMesclador (plugins, efectes amb latència i compensació, fins a les sortides i el monitor): ")
                                       + latui::text (mixMs) + "\n" + inserts);
        repaint();
    }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (panel);
        g.fillRoundedRectangle (r, 4.0f);
        auto a = getLocalBounds().reduced (8, 2);
        auto top = a.removeFromTop (a.getHeight() / 2 + 1);
        const double main = inMs < 0.0 ? mixMs : total();
        g.setColour (dimText);
        g.setFont (font (10.0f, true));
        g.drawText (U ("LATÈNCIA"), top, juce::Justification::centredLeft);
        g.setColour (main > latui::kRedMs ? meterClip : text);
        g.setFont (font (13.0f, true));
        g.drawText (latui::text (main), top, juce::Justification::centredRight);
        // a sota, de què surt: la targeta (entrada + sortida, amb el buffer) i el mesclador
        // (els plugins i efectes encesos i la latència que hi afegeixen; "sense plugins" si no n'hi ha cap)
        const int n = nPlugs + nFx;
        g.setColour (latui::colour (n == 0 ? -1.0 : mixMs));
        g.setFont (font (10.0f, mixMs > latui::kRedMs));
        const juce::String what = n > 0 ? juce::String (n) + (n == 1 ? U (" plugin · ") : U (" plugins · ")) + latui::text (mixMs)
                                : mixMs >= 0.05 ? U ("mesclador ") + latui::text (mixMs)          // (el 1176 (circuit) d'un lloc de dinàmica)
                                : U ("sense plugins");
        g.drawText (what, a, juce::Justification::centredRight);
        const double card = inMs < 0.0 ? -1.0 : inMs + outMs;
        g.setColour (latui::colour (card));
        g.setFont (font (10.0f, card > latui::kRedMs));
        g.drawText (U ("targeta ") + latui::text (card), a, juce::Justification::centredLeft);
    }

private:
    double total() const { return inMs + outMs + mixMs; }
    Session& ses;
    double mixMs = -1.0, inMs = -2.0, outMs = -2.0, bufMs = -1.0;
    int nPlugs = -1, nFx = -1;
};

class MonitorBar : public juce::Component
{
public:
    explicit MonitorBar (Session& s) : ses (s)
    {
        styleToggle (soloBtn, soloCol);
        soloBtn.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        soloBtn.setClickingTogglesState (false);
        soloBtn.onClick = [this] { ses.model.clearSolo(); ses.changed(); };
        addAndMakeVisible (soloBtn);
        addAndMakeVisible (dim);
        addAndMakeVisible (lvl);
        refresh();
    }
    void refresh()
    {
        const bool any = ses.model.anySolo();
        soloBtn.setToggleState (any, juce::dontSendNotification);
        soloBtn.setButtonText (any ? "SOLO " + juce::String ((int) ses.model.soloed().size()) : juce::String ("SOLO"));
        soloBtn.setTooltip (any ? U ("Hi ha solos al monitor: clic per treure'ls tots") : U ("Cap solo: el monitor escolta la seva font (E/S → MONITOR)"));
        dim.refresh(); lvl.refresh();
        dest = monitorOuts (ses.model);
        repaint();
    }
    void tick()
    {
        auto& m = ses.engine.monitorMeters();
        holdL = std::max (takePeak (m.postL), holdL * 0.85f);
        holdR = std::max (takePeak (m.postR), holdR * 0.85f);
        repaint (meterArea);
    }
    void paint (juce::Graphics& g) override
    {
        g.setColour (dimText); g.setFont (font (10.0f, true));
        g.drawText ("MON", labelArea, juce::Justification::centredRight);
        drawMeterPair (g, meterArea.toFloat(), holdL, holdR, true, false);
        g.setColour (dest.isEmpty() ? m32ui::mute : dimText); g.setFont (font (10.0f));
        g.drawFittedText (dest.isEmpty() ? U ("sense sortida") : U ("→ ") + dest, destArea, juce::Justification::centredLeft, 1);
    }
    void resized() override
    {
        auto r = getLocalBounds();
        soloBtn.setBounds (r.removeFromLeft (70).reduced (0, 2));
        r.removeFromLeft (4);
        dim.setBounds (r.removeFromLeft (46).reduced (0, 2));
        r.removeFromLeft (4);
        labelArea = r.removeFromLeft (30);
        r.removeFromLeft (4);
        lvl.setBounds (r.removeFromLeft (120).reduced (0, 2));
        r.removeFromLeft (3);
        meterArea = r.removeFromLeft (12).reduced (0, 1);
        r.removeFromLeft (6);
        destArea = r;
    }

private:
    Session& ses;
    juce::TextButton soloBtn { "SOLO" };
    MToggle dim { ses, [] { return mixer::kMonitorId; }, "dim", "DIM", wingAccent };
    MLevel lvl { ses, [] { return mixer::kMonitorId; }, "lvl", soloCol };
    juce::Rectangle<int> labelArea, meterArea, destArea;
    juce::String dest;
    float holdL = 0, holdR = 0;
};

// ============================================================================================================
// Gravar: el diàleg (Arxiu -> Gravació...: les fonts, la carpeta, el format) i el botó de la barra de dalt
// ============================================================================================================
class RecordPanel : public juce::Component, private juce::Timer
{
public:
    explicit RecordPanel (Session& s) : ses (s)
    {
        for (auto* l : { &srcTitle, &folderTitle, &fmtTitle })
        {
            l->setFont (font (12.0f, true));
            l->setColour (juce::Label::textColourId, text);
            addAndMakeVisible (*l);
        }
        srcTitle.setText (U ("Fonts (cada una, un fitxer WAV; totes alineades entre elles)"), juce::dontSendNotification);
        folderTitle.setText (U ("Carpeta"), juce::dontSendNotification);
        fmtTitle.setText (U ("Format"), juce::dontSendNotification);
        view.setViewedComponent (&list, false);
        view.setScrollBarsShown (true, false);
        addAndMakeVisible (view);
        folder.setFont (font (11.0f));
        folder.setColour (juce::Label::textColourId, dimText);
        addAndMakeVisible (folder);
        pick.setButtonText (U ("TRIA..."));
        pick.onClick = [this]
        {
            chooser = std::make_unique<juce::FileChooser> (U ("La carpeta on es grava"), ses.recFolder());
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                                  [this] (const juce::FileChooser& fc)
                                  {
                                      if (fc.getResult().isDirectory()) { ses.settings->setValue ("recFolder", fc.getResult().getFullPathName()); refresh(); }
                                  });
        };
        addAndMakeVisible (pick);
        open.setButtonText (U ("OBRE-LA"));
        open.setTooltip (U ("Mostra la carpeta de l'última presa (o la de gravar) al Finder"));
        open.onClick = [this] { (ses.recTake.isDirectory() ? ses.recTake : ses.recFolder()).revealToUser(); };
        addAndMakeVisible (open);
        fmt.addItem (U ("WAV 24 bits"), 24);
        fmt.addItem (U ("WAV 32 bits (coma flotant)"), 32);
        fmt.onChange = [this] { ses.settings->setValue ("recBits", fmt.getSelectedId()); };
        addAndMakeVisible (fmt);
        go.onClick = [this]
        {
            if (ses.recording) ses.stopRecording();
            else if (const auto e = ses.startRecording(); e.isNotEmpty()) juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, U ("Gravar"), e);
            refresh();
        };
        addAndMakeVisible (go);
        status.setFont (font (11.0f));
        status.setColour (juce::Label::textColourId, text);
        addAndMakeVisible (status);
        build();
        refresh();
        startTimerHz (4);
    }
    void paint (juce::Graphics& g) override { g.fillAll (m32ui::panel); }
    void resized() override
    {
        auto a = getLocalBounds().reduced (12, 10);
        auto bottom = a.removeFromBottom (36);
        go.setBounds (bottom.removeFromLeft (150).reduced (0, 2));
        bottom.removeFromLeft (10);
        status.setBounds (bottom);
        a.removeFromBottom (8);
        auto f = a.removeFromBottom (26);
        fmtTitle.setBounds (f.removeFromLeft (70));
        fmt.setBounds (f.removeFromLeft (240).reduced (0, 1));
        a.removeFromBottom (6);
        auto d = a.removeFromBottom (26);
        folderTitle.setBounds (d.removeFromLeft (70));
        open.setBounds (d.removeFromRight (80).reduced (0, 1));
        d.removeFromRight (4);
        pick.setBounds (d.removeFromRight (70).reduced (0, 1));
        d.removeFromRight (6);
        folder.setBounds (d);
        a.removeFromBottom (8);
        srcTitle.setBounds (a.removeFromTop (20));
        a.removeFromTop (4);
        view.setBounds (a);
        list.setSize (a.getWidth() - 10, (int) rows.size() * 26);
        for (size_t k = 0; k < rows.size(); ++k)
        {
            auto r = juce::Rectangle<int> (0, (int) k * 26, list.getWidth(), 24);
            rows[k].on->setBounds (r.removeFromLeft (r.getWidth() - 130));
            rows[k].tap->setBounds (r.reduced (0, 1));
        }
    }

private:
    struct Row { int id = 0; std::unique_ptr<juce::ToggleButton> on; std::unique_ptr<juce::ComboBox> tap; };
    void build()
    {
        rows.clear();
        const auto src = ses.model.recSources();
        for (int id : ses.model.allOrder())
        {
            Row r;
            r.id = id;
            r.on = std::make_unique<juce::ToggleButton> (S (ses.model.name (id)) + "   " + kindName (ses.model.kind (id)) + (ses.model.stereo (id) ? " ST" : ""));
            r.tap = std::make_unique<juce::ComboBox>();
            r.tap->addItem (U ("POST (fader)"), mixer::TapPost + 1);
            r.tap->addItem (U ("PRE (fader)"), mixer::TapPre + 1);
            r.tap->addItem (U ("ENTRADA"), mixer::TapInput + 1);
            int tap = ses.model.kind (id) == Kind::Channel ? mixer::TapInput : mixer::TapPost;
            bool on = false;
            for (const auto& x : src) if (x.strip == id) { on = true; tap = x.tap; }
            r.on->setToggleState (on, juce::dontSendNotification);
            r.tap->setSelectedId (tap + 1, juce::dontSendNotification);
            r.on->onClick = [this] { save(); };
            r.tap->onChange = [this] { save(); };
            list.addAndMakeVisible (*r.on);
            list.addAndMakeVisible (*r.tap);
            rows.push_back (std::move (r));
        }
        fmt.setSelectedId (ses.recBits(), juce::dontSendNotification);
    }
    void save()
    {
        std::vector<mixer::Model::RecSource> v;
        for (const auto& r : rows) if (r.on->getToggleState()) v.push_back ({ r.id, r.tap->getSelectedId() - 1 });
        ses.model.setRecSources (v);
        ses.changed();
        refresh();
    }
    void timerCallback() override { refresh(); }
    void refresh()
    {
        const bool rec = ses.recording;
        folder.setText (ses.recFolder().getFullPathName(), juce::dontSendNotification);
        go.setButtonText (rec ? U ("■ PARA") : U ("● GRAVA"));
        go.setColour (juce::TextButton::buttonColourId, rec ? juce::Colour (0xffd23a32) : m32ui::panel.brighter (0.15f));
        for (auto& r : rows) { r.on->setEnabled (! rec); r.tap->setEnabled (! rec && r.on->getToggleState()); }
        fmt.setEnabled (! rec); pick.setEnabled (! rec);
        int n = 0;
        for (const auto& r : rows) n += r.on->getToggleState() ? 1 : 0;
        juce::String t;
        if (rec)
        {
            const int sec = (int) (juce::Time::getCurrentTime() - ses.recStarted).inSeconds();
            t << U ("Gravant ") << juce::String (sec / 3600) << ":" << juce::String ((sec / 60) % 60).paddedLeft ('0', 2) << ":" << juce::String (sec % 60).paddedLeft ('0', 2)
              << U ("  ·  ") << ses.recTake.getFileName();
            if (ses.recorder.drops.load() > 0) t << U ("  ·  COMPTE: el disc no arriba (") << ses.recorder.drops.load() << U (" blocs perduts)");
        }
        else t << n << (n == 1 ? U (" font") : U (" fonts")) << U (". Cada presa va a una carpeta nova (el xou i l'hora).");
        status.setText (t, juce::dontSendNotification);
    }

    Session& ses;
    juce::Label srcTitle, folderTitle, fmtTitle, folder, status;
    juce::Viewport view;
    juce::Component list;
    std::vector<Row> rows;
    juce::TextButton pick, open, go;
    juce::ComboBox fmt;
    std::unique_ptr<juce::FileChooser> chooser;
};
void openRecordDialog (Session& s)
{
    auto* p = new RecordPanel (s);
    p->setSize (560, 520);
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (p);
    o.dialogTitle = U ("Gravació");
    o.dialogBackgroundColour = m32ui::panel;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = true;
    o.launchAsync();
}
// El botó de la barra de dalt: clic, grava o para; clic dret, el diàleg. Gravant: vermell, amb el temps.
class RecButton : public juce::TextButton
{
public:
    explicit RecButton (Session& s) : ses (s)
    {
        onClick = [this]
        {
            if (ses.recording) ses.stopRecording();
            else if (const auto e = ses.startRecording(); e.isNotEmpty()) juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, U ("Gravar"), e);
            tick();
        };
        tick();
    }
    void mouseDown (const juce::MouseEvent& e) override { if (e.mods.isPopupMenu()) { openRecordDialog (ses); return; } juce::TextButton::mouseDown (e); }
    void tick()
    {
        const bool rec = ses.recording;
        juce::String t = U ("● GRAVA");
        if (rec)
        {
            const int sec = (int) (juce::Time::getCurrentTime() - ses.recStarted).inSeconds();
            t = U ("■ ") + juce::String (sec / 3600) + ":" + juce::String ((sec / 60) % 60).paddedLeft ('0', 2) + ":" + juce::String (sec % 60).paddedLeft ('0', 2);
        }
        if (t != getButtonText()) setButtonText (t);
        setColour (juce::TextButton::buttonColourId, rec ? juce::Colour (0xffd23a32) : m32ui::panel.brighter (0.1f));
        setColour (juce::TextButton::textColourOffId, rec ? juce::Colours::white : juce::Colour (0xffe8655c));
        juce::String tip = rec ? U ("Gravant a ") + ses.recTake.getFullPathName() + U (". Clic: para.") : U ("Clic: grava. Clic dret: les fonts, la carpeta i el format.");
        for (const auto& x : ses.model.recSources()) tip << "\n" << S (ses.model.name (x.strip)) << " (" << Session::tapLabel (x.tap) << ")";
        if (rec && ses.recorder.drops.load() > 0) tip << U ("\nCOMPTE: el disc no arriba (") << ses.recorder.drops.load() << U (" blocs perduts)");
        setTooltip (tip);
    }
private:
    Session& ses;
};

#include "ScenesWindow.h"                        // les escenes: la finestra i l'indicador de la barra (fa servir Session)

// ============================================================================================================
// Encongeix el contingut (l'escala) si la finestra és més petita que el mínim que necessita: tot hi cap, en petit (una
// segona pantalla de 1024 x 768, o d'una altra proporció, a pantalla completa). Més gran: s'hi estira com sempre.
// ============================================================================================================
class FitView : public juce::Component
{
public:
    FitView (juce::Component& c, int minW, int minH) : content (c), least (minW, minH) { addAndMakeVisible (c); }
    FitView (std::unique_ptr<juce::Component> c, int minW, int minH) : FitView (*c, minW, minH) { owned = std::move (c); }
    ~FitView() override { removeChildComponent (&content); content.setTransform ({}); }
    juce::Component& inner() { return content; }
    void resized() override
    {
        const float s = std::min ({ 1.0f, (float) getWidth() / (float) least.x, (float) getHeight() / (float) least.y });
        content.setTransform (s < 1.0f ? juce::AffineTransform::scale (s) : juce::AffineTransform());
        content.setBounds (0, 0, juce::roundToInt ((float) getWidth() / s), juce::roundToInt ((float) getHeight() / s));
    }
private:
    juce::Component& content;
    std::unique_ptr<juce::Component> owned;
    juce::Point<int> least;
};

// ============================================================================================================
// La finestra: barra (nom, xou, escena, CPU), pestanyes, botons per crear tires, i la pàgina. Cada pàgina (CANALS,
// CANAL, E/S) pot anar en una finestra a part (clic dret a la pestanya, o Visualització): s'hi mou tal com és, i en
// tancar-la torna aquí. Les que són a part (i on són) es recorden d'una vegada per l'altra.
// ============================================================================================================
class MixerView : public juce::Component, private juce::Timer
{
public:
    static constexpr const char* kNames[3] = { "CANALS", "CANAL", "E/S" };

    explicit MixerView (Session& s) : ses (s), cpu (s.dm, s.blockLoad), mon (s)
    {
        setLookAndFeel (&laf);
        pages.push_back (std::make_unique<StripsPage> (s));
        pages.push_back (std::make_unique<StripPage> (s));
        pages.push_back (std::make_unique<IoPage> (s));
        for (int k = 0; k < 3; ++k)
        {
            tabs[k].setButtonText (kNames[k]);
            tabs[k].setColour (juce::TextButton::buttonOnColourId, wingAccent);
            tabs[k].onLeft = [this, k] { setPage (k); };
            tabs[k].onRight = [this, k] { tabMenu (k); };
            addAndMakeVisible (tabs[k]);
            addChildComponent (*pages[(size_t) k]);
            // (clic al nom d'un canal a CANALS) CANAL: aquí, o la seva finestra al davant (sense treure el teclat a CANALS)
            pages[(size_t) k]->openStrip = [this] (int)
            {
                if (! isApart (1)) { setPage (1); return; }
                if (wins[1]->isMinimised()) wins[1]->setMinimised (false);
                wins[1]->toFront (false);
            };
        }
        addAndMakeVisible (cpu);
        addAndMakeVisible (mon);
        addAndMakeVisible (lat);
        addAndMakeVisible (recBtn);
        addAndMakeVisible (cueBar);
        tips.setLookAndFeel (&laf);
        ses.onChanged = [this] { pendingSync = true; };
        // la finestra d'un efecte nostre (una per efecte; si ja és oberta, al davant)
        ses.openFx = [this] (int strip, const std::string& uid)
        {
            if (auto it = fxWindows.find (uid); it != fxWindows.end()) { it->second->toFront (true); return; }
            fxWindows[uid] = std::make_unique<fxkit::ui::FxWindow> (U ("Efecte  ·  ") + S (ses.model.name (strip)), fxBinding (ses, strip, uid),
                                                                [this, uid] { juce::MessageManager::callAsync ([this, uid] { fxWindows.erase (uid); }); });
        };
        setPage (0);
        startTimerHz (30);
    }
    ~MixerView() override
    {
        stopTimer();
        saveApart();
        for (auto& w : wins) w = nullptr;                    // (abans que les pàgines: les tenen sense ser-ne amos)
        ses.onChanged = nullptr; ses.openFx = nullptr; fxWindows.clear(); tips.setLookAndFeel (nullptr); setLookAndFeel (nullptr);
    }

    // Una pàgina: aquí (la que es veu), o, si és a part, la seva finestra al davant
    void setPage (int k)
    {
        if (isApart (k))
        {
            if (wins[k]->isMinimised()) wins[k]->setMinimised (false);
            wins[k]->toFront (true);
            return;
        }
        page = k;
        for (int i = 0; i < 3; ++i) if (! isApart (i)) pages[(size_t) i]->setVisible (i == k);
        updateTabs();
        pages[(size_t) k]->sync();
    }
    bool isApart (int k) const { return wins[k] != nullptr; }
    Page& pageAt (int k) { return *pages[(size_t) k]; }
    // Treu la pàgina a una finestra a part (state: on era, getWindowStateAsString), o la torna aquí
    void setApart (int k, bool on, const juce::String& state = {})
    {
        if (on == isApart (k)) { if (on) setPage (k); return; }
        Page& p = *pages[(size_t) k];
        if (on)
        {
            removeChildComponent (&p);
            // (el mínim de cada pàgina: si la finestra és més petita, s'encongeix)
            const juce::Point<int> least[3] = { { 500, 400 }, { 1200, 650 }, { 700, 400 } };
            wins[k] = std::make_unique<PageWindow> (kNames[k], p, least[k], laf, [sp = juce::Component::SafePointer<MixerView> (this), k]
                                                    { juce::MessageManager::callAsync ([sp, k] { if (sp != nullptr) sp->setApart (k, false); }); });
            if (state.isEmpty() || ! wins[k]->restoreWindowStateFromString (state))
                wins[k]->centreWithSize (std::max (least[k].x, getWidth()), std::max (least[k].y, getHeight() - 68));
            if (keys != nullptr) wins[k]->addKeyListener (keys);
            p.setVisible (true);
            wins[k]->setVisible (true);
            p.sync();
            // aquí, la primera de les que hi queden (cap: un avís)
            if (page == k)
            {
                page = -1;
                for (int i = 0; i < 3; ++i) if (! isApart (i)) { setPage (i); break; }
            }
        }
        else
        {
            wins[k] = nullptr;                               // (la treu de la finestra, sense esborrar-la: FitView)
            addChildComponent (p);
            resized();
            setPage (k);
        }
        updateTabs();
        saveApart();
        repaint();
    }
    void setKeys (juce::KeyListener* k) { keys = k; }       // (les dreceres de l'app, també a les finestres a part)
    void step() { pendingSync = true; timerCallback(); }       // (les captures: sense esperar el temporitzador)
    void revealNew() { if (auto* sp = dynamic_cast<StripsPage*> (pages[0].get())) sp->reveal (ses.selected); }
    void setBank (int b) { if (auto* sp = dynamic_cast<StripsPage*> (pages[0].get())) sp->setBank (b); }
    void setOrdering (bool on) { if (auto* sp = dynamic_cast<StripsPage*> (pages[0].get())) sp->setOrdering (on); }
    void setSof (int target) { if (auto* sp = dynamic_cast<StripsPage*> (pages[0].get())) sp->setSof (target); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (bg);
        if (page < 0)
        {
            g.setColour (dimText); g.setFont (font (14.0f));
            g.drawText (U ("Les tres pàgines són en finestres a part. Clic a una pestanya per portar-la al davant; tanca-la per tornar-la aquí."),
                        getLocalBounds().withTrimmedTop (68), juce::Justification::centred);
        }
        g.setColour (wingAccent); g.setFont (font (18.0f, true));
        g.drawText ("MIXER", 12, 4, 80, 26, juce::Justification::centredLeft);
        g.setColour (dimText); g.setFont (font (11.0f));
        g.drawText (ses.sceneName() + (ses.unsaved ? U ("  (canvis sense desar)") : juce::String()) + U ("   ·   ") + juce::String ((int) ses.model.stripIds().size()) + " canals"
                    + U ("   ·   ") + juce::String (ses.sampleRate() / 1000.0, 1) + " kHz",
                    92, 4, std::max (100, recBtn.getX() - 100), 26, juce::Justification::centredLeft);
    }
    void resized() override
    {
        auto r = getLocalBounds();
        auto top = r.removeFromTop (34);
        auto tabRow = r.removeFromTop (34);
        cpu.setBounds (top.removeFromRight (290).reduced (6, 3));
        lat.setBounds (tabRow.removeFromRight (290).reduced (6, 3));            // (la latència, sota el rendiment)
        mon.setBounds (top.removeFromRight (360).reduced (6, 3));
        recBtn.setBounds (top.removeFromRight (100).reduced (6, 4));
        cueBar.setBounds (tabRow.removeFromRight (460).reduced (6, 2));       // (les escenes, sota GRAVA, SOLO, DIM i MON)
        tabRow = tabRow.reduced (10, 3);
        for (int k = 0; k < 3; ++k) { tabs[k].setBounds (tabRow.removeFromLeft (106)); tabRow.removeFromLeft (4); }
        for (int k = 0; k < 3; ++k) if (! isApart (k)) pages[(size_t) k]->setBounds (r);
    }

private:
    // Una pestanya: clic, la pàgina; clic dret (o ctrl-clic), el menú per treure-la a part o tornar-la. Si és a part, un
    // petit símbol de finestra a la dreta
    struct Tab : public juce::TextButton
    {
        std::function<void()> onLeft, onRight;
        bool apart = false;
        void clicked (const juce::ModifierKeys& m) override
        {
            if (m.isPopupMenu()) { if (onRight) onRight(); }
            else if (onLeft) onLeft();
        }
        void paintButton (juce::Graphics& g, bool over, bool down) override
        {
            juce::TextButton::paintButton (g, over, down);
            if (! apart) return;
            const auto b = getLocalBounds().toFloat();
            const juce::Rectangle<float> w (b.getRight() - 17.0f, b.getCentreY() - 5.0f, 10.0f, 8.0f);
            g.setColour (m32ui::text.withAlpha (0.8f));
            g.drawRect (w.translated (-2.5f, 2.5f), 1.0f);
            g.setColour (findColour (juce::TextButton::buttonColourId).darker (0.2f));
            g.fillRect (w);
            g.setColour (m32ui::text.withAlpha (0.8f));
            g.drawRect (w, 1.0f);
        }
    };
    // Una pàgina en una finestra seva (la pàgina no és seva: en tancar-se, torna a MixerView; FitView la hi deixa anar)
    class PageWindow : public juce::DocumentWindow
    {
    public:
        PageWindow (const juce::String& name, Page& p, juce::Point<int> least, juce::LookAndFeel& lf, std::function<void()> onClose)
            : juce::DocumentWindow (U ("Console Lab Mixer  ·  ") + name, bg, juce::DocumentWindow::allButtons), closed (std::move (onClose))
        {
            setLookAndFeel (&lf);
            setUsingNativeTitleBar (true);
            setContentOwned (new FitView (p, least.x, least.y), false);     // (més petita que el mínim: la pàgina, encongida)
            setResizable (true, true);
            setResizeLimits (400, 300, 10000, 10000);
        }
        ~PageWindow() override { clearContentComponent(); setLookAndFeel (nullptr); }
        void closeButtonPressed() override { if (closed) closed(); }
    private:
        std::function<void()> closed;
    };

    void tabMenu (int k)
    {
        juce::PopupMenu m;
        m.addItem (1, isApart (k) ? U ("Torna-la a la finestra principal") : U ("En una finestra a part"));
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&tabs[k]),
                         [sp = juce::Component::SafePointer<MixerView> (this), k] (int r) { if (r == 1 && sp != nullptr) sp->setApart (k, ! sp->isApart (k)); });
    }
    void updateTabs()
    {
        for (int i = 0; i < 3; ++i)
        {
            tabs[i].apart = isApart (i);
            tabs[i].setToggleState (! isApart (i) && i == page, juce::dontSendNotification);
            tabs[i].setTooltip (isApart (i) ? U ("És en una finestra a part: clic per portar-la al davant (clic dret: tornar-la aquí)")
                                            : U ("Clic dret: en una finestra a part"));
            tabs[i].repaint();
        }
    }
    // Les que són a part i on són (Session::settings: "pageWindow0".."pageWindow2"; "": aquí)
    void saveApart()
    {
        if (ses.isShot() || ses.settings == nullptr || ! restored) return;
        for (int k = 0; k < 3; ++k) ses.settings->setValue ("pageWindow" + juce::String (k), isApart (k) ? wins[k]->getWindowStateAsString() : juce::String());
        ses.settings->saveIfNeeded();
    }
    void restoreApart()
    {
        restored = true;
        if (ses.isShot() || ses.settings == nullptr) return;
        for (int k = 0; k < 3; ++k)
            if (const auto st = ses.settings->getValue ("pageWindow" + juce::String (k)); st.isNotEmpty()) setApart (k, true, st);
    }
    bool shown (int k) const { return isApart (k) || k == page; }

    void timerCallback() override
    {
        if (! restored && isShowing()) restoreApart();       // (un cop la finestra principal ja és a la pantalla: en engegar,
                                                             //  després de la pantalla de càrrega)
        if (pendingSync)
        {
            pendingSync = false;
            for (int k = 0; k < 3; ++k) if (shown (k)) pages[(size_t) k]->sync();
            mon.refresh(); repaint (0, 0, recBtn.getX(), 34);
        }
        for (int k = 0; k < 3; ++k) if (shown (k)) pages[(size_t) k]->tick();
        mon.tick();
        lat.tick();
        recBtn.tick();
        cueBar.tick();
    }

    Session& ses;
    m32ui::LookAndFeel laf;
    CpuMeter cpu;
    MonitorBar mon;
    LatencyBar lat { ses };
    RecButton recBtn { ses };
    CueBar cueBar { ses };
    juce::TooltipWindow tips { nullptr, 600 };                // (sense, cap setTooltip de l'app no sortia)
    std::map<std::string, std::unique_ptr<fxkit::ui::FxWindow>> fxWindows;
    Tab tabs[3];
    std::vector<std::unique_ptr<Page>> pages;
    std::unique_ptr<PageWindow> wins[3];                     // (després de pages: s'esborren abans)
    juce::KeyListener* keys = nullptr;
    int page = 0;                                            // la que es veu aquí (-1: cap, totes són a part)
    bool pendingSync = false, restored = false;
};

} // namespace

// ▲ / ▼, dibuixats (el text no hi cap): moure una fila dins d'una llista
struct ArrowBtn : public juce::Button
{
    explicit ArrowBtn (bool upwards) : juce::Button ({}), up (upwards) {}
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (juce::Colour (0xff2a2e34).brighter (isEnabled() && (over || down) ? 0.25f : 0.0f));
        g.fillRoundedRectangle (r, 3.0f);
        g.setColour (grid);
        g.drawRoundedRectangle (r, 3.0f, 1.0f);
        const auto a = r.withSizeKeepingCentre (9.0f, 6.0f);
        juce::Path p;
        if (up) p.addTriangle (a.getX(), a.getBottom(), a.getRight(), a.getBottom(), a.getCentreX(), a.getY());
        else    p.addTriangle (a.getX(), a.getY(), a.getRight(), a.getY(), a.getCentreX(), a.getBottom());
        g.setColour (isEnabled() ? m32ui::text : dimText.withAlpha (0.35f));
        g.fillPath (p);
    }
    bool up;
};

// La freqüència i el buffer de la targeta d'ara, en dos desplegables (s'apliquen en triar-los; buffer: mostres i ms)
struct RateBuffer
{
    juce::ComboBox rate, buf;
    juce::Array<double> rates;
    juce::Array<int> sizes;

    void fill (juce::AudioDeviceManager& dm)
    {
        rate.clear (juce::dontSendNotification);
        buf.clear (juce::dontSendNotification);
        auto* d = dm.getCurrentAudioDevice();
        rate.setEnabled (d != nullptr);
        buf.setEnabled (d != nullptr);
        if (d == nullptr) { rate.setTextWhenNothingSelected (U ("(cap targeta)")); buf.setTextWhenNothingSelected ({}); return; }
        rates = d->getAvailableSampleRates();
        sizes = d->getAvailableBufferSizes();
        const double now = d->getCurrentSampleRate();
        for (int k = 0; k < rates.size(); ++k)
        {
            const double r = rates[k];
            rate.addItem (juce::String (r / 1000.0, std::abs (r - std::round (r / 1000.0) * 1000.0) < 0.5 ? 0 : 1).replace (".", ",") + " kHz", k + 1);
            if (std::abs (r - now) < 0.5) rate.setSelectedId (k + 1, juce::dontSendNotification);
        }
        const int cur = d->getCurrentBufferSizeSamples();
        for (int k = 0; k < sizes.size(); ++k)
        {
            const int n = sizes[k];
            buf.addItem (juce::String (n) + U (" mostres  (") + juce::String (now > 0 ? 1000.0 * n / now : 0.0, 1).replace (".", ",") + " ms)", k + 1);
            if (n == cur) buf.setSelectedId (k + 1, juce::dontSendNotification);
        }
    }
    // Torna l'error ("": bé)
    juce::String apply (juce::AudioDeviceManager& dm)
    {
        auto setup = dm.getAudioDeviceSetup();
        if (const int r = rate.getSelectedId(); r > 0 && r <= rates.size()) setup.sampleRate = rates[r - 1];
        if (const int b = buf.getSelectedId(); b > 0 && b <= sizes.size()) setup.bufferSize = sizes[b - 1];
        // l'agregat (diverses targetes): abans, totes les targetes a la freqüència nova (l'agregat només canviaria la del
        // rellotge; vegeu multicard::syncRates)
        juce::String warn;
        if (auto* d = dm.getCurrentAudioDevice(); d != nullptr && d->getName() == multicard::kName && setup.sampleRate > 0)
        {
            std::vector<std::string> failed;
            multicard::syncRates (setup.sampleRate, failed);
            for (const auto& n : failed)
                warn << U ("\n") << juce::String::fromUTF8 (n.c_str()) << U (" no pot anar a ") << juce::String (setup.sampleRate / 1000.0, 1) << U (" kHz: l'agregat la convertirà.");
        }
        const auto err = dm.setAudioDeviceSetup (setup, true);
        return (err + warn).trim();
    }
};

// ============================================================================================================
// Configuració -> Targetes de so: les targetes en dues columnes, ENTRADES i SORTIDES, cadascuna amb les seves i en el
// seu ordre (dues o més: un agregat, MultiCard.h; una: aquella), APLICAR; i a sota, la freqüència i el buffer
// ============================================================================================================
class CardsPanel : public juce::Component, private juce::ChangeListener
{
public:
    static constexpr int kWidth = 720, kRowH = 24;

    explicit CardsPanel (Session& s)
        : ses (s)
    {
        title.setText (U ("Targetes de so"), juce::dontSendNotification);
        title.setFont (font (14.0f, true));
        title.setColour (juce::Label::textColourId, text);
        addAndMakeVisible (title);
        help.setText (U ("Marca les targetes de cada columna: d'on venen les ENTRADES i per on surten les SORTIDES (una targeta pot "
                         "ser a totes dues o només a una) i APLICAR. Els canals van seguits, en l'ordre de la columna: canvia'l amb ▲ ▼. "
                         "Amb dues targetes o més, una fa de rellotge i les altres hi corregeixen la deriva (millor si van "
                         "sincronitzades per word clock o ADAT)."),
                      juce::dontSendNotification);
        help.setFont (font (11.0f));
        help.setColour (juce::Label::textColourId, dimText);
        help.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (help);
        for (auto* c : { &cols[0], &cols[1] })
        {
            c->head.setText (c == &cols[0] ? U ("ENTRADES") : U ("SORTIDES"), juce::dontSendNotification);
            c->head.setFont (font (12.0f, true));
            c->head.setColour (juce::Label::textColourId, text);
            addAndMakeVisible (c->head);
        }
        clockLabel.setText (U ("Rellotge"), juce::dontSendNotification);
        clockLabel.setFont (font (11.0f));
        clockLabel.setColour (juce::Label::textColourId, dimText);
        addAndMakeVisible (clockLabel);
        addAndMakeVisible (clockBox);
        clockBox.onChange = [this] { updateInfo(); };
        joinBtn.setButtonText (U ("APLICAR"));
        joinBtn.setTooltip (U ("Fa sonar les targetes marcades, amb aquest ordre i aquest rellotge"));
        joinBtn.onClick = [this] { join(); };
        addAndMakeVisible (joinBtn);
        // la freqüència i el buffer de la targeta d'ara (s'apliquen en triar-los)
        for (auto* l : { &rateLabel, &bufLabel })
        {
            l->setText (l == &rateLabel ? U ("Freqüència") : U ("Buffer"), juce::dontSendNotification);
            l->setFont (font (11.0f));
            l->setColour (juce::Label::textColourId, dimText);
            addAndMakeVisible (*l);
        }
        addAndMakeVisible (rb.rate);
        addAndMakeVisible (rb.buf);
        rb.rate.onChange = [this] { setRateOrBuffer(); };
        rb.buf.onChange = [this] { setRateOrBuffer(); };
        rescanBtn.setButtonText (U ("TORNA A MIRAR"));
        rescanBtn.setTooltip (U ("Torna a mirar quines targetes hi ha (si n'has connectat una)"));
        rescanBtn.onClick = [this] { rebuild(); };
        addAndMakeVisible (rescanBtn);
        info.setFont (font (11.0f));
        info.setColour (juce::Label::textColourId, text);
        info.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (info);
        ses.dm.addChangeListener (this);
        rebuild();
    }
    ~CardsPanel() override { ses.dm.removeChangeListener (this); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (m32ui::panel);
        g.setColour (grid);
        for (auto& c : cols) g.drawRoundedRectangle (c.box.toFloat().reduced (0.5f), 4.0f, 1.0f);
        g.drawHorizontalLine (rb.rate.getY() - 8, 10.0f, (float) getWidth() - 10.0f);
    }
    void resized() override
    {
        auto a = getLocalBounds().reduced (12, 10);
        title.setBounds (a.removeFromTop (20));
        help.setBounds (a.removeFromTop (44));
        a.removeFromTop (4);
        // les dues columnes: les marcades a dalt, en ordre (amb ▲ ▼); després, les altres
        auto both = a.removeFromTop (colsHeight());
        const int w = (both.getWidth() - 10) / 2;
        for (int ci = 0; ci < 2; ++ci)
        {
            Column& c = cols[ci];
            c.box = (ci == 0 ? both.removeFromLeft (w) : both.removeFromRight (w));
            auto r = c.box.reduced (8, 4);
            c.head.setBounds (r.removeFromTop (22));
            for (const auto& uid : shown (c))
            {
                Row& row = *rowOf (c, uid);
                auto line = r.removeFromTop (kRowH);
                const bool on = isIn (c.order, uid);
                row.down->setVisible (on); row.up->setVisible (on);
                row.down->setBounds (line.removeFromRight (24).reduced (1, 2));
                row.up->setBounds (line.removeFromRight (24).reduced (1, 2));
                row.toggle->setBounds (line);
            }
        }
        a.removeFromTop (8);
        auto row = a.removeFromTop (26);
        clockLabel.setBounds (row.removeFromLeft (60));
        clockBox.setBounds (row.removeFromLeft (260).reduced (0, 1));
        row.removeFromLeft (8);
        rescanBtn.setBounds (row.removeFromRight (110).reduced (0, 1));
        a.removeFromTop (6);
        row = a.removeFromTop (28);
        joinBtn.setBounds (row.removeFromLeft (150).reduced (0, 1));
        a.removeFromTop (4);
        info.setBounds (a.removeFromTop (72));
        a.removeFromTop (16);
        row = a.removeFromTop (26);
        rateLabel.setBounds (row.removeFromLeft (76));
        rb.rate.setBounds (row.removeFromLeft (130).reduced (0, 1));
        row.removeFromLeft (24);
        bufLabel.setBounds (row.removeFromLeft (52));
        rb.buf.setBounds (row.removeFromLeft (190).reduced (0, 1));
        repaint();
    }
    int idealHeight() const { return 10 + 20 + 44 + 4 + colsHeight() + 8 + 26 + 6 + 28 + 4 + 72 + 16 + 26 + 14; }

private:
    // Una targeta en una columna: marcar-la, i ▲ ▼ per moure-la dins de l'ordre
    struct Row
    {
        std::string uid;
        juce::String name, detail;                   // el nom; els canals i la freqüència (si no és marcada)
        std::unique_ptr<juce::ToggleButton> toggle;
        std::unique_ptr<ArrowBtn> up, down;
    };
    struct Column
    {
        bool outs = false;
        juce::Label head;
        std::vector<Row> rows;                       // les targetes que en tenen (entrades o sortides), en l'ordre del sistema
        std::vector<std::string> order;              // les marcades, en ordre
        juce::Rectangle<int> box;
    };

    static bool isIn (const std::vector<std::string>& v, const std::string& u) { return std::find (v.begin(), v.end(), u) != v.end(); }
    Row* rowOf (Column& c, const std::string& uid) { for (auto& r : c.rows) if (r.uid == uid) return &r; return nullptr; }
    // L'ordre de les files: les marcades (en ordre) i després les altres
    std::vector<std::string> shown (const Column& c) const
    {
        std::vector<std::string> v = c.order;
        for (const auto& r : c.rows) if (! isIn (v, r.uid)) v.push_back (r.uid);
        return v;
    }
    int colsHeight() const { return 8 + 22 + kRowH * (int) std::max ({ (size_t) 1, cols[0].rows.size(), cols[1].rows.size() }); }
    const multicard::Device* dev (const std::string& uid) const { for (const auto& d : devs) if (d.uid == uid) return &d; return nullptr; }
    // Totes les marcades (les de l'agregat, en el seu ordre: multicard::aggregateOrder)
    std::vector<std::string> all() const { return multicard::aggregateOrder (cols[0].order, cols[1].order); }

    void changeListenerCallback (juce::ChangeBroadcaster*) override { fillDevice(); updateInfo(); }

    void fillDevice() { rb.fill (ses.dm); }
    void setRateOrBuffer()
    {
        report (rb.apply (ses.dm));
        fillDevice();
        updateInfo();
    }

    void rebuild()
    {
        devs = multicard::list();
        const bool active = ses.cards.size() >= 2 && multicard::exists();
        for (int ci = 0; ci < 2; ++ci)
        {
            Column& c = cols[ci];
            c.outs = ci == 1;
            for (auto& r : c.rows) { removeChildComponent (r.toggle.get()); removeChildComponent (r.up.get()); removeChildComponent (r.down.get()); }
            c.rows.clear();
            // l'ordre: el de l'agregat d'ara (les que encara hi són i en tenen)
            c.order.clear();
            if (active)
                for (const auto& u : (c.outs ? ses.outOrder : ses.inOrder))
                    if (const auto* d = dev (u); d != nullptr && (c.outs ? d->outs : d->ins) > 0 && ! isIn (c.order, u)) c.order.push_back (u);
            // sense agregat: la targeta d'entrada i la de sortida d'ara
            if (! active)
            {
                const auto st = ses.dm.getAudioDeviceSetup();
                const juce::String name = c.outs ? st.outputDeviceName : st.inputDeviceName;
                for (const auto& d : devs)
                    if (name.isNotEmpty() && S (d.name) == name && (c.outs ? d.outs : d.ins) > 0) { c.order = { d.uid }; break; }
            }
            for (const auto& d : devs)
            {
                const int n = c.outs ? d.outs : d.ins;
                if (n <= 0) continue;
                Row r;
                r.uid = d.uid;
                r.name = S (d.name);
                r.detail = juce::String (n) + (n == 1 ? U (" canal") : U (" canals"));
                if (d.rate > 0) r.detail << U ("  ·  ") << juce::String (d.rate / 1000.0, std::abs (d.rate - std::round (d.rate / 1000.0) * 1000.0) < 0.5 ? 0 : 1).replace (".", ",") << " kHz";
                r.toggle = std::make_unique<juce::ToggleButton>();
                r.toggle->setToggleState (isIn (c.order, d.uid), juce::dontSendNotification);
                r.toggle->setComponentID ((c.outs ? "out:" : "in:") + S (d.uid));
                const std::string uid = d.uid;
                r.toggle->onClick = [this, ci, uid] { toggled (ci, uid); };
                r.up = std::make_unique<ArrowBtn> (true);
                r.up->setTooltip (U ("Puja-la: els seus canals, abans"));
                r.up->onClick = [this, ci, uid] { move (ci, uid, -1); };
                r.down = std::make_unique<ArrowBtn> (false);
                r.down->setTooltip (U ("Baixa-la: els seus canals, després"));
                r.down->onClick = [this, ci, uid] { move (ci, uid, +1); };
                for (juce::Component* x : { (juce::Component*) r.toggle.get(), (juce::Component*) r.up.get(), (juce::Component*) r.down.get() }) addAndMakeVisible (x);
                c.rows.push_back (std::move (r));
            }
        }
        appliedIn = cols[0].order; appliedOut = cols[1].order;
        refresh();
        appliedClock = clockUid();
        fillDevice();
        updateInfo();
        if (auto* w = findParentComponentOfClass<juce::DialogWindow>()) w->setSize (w->getWidth(), idealHeight() + w->getHeight() - getHeight());
        else setSize (getWidth() > 0 ? getWidth() : kWidth, idealHeight());
        resized();
    }
    // (clic a una targeta d'una columna) entra al final de l'ordre, o en surt
    void toggled (int ci, const std::string& uid)
    {
        Column& c = cols[ci];
        Row* r = rowOf (c, uid);
        c.order.erase (std::remove (c.order.begin(), c.order.end(), uid), c.order.end());
        if (r != nullptr && r->toggle->getToggleState()) c.order.push_back (uid);
        refresh();
        resized();
    }
    // ▲ ▼: la mou un lloc dins de l'ordre de la columna
    void move (int ci, const std::string& uid, int by)
    {
        auto& o = cols[ci].order;
        const auto it = std::find (o.begin(), o.end(), uid);
        if (it == o.end()) return;
        const long k = it - o.begin(), j = k + by;
        if (j < 0 || j >= (long) o.size()) return;
        std::swap (o[(size_t) k], o[(size_t) j]);
        refresh();
        resized();
    }
    // Els textos (el número i els canals que hi tocaran), ▲ ▼, el rellotge i el resum
    void refresh()
    {
        for (auto& c : cols)
        {
            int at = 0;
            for (const auto& uid : shown (c))
            {
                Row& r = *rowOf (c, uid);
                const auto it = std::find (c.order.begin(), c.order.end(), uid);
                const bool on = it != c.order.end();
                const auto* d = dev (uid);
                const int n = d == nullptr ? 0 : (c.outs ? d->outs : d->ins);
                // marcada: el número, el nom i on van els seus canals; si no, el nom, els canals i la freqüència
                juce::String t = r.name + "   " + r.detail;
                if (on)
                {
                    t = juce::String ((int) (it - c.order.begin()) + 1) + U ("  ·  ") + r.name + "   "
                      + (c.outs ? "OUT " : "IN ") + juce::String (at + 1) + (n > 1 ? "-" + juce::String (at + n) : juce::String());
                    at += n;
                }
                r.toggle->setTooltip (r.name + "   " + r.detail);
                r.toggle->setButtonText (t);
                r.up->setEnabled (on && it != c.order.begin());
                r.down->setEnabled (on && it + 1 != c.order.end());
            }
        }
        fillClock();
        updateInfo();
    }
    void fillClock()
    {
        const juce::String was = clockBox.getText();
        clockBox.clear (juce::dontSendNotification);
        int sel = 0;
        for (const auto& uid : all())
            for (size_t k = 0; k < devs.size(); ++k)
                if (devs[k].uid == uid)
                {
                    clockBox.addItem (S (devs[k].name), (int) k + 1);
                    if (devs[k].uid == ses.clockCard || S (devs[k].name) == was) sel = (int) k + 1;
                }
        if (sel == 0 && clockBox.getNumItems() > 0) sel = clockBox.getItemId (0);
        clockBox.setSelectedId (sel, juce::dontSendNotification);
    }
    std::string clockUid() const { const int id = clockBox.getSelectedId(); return id > 0 ? devs[(size_t) id - 1].uid : std::string(); }
    void updateInfo()
    {
        const auto ch = all();
        // APLICAR: si hi ha alguna targeta marcada i ha canviat alguna cosa
        const bool changedNow = cols[0].order != appliedIn || cols[1].order != appliedOut || (ch.size() >= 2 && clockUid() != appliedClock);
        joinBtn.setEnabled (! ch.empty() && changedNow);
        clockBox.setEnabled (ch.size() >= 2);
        clockLabel.setEnabled (ch.size() >= 2);
        const bool active = ses.cards.size() >= 2 && multicard::exists();
        juce::String t;
        std::set<long> rates;
        for (const auto& uid : ch) if (const auto* d = dev (uid)) rates.insert (std::lround (d->rate));
        if (ch.size() >= 2 && rates.size() > 1) t << U ("Compte: no van a la mateixa freqüència; es posaran a la del rellotge (si poden).\n");
        if (ch.empty()) t << U ("(marca'n alguna)\n");
        else if (cols[0].order.empty()) t << U ("(cap a ENTRADES: sense entrades)\n");
        else if (cols[1].order.empty()) t << U ("(cap a SORTIDES: sense sortides)\n");
        if (joinBtn.isEnabled()) t << U ("Hi ha canvis: APLICAR per fer-los sonar.\n");
        // la d'ara
        if (auto* d = ses.dm.getCurrentAudioDevice())
        {
            const auto st = ses.dm.getAudioDeviceSetup();
            t << U ("Ara: ") << (active ? U ("sonen juntes ") + juce::String ((int) ses.cards.size()) + U (" targetes")
                                       : st.inputDeviceName == st.outputDeviceName || st.inputDeviceName.isEmpty() ? d->getName()
                                       : st.inputDeviceName + U (" (entrada) i ") + st.outputDeviceName + U (" (sortida)"))
              << U (", ") << d->getActiveInputChannels().countNumberOfSetBits() << U (" entrades i ")
              << d->getActiveOutputChannels().countNumberOfSetBits() << U (" sortides.");
        }
        else t << U ("Ara: cap targeta.");
        // l'entrada i la sortida, targetes diferents (a sota): JUCE les uneix amb un coixí d'un sol buffer, i fa talls
        // amb poca CPU (--talls-test: una punta d'un bloc al 50 % ja en fa). Un agregat d'aquí no en fa.
        const auto st = ses.dm.getAudioDeviceSetup();
        if (! active && st.inputDeviceName.isNotEmpty() && st.outputDeviceName.isNotEmpty() && st.inputDeviceName != st.outputDeviceName)
            t << U ("\nCompte: l'entrada (") << st.inputDeviceName << U (") i la sortida (") << st.outputDeviceName
              << U (") són targetes diferents. Així fan talls encara que la CPU vagi baixa. Marca ") << st.inputDeviceName
              << U (" a ENTRADES i ") << st.outputDeviceName << U (" a SORTIDES, amb ") << st.outputDeviceName << U (" de rellotge.");
        info.setText (t, juce::dontSendNotification);
    }
    void join()
    {
        report (ses.setCards (cols[0].order, cols[1].order, clockUid()));
        rebuild();
    }
    void report (const juce::String& err)
    {
        if (err.isNotEmpty())
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, U ("Targetes de so"), err);
    }

    Session& ses;
    juce::Label title, help, clockLabel, info;
    Column cols[2];                                  // ENTRADES, SORTIDES
    juce::ComboBox clockBox;
    RateBuffer rb;
    juce::Label rateLabel, bufLabel;
    juce::TextButton joinBtn, rescanBtn;
    std::vector<multicard::Device> devs;
    std::vector<std::string> appliedIn, appliedOut;  // el que sona ara (APLICAR s'encén si canvia)
    std::string appliedClock;
};

// ============================================================================================================
// Configuració -> Targetes de so, a Windows (on no hi ha l'agregat de CoreAudio): el controlador (ASIO, WASAPI,
// DirectSound), la targeta (o l'entrada i la sortida, si el controlador les separa), el tauler de la targeta (a l'ASIO,
// el buffer sovint només es tria allà) i, a sota, la freqüència i el buffer. Tots els canals de la targeta, oberts.
// ============================================================================================================
class DriverPanel : public juce::Component, private juce::ChangeListener
{
public:
    static constexpr int kWidth = 620;

    explicit DriverPanel (Session& s)
        : ses (s)
    {
        title.setText (U ("Targeta de so"), juce::dontSendNotification);
        title.setFont (font (14.0f, true));
        title.setColour (juce::Label::textColourId, text);
        addAndMakeVisible (title);
        help.setText (U ("Tria el controlador i la targeta. ASIO és el que va amb menys latència: el de la targeta (o ASIO4ALL, si "
                         "no en té). Amb ASIO, l'entrada i la sortida són la mateixa targeta i el buffer sovint es tria al tauler "
                         "de la targeta."),
                      juce::dontSendNotification);
        help.setFont (font (11.0f));
        help.setColour (juce::Label::textColourId, dimText);
        help.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (help);
        for (auto* l : { &typeLabel, &outLabel, &inLabel, &rateLabel, &bufLabel })
        {
            l->setFont (font (11.0f));
            l->setColour (juce::Label::textColourId, dimText);
            addAndMakeVisible (*l);
        }
        typeLabel.setText (U ("Controlador"), juce::dontSendNotification);
        inLabel.setText (U ("Entrada"), juce::dontSendNotification);
        rateLabel.setText (U ("Freqüència"), juce::dontSendNotification);
        bufLabel.setText (U ("Buffer"), juce::dontSendNotification);
        for (auto* b : { &typeBox, &outBox, &inBox, &rb.rate, &rb.buf }) addAndMakeVisible (*b);
        typeBox.onChange = [this] { setType(); };
        outBox.onChange = [this] { setDevices(); };
        inBox.onChange = [this] { setDevices(); };
        rb.rate.onChange = [this] { report (rb.apply (ses.dm)); done(); };
        rb.buf.onChange = [this] { report (rb.apply (ses.dm)); done(); };
        panelBtn.setButtonText (U ("TAULER DE LA TARGETA"));
        panelBtn.setTooltip (U ("Obre el tauler del controlador de la targeta (buffer, rellotge, entrades...)"));
        panelBtn.onClick = [this] { openPanel(); };
        addAndMakeVisible (panelBtn);
        rescanBtn.setButtonText (U ("TORNA A MIRAR"));
        rescanBtn.setTooltip (U ("Torna a mirar quines targetes hi ha (si n'has connectat una)"));
        rescanBtn.onClick = [this] { if (auto* t = ses.dm.getCurrentDeviceTypeObject()) t->scanForDevices(); fill(); };
        addAndMakeVisible (rescanBtn);
        info.setFont (font (11.0f));
        info.setColour (juce::Label::textColourId, text);
        info.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (info);
        ses.dm.addChangeListener (this);
        fill();
    }
    ~DriverPanel() override { ses.dm.removeChangeListener (this); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (m32ui::panel);
        g.setColour (grid);
        g.drawHorizontalLine (rb.rate.getY() - 8, 10.0f, (float) getWidth() - 10.0f);
    }
    void resized() override
    {
        auto a = getLocalBounds().reduced (12, 10);
        title.setBounds (a.removeFromTop (20));
        help.setBounds (a.removeFromTop (44));
        a.removeFromTop (4);
        auto line = [&] (juce::Label& l, juce::ComboBox& b)
        {
            auto r = a.removeFromTop (26);
            l.setBounds (r.removeFromLeft (90));
            b.setBounds (r.removeFromLeft (340).reduced (0, 1));
            a.removeFromTop (6);
        };
        line (typeLabel, typeBox);
        line (outLabel, outBox);
        inLabel.setVisible (separate);
        inBox.setVisible (separate);
        if (separate) line (inLabel, inBox);
        auto row = a.removeFromTop (28);
        panelBtn.setBounds (row.removeFromLeft (190).reduced (0, 1));
        rescanBtn.setBounds (row.removeFromRight (110).reduced (0, 1));
        a.removeFromTop (6);
        info.setBounds (a.removeFromTop (58));
        a.removeFromTop (16);
        row = a.removeFromTop (26);
        rateLabel.setBounds (row.removeFromLeft (76));
        rb.rate.setBounds (row.removeFromLeft (130).reduced (0, 1));
        row.removeFromLeft (24);
        bufLabel.setBounds (row.removeFromLeft (52));
        rb.buf.setBounds (row.removeFromLeft (190).reduced (0, 1));
        repaint();
    }
    int idealHeight() const { return 10 + 20 + 44 + 4 + (separate ? 3 : 2) * 32 + 28 + 6 + 58 + 16 + 26 + 14; }

private:
    // El nom de cada controlador, com el diu JUCE i com el diem aquí
    static juce::String typeName (const juce::String& t)
    {
        if (t == "Windows Audio") return U ("WASAPI (compartit)");
        if (t == "Windows Audio (Exclusive Mode)") return U ("WASAPI (exclusiu)");
        if (t == "Windows Audio (Low Latency Mode)") return U ("WASAPI (baixa latència)");
        return t;
    }
    void changeListenerCallback (juce::ChangeBroadcaster*) override { fill(); }

    // Els desplegables, tal com és ara la targeta
    void fill()
    {
        auto& dm = ses.dm;
        typeBox.clear (juce::dontSendNotification);
        const auto& types = dm.getAvailableDeviceTypes();
        for (int k = 0; k < types.size(); ++k)
        {
            typeBox.addItem (typeName (types[k]->getTypeName()), k + 1);
            if (types[k]->getTypeName() == dm.getCurrentAudioDeviceType()) typeBox.setSelectedId (k + 1, juce::dontSendNotification);
        }
        auto* t = dm.getCurrentDeviceTypeObject();
        const bool wasSeparate = separate;
        separate = t != nullptr && t->hasSeparateInputsAndOutputs();
        outLabel.setText (separate ? U ("Sortida") : U ("Targeta"), juce::dontSendNotification);
        const auto st = dm.getAudioDeviceSetup();
        // (amb entrada i sortida a part, la primera opció és "cap": només sortides, o només entrades)
        auto list = [&] (juce::ComboBox& b, juce::StringArray& names, bool inputs, const juce::String& cur)
        {
            b.clear (juce::dontSendNotification);
            names.clear();
            if (t == nullptr) return;
            if (separate) names.add ({});
            names.addArray (t->getDeviceNames (inputs));
            for (int k = 0; k < names.size(); ++k)
            {
                b.addItem (names[k].isEmpty() ? U ("(cap)") : names[k], k + 1);
                if (names[k] == cur) b.setSelectedId (k + 1, juce::dontSendNotification);
            }
            b.setTextWhenNothingSelected (U ("(cap targeta)"));
            b.setTextWhenNoChoicesAvailable (U ("(no n'hi ha cap)"));
        };
        list (outBox, outNames, false, st.outputDeviceName);
        list (inBox, inNames, true, st.inputDeviceName);
        auto* d = dm.getCurrentAudioDevice();
        panelBtn.setEnabled (d != nullptr && d->hasControlPanel());
        rb.fill (dm);
        updateInfo();
        if (separate != wasSeparate)
        {
            if (auto* w = findParentComponentOfClass<juce::DialogWindow>()) w->setSize (w->getWidth(), idealHeight() + w->getHeight() - getHeight());
            else setSize (getWidth() > 0 ? getWidth() : kWidth, idealHeight());
        }
        resized();
    }
    void updateInfo()
    {
        juce::String t;
        const auto& dm = ses.dm;
        if (dm.getCurrentAudioDeviceType() == "ASIO" && outNames.isEmpty())
            t << U ("No hi ha cap controlador ASIO instal·lat: el de la targeta (de la web del fabricant) o ASIO4ALL.\n");
        if (auto* d = dm.getCurrentAudioDevice())
        {
            const auto st = dm.getAudioDeviceSetup();
            const double rate = d->getCurrentSampleRate();
            const int lat = d->getInputLatencyInSamples() + d->getOutputLatencyInSamples();
            t << U ("Ara: ") << (separate && st.inputDeviceName.isNotEmpty() && st.inputDeviceName != st.outputDeviceName
                                     ? st.inputDeviceName + U (" (entrada) i ") + st.outputDeviceName + U (" (sortida)") : d->getName())
              << U (", ") << d->getActiveInputChannels().countNumberOfSetBits() << U (" entrades i ")
              << d->getActiveOutputChannels().countNumberOfSetBits() << U (" sortides");
            if (rate > 0 && lat > 0) t << U (". Latència d'anada i tornada: ") << juce::String (1000.0 * lat / rate, 1).replace (".", ",") << " ms";
            t << ".";
            if (separate && st.inputDeviceName.isNotEmpty() && st.outputDeviceName.isNotEmpty() && st.inputDeviceName != st.outputDeviceName)
                t << U ("\nCompte: l'entrada i la sortida són targetes diferents. Així fan talls encara que la CPU vagi baixa.");
            if (rb.sizes.size() == 1 && d->hasControlPanel()) t << U ("\nEl buffer d'aquesta targeta es tria al seu tauler.");
        }
        else t << U ("Ara: cap targeta.");
        info.setText (t, juce::dontSendNotification);
    }
    void setType()
    {
        const auto& types = ses.dm.getAvailableDeviceTypes();
        const int id = typeBox.getSelectedId();
        if (id <= 0 || id > types.size()) return;
        types[id - 1]->scanForDevices();
        ses.dm.setCurrentAudioDeviceType (types[id - 1]->getTypeName(), true);     // (obre la targeta de sempre d'aquest)
        done();
    }
    void setDevices()
    {
        auto name = [] (const juce::ComboBox& b, const juce::StringArray& names) { const int id = b.getSelectedId(); return id > 0 && id <= names.size() ? names[id - 1] : juce::String(); };
        auto setup = ses.dm.getAudioDeviceSetup();
        setup.outputDeviceName = name (outBox, outNames);
        setup.inputDeviceName = separate ? name (inBox, inNames) : setup.outputDeviceName;
        setup.useDefaultInputChannels = setup.useDefaultOutputChannels = true;
        report (ses.dm.setAudioDeviceSetup (setup, true));
        done();
    }
    // El tauler del controlador (és del sistema: mentre és obert, l'app no respon). Si hi ha canviat res, la targeta es
    // torna a obrir (com fa el selector de JUCE)
    void openPanel()
    {
        auto* d = ses.dm.getCurrentAudioDevice();
        if (d == nullptr || ! d->hasControlPanel()) return;
        bool reopen = false;
        {
            juce::Component modal;
            modal.setOpaque (true);
            modal.addToDesktop (0);
            modal.enterModalState();
            reopen = d->showControlPanel();
        }
        if (reopen) { ses.dm.closeAudioDevice(); ses.dm.restartLastAudioDevice(); }
        if (auto* top = getTopLevelComponent()) top->toFront (true);
        done();
    }
    void done() { ses.saveState(); fill(); }
    void report (const juce::String& err)
    {
        if (err.isNotEmpty())
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, U ("Targeta de so"), err);
    }

    Session& ses;
    juce::Label title, help, typeLabel, outLabel, inLabel, rateLabel, bufLabel, info;
    juce::ComboBox typeBox, outBox, inBox;
    juce::StringArray outNames, inNames;             // (les de outBox i inBox; "" és "cap")
    RateBuffer rb;
    juce::TextButton panelBtn, rescanBtn;
    bool separate = false;                           // el controlador té entrades i sortides a part (WASAPI, DirectSound)
};

// ============================================================================================================
// Canal -> Crea una llista de canals...: files (què i quants), en l'ordre que es crearan (▲ ▼), i CREA. Es creen totes
// alhora (un sol pas de desfer), cada una al final del seu grup (Model::addStrip: el model va per grups), així que dins de
// cada grup l'ordre és el de la llista (8 mono, 2 estèreo, 4 mono més). Recorda l'última llista.
// ============================================================================================================
class StripListDialog : public juce::Component
{
public:
    static constexpr int kWidth = 600, kRowH = 30, kMaxRows = 16, kMaxCount = 64;

    StripListDialog (Session& s, std::function<void()> created) : ses (s), onCreated (std::move (created))
    {
        title.setText (U ("Crea una llista de canals"), juce::dontSendNotification);
        title.setFont (font (15.0f, true));
        title.setColour (juce::Label::textColourId, text);
        addAndMakeVisible (title);
        help.setText (U ("Cada fila: què i quants. Es creen en aquest ordre (canvia'l amb ▲ ▼), cada una al final del seu grup "
                         "(canals, busos, matrius, mains). Els canals agafen les entrades físiques lliures següents."),
                      juce::dontSendNotification);
        help.setFont (font (11.0f));
        help.setColour (juce::Label::textColourId, dimText);
        help.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (help);
        addBtn.setButtonText (U ("+ FILA"));
        addBtn.setTooltip (U ("Una fila més al final (la mateixa mena que l'última)"));
        addBtn.onClick = [this] { if (! rows.empty() && (int) rows.size() < kMaxRows) { add (rows.back().type->getSelectedId() - 1, 1); relayout(); } };
        addAndMakeVisible (addBtn);
        createBtn.setButtonText (U ("CREA"));
        createBtn.setColour (juce::TextButton::buttonColourId, wingAccent.withAlpha (0.6f));
        createBtn.onClick = [this] { create(); };
        addAndMakeVisible (createBtn);
        cancelBtn.setButtonText (U ("CANCEL·LA"));
        cancelBtn.onClick = [this] { close(); };
        addAndMakeVisible (cancelBtn);
        info.setFont (font (11.0f));
        info.setColour (juce::Label::textColourId, text);
        addAndMakeVisible (info);
        // l'última llista ("tipus:quants,..."); la primera vegada, 8 canals mono
        for (const auto& item : juce::StringArray::fromTokens (ses.settings->getValue ("stripList", "0:8"), ",", {}))
            if (const int t = item.upToFirstOccurrenceOf (":", false, false).getIntValue(), n = item.fromFirstOccurrenceOf (":", false, false).getIntValue();
                t >= 0 && t < kTypes && n >= 1 && (int) rows.size() < kMaxRows)
                add (t, std::min (n, kMaxCount));
        if (rows.empty()) add (0, 8);
        relayout();
    }
    int idealHeight() const { return 10 + 22 + 34 + 6 + kRowH * (int) rows.size() + 4 + 28 + 10 + 18 + 10 + 30 + 10; }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (m32ui::panel);
        for (const auto& r : rows)
        {
            // el número de la fila i un punt del color del grup
            const auto b = r.type->getBounds();
            g.setColour (dimText); g.setFont (font (11.0f));
            g.drawText (juce::String (r.num) + ".", juce::Rectangle<int> (12, b.getY(), 22, b.getHeight()), juce::Justification::centredLeft);
            g.setColour (kindColour (kType (r.type->getSelectedId() - 1).kind));
            g.fillEllipse (juce::Rectangle<float> (34.0f, (float) b.getCentreY() - 4.0f, 8.0f, 8.0f));
        }
    }
    void resized() override
    {
        auto a = getLocalBounds().reduced (12, 10);
        title.setBounds (a.removeFromTop (22));
        help.setBounds (a.removeFromTop (34));
        a.removeFromTop (6);
        for (auto& r : rows)
        {
            auto line = a.removeFromTop (kRowH).reduced (0, 3);
            line.removeFromLeft (38);
            r.type->setBounds (line.removeFromLeft (170));
            line.removeFromLeft (6);
            r.count->setBounds (line.removeFromLeft (70));
            line.removeFromLeft (10);
            r.del->setBounds (line.removeFromRight (26));
            line.removeFromRight (4);
            r.down->setBounds (line.removeFromRight (26));
            r.up->setBounds (line.removeFromRight (26));
            line.removeFromRight (6);
            r.names->setBounds (line);
        }
        a.removeFromTop (4);
        addBtn.setBounds (a.removeFromTop (28).removeFromLeft (100).withTrimmedLeft (38).withWidth (100));
        a.removeFromTop (10);
        info.setBounds (a.removeFromTop (18));
        a.removeFromTop (10);
        auto b = a.removeFromTop (30);
        createBtn.setBounds (b.removeFromRight (120));
        b.removeFromRight (8);
        cancelBtn.setBounds (b.removeFromRight (120));
    }

private:
    struct Type { const char* name; Kind kind; bool stereo; };
    static constexpr int kTypes = 5;
    static const Type& kType (int t)
    {
        static const Type ts[kTypes] = { { "Canals mono", Kind::Channel, false }, { "Canals estèreo", Kind::Channel, true },
                                         { "Busos", Kind::Bus, true }, { "Matrius", Kind::Matrix, true }, { "Mains", Kind::Main, true } };
        return ts[juce::jlimit (0, kTypes - 1, t)];
    }
    struct Row
    {
        int num = 0;
        std::unique_ptr<juce::ComboBox> type, count;
        std::unique_ptr<juce::Label> names;                 // els noms que tindran (CH 9 ... CH 16)
        std::unique_ptr<ArrowBtn> up, down;
        std::unique_ptr<juce::TextButton> del;
    };

    void add (int t, int n)
    {
        Row r;
        r.type = std::make_unique<juce::ComboBox>();
        for (int k = 0; k < kTypes; ++k) r.type->addItem (U (kType (k).name), k + 1);
        r.type->setSelectedId (t + 1, juce::dontSendNotification);
        r.count = std::make_unique<juce::ComboBox>();
        for (int k = 1; k <= kMaxCount; ++k) r.count->addItem (juce::String (k), k);
        r.count->setSelectedId (n, juce::dontSendNotification);
        r.type->onChange = r.count->onChange = [this] { refresh(); };
        r.names = std::make_unique<juce::Label>();
        r.names->setFont (font (11.0f));
        r.names->setColour (juce::Label::textColourId, dimText);
        r.up = std::make_unique<ArrowBtn> (true);
        r.up->setTooltip (U ("Puja-la: es crea abans"));
        r.down = std::make_unique<ArrowBtn> (false);
        r.down->setTooltip (U ("Baixa-la: es crea després"));
        r.del = std::make_unique<juce::TextButton> (U ("×"));
        r.del->setTooltip (U ("Treu la fila"));
        juce::Component* row = r.type.get();                // (la fila es troba per la seva combo: l'índex canvia en moure-la)
        r.up->onClick = [this, row] { move (row, -1); };
        r.down->onClick = [this, row] { move (row, +1); };
        r.del->onClick = [this, row] { juce::MessageManager::callAsync ([sp = SafePointer<StripListDialog> (this), row] { if (sp != nullptr) sp->remove (row); }); };
        for (juce::Component* c : { (juce::Component*) r.type.get(), (juce::Component*) r.count.get(), (juce::Component*) r.names.get(),
                                    (juce::Component*) r.up.get(), (juce::Component*) r.down.get(), (juce::Component*) r.del.get() })
            addAndMakeVisible (c);
        rows.push_back (std::move (r));
    }
    int indexOf (juce::Component* row) const { for (size_t k = 0; k < rows.size(); ++k) if (rows[k].type.get() == row) return (int) k; return -1; }
    void move (juce::Component* row, int by)
    {
        const int k = indexOf (row), j = k + by;
        if (k < 0 || j < 0 || j >= (int) rows.size()) return;
        std::swap (rows[(size_t) k], rows[(size_t) j]);
        relayout();
    }
    void remove (juce::Component* row)
    {
        const int k = indexOf (row);
        if (k < 0 || rows.size() <= 1) return;
        rows.erase (rows.begin() + k);                      // (els components de la fila s'esborren amb ella)
        relayout();
    }
    // La mida del diàleg (segons les files) i els textos
    void relayout()
    {
        if (auto* w = findParentComponentOfClass<juce::DialogWindow>()) w->setSize (w->getWidth(), idealHeight() + w->getHeight() - getHeight());
        else setSize (getWidth() > 0 ? getWidth() : kWidth, idealHeight());
        resized();
        refresh();
    }
    // Els noms que tindrà cada fila (com Model::addStrip: el prefix i el número següent del seu grup), ▲ ▼ × i el total
    void refresh()
    {
        static const char* prefix[] = { "CH", "BUS", "MTX", "MAIN" };
        int next[4] = { 1, 1, 1, 1 }, total = 0;
        for (int id : ses.model.stripIds()) ++next[(int) ses.model.kind (id)];
        for (size_t k = 0; k < rows.size(); ++k)
        {
            Row& r = rows[k];
            r.num = (int) k + 1;
            const auto& t = kType (r.type->getSelectedId() - 1);
            const int n = r.count->getSelectedId(), first = next[(int) t.kind];
            next[(int) t.kind] += n;
            total += n;
            const juce::String p = prefix[(int) t.kind];
            r.names->setText (n == 1 ? p + " " + juce::String (first) : p + " " + juce::String (first) + U (" … ") + p + " " + juce::String (first + n - 1),
                              juce::dontSendNotification);
            r.up->setEnabled (k > 0);
            r.down->setEnabled (k + 1 < rows.size());
            r.del->setEnabled (rows.size() > 1);
        }
        addBtn.setEnabled ((int) rows.size() < kMaxRows);
        info.setText (U ("Es crearan ") + juce::String (total) + (total == 1 ? U (" tira.") : U (" tires.")), juce::dontSendNotification);
        repaint();
    }
    void create()
    {
        juce::StringArray saved;
        for (const auto& r : rows)
        {
            const int t = r.type->getSelectedId() - 1, n = r.count->getSelectedId();
            saved.add (juce::String (t) + ":" + juce::String (n));
            for (int i = 0; i < n; ++i) ses.selected = ses.model.addStrip (kType (t).kind, kType (t).stereo);
        }
        ses.settings->setValue ("stripList", saved.joinIntoString (","));
        ses.changed();
        if (onCreated) onCreated();
        close();
    }
    void close() { if (auto* dw = findParentComponentOfClass<juce::DialogWindow>()) dw->exitModalState (0); }

    Session& ses;
    std::function<void()> onCreated;
    juce::Label title, help, info;
    std::vector<Row> rows;
    juce::TextButton addBtn, createBtn, cancelBtn;
};

// A Windows (i on no hi ha l'agregat), el panell del controlador
#if JUCE_MAC
using SoundCardPanel = CardsPanel;
#else
using SoundCardPanel = DriverPanel;
#endif

// ============================================================================================================
// L'aplicació: finestra i menús
// ============================================================================================================
// ============================================================================================================
// La pantalla de càrrega: en engegar (mentre s'obre la targeta i els plugins del xou) i en obrir un xou. Una finestra
// sense vores, al davant i modal (mentrestant no es pot tocar res).
// ============================================================================================================
class LoadingScreen : public juce::Component, private juce::Timer
{
public:
    LoadingScreen()
    {
        icon = juce::ImageCache::getFromMemory (BinaryData::icona_png, BinaryData::icona_pngSize);
        setOpaque (false);
        setSize (600, 240);
        setAlwaysOnTop (true);
    }
    ~LoadingScreen() override { if (isCurrentlyModal()) exitModalState (0); }
    // centrada a sobre de la finestra (o de la pantalla, si no se'n veu cap)
    void show (const juce::Component* over)
    {
        if (! isOnDesktop()) addToDesktop (juce::ComponentPeer::windowHasDropShadow);
        if (over != nullptr && over->isShowing()) setCentrePosition (over->getScreenBounds().getCentre());
        else centreWithSize (getWidth(), getHeight());
        setVisible (true);
        toFront (false);
        if (! isCurrentlyModal()) enterModalState (false);
        startTimerHz (30);
    }
    // progress: 0..1, o < 0 si no se sap (una franja que va i ve)
    void set (const juce::String& title, const juce::String& status, const juce::String& detail, double progress)
    {
        if (title == t && status == st && detail == dt && progress == pr) return;
        t = title; st = status; dt = detail; pr = progress;
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (bg); g.fillRoundedRectangle (r, 14.0f);
        g.setColour (panelEdge); g.drawRoundedRectangle (r, 14.0f, 1.0f);
        g.drawImage (icon, juce::Rectangle<float> (24.0f, 28.0f, 184.0f, 184.0f), juce::RectanglePlacement::centred);

        const int x = 226, w = getWidth() - x - 32;
        g.setColour (wingAccent); g.setFont (font (24.0f, true));
        g.drawText ("CONSOLE LAB MIXER", x, 38, w, 30, juce::Justification::centredLeft);
        g.setColour (dimText); g.setFont (font (11.0f));
        g.drawText (U ("versió ") + JUCE_APPLICATION_VERSION_STRING, x, 66, w, 16, juce::Justification::centredLeft);
        g.setColour (text); g.setFont (font (16.0f, true));
        g.drawFittedText (t, x, 98, w, 22, juce::Justification::centredLeft, 1);
        g.setColour (dimText); g.setFont (font (12.0f));
        g.drawText (st, x, 132, w, 18, juce::Justification::centredLeft);

        const juce::Rectangle<float> bar ((float) x, 158.0f, (float) w, 6.0f);
        g.setColour (graphBg); g.fillRoundedRectangle (bar, 3.0f);
        g.setColour (wingAccent);
        if (pr >= 0.0) g.fillRoundedRectangle (bar.withWidth (std::max (6.0f, bar.getWidth() * (float) std::min (1.0, pr))), 3.0f);
        else
        {
            const float seg = bar.getWidth() * 0.25f, pos = (float) (0.5 - 0.5 * std::cos (phase)) * (bar.getWidth() - seg);
            g.fillRoundedRectangle (bar.withX (bar.getX() + pos).withWidth (seg), 3.0f);
        }
        g.setColour (dimText); g.setFont (font (11.0f));
        g.drawFittedText (dt, x, 172, w, 18, juce::Justification::centredLeft, 1);
    }

private:
    void timerCallback() override { if (pr < 0.0) { phase += 0.12; repaint(); } }

    juce::Image icon;
    juce::String t, st, dt;
    double pr = -1.0, phase = 0.0;
};

class MixerApp : public juce::JUCEApplication, public juce::MenuBarModel
{
public:
    const juce::String getApplicationName() override    { return "Console Lab Mixer"; }
    const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
    // (les captures i la prova dels plugins poden córrer amb el mesclador obert: no toquen la targeta ni desen res)
    bool moreThanOneInstanceAllowed() override
    {
        const auto p = getCommandLineParameters();
        return p.contains ("--shot") || p.contains ("--plugin-selftest") || p.contains ("--scan-test") || p.contains ("--latency-info") || p.contains ("--multicard-test") || p.contains ("--talls-test") || p.contains ("--record-test") || p.contains ("--template-test") || p.contains ("--scene-test") || p.contains ("--check-open") || p.contains ("--render") || p.contains ("--params");
    }

    void initialise (const juce::String& cmd) override
    {
        // --shot carpeta: captures de la finestra (per revisar el disseny) i surt
        const auto args = juce::StringArray::fromTokens (cmd, true);
        const int k = args.indexOf ("--shot");
        if (k >= 0) { shots (juce::File::getCurrentWorkingDirectory().getChildFile (args[k + 1].unquoted())); quit(); return; }
        // --plugin-selftest: obre plugins AU del sistema com a inserts i comprova el so, la latència i l'estat
        if (args.contains ("--plugin-selftest")) { setApplicationReturnValue (pluginSelftest() ? 0 : 1); quit(); return; }
        // --scan-test [VST3|AU]: la cerca de plugins de la finestra, sencera i amb una llista nova (en una carpeta
        // temporal: no toca la de l'app); quan acaba, escriu el registre i surt
        if (const int st = args.indexOf ("--scan-test"); st >= 0) { scanTest (args[st + 1].unquoted()); return; }
        // --latency-info: obre la targeta de la configuració i diu la latència que dona (entrada, sortida, buffer)
        if (args.contains ("--latency-info")) { latencyInfo(); quit(); return; }
        // --multicard-test: fa un agregat amb dues targetes del Mac, l'obre (sense tocar la configuració), mira que hi
        // hagi tots els canals i que soni, i el treu (MultiCard.h)
        if (args.contains ("--multicard-test")) { setApplicationReturnValue (multiCardTest() ? 0 : 1); quit(); return; }
        // --talls-test [segons] [carrega=%] [punta=%] [agregat]: obre la targeta de la configuració (sense el mesclador:
        // surt silenci) i compta els talls: els avisos del controlador i els que se senten (l'hora dels blocs, com el
        // mesurador). carrega: cada bloc gasta aquest tant del buffer; punta: un bloc cada segon en gasta aquest altre (com
        // en cridar una escena). agregat: si l'entrada i la sortida són targetes diferents, en fa un agregat (MultiCard.h;
        // la de sortida fa de rellotge) i ho prova també així.
        if (const int tt = args.indexOf ("--talls-test"); tt >= 0) { setApplicationReturnValue (tallsTest (args, tt) ? 0 : 1); quit(); return; }
        // --record-test: grava 1 s (el main i l'entrada d'un canal) a una carpeta temporal, sense targeta, i llegeix els WAV
        if (args.contains ("--record-test")) { setApplicationReturnValue (recordTest() ? 0 : 1); quit(); return; }
        // --template-test: les plantilles (en una carpeta temporal): desar-ne una no toca el xou, el xou nou que en surt no
        // té fitxer (Desa no la trepitja), i "Obre..." d'una plantilla fa el mateix
        if (args.contains ("--template-test")) { setApplicationReturnValue (templateTest() ? 0 : 1); quit(); return; }
        // --scene-test: les escenes amb el MIDI (Program Change, MSC, MTC) i l'LTC, com si arribessin (sense targeta ni
        // dispositius MIDI, i amb una configuració a part)
        if (args.contains ("--scene-test")) { setApplicationReturnValue (sceneTest() ? 0 : 1); quit(); return; }
        // --check-open [text] [quants]: obre els plugins de la llista de l'app (els que contenen el text) un per un, i diu
        // si s'obre el que diu el nom (Waves: vegeu PluginRack::createChecked). Els deixa oberts, com els inserts.
        // --render "plugin" entrada.wav sortida.wav ["Nom=valor" ...]: fa passar un fitxer per un plugin de la llista de l'app
        // (com un insert: estèreo, a la freqüència del fitxer) i desa el que en surt (WAV de 32 bits). El valor és el
        // text del plugin ("50", "8.00 ms") o normalitzat ("n:0.5"). Per mesurar plugins amb senyals propis (transitoris).
        if (const int rd = args.indexOf ("--render"); rd >= 0)
        {
            juce::StringArray sets;
            for (int i = rd + 4; i < args.size() && ! args[i].startsWith ("--"); ++i) sets.add (args[i].unquoted());
            setApplicationReturnValue (renderPlugin (args[rd + 1].unquoted(), args[rd + 2].unquoted(), args[rd + 3].unquoted(), sets) ? 0 : 1);
            quit(); return;
        }
        // --render-batch "plugin" entrada.wav feines.txt: moltes sortides amb el plugin obert una sola vegada (renderBatch)
        if (const int rb = args.indexOf ("--render-batch"); rb >= 0)
        {
            setApplicationReturnValue (renderBatch (args[rb + 1].unquoted(), args[rb + 2].unquoted(), args[rb + 3].unquoted()) ? 0 : 1);
            quit(); return;
        }
        // --params "plugin": la llista dels paràmetres (per a --render)
        if (const int pp = args.indexOf ("--params"); pp >= 0) { setApplicationReturnValue (listParams (args[pp + 1].unquoted()) ? 0 : 1); quit(); return; }
        if (const int co = args.indexOf ("--check-open"); co >= 0)
        {
            setApplicationReturnValue (checkOpen (args[co + 1].unquoted(), args[co + 2].getIntValue()) ? 0 : 1);
            quit(); return;
        }
        // la pantalla de càrrega primer (obrir la targeta atura el fil de missatges una estona): la sessió, quan ja s'ha
        // pintat
        starting = true;
        loadingSince = juce::Time::getMillisecondCounterHiRes();
        loading = std::make_unique<LoadingScreen>();
        loading->set (U ("Console Lab Mixer"), U ("Obrint la targeta de so..."), {}, -1.0);
        loading->show (nullptr);
        juce::Timer::callAfterDelay (120, [this] { startSession(); });
    }
    void startSession()
    {
        ses = std::make_unique<Session>();
        ses->openScenes = [this] { openScenes(); };
        ses->onLoad = [this] { updateLoading(); };
        window = std::make_unique<Window> (*ses, false);                    // (es veu quan el xou és a punt)
        // les dreceres de teclat (⌘N, ⌘O, ⌘S, ⇧⌘S, ⇧⌘C, ⇧⌘V): ordres de l'app, als menús i a la finestra
        commands.registerAllCommandsForTarget (this);
        window->addKeyListener (commands.getKeyMappings());
        if (auto* v = view()) v->setKeys (commands.getKeyMappings());
        setApplicationCommandManagerToWatch (&commands);
       #if JUCE_MAC
        juce::MenuBarModel::setMacMainMenu (this);
       #else
        window->setMenuBar (this);
       #endif
        updateLoading();
    }
    void shutdown() override
    {
        loading = nullptr;
       #if JUCE_MAC
        juce::MenuBarModel::setMacMainMenu (nullptr);
       #endif
        setApplicationCommandManagerToWatch (nullptr);          // (abans que s'esborri commands)
        if (window != nullptr) window->removeKeyListener (commands.getKeyMappings());
        scanWindow = nullptr;
        scenesWindow = nullptr;
        pluginWindow = nullptr;
        testWin = nullptr;
        testRack = nullptr;
        testProps = nullptr;
        window = nullptr;
        ses = nullptr;
    }
    void systemRequestedQuit() override { quit(); }

    // ---- Les ordres amb drecera de teclat ----------------------------------------------------------------
    enum Cmd { cmdNew = 0x2001, cmdOpen, cmdSave, cmdSaveAs, cmdCopyStrip, cmdPasteStrip, cmdUndo, cmdRedo, cmdRecord, cmdScenes, cmdGo, cmdBack };
    void getAllCommands (juce::Array<juce::CommandID>& c) override
    {
        juce::JUCEApplication::getAllCommands (c);                        // (Surt: ⌘Q)
        c.addArray ({ cmdNew, cmdOpen, cmdSave, cmdSaveAs, cmdCopyStrip, cmdPasteStrip, cmdUndo, cmdRedo, cmdRecord, cmdScenes, cmdGo, cmdBack });
    }
    void getCommandInfo (juce::CommandID id, juce::ApplicationCommandInfo& info) override
    {
        const auto cmd = juce::ModifierKeys::commandModifier, shift = juce::ModifierKeys::shiftModifier;
        switch (id)
        {
            case cmdNew:    info.setInfo (U ("Xou nou"), {}, "Arxiu", 0); info.addDefaultKeypress ('n', cmd); break;
            case cmdScenes: info.setInfo (U ("Escenes..."), {}, "Escenes", 0); info.addDefaultKeypress ('e', cmd); break;
            case cmdGo:
                info.setInfo (U ("GO: la part següent"), {}, "Escenes", 0);
                info.setActive (ses != nullptr && mixer::scenes::count (ses->model) > 0);
                info.addDefaultKeypress ('g', cmd);
                break;
            case cmdBack:
                info.setInfo (U ("La part d'abans"), {}, "Escenes", 0);
                info.setActive (ses != nullptr && ses->cueSong >= 0);
                info.addDefaultKeypress ('g', cmd | shift);
                break;
            case cmdOpen:   info.setInfo (U ("Obre..."), {}, "Arxiu", 0); info.addDefaultKeypress ('o', cmd); break;
            case cmdSave:   info.setInfo ("Desa", {}, "Arxiu", 0); info.addDefaultKeypress ('s', cmd); break;
            case cmdSaveAs: info.setInfo ("Desa com a...", {}, "Arxiu", 0); info.addDefaultKeypress ('s', cmd | shift); break;
            case cmdRecord:
                info.setInfo (ses != nullptr && ses->recording ? U ("Para de gravar") : U ("Grava"), {}, "Arxiu", 0);
                info.addDefaultKeypress ('r', cmd);
                break;
            case cmdUndo:
                info.setInfo (U ("Desfés"), {}, "Edita", 0);
                info.setActive (ses != nullptr && ses->canUndo());
                info.addDefaultKeypress ('z', cmd);
                break;
            case cmdRedo:
                info.setInfo (U ("Refés"), {}, "Edita", 0);
                info.setActive (ses != nullptr && ses->canRedo());
                info.addDefaultKeypress ('z', cmd | shift);
                break;
            case cmdCopyStrip:
                info.setInfo (U ("Copia la tira oberta"), {}, "Canal", 0);
                info.setActive (ses != nullptr && ses->model.strip (ses->selected) != nullptr);
                info.addDefaultKeypress ('c', cmd | shift);
                break;
            case cmdPasteStrip:
                info.setInfo (U ("Enganxa la tira copiada..."), {}, "Canal", 0);
                info.addDefaultKeypress ('v', cmd | shift);
                break;
            default: juce::JUCEApplication::getCommandInfo (id, info); break;
        }
    }
    bool perform (const InvocationInfo& info) override
    {
        if (ses == nullptr) return juce::JUCEApplication::perform (info);
        switch (info.commandID)
        {
            case cmdNew:        menuItemSelected (1, 0); return true;
            case cmdOpen:       menuItemSelected (2, 0); return true;
            case cmdSave:       menuItemSelected (3, 0); return true;
            case cmdSaveAs:     menuItemSelected (4, 0); return true;
            case cmdRecord:
                if (ses->recording) ses->stopRecording();
                else if (const auto e = ses->startRecording(); e.isNotEmpty()) juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, U ("Gravar"), e);
                commands.commandStatusChanged();
                return true;
            case cmdUndo:       ses->undo(); return true;
            case cmdScenes:     openScenes(); return true;
            case cmdGo:         ses->go(); return true;
            case cmdBack:       ses->back(); return true;
            case cmdRedo:       ses->redo(); return true;
            case cmdCopyStrip:  copyStripToClipboard (*ses, ses->selected); return true;
            case cmdPasteStrip: pasteStripDialog (*ses); return true;
            default:            return juce::JUCEApplication::perform (info);
        }
    }

    juce::StringArray getMenuBarNames() override { return { "Arxiu", "Edita", U ("Visualització"), "Canal", "Escenes", U ("Configuració") }; }
    juce::PopupMenu getMenuForIndex (int idx, const juce::String&) override
    {
        juce::PopupMenu m;
        if (idx == 0)
        {
            m.addCommandItem (&commands, cmdNew);
            {
                // les plantilles: cadascuna fa un xou nou (sense fitxer)
                juce::PopupMenu tpl;
                const auto list = ses->templates();
                for (int k = 0; k < std::min (list.size(), kTemplateMax); ++k) tpl.addItem (300 + k, list[k].getFileNameWithoutExtension());
                if (list.isEmpty()) tpl.addItem (297, U ("(cap: Arxiu → Desa com a plantilla...)"), false);
                tpl.addSeparator();
                tpl.addItem (298, U ("Mostra la carpeta de les plantilles"));
                m.addSubMenu (U ("Xou nou des d'una plantilla"), tpl);
            }
            m.addCommandItem (&commands, cmdOpen);
            {
                // els últims xous (els que ja no hi són surten apagats)
                juce::PopupMenu rec;
                const auto list = ses->recentShows();
                for (int k = 0; k < list.size(); ++k)
                {
                    const juce::File f (list[k]);
                    rec.addItem (200 + k, f.getFileNameWithoutExtension() + U ("   —   ") + f.getParentDirectory().getFullPathName().replace (
                                     juce::File::getSpecialLocation (juce::File::userHomeDirectory).getFullPathName(), "~"),
                                 f.existsAsFile(), f == ses->currentFile);
                }
                if (! list.isEmpty()) rec.addSeparator();
                rec.addItem (199, U ("Esborra la llista"), ! list.isEmpty());
                m.addSubMenu (U ("Obre'n un de recent"), rec, ! list.isEmpty());
            }
            m.addSeparator();
            m.addCommandItem (&commands, cmdSave);                   // (sense fitxer: com "Desa com a...")
            m.addCommandItem (&commands, cmdSaveAs);
            m.addItem (6, U ("Desa com a plantilla..."));
            m.addSeparator();
            m.addCommandItem (&commands, cmdRecord);
            m.addItem (5, U ("Gravació..."));
        }
        else if (idx == 1)
        {
            m.addCommandItem (&commands, cmdUndo);
            m.addCommandItem (&commands, cmdRedo);
        }
        else if (idx == 2)
        {
            // les pàgines, cadascuna en una finestra a part (o a la principal)
            for (int k = 0; k < 3; ++k)
                m.addItem (50 + k, juce::String (MixerView::kNames[k]) + U (" en una finestra a part"), view() != nullptr, view() != nullptr && view()->isApart (k));
            m.addSeparator();
            m.addItem (53, U ("Sense gràfics (controls més grans)"), true, ses->noGraphs());
        }
        else if (idx == 3)
        {
            m.addItem (10, "Afegeix un canal mono");
            m.addItem (11, U ("Afegeix un canal estèreo"));
            m.addItem (12, "Afegeix un bus");
            m.addItem (13, "Afegeix una matriu");
            m.addItem (14, "Afegeix un main");
            m.addItem (18, U ("Crea una llista de canals..."));
            m.addSeparator();
            m.addItem (15, "Esborra el canal obert", ses->model.strip (ses->selected) != nullptr);
            m.addSeparator();
            m.addCommandItem (&commands, cmdCopyStrip);
            m.addCommandItem (&commands, cmdPasteStrip);
            m.addSeparator();
            m.addItem (17, U ("Gangs..."));
            m.addSeparator();
            m.addItem (16, "Treu tots els solos", ses->model.anySolo());
        }
        else if (idx == 4)
        {
            m.addCommandItem (&commands, cmdScenes);
            m.addSeparator();
            m.addCommandItem (&commands, cmdGo);
            m.addCommandItem (&commands, cmdBack);
            m.addSeparator();
            m.addItem (40, U ("Escena nova (amb la taula d'ara)"));
            m.addItem (41, U ("Part nova a l'escena d'ara (amb la taula d'ara)"), ses->cueSong >= 0);
            m.addItem (42, U ("Desa la taula a la part d'ara") + (mixer::scenes::valid (ses->model, ses->cueSong, ses->cueSub)
                                                                    ? U (" (") + juce::String (ses->cueSong + 1) + "." + juce::String (ses->cueSub + 1) + ")" : juce::String()),
                       mixer::scenes::valid (ses->model, ses->cueSong, ses->cueSub));
            m.addSeparator();
            m.addItem (43, U ("Segueix el timecode"), true, ses->tcFollow());
            m.addItem (44, U ("MIDI i timecode..."));
        }
        else if (idx == 5)
        {
            m.addItem (20, U ("Targetes de so..."));
            m.addItem (22, U ("Cerca plugins..."));
            m.addItem (21, U ("Llista de plugins..."));
            juce::PopupMenu th;
            const int set = ses->threadSetting();
            th.addItem (30, U ("Automàtic (segons la feina: ara ") + juce::String (ses->activeThreads()) + ")", true, set < 0);
            th.addItem (31, U ("Cap (tot al fil de la targeta)"), true, set == 0);
            for (int n : { 1, 2, 4, 6, 8 })
                if (n <= ses->maxThreads()) th.addItem (31 + n, juce::String (n), true, set == n);
            m.addSubMenu (U ("Fils de càlcul"), th);
        }
        return m;
    }
    void menuItemSelected (int id, int) override
    {
        Session& s = *ses;
        if (id >= 200 && id < 200 + Session::kRecentMax)
        {
            const juce::File f (s.recentShows()[id - 200]);
            if (f.existsAsFile()) askToSave ([this, f] { ses->open (f); });
            return;
        }
        if (id >= 300 && id < 300 + kTemplateMax)
        {
            const juce::File f = s.templates()[id - 300];
            if (f.existsAsFile()) askToSave ([this, f] { ses->openTemplate (f); });
            return;
        }
        switch (id)
        {
            case 298: s.templatesDir().createDirectory(); s.templatesDir().startAsProcess(); break;
            case 6: saveTemplateDialog(); break;
            case 50: case 51: case 52: if (auto* v = view()) v->setApart (id - 50, ! v->isApart (id - 50)); break;
            case 53: s.setNoGraphs (! s.noGraphs()); break;
            case 1: askToSave ([this] { ses->newScene(); }); break;
            case 2:
                chooser = std::make_unique<juce::FileChooser> (U ("Obre un xou"), s.currentFile.existsAsFile() ? s.currentFile.getParentDirectory() : juce::File(), "*.clmix;*.json;*.clmtpl");
                chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                      [this] (const juce::FileChooser& fc)
                                      {
                                          const auto f = fc.getResult();
                                          if (f.existsAsFile()) askToSave ([this, f] { ses->open (f); });
                                      });
                break;
            case 3: if (s.currentFile.existsAsFile()) s.saveTo (s.currentFile); else saveAs(); break;   // (xou nou o fitxer esborrat)
            case 199: s.clearRecent(); break;
            case 4: saveAs(); break;
            case 5: openRecordDialog (s); break;
            case 10: s.selected = s.model.addStrip (Kind::Channel, false); revealNew(); s.changed(); break;
            case 11: s.selected = s.model.addStrip (Kind::Channel, true); revealNew(); s.changed(); break;
            case 12: s.selected = s.model.addStrip (Kind::Bus, true); revealNew(); s.changed(); break;
            case 13: s.selected = s.model.addStrip (Kind::Matrix, true); revealNew(); s.changed(); break;
            case 14: s.selected = s.model.addStrip (Kind::Main, true); revealNew(); s.changed(); break;
            case 15: s.model.removeStrip (s.selected); s.selected = -1; s.changed(); break;
            case 16: s.model.clearSolo(); s.changed(); break;
            case 17: gangsDialog (s, std::max (0, s.model.gangOf (s.selected))); break;
            case 18:
            {
                auto* d = new StripListDialog (s, [this] { revealNew(); });
                d->setSize (StripListDialog::kWidth, d->idealHeight());
                juce::DialogWindow::LaunchOptions o;
                o.content.setOwned (d);
                o.dialogTitle = U ("Crea una llista de canals");
                o.dialogBackgroundColour = m32ui::panel;
                o.escapeKeyTriggersCloseButton = true;
                o.useNativeTitleBar = true;
                o.resizable = false;
                o.launchAsync();
                break;
            }
            case 40: s.addSong(); break;
            case 41: s.addPart (s.cueSong, s.cueSub >= 0 ? s.cueSub : mixer::scenes::subCount (s.model, s.cueSong) - 1); break;
            case 42: s.storeCue (s.cueSong, s.cueSub); break;
            case 43: s.setTcFollow (! s.tcFollow()); break;
            case 44: openScenes (2); break;
            case 30: s.setThreadSetting (-1); break;
            case 31: case 32: case 33: case 35: case 37: case 39: s.setThreadSetting (id - 31); break;
            case 20:
            {
                auto* sel = new SoundCardPanel (s);
                sel->setSize (SoundCardPanel::kWidth, sel->idealHeight());
                juce::DialogWindow::LaunchOptions o;
                o.content.setOwned (sel);
                o.dialogTitle = "Targetes de so";
                o.dialogBackgroundColour = m32ui::panel;
                o.escapeKeyTriggersCloseButton = true;
                o.useNativeTitleBar = true;
                o.resizable = false;
                o.launchAsync();
                break;
            }
            case 21:
            {
                // La llista de plugins: "Options..." -> "Scan for new or updated..." per buscar-los
                if (pluginWindow != nullptr) { pluginWindow->toFront (true); break; }
                if (scanWindow != nullptr) { scanWindow->toFront (true); break; }      // (no dues cerques alhora)
                auto* list = new juce::PluginListComponent (s.rack->formats, s.rack->known, s.rack->deadMansPedal(), s.settings.get(), true);
                list->setSize (760, 520);
                pluginWindow = std::make_unique<PluginWindow> (list, [this] { juce::MessageManager::callAsync ([this] { pluginWindow = nullptr; ses->changed(); }); });
                break;
            }
            case 22:
            {
                // La cerca pròpia: un fitxer cada vegada al fil de missatges (com el FxProbe), dient per on va (vegeu PluginScan.h)
                if (scanWindow != nullptr) { scanWindow->toFront (true); break; }
                if (pluginWindow != nullptr) pluginWindow = nullptr;
                scanWindow = std::make_unique<PluginScanWindow> (*s.rack, [this] { ses->changed(); },
                                                                 [this] { juce::MessageManager::callAsync ([this] { scanWindow = nullptr; }); });
                break;
            }
            default: break;
        }
    }

private:
    // ---- La pantalla de càrrega (Session::load): a cada pas, el plugin que s'obre; en acabar es queda un moment ("A punt")
    // i es tanca (i, en engegar, surt la finestra)
    std::unique_ptr<LoadingScreen> loading;
    double loadingSince = 0.0;
    int loadingGen = 0;
    bool starting = false;                                                   // (en engegar: la finestra encara no es veu)
    void updateLoading()
    {
        if (ses == nullptr) return;
        const auto& l = ses->load;
        if (l.on)
        {
            ++loadingGen;                                                    // (un tancament pendent ja no val)
            if (loading == nullptr)
            {
                loading = std::make_unique<LoadingScreen>();
                loadingSince = juce::Time::getMillisecondCounterHiRes();
            }
            if (l.what.isEmpty()) loading->set (ses->sceneName(), U ("Preparant el xou..."), {}, -1.0);
            else loading->set (ses->sceneName(), U ("Carregant els plugins: ") + juce::String (std::min (l.done + 1, l.total)) + U (" de ") + juce::String (l.total),
                               l.what, (double) l.done / std::max (1, l.total));
            if (! loading->isShowing()) loading->show (window != nullptr && window->isVisible() ? window.get() : nullptr);
            return;
        }
        if (loading == nullptr) return;
        loading->set (ses->sceneName(), U ("A punt"), {}, 1.0);
        const int gen = ++loadingGen;
        const double minMs = starting ? 1200.0 : 450.0;                      // (que es pugui llegir)
        const int wait = (int) std::max (0.0, minMs - (juce::Time::getMillisecondCounterHiRes() - loadingSince));
        juce::Timer::callAfterDelay (wait, [this, gen]
        {
            if (gen != loadingGen || ses == nullptr || ses->load.on) return;
            loading = nullptr;
            if (starting && window != nullptr) { starting = false; window->setVisible (true); window->toFront (true); }
        });
    }

    static constexpr int kTemplateMax = 90;                              // (els del menú: 300...)
    // Desa com a plantilla: el nom (el del xou d'ara, o el de la plantilla d'on ve); si ja n'hi ha una amb aquest nom,
    // pregunta si la substitueix
    void saveTemplateDialog()
    {
        Session& s = *ses;
        auto* aw = new juce::AlertWindow (U ("Desa com a plantilla"),
                                          U ("La plantilla és el xou d'ara tal com està: en sortirà un xou nou ja configurat "
                                             "(Arxiu → Xou nou des d'una plantilla). El xou d'ara no canvia."),
                                          juce::MessageBoxIconType::NoIcon);
        aw->addTextEditor ("nom", s.currentFile.existsAsFile() ? s.currentFile.getFileNameWithoutExtension() : s.fromTemplate, U ("Nom:"));
        aw->addButton (U ("Desa"), 1, juce::KeyPress (juce::KeyPress::returnKey));
        aw->addButton (U ("Cancel·la"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
        aw->enterModalState (true, juce::ModalCallbackFunction::create ([this, aw] (int r)
        {
            const juce::String name = aw->getTextEditorContents ("nom").trim();
            if (r != 1 || name.isEmpty()) return;
            auto save = [this, name]
            {
                if (! ses->saveTemplate (name))
                    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, U ("Desa com a plantilla"), U ("No s'ha pogut desar la plantilla."));
            };
            if (! ses->templateFile (name).existsAsFile()) { save(); return; }
            juce::AlertWindow::showAsync (juce::MessageBoxOptions::makeOptionsOkCancel (juce::MessageBoxIconType::QuestionIcon, U ("Desa com a plantilla"),
                                              U ("Ja hi ha una plantilla \"") + name + U ("\". La vols substituir?"), U ("Substitueix"), U ("Cancel·la")),
                                          [save] (int k) { if (k == 1) save(); });
        }), true);
    }
    // then: el que es fa si es desa bé (si es cancel·la el diàleg, res)
    void saveAs (std::function<void()> then = {})
    {
        Session& s = *ses;
        chooser = std::make_unique<juce::FileChooser> (U ("Desa el xou"), s.currentFile.existsAsFile() ? s.currentFile : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                                                           .getChildFile (juce::File::createLegalFileName (s.fromTemplate.isNotEmpty() ? s.fromTemplate : juce::String ("xou")) + ".clmix"), "*.clmix");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this, then] (const juce::FileChooser& fc)
                              {
                                  auto f = fc.getResult();
                                  if (f != juce::File() && ses->saveTo (f.withFileExtension (".clmix")) && then) then();
                              });
    }
    // Abans de canviar de xou (nou o obrir-ne un): si hi ha canvis sense desar, pregunta què se'n fa.
    void askToSave (std::function<void()> then)
    {
        Session& s = *ses;
        if (! s.hasUnsaved()) { then(); return; }
        const auto name = s.currentFile.existsAsFile() ? U ("\"") + s.currentFile.getFileNameWithoutExtension() + U ("\"") : U ("El xou d'ara");
        juce::AlertWindow::showAsync (juce::MessageBoxOptions::makeOptionsYesNoCancel (juce::MessageBoxIconType::QuestionIcon, U ("Canvis sense desar"),
                                          name + U (" té canvis sense desar. Els vols desar abans de continuar?"),
                                          U ("Desa"), U ("No desis"), U ("Cancel·la")),
            [this, then] (int r)
            {
                if (r == 2) { then(); return; }                          // no desis: es perden
                if (r != 1) return;                                      // cancel·la: no es fa res
                if (ses->currentFile.existsAsFile())
                {
                    if (ses->saveTo (ses->currentFile)) then();
                    else juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, U ("Desa"), U ("No s'ha pogut desar el xou."));
                }
                else saveAs (then);                                      // (xou nou: tria on)
            });
    }
    MixerView* view() const
    {
        if (auto* f = window != nullptr ? dynamic_cast<FitView*> (window->getContentComponent()) : nullptr) return dynamic_cast<MixerView*> (&f->inner());
        return nullptr;
    }
    void revealNew() { if (auto* v = view()) v->revealNew(); }
    // La finestra de les escenes (una sola; tab: la pestanya, -1 la que hi havia)
    void openScenes (int tab = -1)
    {
        if (scenesWindow == nullptr)
        {
            scenesWindow = std::make_unique<ScenesWindow> (*ses, [this] { juce::MessageManager::callAsync ([this] { scenesWindow = nullptr; }); });
            scenesWindow->addKeyListener (commands.getKeyMappings());
        }
        if (tab >= 0) if (auto* p = dynamic_cast<ScenesPanel*> (scenesWindow->getContentComponent())) p->showTab (tab);
        scenesWindow->toFront (true);
    }

    void shots (const juce::File& dir)
    {
        dir.createDirectory();
        Session s (true);
        auto& m = s.model;
        std::vector<int> ids;                                             // (el main primer, i després els canals)
        for (int id : m.stripIds()) if (m.kind (id) == Kind::Main) ids.push_back (id);
        for (int id : m.stripIds()) if (m.kind (id) != Kind::Main) ids.push_back (id);
        const int bus = m.addStrip (Kind::Bus, true), mtx = m.addStrip (Kind::Matrix, true);
        m.addSend (ids[1], bus, -6.0f); m.addSend (ids[2], bus, -3.0f); m.addSend (ids[0], mtx);
        m.setText (ids[1], "name", "Kick"); m.setText (ids[2], "name", "Caixa");
        m.setFlag (ids[1], "dyn/on", true); m.setFlag (ids[1], "gate/on", true);
        // (la primera, la triada: una campana dinàmica, amb el llindar a mà)
        m.addEqBand (ids[1], mixer::pq::Bell, 400, -2, 2, 12); m.addEqBand (ids[1], mixer::pq::LowCut, 60, 0, 1, 24);
        m.addEqBand (ids[1], mixer::pq::Bell, 3500, 5, 1.2, 12); m.addEqBand (ids[1], mixer::pq::HighShelf, 9000, 3, 0.8, 12);
        m.setNum (ids[1], "eq/bands/0/range", -6); m.setFlag (ids[1], "eq/bands/0/auto", false); m.setNum (ids[1], "eq/bands/0/thr", -24);
        m.setNum (ids[1], "eq/bands/2/range", 4);
        m.setFlag (ids[1], "eq/bands/0/dyn", true); m.setFlag (ids[1], "eq/bands/2/dyn", true);
        m.setFlag (ids[1], "lc/on", true);
        m.setDynModel (ids[2], "dyn", "LA2A-C"); m.setFlag (ids[2], "dyn/on", true);
        m.setNum (ids[3], "fdr", -12); m.setNum (ids[4], "pan", -60); m.setFlag (ids[5], "mute", true);
        m.setOut (2, mixer::kMonitorId, mixer::TapPost, 0); m.setOut (3, mixer::kMonitorId, mixer::TapPost, 1);
        m.setSolo (ids[2], true);
        m.addFxInsert (ids[2], "shot-fx", "HALL");
        m.addFxInsert (ids[2], "shot-fx2", "ST-DL");
        s.publishNow();
        MixerView v (s);
        v.setSize (1400, 820);
        auto snap = [&] (const juce::String& name)
        {
            v.step();
            juce::File f = dir.getChildFile (name + ".png");
            f.deleteFile();
            juce::FileOutputStream out (f);
            juce::PNGImageFormat().writeImageToStream (v.createComponentSnapshot (v.getLocalBounds(), true, 1.0f), out);
        };
        {   // les escenes del xou (la barra de dalt i, més avall, la finestra), amb el timecode corrent
            namespace sc = mixer::scenes;
            auto song = [&] (const char* name, std::initializer_list<std::pair<const char*, const char*>> parts)
            {
                const int k = s.addSong();
                sc::setSongName (m, k, name);
                int j = 0;
                for (const auto& [pn, t] : parts)
                {
                    if (j > 0) s.addPart (k, j - 1);
                    sc::setSubName (m, k, j, pn); sc::setTc (m, k, j, t);
                    ++j;
                }
                return k;
            };
            song ("Obertura", { { "Intro", "01:00:00:00" }, { "Entra la banda", "01:00:32:00" }, { "Final", "01:03:10:00" } });
            const int b2 = song ("Balada", { { "Piano sol", "02:00:00:00" }, { "Tornada", "02:01:05:12" } });
            sc::setProgram (m, b2, 12);
            song ("Bis", { { U ("Tot a punt").toRawUTF8(), "" } });
            using MM = mixer::Model;
            MM::Scope only; only.mods = MM::ModMute;
            for (int id : { ids[1], ids[2], bus }) only.strips[id] = MM::ModFader | MM::ModSends;
            sc::setScope (m, 1, 1, only);
            m.setSafe (ids[5], true);
            m.setSafeMods (ids[3], MM::ModEq | MM::ModMute);
            m.setGlobalSafeMods (MM::ModName);
            s.recallCue (0, 1);
            s.prepareLtc (48000.0);
            mixer::tc::Time t0; mixer::tc::parse ("01:00:40:00", t0);
            const auto x = mixer::tc::ltcSignal (t0, 5, 48000.0, 0.3f);
            s.feedLtc (x.data(), (int) x.size());
            s.pollCues();
            s.publishNow();
        }
        s.selected = ids[1];
        m.setColour (ids[1], "E0412B"); m.setColour (ids[2], "3F6FE0"); m.setColour (bus, "3FBF6A");
        m.setColourStrong (ids[1], true);                                  // (el Kick, FORT; el canal 3, vermell matisat)
        m.setColour (ids[3], softColour (juce::Colour (0xffe0412b)).toDisplayString (false).toStdString());
        {   // GANGS: les veus (fader, mute, EQ i envios) i els toms (fader i mute)
            using MM = mixer::Model;
            const int gv = m.addGang ("VEUS", "4FB3E8", MM::ModFader | MM::ModMute | MM::ModEq | MM::ModSends);
            m.setGangStrips (gv, { ids[4], ids[5] });
            const int gt = m.addGang ("TOMS", "8F6BD8", MM::ModFader | MM::ModMute);
            m.setGangStrips (gt, { ids[6], ids[7] });
        }
        v.setPage (0); v.setBank (0); snap ("mixer_canals");
        m.moveInAll (bus, 2); m.moveInAll (mtx, 4); s.publishNow();       // TOTS: busos i matrius entre els canals
        v.setOrdering (true); snap ("mixer_canals_tots_lliure"); v.setOrdering (false);
        m.clearAllOrder(); s.publishNow();
        v.setOrdering (true); snap ("mixer_canals_ordena"); v.setOrdering (false);
        v.setSof (bus); snap ("mixer_canals_sof");
        {
            const int sub = m.addStrip (Kind::Bus, true);
            m.setText (sub, "name", "SUBGRUP BAT."); m.setText (sub, "mode", "sub");
            m.addSend (ids[1], sub, -144.0f); m.addSend (ids[2], sub, -144.0f); m.setFlag (ids[2], m.sendPath (ids[2], sub) + "/on", false);
            s.publishNow(); v.step();
            v.setSof (sub); snap ("mixer_canals_sof_subgrup");
            m.removeStrip (sub); s.publishNow();
        }
        v.setSof (-1);
        v.setBank (2); snap ("mixer_canals_busos");
        v.setBank (0);
        v.setPage (1); snap ("mixer_canal");
        s.setNoGraphs (true); snap ("mixer_canal_sense_grafics"); s.setNoGraphs (false);
        s.selected = ids[2]; s.changed(); snap ("mixer_canal_la2a");
        s.selected = bus; s.changed(); snap ("mixer_canal_bus");
        {   // el Wave Designer al COMP i el Transient Designer (circuit) al GATE (fxkit/dyn)
            m.setDynModel (ids[3], "dyn", "WAVE"); m.setFlag (ids[3], "dyn/on", true); m.setNum (ids[3], "dyn/att", 60);
            m.setDynModel (ids[3], "gate", "SPLTD-C"); m.setFlag (ids[3], "gate/on", true); m.setNum (ids[3], "gate/sust", -40);
            s.publishNow(); s.selected = ids[3]; s.changed(); snap ("mixer_canal_wave");
        }
        {   // un plugin al GATE (abans de l'EQ) i un altre a la DINÀMICA (aquí no s'obren: no hi ha descripció)
            m.setDynPlugin (ids[4], "gate", { { "uid", "shot-g" }, { "type", "plugin" }, { "name", "Pro-Q 3" }, { "maker", "FabFilter" }, { "format", "VST3" } });
            m.setDynPlugin (ids[4], "dyn", { { "uid", "shot-d" }, { "type", "plugin" }, { "name", "UADx LA-2A Gray Compressor" }, { "maker", "Universal Audio" }, { "format", "VST3" } });
            m.setFlag (ids[4], "gate/on", true); m.setFlag (ids[4], "dyn/on", true);
            s.publishNow(); s.selected = ids[4]; s.changed(); snap ("mixer_canal_plugin_llocs");
        }
        v.setPage (2); snap ("mixer_es");
        {   // CANAL en una finestra a part: aquí, CANALS (a la pestanya de CANAL, el símbol); a la finestra, el canal triat
            v.setPage (0);
            v.setApart (1, true);
            s.selected = ids[2]; s.changed(); snap ("mixer_a_part");
            auto& cp = v.pageAt (1);
            juce::File f = dir.getChildFile ("mixer_a_part_canal.png");
            f.deleteFile();
            juce::FileOutputStream out (f);
            juce::PNGImageFormat().writeImageToStream (cp.createComponentSnapshot (cp.getLocalBounds(), true, 1.0f), out);
            v.setApart (1, false);                                          // (torna aquí, i es veu)
            snap ("mixer_a_part_tornada");
        }
        {   // Canal -> Crea una llista de canals... (la primera vegada: 8 canals mono; aquí, tres files)
            StripListDialog d (s, {});
            d.setSize (StripListDialog::kWidth, d.idealHeight());
            juce::TextButton* addRow = nullptr;
            for (auto* c : d.getChildren()) if (auto* b = dynamic_cast<juce::TextButton*> (c); b != nullptr && b->getButtonText() == U ("+ FILA")) addRow = b;
            if (addRow != nullptr) { addRow->onClick(); addRow->onClick(); }   // (triggerClick és asíncron)
            std::vector<juce::ComboBox*> combos;
            for (auto* c : d.getChildren()) if (auto* cb = dynamic_cast<juce::ComboBox*> (c)) combos.push_back (cb);
            const auto now = juce::sendNotificationSync;
            if (combos.size() >= 6) { combos[2]->setSelectedId (2, now); combos[3]->setSelectedId (2, now); combos[4]->setSelectedId (3, now); combos[5]->setSelectedId (4, now); }
            juce::File f = dir.getChildFile ("mixer_llista_canals.png");
            f.deleteFile();
            juce::FileOutputStream out (f);
            juce::PNGImageFormat().writeImageToStream (d.createComponentSnapshot (d.getLocalBounds(), true, 1.0f), out);
        }
        {   // una pantalla de 1024 x 768 (a pantalla completa): la finestra, encongida perquè hi càpiga tot
            FitView fv (v, 1200, 720);
            fv.setSize (1024, 768);
            v.step();
            juce::File f = dir.getChildFile ("mixer_1024.png");
            f.deleteFile();
            juce::FileOutputStream out (f);
            juce::PNGImageFormat().writeImageToStream (fv.createComponentSnapshot (fv.getLocalBounds(), true, 1.0f), out);
        }
        v.setSize (1400, 820);
        {
            // Escenes...: les tres pestanyes (a ESCENES, una part amb timecode i una amb un abast de tres tires)
            ScenesPanel sp (s);
            sp.setSize (1000, 660);
            auto shotOf = [&] (const char* name)
            {
                juce::File f = dir.getChildFile (juce::String (name) + ".png");
                f.deleteFile();
                juce::FileOutputStream out (f);
                juce::PNGImageFormat().writeImageToStream (sp.createComponentSnapshot (sp.getLocalBounds(), true, 1.0f), out);
            };
            sp.selectCue (0, 1); shotOf ("mixer_escenes");
            sp.selectCue (1, 1); shotOf ("mixer_escenes_abast");
            sp.selectCue (1, -1); shotOf ("mixer_escenes_escena");
            sp.showTab (1); shotOf ("mixer_escenes_safe");
            sp.showTab (2); shotOf ("mixer_escenes_midi");
        }
        {
            // Configuració -> Targetes de so (la part de diverses targetes; la targeta de la captura no s'obre)
            CardsPanel cp (s);
            // (a ENTRADES, dues targetes, la segona primer; a SORTIDES, una altra, i després la primera; no s'hi fa l'agregat)
            std::vector<juce::ToggleButton*> ins, outs;
            for (auto* c : cp.getChildren())
                if (auto* t = dynamic_cast<juce::ToggleButton*> (c))
                    (t->getComponentID().startsWith ("in:") ? ins : outs).push_back (t);
            if (ins.size() >= 2) for (auto* t : { ins[1], ins[0] }) t->setToggleState (true, juce::sendNotificationSync);
            if (outs.size() >= 2) for (auto* t : { outs[outs.size() - 1], outs[0] }) t->setToggleState (true, juce::sendNotificationSync);
            cp.setSize (CardsPanel::kWidth, cp.idealHeight());
            juce::File f = dir.getChildFile ("mixer_targetes.png");
            f.deleteFile();
            juce::FileOutputStream out (f);
            juce::PNGImageFormat().writeImageToStream (cp.createComponentSnapshot (cp.getLocalBounds(), true, 1.0f), out);
        }
        {
            // el de Windows (el controlador i la targeta; aquí, els controladors d'aquest sistema)
            DriverPanel dp (s);
            dp.setSize (DriverPanel::kWidth, dp.idealHeight());
            juce::File f = dir.getChildFile ("mixer_controlador.png");
            f.deleteFile();
            juce::FileOutputStream out (f);
            juce::PNGImageFormat().writeImageToStream (dp.createComponentSnapshot (dp.getLocalBounds(), true, 1.0f), out);
        }
        {
            // Arxiu -> Gravació... (el main i dos canals)
            m.setRecSources ({ { ids[0], mixer::TapPost }, { ids[1], mixer::TapInput }, { ids[2], mixer::TapInput } });
            RecordPanel rp (s);
            rp.setSize (560, 520);
            juce::File f = dir.getChildFile ("mixer_gravacio.png");
            f.deleteFile();
            juce::FileOutputStream out (f);
            juce::PNGImageFormat().writeImageToStream (rp.createComponentSnapshot (rp.getLocalBounds(), true, 1.0f), out);
        }
        {
            GangsDialog gd (s, 0);
            juce::File f = dir.getChildFile ("mixer_gangs.png");
            f.deleteFile();
            juce::FileOutputStream out (f);
            juce::PNGImageFormat().writeImageToStream (gd.createComponentSnapshot (gd.getLocalBounds(), true, 1.0f), out);
        }
        {
            // Enganxar una tira: el diàleg (quins mòduls i a on)
            s.selected = ids[1];
            PasteStripDialog pd (s, m.copyStrip (ids[2]), m.name (ids[2]), ids[2]);
            juce::File f = dir.getChildFile ("mixer_enganxa_tira.png");
            f.deleteFile();
            juce::FileOutputStream out (f);
            juce::PNGImageFormat().writeImageToStream (pd.createComponentSnapshot (pd.getLocalBounds(), true, 1.0f), out);
        }
        {
            // La finestra d'un plugin: la barra (ON / OFF, MIX) sobre l'editor (aquí, el de JUCE de l'AUPeakLimiter d'Apple)
            juce::OwnedArray<juce::PluginDescription> found;
            for (auto* fmt : s.rack->formats.getFormats())
                if (fmt->getName() == "AudioUnit")
                    for (const auto& pid : fmt->searchPathsForPlugins ({}, true, false))
                        if (pid.contains ("appl") && pid.contains ("lmtr")) fmt->findAllTypesForFile (found, pid);
            if (! found.isEmpty())
            {
                m.addInsert (ids[1], PluginRack::fieldsFor (*found[0]));
                const int k = m.insertCount (ids[1]) - 1;
                const std::string uid = m.getText (ids[1], "ins/" + std::to_string (k) + "/uid");
                m.setNum (ids[1], "ins/" + std::to_string (k) + "/mix", 65);
                s.publishNow();
                s.rack->openEditor (uid, true);
                if (auto* c = s.rack->editorContent (uid))
                {
                    juce::File f = dir.getChildFile ("mixer_plugin_finestra.png");
                    f.deleteFile();
                    juce::FileOutputStream out (f);
                    juce::PNGImageFormat().writeImageToStream (c->createComponentSnapshot (c->getLocalBounds(), true, 1.0f), out);
                }
                s.rack->closeEditors();
                m.removeInsert (ids[1], k);
                s.publishNow();
            }
        }
        // La finestra d'un efecte (fxkit): uns quants models, un de cada mena de pantalla
        for (const char* code : { "HALL", "ST-DL", "C5-CMB", "GEQ", "*EVEN*", "RACKAMP", "PSA1-C", "LA2A-C", "1176-C", "SPLTD-C", "CHORUS" })
        {
            m.setFxModel (ids[2], 0, code);
            s.publishNow();
            fxkit::ui::FxEditor fe (fxBinding (s, ids[2], "shot-fx"));
            const auto w = fe.wanted();
            fe.setSize (w.x, w.y);
            std::string name = code;
            name.erase (std::remove (name.begin(), name.end(), '*'), name.end());
            juce::File f = dir.getChildFile (std::string (code) == "HALL" ? juce::String ("mixer_efecte.png") : "mixer_efecte_" + juce::String (name).toLowerCase() + ".png");
            f.deleteFile();
            juce::FileOutputStream out (f);
            juce::PNGImageFormat().writeImageToStream (fe.createComponentSnapshot (fe.getLocalBounds(), true, 1.0f), out);
        }
        m.setFxModel (ids[2], 0, "HALL");
        for (const char* q : { "", "pro q" })                              // "+ PLUGIN": la llista sencera i una cerca
        {
            juce::PropertiesFile::Options po;                             // (una còpia: no toca els recents de l'app)
            juce::PropertiesFile tmp (juce::File::createTempFile ("settings"), po);
            PluginBrowser pb (*s.rack, tmp, {}, {});
            pb.setSize (820, 560);
            pb.setSearch (q);
            juce::File f = dir.getChildFile (*q != 0 ? "mixer_plugins_cerca.png" : "mixer_plugins.png");
            f.deleteFile();
            juce::FileOutputStream out (f);
            juce::PNGImageFormat().writeImageToStream (pb.createComponentSnapshot (pb.getLocalBounds(), true, 1.0f), out);
        }
        {
            LoadingScreen ls;                                             // la pantalla de càrrega, a mig carregar
            ls.set ("Gira 2026 - Palau", U ("Carregant els plugins: 3 de 8"), U ("Pro-Q 3   ·   Veu Pep"), 0.25);
            juce::File f = dir.getChildFile ("mixer_carregant.png");
            f.deleteFile();
            juce::FileOutputStream out (f);
            juce::PNGImageFormat().writeImageToStream (ls.createComponentSnapshot (ls.getLocalBounds(), true, 2.0f), out);
        }
        {
            PluginScanView sv (*s.rack, {});                              // (sense cercar: només l'aspecte)
            sv.setSize (820, 560);
            juce::File f = dir.getChildFile ("mixer_cerca_plugins.png");
            f.deleteFile();
            juce::FileOutputStream out (f);
            juce::PNGImageFormat().writeImageToStream (sv.createComponentSnapshot (sv.getLocalBounds(), true, 1.0f), out);
        }
    }

    // Prova dels plugins: els AU d'Apple (sempre hi són al Mac). Escriu el resultat i torna si tot és correcte.
    // Un plugin de la llista de l'app, obert per mesurar-lo (--render, --render-batch, --params)
    std::unique_ptr<juce::AudioPluginInstance> openForMeasure (const juce::String& name, double fs)
    {
        juce::PropertiesFile::Options po;
        po.applicationName = "Console Lab Mixer"; po.folderName = "Console Lab Mixer"; po.filenameSuffix = "settings";
        po.osxLibrarySubFolder = "Application Support";
        juce::PropertiesFile app (po);                                        // (només es llegeix)
        juce::PropertiesFile tmp (juce::File::createTempFile ("settings"), juce::PropertiesFile::Options());
        PluginRack rack (tmp);
        if (auto xml = app.getXmlValue ("knownPlugins")) rack.known.recreateFromXml (*xml);
        rack.setRate (fs);
        // "Nom [AU]" o "Nom [VST3]": d'aquest format (si no, el primer que hi hagi)
        juce::String want = name, format;
        if (name.endsWith ("]") && name.containsChar ('['))
        {
            format = name.fromLastOccurrenceOf ("[", false, false).dropLastCharacters (1).trim();
            want = name.upToLastOccurrenceOf ("[", false, false).trim();
        }
        juce::PluginDescription d;                                           // (getTypes() torna una còpia: es copia)
        for (const auto& t : rack.known.getTypes())
            if (t.name == want && (format.isEmpty() || t.pluginFormatName == format)) { d = t; break; }
        if (d.name.isEmpty()) { std::printf ("No hi ha \"%s\" a la llista de plugins de l'app\n", name.toRawUTF8()); return nullptr; }
        juce::String err, note;
        juce::PluginDescription used;
        auto inst = rack.createChecked (d, used, err, note);
        if (inst == nullptr) std::printf ("No s'obre: %s\n", err.toRawUTF8());
        else if (note.isNotEmpty()) std::printf ("(%s)\n", note.toRawUTF8());
        tmp.getFile().deleteFile();
        return inst;
    }
    // "Nom=valor": el valor és el text del plugin ("50", "8.00 ms") o normalitzat ("n:0.5")
    static bool applySets (juce::AudioPluginInstance& inst, const juce::StringArray& sets, bool verbose)
    {
        for (const auto& kv : sets)
        {
            const juce::String key = kv.upToFirstOccurrenceOf ("=", false, false).trim(), val = kv.fromFirstOccurrenceOf ("=", false, false).trim();
            juce::AudioProcessorParameter* par = nullptr;
            for (auto* p : inst.getParameters()) if (p->getName (100).trim() == key) { par = p; break; }
            if (par == nullptr) { std::printf ("No hi ha el paràmetre \"%s\"\n", key.toRawUTF8()); return false; }
            const float v = val.startsWith ("n:") ? val.substring (2).getFloatValue() : par->getValueForText (val);
            par->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, v));
            if (verbose) std::printf ("  %s = %s\n", key.toRawUTF8(), par->getCurrentValueAsText().toRawUTF8());
        }
        return true;
    }
    static bool writeWav (const juce::File& out, const juce::AudioBuffer<float>& buf, double fs)
    {
        out.deleteFile();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (new juce::FileOutputStream (out), fs, 2, 32, {}, 0));
        return w != nullptr && w->writeFromAudioSampleBuffer (buf, 0, buf.getNumSamples());
    }
    // mono: com en una tira mono (R = nullptr); la sortida, als dos canals del fitxer
    static void renderThrough (PluginInsert& p, juce::AudioBuffer<float>& buf, bool mono = false)
    {
        const int n = buf.getNumSamples();
        for (int off = 0; off < n; off += mixer::Engine::kChunk)
            p.process (buf.getWritePointer (0, off), mono ? nullptr : buf.getWritePointer (1, off), std::min (mixer::Engine::kChunk, n - off));
        if (mono) buf.copyFrom (1, 0, buf, 0, 0, n);
    }
    // Un fitxer mono fa sonar el plugin com en una tira mono (inputMono)
    bool inputMono = false;
    bool readInput (const juce::String& inPath, juce::AudioBuffer<float>& buf, double& fs)
    {
        juce::AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (juce::File::getCurrentWorkingDirectory().getChildFile (inPath)));
        if (rd == nullptr) { std::printf ("No es pot llegir %s\n", inPath.toRawUTF8()); return false; }
        fs = rd->sampleRate;
        const int n = (int) rd->lengthInSamples;
        buf.setSize (2, n);
        rd->read (&buf, 0, n, 0, true, true);
        if (rd->numChannels == 1) buf.copyFrom (1, 0, buf, 0, 0, n);
        inputMono = rd->numChannels == 1;
        return true;
    }

    bool renderPlugin (const juce::String& name, const juce::String& inPath, const juce::String& outPath, const juce::StringArray& sets)
    {
        juce::AudioBuffer<float> buf; double fs = 0;
        if (! readInput (inPath, buf, fs)) return false;
        auto inst = openForMeasure (name, fs);
        if (inst == nullptr || ! applySets (*inst, sets, true)) return false;
        const juce::String used = inst->getName();
        PluginInsert p (std::move (inst), fs);
        renderThrough (p, buf, inputMono);
        const juce::File out = juce::File::getCurrentWorkingDirectory().getChildFile (outPath);
        if (! writeWav (out, buf, fs)) return false;
        std::printf ("%s (%s; el plugin: %d entrades, %d sortides): %d mostres a %.0f Hz, latència %d mostres -> %s\n", used.toRawUTF8(),
                     inputMono ? "tira mono" : U ("tira estèreo").toRawUTF8(), p.inst->getMainBusNumInputChannels(), p.inst->getMainBusNumOutputChannels(),
                     buf.getNumSamples(), fs, p.latency(), out.getFullPathName().toRawUTF8());
        return true;
    }
    // Moltes sortides d'una vegada: cada línia de feines.txt és "sortida.wav<TAB>Nom=valor<TAB>..." (la sortida, al costat
    // de feines.txt). Abans de cada una, els paràmetres tornen als d'en obrir-lo i el plugin es buida (reset).
    bool renderBatch (const juce::String& name, const juce::String& inPath, const juce::String& jobsPath)
    {
        juce::AudioBuffer<float> in; double fs = 0;
        if (! readInput (inPath, in, fs)) return false;
        auto inst = openForMeasure (name, fs);
        if (inst == nullptr) return false;
        std::vector<float> defaults;
        for (auto* p : inst->getParameters()) defaults.push_back (p->getValue());
        auto* raw = inst.get();
        PluginInsert p (std::move (inst), fs);
        const juce::File jobs = juce::File::getCurrentWorkingDirectory().getChildFile (jobsPath);
        int done = 0;
        for (const auto& line : juce::StringArray::fromLines (jobs.loadFileAsString()))
        {
            auto parts = juce::StringArray::fromTokens (line, "\t", "");
            parts.removeEmptyStrings();
            if (parts.isEmpty()) continue;
            const juce::String out = parts[0];
            parts.remove (0);
            for (int i = 0; i < (int) defaults.size(); ++i) raw->getParameters()[i]->setValueNotifyingHost (defaults[(size_t) i]);
            if (! applySets (*raw, parts, false)) return false;
            raw->reset();
            juce::AudioBuffer<float> buf (in);
            renderThrough (p, buf, inputMono);
            if (! writeWav (jobs.getSiblingFile (out), buf, fs)) return false;
            ++done;
        }
        std::printf ("%s: %d sortides a %.0f Hz (latència %d mostres)\n", raw->getName().toRawUTF8(), done, fs, p.latency());
        return true;
    }
    // Els paràmetres d'un plugin: número, nom, valor (text i normalitzat), passos
    bool listParams (const juce::String& name)
    {
        auto inst = openForMeasure (name, 48000.0);
        if (inst == nullptr) return false;
        int i = 0;
        for (auto* p : inst->getParameters())
            std::printf ("%3d  %-40s %-16s n:%.4f  passos %d\n", i++, p->getName (100).toRawUTF8(), p->getCurrentValueAsText().toRawUTF8(), p->getValue(), p->getNumSteps());
        return true;
    }

    bool checkOpen (const juce::String& text, int most)
    {
        juce::PropertiesFile::Options po;
        po.applicationName = "Console Lab Mixer"; po.folderName = "Console Lab Mixer"; po.filenameSuffix = "settings";
        po.osxLibrarySubFolder = "Application Support";
        juce::PropertiesFile app (po);                                        // (només es llegeix)
        juce::PropertiesFile tmp (juce::File::createTempFile ("settings"), juce::PropertiesFile::Options());
        PluginRack rack (tmp);
        if (auto xml = app.getXmlValue ("knownPlugins")) rack.known.recreateFromXml (*xml);
        rack.setRate (48000.0);
        std::vector<std::unique_ptr<juce::AudioPluginInstance>> open;
        int n = 0, firstWrong = 0, fixed = 0, wrong = 0, failed = 0;
        for (const auto& d : rack.known.getTypes())
        {
            if (text.isNotEmpty() && ! (d.name + " " + d.manufacturerName + " " + d.pluginFormatName).containsIgnoreCase (text)) continue;
            if (most > 0 && n >= most) break;
            ++n;
            juce::String err, note;
            juce::PluginDescription used;
            auto inst = rack.createChecked (d, used, err, note);
            if (inst == nullptr) { ++failed; std::printf ("NO S'OBRE  %s [%s]: %s\n", d.name.toRawUTF8(), d.pluginFormatName.toRawUTF8(), err.toRawUTF8()); continue; }
            const bool ok = PluginRack::namesMatch (inst->getName(), d.name);
            if (note.isNotEmpty()) ++firstWrong;
            if (note.isNotEmpty() && ok) ++fixed;
            if (! ok) ++wrong;
            std::printf ("%s  %s [%s]%s%s\n", ok ? (note.isEmpty() ? "ok        " : "ARREGLAT  ") : "MALAMENT  ", d.name.toRawUTF8(), d.pluginFormatName.toRawUTF8(),
                         note.isNotEmpty() ? "  ·  " : "", note.toRawUTF8());
            open.push_back (std::move (inst));                                // (oberts, com els inserts d'una escena)
        }
        std::printf ("%d plugins: %d a la primera, %d arreglats (%d a la primera s'obria un altre), %d malament, %d no s'obren\n",
                     n, n - firstWrong - failed, fixed, firstWrong, wrong, failed);
        open.clear();
        tmp.getFile().deleteFile();
        return wrong == 0;
    }

    bool recordTest()
    {
        int fails = 0;
        auto check = [&] (bool ok, const juce::String& what) { std::printf ("%s  %s\n", ok ? "ok   " : "FALLA", what.toRawUTF8()); if (! ok) ++fails; };
        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("clmixer_record_test");
        dir.deleteRecursively();
        {
            Session s (true);
            s.recDir = dir;
            s.model.newScene (2);
            std::vector<int> ids;
            for (int id : s.model.stripIds()) if (s.model.kind (id) == Kind::Main) ids.push_back (id);
            for (int id : s.model.stripIds()) if (s.model.kind (id) != Kind::Main) ids.push_back (id);
            const int mainId = ids[0], ch1 = ids[1];
            s.model.setRecSources ({ { mainId, mixer::TapPost }, { ch1, mixer::TapInput } });
            const juce::String err = s.startRecording();
            check (err.isEmpty() && s.recording, U ("comença a gravar") + (err.isEmpty() ? juce::String() : ": " + err));
            std::vector<float> in0 (256), in1 (256, 0.0f), o0 (256), o1 (256);
            const float* ins[2] = { in0.data(), in1.data() };
            float* outs[2] = { o0.data(), o1.data() };
            for (int b = 0; b < 48000 / 256; ++b)
            {
                for (int i = 0; i < 256; ++i) in0[(size_t) i] = 0.5f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 1000.0 * (b * 256 + i) / 48000.0);
                s.engine.process (ins, 2, outs, 2, 256);
            }
            s.stopRecording();
            check (! s.recording, "para");
        }
        juce::Array<juce::File> files = dir.findChildFiles (juce::File::findFiles, true, "*.wav");
        files.sort();
        check (files.size() == 2, "dos fitxers: " + [&] { juce::StringArray n; for (auto& f : files) n.add (f.getFileName()); return n.joinIntoString (", "); }());
        juce::AudioFormatManager fm; fm.registerBasicFormats();
        for (const auto& f : files)
        {
            std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
            if (r == nullptr) { check (false, "es llegeix " + f.getFileName()); continue; }
            juce::AudioBuffer<float> b ((int) r->numChannels, (int) r->lengthInSamples);
            r->read (&b, 0, (int) r->lengthInSamples, 0, true, true);
            const bool input = f.getFileName().contains ("entrada");
            const float pk = b.getMagnitude (0, b.getNumSamples() / 2, b.getNumSamples() / 2);
            check (r->sampleRate == 48000.0 && r->bitsPerSample == 24 && (int) r->numChannels == (input ? 1 : 2) && r->lengthInSamples >= 47000 && pk > 0.05f
                       && (! input || std::abs (pk - 0.5f) < 0.01f),
                   f.getFileName() + ": " + juce::String ((int) r->numChannels) + " canal(s), " + juce::String (r->lengthInSamples) + " mostres a "
                       + juce::String (r->sampleRate, 0) + " Hz, " + juce::String (r->bitsPerSample) + " bits, pic " + juce::String (pk, 3));
        }
        dir.deleteRecursively();
        std::printf ("%s\n", fails == 0 ? "TOT CORRECTE" : "HI HA ERRORS");
        return fails == 0;
    }

    bool templateTest()
    {
        int fails = 0;
        auto check = [&] (bool ok, const juce::String& what) { std::printf ("%s  %s\n", ok ? "ok   " : "FALLA", what.toRawUTF8()); if (! ok) ++fails; };
        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("clmixer_template_test");
        dir.deleteRecursively();
        dir.createDirectory();
        {
            Session s (true);
            s.tplDir = dir.getChildFile ("Plantilles");
            auto& m = s.model;
            const auto recents = s.recentShows();
            s.newScene();
            m.addStrip (Kind::Bus, true);
            const int n = (int) m.stripIds().size();
            const juce::File show = dir.getChildFile ("xou.clmix");
            check (s.saveTo (show), "desa el xou");
            m.addStrip (Kind::Matrix, true);                               // (un canvi sense desar)
            check (s.saveTemplate (U ("Bolo amb matriu")), "desa la plantilla");
            check (s.currentFile == show && s.hasUnsaved(), "el xou d'ara no canvia (el fitxer i els canvis sense desar)");
            check (s.templates().size() == 1 && s.templates()[0].getFileNameWithoutExtension() == U ("Bolo amb matriu"), "surt a la llista");
            s.newScene();
            check (s.openTemplate (s.templates()[0]), "xou nou des de la plantilla");
            check ((int) m.stripIds().size() == n + 1, U ("té les tires de la plantilla: ") + juce::String ((int) m.stripIds().size()));
            check (s.currentFile == juce::File() && ! s.hasUnsaved() && s.sceneName().contains (U ("Bolo amb matriu")), "sense fitxer: " + s.sceneName());
            s.newScene();
            check (s.open (s.templates()[0]) && s.currentFile == juce::File() && s.fromTemplate.isNotEmpty(), U ("\"Obre...\" d'una plantilla: també sense fitxer"));
            check (s.recentShows() == recents, "no va als recents");
        }
        dir.deleteRecursively();
        std::printf ("%s\n", fails == 0 ? "TOT CORRECTE" : "HI HA ERRORS");
        return fails == 0;
    }

    bool sceneTest()
    {
        int fails = 0;
        auto check = [&] (bool ok, const juce::String& what) { std::printf ("%s  %s\n", ok ? "ok   " : "FALLA", what.toRawUTF8()); if (! ok) ++fails; };
        namespace tc = mixer::tc;
        namespace sc = mixer::scenes;
        const auto cfg = juce::File::createTempFile ("clmixer_scene_test.settings");
        {
            Session s (true, cfg);
            auto& m = s.model;
            m.newScene (2);
            std::vector<int> ids;
            for (int id : m.stripIds()) if (m.kind (id) == Kind::Main) ids.push_back (id);
            for (int id : m.stripIds()) if (m.kind (id) != Kind::Main) ids.push_back (id);
            const int a = ids[1];
            auto fdr = [&] { return m.getNum (a, "fdr"); };
            // dues escenes: 1 (parts 1.1 a -5 dB i 1.2 a -20 dB, amb timecode) i 2 (2.1 a -30 dB)
            m.setNum (a, "fdr", -5); s.addSong();
            m.setNum (a, "fdr", -20); s.addPart (0, 0);
            m.setNum (a, "fdr", -30); s.addSong();
            sc::setTc (m, 0, 0, "01:00:00:00"); sc::setTc (m, 0, 1, "01:00:02:00");
            check (sc::scope (m, 0, 1).mods == 0 && ! sc::scope (m, 0, 1).outs, "una part nova, sense res a l'abast");
            for (auto [k, j] : { std::pair { 0, 0 }, { 0, 1 }, { 1, 0 } }) sc::setScope (m, k, j, {});   // (les proves: tot)
            check (sc::count (m) == 2 && sc::subCount (m, 0) == 2 && s.cueSong == 1 && s.cueSub == 0, "dues escenes (la primera amb dues parts); l'actual, la 2.1");
            s.setPcOn (true); s.setMscOn (true); s.setTcFollow (true);

            // Program Change 1 (el número 0 del MIDI) -> l'escena 1
            s.midiForTest (juce::MidiMessage::programChange (1, 0));
            s.pollCues();
            check (s.cueSong == 0 && s.cueSub == 0 && std::abs (fdr() + 5) < 1e-6, "Program Change 1: l'escena 1, la primera part (" + juce::String (fdr()) + " dB)");
            // el canal: només el 3
            s.setMidiChannel (3);
            s.midiForTest (juce::MidiMessage::programChange (1, 1));
            s.pollCues();
            check (s.cueSong == 0, "amb el canal 3, un Program Change pel canal 1 no fa res");
            s.midiForTest (juce::MidiMessage::programChange (3, 1));
            s.pollCues();
            check (s.cueSong == 1 && std::abs (fdr() + 30) < 1e-6, "pel canal 3, el Program Change 2: l'escena 2");
            s.setMidiChannel (0);
            // MSC GO "1.2"
            const juce::uint8 go[] = { 0x7F, 0x01, 0x02, 0x01, 0x01, '1', '.', '2' };
            s.midiForTest (juce::MidiMessage::createSysExMessage (go, (int) sizeof go));
            s.pollCues();
            check (s.cueSong == 0 && s.cueSub == 1 && std::abs (fdr() + 20) < 1e-6, "MSC GO 1.2: la part 2 de l'escena 1");
            // el desfer: cridar és un pas
            s.undo();
            check (std::abs (fdr() + 30) < 1e-6, U ("Desfés torna a abans de cridar-la (") + juce::String (fdr()) + " dB)");
            s.recallCue (0, 0);

            // l'LTC (per l'entrada 1): a 01:00:02:05 salta a la 1.2; si torna enrere, a la 1.1
            s.setLtcInput (0);
            s.prepareLtc (48000.0);
            auto ltcAt = [&] (const char* t, int frames)
            {
                tc::Time t0; tc::parse (t, t0); t0.rate = tc::R25;
                const auto x = tc::ltcSignal (t0, frames, 48000.0, 0.3f);
                s.feedLtc (x.data(), (int) x.size());
                s.pollCues();
            };
            ltcAt ("01:00:01:00", 10);
            check (s.tcRunning() && s.tcSource == 1 && s.cueSub == 0, "LTC a 01:00:01:10: corre, i es queda a la 1.1 (" + S (tc::text (s.tcNow)) + ")");
            ltcAt ("01:00:02:00", 10);
            check (s.cueSong == 0 && s.cueSub == 1 && std::abs (fdr() + 20) < 1e-6, "LTC a 01:00:02:10: salta a la 1.2");
            ltcAt ("01:00:00:05", 6);
            check (s.cueSub == 0 && std::abs (fdr() + 5) < 1e-6, "el timecode torna enrere (01:00:00:11): la 1.1");
            // a mà mana fins que el timecode arriba a una altra part
            s.recallCue (0, 1);
            ltcAt ("01:00:00:11", 10);
            check (s.cueSub == 1, U ("cridada a mà la 1.2 amb el timecode a la 1.1: no hi torna"));
            ltcAt ("01:00:02:00", 4);
            ltcAt ("01:00:00:00", 4);
            check (s.cueSub == 0, "quan el timecode passa per una altra part, torna a manar");
            // SEGUEIX EL TIMECODE apagat: no salta
            s.setTcFollow (false);
            ltcAt ("01:00:02:00", 10);
            check (s.cueSub == 0, "SEGUEIX EL TIMECODE apagat: no salta");
            s.setTcFollow (true);
            // l'MTC (quarts de fotograma): 01:00:02:10 a 25 fps -> 1.2
            const int f = 10, sec = 2, mn = 0, hr = 1;
            const int nib[8] = { f & 15, f >> 4, sec & 15, sec >> 4, mn & 15, mn >> 4, hr & 15, (hr >> 4) | (tc::R25 << 1) };
            for (int rep = 0; rep < 2; ++rep) for (int p = 0; p < 8; ++p) s.midiForTest (juce::MidiMessage::quarterFrame (p, nib[p]));
            s.pollCues();
            check (s.tcSource == 2 && s.cueSub == 1 && S (tc::text (s.tcNow)) == "01:00:02:12", "MTC a 01:00:02:10 (+2): salta a la 1.2 (" + S (tc::text (s.tcNow)) + ")");
            // RECALL SAFE
            m.setSafe (a, true);
            s.recallCue (1, 0);
            check (std::abs (fdr() + 20) < 1e-6, "una tira SAFE no canvia");
            m.setSafe (a, false);
            m.setSafeMods (a, mixer::Model::ModFader);
            m.setFlag (a, "mute", true);
            s.recallCue (1, 0);
            check (std::abs (fdr() + 20) < 1e-6 && ! m.getFlag (a, "mute"), "SAFE només el FADER: el fader es queda i el mute torna");
            m.setSafeMods (a, 0);
            // GO i ANTERIOR
            s.recallCue (0, 0); s.go();
            check (s.cueSong == 0 && s.cueSub == 1, "GO: 1.1 -> 1.2");
            s.go();
            check (s.cueSong == 1 && s.cueSub == 0, "GO: 1.2 -> 2.1");
            s.back();
            check (s.cueSong == 0 && s.cueSub == 1, "ANTERIOR: 2.1 -> 1.2");
            {   // a la finestra, la triada segueix el GO (i DESA AQUÍ desa a la cridada)
                ScenesPanel sp (s);
                sp.selectCue (0, 0);
                s.go(); sp.syncForTest();
                check (sp.selectedCue() == std::pair<int, int> { 1, 0 }, U ("GO: la triada de la finestra passa a la 2.1"));
                s.back(); sp.syncForTest();
                check (sp.selectedCue() == std::pair<int, int> { 0, 1 }, U ("ANTERIOR: la triada torna a la 1.2"));
            }
            // s'ordenen per l'hora: la 1.1 passa a 01:00:03:00 (darrere de la 1.2); l'actual la segueix
            s.recallCue (0, 0);
            sc::setTc (m, 0, 0, "01:00:03:00");
            check (s.sortCues() && sc::subName (m, 0, 1) == "Part 1" && s.cueSong == 0 && s.cueSub == 1 && ! s.sortCues(),
                   U ("per l'hora: la part passa darrere i l'actual la segueix"));
            sc::setTc (m, 0, 1, "01:00:00:00");
            s.sortCues();
            // es desa i s'obre amb el xou
            const auto f2 = juce::File::createTempFile ("clmix");
            s.saveTo (f2);
            Session t (true, cfg);
            check (t.open (f2) && sc::count (t.model) == 2 && sc::tcText (t.model, 0, 1) == "01:00:02:00" && t.cueSong < 0, "el xou desat porta les escenes");
            f2.deleteFile();
        }
        cfg.deleteFile();
        std::printf ("%s\n", fails == 0 ? "TOT CORRECTE" : "HI HA ERRORS");
        return fails == 0;
    }

    bool multiCardTest()
    {
        int fails = 0;
        auto check = [&] (bool ok, const juce::String& what) { std::printf ("%s  %s\n", ok ? "ok   " : "FALLA", what.toRawUTF8()); if (! ok) ++fails; };
        const auto devs = multicard::list();
        for (const auto& d : devs) std::printf ("       %s: IN %d, OUT %d, %.0f Hz\n", d.name.c_str(), d.ins, d.outs, d.rate);
        // en acabar (passi el que passi), cada targeta torna a la freqüència que tenia (els agregats de la prova la canvien)
        struct Restore
        {
            std::vector<multicard::Device> was;
            ~Restore()
            {
                for (const auto& now : multicard::list())
                    for (const auto& w : was)
                        if (w.uid == now.uid && w.rate > 0 && std::abs (w.rate - now.rate) >= 1.0)
                            std::printf ("       %s torna a %.0f Hz: %s\n", w.name.c_str(), w.rate, multicard::setRate (w.uid, w.rate) ? "ok" : "NO HA POGUT");
            }
        } restore { devs };
        // dues targetes: la primera (el rellotge) i una altra
        if (devs.size() < 2) { std::printf ("Calen dues targetes per provar-ho\n"); return false; }
        // entrades i sortides, cadascuna en el seu ordre (channelMap): BH (4 canals) i UMC (2) a l'agregat
        {
            using V = std::vector<int>;
            const std::vector<std::pair<std::string, int>> agg { { "bh", 4 }, { "umc", 2 } };
            check (multicard::channelMap (agg, { "umc", "bh" }) == V { 2, 3, 4, 5, 0, 1 }, U ("en un altre ordre: UMC a 1-2, BlackHole a 3-6"));
            check (multicard::channelMap (agg, { "bh", "umc" }) == V { 0, 1, 2, 3, 4, 5 }, U ("en el de l'agregat: els mateixos"));
            check (multicard::channelMap (agg, { "umc" }) == V { -1, -1, -1, -1, 0, 1 } && multicard::channelMap (agg, {}) == V (6, -1),
                   U ("una que no és a la columna: els seus canals no es fan servir (-1)"));
            check (multicard::channelMap ({ { "a", 2 }, { "mic", 0 }, { "b", 2 } }, { "b", "x", "mic", "a" }) == V { 2, 3, 0, 1 },
                   U ("una sense canals i una que no és a l'agregat: no compten"));
            check (multicard::aggregateOrder ({ "bh", "mic" }, { "umc", "bh" }) == std::vector<std::string> { "bh", "mic", "umc" },
                   U ("l'agregat: les de les entrades i, després, les que només són de sortida"));
        }
        // la primera i una altra a la mateixa freqüència (amb freqüències diferents, el Mac pot no voler-ne fer l'agregat), i
        // si pot ser amb sortides (per provar-ne l'ordre)
        const auto& a = devs[0];
        size_t bi = 1;
        for (size_t k = 1; k < devs.size(); ++k) if (std::abs (devs[k].rate - a.rate) < 1.0) { bi = k; break; }
        for (size_t k = 1; k < devs.size(); ++k) if (std::abs (devs[k].rate - a.rate) < 1.0 && devs[k].outs > 0 && a.outs > 0) { bi = k; break; }   // (millor amb sortides)
        const auto& b = devs[bi];
        std::string err;
        // l'ordre és el de la llista, no el del sistema ni el del rellotge: primer la segona, amb la primera de rellotge
        {
            const bool madeRev = multicard::create ({ b.uid, a.uid }, a.uid, err, multicard::kTestUid);
            const auto ord = multicard::order (multicard::kTestUid);
            check (madeRev && ord == std::vector<std::string> { b.uid, a.uid },
                   "l'ordre de la llista: " + S (b.name) + U (" primer (el rellotge, ") + S (a.name) + U (", segon)") + (madeRev ? juce::String() : ": " + S (err)));
            if (madeRev)
            {
                juce::AudioDeviceManager dr;
                dr.initialise (mixer::Engine::kMaxPhys, mixer::Engine::kMaxPhys, nullptr, false);
                Session::openAggregate (dr, multicard::kTestName);
                if (auto* dev = dr.getCurrentAudioDevice())
                {
                    const auto in = dev->getInputChannelNames(), out = dev->getOutputChannelNames();
                    std::printf ("       canals: IN 1 \"%s\", IN %d \"%s\"; OUT 1 \"%s\", OUT %d \"%s\"\n",
                                 in[0].toRawUTF8(), b.ins + 1, in[b.ins].toRawUTF8(), out[0].toRawUTF8(), b.outs + 1, out[b.outs].toRawUTF8());
                }
                dr.closeAudioDevice();
            }
        }
        // la freqüència: una targeta a una altra freqüència que la del rellotge s'hi posa (syncRates), i després es torna on era
        {
            size_t ci = 0;
            for (size_t k = 1; k < devs.size(); ++k) if (std::abs (devs[k].rate - a.rate) >= 1.0 && devs[k].rate > 0) { ci = k; break; }
            for (size_t k = 1; k < devs.size(); ++k)                     // (millor una amb entrades i sortides: el BlackHole)
                if (std::abs (devs[k].rate - a.rate) >= 1.0 && devs[k].rate > 0 && devs[k].ins > 0 && devs[k].outs > 0) { ci = k; break; }
            if (ci == 0) std::printf ("       (cap targeta a una altra freqüència que %s: no es prova igualar-la)\n", a.name.c_str());
            else
            {
                const auto& c = devs[ci];
                if (multicard::create ({ a.uid, c.uid }, a.uid, err, multicard::kTestUid))
                {
                    std::vector<std::string> failed;
                    const int n = multicard::syncRates (a.rate, failed, multicard::kTestUid);
                    double now = 0;
                    for (const auto& d : multicard::list()) if (d.uid == c.uid) now = d.rate;
                    const bool cantDo = std::find (failed.begin(), failed.end(), c.name) != failed.end();
                    check (n >= 1 && (std::abs (now - a.rate) < 1.0 || cantDo),
                           U ("igualar la freqüència: ") + S (c.name) + " " + juce::String (c.rate, 0) + U (" Hz -> ") + juce::String (now, 0)
                           + U (" Hz (la del rellotge, ") + S (a.name) + U (": ") + juce::String (a.rate, 0) + U (" Hz)")
                           + (cantDo ? U (" · no la pot fer") : juce::String()));
                    multicard::destroy (multicard::kTestUid);
                    check (multicard::setRate (c.uid, c.rate), U ("i tornar-la on era (") + juce::String (c.rate, 0) + U (" Hz)"));
                    juce::Thread::sleep (1500);                           // (que el HAL s'assenti abans del següent agregat)
                }
                else check (false, U ("l'agregat per igualar la freqüència: ") + S (err));
            }
        }
        // de punta a punta: la sessió obre l'agregat (a, b) amb les sortides de b primer
        if (a.outs > 0 && b.outs > 0)
        {
            const auto cfg = juce::File::createTempFile ("clmixer_multicard_test.settings");
            {
                Session s (true, cfg);
                s.cards = { a.uid, b.uid }; s.inOrder = { a.uid }; s.outOrder = { b.uid, a.uid };   // (les entrades de b, no)
                s.updateRemap();
                if (multicard::create (s.cards, a.uid, err, multicard::kTestUid))
                {
                    s.dm.initialise (mixer::Engine::kMaxPhys, mixer::Engine::kMaxPhys, nullptr, false);
                    s.dm.addAudioCallback (&s);
                    Session::openAggregate (s.dm, multicard::kTestName);
                    const auto& o = s.outputsNow();
                    const bool ok = (int) o.size() == a.outs + b.outs && o.front() == b.outs && o[(size_t) a.outs] == 0 && s.numOuts() == a.outs + b.outs;
                    check (ok, U ("les sortides en un altre ordre: ") + S (b.name) + U (" a OUT 1, ") + S (a.name) + U (" a OUT ") + juce::String (b.outs + 1)
                                 + " (" + juce::String (o.empty() ? -1 : o.front()) + ", " + juce::String ((int) o.size()) + ")");
                    const auto& in = s.inputsNow();
                    bool inOk = (int) in.size() == a.ins + b.ins && s.numIns() == a.ins;
                    for (int k = 0; k < (int) in.size() && inOk; ++k) inOk = in[(size_t) k] == (k < a.ins ? k : -1);
                    check (inOk, U ("les entrades només de ") + S (a.name) + U (" (IN 1-") + juce::String (a.ins) + U ("); les de ") + S (b.name)
                                 + U (", no (") + juce::String (s.numIns()) + ")");
                    s.dm.removeAudioCallback (&s);
                    s.dm.closeAudioDevice();
                }
                else check (false, U ("l'agregat per a les sortides: ") + S (err));
            }
            cfg.deleteFile();
        }
        else std::printf ("       (sense dues targetes amb sortides a la mateixa freqüència: no es prova l'ordre de punta a punta)\n");
        const bool made = multicard::create ({ a.uid, b.uid }, a.uid, err, multicard::kTestUid);
        check (made && multicard::order (multicard::kTestUid) == std::vector<std::string> { a.uid, b.uid },
               "l'agregat amb " + S (a.name) + " i " + S (b.name) + (made ? juce::String() : ": " + S (err)));
        if (! made) return false;
        juce::AudioDeviceManager dm;
        dm.initialise (mixer::Engine::kMaxPhys, mixer::Engine::kMaxPhys, nullptr, false);
        const juce::String e = Session::openAggregate (dm, multicard::kTestName);
        auto* dev = dm.getCurrentAudioDevice();
        if (dev != nullptr)                                               // (com l'app: totes a la freqüència de l'agregat)
        {
            std::vector<std::string> failed;
            multicard::syncRates (dev->getCurrentSampleRate(), failed, multicard::kTestUid);
            for (const auto& f : failed) std::printf ("       %s no pot anar a %.0f Hz\n", f.c_str(), dev->getCurrentSampleRate());
        }
        const int ins = dev ? dev->getActiveInputChannels().countNumberOfSetBits() : -1, outs = dev ? dev->getActiveOutputChannels().countNumberOfSetBits() : -1;
        check (e.isEmpty() && dev != nullptr && dev->getName() == multicard::kTestName && ins == a.ins + b.ins && outs == a.outs + b.outs,
               "JUCE l'obre: " + (dev ? dev->getName() : juce::String ("cap")) + ", IN " + juce::String (ins) + " (" + juce::String (a.ins + b.ins)
                   + "), OUT " + juce::String (outs) + " (" + juce::String (a.outs + b.outs) + ")" + (e.isEmpty() ? juce::String() : ": " + e));
        struct Count : juce::AudioIODeviceCallback
        {
            std::atomic<int> blocks { 0 };
            void audioDeviceIOCallbackWithContext (const float* const*, int, float* const* out, int nOut, int n, const juce::AudioIODeviceCallbackContext&) override
            {
                for (int c = 0; c < nOut; ++c) if (out[c] != nullptr) std::fill (out[c], out[c] + n, 0.0f);
                ++blocks;
            }
            void audioDeviceAboutToStart (juce::AudioIODevice*) override {}
            void audioDeviceStopped() override {}
        } count;
        dm.addAudioCallback (&count);
        juce::Thread::sleep (600);
        dm.removeAudioCallback (&count);
        check (count.blocks.load() > 10, "sona: " + juce::String (count.blocks.load()) + " blocs en 0,6 s");
        dm.closeAudioDevice();
        multicard::destroy (multicard::kTestUid);
        check (multicard::order (multicard::kTestUid).empty(), "treure l'agregat");
        std::printf ("%s\n", fails == 0 ? "TOT CORRECTE" : "HI HA ERRORS");
        return fails == 0;
    }

    // --talls-test: vegeu initialise
    bool tallsTest (const juce::StringArray& args, int at)
    {
        double secs = 20.0, load = 0.0, peak = 0.0;
        bool aggregate = false;
        for (int i = at + 1; i < args.size() && ! args[i].startsWith ("--"); ++i)
        {
            const auto a = args[i].unquoted();
            if (a.startsWith ("carrega=")) load = a.fromFirstOccurrenceOf ("=", false, false).getDoubleValue() / 100.0;
            else if (a.startsWith ("punta=")) peak = a.fromFirstOccurrenceOf ("=", false, false).getDoubleValue() / 100.0;
            else if (a == "agregat") aggregate = true;
            else if (a.getDoubleValue() > 0.0) secs = a.getDoubleValue();
        }
        juce::PropertiesFile::Options po;
        po.applicationName = "Console Lab Mixer"; po.folderName = "Console Lab Mixer"; po.filenameSuffix = "settings";
        po.osxLibrarySubFolder = "Application Support";
        juce::PropertiesFile props (po);
        const auto cards = Session::splitCards (props.getValue ("multiCards"));
        bool testAgg = false;
        // diverses targetes: un agregat igual, amb un altre nom (el de l'app, si és oberta, és d'ella)
        if (cards.size() >= 2)
        {
            std::string err;
            if (! multicard::create (cards, props.getValue ("multiClock").toStdString(), err, multicard::kTestUid)) { std::printf ("Diverses targetes: %s\n", err.c_str()); return false; }
            testAgg = true;
        }
        juce::AudioDeviceManager dm;
        auto xml = props.getXmlValue ("audioDevice");
        auto err = dm.initialise (mixer::Engine::kMaxPhys, mixer::Engine::kMaxPhys, xml.get(), true);
        if (testAgg)
        {
            const double rate = xml != nullptr ? xml->getDoubleAttribute ("audioDeviceRate") : 0.0;
            const int buf = xml != nullptr ? xml->getIntAttribute ("audioDeviceBufferSize") : 0;
            err = Session::openAggregate (dm, multicard::kTestName);
            auto s2 = dm.getAudioDeviceSetup();
            if (rate > 0.0) s2.sampleRate = rate;
            if (buf > 0) s2.bufferSize = buf;
            dm.setAudioDeviceSetup (s2, true);
        }
        if (dm.getCurrentAudioDevice() == nullptr) { std::printf ("Sense targeta: %s\n", err.toRawUTF8()); if (testAgg) multicard::destroy (multicard::kTestUid); return false; }

        struct Probe : juce::AudioIODeviceCallback
        {
            AudioBlockLoad blocks;
            double fs = 48000.0, load = 0.0, peak = 0.0;
            std::atomic<int> nBlocks { 0 }, peakEvery { 0 };
            std::atomic<float> worst { 0.0f };
            void audioDeviceIOCallbackWithContext (const float* const*, int, float* const* out, int nOut, int n, const juce::AudioIODeviceCallbackContext& ctx) override
            {
                const juce::int64 t0 = juce::Time::getHighResolutionTicks();
                blocks.timeline (ctx.hostTimeNs, n, fs);
                for (int c = 0; c < nOut; ++c) if (out[c] != nullptr) std::fill (out[c], out[c] + n, 0.0f);
                const int k = nBlocks.fetch_add (1);
                const double busy = (peakEvery > 0 && k % peakEvery == peakEvery - 1 ? peak : load) * n / fs;
                while (juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0) < busy) {}
                const float w = (float) (juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0) * fs / n);
                if (w > worst.load()) worst = w;
            }
            void audioDeviceAboutToStart (juce::AudioIODevice* d) override
            {
                fs = d->getCurrentSampleRate();
                const int buf = juce::jmax (1, d->getCurrentBufferSizeSamples());
                peakEvery = peak > 0.0 ? juce::jmax (1, (int) std::lround (fs / buf)) : 0;     // (una punta cada segon)
                blocks.fresh = true;
            }
            void audioDeviceStopped() override {}
        };

        auto run = [&] (const juce::String& what)
        {
            auto* d = dm.getCurrentAudioDevice();
            const auto st = dm.getAudioDeviceSetup();
            const bool comb = st.inputDeviceName.isNotEmpty() && st.outputDeviceName.isNotEmpty() && st.inputDeviceName != st.outputDeviceName;
            std::printf ("%s: %s  (entrada %s, sortida %s%s)  %.0f Hz, buffer %d\n", what.toRawUTF8(), d->getName().toRawUTF8(),
                         st.inputDeviceName.toRawUTF8(), st.outputDeviceName.toRawUTF8(), comb ? U (": dues targetes, unides per JUCE").toRawUTF8() : "",
                         d->getCurrentSampleRate(), d->getCurrentBufferSizeSamples());
            Probe p; p.load = load; p.peak = peak;
            const int x0 = juce::jmax (0, d->getXRunCount());
            dm.addAudioCallback (&p);
            juce::Thread::sleep (500);                                    // (que s'assenti)
            const int x1 = juce::jmax (0, d->getXRunCount());
            p.blocks.clearTalls(); p.worst = 0.0f;
            const int b0 = p.nBlocks.load();
            for (int s = 0; s < (int) std::ceil (secs); ++s) juce::Thread::sleep (1000);
            const int xr = juce::jmax (0, d->getXRunCount()) - x1;
            const int blocksRun = p.nBlocks.load() - b0;
            dm.removeAudioCallback (&p);
            std::printf ("       %.0f s, %d blocs, carrega %.0f %%%s; el bloc mes lent %.0f %%\n", secs, blocksRun, 100.0 * load,
                         peak > 0.0 ? (U (", una punta del ") + juce::String (juce::roundToInt (100.0 * peak)) + U (" % cada segon")).toRawUTF8() : "",
                         100.0 * p.worst.load());
            std::printf ("       avisos del controlador: %d (en obrir: %d)\n", xr, x1 - x0);
            std::printf ("       talls que se senten: %d (l'ultim %d mostres, el mes llarg %d); d'una o dues mostres: %d\n",
                         p.blocks.audible.load(), p.blocks.lastLost.load(), p.blocks.maxLost.load(), p.blocks.small.load());
            return std::pair<int, int> { xr, p.blocks.audible.load() };
        };
        run ("Targeta");

        // agregat: la de sortida fa de rellotge
        const auto st = dm.getAudioDeviceSetup();
        if (aggregate && ! testAgg && st.inputDeviceName.isNotEmpty() && st.outputDeviceName.isNotEmpty() && st.inputDeviceName != st.outputDeviceName)
        {
            std::string inUid, outUid;
            for (const auto& c : multicard::list())
            {
                if (S (c.name) == st.inputDeviceName) inUid = c.uid;
                if (S (c.name) == st.outputDeviceName) outUid = c.uid;
            }
            std::string e;
            if (inUid.empty() || outUid.empty() || ! multicard::create ({ inUid, outUid }, outUid, e, multicard::kTestUid)) { std::printf ("No surt l'agregat: %s\n", e.c_str()); return false; }
            testAgg = true;
            const double rate = st.sampleRate;
            const int buf = st.bufferSize;
            const juce::String ae = Session::openAggregate (dm, multicard::kTestName);
            auto s2 = dm.getAudioDeviceSetup();
            s2.sampleRate = rate; s2.bufferSize = buf;
            dm.setAudioDeviceSetup (s2, true);
            if (ae.isNotEmpty() || dm.getCurrentAudioDevice() == nullptr) std::printf ("No s'obre l'agregat: %s\n", ae.toRawUTF8());
            else run ("Agregat (rellotge: " + st.outputDeviceName + ")");
        }
        dm.closeAudioDevice();
        if (testAgg) multicard::destroy (multicard::kTestUid);
        return true;
    }

    void latencyInfo()
    {
        juce::PropertiesFile::Options po;
        po.applicationName = "Console Lab Mixer"; po.folderName = "Console Lab Mixer"; po.filenameSuffix = "settings";
        po.osxLibrarySubFolder = "Application Support";
        juce::PropertiesFile props (po);
        juce::AudioDeviceManager dm;
        auto xml = props.getXmlValue ("audioDevice");
        const auto err = dm.initialise (mixer::Engine::kMaxPhys, mixer::Engine::kMaxPhys, xml.get(), true);
        auto* d = dm.getCurrentAudioDevice();
        if (d == nullptr) { std::printf ("Sense targeta: %s\n", err.toRawUTF8()); return; }
        const double r = d->getCurrentSampleRate();
        const int in = d->getInputLatencyInSamples(), out = d->getOutputLatencyInSamples(), buf = d->getCurrentBufferSizeSamples();
        std::printf ("%s  %.0f Hz  buffer %d\n", d->getName().toRawUTF8(), r, buf);
        std::printf ("entrada %d mostres (%.2f ms), sortida %d mostres (%.2f ms): total %.2f ms\n", in, 1000.0 * in / r, out, 1000.0 * out / r, 1000.0 * (in + out) / r);
    }

    void scanTest (const juce::String& only)
    {
        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("clmixer_scan_test");
        dir.deleteRecursively();
        dir.createDirectory();
        juce::PropertiesFile::Options po;
        testProps = std::make_unique<juce::PropertiesFile> (dir.getChildFile ("prova.settings"), po);
        testRack = std::make_unique<PluginRack> (*testProps);
        auto* view = new PluginScanView (*testRack, {});
        view->onFinishedText = [this] (const juce::String& text)
        {
            std::printf ("%s\n", text.toRawUTF8());
            std::fflush (stdout);
            setApplicationReturnValue (testRack->known.getNumTypes() > 0 ? 0 : 1);
            quit();
        };
        view->setSize (820, 560);
        testWin = std::make_unique<juce::DocumentWindow> ("Cerca (prova)", wingui::bg, 0);
        testWin->setUsingNativeTitleBar (true);
        testWin->setContentOwned (view, true);
        testWin->centreWithSize (820, 560);
        testWin->setVisible (true);
        view->autoStart (only.isNotEmpty() && ! only.startsWith ("-") ? juce::StringArray (only) : juce::StringArray());
    }
    std::unique_ptr<juce::PropertiesFile> testProps;
    std::unique_ptr<PluginRack> testRack;
    std::unique_ptr<juce::DocumentWindow> testWin;

    bool pluginSelftest()
    {
        int fails = 0;
        auto check = [&] (bool ok, const juce::String& what) { std::printf ("%s  %s\n", ok ? "ok   " : "FALLA", what.toRawUTF8()); if (! ok) ++fails; };
        Session s (true);
        // els AU del sistema
        juce::AudioPluginFormat* au = nullptr;
        for (auto* f : s.rack->formats.getFormats()) if (f->getName() == "AudioUnit") au = f;
        if (au == nullptr) { check (false, "no hi ha el format AudioUnit"); return false; }
        juce::OwnedArray<juce::PluginDescription> found;
        juce::PluginDescription delay, limiter;
        for (const auto& id : au->searchPathsForPlugins ({}, true, false))
        {
            if (! (id.contains ("appl"))) continue;
            found.clear();
            au->findAllTypesForFile (found, id);
            for (auto* d : found)
            {
                if (d->name == "AUDelay") delay = *d;
                if (d->name == "AUPeakLimiter") limiter = *d;
            }
        }
        check (delay.name.isNotEmpty() && limiter.name.isNotEmpty(), "AUDelay i AUPeakLimiter (Apple) trobats");
        if (delay.name.isEmpty() || limiter.name.isEmpty()) return false;

        auto& m = s.model;
        m.newScene (2);
        std::vector<int> ids;                                             // (el main primer, i després els canals)
        for (int id : m.stripIds()) if (m.kind (id) == Kind::Main) ids.push_back (id);
        for (int id : m.stripIds()) if (m.kind (id) != Kind::Main) ids.push_back (id);
        const int ch1 = ids[1], ch2 = ids[2];
        m.addInsert (ch1, PluginRack::fieldsFor (limiter));
        m.setOut (2, ch2, mixer::TapPre, 0);                         // sortida directa del canal 2 (per veure l'alineació)
        s.engine.prepare (48000.0);
        s.rack->setRate (48000.0);
        s.publishNow();
        const std::string uid = m.getText (ch1, "ins/0/uid");
        PluginInsert* p = s.rack->find (uid);
        check (p != nullptr, "AUPeakLimiter obert com a insert del canal 1" + (p ? juce::String() : "  (" + s.rack->error (uid) + ")"));
        if (p == nullptr) return false;
        const int lat = p->latency();
        // un impuls a les entrades 1 i 2; el main ha de tenir els dos canals alineats
        const int N = 256;
        std::vector<float> in1 (N), in2 (N), o1 (N), o2 (N), o3 (N);
        const float* ip[2] = { in1.data(), in2.data() };
        float* op[3] = { o1.data(), o2.data(), o3.data() };
        std::vector<float> L, D;
        for (int b = 0; b < 40; ++b)
        {
            std::fill (in1.begin(), in1.end(), 0.0f); std::fill (in2.begin(), in2.end(), 0.0f);
            if (b == 4) { in1[10] = 0.25f; in2[10] = 0.25f; }
            s.engine.process (ip, 2, op, 3, N);
            if (b >= 4) { L.insert (L.end(), o1.begin(), o1.end()); D.insert (D.end(), o3.begin(), o3.end()); }
        }
        auto peakAt = [] (const std::vector<float>& v) { int k = 0; for (int i = 0; i < (int) v.size(); ++i) if (std::abs (v[(size_t) i]) > std::abs (v[(size_t) k])) k = i; return k; };
        const int pl = peakAt (L), pd = peakAt (D);
        check (s.engine.latency() == lat, U ("latència del pla = la del plugin (") + juce::String (lat) + " mostres)");
        check (std::abs (L[(size_t) pl]) > 0.2f && pl == 10 + lat, "el so passa pel plugin i el main arriba alineat (pic a " + juce::String (pl) + ", " + juce::String (L[(size_t) pl], 3) + ")");
        check (pd == pl, "la sortida directa del canal 2 (sense plugin) s'alinea amb el main (pic a " + juce::String (pd) + ")");
        // La barra de la finestra del plugin: MIX i ON / OFF (PluginRack::Host). Un impuls només a l'entrada 1: al 0 %,
        // el sec, retardat la latència del plugin; al 50 %, la meitat de cada un, sense cap pic al lloc del sec sense retard.
        {
            auto pulse = [&] (double pct)
            {
                s.rack->host.setMix (uid, pct);
                s.publishNow();
                std::vector<float> out;
                for (int b = 0; b < 40; ++b)
                {
                    std::fill (in1.begin(), in1.end(), 0.0f); std::fill (in2.begin(), in2.end(), 0.0f);
                    if (b == 20) in1[10] = 0.25f;                                // (abans, temps perquè el MIX arribi: 20 ms)
                    s.engine.process (ip, 2, op, 3, N);
                    if (b >= 20) out.insert (out.end(), o1.begin(), o1.end());
                }
                return out;
            };
            const auto w100 = pulse (100), w0 = pulse (0), w50 = pulse (50);
            float errDry = 0.0f, errHalf = 0.0f;
            const float dryPk = w0[(size_t) (10 + lat)];                         // (al main: 0,25 amb el pan del centre, -3 dB)
            for (size_t i = 0; i < w0.size(); ++i)
            {
                errDry = std::max (errDry, std::abs (w0[i] - (i == (size_t) (10 + lat) ? 0.25f * 0.70710678f : 0.0f)));
                errHalf = std::max (errHalf, std::abs (w50[i] - 0.5f * (w0[i] + w100[i])));
            }
            check (errDry < 1e-6f, U ("MIX 0 %: només el sec, alineat amb el plugin (pic a ") + juce::String (peakAt (w0)) + ", " + juce::String (dryPk, 4) + U (", error ")
                                   + juce::String (errDry, 7) + ")");
            check (errHalf < 1e-4f && std::abs (w50[10]) < 1e-6f && peakAt (w50) == 10 + lat,
                   U ("MIX 50 %: la meitat del sec i la del processat, al mateix lloc (error ") + juce::String (errHalf, 6) + ")");
            check (m.getNum (ch1, "ins/0/mix", -1) == 50.0 && std::abs (p->mix() - 0.5f) < 1e-6f, U ("el MIX es desa a l'escena (ins/0/mix = 50)"));
            const juce::String where = s.rack->host.where (uid);
            s.rack->host.setOn (uid, false);
            const bool off = ! m.getFlag (ch1, "ins/0/on") && s.rack->host.on (uid) == 0;
            s.rack->host.setOn (uid, true);
            check (off && m.getFlag (ch1, "ins/0/on") && s.rack->host.on (uid) == 1 && s.rack->host.on ("no-hi-es") == -1 && where.contains ("insert 1"),
                   U ("l'ON / OFF de la finestra és el de l'insert (") + where + ")");
            s.rack->host.setMix (uid, 100);
            s.publishNow();
        }
        // la latència es recorda per al cercador; i se'n pot mesurar un sense posar-lo al canal
        check (std::abs (s.rack->latencyMs (limiter) - 1000.0 * lat / 48000.0) < 1e-6 && s.engine.stripLatency (ch1) == lat,
               U ("la latència es recorda (cercador: ") + latui::text (s.rack->latencyMs (limiter)) + U ("; canal 1: ") + juce::String (s.engine.stripLatency (ch1)) + " mostres)");
        const int ld = s.rack->measureLatency (delay);
        check (ld >= 0 && std::abs (s.rack->latencyMs (delay) - 1000.0 * ld / 48000.0) < 1e-6,
               U ("mesurar la latència sense posar-lo al canal (AUDelay: ") + juce::String (ld) + " mostres)");
        // l'estat es desa a l'escena i es torna a obrir
        s.rack->captureStates (m);
        const std::string scene = m.save();
        check (! m.getText (ch1, "ins/0/state").empty(), "l'estat del plugin es desa al xou (" + juce::String ((int) m.getText (ch1, "ins/0/state").size()) + U (" caràcters)"));
        // una escena crida l'estat del plugin (Scenes.h, PluginRack::applyStates)
        if (const auto& prm = p->inst->getParameters(); ! prm.isEmpty())
        {
            prm[0]->setValueNotifyingHost (0.2f);
            s.addSong();
            mixer::scenes::setScope (m, 0, 0, {});                                  // (una part nova no té res a l'abast)
            prm[0]->setValueNotifyingHost (0.8f);
            s.recallCue (0, 0);
            check (std::abs (prm[0]->getValue() - 0.2f) < 0.02f && s.rack->find (uid) == p,
                   U ("una escena torna el paràmetre del plugin (") + prm[0]->getName (40) + ": " + juce::String (prm[0]->getValue(), 3) + U (", el mateix plugin)"));
            mixer::scenes::removeSong (m, 0);
        }
        // un segon plugin, i treure'n un
        m.addInsert (ch2, PluginRack::fieldsFor (delay));
        s.publishNow();
        check (s.rack->find (m.getText (ch2, "ins/0/uid")) != nullptr, "AUDelay al canal 2");
        // copiar el canal 2 i enganxar-ne els inserts a un canal nou: un altre AUDelay, amb els mateixos paràmetres
        if (PluginInsert* d2 = s.rack->find (m.getText (ch2, "ins/0/uid")); d2 != nullptr && d2->inst->getParameters().size() > 1)
        {
            auto* par = d2->inst->getParameters()[1];
            par->setValueNotifyingHost (0.37f);
            const float want = par->getValue();
            s.rack->captureStates (m, ch2);                              // (com copyStripToClipboard, sense tocar el porta-retalls)
            const int ch3 = m.addStrip (Kind::Channel, false);
            m.pasteStrip (ch3, m.copyStrip (ch2), mixer::Model::ModInserts, [] { return juce::Uuid().toString().toStdString(); });
            s.publishNow();
            PluginInsert* d3 = s.rack->find (m.getText (ch3, "ins/0/uid"));
            const float got = d3 != nullptr && d3->inst->getParameters().size() > 1 ? d3->inst->getParameters()[1]->getValue() : -1.0f;
            check (d3 != nullptr && d3 != d2 && std::abs (got - want) < 1e-3f && s.rack->find (m.getText (ch2, "ins/0/uid")) == d2,
                   U ("enganxar el canal: un AUDelay nou amb els mateixos paràmetres (") + par->getName (40) + " = " + juce::String (got, 3)
                   + U ("; l'original continua)"));
        }
        else check (false, "AUDelay amb paràmetres");
        m.removeInsert (ch1, 0);
        s.publishNow();
        s.engine.process (ip, 2, op, 3, N);
        s.engine.collect();
        check (s.rack->find (uid) == nullptr, "treure el plugin el tanca");
        mixer::Model m2;
        check (m2.load (scene) && m2.insertCount (ch1) == 1 && m2.getText (ch1, "ins/0/name") == "AUPeakLimiter", "el xou amb el plugin es torna a obrir");
        // desfer / refer (⌘Z): un fader, i un plugin tret i tornat a posar amb el seu estat d'ara
        {
            s.resetHistory();
            m.setNum (ch1, "fdr", -10); s.changed();
            s.undo();
            const double back = m.getNum (ch1, "fdr", 99);
            s.redo();
            check (back == 0.0 && m.getNum (ch1, "fdr", 99) == -10.0, U ("desfer i refer un fader (0 dB <-> -10 dB)"));
            const std::string uid2 = m.getText (ch2, "ins/0/uid");
            PluginInsert* d2 = s.rack->find (uid2);
            if (d2 != nullptr && d2->inst->getParameters().size() > 1)
            {
                d2->inst->getParameters()[1]->setValueNotifyingHost (0.21f);
                const float want = d2->inst->getParameters()[1]->getValue();
                m.removeInsert (ch2, 0);
                s.publishNow(); s.engine.process (ip, 2, op, 3, N); s.engine.collect();
                const bool gone = s.rack->find (uid2) == nullptr;
                s.undo();
                s.publishNow();
                PluginInsert* again = s.rack->find (uid2);
                const float got = again != nullptr ? again->inst->getParameters()[1]->getValue() : -1.0f;
                check (gone && m.insertCount (ch2) == 1 && again != nullptr && std::abs (got - want) < 1e-3f,
                       U ("treure un plugin i desfer-ho: torna amb el seu estat (Delay Time ") + juce::String (got, 3) + ")");
            }
            else check (false, "AUDelay per desfer");
        }
        // un plugin al lloc GATE (abans de l'EQ): sona, la latència es compensa i l'estat es desa; copiar-lo en fa un altre
        {
            const int ch = ids[1];
            m.clearOut (2);
            m.setDynPlugin (ch, "gate", PluginRack::fieldsFor (limiter));
            m.setFlag (ch, "gate/on", true);
            s.publishNow(); s.engine.process (ip, 2, op, 3, N);        // (la latència del pla es publica quan sona)
            const std::string gu = m.getText (ch, "gate/plugin/uid");
            PluginInsert* g = s.rack->find (gu);
            check (g != nullptr && s.engine.stripLatency (ch) == g->latency() && s.engine.latency() >= g->latency(),
                   U ("AUPeakLimiter al GATE del canal 1: obert, amb la latència compensada (") + juce::String (g != nullptr ? g->latency() : -1) + U (" mostres)"));
            s.rack->host.setOn (gu, false);
            const bool gOff = ! m.getFlag (ch, "gate/on") && s.rack->host.on (gu) == 0;
            s.rack->host.setOn (gu, true);
            s.rack->host.setMix (gu, 30);
            check (gOff && m.getFlag (ch, "gate/on") && m.getNum (ch, "gate/plugin/mix", -1) == 30.0 && s.rack->host.where (gu).contains ("GATE"),
                   U ("la finestra del plugin del GATE: l'ON és el del lloc (gate/on) i el MIX, gate/plugin/mix"));
            s.rack->host.setMix (gu, 100);
            if (g != nullptr && g->inst->getParameters().size() > 0)
            {
                g->inst->getParameters()[0]->setValueNotifyingHost (0.3f);
                const float want = g->inst->getParameters()[0]->getValue();
                s.rack->captureStates (m, ch);
                const int ch4 = m.addStrip (Kind::Channel, false);
                m.pasteSection (ch4, "gate", m.copySection (ch, "gate"));
                s.publishNow();
                PluginInsert* g4 = s.rack->find (m.getText (ch4, "gate/plugin/uid"));
                const float got = g4 != nullptr ? g4->inst->getParameters()[0]->getValue() : -1.0f;
                check (! m.getText (ch, "gate/plugin/state").empty() && g4 != nullptr && g4 != g && std::abs (got - want) < 1e-3f,
                       U ("l'estat del plugin del GATE es desa; enganxar el GATE en obre un altre amb els mateixos paràmetres (") + juce::String (got, 3) + ")");
            }
            else check (false, "AUPeakLimiter amb paràmetres");
            m.setDynModel (ch, "gate", "GATE");
            s.publishNow(); s.engine.process (ip, 2, op, 3, N); s.engine.collect();
            check (s.rack->find (gu) == nullptr, U ("un altre model al GATE tanca el plugin"));
        }
        // obrir un xou (la pantalla de càrrega): els plugins s'obren de nou, d'un en un, amb l'estat del fitxer (encara que
        // ja fossin oberts amb el mateix uid)
        {
            const std::string du = m.getText (ch2, "ins/0/uid");
            PluginInsert* before = s.rack->find (du);
            if (before != nullptr && before->inst->getParameters().size() > 1)
            {
                auto* par = before->inst->getParameters()[1];
                par->setValueNotifyingHost (0.6f);
                const float want = par->getValue();
                const auto f = juce::File::createTempFile (".clmix");
                const bool saved = s.saveTo (f);
                par->setValueNotifyingHost (0.1f);
                int plugins = 0;
                for (int id : m.stripIds()) plugins += (int) m.pluginPaths (id).size();
                const bool opened = s.open (f);
                s.beginLoad (true);
                int steps = 0;
                while (s.load.on && steps < 100) { s.stepLoad(); ++steps; }
                PluginInsert* after = s.rack->find (du);
                const float got = after != nullptr ? after->inst->getParameters()[1]->getValue() : -1.0f;
                check (saved && opened && ! s.load.on && steps == plugins + 1 && after != nullptr && after != before && std::abs (got - want) < 1e-3f,
                       U ("obrir el xou: ") + juce::String (plugins) + U (" plugins carregats d'un en un, i el mateix uid torna amb l'estat del fitxer (")
                       + juce::String (got, 3) + ")");
                f.deleteFile();
            }
            else check (false, U ("AUDelay per obrir el xou"));
        }
        std::printf (fails == 0 ? "TOT CORRECTE\n" : "HI HA ERRORS (%d)\n", fails);
        return fails == 0;
    }

    class Window : public juce::DocumentWindow
    {
    public:
        explicit Window (Session& s, bool show = true) : juce::DocumentWindow ("Console Lab Mixer", m32ui::bg, juce::DocumentWindow::allButtons)
        {
            setUsingNativeTitleBar (true);
            setContentOwned (new FitView (std::make_unique<MixerView> (s), 1200, 720), false);   // (més petita: encongida)
            setResizable (true, true);
            setResizeLimits (640, 400, 10000, 10000);
            fillScreen();
            setVisible (show);
        }
        // Ocupa tota la pantalla principal (la part útil: sense la barra de menús ni el Dock), amb la barra de títol a
        // dins. No és la pantalla completa del Mac (un escriptori a part): és com un doble clic a la barra de títol.
        void fillScreen()
        {
            const auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
            if (d == nullptr) { centreWithSize (1400, 820); return; }
            const auto frame = getPeer() != nullptr ? getPeer()->getFrameSize() : juce::BorderSize<int>();
            setBounds (frame.subtractedFrom (d->userArea));
        }
        void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
    };
    class PluginWindow : public juce::DocumentWindow
    {
    public:
        PluginWindow (juce::Component* c, std::function<void()> onClose)
            : juce::DocumentWindow ("Plugins", m32ui::panel, juce::DocumentWindow::closeButton), closed (std::move (onClose))
        {
            setUsingNativeTitleBar (true);
            setContentOwned (c, true);
            setResizable (true, false);
            centreWithSize (getWidth(), getHeight());
            setVisible (true);
        }
        void closeButtonPressed() override { if (closed) closed(); }
    private:
        std::function<void()> closed;
    };

    std::unique_ptr<Session> ses;
    std::unique_ptr<Window> window;
    std::unique_ptr<PluginWindow> pluginWindow;
    std::unique_ptr<PluginScanWindow> scanWindow;
    std::unique_ptr<ScenesWindow> scenesWindow;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::ApplicationCommandManager commands;
};

START_JUCE_APPLICATION (MixerApp)
