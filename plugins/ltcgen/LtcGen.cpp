// LtcGen.cpp - CLM Generador LTC: un plugin (VST3, AU i app autònoma) que fa LTC (SMPTE 12M). El so el fa
// mixer::tc::LtcWriter (core/mixer/Timecode.h, amb les proves a tests/mixer_tests.cpp).
//
//   Lliure          MARXA / ATURA des de l'hora d'inici (ATURA fa pausa; TORNA A L'INICI hi torna)
//   Segueix el DAW  l'hora del DAW (la posició del cursor) + l'hora que es diu al zero del DAW; calla quan s'atura
//   Hora del dia    el rellotge del Mac (es corregeix sol si la targeta i el rellotge se separen més de 2 fotogrames;
//                   en exportar, fora de temps real, no: hi va seguit)
//
// Freqüències: 23,976, 24, 25, 29,97 DF, 29,97 ND i 30. Sortida: tots els canals, o només l'1 o el 2 (els altres,
// en silenci). El que entra no surt: el plugin fa de generador.
#include <limits>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "mixer/Timecode.h"
#include "M32LookAndFeel.h"

namespace tc = mixer::tc;

namespace
{
juce::String U (const char* s) { return juce::String::fromUTF8 (s); }

struct Speed { int rate; bool pull; const char* name; };
const Speed speeds[] = { { tc::R24, true, "23,976" }, { tc::R24, false, "24" }, { tc::R25, false, "25" },
                         { tc::R2997DF, false, "29,97 DF" }, { tc::R30, true, "29,97 ND" }, { tc::R30, false, "30" } };
constexpr int numSpeeds = (int) (sizeof speeds / sizeof speeds[0]);

enum Mode { Lliure = 0, Daw = 1, Rellotge = 2 };
enum Status { Aturat = 0, Sona = 1, SenseDaw = 2 };

juce::StringArray speedNames()
{
    juce::StringArray a;
    for (const auto& s : speeds) a.add (U (s.name) + " fps");
    return a;
}
}

// =====================================================================================================================
class LtcGenProcessor : public juce::AudioProcessor
{
public:
    LtcGenProcessor()
        : AudioProcessor (BusesProperties().withInput ("Entrada", juce::AudioChannelSet::stereo(), true)
                                           .withOutput ("Sortida", juce::AudioChannelSet::stereo(), true)),
          apvts (*this, nullptr, "LTC", layout())
    {
        mode = apvts.getRawParameterValue ("mode");
        rate = apvts.getRawParameterValue ("rate");
        level = apvts.getRawParameterValue ("level");
        run = apvts.getRawParameterValue ("run");
        out = apvts.getRawParameterValue ("out");
        setStart ({ 1, 0, 0, 0, tc::R25 });
        utcOffset.store (juce::Time::getCurrentTime().getUTCOffsetSeconds());
    }

