// Graphs.cpp - Els gràfics d'EQ (EqGraph) i de dinàmica (DynGraph) i els seus ajudants (declarats a Graphs.h). Vénen de
// M32Emu (plugin/Graphs.cpp).
#include "Graphs.h"
#include "M32Map.h"

using namespace m32ui;
namespace mp = m32::map;
using namespace m32ui::fmt;
// =============================================================================================== EqGraph
namespace pq = mixer::pq;

juce::Colour EqGraph::colourOf (int b)
{
    // (com la Pro-Q: un color per banda, i torna a començar)
    static const juce::Colour c[12] = { juce::Colour (0xffe0564c), juce::Colour (0xffe8b04a), juce::Colour (0xffc9d84a), juce::Colour (0xff4cc38a),
                                        juce::Colour (0xff4cc3c3), juce::Colour (0xff5aa9e6), juce::Colour (0xff6f7fe8), juce::Colour (0xffb37be0),
                                        juce::Colour (0xffe07bb7), juce::Colour (0xffe8844a), juce::Colour (0xff8fd14a), juce::Colour (0xff4ab0d1) };
    return c[(b % 12 + 12) % 12];
}

float EqGraph::xOfFreq (double f) const
{
    const auto r = getLocalBounds().toFloat().reduced (2.0f);
    return r.getX() + r.getWidth() * (float) (std::log (f / 20.0) / std::log (1000.0));
}

double EqGraph::freqOfX (float x) const
{
    const auto r = getLocalBounds().toFloat().reduced (2.0f);
    return 20.0 * std::pow (1000.0, juce::jlimit (0.0, 1.0, (double) ((x - r.getX()) / r.getWidth())));
}

float EqGraph::yOfDb (double db) const
{
    const auto r = getLocalBounds().toFloat().reduced (2.0f);
    return r.getCentreY() - (float) (db / range) * (r.getHeight() * 0.5f - 10.0f);
}

double EqGraph::dbOfY (float y) const
{
    const auto r = getLocalBounds().toFloat().reduced (2.0f);
    return (r.getCentreY() - y) / (r.getHeight() * 0.5 - 10.0) * range;
}

juce::Point<float> EqGraph::handleOf (int b) const
{
    const auto in = getLocalBounds().toFloat().reduced (2.0f);
    auto clampPt = [&] (float x, float y) { return juce::Point<float> (juce::jlimit (in.getX() + 9.0f, in.getRight() - 9.0f, x), juce::jlimit (in.getY() + 9.0f, in.getBottom() - 9.0f, y)); };
    const int n = nBands();
    if (b >= n)
    {
        // un filtre de tall: a la seva freqüència, sobre la corba (apagat: a 0 dB)
        const auto& c = cuts[(size_t) (b - n)];
        const double f = juce::jlimit (20.0, 20000.0, c.freq());
        const double db = c.on() && totalDb ? totalDb (f) : 0.0;
        return clampPt (xOfFreq (f), yOfDb (db));
    }
    const pq::Band bd = band (b);
    double db = 0.0;
    if (pq::hasGain (bd.shape)) db = bd.g;
    else if (bd.shape == pq::LowCut || bd.shape == pq::HighCut) db = bandDb (b, juce::jlimit (20.0, 20000.0, bd.f));   // (sobre la seva corba)
    return clampPt (xOfFreq (juce::jlimit (20.0, 20000.0, bd.f)), yOfDb (db));
}

int EqGraph::bandAt (juce::Point<float> p, float maxDist) const
{
    int best = -1;
    float bestD = maxDist;
    const int n = nBands();
    for (int b = 0; b < n + (int) cuts.size(); ++b)
    {
        const float d = handleOf (b).getDistanceFrom (p);
        if (d < bestD || (d <= bestD + 0.01f && b == selected)) { bestD = d; best = b; }
    }
    return best;
}

