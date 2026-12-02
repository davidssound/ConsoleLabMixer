// PluginRack.h - Els plugins externs (VST3 / AU) dels inserts del Console Lab Mixer.
//
// Cada insert de l'escena porta: "uid" (únic), "name", "desc" (la PluginDescription de JUCE en XML) i "state" (l'estat
// del plugin, base64). El rack obre cada plugin (fil de missatges), el prepara a la freqüència de la targeta i el dona
// al motor com a mixer::InsertProcessor (resolve, des de Model::state). Si canvia la freqüència, en fa un de nou amb
// el mateix estat (l'antic acaba de sonar amb el pla vell i s'esborra quan es retira).
//
// Al fil d'àudio: process() d'un plugin el crida una sola tira (la seva), des del fil que li toca (TaskPool).
// Els canals: vegeu PluginInsert::process (tires i plugins mono o estèreo, en totes les combinacions).
//
// La finestra d'un plugin porta una barra a dalt: ON / OFF (el mateix "on" de l'insert o del lloc GATE / COMP) i MIX
// (sec / processat, "mix" 0..100 dins l'objecte del plugin a l'escena; el fa PluginInsert, amb el sec alineat).
// La finestra s'obre al motor; un control d'un altre ordinador la veu per la xarxa (PluginView.h).
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <map>
#include <set>
#include "M32LookAndFeel.h"
#include "mixer/MixerModel.h"
#include "mixer/MixerEngine.h"

// El que fa servir la finestra "+ PLUGIN" (PluginBrowser.h): la llista de plugins, la freqüència i la latència de cada
// un. Al motor, PluginRack; a un control, la llista que li passa el motor (ControlSession.h: el motor la mesura).
struct PluginCatalog
{
    virtual ~PluginCatalog() = default;
    juce::KnownPluginList known;
    virtual double sampleRate() const = 0;
    virtual double latencyMs (const juce::PluginDescription& d) const = 0;     // -1: no se sap
    virtual int measureLatency (const juce::PluginDescription& d) = 0;          // l'obre i la mesura (mostres; -1: no s'obre)
};

class PluginInsert : public mixer::InsertProcessor
{
public:
    PluginInsert (std::unique_ptr<juce::AudioPluginInstance> p, double fs) : inst (std::move (p)), rate (fs)
    {
        // el bus principal estèreo (si el plugin ho accepta) i la resta (sidechain...) apagats
        auto lay = inst->getBusesLayout();
        for (int i = 0; i < lay.inputBuses.size(); ++i)  lay.inputBuses.getReference (i)  = i == 0 ? juce::AudioChannelSet::stereo() : juce::AudioChannelSet::disabled();
        for (int i = 0; i < lay.outputBuses.size(); ++i) lay.outputBuses.getReference (i) = i == 0 ? juce::AudioChannelSet::stereo() : juce::AudioChannelSet::disabled();
        if (inst->checkBusesLayoutSupported (lay)) inst->setBusesLayout (lay);
        inst->prepareToPlay (fs, mixer::Engine::kChunk);
        ins = inst->getMainBusNumInputChannels();
        outs = inst->getMainBusNumOutputChannels();
        nch = std::max (2, std::max (inst->getTotalNumInputChannels(), inst->getTotalNumOutputChannels()));
        buf.setSize (nch, mixer::Engine::kChunk);
        midi.ensureSize (256);
        // L'escalfa (aquí, abans que el faci sonar el fil d'àudio): uns quants blocs de silenci. El primer bloc d'un
        // plugin sovint és lent (memòria, taules) i faria un tall; i n'hi ha que diuen la latència bona després del primer
        for (int k = 0; k < 8; ++k) { buf.clear(); midi.clear(); inst->processBlock (buf, midi); }
        buf.clear();
        lat = inst->getLatencySamples();
        // el sec del MIX: un anell prou llarg per a la latència (i, si després creix, de sobres: 4 vegades)
        const int want = std::max (1 << 14, 4 * lat.load() + mixer::Engine::kChunk);
        int size = 1;
        while (size < want) size <<= 1;
        dry[0].assign ((size_t) size, 0.0f);
        dry[1].assign ((size_t) size, 0.0f);
        mask = size - 1;
        mixStep = (float) (1.0 / (0.02 * fs));                    // (el MIX es mou en 20 ms)
    }
    ~PluginInsert() override { inst->releaseResources(); }

