// CpuMeter.h - El mesurador de CPU de la barra de dalt (Console Lab i Console Lab Mixer): ÀUDIO, BUFFER, INTERF. i talls.
#pragma once
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <atomic>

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
// Els talls (xruns) els dona el controlador, si ho sap. Clic = posa a zero.
// ------------------------------------------------------------------------------------------------------------
#if JUCE_MAC || JUCE_IOS
 #include <mach/mach.h>
#elif JUCE_LINUX || JUCE_BSD
 #include <time.h>
#endif

// Segons de CPU que ha fet servir el fil que crida (-1 si no es pot saber)
inline double currentThreadCpuSeconds()
{
#if JUCE_MAC || JUCE_IOS
    const mach_port_t t = mach_thread_self();
    thread_basic_info_data_t info;
    mach_msg_type_number_t count = THREAD_BASIC_INFO_COUNT;
    const kern_return_t kr = thread_info (t, THREAD_BASIC_INFO, (thread_info_t) &info, &count);
    mach_port_deallocate (mach_task_self(), t);
    if (kr != KERN_SUCCESS) return -1.0;
    return (double) info.user_time.seconds + (double) info.user_time.microseconds * 1.0e-6
         + (double) info.system_time.seconds + (double) info.system_time.microseconds * 1.0e-6;
#elif JUCE_LINUX || JUCE_BSD
    timespec ts {};
    if (clock_gettime (CLOCK_THREAD_CPUTIME_ID, &ts) != 0) return -1.0;
    return (double) ts.tv_sec + (double) ts.tv_nsec * 1.0e-9;
#else
    return -1.0;
#endif
}

// El bloc d'àudio més lent: el callback hi apunta cada bloc (temps que ha trigat / temps que dona el buffer) i el
// mesurador s'emporta el màxim
struct AudioBlockLoad
{
    std::atomic<float> worst { 0.0f };
    void report (float v)
    {
        float cur = worst.load (std::memory_order_relaxed);
        while (v > cur && ! worst.compare_exchange_weak (cur, v, std::memory_order_relaxed)) {}
    }
    float take() { return worst.exchange (0.0f, std::memory_order_relaxed); }
};

class CpuMeter : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    CpuMeter (juce::AudioDeviceManager& d, AudioBlockLoad& b) : dm (d), blocks (b)
    {
        juce::SettableTooltipClient::setTooltip (juce::String::fromUTF8 (
            "ÀUDIO: el temps que fa servir l'àudio respecte al que té (el buffer), de mitjana. Pujar el buffer no el baixa: "
            "un buffer més gran té més temps però també més mostres per fer.\n"
            "BUFFER: com de ple va el buffer en el pitjor moment (el bloc d'àudio més lent). Al 100 % hi ha un tall; "
            "si va alt i ÀUDIO no, pujar el buffer hi ajuda.\n"
            "INTERF.: la CPU que fa servir la interfície (dibuixar). Si s'acosta al 100 %, la pantalla no dona l'abast.\n"
            "Talls = xruns. Clic: posa a zero."));
        startTimerHz (6);
    }
    ~CpuMeter() override { stopTimer(); }

    void mouseDown (const juce::MouseEvent&) override { base = dm.getXRunCount(); audio.peak = ui.peak = buffer.peak = 0.0f; flash = 0; repaint(); }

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
    int xruns() const
    {
        const int x = dm.getXRunCount();
        return x < 0 || base < 0 ? -1 : juce::jmax (0, x - base);
    }
    void timerCallback() override
    {
        if (base < 0) base = dm.getXRunCount();                         // comença a comptar en obrir l'app
        feed (audio, (float) dm.getCpuUsage());
        // Bloc més lent: sense mitjana (és el pitjor cas); baixa a poc a poc perquè es pugui llegir
        const float w = blocks.take();
        buffer.smooth = juce::jmax (w, buffer.smooth * 0.75f);
        buffer.peak = juce::jmax (w, buffer.peak - 0.01f);
        // Interfície: CPU del fil de missatges (aquest temporitzador hi corre) entre dues crides
        const double cpu = currentThreadCpuSeconds(), wall = juce::Time::getMillisecondCounterHiRes() * 0.001;
        if (cpu < 0.0) ui.known = false;
        else if (lastCpu >= 0.0 && wall > lastWall) feed (ui, (float) ((cpu - lastCpu) / (wall - lastWall)));
        lastCpu = cpu; lastWall = wall;
        const int x = xruns();
        if (x > lastX) flash = 12;                                        // un tall nou: la vora en vermell uns segons
        lastX = x;
        if (flash > 0) --flash;
        repaint();
    }

    juce::AudioDeviceManager& dm;
    AudioBlockLoad& blocks;
    Load audio, ui, buffer;
    double lastCpu = -1.0, lastWall = 0.0;
    int base = -1, lastX = 0, flash = 0;
};