namespace
{
    // Signatura (hash) d'uns quants valors: si no canvia, el dibuix és el mateix
    struct Sig
    {
        uint64_t h = 1469598103934665603ull;
        void add (double v) { add ((int64_t) std::llround (v * 100.0)); }
        void add (int64_t v) { for (int i = 0; i < 8; ++i) { h ^= (uint64_t) ((v >> (i * 8)) & 0xff); h *= 1099511628211ull; } }
        void add (int v) { add ((int64_t) v); }
        void add (bool v) { add ((int64_t) (v ? 1 : 0)); }
    };
}

uint64_t EqGraph::signature() const
{
    Sig s;
    if (! ready()) return 0;
    s.add (isOn());
    const int n = nBands();
    s.add (n);
    s.add (dragBand);
    s.add (selected);
    s.add (range);
    s.add (getWidth()); s.add (getHeight());
    for (int b = 0; b < n; ++b)
    {
        const pq::Band bd = band (b);
        s.add (bd.on); s.add (bd.shape); s.add (bd.f); s.add (bd.g); s.add (bd.q * 100.0); s.add (bd.slope);
        s.add (bd.dyn); s.add (bd.range);
        if (dynDb && pq::isDynamic (bd)) s.add (std::round (dynDb (b) * 10.0) / 10.0);    // (es mou de 0,1 en 0,1 dB)
    }
    for (const auto& c : cuts) { s.add (c.freq()); s.add (c.on()); }
    for (double f : { 25.0, 60.0, 120.0, 300.0, 700.0, 1500.0, 4000.0, 9000.0, 16000.0 }) s.add (totalDb (f));   // (la freqüència de mostreig)
    return s.h;
}

void EqGraph::update (const std::vector<float>* newRta)
{
    bool dirty = false;
    if (newRta != nullptr)
    {
        if (newRta->size() != rta.size()) dirty = true;
        else for (size_t i = 0; i < rta.size() && ! dirty; ++i) dirty = std::abs ((*newRta)[i] - rta[i]) > 0.25f;
        if (dirty) rta = *newRta;
    }
    const uint64_t sg = signature();
    if (sg != lastSig) { lastSig = sg; dirty = true; }
    if (dirty) repaint();
}

