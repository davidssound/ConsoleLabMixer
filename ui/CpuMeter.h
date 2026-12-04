// CpuMeter.h - El mesurador de CPU de la barra de dalt (Console Lab i Console Lab Mixer): ÀUDIO, BUFFER, INTERF. i talls.
#pragma once
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <atomic>
#include <functional>
#include "AudioBlockLoad.h"

// ------------------------------------------------------------------------------------------------------------
// CPU, tres mesures:
//   ÀUDIO   AudioDeviceManager::getCpuUsage(): el temps que dura el callback d'àudio respecte al que té (el buffer),
//           de mitjana. No canvia gaire amb la mida del buffer: un buffer el doble de llarg dona el doble de temps però
//           també porta el doble de mostres per fer.
//   BUFFER  el callback més lent de cada moment (des de l'última lectura, ~1/6 s), respecte al temps que dona el buffer:
//           com de ple va el buffer en el pitjor cas. Si arriba al 100 %, aquell bloc no ha arribat a temps: tall.
//           La mitjana pot ser baixa i això alt (un efecte que de tant en tant fa molta feina, la interfície que
//           treu CPU...): és aquí on pujar el buffer ajuda.
//   INTERF. el temps de CPU que fa servir el fil de la interfície (dibuixar, mesuradors...), mesurat amb el
//           rellotge de CPU del mateix fil. Si va al 100 %, la interfície no dona l'abast i pot treure CPU a l'àudio.
// Els talls: els que se senten (AudioBlockLoad::timeline) o, si la targeta no diu l'hora dels blocs (l'ASIO de JUCE),
// els que compta el controlador (la xarxa CLM: AudioBlockLoad::warned) o, si no, els blocs que no han arribat a temps
// (AudioBlockLoad::overrun); o els avisos del controlador si l'entrada i la sortida són targetes diferents. Clic = posa
// a zero.
// D'on surten ÀUDIO, BUFFER i els talls: CpuSource. Amb la targeta aquí (AudioDeviceManager i AudioBlockLoad), o les
// que arriben d'un altre lloc (el Console Lab Mixer: el motor és una altra app). INTERF. sempre és la d'aquí.
// ------------------------------------------------------------------------------------------------------------
#if JUCE_MAC || JUCE_IOS
 #include <mach/mach.h>
#elif JUCE_LINUX || JUCE_BSD
 #include <time.h>
#elif JUCE_WINDOWS
bool winThreadCpu (double& cpu, double& clock);          // (src/WinRealtime.cpp: <windows.h>, a part)
#endif

// La CPU que ha fet servir el fil que crida i un rellotge, en la mateixa unitat (el que compta és la proporció): al Mac
// i a Linux, segons; a Windows, cicles del rellotge del processador (vegeu WinRealtime.cpp). false si no es pot saber.
inline bool currentThreadCpu (double& cpu, double& clock)
{
#if JUCE_MAC || JUCE_IOS
    const mach_port_t t = mach_thread_self();
    thread_basic_info_data_t info;
    mach_msg_type_number_t count = THREAD_BASIC_INFO_COUNT;
    const kern_return_t kr = thread_info (t, THREAD_BASIC_INFO, (thread_info_t) &info, &count);
    mach_port_deallocate (mach_task_self(), t);
    if (kr != KERN_SUCCESS) return false;
    cpu = (double) info.user_time.seconds + (double) info.user_time.microseconds * 1.0e-6
        + (double) info.system_time.seconds + (double) info.system_time.microseconds * 1.0e-6;
    clock = juce::Time::getMillisecondCounterHiRes() * 0.001;
    return true;
#elif JUCE_LINUX || JUCE_BSD
    timespec ts {};
    if (clock_gettime (CLOCK_THREAD_CPUTIME_ID, &ts) != 0) return false;
    cpu = (double) ts.tv_sec + (double) ts.tv_nsec * 1.0e-9;
    clock = juce::Time::getMillisecondCounterHiRes() * 0.001;
    return true;
#elif JUCE_WINDOWS
    return winThreadCpu (cpu, clock);
#else
    juce::ignoreUnused (cpu, clock);
    return false;
#endif
}

struct CpuSource
{
    std::function<float()> audio;                    // ÀUDIO (0..1)
    std::function<float()> worst;                    // el bloc més lent des de l'última vegada (0..1; el posa a zero)
    std::function<int()> talls, lastLost, maxLost, small;   // els que se senten (AudioBlockLoad)
    std::function<bool()> timed;                     // la targeta diu l'hora dels blocs (si no, els talls són els blocs tard)
    std::function<bool()> driver;                    // els talls els compta el controlador (la xarxa CLM a Windows)
    std::function<int()> xruns;                      // els avisos del controlador (-1: no se sap)
    std::function<bool()> combined;                  // entrada i sortida, targetes diferents
    std::function<void()> clear;                     // clic: els talls a zero
};

