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
#include "../fxkit/ui/FxEditor.h"                // la finestra dels efectes (compartida amb M32Emu)
#include "CpuMeter.h"
#include "WingLook.h"
#include "PluginRack.h"
#include "PluginScan.h"
#include "PluginBrowser.h"
#if JUCE_MAC
 #include <pthread.h>
 #include <sys/qos.h>
 #include <mach/mach.h>
 #include <mach/mach_time.h>
 #include <mach/thread_policy.h>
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
   #else
    juce::ignoreUnused (periodMs);
   #endif
}

// ============================================================================================================
// Sessió: l'escena (model), el motor, els fils, la targeta i els plugins
// ============================================================================================================
class Session : private juce::Timer, public juce::AudioIODeviceCallback
{
public:
    // shot: per a les captures (--shot): sense targeta i sense desar res
    explicit Session (bool shotMode = false) : shot (shotMode)
    {
        juce::PropertiesFile::Options opt;
        opt.applicationName = "Console Lab Mixer"; opt.filenameSuffix = ".settings"; opt.folderName = "Console Lab Mixer";
        opt.osxLibrarySubFolder = "Application Support";
        settings = std::make_unique<juce::PropertiesFile> (opt);
        rack = std::make_unique<PluginRack> (*settings);

        // Fils per a les tires: els nuclis menys dos (un per a l'àudio, un per a la resta), fins a 8. Quants hi
        // treballen depèn de l'escena (updateThreads). Cada fil: temps real amb el període de la targeta, i al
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
        savedVer = seenVer = model.version();
        resetHistory();

        if (! shot)
        {
            auto xml = settings->getXmlValue ("audioDevice");
            dm.initialise (mixer::Engine::kMaxPhys, mixer::Engine::kMaxPhys, xml.get(), true);
            dm.addAudioCallback (this);
        }
        startTimerHz (30);
    }
    ~Session() override
    {
        stopTimer();
        if (! shot) dm.removeAudioCallback (this);
        saveState();
        rack->closeEditors();
    }

    mixer::Model model;
    mixer::Engine engine;
    juce::AudioDeviceManager dm;
    AudioBlockLoad blockLoad;
    std::unique_ptr<juce::PropertiesFile> settings;
    std::unique_ptr<PluginRack> rack;
    mixer::FxRack fxRack;                            // els efectes nostres dels inserts
    std::function<void (int, const std::string&)> openFx;   // la finestra d'un efecte (tira, uid): la posa la vista
    juce::File currentFile;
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
    juce::String sceneName() const { return currentFile.existsAsFile() ? currentFile.getFileNameWithoutExtension() : U ("escena sense desar"); }

    void changed() { if (onChanged) onChanged(); }
    void select (int id) { selected = id; changed(); }