void EqGraph::renderLayers (float scale)
{
    const int w = juce::jmax (1, juce::roundToInt ((float) getWidth() * scale)), h = juce::jmax (1, juce::roundToInt ((float) getHeight() * scale));
    gridImg = juce::Image (juce::Image::ARGB, w, h, true);
    curveImg = juce::Image (juce::Image::ARGB, w, h, true);
    const auto r = getLocalBounds().toFloat();
    const auto in = r.reduced (2.0f);
    const bool eqOn = isOn();
    const int n = nBands();

    {   // Fons i graella
        juce::Graphics g (gridImg);
        g.addTransform (juce::AffineTransform::scale (scale));
        g.setColour (graphBg);
        g.fillRoundedRectangle (r, 4.0f);
        g.setFont (font (10.0f));
        // línies: cada 10 Hz fins a 100, cada 100 fins a 1k, cada 1k fins al final (les de 100, 1k i 10k, amb el número)
        std::vector<double> lines;
        for (int f = 30; f <= 100; f += 10) lines.push_back (f);
        for (int f = 200; f <= 1000; f += 100) lines.push_back (f);
        for (int f = 2000; f < 20000; f += 1000) lines.push_back (f);
        for (double f : lines)
        {
            const float x = xOfFreq (f);
            const bool major = f == 100.0 || f == 1000.0 || f == 10000.0;
            g.setColour (major ? grid.brighter (0.25f) : grid);
            g.drawVerticalLine ((int) x, in.getY(), in.getBottom());
            if (major)
            {
                g.setColour (dimText);
                g.drawText (f >= 1000.0 ? juce::String ((int) (f / 1000.0)) + "k" : juce::String ((int) f),
                            juce::Rectangle<float> (x + 3, in.getBottom() - 14, 30, 12), juce::Justification::centredLeft);
            }
        }
        const double step = range <= 3.0 ? 1.0 : range <= 6.0 ? 2.0 : range <= 12.0 ? 4.0 : 10.0;
        for (double db = -range; db <= range + 1e-9; db += step)
        {
            const float y = yOfDb (db);
            g.setColour (std::abs (db) < 1e-9 ? grid.brighter (0.4f) : grid);
            g.drawHorizontalLine ((int) y, in.getX(), in.getRight());
            g.setColour (dimText);
            g.drawText ((db > 0 ? "+" : "") + juce::String ((int) std::round (db)), juce::Rectangle<float> (in.getX() + 3, y - 12, 30, 12),
                        juce::Justification::centredLeft);
        }
    }

    {   // La corba de cada banda (fina; la triada, plena), la total (gruixuda) i els punts
        juce::Graphics g (curveImg);
        g.addTransform (juce::AffineTransform::scale (scale));
        g.reduceClipRegion (in.toNearestInt());
        const int pts = 260;
        auto curveFor = [&] (const std::function<double (double)>& resp)
        {
            juce::Path p;
            for (int i = 0; i < pts; ++i)
            {
                const double f = 20.0 * std::pow (1000.0, (double) i / (pts - 1));
                const float y = juce::jlimit (in.getY() - 2.0f, in.getBottom() + 2.0f, yOfDb (resp (f)));
                if (i == 0) p.startNewSubPath (xOfFreq (f), y); else p.lineTo (xOfFreq (f), y);
            }
            return p;
        };
        // les bandes dinàmiques: la zona del rang (del guany de la banda al guany + rang)
        if (rangeDb)
            for (int b = 0; b < n; ++b)
            {
                const pq::Band bd = band (b);
                if (! eqOn || ! pq::isDynamic (bd)) continue;
                auto lo = curveFor ([&] (double f) { return rangeDb (b, f, 0); });
                auto hi = curveFor ([&] (double f) { return rangeDb (b, f, 1); });
                if (b == selected)
                {
                    juce::Path area (hi);
                    for (int i = pts - 1; i >= 0; --i)
                    {
                        const double f = 20.0 * std::pow (1000.0, (double) i / (pts - 1));
                        area.lineTo (xOfFreq (f), juce::jlimit (in.getY() - 2.0f, in.getBottom() + 2.0f, yOfDb (rangeDb (b, f, 0))));
                    }
                    area.closeSubPath();
                    g.setColour (colourOf (b).withAlpha (0.16f));
                    g.fillPath (area);
                }
                juce::Path dashed;
                const float dash[] = { 4.0f, 3.0f };
                juce::PathStrokeType (1.0f).createDashedStroke (dashed, hi, dash, 2);
                g.setColour (colourOf (b).withAlpha (b == selected ? 0.75f : 0.35f));
                g.fillPath (dashed);
            }
        for (int b = 0; b < n; ++b)
        {
            const pq::Band bd = band (b);
            if (! bd.on || ! eqOn) continue;
            auto c = curveFor ([&] (double f) { return bandDb (b, f); });
            if (b == selected)
            {
                juce::Path fill (c);
                fill.lineTo (in.getRight(), yOfDb (0)); fill.lineTo (in.getX(), yOfDb (0)); fill.closeSubPath();
                g.setColour (colourOf (b).withAlpha (0.22f));
                g.fillPath (fill);
            }
            g.setColour (colourOf (b).withAlpha (b == selected ? 0.8f : 0.35f));
            g.strokePath (c, juce::PathStrokeType (b == selected ? 1.4f : 1.0f));
        }
        auto total = curveFor ([&] (double f) { return totalDb (f); });
        g.setColour (eqOn ? juce::Colour (0xfff2f2f2) : juce::Colour (0xfff2f2f2).withAlpha (0.35f));
        g.strokePath (total, juce::PathStrokeType (2.0f));

        for (int b = 0; b < n; ++b)
        {
            const pq::Band bd = band (b);
            const auto hp = handleOf (b);
            const bool on = bd.on && eqOn;
            const auto col = colourOf (b);
            const float rad = b == selected ? 10.0f : 9.0f;
            if (on && pq::isDynamic (bd))
            {
                // el rang (una barra des del punt) i on és ara el guany (una ratlla)
                const float y1 = juce::jlimit (in.getY() + 2.0f, in.getBottom() - 2.0f, yOfDb (bd.g + bd.range));
                g.setColour (col.withAlpha (0.8f));
                g.fillRoundedRectangle (juce::Rectangle<float> (hp.x - 2.0f, std::min (hp.y, y1), 4.0f, std::abs (y1 - hp.y)), 2.0f);
                g.fillEllipse (hp.x - 4.0f, y1 - 4.0f, 8.0f, 8.0f);
                if (dynDb)
                {
                    const float yl = juce::jlimit (in.getY() + 2.0f, in.getBottom() - 2.0f, yOfDb (bd.g + dynDb (b)));
                    g.setColour (juce::Colours::white.withAlpha (0.9f));
                    g.fillRect (juce::Rectangle<float> (hp.x - 8.0f, yl - 1.0f, 16.0f, 2.0f));
                }
            }
            g.setColour (on ? col.withAlpha (b == dragBand || b == selected ? 0.95f : 0.75f) : graphBg.brighter (0.15f));
            g.fillEllipse (hp.x - rad, hp.y - rad, 2 * rad, 2 * rad);
            g.setColour (b == selected ? juce::Colours::white : (on ? col.brighter (0.5f) : col.withAlpha (0.6f)));
            g.drawEllipse (hp.x - rad, hp.y - rad, 2 * rad, 2 * rad, b == selected ? 2.0f : 1.5f);
            g.setColour (on ? juce::Colours::black : col.withAlpha (0.8f));
            g.setFont (font (10.5f, true));
            g.drawText (juce::String (b + 1), juce::Rectangle<float> (hp.x - rad, hp.y - rad, 2 * rad, 2 * rad), juce::Justification::centred);
        }
        // els filtres de tall (LC, HC): apagats, només la vora
        for (size_t k = 0; k < cuts.size(); ++k)
        {
            const int idx = n + (int) k;
            const auto hp = handleOf (idx);
            const bool on = cuts[k].on();
            const auto box = juce::Rectangle<float> (hp.x - 11, hp.y - 8, 22, 16);
            if (on)
            {
                g.setColour (cutColour.withAlpha (idx == dragBand ? 0.95f : 0.75f));
                g.fillRoundedRectangle (box, 4.0f);
            }
            g.setColour (on ? cutColour.brighter (0.4f) : cutColour.withAlpha (0.55f));
            g.drawRoundedRectangle (box, 4.0f, 1.5f);
            g.setColour (on ? juce::Colours::black : cutColour.withAlpha (0.7f));
            g.setFont (font (10.0f, true));
            g.drawText (cuts[k].label, box, juce::Justification::centred);
        }
        g.setColour (dimText);
        g.setFont (font (10.0f));
        g.drawText (juce::String::fromUTF8 (n == 0 ? "doble clic: una banda nova · clic dret: l'escala"
                                                   : "doble clic: banda nova / ON · arrossega: freq./guany · roda: Q · ⌘ + arrossega: rang dinàmic · clic dret: forma"),
                    in.reduced (4.0f).removeFromTop (12), juce::Justification::topRight);
    }
}