    // Només es llegeixen els canals que el plugin escriu: un plugin mono (1 sortida) no toca el canal 2, i el VST3 de
    // JUCE l'esborra però l'AU el deixa com era (el so sec). Abans es feia la mitjana dels dos: en una tira mono, un
    // plugin mono sonava 6 dB més fluix (VST3) o meitat processat i meitat sec (AU).
    //   entrada: plugin estèreo, L i R (tira mono: L als dos); plugin mono, L (tira estèreo: (L + R) / 2)
    //   sortida: plugin estèreo, L i R (tira mono: la mitjana); plugin mono, el seu canal (tira estèreo: als dos)
    // MIX: el sec es guarda sempre (a l'anell) i es retarda la latència del plugin, perquè arribi alineat amb el
    // processat (sense filtre de pinta); per sota del 100 %, sortida = sec + (processat - sec) * mix.
    void process (float* L, float* R, int n) override
    {
        for (int i = 0; i < n; ++i) dry[0][(size_t) ((w + i) & mask)] = L[i];
        if (R != nullptr) for (int i = 0; i < n; ++i) dry[1][(size_t) ((w + i) & mask)] = R[i];
        wet (L, R, n);
        const float target = mixTarget.load (std::memory_order_relaxed);
        if (mixNow != target || target < 1.0f)
        {
            const int d = std::min (lat.load (std::memory_order_relaxed), mask + 1 - mixer::Engine::kChunk);
            float m = mixNow;
            for (int i = 0; i < n; ++i)
            {
                m = target > m ? std::min (target, m + mixStep) : std::max (target, m - mixStep);
                const size_t k = (size_t) ((w + i - d) & mask);
                L[i] = dry[0][k] + (L[i] - dry[0][k]) * m;
                if (R != nullptr) R[i] = dry[1][k] + (R[i] - dry[1][k]) * m;
            }
            mixNow = m;
        }
        w = (w + n) & mask;
    }
    // MIX 0..1 (fil de missatges). now: sense rampa (un plugin nou, abans que soni)
    void setMix (float m, bool now = false)
    {
        m = juce::jlimit (0.0f, 1.0f, m);
        mixTarget.store (m);
        if (now) mixNow = m;
    }
    float mix() const { return mixTarget.load(); }
    int latency() const override { return lat.load(); }
    // (fil de missatges) torna true si la latència ha canviat
    bool pollLatency() { const int l = inst->getLatencySamples(); return lat.exchange (l) != l; }

    std::unique_ptr<juce::AudioPluginInstance> inst;
    double rate;
    juce::String ident;                                           // PluginDescription::createIdentifierString

private:
    void wet (float* L, float* R, int n)
    {
        buf.setSize (nch, n, false, false, true);                 // (sense memòria nova: n <= kChunk)
        buf.clear();
        if (ins >= 2) { buf.copyFrom (0, 0, L, n); buf.copyFrom (1, 0, R != nullptr ? R : L, n); }
        else if (ins == 1)
        {
            buf.copyFrom (0, 0, L, n);
            if (R != nullptr) { buf.addFrom (0, 0, R, n); buf.applyGain (0, 0, n, 0.5f); }
        }
        midi.clear();
        inst->processBlock (buf, midi);
        const float* a = buf.getReadPointer (0);
        if (outs >= 2)
        {
            const float* b = buf.getReadPointer (1);
            if (R != nullptr) { std::copy (a, a + n, L); std::copy (b, b + n, R); }
            else for (int i = 0; i < n; ++i) L[i] = 0.5f * (a[i] + b[i]);
        }
        else if (outs == 1)
        {
            std::copy (a, a + n, L);
            if (R != nullptr) std::copy (a, a + n, R);
        }
    }

