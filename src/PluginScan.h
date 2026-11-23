// PluginScan.h - La cerca de plugins (Configuració → Cerca plugins...): en un fil a part, perquè la finestra no es
// quedi glaçada, i dient per on va.
//
// Per cada fitxer o plugin: el nom, el format i quanta estona hi porta; quan l'acaba, el que hi ha trobat (un paquet
// com les WaveShell de Waves en VST3 en porta centenars: els obre un per un en una sola crida, i només els sabem quan
// acaba; en AU, en canvi, cada plugin de Waves surt per separat). Els que es van penjar l'última vegada queden apartats
// (el "dead man's pedal" de JUCE) i es poden tornar a provar.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginRack.h"
#include "WingLook.h"

class PluginScanView : public juce::Component, private juce::Timer, private juce::Thread
{
public:
    PluginScanView (PluginRack& r, std::function<void()> finished)
        : juce::Thread ("Cerca de plugins"), rack (r), onFinished (std::move (finished))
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
        startBtn.onClick = [this] { if (isThreadRunning()) stop(); else start(); };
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
        startTimerHz (10);
    }
    ~PluginScanView() override
    {
        stopTimer();
        signalThreadShouldExit();
        stopThread (60000);                                  // (un paquet gran no es pot interrompre: s'espera)
    }
    bool busy() const { return isThreadRunning(); }
    void stop() { signalThreadShouldExit(); stopping = true; }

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
    // ---- Fil de missatges ---------------------------------------------------------------------------------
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
        stopping = false;
        progress = 0.0;
        startBtn.setButtonText ("Atura");
        for (auto& [f, b] : formatBtns) b->setEnabled (false);
        retryBtn.setEnabled (false);
        startThread();
    }
    void idleText()
    {
        startBtn.setButtonText ("Cerca");
        current.setText (juce::String::fromUTF8 ("Tria els formats i prem Cerca. Només mira els fitxers nous o que han canviat."), juce::dontSendNotification);
        note.setText ({}, juce::dontSendNotification);
    }
    void timerCallback() override
    {
        juce::StringArray lines;
        juce::String name, kind, file;
        double since = 0.0;
        bool running = isThreadRunning();
        {
            const juce::ScopedLock l (lock);
            lines.swapWith (pending);
            name = curName; kind = curFormat; file = curFile; since = curStart;
        }
        for (const auto& s : lines) log.moveCaretToEnd(), log.insertTextAtCaret (s + "\n");
        if (running)
        {
            const int secs = (int) (juce::Time::getMillisecondCounterHiRes() * 0.001 - since);
            current.setText (kind + juce::String::fromUTF8 ("  ·  ") + name + juce::String::fromUTF8 ("  ·  ") + juce::String (secs / 60) + ":"
                             + juce::String (secs % 60).paddedLeft ('0', 2), juce::dontSendNotification);
            juce::String n = stopping ? juce::String::fromUTF8 ("S'aturarà quan acabi aquest (no es pot tallar a mig fitxer).")
                                      : juce::String::fromUTF8 (file.containsIgnoreCase ("Shell") && kind == "VST3"
                                            ? "És un paquet amb molts plugins: els obre un per un i els diu tots quan acaba (pot trigar uns minuts)."
                                            : "");
            if (n.isEmpty() && secs >= 10) n = juce::String::fromUTF8 ("Aquest triga: si es penja del tot, tanca l'app; la propera cerca l'apartarà.");
            note.setText (n, juce::dontSendNotification);
        }
        else if (wasRunning)
        {
            idleText();
            for (auto& [f, b] : formatBtns) b->setEnabled (true);
            retryBtn.setEnabled (true);
            retryBtn.setToggleState (false, juce::dontSendNotification);
            if (onFinished) onFinished();
        }
        wasRunning = running;
        bar.setTextToDisplay (running ? juce::String() : juce::String::fromUTF8 ("—"));
    }
    void add (const juce::String& s) { const juce::ScopedLock l (lock); pending.add (s); }
    static juce::String shortName (const juce::String& f)
    {
        return juce::File::isAbsolutePath (f) ? juce::File (f).getFileNameWithoutExtension() : f;
    }

    // ---- Fil de la cerca ----------------------------------------------------------------------------------
    void run() override
    {
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        int found = 0, already = 0, failed = 0;
        for (size_t fi = 0; fi < chosen.size() && ! threadShouldExit(); ++fi)
        {
            auto& fmt = *chosen[fi];
            const juce::String kind = fmt.getName() == "AudioUnit" ? juce::String ("AU") : fmt.getName();
            add ("== " + kind + " ==");
            juce::PluginDirectoryScanner sc (rack.known, fmt, fmt.getDefaultLocationsToSearch(), true, rack.deadMansPedal(), true);
            for (;;)
            {
                if (threadShouldExit()) { add (juce::String::fromUTF8 ("Aturada.")); break; }
                const juce::String file = sc.getNextPluginFileThatWillBeScanned();
                const bool upToDate = file.isNotEmpty() && rack.known.isListingUpToDate (file, fmt);
                const juce::String name = upToDate || file.isEmpty() ? shortName (file) : fmt.getNameOfPluginFromIdentifier (file);
                {
                    const juce::ScopedLock l (lock);
                    curName = name.isNotEmpty() ? name : shortName (file); curFormat = kind; curFile = file;
                    curStart = juce::Time::getMillisecondCounterHiRes() * 0.001;
                }
                const double s0 = juce::Time::getMillisecondCounterHiRes();
                juce::String dummy;
                const bool more = sc.scanNextFile (true, dummy);
                progress = ((double) fi + sc.getProgress()) / (double) chosen.size();
                if (file.isNotEmpty())
                {
                    if (upToDate) ++already;
                    else
                    {
                        juce::StringArray names;
                        for (const auto& t : rack.known.getTypes()) if (t.fileOrIdentifier == file) names.add (t.name);
                        const double secs = (juce::Time::getMillisecondCounterHiRes() - s0) * 0.001;
                        const juce::String took = secs >= 2.0 ? "  (" + juce::String (secs, 0) + " s)" : juce::String();
                        if (names.isEmpty())
                        {
                            ++failed;
                            const bool bl = rack.known.getBlacklistedFiles().contains (file);
                            add (juce::String::fromUTF8 ("✗ ") + curNameOf (name, file) + juce::String::fromUTF8 (bl ? ": apartat (es va penjar)" : ": no s'ha pogut obrir") + took);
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
                }
                if (! more) break;
            }
        }
        const int secs = (int) ((juce::Time::getMillisecondCounterHiRes() - t0) * 0.001);
        add (juce::String::fromUTF8 ("Fet en ") + juce::String (secs / 60) + ":" + juce::String (secs % 60).paddedLeft ('0', 2) + juce::String::fromUTF8 (": ")
             + juce::String (found) + juce::String::fromUTF8 (" plugins nous, ") + juce::String (already) + juce::String::fromUTF8 (" ja hi eren, ")
             + juce::String (failed) + juce::String::fromUTF8 (" no s'han pogut obrir. En total a la llista: ") + juce::String (rack.known.getNumTypes()) + ".");
        progress = 1.0;
    }
    static juce::String curNameOf (const juce::String& name, const juce::String& file) { return name.isNotEmpty() ? name : shortName (file); }

    PluginRack& rack;
    std::function<void()> onFinished;
    std::vector<std::pair<juce::AudioPluginFormat*, std::unique_ptr<juce::ToggleButton>>> formatBtns;
    std::vector<juce::AudioPluginFormat*> chosen;
    juce::ToggleButton retryBtn;
    juce::TextButton startBtn { "Cerca" };
    double progress = 0.0;
    juce::ProgressBar bar { progress };
    juce::Label current, note;
    juce::TextEditor log;
    juce::CriticalSection lock;
    juce::StringArray pending;
    juce::String curName, curFormat, curFile;
    double curStart = 0.0;
    std::atomic<bool> stopping { false };
    bool wasRunning = false;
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
    // Tancar mentre cerca: primer s'atura (quan acabi el fitxer que mira)
    void closeButtonPressed() override
    {
        if (view->busy()) { view->stop(); return; }
        if (onClosed) onClosed();
    }

private:
    PluginScanView* view = nullptr;
    std::function<void()> onClosed;
};