void EqGraph::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat();
    g.fillAll (backdrop);
    if (! ready())
    {
        g.setColour (graphBg);
        g.fillRoundedRectangle (r, 4.0f);
        return;
    }
    // Les capes es fan a la resolució real de la pantalla (Retina, escala de la finestra)
    const float scale = juce::jlimit (0.5f, 4.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    const uint64_t sg = signature();
    if (sg != layersSig || std::abs (scale - layersScale) > 0.01f || layersSize != getLocalBounds() || ! gridImg.isValid())
    {
        renderLayers (scale);
        layersSig = sg; layersScale = scale; layersSize = getLocalBounds();
    }
    lastSig = sg;
    g.drawImage (gridImg, r);

    // RTA (de -90 a 0 dBFS sobre tota l'alçada)
    if (! rta.empty())
    {
        const auto in = r.reduced (2.0f);
        juce::Path p;
        const int n = (int) rta.size();
        p.startNewSubPath (in.getX(), in.getBottom());
        for (int i = 0; i < n; ++i)
        {
            const float x = in.getX() + in.getWidth() * ((float) i + 0.5f) / (float) n;
            const float y = in.getBottom() - in.getHeight() * juce::jlimit (0.0f, 1.0f, (rta[(size_t) i] + 90.0f) / 90.0f);
            p.lineTo (x, y);
        }
        p.lineTo (in.getRight(), in.getBottom());
        p.closeSubPath();
        g.setColour (meterOk.withAlpha (0.18f));
        g.fillPath (p);
        g.setColour (meterOk.withAlpha (0.45f));
        g.strokePath (p, juce::PathStrokeType (1.0f));
    }
    g.drawImage (curveImg, r);
}

