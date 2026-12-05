// MotorMain.cpp - Console Lab Mixer Motor: el motor del mesclador (el xou, el so, la targeta, els plugins, el MIDI i el
// timecode, la gravació, les escenes i el desfer), sense les pàgines. Els controls (l'app Console Lab Mixer) s'hi
// connecten per la xarxa local (MotorServer.h): n'hi pot haver diversos alhora, i si un es tanca o es penja, el so
// continua. La finestra del motor diu on és (l'adreça), el xou, la targeta, la CPU i els controls connectats, i obre
// les finestres que són del motor: les targetes de so i la cerca i la llista de plugins (les dels plugins dels inserts
// també s'obren aquí).
#include <juce_audio_utils/juce_audio_utils.h>
#include "MotorSession.h"
#include "MotorServer.h"
#include "MotorPanels.h"
#include "Natiu.h"
#include "PluginScan.h"
#include "PluginBrowser.h"                          // (latui: la latència en text)
#include "CpuMeter.h"
#include "WingLook.h"
#include "M32LookAndFeel.h"
#include "BinaryData.h"                             // (la icona: resources/icona.png)

namespace
{
using motor::Session;
using motor::U;
using motor::S;
using mixer::Kind;
using namespace wingui;

// El mesurador de CPU del motor: el que llegeix el servidor (la targeta), per no llegir-ho dues vegades
CpuSource statusCpu (motor::Server& sv)
{
    auto num = [&sv] (const char* k) { const auto* c = sv.status().child ("cpu"); return c != nullptr ? mixer::Model::num (c, k, 0.0) : 0.0; };
    CpuSource c;
    c.audio = [num] { return (float) num ("audio"); };
    c.worst = [num] { return (float) num ("buffer"); };
    c.talls = [num] { return (int) num ("talls"); };
    c.lastLost = [num] { return (int) num ("lastLost"); };
    c.maxLost = [num] { return (int) num ("maxLost"); };
    c.small = [num] { return (int) num ("small"); };
    c.timed = [&sv] { const auto* c2 = sv.status().child ("cpu"); return c2 != nullptr && mixer::Model::flag (c2, "timed"); };
    c.driver = [&sv] { const auto* c2 = sv.status().child ("cpu"); return c2 != nullptr && mixer::Model::flag (c2, "driver"); };
    c.xruns = [num] { return (int) num ("xruns"); };
    c.combined = [&sv] { const auto* c2 = sv.status().child ("cpu"); return c2 != nullptr && mixer::Model::flag (c2, "combined"); };
    c.clear = [] {};
    return c;
}

// L'app del control (al costat d'aquesta, o a Aplicacions; a Windows, l'.exe del costat)
juce::File controlApp()
{
    const juce::File me = juce::File::getSpecialLocation (juce::File::currentApplicationFile);
   #if JUCE_WINDOWS
    const juce::File f = me.getSiblingFile ("Console Lab Mixer.exe");
    return f.existsAsFile() ? f : juce::File();
   #else
    for (const auto& f : { me.getSiblingFile ("Console Lab Mixer.app"),
                           me.getParentDirectory().getParentDirectory().getChildFile ("ConsoleLabMixer_artefacts").getChildFile (me.getParentDirectory().getFileName()).getChildFile ("Console Lab Mixer.app"),
                           juce::File ("/Applications/Console Lab Mixer.app") })
        if (f.exists()) return f;
    return {};
   #endif
}

// ============================================================================================================
// La finestra del motor
// ============================================================================================================
class MotorView : public juce::Component, private juce::Timer
{
public:
    MotorView (Session& s, motor::Server& sv) : ses (s), server (sv), cpu (statusCpu (sv))
    {
        setLookAndFeel (&laf);
        for (auto* b : { &cardsBtn, &scanBtn, &listBtn, &controlBtn })
        {
            addAndMakeVisible (*b);
            b->setColour (juce::TextButton::buttonColourId, panel.brighter (0.08f));
        }
        cardsBtn.setButtonText (U ("Targetes de so..."));
        scanBtn.setButtonText (U ("Cerca plugins..."));
        listBtn.setButtonText (U ("Llista de plugins..."));
        controlBtn.setButtonText (U ("Obre el control"));
        controlBtn.setTooltip (U ("L'app Console Lab Mixer (la interfície), en aquest Mac"));
        cardsBtn.onClick = [this] { if (onPanel) onPanel ("audio"); };
        scanBtn.onClick = [this] { if (onPanel) onPanel ("plugins"); };
        listBtn.onClick = [this] { if (onPanel) onPanel ("pluginList"); };
        controlBtn.onClick = [] { if (auto f = controlApp(); f.exists()) f.startAsProcess(); };
        addAndMakeVisible (cpu);
        startTimerHz (4);
    }
    ~MotorView() override { stopTimer(); setLookAndFeel (nullptr); }
    std::function<void (const juce::String&)> onPanel;

    void paint (juce::Graphics& g) override
    {
        g.fillAll (bg);
        auto r = getLocalBounds().reduced (18, 14);
        auto line = [&] (const juce::String& label, const juce::String& value, juce::Colour c = text)
        {
            auto row = r.removeFromTop (22);
            g.setFont (font (11.0f, true)); g.setColour (dimText);
            g.drawText (label, row.removeFromLeft (120), juce::Justification::centredLeft);
            g.setFont (font (13.0f, false)); g.setColour (c);
            g.drawText (value, row, juce::Justification::centredLeft, true);
        };
        g.setFont (font (20.0f, true)); g.setColour (text);
        g.drawText (U ("Console Lab Mixer Motor"), r.removeFromTop (30), juce::Justification::centredLeft);
        r.removeFromTop (6);
        line (U ("ADREÇA"), server.listening() ? (ips.isEmpty() ? U ("només aquest ordinador") : ips) + U ("   ·   port ") + juce::String (server.port())
                                               : U ("no pot escoltar al port ") + juce::String (clink::kPort) + U (" (ja hi ha un motor obert?)"),
              server.listening() ? text : meterClip);
        line ("XOU", ses.sceneName() + (ses.hasUnsaved() ? U ("  (canvis sense desar)") : juce::String()));
        juce::String card = U ("sense targeta");
        if (auto* d = ses.dm.getCurrentAudioDevice())
            card = d->getName() + U ("   ·   ") + juce::String (d->getCurrentSampleRate() / 1000.0, 1) + U (" kHz   ·   buffer ") + juce::String (d->getCurrentBufferSizeSamples());
        line ("TARGETA", card);
        line (U ("LATÈNCIA"), juce::String (1000.0 * ses.engine.latency() / std::max (1.0, ses.engine.sampleRate()), 2) + U (" ms (plugins i compensació)"));
        r.removeFromTop (32);                                               // (el mesurador de CPU)
        if (ses.load.on)
            line ("CARREGANT", juce::String (std::min (ses.load.done + 1, ses.load.total)) + U (" de ") + juce::String (ses.load.total) + U ("   ·   ") + ses.load.what, wingAccent);
        r.removeFromTop (8);
        const auto cs = server.controls();
        g.setFont (font (11.0f, true)); g.setColour (dimText);
        g.drawText (U ("CONTROLS CONNECTATS (") + juce::String ((int) cs.size()) + ")", r.removeFromTop (20), juce::Justification::centredLeft);
        g.setFont (font (13.0f, false));
        if (cs.empty())
        {
            g.setColour (dimText);
            g.drawText (U ("Cap. Obre el Console Lab Mixer (aquí o en un altre Mac de la xarxa): troba el motor sol."), r.removeFromTop (20), juce::Justification::centredLeft, true);
        }
        for (const auto& c : cs)
        {
            g.setColour (text);
            g.drawText (c.name + U ("   ·   ") + c.ip, r.removeFromTop (20), juce::Justification::centredLeft, true);
        }
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (18, 14);
        cpu.setBounds (r.getX() + 120, r.getY() + 36 + 4 * 22 + 2, 260, 30);
        auto b = r.removeFromBottom (30);
        const int w = (b.getWidth() - 3 * 8) / 4;
        for (auto* x : { &cardsBtn, &scanBtn, &listBtn, &controlBtn }) { x->setBounds (b.removeFromLeft (w)); b.removeFromLeft (8); }
    }

private:
    void timerCallback() override
    {
        if (--ipsTicks <= 0) { ipsTicks = 8; ips = addresses(); }       // (cada 2 s: un cable que es connecta, el nom que canvia)
        repaint();
    }
    Session& ses;
    motor::Server& server;
    m32ui::LookAndFeel laf;
    CpuMeter cpu;
    juce::TextButton cardsBtn, scanBtn, listBtn, controlBtn;
    // On el troben els controls: el nom a la xarxa (mDNS: "Nom.local") i les IP
    static juce::String addresses()
    {
        juce::StringArray a = clink::ownAddresses();
        if (a.isEmpty()) return {};                                         // (sense xarxa: només aquest ordinador)
        if (const auto n = clink::networkName(); n.isNotEmpty()) a.insert (0, n);
        return a.joinIntoString (U ("   ·   "));
    }
    juce::String ips = addresses();
    int ipsTicks = 8;
};

} // namespace