    int nch = 2, ins = 2, outs = 2;                               // (ins, outs: els canals del bus principal)
    juce::AudioBuffer<float> buf;
    juce::MidiBuffer midi;
    std::atomic<int> lat { 0 };
    std::vector<float> dry[2];                                    // (el sec del MIX: anell de mask + 1 mostres)
    int mask = 0, w = 0;
    float mixNow = 1.0f, mixStep = 0.001f;
    std::atomic<float> mixTarget { 1.0f };
};

class PluginRack : public PluginCatalog, private juce::ChangeListener
{
public:
    explicit PluginRack (juce::PropertiesFile& s) : settings (s)
    {
        juce::addDefaultFormatsToManager (formats);
        if (auto xml = settings.getXmlValue ("knownPlugins")) known.recreateFromXml (*xml);
        known.addChangeListener (this);
        for (const auto& line : juce::StringArray::fromLines (settings.getValue ("pluginLatency")))
        {
            const auto f = juce::StringArray::fromTokens (line, "\t", "");
            if (f.size() == 3) lats[f[0]] = { f[1].getIntValue(), f[2].getDoubleValue() };
        }
    }
    ~PluginRack() override
    {
        known.removeChangeListener (this);
        editors.clear();
    }

    juce::AudioPluginFormatManager formats;
    int listVersion = 0;                                        // puja quan canvia la llista (els controls la tornen a demanar)
    juce::File deadMansPedal() const { return settings.getFile().getSiblingFile ("plugins_scan.txt"); }

    void setRate (double fs) { rate = fs; }
    double sampleRate() const override { return rate; }

    // ---- La latència de cada plugin ----------------------------------------------------------------------
    // Només se sap quan s'obre: es desa (a la configuració, "pluginLatency") cada vegada que se n'obre un al canal o
    // quan es mesura (measureLatency). -1: no se sap.
    double latencyMs (const juce::PluginDescription& d) const override
    {
        auto it = lats.find (d.createIdentifierString());
        return it == lats.end() || it->second.rate <= 0 ? -1.0 : 1000.0 * it->second.samples / it->second.rate;
    }
    // L'obre (fil de missatges: els de Waves no es deixen obrir des d'un altre fil), l'escalfa com al canal, en llegeix
    // la latència i el tanca. Torna les mostres (-1: no s'ha pogut obrir).
    int measureLatency (const juce::PluginDescription& d) override
    {
        juce::String err, note;
        juce::PluginDescription used;
        auto inst = createChecked (d, used, err, note);
        if (inst == nullptr || ! namesMatch (inst->getName(), d.name)) return -1;
        PluginInsert p (std::move (inst), rate);
        noteLatency (d.createIdentifierString(), p.latency());
        return p.latency();
    }