    static juce::AudioProcessorValueTreeState::ParameterLayout layout()
    {
        using namespace juce;
        AudioProcessorValueTreeState::ParameterLayout l;
        l.add (std::make_unique<AudioParameterChoice> (ParameterID { "mode", 1 }, "Mode",
                                                       StringArray { "Lliure", "Segueix el DAW", "Hora del dia" }, Lliure));
        l.add (std::make_unique<AudioParameterChoice> (ParameterID { "rate", 1 }, U ("Freqüència"), speedNames(), 2));
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { "level", 1 }, "Nivell", NormalisableRange<float> (-40.0f, 0.0f, 0.1f), -12.0f,
                                                      AudioParameterFloatAttributes().withLabel ("dBFS")));
        l.add (std::make_unique<AudioParameterBool> (ParameterID { "run", 1 }, "Marxa", false));
        l.add (std::make_unique<AudioParameterChoice> (ParameterID { "out", 1 }, "Sortida",
                                                       StringArray { "Tots els canals", "Canal 1", "Canal 2" }, 0));
        return l;
    }

    // ---- L'hora d'inici (Lliure) o la del zero del DAW. Del fil de missatges
    void setStart (tc::Time t)
    {
        startPacked.store ((uint32_t) (t.h << 24 | t.m << 16 | t.s << 8 | t.f));
        apvts.state.setProperty ("start", juce::String (tc::text (t)), nullptr);
        resetReq.store (true);
    }
    tc::Time getStart() const
    {
        const uint32_t p = startPacked.load();
        tc::Time t;
        t.h = (int) (p >> 24); t.m = (int) ((p >> 16) & 255); t.s = (int) ((p >> 8) & 255); t.f = (int) (p & 255);
        t.rate = currentSpeed().rate;
        t.f = std::min (t.f, tc::nominal (t.rate) - 1);
        return t;
    }
    void requestReset() { resetReq.store (true); }
    void refreshUtcOffset() { utcOffset.store (juce::Time::getCurrentTime().getUTCOffsetSeconds()); }
    const Speed& currentSpeed() const { return speeds[juce::jlimit (0, numSpeeds - 1, (int) rate->load())]; }

    // ---- Per a la pantalla: el fotograma que sona (pack) i l'estat
    std::atomic<uint64_t> shown { 0 };
    std::atomic<int> status { Aturat };

    juce::AudioProcessorValueTreeState apvts;

    // ---- AudioProcessor
    const juce::String getName() const override { return "CLM Generador LTC"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    // Cua infinita: és un generador, i el que entra és silenci. Amb cua 0, Logic (i d'altres) deixa de cridar el plugin
    // quan l'entrada és en silenci (no hi ha regió a la pista, o la pista no té entrada), i no surt res en cap mode.
    double getTailLengthSeconds() const override { return std::numeric_limits<double>::infinity(); }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;

    bool isBusesLayoutSupported (const BusesLayout& l) const override
    {
        const auto o = l.getMainOutputChannelSet();
        if (o != juce::AudioChannelSet::mono() && o != juce::AudioChannelSet::stereo()) return false;
        const auto i = l.getMainInputChannelSet();
        return i.isDisabled() || i == o;
    }

    void prepareToPlay (double sampleRate, int) override
    {
        sr = sampleRate > 0 ? sampleRate : 48000.0;
        writer.prepare (sr);
        todValid = false;
        refreshUtcOffset();
    }
    void releaseResources() override {}

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals noDenormals;
        const int n = buffer.getNumSamples();
        buffer.clear();
        if (n <= 0) return;

        if (resetReq.exchange (false)) freeSamples = 0;
        const auto& sp = currentSpeed();
        writer.setRate (sp.rate, sp.pull);
        const double fps = writer.fps();
        const double startPos = (double) tc::toFrames (getStart());
        const int m = (int) mode->load();
        if (m != Rellotge) todValid = false;

        bool on = false;
        double pos = startPos;
        int st = Aturat;
        if (m == Lliure)
        {
            pos = startPos + (double) freeSamples * fps / sr;
            if (run->load() > 0.5f) { on = true; st = Sona; freeSamples += n; }
        }
        else if (m == Daw)
        {
            st = SenseDaw;
            if (auto* ph = getPlayHead())
                if (auto p = ph->getPosition())
                {
                    st = Aturat;
                    double samples = 0.0;
                    if (auto s = p->getTimeInSamples()) samples = (double) *s;
                    else if (auto t = p->getTimeInSeconds()) samples = *t * sr;
                    pos = startPos + samples * fps / sr;
                    if (p->getIsPlaying() || p->getIsRecording()) { on = true; st = Sona; }
                }
        }
        else
        {
            // L'hora del dia: es compta amb les mostres (no salta), i es torna a lligar al rellotge si se'n separa
            const double wall = std::fmod ((double) juce::Time::currentTimeMillis() / 1000.0 + utcOffset.load() + 86400.0 * 2, 86400.0);
            double expect = todBase + (double) todSamples / sr;
            double diff = std::remainder (wall - expect, 86400.0);
            // (en exportar, el DAW va més de pressa que el rellotge: només es lliga en començar)
            if (! todValid || (! isNonRealtime() && std::abs (diff) > std::max (2.0 / fps, 3.0 * n / sr)))
            {
                todBase = wall; todSamples = 0; todValid = true;
                expect = wall;
            }
            pos = expect * fps;
            todSamples += n;
            on = true; st = Sona;
        }

        if (on)
        {
            const int nch = buffer.getNumChannels(), o = (int) out->load();
            const int target = (o == 2 && nch > 1) ? 1 : 0;
            const float amp = juce::Decibels::decibelsToGain (level->load());
            writer.render (buffer.getWritePointer (target), n, pos, amp);
            if (o == 0)
                for (int c = 1; c < getTotalNumOutputChannels() && c < nch; ++c) buffer.copyFrom (c, 0, buffer, 0, 0, n);
        }

        status.store (st);
        shown.store (tc::pack (tc::fromFrames ((int64_t) std::floor (pos), sp.rate), ++seq));
    }

    void getStateInformation (juce::MemoryBlock& dest) override
    {
        if (auto xml = apvts.copyState().createXml()) copyXmlToBinary (*xml, dest);
    }
    void setStateInformation (const void* data, int size) override
    {
        auto xml = getXmlFromBinary (data, size);
        if (xml == nullptr || ! xml->hasTagName (apvts.state.getType())) return;
        apvts.replaceState (juce::ValueTree::fromXml (*xml));
        tc::Time t;
        if (tc::parse (apvts.state.getProperty ("start").toString().toStdString(), t)) setStart (t);
    }