void EqGraph::mouseDown (const juce::MouseEvent& e)
{
    if (! ready()) return;
    const int b = bandAt (e.position, 14.0f);
    const int n = nBands();
    if (e.mods.isPopupMenu())
    {
        if (b >= 0 && b < n) { selected = b; if (onSelect) onSelect (b); if (menu) menu (b); }
        else
        {
            juce::PopupMenu m;
            m.addSectionHeader (juce::String::fromUTF8 ("Escala del gràfic"));
            for (double v : { 3.0, 6.0, 12.0, 30.0 }) m.addItem ((int) v, juce::String::fromUTF8 ("±") + juce::String ((int) v) + " dB", true, std::abs (range - v) < 0.01);
            juce::Component::SafePointer<EqGraph> sp (this);
            m.showMenuAsync (juce::PopupMenu::Options(), [sp] (int r) { if (sp != nullptr && r > 0) { sp->range = r; sp->repaint(); } });
        }
        return;
    }
    if (b >= 0 && b < n && e.mods.isAltDown()) { if (remove) remove (b); return; }
    dragBand = b;
    dragRange = b >= 0 && b < n && e.mods.isCommandDown() && setRange && pq::hasGain (band (b).shape);
    if (b >= 0 && b < n) { selected = b; if (onSelect) onSelect (b); }
    repaint();
}

void EqGraph::mouseDrag (const juce::MouseEvent& e)
{
    const int n = nBands();
    if (dragBand >= n)
    {
        // un filtre de tall: la freqüència (i, si era apagat, l'encén)
        auto& c = cuts[(size_t) (dragBand - n)];
        if (c.setFreq) c.setFreq (juce::jlimit (c.lo, c.hi, freqOfX (e.position.x)));
        if (! c.on() && c.setOn) c.setOn (true);
        return;
    }
    if (dragBand >= 0 && dragRange)
    {
        // el rang: de la banda fins on és el ratolí (amunt o avall)
        const double r = juce::jlimit (-pq::kMaxRange, pq::kMaxRange, dbOfY (e.position.y) - band (dragBand).g);
        setRange (dragBand, std::round (r * 10.0) / 10.0);
        return;
    }
    if (dragBand < 0 || ! move) return;
    const double f = freqOfX (e.position.x);
    const double db = juce::jlimit (-pq::kMaxG, pq::kMaxG, dbOfY (e.position.y));
    move (dragBand, f, db);
}