    // ---- Obrir un plugin i comprovar que és el que es demanava (com el FxProbe de M32Emu) ----------------
    // El nom per comparar: sense majúscules, ni espais ni signes, ni el "Waves:" del davant ("CLA-2A Mono" = "cla2amono")
    static juce::String nameKey (juce::String s)
    {
        s = s.trim().toLowerCase();
        if (s.startsWith ("waves:")) s = s.substring (6);
        s = s.replace ("(m->s)", " mono/stereo").replace ("(m)", " mono").replace ("(s)", " stereo");   // (noms dels AU de Waves)
        juce::String k;
        for (auto c : s) if (juce::CharacterFunctions::isLetterOrDigit (c)) k << juce::String::charToString (c);
        return k;
    }
    static bool namesMatch (const juce::String& a, const juce::String& b) { return nameKey (a) == nameKey (b); }
    // El WaveShell de Waves (un sol fitxer amb centenars de plugins) canvia la llista de plugins de dins quan ja n'hi ha
    // un d'obert: JUCE en busca el número abans i n'obre un altre. Per això, si el que s'obre no té el nom demanat:
    //   1. es torna a provar amb el primer encara obert (el segon intent ja troba el bo);
    //   2. si no, el mateix plugin en l'altre format (VST3 <-> AU), si és a la llista (used: el que s'ha obert);
    //   3. si tampoc, torna el que s'ha obert i ho diu a note ("ATENCIÓ: ...").
    // note: buit si a la primera ha anat bé.
    std::unique_ptr<juce::AudioPluginInstance> createChecked (const juce::PluginDescription& d, juce::PluginDescription& used,
                                                              juce::String& err, juce::String& note)
    {
        used = d; note = {};
        auto first = formats.createPluginInstance (d, rate, mixer::Engine::kChunk, err);
        if (first == nullptr || namesMatch (first->getName(), d.name)) return first;
        const juce::String wrong = first->getName();
        for (int k = 0; k < 2; ++k)
        {
            auto again = formats.createPluginInstance (d, rate, mixer::Engine::kChunk, err);
            if (again != nullptr && namesMatch (again->getName(), d.name))
            {
                note = U ("a la primera s'obria \"") + wrong + U ("\"; a la segona, el bo");
                return again;                                          // (el primer es tanca en sortir)
            }
        }
        for (const auto& alt : known.getTypes())
        {
            if (alt.pluginFormatName == d.pluginFormatName || ! namesMatch (alt.name, d.name) || alt.manufacturerName != d.manufacturerName) continue;
            juce::String e2;
            auto a = formats.createPluginInstance (alt, rate, mixer::Engine::kChunk, e2);
            if (a != nullptr && namesMatch (a->getName(), d.name))
            {
                used = alt;
                note = d.pluginFormatName + U (" obria \"") + wrong + U ("\": es fa servir el ") + alt.pluginFormatName;
                return a;
            }
        }
        note = U ("ATENCIÓ: en demanar \"") + d.name + U ("\" s'obre \"") + wrong + "\"";
        return first;
    }