private:
    std::atomic<float>* mode = nullptr, * rate = nullptr, * level = nullptr, * run = nullptr, * out = nullptr;
    std::atomic<uint32_t> startPacked { 0 };
    std::atomic<bool> resetReq { true };
    std::atomic<int> utcOffset { 0 };

    tc::LtcWriter writer;
    double sr = 48000.0;
    int64_t freeSamples = 0;                   // Lliure: les mostres que ha sonat des de l'inici
    bool todValid = false;                     // Hora del dia: l'hora (s) de la mostra 0, i les mostres des d'aleshores
    double todBase = 0.0;
    int64_t todSamples = 0;
    uint32_t seq = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LtcGenProcessor)
};

// =====================================================================================================================
class LtcGenEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit LtcGenEditor (LtcGenProcessor& p) : AudioProcessorEditor (p), proc (p)
    {
        setLookAndFeel (&lnf);
        auto choices = [this] (juce::ComboBox& box, const char* id)
        {
            if (auto* c = dynamic_cast<juce::AudioParameterChoice*> (proc.apvts.getParameter (id))) box.addItemList (c->choices, 1);
            addAndMakeVisible (box);
            combos.push_back (std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, id, box));
        };
        choices (mode, "mode");
        choices (rate, "rate");
        choices (out, "out");
        for (auto* l : { &modeL, &rateL, &outL, &startL, &levelL })
        {
            l->setFont (m32ui::font (11.0f, true));
            l->setColour (juce::Label::textColourId, m32ui::dimText);
            addAndMakeVisible (*l);
        }
        modeL.setText ("MODE", juce::dontSendNotification);
        rateL.setText (U ("FREQÜÈNCIA"), juce::dontSendNotification);
        outL.setText ("SORTIDA", juce::dontSendNotification);
        levelL.setText ("NIVELL", juce::dontSendNotification);

        level.setSliderStyle (juce::Slider::LinearHorizontal);
        level.setTextBoxStyle (juce::Slider::TextBoxRight, false, 80, 22);
        level.setTextValueSuffix (" dBFS");
        addAndMakeVisible (level);
        levelA = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, "level", level);

        for (auto* b : { &runB, &resetB }) b->setColour (juce::TextButton::textColourOffId, m32ui::text);
        runB.setClickingTogglesState (true);
        runB.setColour (juce::TextButton::buttonOnColourId, m32ui::meterOk);
        addAndMakeVisible (runB);
        runA = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "run", runB);
        resetB.setButtonText (U ("TORNA A L'INICI"));
        resetB.onClick = [this] { proc.requestReset(); };
        addAndMakeVisible (resetB);

        start.setFont (m32ui::font (15.0f, true));
        start.setJustification (juce::Justification::centred);
        start.setText (tc::text (proc.getStart()));
        start.setTooltip (U ("hh:mm:ss:ff. Retorn per fer-la servir."));
        start.onReturnKey = [this] { applyStart(); };
        start.onFocusLost = [this] { applyStart(); };
        start.onEscapeKey = [this] { start.setText (tc::text (proc.getStart())); };
        addAndMakeVisible (start);

        setSize (560, 372);
        startTimerHz (30);
    }
    ~LtcGenEditor() override { setLookAndFeel (nullptr); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (m32ui::bg);
        g.setColour (m32ui::text);
        g.setFont (m32ui::font (16.0f, true));
        g.drawText ("GENERADOR LTC", 20, 12, 300, 22, juce::Justification::centredLeft);
        g.setColour (m32ui::dimText);
        g.setFont (m32ui::font (11.0f));
        g.drawText ("Console Lab  -  SMPTE 12M", getWidth() - 220, 12, 200, 22, juce::Justification::centredRight);

        const auto box = display.toFloat();
        g.setColour (m32ui::graphBg);
        g.fillRoundedRectangle (box, 6.0f);
        g.setColour (m32ui::panelEdge);
        g.drawRoundedRectangle (box.reduced (0.5f), 6.0f, 1.0f);

        const bool on = shownStatus == Sona;
        g.setColour (on ? m32ui::meterOk : m32ui::dimText);
        g.setFont (juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 64.0f, juce::Font::bold)));
        g.drawText (shownText, display.withTrimmedBottom (26), juce::Justification::centred);

        g.setFont (m32ui::font (12.0f, true));
        g.setColour (on ? m32ui::meterOk : shownStatus == SenseDaw ? m32ui::meterHot : m32ui::dimText);
        g.drawText (statusText(), display.getX() + 16, display.getBottom() - 30, display.getWidth() - 32, 20, juce::Justification::centredLeft);
        g.setColour (m32ui::dimText);
        g.drawText (U (proc.currentSpeed().name) + " fps", display.getX() + 16, display.getBottom() - 30, display.getWidth() - 32, 20,
                    juce::Justification::centredRight);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (20);
        r.removeFromTop (28);
        display = r.removeFromTop (120);
        r.removeFromTop (14);
        auto row = [&r] { auto x = r.removeFromTop (42); r.removeFromTop (12); return x; };
        auto place = [] (juce::Rectangle<int> a, juce::Label& l, juce::Component& c)
        {
            l.setBounds (a.removeFromTop (16));
            c.setBounds (a.removeFromTop (26));
        };
        auto a = row();
        const int w = (a.getWidth() - 20) / 3;
        place (a.removeFromLeft (w), modeL, mode); a.removeFromLeft (10);
        place (a.removeFromLeft (w), rateL, rate); a.removeFromLeft (10);
        place (a, outL, out);
        auto b = row();
        place (b.removeFromLeft (w), startL, start); b.removeFromLeft (10);
        auto bb = b.removeFromBottom (26);
        runB.setBounds (bb.removeFromLeft (w)); bb.removeFromLeft (10);
        resetB.setBounds (bb);
        auto c = row();
        levelL.setBounds (c.removeFromTop (16));
        level.setBounds (c.removeFromTop (26));
    }