class MotorApp : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override    { return "Console Lab Mixer Motor"; }
    const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
    // (les proves poden córrer amb el motor obert: no toquen la targeta ni desen res)
    bool moreThanOneInstanceAllowed() override
    {
        const auto p = getCommandLineParameters();
        return p.contains ("--plugin-selftest") || p.contains ("--scan-test") || p.contains ("--latency-info") || p.contains ("--multicard-test") || p.contains ("--talls-test") || p.contains ("--record-test") || p.contains ("--recon-test") || p.contains ("--automix-test") || p.contains ("--scene-test") || p.contains ("--check-open") || p.contains ("--render") || p.contains ("--params");
    }
    void anotherInstanceStarted (const juce::String&) override { showWindow(); }

    void initialise (const juce::String& cmd) override
    {
       #if JUCE_WINDOWS
        winAppStart();                                      // (amagat darrere del control, Windows el frenaria)
       #endif
        const auto args = juce::StringArray::fromTokens (cmd, true);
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
        // --recon-test: reconèixer què entra (Canal → Reconeix les entrades...): veu (la fa "say"), un charles i una
        // guitarra acústica (Apple Loops, si hi són) i un canal en silenci, pel motor i el classificador d'Apple
        if (args.contains ("--recon-test")) { setApplicationReturnValue (reconTest() ? 0 : 1); quit(); return; }
        // --automix-test: la mescla automàtica (el botó MESCLA AUTO), sense targeta: tres canals que sonen a volums diferents,
        // un en silenci i una veu que només sent la banda (per sota del llindar de la porta); els faders hi van a poc a poc
        // i sense passos de desfer; la veu que no canta no es toca; un fader mogut a mà s'hi queda; en mute, no es toca;
        // apagada, ja no s'escolta
        if (args.contains ("--automix-test")) { setApplicationReturnValue (autoMixTest() ? 0 : 1); quit(); return; }
        // --scene-test: les escenes amb el MIDI (Program Change, MSC, MTC) i l'LTC, com si arribessin (sense targeta ni
        // dispositius MIDI, i amb una configuració a part)
        if (args.contains ("--scene-test")) { setApplicationReturnValue (sceneTest() ? 0 : 1); quit(); return; }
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
        // --check-open [text] [quants]: obre els plugins de la llista de l'app (els que contenen el text) un per un, i diu
        // si s'obre el que diu el nom (Waves: vegeu PluginRack::createChecked). Els deixa oberts, com els inserts.
        if (const int co = args.indexOf ("--check-open"); co >= 0)
        {
            setApplicationReturnValue (checkOpen (args[co + 1].unquoted(), args[co + 2].getIntValue()) ? 0 : 1);
            quit(); return;
        }
        // --hidden: sense la finestra (el control l'ha engegat; es pot fer veure des del seu menú Motor)
        hidden = args.contains ("--hidden");

        ses = std::make_unique<Session>();
        server = std::make_unique<motor::Server> (*ses, juce::SystemStats::getComputerName());
        server->onPanel = [this] (const juce::String& p) { showPanel (p); };
        server->onQuit = [this] { systemRequestedQuit(); };
        window = std::make_unique<Window> (*ses, *server, [this] (const juce::String& p) { showPanel (p); });
        if (! hidden) showWindow();
        // (engegat amagat pel control: un clic a la icona del Dock, o obrir-lo des del Finder, fa veure la finestra)
        natiu::onReopen ([this] { showWindow(); });
        if (! server->listening())
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, U ("Console Lab Mixer Motor"),
                                                    U ("No es pot escoltar al port ") + juce::String (clink::kPort) + U (": potser ja hi ha un altre motor obert en aquest Mac."));
    }
    void shutdown() override
    {
        scanWindow = nullptr;
        listWindow = nullptr;
        cardsWindow = nullptr;
        window = nullptr;
        server = nullptr;
        ses = nullptr;
        testWin = nullptr;
        testRack = nullptr;
        testProps = nullptr;
    }
    void systemRequestedQuit() override { quit(); }