    // Model::state -> el processador d'un insert (nullptr: buit o no s'ha pogut obrir)
    std::shared_ptr<mixer::InsertProcessor> resolve (int stripId, int slot, const wing::JValue& ins)
    {
        const std::string uid = mixer::Model::text (&ins, "uid");
        if (uid.empty()) return nullptr;
        alive.insert (uid);
        auto it = plugins.find (uid);
        const float mix = (float) (mixer::Model::num (&ins, "mix", 100.0) / 100.0);
        if (it != plugins.end() && it->second->rate == rate) { it->second->setMix (mix); return it->second; }
        // nou, o a una freqüència nova: l'estat del vell (si n'hi ha) o el de l'escena
        juce::MemoryBlock state;
        if (it != plugins.end()) it->second->inst->getStateInformation (state);
        else if (auto c = closedStates.find (uid); c != closedStates.end()) state = c->second;     // (tornat a posar: desfer)
        else state.fromBase64Encoding (S (mixer::Model::text (&ins, "state")));
        juce::PluginDescription d;
        const auto xml = juce::XmlDocument::parse (S (mixer::Model::text (&ins, "desc")));
        if (xml == nullptr || ! d.loadFromXml (*xml)) { failed[uid] = U ("sense descripció"); return nullptr; }
        // (si ja s'havia canviat de format, el que es va fer servir)
        if (auto f = swapped.find (uid); f != swapped.end()) d = f->second;
        juce::String err, note;
        juce::PluginDescription used;
        auto inst = createChecked (d, used, err, note);
        if (inst == nullptr) { failed[uid] = err.isEmpty() ? juce::String ("no s'ha pogut obrir") : err; return nullptr; }
        failed.erase (uid);
        if (note.isNotEmpty()) notes[uid] = note; else notes.erase (uid);
        // un altre format: l'estat de l'escena és de l'altre (no serveix), i l'escena passarà a dir aquest (captureStates)
        const bool otherFormat = used.pluginFormatName != d.pluginFormatName;
        if (otherFormat) { swapped[uid] = used; if (it == plugins.end()) state.reset(); }
        if (state.getSize() > 0) inst->setStateInformation (state.getData(), (int) state.getSize());
        const bool hadEditor = editors.count (uid) > 0;
        editors.erase (uid);                                         // (la finestra era del plugin vell)
        auto p = std::make_shared<PluginInsert> (std::move (inst), rate);
        p->setMix (mix, true);
        p->ident = used.createIdentifierString();
        noteLatency (p->ident, p->latency());
        plugins[uid] = p;
        (void) stripId; (void) slot;
        if (hadEditor) openEditor (uid);
        return p;
    }
    // Després de fer l'estat: treu els plugins que ja no són a l'escena (el pla vell en guarda una còpia)
    void beginResolve() { alive.clear(); }
    void endResolve()
    {
        for (auto it = plugins.begin(); it != plugins.end();)
            if (alive.count (it->first) == 0)
            {
                // (desfer pot tornar a posar-lo: es guarda el seu estat d'ara, que l'escena desada potser no té)
                juce::MemoryBlock mb;
                it->second->inst->getStateInformation (mb);
                closedStates[it->first] = mb;
                editors.erase (it->first); notes.erase (it->first); swapped.erase (it->first); it = plugins.erase (it);
            }
            else ++it;
    }
    // Copia l'estat de cada plugin a l'escena (abans de desar; only >= 0: només els d'aquesta tira, abans de copiar-la).
    // Els dels inserts i els dels llocs GATE / COMP (Model::pluginPaths).
    void captureStates (mixer::Model& m, int only = -1)
    {
        for (int id : m.stripIds())
            if (only < 0 || id == only)
            for (const std::string& p : m.pluginPaths (id))
            {
                auto it = plugins.find (m.getText (id, p + "/uid"));
                if (it == plugins.end()) continue;
                juce::MemoryBlock mb;
                it->second->inst->getStateInformation (mb);
                m.setQuiet (id, p + "/state", mb.toBase64Encoding().toStdString());
                // s'ha obert en l'altre format (createChecked): l'escena passa a dir aquest, amb el seu estat
                if (auto f = swapped.find (m.getText (id, p + "/uid")); f != swapped.end())
                    for (const auto& [key, t] : fieldsFor (f->second))
                        if (key == "desc" || key == "format") m.setQuiet (id, p + "/" + key, t);
            }
    }
    // Una escena cridada (Scenes.h, Model::recall): els plugins que ja són oberts reben l'estat de la foto (si no és el
    // que ja tenen: canviar-lo pot fer un clic); dels que s'havien tret, s'oblida l'estat guardat per al desfer, perquè
    // en tornar-los a obrir es faci servir el de la foto.
    void applyStates (const mixer::Model& m, const std::vector<std::pair<int, std::string>>& paths)
    {
        for (const auto& [id, p] : paths)
        {
            const std::string uid = m.getText (id, p + "/uid"), st = m.getText (id, p + "/state");
            closedStates.erase (uid);
            auto it = plugins.find (uid);
            if (it == plugins.end() || st.empty()) continue;
            juce::MemoryBlock now;
            it->second->inst->getStateInformation (now);
            if (now.toBase64Encoding().toStdString() == st) continue;
            juce::MemoryBlock mb;
            if (mb.fromBase64Encoding (S (st)) && mb.getSize() > 0) it->second->inst->setStateInformation (mb.getData(), (int) mb.getSize());
        }
    }
    // Algun plugin ha canviat de latència? (cal tornar a fer el pla)
    bool latencyChanged()
    {
        bool any = false;
        for (auto& [uid, p] : plugins)
            if (p->pollLatency()) { any = true; noteLatency (p->ident, p->latency()); }
        return any;
    }
    PluginInsert* find (const std::string& uid) { auto it = plugins.find (uid); return it != plugins.end() ? it->second.get() : nullptr; }
    juce::String error (const std::string& uid) const { auto it = failed.find (uid); return it != failed.end() ? it->second : juce::String(); }
    // Què ha passat en obrir-lo, si no ha anat bé a la primera (createChecked); "ATENCIÓ: ...": és un altre plugin
    juce::String note (const std::string& uid) const { auto it = notes.find (uid); return it != notes.end() ? it->second : juce::String(); }