    // ---- Arxiu --------------------------------------------------------------------------------------------
    void newScene() { rack->closeEditors(); model.newScene (8); currentFile = juce::File(); selected = -1; copyToken.clear(); savedVer = model.version(); unsaved = false; resetHistory(); changed(); }
    bool open (const juce::File& f)
    {
        std::string err;
        rack->closeEditors();
        if (! model.load (f.loadFileAsString().toStdString(), &err))
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, U ("No s'ha pogut obrir"), S (err));
            return false;
        }
        currentFile = f; selected = -1; copyToken.clear(); savedVer = model.version(); unsaved = false; resetHistory(); changed();
        return true;
    }
    bool saveTo (const juce::File& f)
    {
        rack->captureStates (model);
        if (! f.replaceWithText (S (model.save()), false, false, "\n")) return false;
        currentFile = f; unsaved = false; savedVer = model.version();
        changed();
        return true;
    }
    void saveState()
    {
        if (shot) return;
        rack->captureStates (model);
        autosaveFile().replaceWithText (S (model.save()), false, false, "\n");
        settings->setValue ("mixerFile", currentFile.getFullPathName());
        settings->setValue ("mixerUnsaved", unsaved);
        if (auto xml = dm.createStateXml()) settings->setValue ("audioDevice", xml.get());
        settings->saveIfNeeded();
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
        for (int k = 0; k < mixer::Engine::kMaxPhys; ++k) if (ai[k]) physIn.push_back (k);
        for (int k = 0; k < mixer::Engine::kMaxPhys; ++k) if (ao[k]) physOut.push_back (k);
        nIn = physIn.empty() ? 0 : physIn.back() + 1;
        nOut = physOut.empty() ? 0 : physOut.back() + 1;
        physIns = nIn; physOuts = nOut;
        newRate = dev->getCurrentSampleRate() > 0 ? dev->getCurrentSampleRate() : 48000.0;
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
                                           int numSamples, const juce::AudioIODeviceCallbackContext&) override
    {
        const juce::int64 t0 = juce::Time::getHighResolutionTicks();
        juce::ScopedNoDenormals noDenormals;
        std::fill (inPtr.begin(), inPtr.end(), nullptr);
        std::fill (outPtr.begin(), outPtr.end(), nullptr);
        for (int i = 0; i < numInputChannels && i < (int) physIn.size(); ++i)   inPtr[(size_t) physIn[(size_t) i]] = input[i];
        for (int i = 0; i < numOutputChannels && i < (int) physOut.size(); ++i) outPtr[(size_t) physOut[(size_t) i]] = output[i];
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
    void setThreadSetting (int n) { settings->setValue ("audioThreads", n); updateThreads(); }
    int maxThreads() const { return pool->workers(); }
    int activeThreads() const { return pool->active(); }
    void updateThreads()
    {
        const int set = threadSetting();
        // automàtic: un fil (amb el de la targeta) per cada 8 unitats de feina del nivell més ample (una tira = 1,
        // un plugin = 4 més). Amb poques tires, menys fils van més regulars (cada nivell espera el més lent).
        int k = set >= 0 ? set : (engine.parallelWork() + 7) / 8 - 1;
        {
            const std::lock_guard<std::mutex> l (threadMutex);
            if (workgroup) if (const auto mx = (int) workgroup.getMaxParallelThreadCount(); mx > 1) k = std::min (k, mx - 1);
        }
        pool->setActive (juce::jlimit (0, pool->workers(), k));
    }

private:
    juce::File autosaveFile() const { return settings->getFile().getSiblingFile ("mixer_actual.json"); }

    void timerCallback() override
    {
        if (needPrepare.exchange (false))
        {
            rate = newRate.load();
            engine.prepare (rate);
            rack->setRate (rate);
            fxRack.setRate (rate);
            published = 0;
            changed();
        }
        if (rack->latencyChanged()) published = 0;                    // un plugin ha canviat de latència: pla nou
        if (model.stateVersion() != published) publishNow();          // (també els solos)
        if (model.version() != seenVer)                                // l'escena ha canviat (els solos no hi compten)
        {
            seenVer = model.version();
            if (seenVer != savedVer) unsaved = true;
            dirty = true;
        }
        watchHistory();
        engine.collect();
        if (dirty && ++tick % 300 == 0) { dirty = false; saveState(); }   // (l'escena actual es desa cada ~10 s si hi ha canvis)
    }

    bool shot = false;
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
            { M::ModSends,   "ENVIAMENTS", "Els enviaments, amb nivell, pan i presa (substitueixen els que hi hagi; els que farien un bucle, no)", busCol },
            { M::ModFader,   "FADER",      "Fader, pan i mute", wingAccent },
            { M::ModName,    "NOM I COLOR", "El nom i el color de la tira", mainCol },
        };
        const unsigned last = (unsigned) ses.settings->getIntValue ("pasteStripModules", (int) (M::ModAll & ~M::ModName));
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
            const int w = (line.getWidth() - 3 * 6) / 4;
            for (int c = 0; c < 4; ++c) { toggles[(size_t) (row * 4 + c)]->setBounds (line.removeFromLeft (w)); line.removeFromLeft (6); }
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
struct StripColour { const char* name; juce::uint32 argb; };
const std::vector<StripColour>& stripColours()
{
    static const std::vector<StripColour> c = {
        { "Vermell", 0xffe0412b }, { "Taronja", 0xffe8862a }, { "Groc", 0xffe8c547 }, { "Llima", 0xffa6d43a },
        { "Verd", 0xff3fbf6a }, { "Turquesa", 0xff3fbfb0 }, { "Cel", 0xff4fb3e8 }, { "Blau", 0xff3f6fe0 },
        { "Lila", 0xff8f6bd8 }, { "Rosa", 0xffe060b0 }, { "Marró", 0xffa0704a }, { "Gris", 0xffb0b4ba } };
    return c;
}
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
    for (size_t k = 0; k < cs.size(); ++k)
    {
        const juce::Colour c (cs[k].argb);
        m.addColouredItem ((int) k + 1, U (cs[k].name), c, true, now == c.toDisplayString (false).toStdString());
    }
    m.addSeparator();
    m.addItem (100, U ("Sense color"), ! now.empty());
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target), [&ses, id] (int r)
    {
        if (r <= 0 || ses.model.strip (id) == nullptr) return;
        const auto& cs2 = stripColours();
        ses.model.setColour (id, r == 100 ? std::string() : juce::Colour (cs2[(size_t) r - 1].argb).toDisplayString (false).toStdString());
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
            repaint (meterArea.getUnion (flagArea));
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
                g.setColour (uc.withAlpha (0.16f));
                g.fillRoundedRectangle (getLocalBounds().toFloat(), 5.0f);
                g.setColour (uc.withAlpha (0.28f));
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
            g.drawText (src, info, juce::Justification::centred);
            paintMini (g);
            drawMeterPair (g, meterArea.toFloat(), hold, holdR, true, muteBtn.getToggleState());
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
        // La tira en petit: la corba d'EQ (amb els filtres) i GATE / COMP / INS
        void paintMini (juce::Graphics& g)
        {
            auto& m = ses.model;
            std::vector<m32::EqBand> bands;
            if (m.getFlag (id, "eq/on"))
                for (int b = 0; b < 8 && m.has (id, "eq/bands/" + std::to_string (b)); ++b)
                {
                    const std::string p = "eq/bands/" + std::to_string (b);
                    const int t = mixer::eqTypeOf (m.getText (id, p + "/type"));
                    bands.emplace_back();
                    bands.back().set (t, t == m32::map::LCut, 48000.0, m.getNum (id, p + "/f", 1000), m.getNum (id, p + "/g", 0), m.getNum (id, p + "/q", 1));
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
                for (auto& bd : bands) db += bd.magnitudeDb (f, 48000.0);
                any = any || std::abs (db) > 0.05;
                const float x = e.getX() + e.getWidth() * (float) k / 32.0f;
                const float y = e.getCentreY() - e.getHeight() * 0.5f * (float) juce::jlimit (-1.0, 1.0, db / 15.0);
                if (k == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
            }
            g.setColour (any ? m32ui::eq : dimText.withAlpha (0.5f));
            g.strokePath (p, juce::PathStrokeType (1.3f));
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
            copyBtn[k]->onClick = [this, k] { if (cur() >= 0) copySectionToClipboard (ses.model, cur(), sectionKey (k)); };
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

        eqGraph.numBands = 4;
        eqGraph.bandType = [this] (int b) { return mixer::eqTypeOf (ses.model.getText (cur(), band (b) + "/type")); };
        eqGraph.bandRaw = [this] (int b, int field) -> float
        {
            const std::string p = band (b);
            if (field == 1) return (float) (std::log (ses.model.getNum (cur(), p + "/f", 1000) / 20.0) / std::log (1000.0));
            if (field == 2) return (float) ((ses.model.getNum (cur(), p + "/g", 0) + 15.0) / 30.0);
            return (float) (std::log (ses.model.getNum (cur(), p + "/q", 1) / 10.0) / std::log (0.03));
        };
        eqGraph.setBandRaw = [this] (int b, int field, float raw)
        {
            const std::string p = band (b);
            raw = juce::jlimit (0.0f, 1.0f, raw);
            if (field == 1) ses.model.setNum (cur(), p + "/f", 20.0 * std::pow (1000.0, (double) raw));
            else if (field == 2) ses.model.setNum (cur(), p + "/g", (double) raw * 30.0 - 15.0);
            else ses.model.setNum (cur(), p + "/q", 10.0 * std::pow (0.03, (double) raw));
            ses.changed();
        };
        eqGraph.bandDb = [this] (int b, double f) { return b < (int) eqBands.size() ? eqBands[(size_t) b].magnitudeDb (f, 48000.0) : 0.0; };
        eqGraph.totalDb = [this] (double f)
        {
            double db = lcCurve.magnitudeDb (f, 48000.0) + hcCurve.magnitudeDb (f, 48000.0);
            if (cur() >= 0 && ses.model.getFlag (cur(), "eq/on")) for (auto& b : eqBands) db += b.magnitudeDb (f, 48000.0);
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
        drawBox (g, boxFader, kindName (ses.model.kind (cur())), col);
        // el color triat: la caixa del canal i la franja del nom, tenyides (translúcides)
        if (const auto uc = stripColour (ses.model, cur()); ! uc.isTransparent())
        {
            g.setColour (uc.withAlpha (0.16f));
            g.fillRoundedRectangle (boxFader.toFloat(), 6.0f);
            g.setColour (uc.withAlpha (0.22f));
            g.fillRoundedRectangle (title.getBounds().getUnion (nameEd.getBounds()).expanded (8, 1).toFloat(), 4.0f);
        }
        if (insNote.isNotEmpty()) { g.setColour (dimText); g.setFont (font (11.0f)); g.drawFittedText (insNote, insNoteArea, juce::Justification::topLeft, 3); }
        drawMeterPair (g, meterArea.toFloat(), hold, holdR, true, ses.model.getFlag (cur(), "mute"));
        drawFaderScale (g, fader);
        g.setColour (text); g.setFont (font (10.0f));
        g.drawText (dbText (posToDb (fader.getValue())), dbArea, juce::Justification::centred);
        if (gateGraph.isVisible()) drawGrBar (g, grBarOf (gateGraph), gateOnNow() ? 1.0f - m32::map::dbToGain (-gateGr) : 0.0f, m32ui::gate, 60.0f);
        if (dynGraph.isVisible()) drawGrBar (g, grBarOf (dynGraph), dynOnNow() ? 1.0f - m32::map::dbToGain (-dynGr) : 0.0f, m32ui::dyn);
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
        title.setBounds (top.removeFromLeft (160));
        nameEd.setBounds (top.removeFromLeft (260).reduced (0, 3));
        top.removeFromLeft (6);
        colourBtn.setBounds (top.removeFromLeft (76).reduced (0, 2));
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
            colourBtn.setColour (juce::TextButton::buttonColourId, uc.isTransparent() ? m32ui::panel : uc.withAlpha (0.55f));
            stereoBtn.setToggleState (ses.model.stereo (cur()), juce::dontSendNotification);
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
        const int want = rtaBtn.getToggleState() && eqGraph.isVisible() && isShowing() ? cur() : -1;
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
        eqBands.clear();
        for (int b = 0; b < 8 && ses.model.has (id, band (b)); ++b)
        {
            const int t = mixer::eqTypeOf (ses.model.getText (id, band (b) + "/type"));
            eqBands.emplace_back();
            eqBands.back().set (t, t == m32::map::LCut, 48000.0, ses.model.getNum (id, band (b) + "/f", 1000), ses.model.getNum (id, band (b) + "/g", 0), ses.model.getNum (id, band (b) + "/q", 1));
        }
        eqGraph.numBands = (int) eqBands.size();
        lcCurve = m32::Biquad(); hcCurve = m32::Biquad();
        if (ses.model.getFlag (id, "lc/on")) lcCurve.setPass (true, 48000.0, ses.model.getNum (id, "lc/f", 80), 0.7071);
        if (ses.model.getFlag (id, "hc/on")) hcCurve.setPass (false, 48000.0, ses.model.getNum (id, "hc/f", 18000), 0.7071);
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
        std::string s = std::to_string (id) + "|" + ses.model.getText (id, "gate/mdl") + "|" + ses.model.getText (id, "dyn/mdl") + "|"
                      + (ses.model.stereo (id) ? "st" : "mono") + "|" + std::to_string (ses.inChoices()) + "|" + std::to_string (ses.rack->known.getNumTypes());
        for (int t : ses.model.sendTargets (id)) s += "," + std::to_string (t) + ses.model.name (t) + ses.model.getText (t, "mode");
        s += "|" + ses.model.getText (id, "mode");
        for (int o : ses.model.stripIds()) s += ";" + std::to_string (o) + (ses.model.canSend (id, o) ? "y" : "n");
        for (int k = 0; k < ses.model.insertCount (id); ++k) s += "/" + ses.model.getText (id, "ins/" + std::to_string (k) + "/uid");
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
        const auto& lib = wing::dynLibrary();
        const auto& circ = wing::circuitLibrary();
        const auto& kit = fxkit::dyn::circuits();                  // (els circuits de fxkit: SPLTD-C)
        const std::string curM = ses.model.getText (id, sl + "/mdl");
        for (size_t k = 0; k < lib.size(); ++k)
        {
            const bool sounds = lib[k].make != nullptr || fxkit::dyn::kindOf (lib[k].code) != fxkit::dyn::kNone;
            box->addItem (S (lib[k].name) + (sounds ? juce::String() : U ("  · sense so")), (int) k + 1);
        }
        box->addSectionHeading (U ("Circuits (Console Lab)"));
        for (size_t k = 0; k < circ.size(); ++k) box->addItem (S (circ[k].name), 1000 + (int) k);
        for (size_t k = 0; k < kit.size(); ++k) box->addItem (S (kit[k].name), 2000 + (int) k);
        for (size_t k = 0; k < lib.size(); ++k) if (curM == lib[k].code) box->setSelectedId ((int) k + 1, juce::dontSendNotification);
        for (size_t k = 0; k < circ.size(); ++k) if (curM == circ[k].code) box->setSelectedId (1000 + (int) k, juce::dontSendNotification);
        for (size_t k = 0; k < kit.size(); ++k) if (curM == kit[k].code) box->setSelectedId (2000 + (int) k, juce::dontSendNotification);
        auto* b = box.get();
        box->onChange = [this, b, id, sl]
        {
            const int sel = b->getSelectedId();
            const std::string code = sel >= 2000 ? fxkit::dyn::circuits()[(size_t) (sel - 2000)].code
                                   : sel >= 1000 ? wing::circuitLibrary()[(size_t) (sel - 1000)].code : wing::dynLibrary()[(size_t) sel - 1].code;
            juce::MessageManager::callAsync ([this, id, sl, code] { ses.model.setDynModel (id, sl, code); ses.changed(); });
        };
        own (std::move (box), head);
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
        for (auto* g : { &gIn, &gGateHead, &gGate, &gEqHead, &gEq, &gDynHead, &gDyn, &gSend, &gIns, &gInsAdd, &gFader, &gBus, &gInsLat, &gInsTotal }) g->clear();
        addSendBox = addPluginBtn = addFxBtn = busModeBox = nullptr;
        for (auto* c : std::initializer_list<juce::Component*> { &gateGraph, &dynGraph, &eqGraph, &fader, &stereoBtn, &rtaBtn, &rtaPosBtn }) removeChildComponent (c);
        insNote.clear();
        const int id = cur();
        for (auto* c : std::initializer_list<juce::Component*> { &title, &nameEd, &delBtn, &moveBtn[0], &moveBtn[1], &copyStripBtn, &pasteStripBtn, &colourBtn }) c->setVisible (id >= 0);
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
            // GATE i DINÀMICA
            dynControls ("gate", m32ui::gate, gGateHead, gGate);
            addAndMakeVisible (gateGraph);
            dynControls ("dyn", m32ui::dyn, gDynHead, gDyn);
            addAndMakeVisible (dynGraph);
            // EQ
            own (std::make_unique<MToggle> (ses, idFn(), "eq/on", "EQ", m32ui::eq), gEqHead);
            for (auto* b : { &rtaBtn, &rtaPosBtn }) { addAndMakeVisible (*b); gEqHead.push_back (b); }
            addAndMakeVisible (eqGraph);
            for (int b = 0; b < 8 && ses.model.has (id, band (b)); ++b)
            {
                own (std::make_unique<MChoice> (ses, idFn(), band (b) + "/type", juce::String(), juce::StringArray { "LCUT", "LSHV", "PEQ", "VEQ", "HSHV", "HCUT" }), gEq);
                own (std::make_unique<MKnob> (ses, idFn(), band (b) + "/g", juce::String (b + 1) + " G", m32ui::eq, -15, 15, 0, "dB", false), gEq);
                own (std::make_unique<MKnob> (ses, idFn(), band (b) + "/f", juce::String (b + 1) + " F", m32ui::eq, 20, 20000, 1000, "Hz", true), gEq);
                own (std::make_unique<MKnob> (ses, idFn(), band (b) + "/q", juce::String (b + 1) + " Q", m32ui::eq, 0.3, 10, 1, "", true), gEq);
            }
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
        if (key != "eq") if (const auto* dm = mixer::findDyn (mixer::Model::text (&data, "mdl"))) what += U (" · ") + S (dm->name);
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
        for (const auto& fm : lib) if (std::find (fams.begin(), fams.end(), fm.family) == fams.end()) fams.push_back (fm.family);
        for (const auto& f : fams)
        {
            juce::PopupMenu sub;
            for (size_t k = 0; k < lib.size(); ++k)
            {
                if (lib[k].family != f) continue;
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
        ses.model.setFlag (id, p + "/on", false);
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
    void pluginMenu (int id)
    {
        browser.reset();
        browser = std::make_unique<PluginBrowserWindow> (U ("Afegeix un plugin  ·  ") + S (ses.model.name (id)), *ses.rack, *ses.settings,
            [this, id] (const juce::PluginDescription& d)
            {
                ses.model.addInsert (id, PluginRack::fieldsFor (d));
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
        auto dynBox = [] (juce::Rectangle<int> box, std::vector<juce::Component*>& head, std::vector<juce::Component*>& knobs, DynGraph& gph, int cols)
        {
            auto a = box.reduced (8).withTrimmedTop (22);
            auto h = a.removeFromTop (26);
            if (head.size() >= 2) { head[0]->setBounds (h.removeFromLeft (70)); h.removeFromLeft (6); head[1]->setBounds (h); }
            a.removeFromTop (6);
            auto g = knobGrid (knobs, a, cols);
            g.removeFromRight (12);
            const int s = std::min (g.getWidth(), g.getHeight());
            gph.setBounds (g.withSizeKeepingCentre (s, s));
            gph.setVisible (s >= 40);
        };
        dynBox (boxGate, gGateHead, gGate, gateGraph, 3);
        dynBox (boxDyn, gDynHead, gDyn, dynGraph, 4);
        // EQ: botó, gràfic i una columna per banda (tipus, G, F, Q)
        {
            auto a = boxEq.reduced (8).withTrimmedTop (22);
            if (gEqHead.size() >= 3)
            {
                auto h = a.removeFromTop (26);
                gEqHead[0]->setBounds (h.removeFromLeft (70));
                gEqHead[2]->setBounds (h.removeFromRight (64));
                h.removeFromRight (4);
                gEqHead[1]->setBounds (h.removeFromRight (48));
            }
            a.removeFromTop (6);
            const int nb = (int) gEq.size() / 4;
            auto knobs = a.removeFromBottom (std::min (a.getHeight() / 2, 24 + 3 * 50));
            eqGraph.setBounds (a.withTrimmedBottom (4));
            if (nb > 0)
            {
                const int w = knobs.getWidth() / nb;
                for (int b = 0; b < nb; ++b)
                {
                    auto col = knobs.withX (knobs.getX() + b * w).withWidth (w).reduced (2, 0);
                    gEq[(size_t) b * 4]->setBounds (col.removeFromTop (24));
                    const int kh = col.getHeight() / 3;
                    for (int k = 1; k < 4; ++k) gEq[(size_t) b * 4 + (size_t) k]->setBounds (col.removeFromTop (kh));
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
            meterArea = a.removeFromRight (12);
            a.removeFromRight (2);
            fader.setBounds (a);
        }
        repaint();
    }

    juce::ComboBox stripBox;
    juce::TextButton moveBtn[2];
    std::unique_ptr<IconButton> copyBtn[3], pasteBtn[3];
    juce::Label title;
    juce::TextEditor nameEd;
    juce::TextButton stereoBtn, delBtn, copyStripBtn, pasteStripBtn, colourBtn;
    juce::Slider fader;
    DynGraph gateGraph, dynGraph;
    EqGraph eqGraph;
    std::vector<m32::EqBand> eqBands;
    m32::Biquad lcCurve, hcCurve;
    mixer::DynSlotCfg gateCfg, dynCfg;
    std::vector<std::unique_ptr<juce::Component>> comps;
    std::vector<Bound*> bound;
    std::vector<juce::Component*> gIn, gGateHead, gGate, gEqHead, gEq, gDynHead, gDyn, gSend, gIns, gInsAdd, gFader, gBus, gInsLat, gInsTotal;
    juce::Component* addSendBox = nullptr;
    juce::Component* addPluginBtn = nullptr;
    juce::Component* addFxBtn = nullptr;
    juce::Component* busModeBox = nullptr;
    juce::Rectangle<int> boxIn, boxGate, boxEq, boxDyn, boxSend, boxIns, boxFader, meterArea, dbArea, insNoteArea;
    juce::String insNote;
    std::string built, comboSig;
    float hold = 0, holdR = 0, inLevel = 0, dynGr = 0, gateGr = 0;
    bool updating = false;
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
            for (int k = 0; k < ses.model.insertCount (id); ++k)
            {
                const std::string p = "ins/" + std::to_string (k);
                if (! ses.model.getFlag (id, p + "/on")) continue;
                if (ses.model.getText (id, p + "/type") == "fx") ++fx; else ++plugs;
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
// La finestra: barra (nom, escena, CPU), pestanyes, botons per crear tires, i la pàgina
// ============================================================================================================
class MixerView : public juce::Component, private juce::Timer
{
public:
    explicit MixerView (Session& s) : ses (s), cpu (s.dm, s.blockLoad), mon (s)
    {
        setLookAndFeel (&laf);
        pages.push_back (std::make_unique<StripsPage> (s));
        pages.push_back (std::make_unique<StripPage> (s));
        pages.push_back (std::make_unique<IoPage> (s));
        const char* names[] = { "CANALS", "CANAL", "E/S" };
        for (int k = 0; k < 3; ++k)
        {
            tabs[k].setButtonText (names[k]);
            tabs[k].setColour (juce::TextButton::buttonOnColourId, wingAccent);
            tabs[k].onClick = [this, k] { setPage (k); };
            addAndMakeVisible (tabs[k]);
            addChildComponent (*pages[(size_t) k]);
            pages[(size_t) k]->openStrip = [this] (int) { setPage (1); };
        }
        for (auto [label, kind, st] : { std::tuple<const char*, Kind, bool> { "+ CANAL", Kind::Channel, false }, { "+ CANAL ST", Kind::Channel, true },
                                        { "+ BUS", Kind::Bus, true }, { "+ MATRIU", Kind::Matrix, true }, { "+ MAIN", Kind::Main, true } })
        {
            auto b = std::make_unique<juce::TextButton> (label);
            b->setColour (juce::TextButton::buttonColourId, kindColour (kind).withAlpha (0.28f));
            const Kind k = kind; const bool stereo = st;
            b->onClick = [this, k, stereo] { ses.selected = ses.model.addStrip (k, stereo); revealNew(); ses.changed(); };
            addAndMakeVisible (*b);
            addButtons.push_back (std::move (b));
        }
        addAndMakeVisible (cpu);
        addAndMakeVisible (mon);
        addAndMakeVisible (lat);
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
    ~MixerView() override { stopTimer(); ses.onChanged = nullptr; ses.openFx = nullptr; fxWindows.clear(); tips.setLookAndFeel (nullptr); setLookAndFeel (nullptr); }

    void setPage (int k)
    {
        page = k;
        for (int i = 0; i < 3; ++i) { tabs[i].setToggleState (i == k, juce::dontSendNotification); pages[(size_t) i]->setVisible (i == k); }
        pages[(size_t) k]->sync();
    }
    void step() { pendingSync = true; timerCallback(); }       // (les captures: sense esperar el temporitzador)
    void revealNew() { if (auto* sp = dynamic_cast<StripsPage*> (pages[0].get())) sp->reveal (ses.selected); }
    void setBank (int b) { if (auto* sp = dynamic_cast<StripsPage*> (pages[0].get())) sp->setBank (b); }
    void setOrdering (bool on) { if (auto* sp = dynamic_cast<StripsPage*> (pages[0].get())) sp->setOrdering (on); }
    void setSof (int target) { if (auto* sp = dynamic_cast<StripsPage*> (pages[0].get())) sp->setSof (target); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (bg);
        g.setColour (wingAccent); g.setFont (font (18.0f, true));
        g.drawText ("MIXER", 12, 4, 80, 26, juce::Justification::centredLeft);
        g.setColour (dimText); g.setFont (font (11.0f));
        g.drawText (ses.sceneName() + (ses.unsaved ? U ("  (canvis sense desar)") : juce::String()) + U ("   ·   ") + juce::String ((int) ses.model.stripIds().size()) + " canals"
                    + U ("   ·   ") + juce::String (ses.sampleRate() / 1000.0, 1) + " kHz",
                    92, 4, std::max (100, lat.getX() - 100), 26, juce::Justification::centredLeft);
    }
    void resized() override
    {
        auto r = getLocalBounds();
        auto top = r.removeFromTop (34);
        cpu.setBounds (top.removeFromRight (290).reduced (6, 3));
        mon.setBounds (top.removeFromRight (360).reduced (6, 3));
        lat.setBounds (top.removeFromRight (200).reduced (6, 3));
        auto tabRow = r.removeFromTop (34).reduced (10, 3);
        for (int k = 0; k < 3; ++k) { tabs[k].setBounds (tabRow.removeFromLeft (106)); tabRow.removeFromLeft (4); }
        for (auto it = addButtons.rbegin(); it != addButtons.rend(); ++it) { (*it)->setBounds (tabRow.removeFromRight (96)); tabRow.removeFromRight (4); }
        for (auto& p : pages) p->setBounds (r);
    }

private:
    void timerCallback() override
    {
        if (pendingSync) { pendingSync = false; pages[(size_t) page]->sync(); mon.refresh(); repaint (0, 0, lat.getX(), 34); }
        pages[(size_t) page]->tick();
        mon.tick();
        lat.tick();
    }

    Session& ses;
    m32ui::LookAndFeel laf;
    CpuMeter cpu;
    MonitorBar mon;
    LatencyBar lat { ses };
    juce::TooltipWindow tips { nullptr, 600 };                // (sense, cap setTooltip de l'app no sortia)
    std::map<std::string, std::unique_ptr<fxkit::ui::FxWindow>> fxWindows;
    juce::TextButton tabs[3];
    std::vector<std::unique_ptr<Page>> pages;
    std::vector<std::unique_ptr<juce::TextButton>> addButtons;
    int page = 0;
    bool pendingSync = false;
};

} // namespace

// ============================================================================================================
// L'aplicació: finestra i menús
// ============================================================================================================
class MixerApp : public juce::JUCEApplication, public juce::MenuBarModel
{
public:
    const juce::String getApplicationName() override    { return "Console Lab Mixer"; }
    const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
    // (les captures i la prova dels plugins poden córrer amb el mesclador obert: no toquen la targeta ni desen res)
    bool moreThanOneInstanceAllowed() override
    {
        const auto p = getCommandLineParameters();
        return p.contains ("--shot") || p.contains ("--plugin-selftest") || p.contains ("--scan-test") || p.contains ("--latency-info") || p.contains ("--check-open") || p.contains ("--render");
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
        if (const int co = args.indexOf ("--check-open"); co >= 0)
        {
            setApplicationReturnValue (checkOpen (args[co + 1].unquoted(), args[co + 2].getIntValue()) ? 0 : 1);
            quit(); return;
        }
        ses = std::make_unique<Session>();
        window = std::make_unique<Window> (*ses);
        // les dreceres de teclat (⌘N, ⌘O, ⌘S, ⇧⌘S, ⇧⌘C, ⇧⌘V): ordres de l'app, als menús i a la finestra
        commands.registerAllCommandsForTarget (this);
        window->addKeyListener (commands.getKeyMappings());
        setApplicationCommandManagerToWatch (&commands);
       #if JUCE_MAC
        juce::MenuBarModel::setMacMainMenu (this);
       #else
        window->setMenuBar (this);
       #endif
    }
    void shutdown() override
    {
       #if JUCE_MAC
        juce::MenuBarModel::setMacMainMenu (nullptr);
       #endif
        setApplicationCommandManagerToWatch (nullptr);          // (abans que s'esborri commands)
        if (window != nullptr) window->removeKeyListener (commands.getKeyMappings());
        scanWindow = nullptr;
        pluginWindow = nullptr;
        testWin = nullptr;
        testRack = nullptr;
        testProps = nullptr;
        window = nullptr;
        ses = nullptr;
    }
    void systemRequestedQuit() override { quit(); }

    // ---- Les ordres amb drecera de teclat ----------------------------------------------------------------
    enum Cmd { cmdNew = 0x2001, cmdOpen, cmdSave, cmdSaveAs, cmdCopyStrip, cmdPasteStrip, cmdUndo, cmdRedo };
    void getAllCommands (juce::Array<juce::CommandID>& c) override
    {
        juce::JUCEApplication::getAllCommands (c);                        // (Surt: ⌘Q)
        c.addArray ({ cmdNew, cmdOpen, cmdSave, cmdSaveAs, cmdCopyStrip, cmdPasteStrip, cmdUndo, cmdRedo });
    }
    void getCommandInfo (juce::CommandID id, juce::ApplicationCommandInfo& info) override
    {
        const auto cmd = juce::ModifierKeys::commandModifier, shift = juce::ModifierKeys::shiftModifier;
        switch (id)
        {
            case cmdNew:    info.setInfo (U ("Escena nova"), {}, "Arxiu", 0); info.addDefaultKeypress ('n', cmd); break;
            case cmdOpen:   info.setInfo (U ("Obre..."), {}, "Arxiu", 0); info.addDefaultKeypress ('o', cmd); break;
            case cmdSave:   info.setInfo ("Desa", {}, "Arxiu", 0); info.addDefaultKeypress ('s', cmd); break;
            case cmdSaveAs: info.setInfo ("Desa com a...", {}, "Arxiu", 0); info.addDefaultKeypress ('s', cmd | shift); break;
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
            case cmdUndo:       ses->undo(); return true;
            case cmdRedo:       ses->redo(); return true;
            case cmdCopyStrip:  copyStripToClipboard (*ses, ses->selected); return true;
            case cmdPasteStrip: pasteStripDialog (*ses); return true;
            default:            return juce::JUCEApplication::perform (info);
        }
    }

    juce::StringArray getMenuBarNames() override { return { "Arxiu", "Edita", "Canal", U ("Configuració") }; }
    juce::PopupMenu getMenuForIndex (int idx, const juce::String&) override
    {
        juce::PopupMenu m;
        if (idx == 0)
        {
            m.addCommandItem (&commands, cmdNew);
            m.addCommandItem (&commands, cmdOpen);
            m.addSeparator();
            m.addCommandItem (&commands, cmdSave);                   // (sense fitxer: com "Desa com a...")
            m.addCommandItem (&commands, cmdSaveAs);
        }
        else if (idx == 1)
        {
            m.addCommandItem (&commands, cmdUndo);
            m.addCommandItem (&commands, cmdRedo);
        }
        else if (idx == 2)
        {
            m.addItem (10, "Afegeix un canal mono");
            m.addItem (11, U ("Afegeix un canal estèreo"));
            m.addItem (12, "Afegeix un bus");
            m.addItem (13, "Afegeix una matriu");
            m.addItem (14, "Afegeix un main");
            m.addSeparator();
            m.addItem (15, "Esborra el canal obert", ses->model.strip (ses->selected) != nullptr);
            m.addSeparator();
            m.addCommandItem (&commands, cmdCopyStrip);
            m.addCommandItem (&commands, cmdPasteStrip);
            m.addSeparator();
            m.addItem (16, "Treu tots els solos", ses->model.anySolo());
        }
        else if (idx == 3)
        {
            m.addItem (20, U ("Targeta de so..."));
            m.addItem (22, U ("Cerca plugins..."));
            m.addItem (21, U ("Llista de plugins..."));
            juce::PopupMenu th;
            const int set = ses->threadSetting();
            th.addItem (30, U ("Automàtic (segons l'escena: ara ") + juce::String (ses->activeThreads()) + ")", true, set < 0);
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
        switch (id)
        {
            case 1: s.newScene(); break;
            case 2:
                chooser = std::make_unique<juce::FileChooser> ("Obre una escena", s.currentFile.existsAsFile() ? s.currentFile.getParentDirectory() : juce::File(), "*.clmix;*.json");
                chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                      [this] (const juce::FileChooser& fc) { if (fc.getResult().existsAsFile()) ses->open (fc.getResult()); });
                break;
            case 3: if (s.currentFile.existsAsFile()) s.saveTo (s.currentFile); else saveAs(); break;   // (escena nova o fitxer esborrat)
            case 4: saveAs(); break;
            case 10: s.selected = s.model.addStrip (Kind::Channel, false); revealNew(); s.changed(); break;
            case 11: s.selected = s.model.addStrip (Kind::Channel, true); revealNew(); s.changed(); break;
            case 12: s.selected = s.model.addStrip (Kind::Bus, true); revealNew(); s.changed(); break;
            case 13: s.selected = s.model.addStrip (Kind::Matrix, true); revealNew(); s.changed(); break;
            case 14: s.selected = s.model.addStrip (Kind::Main, true); revealNew(); s.changed(); break;
            case 15: s.model.removeStrip (s.selected); s.selected = -1; s.changed(); break;
            case 16: s.model.clearSolo(); s.changed(); break;
            case 30: s.setThreadSetting (-1); break;
            case 31: case 32: case 33: case 35: case 37: case 39: s.setThreadSetting (id - 31); break;
            case 20:
            {
                auto* sel = new juce::AudioDeviceSelectorComponent (s.dm, 0, mixer::Engine::kMaxPhys, 0, mixer::Engine::kMaxPhys, false, false, false, false);
                sel->setSize (520, 460);
                juce::DialogWindow::LaunchOptions o;
                o.content.setOwned (sel);
                o.dialogTitle = "Targeta de so";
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
    void saveAs()
    {
        Session& s = *ses;
        chooser = std::make_unique<juce::FileChooser> ("Desa l'escena", s.currentFile.existsAsFile() ? s.currentFile : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("escena.clmix"), "*.clmix");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this] (const juce::FileChooser& fc) { auto f = fc.getResult(); if (f != juce::File()) ses->saveTo (f.withFileExtension (".clmix")); });
    }
    void revealNew() { if (window != nullptr) if (auto* v = dynamic_cast<MixerView*> (window->getContentComponent())) v->revealNew(); }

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
        m.setFlag (ids[1], "dyn/on", true); m.setFlag (ids[1], "gate/on", true); m.setNum (ids[1], "eq/bands/1/g", 5);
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
        s.selected = ids[1];
        m.setColour (ids[1], "E0412B"); m.setColour (ids[2], "3F6FE0"); m.setColour (bus, "3FBF6A");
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
        s.selected = ids[2]; s.changed(); snap ("mixer_canal_la2a");
        s.selected = bus; s.changed(); snap ("mixer_canal_bus");
        {   // el Wave Designer al COMP i el Transient Designer (circuit) al GATE (fxkit/dyn)
            m.setDynModel (ids[3], "dyn", "WAVE"); m.setFlag (ids[3], "dyn/on", true); m.setNum (ids[3], "dyn/att", 60);
            m.setDynModel (ids[3], "gate", "SPLTD-C"); m.setFlag (ids[3], "gate/on", true); m.setNum (ids[3], "gate/sust", -40);
            s.publishNow(); s.selected = ids[3]; s.changed(); snap ("mixer_canal_wave");
        }
        v.setPage (2); snap ("mixer_es");
        {
            // Enganxar una tira: el diàleg (quins mòduls i a on)
            s.selected = ids[1];
            PasteStripDialog pd (s, m.copyStrip (ids[2]), m.name (ids[2]), ids[2]);
            juce::File f = dir.getChildFile ("mixer_enganxa_tira.png");
            f.deleteFile();
            juce::FileOutputStream out (f);
            juce::PNGImageFormat().writeImageToStream (pd.createComponentSnapshot (pd.getLocalBounds(), true, 1.0f), out);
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
            PluginScanView sv (*s.rack, {});                              // (sense cercar: només l'aspecte)
            sv.setSize (820, 560);
            juce::File f = dir.getChildFile ("mixer_cerca_plugins.png");
            f.deleteFile();
            juce::FileOutputStream out (f);
            juce::PNGImageFormat().writeImageToStream (sv.createComponentSnapshot (sv.getLocalBounds(), true, 1.0f), out);
        }
    }

    // Prova dels plugins: els AU d'Apple (sempre hi són al Mac). Escriu el resultat i torna si tot és correcte.
    bool renderPlugin (const juce::String& name, const juce::String& inPath, const juce::String& outPath, const juce::StringArray& sets)
    {
        const auto cwd = juce::File::getCurrentWorkingDirectory();
        juce::AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (cwd.getChildFile (inPath)));
        if (rd == nullptr) { std::printf ("No es pot llegir %s\n", inPath.toRawUTF8()); return false; }
        juce::PropertiesFile::Options po;
        po.applicationName = "Console Lab Mixer"; po.folderName = "Console Lab Mixer"; po.filenameSuffix = "settings";
        po.osxLibrarySubFolder = "Application Support";
        juce::PropertiesFile app (po);                                        // (només es llegeix)
        juce::PropertiesFile tmp (juce::File::createTempFile ("settings"), juce::PropertiesFile::Options());
        PluginRack rack (tmp);
        if (auto xml = app.getXmlValue ("knownPlugins")) rack.known.recreateFromXml (*xml);
        const double fs = rd->sampleRate;
        rack.setRate (fs);
        juce::PluginDescription d;                                           // (getTypes() torna una còpia: es copia)
        for (const auto& t : rack.known.getTypes()) if (t.name == name) { d = t; break; }
        if (d.name.isEmpty()) { std::printf ("No hi ha \"%s\" a la llista de plugins de l'app\n", name.toRawUTF8()); return false; }
        juce::String err, note;
        juce::PluginDescription used;
        auto inst = rack.createChecked (d, used, err, note);
        if (inst == nullptr) { std::printf ("No s'obre: %s\n", err.toRawUTF8()); return false; }
        if (note.isNotEmpty()) std::printf ("(%s)\n", note.toRawUTF8());
        for (const auto& kv : sets)
        {
            const juce::String key = kv.upToFirstOccurrenceOf ("=", false, false).trim(), val = kv.fromFirstOccurrenceOf ("=", false, false).trim();
            juce::AudioProcessorParameter* par = nullptr;
            for (auto* p : inst->getParameters()) if (p->getName (100).trim() == key) { par = p; break; }
            if (par == nullptr) { std::printf ("No hi ha el paràmetre \"%s\"\n", key.toRawUTF8()); return false; }
            const float v = val.startsWith ("n:") ? val.substring (2).getFloatValue() : par->getValueForText (val);
            par->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, v));
            std::printf ("  %s = %s\n", key.toRawUTF8(), par->getCurrentValueAsText().toRawUTF8());
        }
        PluginInsert p (std::move (inst), fs);
        const int n = (int) rd->lengthInSamples;
        juce::AudioBuffer<float> buf (2, n);
        rd->read (&buf, 0, n, 0, true, true);
        if (rd->numChannels == 1) buf.copyFrom (1, 0, buf, 0, 0, n);
        for (int off = 0; off < n; off += mixer::Engine::kChunk)
            p.process (buf.getWritePointer (0, off), buf.getWritePointer (1, off), std::min (mixer::Engine::kChunk, n - off));
        const juce::File out = cwd.getChildFile (outPath);
        out.deleteFile();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (new juce::FileOutputStream (out), fs, 2, 32, {}, 0));
        if (w == nullptr) return false;
        w->writeFromAudioSampleBuffer (buf, 0, n);
        std::printf ("%s: %d mostres a %.0f Hz, latència %d mostres -> %s\n", used.name.toRawUTF8(), n, fs, p.latency(), out.getFullPathName().toRawUTF8());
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
        // la latència es recorda per al cercador; i se'n pot mesurar un sense posar-lo al canal
        check (std::abs (s.rack->latencyMs (limiter) - 1000.0 * lat / 48000.0) < 1e-6 && s.engine.stripLatency (ch1) == lat,
               U ("la latència es recorda (cercador: ") + latui::text (s.rack->latencyMs (limiter)) + U ("; canal 1: ") + juce::String (s.engine.stripLatency (ch1)) + " mostres)");
        const int ld = s.rack->measureLatency (delay);
        check (ld >= 0 && std::abs (s.rack->latencyMs (delay) - 1000.0 * ld / 48000.0) < 1e-6,
               U ("mesurar la latència sense posar-lo al canal (AUDelay: ") + juce::String (ld) + " mostres)");
        // l'estat es desa a l'escena i es torna a obrir
        s.rack->captureStates (m);
        const std::string scene = m.save();
        check (! m.getText (ch1, "ins/0/state").empty(), "l'estat del plugin es desa a l'escena (" + juce::String ((int) m.getText (ch1, "ins/0/state").size()) + U (" caràcters)"));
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
        check (m2.load (scene) && m2.insertCount (ch1) == 1 && m2.getText (ch1, "ins/0/name") == "AUPeakLimiter", "l'escena amb el plugin es torna a obrir");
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
        std::printf (fails == 0 ? "TOT CORRECTE\n" : "HI HA ERRORS (%d)\n", fails);
        return fails == 0;
    }

    class Window : public juce::DocumentWindow
    {
    public:
        explicit Window (Session& s) : juce::DocumentWindow ("Console Lab Mixer", m32ui::bg, juce::DocumentWindow::allButtons)
        {
            setUsingNativeTitleBar (true);
            setContentOwned (new MixerView (s), false);
            setResizable (true, true);
            setResizeLimits (1200, 720, 10000, 10000);
            centreWithSize (1400, 820);
            setVisible (true);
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
    std::unique_ptr<juce::FileChooser> chooser;
    juce::ApplicationCommandManager commands;
};

START_JUCE_APPLICATION (MixerApp)
