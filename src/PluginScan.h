// PluginScan.h - La cerca de plugins (Motor → Cerca plugins...: la finestra del motor), dient per on va.
//
// Es fa al fil de missatges, un fitxer cada vegada (com al FxProbe de M32Emu): els plugins de Waves (les WaveShell en
// VST3) es pengen si s'obren des d'un altre fil. Entre fitxer i fitxer la finestra respon (Atura, el registre); mentre
// n'obre un, es queda quieta (un paquet gran pot trigar uns minuts). El so continua: va pel seu fil.
//
// Per cada fitxer o plugin: el nom i el format (abans d'obrir-lo) i, quan l'acaba, el que hi ha trobat i quant ha
// trigat (una WaveShell en porta centenars). Els que es van penjar l'última vegada queden apartats (el "dead man's
// pedal" de JUCE) i es poden tornar a provar.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginRack.h"
#include "WingLook.h"

class PluginScanView : public juce::Component, private juce::Timer
{
public:
    PluginScanView (PluginRack& r, std::function<void()> finished) : rack (r), onFinished (std::move (finished))
    {
        for (auto* f : rack.formats.getFormats())
        {
            if (! f->canScanForPlugins()) continue;
            auto b = std::make_unique<juce::ToggleButton> (f->getName() == "AudioUnit" ? juce::String ("AU") : f->getName());
            b->setToggleState (true, juce::dontSendNotification);
            addAndMakeVisible (*b);
            formatBtns.push_back ({ f, std::move (b) });
        }
        retryBtn.setButtonText (juce::String::fromUTF8 ("Torna a provar els que es van penjar"));
        retryBtn.setToggleState (false, juce::dontSendNotification);
        addAndMakeVisible (retryBtn);
        startBtn.onClick = [this] { if (scanning) stop(); else start(); };
        addAndMakeVisible (startBtn);
        addAndMakeVisible (bar);
        current.setFont (wingui::font (13.0f, true));
        current.setColour (juce::Label::textColourId, wingui::text);
        addAndMakeVisible (current);
        note.setFont (wingui::font (11.0f));
        note.setColour (juce::Label::textColourId, wingui::dimText);
        addAndMakeVisible (note);
        log.setMultiLine (true);
        log.setReadOnly (true);
        log.setScrollbarsShown (true);
        log.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 12.0f, juce::Font::plain));
        addAndMakeVisible (log);
        const auto bl = rack.known.getBlacklistedFiles();
        idleText();
        // el que mirava quan es va penjar l'última cerca (la propera l'apartarà, si no es torna a provar)
        juce::StringArray hung;
        rack.deadMansPedal().readLines (hung);
        hung.removeEmptyStrings();
        for (const auto& f : hung)
            add (juce::String::fromUTF8 ("⚠ L'última cerca es va quedar penjada (o va petar) a: ") + shortName (f)
                 + juce::String::fromUTF8 (". Ara quedarà apartat; marca \"Torna a provar...\" per mirar-lo igualment."));
        if (! bl.isEmpty())
        {
            add (juce::String::fromUTF8 ("Apartats (es van penjar o no es van poder obrir): ") + juce::String (bl.size()));
            for (const auto& f : bl) add (juce::String::fromUTF8 ("   ✗ ") + shortName (f));
        }
    }
    ~PluginScanView() override { stopTimer(); scanner.reset(); }
    bool busy() const { return scanning; }
    // Atura la cerca (si és a mig fitxer, quan l'acabi)
    void stop()
    {
        if (! scanning) return;
        stopping = true;
        if (! inStep) finish (juce::String::fromUTF8 ("Aturada."));
    }

    // (proves, --scan-test) Comença sola, només amb aquests formats ("VST3", "AU"; buit: tots); quan acaba, el registre
    void autoStart (const juce::StringArray& only)
    {
        for (auto& [f, b] : formatBtns) b->setToggleState (only.isEmpty() || only.contains (kindOf (*f)), juce::dontSendNotification);
        start();
    }
    std::function<void (const juce::String&)> onFinishedText;

    void paint (juce::Graphics& g) override { g.fillAll (wingui::bg); }
    void resized() override
    {
        auto r = getLocalBounds().reduced (12);
        auto top = r.removeFromTop (28);
        startBtn.setBounds (top.removeFromRight (120));
        for (auto& [f, b] : formatBtns) { b->setBounds (top.removeFromLeft (80)); }
        top.removeFromLeft (10);
        retryBtn.setBounds (top);
        r.removeFromTop (10);
        current.setBounds (r.removeFromTop (22));
        note.setBounds (r.removeFromTop (18));
        r.removeFromTop (4);
        bar.setBounds (r.removeFromTop (18));
        r.removeFromTop (8);
        log.setBounds (r);
    }