    // Els camps d'un insert nou per a un plugin
    static std::vector<std::pair<std::string, std::string>> fieldsFor (const juce::PluginDescription& d)
    {
        return { { "uid", juce::Uuid().toString().toStdString() }, { "type", "plugin" }, { "name", d.name.toStdString() },
                 { "maker", d.manufacturerName.toStdString() }, { "format", d.pluginFormatName.toStdString() },
                 { "desc", d.createXml()->toString (juce::XmlElement::TextFormat().singleLine().withoutHeader()).toStdString() } };
    }

    // La barra de la finestra d'un plugin: l'app diu on és cada plugin a l'escena (pel uid; l'ordre pot canviar)
    struct Host
    {
        std::function<int (const std::string& uid)> on;                     // 1 encès, 0 apagat, -1 ja no hi és
        std::function<void (const std::string& uid, bool)> setOn;
        std::function<double (const std::string& uid)> mix;                 // 0..100 %
        std::function<void (const std::string& uid, double)> setMix;
        std::function<juce::String (const std::string& uid)> where;         // "CH 1  ·  insert 2"
    };
    Host host;

    // generic: l'editor de JUCE (els controls en llista), no el del plugin (per a les captures)
    void openEditor (const std::string& uid, bool generic = false)
    {
        if (auto it = editors.find (uid); it != editors.end()) { it->second->toFront (true); return; }
        PluginInsert* p = find (uid);
        if (p == nullptr) return;
        auto* ed = generic ? nullptr : p->inst->createEditorIfNeeded();
        if (ed == nullptr) ed = new juce::GenericAudioProcessorEditor (*p->inst);
        editors[uid] = std::make_unique<EditorWindow> (p->inst->getName(), new EditorFrame (*this, uid, ed), ed->isResizable(),
                                                       [this, uid] { juce::MessageManager::callAsync ([this, uid] { editors.erase (uid); }); });
    }
    // el contingut d'una finestra oberta (la barra i l'editor; per a les captures)
    juce::Component* editorContent (const std::string& uid) { auto it = editors.find (uid); return it != editors.end() ? it->second->getContentComponent() : nullptr; }
    // la finestra (la compartida per la xarxa: PluginView.h)
    juce::DocumentWindow* editorWindow (const std::string& uid) { auto it = editors.find (uid); return it != editors.end() ? it->second.get() : nullptr; }
    void closeEditor (const std::string& uid) { editors.erase (uid); }
    // (un control que la mira per la xarxa l'ha fet més gran o més petita) el contingut, d'aquesta mida
    void setEditorSize (const std::string& uid, int w, int h)
    {
        auto* win = editorWindow (uid);
        if (win == nullptr || ! win->isResizable()) return;
        win->setContentComponentSize (std::max (EditorFrame::kMinW, w), std::max (EditorFrame::kBar + 120, h));
    }
    void closeEditors() { editors.clear(); }
    void forgetClosed() { closedStates.clear(); }               // (escena nova o oberta: ja no es pot desfer)
    // Un xou obert: s'obliden tots els plugins, i els del xou s'obren de nou amb l'estat del fitxer (si no, un uid que ja
    // era obert, p. ex. el mateix xou o dos de la mateixa plantilla, es quedaria amb l'estat d'abans). El pla d'ara
    // encara els té: sonen fins que hi ha el pla nou.
    void forgetAll() { editors.clear(); plugins.clear(); failed.clear(); notes.clear(); swapped.clear(); closedStates.clear(); }
    // Ja és obert, a la freqüència d'ara? (la pantalla de càrrega)
    bool isOpen (const std::string& uid) const { auto it = plugins.find (uid); return it != plugins.end() && it->second->rate == rate; }

private:
    static juce::String S (const std::string& s) { return juce::String::fromUTF8 (s.c_str()); }
    static juce::String U (const char* s) { return juce::String::fromUTF8 (s); }
    void changeListenerCallback (juce::ChangeBroadcaster*) override
    {
        if (auto xml = known.createXml()) settings.setValue ("knownPlugins", xml.get());
        settings.saveIfNeeded();
        ++listVersion;
    }