void EqGraph::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (! ready()) return;
    const int b = bandAt (e.position, 14.0f);
    const int n = nBands();
    if (b >= n) { auto& c = cuts[(size_t) (b - n)]; if (c.setOn) c.setOn (! c.on()); return; }
    if (b >= 0) { if (toggle) toggle (b); return; }
    if (add)
    {
        const int k = add (freqOfX (e.position.x), juce::jlimit (-pq::kMaxG, pq::kMaxG, dbOfY (e.position.y)));
        if (k >= 0) { selected = k; dragBand = k; if (onSelect) onSelect (k); }
    }
}

void EqGraph::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    int b = bandAt (e.position, 40.0f);
    if (b < 0 || b >= nBands()) b = selected;
    if (b < 0 || b >= nBands() || ! setQ) return;                       // (els filtres de tall no tenen Q)
    const pq::Band bd = band (b);
    if (! pq::hasQ (bd.shape)) return;
    setQ (b, juce::jlimit (pq::kMinQ, pq::kMaxQ, bd.q * std::exp (w.deltaY * 1.2)));
}

// =============================================================================================== DynGraph
uint64_t DynGraph::signature() const
{
    Sig s;
    if (! outDb) return 0;
    const bool on = ! enabled || enabled();
    s.add (on);
    if (thresholdDb) s.add ((double) thresholdDb());
    for (int i = 0; i <= 8; ++i) s.add ((double) outDb (minDb + -minDb * (float) i / 8.0f));
    if (levelDb)
    {
        const float lv = juce::jlimit (minDb, 0.0f, levelDb());
        s.add (lv > minDb + 0.5f ? (int) std::lround (lv * 2.0f) : -100000);     // el punt es mou de 0,5 en 0,5 dB
    }
    return s.h;
}

void DynGraph::update()
{
    const uint64_t sg = signature();
    if (sg != lastSig) { lastSig = sg; repaint(); }
}

void DynGraph::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat();
    g.fillAll (backdrop);
    g.setColour (graphBg);
    g.fillRoundedRectangle (r, 4.0f);
    if (! outDb) return;
    const auto in = r.reduced (4.0f);
    auto xOf = [&] (float db) { return in.getX() + in.getWidth() * (db - minDb) / -minDb; };
    auto yOf = [&] (float db) { return in.getBottom() - in.getHeight() * juce::jlimit (0.0f, 1.0f, (db - minDb) / -minDb); };

    g.setColour (grid);
    for (float db = minDb; db <= 0.0f; db += 10.0f)
    {
        g.drawVerticalLine ((int) xOf (db), in.getY(), in.getBottom());
        g.drawHorizontalLine ((int) yOf (db), in.getX(), in.getRight());
    }
    g.setColour (grid.brighter (0.3f));
    g.drawLine (xOf (minDb), yOf (minDb), xOf (0), yOf (0), 1.0f);

    const bool on = ! enabled || enabled();
    if (thresholdDb)
    {
        g.setColour (colour.withAlpha (0.35f));
        g.drawVerticalLine ((int) xOf (thresholdDb()), in.getY(), in.getBottom());
    }
    juce::Path p;
    for (int i = 0; i <= 100; ++i)
    {
        const float x = minDb + -minDb * (float) i / 100.0f;
        const float y = yOf (on ? outDb (x) : x);
        if (i == 0) p.startNewSubPath (xOf (x), y); else p.lineTo (xOf (x), y);
    }
    g.setColour (on ? colour : colour.withAlpha (0.35f));
    g.strokePath (p, juce::PathStrokeType (2.0f));

    if (levelDb)
    {
        const float lv = juce::jlimit (minDb, 0.0f, levelDb());
        if (lv > minDb + 0.5f)
        {
            const float ov = on ? outDb (lv) : lv;
            g.setColour (juce::Colours::white);
            g.fillEllipse (xOf (lv) - 3.5f, yOf (ov) - 3.5f, 7.0f, 7.0f);
        }
    }
}