private:
    void showWindow()
    {
        if (window == nullptr) return;
        window->setVisible (true);
        window->toFront (true);
    }
    // Una finestra del motor (la demana un control o un botó): "window", "audio", "plugins", "pluginList"
    void showPanel (const juce::String& which)
    {
        if (ses == nullptr) return;
        if (which == "window") { showWindow(); return; }
        if (which == "audio")
        {
            if (cardsWindow != nullptr) { cardsWindow->toFront (true); return; }
            auto* sel = new motor::SoundCardPanel (*ses);
            sel->setSize (motor::SoundCardPanel::kWidth, sel->idealHeight());
            cardsWindow = std::make_unique<SimpleWindow> (U ("Targetes de so"), sel, [this] { juce::MessageManager::callAsync ([this] { cardsWindow = nullptr; }); });
            return;
        }
        if (which == "pluginList")
        {
            // La llista de plugins: "Options..." -> "Scan for new or updated..." per buscar-los
            if (listWindow != nullptr) { listWindow->toFront (true); return; }
            if (scanWindow != nullptr) { scanWindow->toFront (true); return; }      // (no dues cerques alhora)
            auto* list = new juce::PluginListComponent (ses->rack->formats, ses->rack->known, ses->rack->deadMansPedal(), ses->settings.get(), true);
            list->setSize (760, 520);
            listWindow = std::make_unique<SimpleWindow> ("Plugins", list, [this] { juce::MessageManager::callAsync ([this] { listWindow = nullptr; if (ses) ses->changed(); }); });
            return;
        }
        if (which == "plugins")
        {
            // La cerca pròpia: un fitxer cada vegada al fil de missatges (com el FxProbe), dient per on va (vegeu PluginScan.h)
            if (scanWindow != nullptr) { scanWindow->toFront (true); return; }
            listWindow = nullptr;
            scanWindow = std::make_unique<PluginScanWindow> (*ses->rack, [this] { if (ses) ses->changed(); },
                                                             [this] { juce::MessageManager::callAsync ([this] { scanWindow = nullptr; }); });
        }
    }

    class Window : public juce::DocumentWindow
    {
    public:
        Window (Session& s, motor::Server& sv, std::function<void (const juce::String&)> panel)
            : juce::DocumentWindow ("Console Lab Mixer Motor", bg, juce::DocumentWindow::closeButton | juce::DocumentWindow::minimiseButton), ses (s)
        {
            setUsingNativeTitleBar (true);
            auto* v = new MotorView (s, sv);
            v->onPanel = std::move (panel);
            v->setSize (620, 400);
            setContentOwned (v, true);
            setResizable (true, false);
            setResizeLimits (520, 340, 1200, 900);
            if (const auto st = ses.settings->getValue ("motorWindow"); st.isEmpty() || ! restoreWindowStateFromString (st)) centreWithSize (620, 400);
        }
        ~Window() override { ses.settings->setValue ("motorWindow", getWindowStateAsString()); }
        // (tancar-la només l'amaga: el motor continua; per tancar-lo, ⌘Q o el menú Motor del control)
        void closeButtonPressed() override { setVisible (false); }
    private:
        Session& ses;
    };
    class SimpleWindow : public juce::DocumentWindow
    {
    public:
        SimpleWindow (const juce::String& title, juce::Component* c, std::function<void()> onClose)
            : juce::DocumentWindow (title, m32ui::panel, juce::DocumentWindow::closeButton), closed (std::move (onClose))
        {
            setUsingNativeTitleBar (true);
            setContentOwned (c, true);
            setResizable (true, false);
            centreWithSize (getWidth(), getHeight());
            setVisible (true);
            toFront (true);
        }
        void closeButtonPressed() override { if (closed) closed(); }
    private:
        std::function<void()> closed;
    };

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

    bool autoMixTest()
    {
        int fails = 0;
        auto check = [&] (bool ok, const juce::String& what) { std::printf ("%s  %s\n", ok ? "ok   " : "FALLA", what.toRawUTF8()); if (! ok) ++fails; };
        Session s (true);
        s.model.newScene (5);
        std::vector<int> ch;
        for (int id : s.model.stripIds()) if (s.model.kind (id) == Kind::Channel) ch.push_back (id);
        const char* names[3] = { "VEU", "BOMBO", "GTR ACÚS" };
        for (int k = 0; k < 3; ++k) s.model.setText (ch[(size_t) k], "name", names[k]);
        s.model.setText (ch[4], "name", "VEU 2");
        s.model.setNum (ch[4], "gate/thr", -30);                           // (la porta, per sobre de la sang: -40 dBFS de pic)
        s.resetHistory();
        s.setAutoMix (true, 20.0, 3.0, 6.0, "");
        check (s.autoMixOn && s.engine.preRing (ch[0]) != nullptr && s.engine.preInRing (ch[4]) != nullptr && s.engine.listenRing (ch[0]) == nullptr
                   && s.engine.mixRing() != nullptr, U ("engegada: escolta els 5 canals abans del fader (i l'entrada) i el main"));
        // sinus: la veu (1 kHz) a -29 LUFS, el bombo (1 kHz, desfasat 90°) a -17 i la guitarra (1,25 kHz) a -28,6 (el canal
        // 4, res); la VEU 2 (800 Hz) només sent la banda, a -40 dBFS de pic. (Cada un, un so diferent: dins el main es
        // distingeixen; a la vida, la sang no és mai el mateix so que el canal d'on ve)
        float amp[5] = { 0.05f, 0.2f, 0.05f, 0.0f, 0.01f };
        const double hz[5] = { 1000.0, 1000.0, 1250.0, 1000.0, 800.0 }, ph[5] = { 0.0, 1.5707963267949, 0.0, 0.0, 0.0 };
        std::vector<float> in[5], o0 (256), o1 (256);
        for (auto& v : in) v.assign (256, 0.0f);
        const float* ins[5] = { in[0].data(), in[1].data(), in[2].data(), in[3].data(), in[4].data() };
        float* outs[2] = { o0.data(), o1.data() };
        int64_t pos = 0;
        double worst = 0.0;
        auto fdr = [&] (int k) { return s.model.getNum (ch[(size_t) k], "fdr", 0); };
        auto run = [&] (double secs)
        {
            for (size_t b = 0; b < (size_t) (secs * 48000) / 256; ++b, pos += 256)
            {
                for (int k = 0; k < 5; ++k)
                    for (size_t i = 0; i < 256; ++i) in[k][i] = amp[k] * (float) std::sin (2.0 * 3.14159265358979 * hz[k] * (double) (pos + (int64_t) i) / 48000.0 + ph[k]);
                s.engine.process (ins, 5, outs, 2, 256);
                if (b % 20 == 0)
                {
                    double before[5];
                    for (int k = 0; k < 5; ++k) before[k] = fdr (k);
                    s.pumpAutoMix();
                    s.publishIfChanged();                                           // (com el temporitzador: el motor sent els faders nous)
                    for (int k = 0; k < 5; ++k) worst = std::max (worst, std::abs (fdr (k) - before[k]));
                }
            }
        };
        run (60.0);
        const auto a0 = s.autoCh[ch[0]], a1 = s.autoCh[ch[1]], a2 = s.autoCh[ch[2]];
        auto show = [&] (int k) { const auto& a = s.autoCh[ch[(size_t) k]]; return juce::String::fromUTF8 (names[k]) + " " + juce::String (fdr (k), 2) + U (" (cap a ") + juce::String (a.want, 1) + U (", ") + juce::String (a.lufs, 1) + " LUFS)"; };
        check (a0.key == "vox" && a1.key == "kick" && a2.key == "agtr" && a0.state == 1 && s.autoCh[ch[3]].state == 0 && fdr (3) == 0.0,
               U ("l'instrument pel nom (veu, bombo, acústica) i el canal 4, que no sona, no es toca"));
        check (s.autoCh[ch[4]].key == "vox" && s.autoCh[ch[4]].state == 0 && fdr (4) == 0.0,
               U ("la VEU 2, que només sent la banda (-40 dBFS de pic, la porta a -30): no sona, i no es toca (") + juce::String (fdr (4), 2) + ")");
        check (near (a0.want, 6.0, 0.05) && near (a1.want, -6.0, 0.05) && near (a2.want, 0.3, 0.2) && near (a1.lufs, -17.0, 0.3),
               U ("on van: ") + show (0) + "  " + show (1) + "  " + show (2));
        check (near (a0.path, 0.0, 0.1) && near (a1.path, 0.0, 0.1) && near (a2.path, 0.0, 0.1),
               U ("dins el main, cada canal hi és amb el seu fader (el camí, directe: ") + juce::String (a0.path, 2) + ", " + juce::String (a1.path, 2) + ", "
                   + juce::String (a2.path, 2) + " dB)");
        check (fdr (0) > 2.0 && fdr (0) < 3.0 && fdr (1) < -2.0 && fdr (1) > -3.0 && worst <= 0.15 + 1e-9,
               U ("a poc a poc: en 60 s, la veu +") + juce::String (fdr (0), 2) + U (" i el bombo ") + juce::String (fdr (1), 2) + U (" (com a molt 1 dB cada 20 s: ")
                   + juce::String (worst, 2) + U (" dB per pas de 3 s)"));
        check (! s.canUndo(), U ("els seus moviments no fan passos de desfer"));
        // la veu, a mà a +1: s'hi queda; el bombo, en mute: no es toca
        s.model.setNum (ch[0], "fdr", 1.0);
        s.model.setFlag (ch[1], "mute", true);
        const double kick = fdr (1);
        run (15.0);
        check (fdr (0) == 1.0 && fdr (1) == kick && s.autoCh[ch[1]].state == 2,
               U ("la veu, moguda a mà a +1, s'hi queda (") + juce::String (fdr (0), 2) + U ("); el bombo en mute, també (") + juce::String (fdr (1), 2) + ")");
        // el retoc es guarda: si després la veu sona 3 dB més fort, la baixa 3 dB des d'on l'han deixada (a poc a poc)
        const double off = s.autoCh[ch[0]].offset;
        amp[0] *= 1.4125f;
        run (45.0);
        check (near (s.autoCh[ch[0]].want, -2.0, 0.3) && fdr (0) < 0.0 && near (s.autoCh[ch[0]].offset, off, 1e-9),
               U ("el retoc a mà (") + juce::String (off, 1) + U (" dB respecte del que volia) es guarda: la veu 3 dB més forta, cap a ")
                   + juce::String (s.autoCh[ch[0]].want, 1) + U (" (ara ") + juce::String (fdr (0), 2) + ")");
        // apagada: ja no s'escolta i els faders es queden
        const double v = fdr (0);
        s.setAutoMix (false, 20.0, 3.0, 6.0, "");
        run (3.0);
        check (! s.autoMixOn && s.engine.preRing (ch[0]) == nullptr && s.engine.mixRing() == nullptr && fdr (0) == v,
               U ("apagada: ja no s'escolta i els faders es queden"));

        // Com sona cada canal al main: la veu, directa; el bombo, tan fort com la veu però per un bus (BATERIA) a -6; el
        // CLICK, enlloc (no va al main). El bombo ha d'anar 4 dB per sota de la veu al main: puja 1 dB i la veu en baixa 1
        // (sense el main, el bombo hauria baixat). El CLICK no es toca
        Session t (true);
        t.model.newScene (4);
        std::vector<int> tc;
        for (int id : t.model.stripIds()) if (t.model.kind (id) == Kind::Channel) tc.push_back (id);
        const int main = t.firstMain(), bus = t.model.addStrip (Kind::Bus, true);
        t.model.setText (tc[0], "name", "VEU"); t.model.setText (tc[1], "name", "BOMBO"); t.model.setText (tc[2], "name", "CLICK");
        t.model.setText (bus, "name", "BATERIA");
        t.model.addSend (tc[1], bus); t.model.removeSend (tc[1], main); t.model.removeSend (tc[2], main);
        t.model.setNum (bus, "fdr", -6);
        t.resetHistory();
        t.setAutoMix (true, 20.0, 3.0, 6.0, "");
        float tamp[4] = { 0.05f, 0.05f, 0.05f, 0.0f };
        const double thz[4] = { 1000.0, 1000.0, 1250.0, 1000.0 }, tph[4] = { 0.0, 1.5707963267949, 0.0, 0.0 };
        std::vector<float> tin[4];
        for (auto& x : tin) x.assign (256, 0.0f);
        const float* tins[4] = { tin[0].data(), tin[1].data(), tin[2].data(), tin[3].data() };
        int64_t tpos = 0;
        auto tf = [&] (int k) { return t.model.getNum (tc[(size_t) k], "fdr", 0); };
        auto trun = [&] (double secs)
        {
            for (size_t b = 0; b < (size_t) (secs * 48000) / 256; ++b, tpos += 256)
            {
                for (int k = 0; k < 4; ++k)
                    for (size_t i = 0; i < 256; ++i) tin[k][i] = tamp[k] * (float) std::sin (2.0 * 3.14159265358979 * thz[k] * (double) (tpos + (int64_t) i) / 48000.0 + tph[k]);
                t.engine.process (tins, 4, outs, 2, 256);
                if (b % 20 == 0) { t.pumpAutoMix(); t.publishIfChanged(); }
            }
        };
        trun (60.0);
        const auto& tv = t.autoCh[tc[0]];
        const auto& tk = t.autoCh[tc[1]];
        const auto& tl = t.autoCh[tc[2]];
        check (near (tk.path, -6.0, 0.1) && near (tv.path, 0.0, 0.1) && near (tk.want, 1.0, 0.2) && near (tv.want, -1.0, 0.2) && tf (1) > 0.5 && tf (0) < -0.5,
               U ("el bombo, pel bus a -6 (el camí, ") + juce::String (tk.path, 2) + U (" dB): puja cap a ") + juce::String (tk.want, 1) + U (" (ara ")
                   + juce::String (tf (1), 2) + U ("), i la veu baixa cap a ") + juce::String (tv.want, 1) + U (": 4 dB per sota de la veu, al main"));
        check (tl.state == 3 && tf (2) == 0.0, U ("el CLICK, que no va al main (") + juce::String (tl.path, 0) + U (" dB): no es toca"));
        // algú abaixa el bus de la bateria 3 dB (vol menys bateria): el bombo no torna a pujar; el canvi és un retoc
        // (el retoc nou: 3 dB menys, més el que encara li faltava, dins el mig dB on ja no es mou)
        const double kick0 = tf (1), off0 = tk.offset, want0 = tk.want;
        t.model.setNum (bus, "fdr", -9);
        trun (30.0);
        check (near (tf (1), kick0, 0.01) && near (tk.path, -9.0, 0.1) && near (tk.offset, off0 + (kick0 - want0) - 3.0, 0.1) && tk.state == 1,
               U ("el bus de la bateria 3 dB avall: el bombo es queda on era (") + juce::String (tf (1), 2) + U ("; el camí, ") + juce::String (tk.path, 2)
                   + U (", i el retoc, ") + juce::String (tk.offset, 1) + ")");

        // La veu dins la banda: la VEU i quatre instruments (dues guitarres, un teclat i la caixa), tots entre 1,25 i 3 kHz,
        // al seu lloc de la taula: la suma de la banda tapa la veu (a 1-4 kHz, la veu a uns 0 dB de la resta). Amb el marge
        // a +3 (i 1 dB cada 5 s), passats els 30 s de la referència la banda baixa fins que la veu en té prou; la veu no es
        // mou. Quan la veu calla, la banda es queda; sense mirar-ho, la banda torna on era
        Session u (true);
        u.model.newScene (5);
        std::vector<int> uc;
        for (int id : u.model.stripIds()) if (u.model.kind (id) == Kind::Channel) uc.push_back (id);
        const char* un[5] = { "VEU", "GTR 1", "GTR 2", "TECLAT", "CAIXA" };
        for (int k = 0; k < 5; ++k) u.model.setText (uc[(size_t) k], "name", un[k]);
        u.resetHistory();
        u.setAutoMix (true, 5.0, 3.0, 6.0, "", 3.0);
        float uamp[5] = { 0.05f, 0.05f, 0.05f, 0.05f, 0.05f };
        const double uhz[5] = { 2000.0, 1500.0, 2500.0, 3000.0, 1250.0 };
        std::vector<float> uin[5];
        for (auto& x : uin) x.assign (256, 0.0f);
        const float* uins[5] = { uin[0].data(), uin[1].data(), uin[2].data(), uin[3].data(), uin[4].data() };
        int64_t upos = 0;
        auto uf = [&] (int k) { return u.model.getNum (uc[(size_t) k], "fdr", 0); };
        auto urun = [&] (double secs)
        {
            for (size_t b = 0; b < (size_t) (secs * 48000) / 256; ++b, upos += 256)
            {
                for (int k = 0; k < 5; ++k)
                    for (size_t i = 0; i < 256; ++i) uin[k][i] = uamp[k] * (float) std::sin (2.0 * 3.14159265358979 * uhz[k] * (double) (upos + (int64_t) i) / 48000.0);
                u.engine.process (uins, 5, outs, 2, 256);
                if (b % 20 == 0) { u.pumpAutoMix(); u.publishIfChanged(); }
            }
        };
        urun (29.0);
        const double voice0 = uf (0), gtr0 = uf (1), before = u.autoVoiceDb;
        check (u.autoDuck == 0.0 && before < 1.5, U ("mentre es pren la referència (30 s): la banda, al seu lloc de la taula, tapa la veu (la veu, ")
                                                     + juce::String (before, 1) + U (" dB per sobre a 1-4 kHz); encara no es toca"));
        urun (62.0);
        check (u.autoDuck <= -1.0 && u.autoVoiceDb >= 2.0 && u.autoVoiceDb <= 4.5 && near (uf (0), voice0, 0.5) && uf (1) < gtr0 - 0.8,
               U ("la banda baixa ") + juce::String (u.autoDuck, 1) + U (" dB (la guitarra, de ") + juce::String (gtr0, 1) + U (" a ") + juce::String (uf (1), 1)
                   + U (") i la veu queda ") + juce::String (u.autoVoiceDb, 1) + U (" dB per sobre (el marge, +3); la veu no es mou (")
                   + juce::String (voice0, 1) + U (" -> ") + juce::String (uf (0), 1) + ")");
        const double duck = u.autoDuck;
        uamp[0] = 0.0f;
        urun (20.0);
        check (u.autoDuck == duck, U ("la veu calla: la banda es queda com està (") + juce::String (u.autoDuck, 1) + " dB)");
        u.setAutoMix (true, 5.0, 3.0, 6.0, "");
        check (u.autoDuck == 0.0 && u.autoMixOn, U ("sense mirar la veu: la banda torna on era"));

        std::printf (fails == 0 ? "TOT CORRECTE\n" : "%d FALLADES\n", fails);
        return fails == 0;
    }
    static bool near (double a, double b, double tol) { return std::abs (a - b) <= tol; }

    bool reconTest()
    {
        int fails = 0;
        auto check = [&] (bool ok, const juce::String& what) { std::printf ("%s  %s\n", ok ? "ok   " : "FALLA", what.toRawUTF8()); if (! ok) ++fails; };
        if (! Escolta::available()) { std::printf ("(aquest Mac no té el classificador de sons: cal macOS 12 o més)\nTOT CORRECTE\n"); return true; }
        juce::AudioFormatManager fm; fm.registerBasicFormats();
        // un fitxer, mono, a 48 kHz (interpolació lineal) i repetit fins a secs segons
        auto load = [&] (const juce::File& f, double secs)
        {
            std::vector<float> v;
            std::unique_ptr<juce::AudioFormatReader> r (f.existsAsFile() ? fm.createReaderFor (f) : nullptr);
            if (r == nullptr || r->lengthInSamples <= 1) return v;
            juce::AudioBuffer<float> b ((int) r->numChannels, (int) r->lengthInSamples);
            r->read (&b, 0, (int) r->lengthInSamples, 0, true, true);
            const int n = b.getNumSamples();
            auto mono = [&] (int k) { float x = 0.0f; for (int c = 0; c < b.getNumChannels(); ++c) x += b.getSample (c, k % n); return x / (float) b.getNumChannels(); };
            const double step = r->sampleRate / 48000.0;
            for (size_t i = 0; i < (size_t) (secs * 48000); ++i)
            {
                const double pos = std::fmod ((double) i * step, (double) n);
                const int k = (int) pos;
                const float fr = (float) (pos - k);
                v.push_back (mono (k) + fr * (mono (k + 1) - mono (k)));
            }
            return v;
        };
        const auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("clmixer_recon_test.wav");
        juce::ChildProcess say;
        if (say.start (juce::StringArray { "/usr/bin/say", "-o", tmp.getFullPathName(), "--data-format=LEF32@48000",
                                           "Hello everybody, this is a microphone check. One, two, three, testing the vocal microphone for tonight's show." }))
            say.waitForProcessToFinish (30000);
        const juce::File loops ("/Library/Audio/Apple Loops/Apple");
        const double secs = 12.0;
        const std::vector<float> src[3] = { load (tmp, secs), load (loops.getChildFile ("20 Chromium Fray/Flow Hi Hat Topper 01.caf"), secs),
                                            load (loops.getChildFile ("15 Reggaeton Pop/Latin Pop Acoustic Guitar 09.caf"), secs) };
        tmp.deleteFile();
        // Quant canvien els pics dels moments forts, de l'entrada (in) a la sortida (out), bloc a bloc (0,25 s; els forts:
        // a menys de 12 dB del més fort de l'entrada): la mediana. És el que ha de fer el GAIN del compressor (que surtin
        // com entren); el 95è percentil de la sortida no ho diu bé: els cops ràpids que el compressor no agafa (una "t", una
        // "p", el primer de tots) hi sobresurten, i amb pocs segons depèn de quants n'hi caiguin
        auto peakChange = [] (const std::vector<float>& in, const std::vector<float>& out)
        {
            const size_t L = 12000;
            std::vector<double> lvl, d;
            for (size_t k = 0; k + L <= std::min (in.size(), out.size()); k += L)
            {
                double e = 0.0, pi = 0.0, po = 0.0;
                for (size_t i = k; i < k + L; ++i) { e += (double) in[i] * in[i]; pi = std::max (pi, (double) std::abs (in[i])); po = std::max (po, (double) std::abs (out[i])); }
                lvl.push_back (10.0 * std::log10 (e / (double) L + 1e-20));
                d.push_back (pi > 0.0 && po > 0.0 ? 20.0 * std::log10 (po / pi) : 0.0);
            }
            const double top = lvl.empty() ? 0.0 : *std::max_element (lvl.begin(), lvl.end());
            std::vector<double> v;
            for (size_t k = 0; k < lvl.size(); ++k) if (lvl[k] >= std::max (-60.0, top - 12.0)) v.push_back (d[k]);
            if (v.empty()) return 0.0;
            std::nth_element (v.begin(), v.begin() + (long) (v.size() / 2), v.end());
            return v[v.size() / 2];
        };
        check (! src[0].empty(), U ("la veu (say)"));
        if (src[1].empty() || src[2].empty()) std::printf ("(sense els Apple Loops: només la veu i el silenci)\n");
        {
            Session s (true);
            s.model.newScene (4);
            std::vector<int> ch;
            for (int id : s.model.stripIds()) if (s.model.kind (id) == Kind::Channel) ch.push_back (id);
            s.startListening();
            check (s.listening && s.engine.listenRing (ch[0]) != nullptr && s.engine.listenRing (ch[3]) != nullptr, U ("escolta els 4 canals"));
            std::vector<float> in[4], o0 (256), o1 (256);
            for (auto& v : in) v.assign (256, 0.0f);
            const float* ins[4] = { in[0].data(), in[1].data(), in[2].data(), in[3].data() };
            float* outs[2] = { o0.data(), o1.data() };
            for (size_t b = 0; b < (size_t) (secs * 48000) / 256; ++b)
            {
                for (int k = 0; k < 3; ++k)
                    for (size_t i = 0; i < 256; ++i) in[k][i] = b * 256 + i < src[k].size() ? src[k][b * 256 + i] : 0.0f;
                s.engine.process (ins, 4, outs, 2, 256);
                if (b % 20 == 0) s.pumpListen (false);
            }
            s.stopListening();
            check (! s.listening && s.engine.listenRing (ch[0]) == nullptr, U ("para (els anells se'n van)"));
            s.finishListening();
            auto what = [&] (int id) { for (const auto& r : s.heard) if (r.id == id) return r; return Escolta::Result(); };
            auto show = [&] (int id) { const auto r = what (id); const auto* x = mixer::recon::source (r.guess.key);
                                       return (x != nullptr ? U (x->label) : U ("(res)")) + " " + juce::String ((int) std::lround (r.guess.conf * 100)) + U (" %, ")
                                              + juce::String (r.secs, 1) + " s"; };
            check (what (ch[0]).guess.key == "speech" || what (ch[0]).guess.key == "vox", U ("canal 1, la veu: ") + show (ch[0]));
            if (! src[1].empty()) check (what (ch[1]).guess.key == "hihat", U ("canal 2, el charles: ") + show (ch[1]));
            if (! src[2].empty()) check (what (ch[2]).guess.key == "agtr" || what (ch[2]).guess.key == "gtr", U ("canal 3, la guitarra acústica: ") + show (ch[2]));
            check (what (ch[3]).guess.key.empty() && what (ch[3]).secs <= 0.0f, U ("canal 4, en silenci: no sona"));
            // l'instrument triat a mà (el desplegable): el canal en silenci, un bombo; la veu, un cor (amb el COMP del cor);
            // "": torna al que se sent
            s.fixInstrument (ch[3], "kick"); s.fixInstrument (ch[0], "choir");
            check (what (ch[3]).guess.key == "kick" && what (ch[3]).guess.why == "triat" && what (ch[0]).guess.key == "choir" && what (ch[0]).comp.ok,
                   U ("triat a mà: el canal 4 és un bombo (encara que no soni) i el 1, un cor"));
            s.fixInstrument (ch[3], {}); s.fixInstrument (ch[0], {});
            check (what (ch[3]).guess.key.empty() && (what (ch[0]).guess.key == "speech" || what (ch[0]).guess.key == "vox"),
                   U ("Com ho sent: tornen a ser el que se sent"));
            // el nom del canal mana (ja s'ha buscat): el canal de la veu, anomenat BOMBO, és un bombo (why "nom", amb el LO
            // CUT del bombo), encara que s'hi senti la veu (sense); "?", com se sent; i amb un nom que no diu res, el que se sent
            {
                auto isVoice = [] (const std::string& k) { return k == "speech" || k == "vox"; };
                s.model.setText (ch[0], "name", "BOMBO");
                s.refreshNames();
                const auto a = what (ch[0]);
                const bool named = a.guess.key == "kick" && a.guess.why == "nom" && isVoice (a.sense.key) && (int) a.lc == mixer::recon::lcFor ("kick", "")
                                   && s.instrumentKey (ch[0]) == "kick";
                s.fixInstrument (ch[0], "?");
                const auto b = what (ch[0]);
                s.fixInstrument (ch[0], {});
                const bool back = what (ch[0]).guess.why == "nom";
                s.model.setText (ch[0], "name", "CH 1");
                s.refreshNames();
                check (named && isVoice (b.guess.key) && b.guess.why != "nom" && back && isVoice (what (ch[0]).guess.key) && what (ch[0]).guess.why != "nom",
                       U ("el nom del canal mana: BOMBO és un bombo (") + S (a.guess.key) + ", " + S (a.guess.why) + U ("; s'hi sent ") + S (a.sense.key)
                           + U (") i no canvia; Com ho sent (\"?\"): ") + S (b.guess.key) + U ("; CH 1: el que se sent (") + S (what (ch[0]).guess.key) + ")");
            }
            // l'estil de l'EQ (el perfil del control): el LO CUT i l'EQ de partida, els seus (la guitarra acústica del pop, a 110 Hz)
            {
                const auto before = what (ch[2]).eq.size();
                s.setEqStyle ("Pop");
                bool same = true;
                juce::String t;
                for (int k = 0; k < 3; ++k)
                {
                    const auto r = what (ch[(size_t) k]);
                    same &= (int) r.lc == mixer::recon::lcFor (r.guess.key, "Pop");
                    t << "  " << S (r.guess.key) << " " << juce::String ((int) r.lc) << " Hz";
                }
                check (same && (what (ch[2]).guess.key != "agtr" || ((int) what (ch[2]).lc == 140 && ! what (ch[2]).eq.empty())),
                       U ("l'estil Pop: el LO CUT de partida, el seu (la guitarra acústica, 110 Hz, un terç d'octava amunt: 140):") + t + U (" (abans, ") + juce::String ((int) before) + U (" bandes a la guitarra; ara ")
                           + juce::String ((int) what (ch[2]).eq.size()) + ")");
                s.setEqStyle ({});
            }
            // el nom, el color i el LO CUT que se'n proposen (el que aplica la finestra del control)
            const auto* v = mixer::recon::source (what (ch[0]).guess.key);
            check (v != nullptr && std::string (v->name) == "VEU" && mixer::recon::familyColour (v->fam) == std::string ("4FB3E8") && mixer::recon::lcFor (v->key) == 125,
                   U ("la proposta per a la veu: VEU, cel, LO CUT 125 Hz"));
            // l'EQ de partida de cada canal reconegut: alguna banda, cap de més de 8 dB (6 de les receptes, per kEqBite), per
            // sobre del LO CUT
            for (int k = 0; k < 3; ++k)
            {
                const auto r = what (ch[(size_t) k]);
                const auto* x = mixer::recon::source (r.guess.key);
                if (x == nullptr) continue;
                bool ok = ! r.eq.empty();
                juce::String t;
                for (const auto& b : r.eq)
                {
                    ok &= std::abs (b.g) <= 8.0 && b.f > r.lc;
                    t << "  " << juce::String (juce::roundToInt (b.f)) << " Hz " << (b.g > 0 ? "+" : "") << juce::String (b.g, 1);
                }
                check (ok, U ("EQ de partida, ") + U (x->label) + ":" + t);
            }
            // El TRIM i el COMP de partida, de debò: s'apliquen (com APLICA: LO CUT, EQ, TRIM, COMP i el seu GAIN) i el
            // mateix so torna a passar pel motor. L'entrada del canal (després del TRIM, a les sortides 4-6) ha de tenir els
            // pics al NIVELL (-12 dBFS), i la sortida del compressor (PRE fader, a les sortides 1-3), els mateixos pics.
            constexpr float target = -12.0f;
            auto& m = s.model;
            for (int k = 0; k < 3; ++k)
            {
                const auto r = what (ch[(size_t) k]);
                const auto* x = mixer::recon::source (r.guess.key);
                const int id = ch[(size_t) k];
                m.setOut (k, id, mixer::TapPre, 0);
                m.setOut (k + 3, id, mixer::TapInput, 0);
                if (x == nullptr || ! r.comp.ok) continue;
                const auto a = mixer::recon::compApply (r.comp, target, (float) m.getNum (id, "trim", 0));
                m.setFlagAlone (id, "lc/on", true); m.setNumAlone (id, "lc/f", r.lc);
                for (const auto& b : r.eq) m.addEqBand (id, b.shape, b.f, b.g, b.q, b.slope);
                m.setFlagAlone (id, "eq/on", true);
                m.setNumAlone (id, "trim", a.trim);
                m.dynModelOne (id, "dyn", "COMP");
                m.setNumAlone (id, "dyn/thr", a.thr); m.setNumAlone (id, "dyn/ratio", r.comp.ratio); m.setNumAlone (id, "dyn/knee", r.comp.knee);
                m.setNumAlone (id, "dyn/att", r.comp.att); m.setNumAlone (id, "dyn/rel", r.comp.rel); m.setNumAlone (id, "dyn/gain", a.gain);
                m.setTextAlone (id, "dyn/det", "RMS"); m.setFlagAlone (id, "dyn/auto", false); m.setFlagAlone (id, "dyn/on", true);
            }
            s.publishNow();
            std::vector<float> out[6];
            for (auto& v : out) v.assign (256, 0.0f);
            float* outs6[6] = { out[0].data(), out[1].data(), out[2].data(), out[3].data(), out[4].data(), out[5].data() };
            mixer::recon::Listener after[6];
            std::vector<float> heardOut[6];
            for (size_t b = 0; b < (size_t) (secs * 48000) / 256; ++b)
            {
                for (int k = 0; k < 3; ++k)
                    for (size_t i = 0; i < 256; ++i) in[k][i] = b * 256 + i < src[k].size() ? src[k][b * 256 + i] : 0.0f;
                s.engine.process (ins, 4, outs6, 6, 256);
                for (int k = 0; k < 6; ++k) { after[k].audio (out[k].data(), 256, 48000.0); heardOut[k].insert (heardOut[k].end(), out[k].begin(), out[k].end()); }
            }
            for (int k = 0; k < 3; ++k)
            {
                const auto r = what (ch[(size_t) k]);
                const auto* x = mixer::recon::source (r.guess.key);
                if (x == nullptr || ! r.comp.ok) continue;
                const auto a = mixer::recon::compApply (r.comp, target, 0.0f);
                // (la finestra calcula el COMP amb l'estimació de l'EQ, filterChange: ±1,5 dB; l'AUTOAJUST, més avall, amb el so
                // filtrat de debò: ±1 dB)
                const double pin = after[k + 3].peakLevel(), pout = pin + peakChange (heardOut[k + 3], heardOut[k]);
                check (std::abs (pin - target) <= 1.0 && std::abs (pout - pin) <= 1.5,
                       U (x->label) + U (": pics a ") + juce::String (r.comp.peak, 1) + U (", TRIM ") + juce::String (a.trim, 1) + U (" -> entren a ")
                           + juce::String (pin, 1) + U (" (NIVELL ") + juce::String (target, 0) + U ("); COMP ") + juce::String (a.thr, 1) + U (" dB ")
                           + juce::String (r.comp.ratio, 1) + U (":1, en treu ") + juce::String (r.comp.gr, 1) + U (" dB, GAIN ") + juce::String (a.gain, 1)
                           + U (" -> surten a ") + juce::String (pout, 1));
            }
            // La mescla (Processa els canals: els faders): el volum que se sent de cada instrument a la sortida de la tira
            // (l'RMS ponderat K dels moments forts de l'entrada) més el seu fader, respecte del que li toca (mixTarget): tots
            // a la mateixa distància (±1,5 dB)
            {
                auto kLoud = [] (const std::vector<float>& in, const std::vector<float>& out)
                {
                    // la ponderació K (BS.1770, 48 kHz): la prestatgeria i el passa-alts
                    static const double c[2][5] = { { 1.53512485958697, -2.69169618940638, 1.19839281085285, -1.69065929318241, 0.73248077421585 },
                                                     { 1.0, -2.0, 1.0, -1.99004745483398, 0.99007225036621 } };
                    double z[2][2] = {};
                    std::vector<double> y (out.size());
                    for (size_t i = 0; i < out.size(); ++i)
                    {
                        double v = out[i];
                        for (int k = 0; k < 2; ++k)
                        {
                            const double o = c[k][0] * v + z[k][0];
                            z[k][0] = c[k][1] * v - c[k][3] * o + z[k][1];
                            z[k][1] = c[k][2] * v - c[k][4] * o;
                            v = o;
                        }
                        y[i] = v;
                    }
                    const size_t L = 12000;
                    std::vector<double> lvl, e;
                    for (size_t k = 0; k + L <= std::min (in.size(), y.size()); k += L)
                    {
                        double a = 0.0, b = 0.0;
                        for (size_t i = k; i < k + L; ++i) { a += (double) in[i] * in[i]; b += y[i] * y[i]; }
                        lvl.push_back (10.0 * std::log10 (a / (double) L + 1e-20)); e.push_back (b / (double) L);
                    }
                    const double top = lvl.empty() ? 0.0 : *std::max_element (lvl.begin(), lvl.end());
                    double sum = 0.0; int n = 0;
                    for (size_t k = 0; k < lvl.size(); ++k) if (lvl[k] >= std::max (-60.0, top - 12.0)) { sum += e[k]; ++n; }
                    return n > 0 ? 10.0 * std::log10 (sum / n) : -120.0;
                };
                std::vector<std::pair<double, double>> lt;
                std::vector<int> who;
                for (int k = 0; k < 3; ++k)
                {
                    const auto r = what (ch[(size_t) k]);
                    if (mixer::recon::source (r.guess.key) == nullptr || ! r.comp.ok) continue;
                    // (el TRIM ja hi és: compApply amb el d'ara, 0, i el que s'hi ha posat)
                    const auto a = mixer::recon::compApply (r.comp, target, 0.0f);
                    lt.push_back ({ mixer::recon::mixLevel (r.comp, r.kw, a.trimAdd, true, true), mixer::recon::mixTarget (r.guess.key) });
                    who.push_back (k);
                }
                const auto f = mixer::recon::mixFaders (lt);
                juce::String t;
                double lo = 1e9, hi = -1e9;
                for (size_t j = 0; j < who.size(); ++j)
                {
                    const int k = who[j];
                    const double heardDb = kLoud (heardOut[k + 3], heardOut[k]), d = heardDb + f[j] - lt[j].second;
                    lo = std::min (lo, d); hi = std::max (hi, d);
                    t << U (mixer::recon::source (what (ch[(size_t) k]).guess.key)->label) << U (": fader ") << juce::String (f[j], 1) << U (", se sent a ")
                      << juce::String (heardDb + f[j], 1) << U (" (li toca ") << juce::String (lt[j].second, 0) << U (", previst ") << juce::String (lt[j].first + f[j], 1) << ")  ";
                }
                check (who.size() >= 2 && hi - lo <= 3.0, U ("la mescla: ") + t + U ("· desviació ") + juce::String (hi - lo, 1) + " dB");
            }
        }
        // L'AUTOAJUST DEL CANAL (pàgina CANAL) d'un canal amb la veu. Primer el TRIM (6 s), i amb el TRIM nou torna a
        // escoltar; després el GATE, el LO CUT (el de la veu), l'EQ i el COMP, per ordre. Al final, els pics de l'entrada al
        // NIVELL, i del compressor iguals.
        {
            Session s (true);
            s.model.newScene (1);
            int ch = -1;
            for (int id : s.model.stripIds()) if (s.model.kind (id) == Kind::Channel) ch = id;
            using S = Session;
            s.autoAdjust (ch, S::AutoAll, -12.0f);
            check (s.listenActive() && s.engine.listenRing (ch) != nullptr && s.autos.count (ch) == 1, U ("AUTO: escolta el canal"));
            s.model.setOut (0, ch, mixer::TapPre, 0);
            s.model.setOut (1, ch, mixer::TapInput, 0);
            s.publishNow();
            std::vector<float> in1 (256), o0 (256), o1 (256);
            const float* ins1[1] = { in1.data() };
            float* outs2[2] = { o0.data(), o1.data() };
            double trimAt = -1.0, trimEnd = -1.0, lastTrim = 0.0;
            int trimSteps = 0;
            juce::StringArray order;                                      // (els mòduls que s'hi van posant, per ordre)
            size_t pos = 0;
            for (int b = 0; b < 48000 * 40 / 256 && ! (s.autos.empty() && s.glides.empty()); ++b)
            {
                for (size_t i = 0; i < 256; ++i, ++pos) in1[i] = src[0][pos % src[0].size()];
                s.engine.process (ins1, 1, outs2, 2, 256);
                if (b % 6 == 0 && s.stepGlides (1000.0 * (double) pos / 48000.0)) s.publishNow();   // (com el temporitzador: ~30 per segon)
                if (b % 20 == 0) s.pumpListen (false);
                if (const double t = s.model.getNum (ch, "trim", 0); std::abs (t - lastTrim) > 1e-9)
                {
                    if (trimAt < 0.0) trimAt = (double) pos / 48000.0;
                    trimEnd = (double) pos / 48000.0;
                    lastTrim = t; ++trimSteps;
                }
                if (auto g = s.glides.find (ch); g != s.glides.end())
                    if (const auto p = juce::String (g->second.path()).upToFirstOccurrenceOf ("/", false, false); p.isNotEmpty() && order[order.size() - 1] != p) order.add (p);
            }
            const double doneAt = (double) pos / 48000.0;
            auto& m = s.model;
            check (s.autos.empty() && trimAt >= S::kAutoSecs && doneAt >= trimAt + S::kAutoSecs,
                   U ("el TRIM als ") + juce::String (trimAt, 1) + U (" s i la resta als ") + juce::String (doneAt, 1) + U (" s (amb el TRIM nou, ") + juce::String (S::kAutoSecs, 0) + U (" s més)"));
            check (trimSteps >= 10 && trimEnd - trimAt >= 0.5 && order.joinIntoString (" ") == "trim gate lc eq dyn",
                   U ("s'hi posa a poc a poc: el TRIM, en ") + juce::String (trimSteps) + U (" passos (") + juce::String (trimEnd - trimAt, 2)
                       + U (" s); els mòduls, per ordre: ") + order.joinIntoString (", "));
            std::string heardKey;
            for (const auto& r : s.heard) if (r.id == ch) heardKey = r.guess.key;
            check (m.getFlag (ch, "gate/on") && m.getText (ch, "gate/mdl") == "GATE" && m.getFlag (ch, "eq/on") && m.eqBandCount (ch) > 0
                       && m.getFlag (ch, "dyn/on") && m.getText (ch, "dyn/mdl") == "COMP" && m.getFlag (ch, "lc/on")
                       && mixer::recon::lcFor (heardKey) > 0 && std::abs (m.getNum (ch, "lc/f", 0) - mixer::recon::lcFor (heardKey)) < 0.5,
                   U ("GATE, LO CUT, EQ i COMP posats: ") + s.autoMsg[ch]);
            // tornar a fer sonar la veu amb tot això: els pics, a l'entrada al NIVELL i a la sortida del compressor iguals (els
            // de cada moment fort: peakChange)
            mixer::recon::Listener aIn;
            std::vector<float> hIn, hOut;
            for (size_t b = 0; b < (size_t) (secs * 48000) / 256; ++b)
            {
                for (size_t i = 0; i < 256; ++i) in1[i] = src[0][(b * 256 + i) % src[0].size()];
                s.engine.process (ins1, 1, outs2, 2, 256);
                aIn.audio (o1.data(), 256, 48000.0);
                hIn.insert (hIn.end(), o1.begin(), o1.end()); hOut.insert (hOut.end(), o0.begin(), o0.end());
            }
            const double pin = aIn.peakLevel(), pout = pin + peakChange (hIn, hOut);
            check (std::abs (pin - -12.0) <= 1.0 && std::abs (pout - pin) <= 1.0,
                   U ("després dels AUTO: TRIM ") + juce::String (m.getNum (ch, "trim", 0), 1) + U (", els pics entren a ") + juce::String (pin, 1)
                       + U (" (NIVELL -12) i en surten a ") + juce::String (pout, 1));
            // cancel·lar: tornar a prémer abans que acabi
            s.autoAdjust (ch, S::AutoGate, -12.0f);
            s.autoAdjust (ch, S::AutoGate, -12.0f);
            check (s.autos.empty() && ! s.listenActive(), U ("tornar-lo a prémer el cancel·la (i el canal ja no s'escolta)"));
            // mentre s'hi posa, tornar-lo a prémer l'acaba ja (tot al seu valor); i si algú toca el que es mou, mana ell
            m.setNumAlone (ch, "dyn/thr", 0.0); m.setNumAlone (ch, "dyn/gain", 0.0);
            s.autoAdjust (ch, S::AutoComp, -12.0f);
            for (int b = 0; b < 48000 * 20 / 256 && s.glides.empty(); ++b)
            {
                for (size_t i = 0; i < 256; ++i, ++pos) in1[i] = src[0][pos % src[0].size()];
                s.engine.process (ins1, 1, outs2, 2, 256);
                if (b % 20 == 0) s.pumpListen (false);
            }
            std::vector<std::pair<std::string, double>> want;
            if (s.glides.count (ch) != 0) for (const auto& st : s.glides[ch].steps) for (const auto& t : st.to) want.push_back (t);
            const double t0 = 1000.0 * (double) pos / 48000.0;
            s.stepGlides (t0);
            s.stepGlides (t0 + 0.5 * S::kGlideMs);                       // (el llindar, a mig camí)
            const bool moving = s.glides.count (ch) != 0 && s.glides[ch].path() == "dyn/thr";
            m.setNumAlone (ch, "dyn/thr", -3.0);                          // (algú el toca)
            s.autoAdjust (ch, S::AutoComp, -12.0f);                       // (i el botó: acaba ja)
            bool atTarget = ! want.empty();
            for (const auto& [p, v] : want) if (p != "dyn/thr") atTarget &= std::abs (m.getNum (ch, p, -999) - v) < 1e-6;
            check (moving && s.glides.empty() && atTarget && std::abs (m.getNum (ch, "dyn/thr", 0) - -3.0) < 1e-9,
                   U ("prémer-lo mentre s'hi posa l'acaba ja (") + juce::String ((int) want.size()) + U (" paràmetres al seu valor); el llindar, que l'han tocat, es queda a -3"));
        }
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
            // s'ordenen per l'hora: la 1.1 passa a 01:00:03:00 (darrere de la 1.2); l'actual la segueix
            s.recallCue (0, 0);
            sc::setTc (m, 0, 0, "01:00:03:00");
            check (s.sortCues() && sc::subName (m, 0, 1) == "Part 1" && s.cueSong == 0 && s.cueSub == 1 && ! s.sortCues(),
                   U ("per l'hora: la part passa darrere i l'actual la segueix"));
            sc::setTc (m, 0, 1, "01:00:00:00");
            s.sortCues();
            // es desa i s'obre amb el xou
            const auto f2 = juce::File::createTempFile ("clmix");
            s.captureStates();
            f2.replaceWithText (S (s.model.save()), false, false, "\n");
            Session t (true, cfg);
            check (t.openText (f2.loadFileAsString().toStdString(), f2.getFullPathName()).isEmpty() && sc::count (t.model) == 2 && sc::tcText (t.model, 0, 1) == "01:00:02:00" && t.cueSong < 0, "el xou desat porta les escenes");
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
                s.captureStates();
                const bool saved = f.replaceWithText (S (s.model.save()), false, false, "\n");
                par->setValueNotifyingHost (0.1f);
                int plugins = 0;
                for (int id : m.stripIds()) plugins += (int) m.pluginPaths (id).size();
                const bool opened = s.openText (f.loadFileAsString().toStdString(), f.getFullPathName()).isEmpty();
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


    bool hidden = false;
    std::unique_ptr<Session> ses;
    std::unique_ptr<motor::Server> server;
    std::unique_ptr<Window> window;
    std::unique_ptr<SimpleWindow> cardsWindow, listWindow;
    std::unique_ptr<PluginScanWindow> scanWindow;
};

START_JUCE_APPLICATION (MotorApp)