private:
    void timerCallback() override
    {
        tc::Time t; uint32_t sq = 0;
        juce::String txt = tc::unpack (proc.shown.load(), t, sq) ? juce::String (tc::text (t)) : juce::String ("--:--:--:--");
        const int st = proc.status.load();
        const int m = mode.getSelectedItemIndex();
        if (txt != shownText || st != shownStatus || m != shownMode) { shownText = txt; shownStatus = st; shownMode = m; repaint(); }

        runB.setButtonText (runB.getToggleState() ? "ATURA" : "MARXA");
        runB.setEnabled (m == Lliure);
        resetB.setEnabled (m == Lliure);
        start.setEnabled (m != Rellotge);
        start.setAlpha (m != Rellotge ? 1.0f : 0.4f);
        startL.setText (m == Daw ? U ("HORA AL ZERO DEL DAW") : U ("HORA D'INICI"), juce::dontSendNotification);
        if (++ticks % 30 == 0) proc.refreshUtcOffset();       // (l'horari d'estiu)
    }

    juce::String statusText() const
    {
        if (shownMode == Lliure) return shownStatus == Sona ? "EN MARXA" : "ATURAT";
        if (shownMode == Daw)
            return shownStatus == Sona ? "SEGUEIX EL DAW" : shownStatus == SenseDaw ? U ("SENSE DAW (aquí no hi ha cursor per seguir)")
                                                                                   : U ("EL DAW ÉS ATURAT");
        return "HORA DEL DIA";
    }

    void applyStart()
    {
        tc::Time t;
        if (tc::parse (start.getText().toStdString(), t) && t.f < tc::nominal (proc.currentSpeed().rate))
        {
            if (! (t.h == proc.getStart().h && t.m == proc.getStart().m && t.s == proc.getStart().s && t.f == proc.getStart().f))
                proc.setStart (t);
        }
        start.setText (tc::text (proc.getStart()), juce::dontSendNotification);
    }

    LtcGenProcessor& proc;
    m32ui::LookAndFeel lnf;
    juce::ComboBox mode, rate, out;
    juce::Label modeL, rateL, outL, startL, levelL;
    juce::Slider level;
    juce::TextButton runB, resetB;
    juce::TextEditor start;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment>> combos;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> levelA;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> runA;
    juce::Rectangle<int> display;
    juce::String shownText { "--:--:--:--" };
    int shownStatus = -1, shownMode = -1, ticks = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LtcGenEditor)
};

juce::AudioProcessorEditor* LtcGenProcessor::createEditor() { return new LtcGenEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new LtcGenProcessor(); }