class CpuMeter : public juce::Component, public juce::TooltipClient, private juce::Timer
{
public:
    CpuMeter (juce::AudioDeviceManager& d, AudioBlockLoad& b) : CpuMeter (local (d, b)) {}
    explicit CpuMeter (CpuSource s) : src (std::move (s))
    {
        startTimerHz (6);
    }
    static CpuSource local (juce::AudioDeviceManager& dm, AudioBlockLoad& blocks)
    {
        CpuSource c;
        c.audio = [&dm] { return (float) dm.getCpuUsage(); };
        c.worst = [&blocks] { return blocks.take(); };
        c.talls = [&blocks] { return blocks.audible.load (std::memory_order_relaxed); };
        c.lastLost = [&blocks] { return blocks.lastLost.load(); };
        c.maxLost = [&blocks] { return blocks.maxLost.load(); };
        c.small = [&blocks] { return blocks.small.load(); };
        c.timed = [&blocks] { return blocks.timed.load(); };
        c.driver = [&blocks] { return blocks.driver.load(); };
        c.xruns = [&dm] { return dm.getXRunCount(); };
        c.combined = [&dm]
        {
            const auto st = dm.getAudioDeviceSetup();
            return st.inputDeviceName.isNotEmpty() && st.outputDeviceName.isNotEmpty() && st.inputDeviceName != st.outputDeviceName;
        };
        c.clear = [&blocks] { blocks.clearTalls(); };
        return c;
    }
    ~CpuMeter() override { stopTimer(); }

    juce::String getTooltip() override
    {
        juce::String t = juce::String::fromUTF8 (
            "ÀUDIO: el temps que fa servir l'àudio respecte al que té (el buffer), de mitjana. Pujar el buffer no el baixa: "
            "un buffer més gran té més temps però també més mostres per fer.\n"
            "BUFFER: com de ple va el buffer en el pitjor moment (el bloc d'àudio més lent). Al 100 % hi ha un tall; "
            "si va alt i ÀUDIO no, pujar el buffer hi ajuda.\n"
            "INTERF.: la CPU que fa servir la interfície (dibuixar). Si s'acosta al 100 %, la pantalla no dona l'abast.\n");
        if (combined())
            t << juce::String::fromUTF8 (
                "\nTALLS: l'entrada i la sortida són targetes diferents. JUCE les uneix amb un coixí d'un sol buffer i, com que "
                "cada una va amb el seu rellotge, de tant en tant patina (un tall), encara que la CPU vagi baixa; i un bloc "
                "una mica més lent del normal (en cridar una escena, per exemple) ja no hi cap. Aquí es compten tots els "
                "avisos del controlador. Per treure'ls: Motor -> Targetes de so..., marca l'una a ENTRADES i l'altra a "
                "SORTIDES i APLICAR (en fa un agregat, amb una de rellotge i l'altra corregint la deriva).");
        else
        {
            const bool byDriver = src.driver != nullptr && src.driver();
            if (src.timed == nullptr || src.timed())
                t << juce::String::fromUTF8 ("\nTALLS: els que se senten (")
                  << juce::String (AudioBlockLoad::kAudible) << juce::String::fromUTF8 (" mostres o més que no han sonat).");
            else if (byDriver)
                t << juce::String::fromUTF8 ("\nTALLS: els que compta la xarxa CLM: els blocs del motor que algú (la targeta, un "
                                             "altre programa) ha hagut de llegir abans que hi fossin (no han sonat). Un bloc "
                                             "que triga una mica més del que dura no ho és: la xarxa hi té marge.");
            else
                t << juce::String::fromUTF8 ("\nTALLS: els blocs que no han arribat a temps (BUFFER per sobre del 100 %: amb "
                                             "l'ASIO, un tall). La targeta no diu l'hora dels blocs (amb JUCE, a Windows cap "
                                             "ho fa): un tall que no sigui culpa del motor no es veu.");
            if (const int lost = src.lastLost(); lost > 0)
                t << juce::String::fromUTF8 (" L'últim: ") << lost << juce::String::fromUTF8 (" mostres; el més llarg: ")
                  << src.maxLost() << ".";
            const int sm = src.small(), drv = driverXruns();
            if (sm > 0) t << "\n" << juce::String::fromUTF8 ("Salts d'una o dues mostres a l'hora de la targeta: ") << sm
                          << juce::String::fromUTF8 (" (no se senten; sovint és la targeta que ajusta el rellotge).");
            if (drv > 0 && ! byDriver) t << juce::String::fromUTF8 ("\nAvisos del controlador (xruns): ") << drv << ".";
        }
        t << juce::String::fromUTF8 ("\nClic: posa a zero.");
        return t;
    }