private:
    void start()
    {
        chosen.clear();
        for (auto& [f, b] : formatBtns) if (b->getToggleState()) chosen.push_back (f);
        if (chosen.empty()) return;
        if (retryBtn.getToggleState())
        {
            add (juce::String::fromUTF8 ("Es tornen a provar els apartats."));
            rack.known.clearBlacklistedFiles();
            rack.deadMansPedal().deleteFile();
        }
        scanning = true;
        stopping = false;
        formatIndex = 0;
        found = already = failed = 0;
        t0 = juce::Time::getMillisecondCounterHiRes();
        progress = 0.0;
        startBtn.setButtonText ("Atura");
        for (auto& [f, b] : formatBtns) b->setEnabled (false);
        retryBtn.setEnabled (false);
        bar.setTextToDisplay ({});
        startTimer (5);
    }
    void finish (const juce::String& why)
    {
        stopTimer();
        scanner.reset();
        scanning = false;
        if (why.isNotEmpty()) add (why);
        const int secs = (int) ((juce::Time::getMillisecondCounterHiRes() - t0) * 0.001);
        add (juce::String::fromUTF8 ("Fet en ") + juce::String (secs / 60) + ":" + juce::String (secs % 60).paddedLeft ('0', 2) + juce::String::fromUTF8 (": ")
             + juce::String (found) + juce::String::fromUTF8 (" plugins nous, ") + juce::String (already) + juce::String::fromUTF8 (" ja hi eren, ")
             + juce::String (failed) + juce::String::fromUTF8 (" no s'han pogut obrir. En total a la llista: ") + juce::String (rack.known.getNumTypes()) + ".");
        progress = 1.0;
        idleText();
        for (auto& [f, b] : formatBtns) b->setEnabled (true);
        retryBtn.setEnabled (true);
        retryBtn.setToggleState (false, juce::dontSendNotification);
        bar.setTextToDisplay (juce::String::fromUTF8 ("—"));
        if (onFinished) onFinished();
        if (onFinishedText) onFinishedText (log.getText());
    }
    void idleText()
    {
        startBtn.setButtonText ("Cerca");
        current.setText (juce::String::fromUTF8 ("Tria els formats i prem Cerca. Només mira els fitxers nous o que han canviat."), juce::dontSendNotification);
        note.setText ({}, juce::dontSendNotification);
    }
    void add (const juce::String& s) { log.moveCaretToEnd(); log.insertTextAtCaret (s + "\n"); }
    static juce::String shortName (const juce::String& f)
    {
        return juce::File::isAbsolutePath (f) ? juce::File (f).getFileNameWithoutExtension() : f;
    }
    static juce::String kindOf (const juce::AudioPluginFormat& f) { return f.getName() == "AudioUnit" ? juce::String ("AU") : f.getName(); }

    // Un pas de la cerca: els fitxers que ja hi són, de pressa (fins a ~30 ms); el primer de nou, s'ensenya i s'obre
    void timerCallback() override
    {
        if (inStep || ! scanning) return;              // (un plugin que fa girar el bucle de missatges mentre s'obre)
        inStep = true;
        const auto until = juce::Time::getMillisecondCounterHiRes() + 30.0;
        while (scanning && ! stopping && juce::Time::getMillisecondCounterHiRes() < until)
            if (! step()) break;
        inStep = false;
        if (stopping && scanning) finish (juce::String::fromUTF8 ("Aturada."));
    }
    // Torna true si pot seguir dins del mateix pas (no ha obert res de nou)
    bool step()
    {
        if (scanner == nullptr)
        {
            if (formatIndex >= chosen.size()) { finish ({}); return false; }
            auto& fmt = *chosen[formatIndex];
            add ("== " + kindOf (fmt) + " ==");
            scanner = std::make_unique<juce::PluginDirectoryScanner> (rack.known, fmt, fmt.getDefaultLocationsToSearch(), true,
                                                                      rack.deadMansPedal(), false);
            return true;
        }
        auto& fmt = *chosen[formatIndex];
        const juce::String kind = kindOf (fmt);
        const juce::String file = scanner->getNextPluginFileThatWillBeScanned();
        const bool upToDate = file.isNotEmpty() && rack.known.isListingUpToDate (file, fmt);
        juce::String name = upToDate || file.isEmpty() ? juce::String() : fmt.getNameOfPluginFromIdentifier (file);
        if (name.isEmpty()) name = shortName (file);
        if (! upToDate && file.isNotEmpty())
        {
            // abans d'obrir-lo, que es vegi quin és (mentre s'obre, la finestra no es pinta)
            current.setText (kind + juce::String::fromUTF8 ("  ·  ") + name, juce::dontSendNotification);
            note.setText (juce::String::fromUTF8 (file.containsIgnoreCase ("Shell") && kind == "VST3"
                              ? "És un paquet amb molts plugins: la finestra es quedarà quieta mentre els obre (pot trigar uns minuts)."
                              : "Si es penja del tot, tanca l'app: la propera cerca l'apartarà."), juce::dontSendNotification);
            if (auto* p = getPeer()) p->performAnyPendingRepaintsNow();
        }
        const double s0 = juce::Time::getMillisecondCounterHiRes();
        juce::String dummy;
        const bool more = scanner->scanNextFile (true, dummy);
        progress = ((double) formatIndex + scanner->getProgress()) / (double) chosen.size();
        if (file.isNotEmpty())
        {
            if (upToDate) ++already;
            else report (file, name, (juce::Time::getMillisecondCounterHiRes() - s0) * 0.001);
        }
        if (! more) { scanner.reset(); ++formatIndex; }
        return upToDate || file.isEmpty();
    }
    void report (const juce::String& file, const juce::String& name, double secs)
    {
        juce::StringArray names;
        for (const auto& t : rack.known.getTypes()) if (t.fileOrIdentifier == file) names.add (t.name);
        const juce::String took = secs >= 2.0 ? "  (" + juce::String (juce::roundToInt (secs)) + " s)" : juce::String();
        if (names.isEmpty())
        {
            ++failed;
            const bool bl = rack.known.getBlacklistedFiles().contains (file);
            add (juce::String::fromUTF8 ("✗ ") + name + juce::String::fromUTF8 (bl ? ": apartat (es va penjar)" : ": no s'ha pogut obrir") + took);
        }
        else if (names.size() == 1) { ++found; add (juce::String::fromUTF8 ("✓ ") + names[0] + took); }
        else
        {
            found += names.size();
            names.sort (true);
            add (juce::String::fromUTF8 ("✓ ") + shortName (file) + ": " + juce::String (names.size()) + " plugins" + took);
            for (int k = 0; k < names.size(); k += 6)
            {
                juce::StringArray row;
                for (int j = k; j < std::min (k + 6, names.size()); ++j) row.add (names[j]);
                add ("     " + row.joinIntoString (", "));
            }
        }
    }

    PluginRack& rack;
    std::function<void()> onFinished;
    std::vector<std::pair<juce::AudioPluginFormat*, std::unique_ptr<juce::ToggleButton>>> formatBtns;
    std::vector<juce::AudioPluginFormat*> chosen;
    std::unique_ptr<juce::PluginDirectoryScanner> scanner;
    size_t formatIndex = 0;
    int found = 0, already = 0, failed = 0;
    double t0 = 0.0;
    bool scanning = false, stopping = false, inStep = false;
    juce::ToggleButton retryBtn;
    juce::TextButton startBtn { "Cerca" };
    double progress = 0.0;
    juce::ProgressBar bar { progress };
    juce::Label current, note;
    juce::TextEditor log;
};

class PluginScanWindow : public juce::DocumentWindow
{
public:
    PluginScanWindow (PluginRack& r, std::function<void()> finished, std::function<void()> closed)
        : juce::DocumentWindow (juce::String::fromUTF8 ("Cerca de plugins"), wingui::bg, juce::DocumentWindow::closeButton), onClosed (std::move (closed))
    {
        setUsingNativeTitleBar (true);
        view = new PluginScanView (r, std::move (finished));
        view->setSize (820, 560);
        setContentOwned (view, true);
        setResizable (true, false);
        centreWithSize (getWidth(), getHeight());
        setVisible (true);
    }
    // Tancar mentre cerca: s'atura i es tanca (si és a mig fitxer, primer l'acaba: cal tornar a tancar)
    void closeButtonPressed() override
    {
        view->stop();
        if (! view->busy() && onClosed) onClosed();
    }

private:
    PluginScanView* view = nullptr;
    std::function<void()> onClosed;
};