    // El contingut de la finestra: la barra (ON / OFF, MIX, on és) i, a sota, l'editor del plugin (que mana la mida,
    // si no és redimensionable; si ho és, el de la finestra)
    class EditorFrame : public juce::Component, private juce::Timer
    {
    public:
        static constexpr int kBar = 38, kMinW = 540;
        EditorFrame (PluginRack& r, std::string u, juce::AudioProcessorEditor* e) : rack (r), uid (std::move (u)), ed (e)
        {
            bar.setLookAndFeel (&rack.laf);
            on.setButtonText ("ON");
            on.setClickingTogglesState (true);
            on.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff9b7be0));
            on.setTooltip (U ("Encén o apaga el plugin (apagat: el so passa sec; el canvi es fon, sense clic)"));
            on.onClick = [this] { if (rack.host.setOn) rack.host.setOn (uid, on.getToggleState()); };
            caption.setText ("MIX", juce::dontSendNotification);
            caption.setFont (m32ui::font (11.0f, true));
            caption.setColour (juce::Label::textColourId, m32ui::dimText);
            caption.setJustificationType (juce::Justification::centredRight);
            mix.setSliderStyle (juce::Slider::LinearHorizontal);
            mix.setTextBoxStyle (juce::Slider::TextBoxRight, false, 52, 20);
            mix.setRange (0.0, 100.0, 1.0);
            mix.setTextValueSuffix (" %");
            mix.setDoubleClickReturnValue (true, 100.0);
            mix.setColour (juce::Slider::trackColourId, juce::Colour (0xff9b7be0));
            mix.setTooltip (U ("Sec / processat (0 %: sec, 100 %: tot processat). El sec va alineat amb el plugin (la seva latència)."
                               " Doble clic: 100 %"));
            mix.onValueChange = [this] { if (! updating && rack.host.setMix) rack.host.setMix (uid, mix.getValue()); };
            where.setFont (m32ui::font (12.0f));
            where.setColour (juce::Label::textColourId, m32ui::dimText);
            where.setMinimumHorizontalScale (0.7f);
            for (juce::Component* c : { (juce::Component*) &on, (juce::Component*) &caption, (juce::Component*) &mix, (juce::Component*) &where })
                bar.addAndMakeVisible (c);
            addAndMakeVisible (bar);
            addAndMakeVisible (*ed);
            refresh();
            fit();
            startTimerHz (10);
        }
        ~EditorFrame() override { stopTimer(); ed.reset(); bar.setLookAndFeel (nullptr); }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (m32ui::bg);
            g.setColour (m32ui::panel);
            g.fillRect (0, 0, getWidth(), kBar);
            g.setColour (m32ui::panelEdge);
            g.fillRect (0, kBar - 1, getWidth(), 1);
        }
        void resized() override
        {
            auto r = getLocalBounds();
            bar.setBounds (r.removeFromTop (kBar));
            auto b = bar.getLocalBounds().reduced (8, 6);
            on.setBounds (b.removeFromLeft (52));
            b.removeFromLeft (14);
            caption.setBounds (b.removeFromLeft (32));
            b.removeFromLeft (4);
            mix.setBounds (b.removeFromLeft (190));
            b.removeFromLeft (12);
            where.setBounds (b.withSizeKeepingCentre (b.getWidth(), 16));          // (una sola línia)
            const juce::ScopedValueSetter<bool> busy (laying, true);
            if (ed->isResizable()) ed->setBounds (r);
            else ed->setTopLeftPosition (std::max (0, (r.getWidth() - ed->getWidth()) / 2), kBar);
        }
        // l'editor ha canviat de mida tot sol (n'hi ha que ho fan en obrir-se o amb un botó de zoom)
        void childBoundsChanged (juce::Component* c) override { if (c == ed.get() && ! laying) fit(); }

    private:
        void fit()
        {
            const int w = std::max (kMinW, ed->getWidth()), h = ed->getHeight() + kBar;
            if (w != getWidth() || h != getHeight()) setSize (w, h); else resized();
        }
        void timerCallback() override { refresh(); }
        void refresh()
        {
            const int st = rack.host.on ? rack.host.on (uid) : -1;
            on.setEnabled (st >= 0);
            mix.setEnabled (st >= 0);
            on.setToggleState (st == 1, juce::dontSendNotification);
            on.setButtonText (st == 1 ? "ON" : "OFF");
            if (! mix.isMouseButtonDown() && rack.host.mix)
            {
                const juce::ScopedValueSetter<bool> u (updating, true);
                mix.setValue (rack.host.mix (uid), juce::dontSendNotification);
            }
            juce::String w = rack.host.where ? rack.host.where (uid) : juce::String();
            if (const auto* p = rack.find (uid); p != nullptr && p->rate > 0 && p->latency() > 0)
                w << U ("  ·  ") << juce::String (1000.0 * p->latency() / p->rate, 2) << " ms";
            if (w != where.getText()) where.setText (w, juce::dontSendNotification);
        }

        PluginRack& rack;
        std::string uid;
        std::unique_ptr<juce::AudioProcessorEditor> ed;
        juce::Component bar;
        juce::TextButton on;
        juce::Label caption, where;
        juce::Slider mix;
        bool updating = false, laying = false;
    };

    class EditorWindow : public juce::DocumentWindow
    {
    public:
        EditorWindow (const juce::String& name, EditorFrame* frame, bool resizable, std::function<void()> onClose)
            : juce::DocumentWindow (name, m32ui::bg, juce::DocumentWindow::closeButton), closed (std::move (onClose))
        {
            setUsingNativeTitleBar (true);
            setContentOwned (frame, true);
            setResizable (resizable, false);
            if (resizable) setResizeLimits (EditorFrame::kMinW, EditorFrame::kBar + 120, 8000, 8000);
            centreWithSize (getWidth(), getHeight());
            setVisible (true);
        }
        ~EditorWindow() override { clearContentComponent(); }
        void closeButtonPressed() override { if (closed) closed(); }
    private:
        std::function<void()> closed;
    };

    void noteLatency (const juce::String& ident, int samples)
    {
        if (ident.isEmpty()) return;
        auto& l = lats[ident];
        if (l.samples == samples && l.rate == rate) return;
        l = { samples, rate };
        juce::StringArray lines;
        for (const auto& [id, v] : lats) lines.add (id + "\t" + juce::String (v.samples) + "\t" + juce::String (v.rate));
        settings.setValue ("pluginLatency", lines.joinIntoString ("\n"));      // (es desa en sortir)
    }

    struct Lat { int samples = -1; double rate = 0.0; };
    std::map<juce::String, Lat> lats;
    juce::PropertiesFile& settings;
    double rate = 48000.0;
    std::map<std::string, std::shared_ptr<PluginInsert>> plugins;
    m32ui::LookAndFeel laf;                                      // (la barra de les finestres; abans que editors)
    std::map<std::string, std::unique_ptr<EditorWindow>> editors;
    std::map<std::string, juce::String> failed, notes;
    std::map<std::string, juce::PluginDescription> swapped;      // uid -> el format que s'ha obert de veritat
    std::map<std::string, juce::MemoryBlock> closedStates;       // l'últim estat dels que s'han tret (per desfer)
    std::set<std::string> alive;
};