    void mouseDown (const juce::MouseEvent&) override
    {
        base = src.xruns(); src.clear();
        audio.peak = ui.peak = buffer.peak = 0.0f; flash = 0; lastX = 0; repaint();
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f, 2.0f);
        g.setColour (juce::Colour (0xff1b1e22));
        g.fillRoundedRectangle (r, 3.0f);
        g.setColour (flash > 0 ? juce::Colour (0xffe0412b) : juce::Colour (0xff3a3f46));
        g.drawRoundedRectangle (r, 3.0f, flash > 0 ? 2.0f : 1.0f);

        // Dues columnes: ÀUDIO i INTERF. | BUFFER i els talls
        auto inner = getLocalBounds().reduced (6, 3);
        const int h = inner.getHeight() / 2;
        auto right = inner.removeFromRight (inner.getWidth() / 2).withTrimmedLeft (8);
        row (g, inner.removeFromTop (h), juce::String::fromUTF8 ("ÀUDIO"), audio);
        row (g, inner, "INTERF.", ui);
        row (g, right.removeFromTop (h), "BUFFER", buffer);
        const int x = xruns();
        if (x >= 0)
        {
            g.setFont (juce::Font (juce::FontOptions (10.5f)));
            g.setColour (x > 0 ? juce::Colour (0xffff7a5c) : juce::Colour (0xff858c97));
            g.drawText (juce::String (x) + (x == 1 ? " tall" : " talls"), right, juce::Justification::centredRight, false);
        }
    }

private:
    struct Load { float smooth = 0.0f, peak = 0.0f; bool known = true; };

    static juce::Colour colourOf (float v)
    {
        return v > 0.85f ? juce::Colour (0xffe0412b) : v > 0.6f ? juce::Colour (0xffe8a33a) : juce::Colour (0xff4caf6a);
    }
    void row (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& name, const Load& l)
    {
        g.setFont (juce::Font (juce::FontOptions (10.0f, juce::Font::bold)));
        g.setColour (juce::Colour (0xff858c97));
        g.drawText (name, r.removeFromLeft (46), juce::Justification::centredLeft, false);
        g.setColour (juce::Colour (0xffd9dde3));
        g.drawText (l.known ? juce::String (juce::roundToInt (l.smooth * 100.0f)) + "%" : juce::String ("--"),
                    r.removeFromRight (34), juce::Justification::centredRight, false);
        auto bar = r.reduced (2, 3).toFloat();
        g.setColour (juce::Colour (0xff2a2e34));
        g.fillRect (bar);
        if (! l.known) return;
        g.setColour (colourOf (l.smooth).withAlpha (0.8f));
        g.fillRect (bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, l.smooth)));
        g.setColour (colourOf (l.peak));
        g.fillRect (bar.getX() + bar.getWidth() * juce::jlimit (0.0f, 1.0f, l.peak) - 1.0f, bar.getY() - 1.0f, 2.0f, bar.getHeight() + 2.0f);
    }
    static void feed (Load& l, float v)
    {
        l.smooth = l.smooth * 0.6f + v * 0.4f;
        l.peak = juce::jmax (v, l.peak - 0.01f);                         // el màxim baixa a poc a poc
    }
    // L'entrada i la sortida, targetes diferents (JUCE hi posa el seu AudioIODeviceCombiner)
    bool combined() const { return src.combined(); }
    int driverXruns() const
    {
        const int x = src.xruns();
        return x < 0 || base < 0 ? 0 : juce::jmax (0, x - base);
    }
    // Els talls que es mostren: els que se senten (l'hora dels blocs) o, amb dues targetes unides per JUCE, els avisos
    // del controlador (els del seu coixí no surten a l'hora dels blocs). -1: no se sap.
    int xruns() const
    {
        if (isCombined) return src.xruns() < 0 || base < 0 ? -1 : driverXruns();
        return src.talls();
    }
    void timerCallback() override
    {
        if (base < 0) base = src.xruns();                               // comença a comptar en obrir l'app
        isCombined = combined();
        feed (audio, src.audio());
        // Bloc més lent: sense mitjana (és el pitjor cas); baixa a poc a poc perquè es pugui llegir
        const float w = src.worst();
        buffer.smooth = juce::jmax (w, buffer.smooth * 0.75f);
        buffer.peak = juce::jmax (w, buffer.peak - 0.01f);
        // Interfície: CPU del fil de missatges (aquest temporitzador hi corre) entre dues crides
        double cpu = 0.0, clock = 0.0;
        if (! currentThreadCpu (cpu, clock)) ui.known = false;
        else
        {
            if (lastCpu >= 0.0 && clock > lastClock) feed (ui, (float) ((cpu - lastCpu) / (clock - lastClock)));
            lastCpu = cpu; lastClock = clock;
        }
        const int x = xruns();
        if (x > lastX) flash = 12;                                        // un tall nou: la vora en vermell uns segons
        lastX = x;
        if (flash > 0) --flash;
        repaint();
    }

    CpuSource src;
    Load audio, ui, buffer;
    double lastCpu = -1.0, lastClock = 0.0;
    int base = -1, lastX = 0, flash = 0;
    bool isCombined = false;
};

