// TallsLog.h - El registre de talls del motor: per a cada tall que se sent (o bloc que no arriba a temps), què ha
// passat als últims blocs i al motor just abans. Va a "talls.log", al costat de la configuració (Application Support /
// Console Lab Mixer).
//
// El fil d'àudio apunta cada bloc (block): el marge que quedava en començar (l'hora en què sonarà la primera mostra
// de sortida menys l'hora d'ara), el que ha trigat, l'estona que ha esperat els altres fils i la tira més lenta. El
// marge en acabar (el de començar menys el que ha trigat) és el que compta: CoreAudio vol les mostres una mica abans de
// l'hora ("safety violation"; a 96 kHz / 64, uns 0,2 ms), i si no hi arriben salta blocs. Al Mac, després d'un salt
// el bloc següent comença més tard i triga més (els nuclis s'han refredat), torna a arribar tard, i s'hi pot quedar
// encallat (talls seguits: el registre ho diu). Quan hi ha un tall, copia els últims kKeep
// blocs a una cua (sense memòria nova ni bloquejos; si la cua és plena, es compten i prou). El fil de missatges hi
// apunta el que fa (note: ordres dels controls, plans nous, plugins que s'obren, desats, els fils...) i, unes quantes
// vegades per segon (drain), escriu al fitxer els talls nous amb el que ha passat abans.
//
// Amb la xarxa CLM a Windows, el tall és un avís del controlador (algú ha llegit un bloc nostre abans que hi fos), uns
// blocs després: el registre busca quin ha fet tard (cada bloc comença un buffer després de l'anterior: el que ha
// acabat més tard respecte al seu lloc), i si és perquè ha començat tard (el sistema ha aturat el fil del controlador)
// o perquè ha trigat.
#pragma once
#include <juce_core/juce_core.h>
#include <array>
#include <atomic>
#include <chrono>
#include <algorithm>
#include <climits>
#include <cstdint>
#include <deque>
#include <functional>

namespace motor
{

class TallsLog
{
public:
    static constexpr int kKeep = 16;                  // blocs de cada tall (l'últim és el del tall)
    static constexpr int kSlots = 16;                 // talls a la cua, per escriure
    static constexpr int kNoSlack = INT_MIN;          // (la targeta no ha dit l'hora del bloc)

    struct Block
    {
        int64_t at = 0;                               // (steady_clock, ns) quan ha començat
        int slackUs = kNoSlack;                       // el marge en començar
        int durUs = 0, waitUs = 0;                    // el que ha trigat; el que ha esperat els altres fils
        int slowId = -1, slowUs = 0;                  // la tira més lenta
        int lost = 0;                                 // mostres perdudes abans d'aquest bloc (AudioBlockLoad::timeline)
        int warned = 0;                               // avisos de tall del controlador (la xarxa CLM) abans d'aquest bloc
        int threads = 0;                              // fils de les tires (a més del de la targeta)
        int samples = 0;
    };

    static int64_t nowNs() { return std::chrono::duration_cast<std::chrono::nanoseconds> (std::chrono::steady_clock::now().time_since_epoch()).count(); }

    // (fil d'àudio) Cada bloc. tall: s'hi han perdut mostres que se senten; slow: el bloc ha trigat més del que dura.
    void block (const Block& b, bool tall, bool slow)
    {
        ring[(size_t) (pos++ % kKeep)] = b;
        if (! tall && ! (slow && b.at - lastSlow > 1000000000LL)) return;      // (els lents: un per segon, com a molt)
        if (! tall) lastSlow = b.at;
        const int h = head.load (std::memory_order_relaxed), t = tail.load (std::memory_order_acquire);
        if (h - t >= kSlots) { dropped.fetch_add (1, std::memory_order_relaxed); return; }
        Report& r = slots[(size_t) (h % kSlots)];
        r.tall = tall;
        r.n = (int) std::min<int64_t> (pos, kKeep);
        for (int i = 0; i < r.n; ++i) r.blocks[(size_t) i] = ring[(size_t) ((pos - r.n + i) % kKeep)];
        head.store (h + 1, std::memory_order_release);
    }

    // (fil de missatges) El que fa el motor (per saber què ha passat abans d'un tall)
    void note (const juce::String& what)
    {
        const int64_t t = nowNs();
        if (! events.empty() && events.back().what == what && t - events.back().last < 2000000000LL)
        {
            ++events.back().count; events.back().last = t;              // (el mateix seguit: "pla nou ×12")
            return;
        }
        events.push_back ({ t, t, what, 1 });
        while (events.size() > 200 || (! events.empty() && t - events.front().last > 10000000000LL)) events.pop_front();
    }

    // (fil de missatges) Escriu els talls nous. name: el nom d'una tira (id)
    void drain (const juce::File& file, double rate, const std::function<juce::String (int)>& name)
    {
        int t = tail.load (std::memory_order_relaxed);
        const int h = head.load (std::memory_order_acquire);
        if (t == h && dropped.load (std::memory_order_relaxed) == 0) return;
        juce::String out;
        for (; t != h; ++t)
        {
            // (a les ràfegues, un de sencer cada segon i els altres en una línia)
            const Report& r = slots[(size_t) (t % kSlots)];
            const int64_t at = r.blocks[(size_t) (r.n - 1)].at;
            const bool full = at - lastFull > 1000000000LL;
            if (full) lastFull = at;
            out << describe (r, rate, name, full);
        }
        tail.store (t, std::memory_order_release);
        if (const int d = dropped.exchange (0, std::memory_order_relaxed); d > 0)
            out << juce::String (d) << juce::String::fromUTF8 (" talls més (no hi cabien: no s'han apuntat)\n\n");
        if (out.isEmpty()) return;
        if (file.getSize() > 4 * 1024 * 1024) file.moveFileTo (file.getSiblingFile ("talls.old.log"));   // (que no creixi sense fi)
        file.appendText (out, false, false, "\n");
        written += out.length();
    }
    // (fil de missatges) Una línia al fitxer (en engegar: la targeta, els fils...)
    static void line (const juce::File& file, const juce::String& text)
    {
        file.appendText (juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H:%M:%S  ") + text + "\n", false, false, "\n");
    }
    int64_t written = 0;

private:
    struct Report { bool tall = false; int n = 0; std::array<Block, kKeep> blocks; };
    struct Event { int64_t first = 0, last = 0; juce::String what; int count = 1; };

    std::array<Block, kKeep> ring {};
    int64_t pos = 0, lastSlow = 0;                     // (només el fil d'àudio)
    std::array<Report, kSlots> slots {};
    std::atomic<int> head { 0 }, tail { 0 }, dropped { 0 };
    std::deque<Event> events;                         // (només el fil de missatges)
    int64_t lastFull = 0;                             // (només el fil de missatges)

    static juce::String ms (int us) { return juce::String (us / 1000.0, 2).replace (".", ","); }
    static juce::String clock (int64_t at)
    {
        // (steady_clock -> l'hora del rellotge)
        const juce::Time t = juce::Time::getCurrentTime() - juce::RelativeTime::milliseconds ((nowNs() - at) / 1000000);
        return t.formatted ("%H:%M:%S.") + juce::String (t.getMilliseconds()).paddedLeft ('0', 3);
    }

    static constexpr int kShow = 10;                  // blocs que s'escriuen (els últims)

    juce::String describe (const Report& r, double rate, const std::function<juce::String (int)>& name, bool full) const
    {
        const Block& last = r.blocks[(size_t) (r.n - 1)];
        const int periodUs = rate > 0 ? (int) std::lround (last.samples * 1.0e6 / rate) : 0;
        juce::String s;
        s << clock (last.at) << "  ";
        if (r.tall && last.lost == 0 && last.warned > 0)
            s << juce::String::fromUTF8 ("TALL a la xarxa CLM") << (last.warned > 1 ? juce::String::fromUTF8 (" ×") + juce::String (last.warned) : juce::String());
        else if (r.tall) s << "TALL: " << last.lost << juce::String::fromUTF8 (" mostres (") << ms ((int) std::lround (last.lost * 1.0e6 / std::max (1.0, rate))) << " ms)";
        else s << juce::String::fromUTF8 ("BLOC LENT: ") << ms (last.durUs) << " ms";
        if (full)
        {
            s << juce::String::fromUTF8 ("  ·  bloc de ") << last.samples << " (" << ms (periodUs) << " ms)  ·  " << last.threads << " fils\n";
            s << juce::String::fromUTF8 ("    marge   durada   acaba   espera   la tira més lenta   (ms; l'últim és aquest)\n");
        }
        auto endOf = [] (const Block& b) { return b.slackUs == kNoSlack ? kNoSlack : b.slackUs - b.durUs; };
        // el normal: la mitjana dels blocs que no venen d'un tall (per comparar-hi el d'abans del tall)
        double nSlack = 0, nDur = 0; int nn = 0, nd = 0, withLoss = 0;
        // (sense l'hora de la targeta, Windows: el tall és el mateix bloc, que ha trigat més del que dura)
        auto lateOne = [periodUs] (const Block& b) { return b.slackUs == kNoSlack && b.lost != 0 && b.durUs > periodUs; };
        // (la xarxa CLM: qui ha fet tard. Cada bloc, al seu lloc: un buffer després de l'anterior, des del que ha
        // començat més d'hora. El retard d'un bloc és quant ha acabat després del seu lloc; el de l'últim, quant ha
        // començat tard: el que ha trigat no hi compta, perquè l'avís ha arribat abans. Començar tard és el retard
        // propi: després d'un bloc llarg, el següent comença tard perquè l'esperava, i la culpa és del llarg)
        int culprit = -1;
        int64_t lateNs = 0, startLateNs = 0;
        if (last.warned > 0 && rate > 0)
        {
            const int64_t per = (int64_t) std::llround (last.samples * 1.0e9 / rate);
            auto startOf = [] (const Block& b) { return b.at - (int64_t) b.durUs * 1000; };
            int64_t anchor = INT64_MAX, prevEnd = INT64_MIN;
            for (int i = 0; i < r.n; ++i) anchor = std::min (anchor, startOf (r.blocks[(size_t) i]) - i * per);
            for (int i = 0; i < r.n; ++i)
            {
                const Block& b = r.blocks[(size_t) i];
                const int64_t place = anchor + i * per;
                const int64_t own = startOf (b) - std::max (place, prevEnd);
                const int64_t late = i == r.n - 1 ? own : b.at - (place + per);
                if (culprit < 0 || late > lateNs) { culprit = i; lateNs = late; startLateNs = own; }
                prevEnd = b.at;
            }
        }
        for (int i = 0; i < r.n; ++i)
        {
            const Block& b = r.blocks[(size_t) i];
            if (full && i >= r.n - kShow)
                s << "    " << (b.slackUs == kNoSlack ? juce::String ("  -  ") : ms (b.slackUs)).paddedLeft (' ', 5)
                  << "   " << ms (b.durUs).paddedLeft (' ', 6) << "   " << (endOf (b) == kNoSlack ? juce::String ("  -  ") : ms (endOf (b))).paddedLeft (' ', 5)
                  << "   " << ms (b.waitUs).paddedLeft (' ', 6) << "   "
                  << (b.slowId >= 0 ? name (b.slowId) + " " + ms (b.slowUs) : juce::String ("-"))
                  << (lateOne (b) ? juce::String::fromUTF8 ("   <- tard: un tall de ") + juce::String (b.lost) + " mostres"
                      : b.lost != 0 ? juce::String::fromUTF8 ("   <- abans d'aquest bloc s'han perdut ") + juce::String (b.lost) + " mostres"
                      : i == culprit && lateNs > 0 ? juce::String::fromUTF8 ("   <- ha fet tard (") + ms ((int) (lateNs / 1000)) + " ms)"
                      : b.warned > 0 ? juce::String::fromUTF8 ("   <- l'avís de la xarxa CLM") : juce::String())
                  << "\n";
            if (b.lost != 0 || b.warned > 0) ++withLoss;
            else if (i < r.n - 1)
            {
                nDur += b.durUs; ++nd;
                if (b.slackUs != kNoSlack) { nSlack += b.slackUs; ++nn; }
            }
        }
        // què en diem. El tall és d'abans de l'últim bloc: ve del bloc d'abans, si ha acabat massa just (CoreAudio vol
        // les mostres una mica abans de l'hora: amb un marge en acabar de menys d'un ~30 % del bloc, hi arriba tard).
        // Si ha començat tard, o ha trigat més del normal, es diu; si ha acabat amb marge, el salt no és del motor.
        s << (full ? juce::String::fromUTF8 ("    => ") : juce::String::fromUTF8 ("  => "));
        const Block* prev = r.n >= 2 ? &r.blocks[(size_t) (r.n - 2)] : nullptr;
        // un bloc llarg: quant ha trigat i per què (ha esperat un altre fil, o la tira més lenta; si aquesta tira sol
        // trigar molt menys, és que el sistema ha aturat el fil enmig)
        auto whyLong = [&] (const Block& c)
        {
            juce::String t = juce::String::fromUTF8 ("ha trigat ") + ms (c.durUs) + juce::String::fromUTF8 (" ms (el buffer en dona ") + ms (periodUs)
                           + (nd > 0 ? juce::String::fromUTF8 (", el normal ") + ms ((int) (nDur / nd)) : juce::String()) + ")";
            if (c.waitUs > periodUs / 3) t << juce::String::fromUTF8 (": ha esperat un altre fil ") << ms (c.waitUs);
            else if (c.slowId >= 0 && c.slowUs > periodUs / 3)
            {
                t << juce::String::fromUTF8 (": la tira més lenta, ") << name (c.slowId) << " " << ms (c.slowUs);
                double same = 0; int ns = 0, other = 0;
                for (int i = 0; i < r.n; ++i)
                    if (const Block& b = r.blocks[(size_t) i]; &b != &c && b.slowId >= 0)
                    {
                        if (b.slowId == c.slowId) { same += b.slowUs; ++ns; }
                        other = std::max (other, b.slowUs);
                    }
                const int normal = ns > 0 ? (int) (same / ns) : other;
                if (normal > 0 && c.slowUs > 3 * normal)
                    t << (ns > 0 ? juce::String::fromUTF8 (" (sol trigar-ne ") : juce::String::fromUTF8 (" (sol trigar-ne menys de "))
                      << ms (normal) << juce::String::fromUTF8 (": el sistema ha aturat el fil enmig)");
            }
            return t;
        };
        const int tight = std::max (150, periodUs * 3 / 10);
        if (last.warned > 0 && last.lost == 0)
        {
            // (la xarxa CLM: el bloc que ha fet tard, i per què)
            const int lateUs = (int) (lateNs / 1000), startUs = (int) (startLateNs / 1000);
            if (culprit < 0 || lateUs < periodUs / 4)
                s << juce::String::fromUTF8 ("els blocs del motor han anat a l'hora: el tall ve de la xarxa (el servei o la targeta)");
            else
            {
                const Block& c = r.blocks[(size_t) culprit];
                s << juce::String::fromUTF8 ("ha fet tard el bloc de les ") << clock (c.at) << " (" << ms (lateUs) << " ms)";
                juce::StringArray why;
                if (startUs > periodUs / 3)
                    why.add (juce::String::fromUTF8 ("ha començat ") + ms (startUs) + juce::String::fromUTF8 (" ms tard (el sistema ha despertat tard el fil del controlador)"));
                if (culprit < r.n - 1 && (nd == 0 || c.durUs > nDur / nd + 100)) why.add (whyLong (c));
                if (! why.isEmpty()) s << ": " << why.joinIntoString ("; ");
            }
        }
        else if (last.slackUs == kNoSlack && last.durUs > periodUs)
            s << juce::String::fromUTF8 ("aquest bloc ") << whyLong (last);       // (sense l'hora de la targeta: el tall, o un bloc lent)
        else if (prev == nullptr || prev->slackUs == kNoSlack)
            s << juce::String::fromUTF8 ("no se sap (la targeta no diu l'hora dels blocs)");
        else if (endOf (*prev) < tight)
        {
            s << juce::String::fromUTF8 ("el bloc d'abans ha acabat massa just (li quedaven ") << ms (endOf (*prev)) << " ms)";
            juce::StringArray why;
            if (nn > 0 && prev->slackUs < nSlack / nn - 100)
                why.add (juce::String::fromUTF8 ("ha començat tard (marge ") + ms (prev->slackUs) + juce::String::fromUTF8 (", el normal ") + ms ((int) (nSlack / nn)) + ")");
            if (nd > 0 && prev->durUs > nDur / nd + 100)
                why.add (juce::String::fromUTF8 ("ha trigat més del normal (") + ms (prev->durUs) + juce::String::fromUTF8 (", el normal ") + ms ((int) (nDur / nd)) + ")");
            if (prev->waitUs > periodUs / 3) why.add (juce::String::fromUTF8 ("ha esperat un altre fil ") + ms (prev->waitUs));
            else if (prev->slowId >= 0 && prev->slowUs > periodUs / 3) why.add (juce::String::fromUTF8 ("la tira més lenta, ") + name (prev->slowId) + " " + ms (prev->slowUs));
            if (nn == 0) why.add (juce::String::fromUTF8 ("ha trigat ") + ms (prev->durUs) + juce::String::fromUTF8 (" i ha començat amb ") + ms (prev->slackUs) + " de marge");
            if (! why.isEmpty()) s << ": " << why.joinIntoString ("; ");
        }
        else s << juce::String::fromUTF8 ("el motor ha anat bé (al bloc d'abans li quedaven ") << ms (endOf (*prev))
               << juce::String::fromUTF8 (" ms en acabar): el salt ve de la targeta o del sistema");
        if (withLoss >= r.n / 2 && r.n >= 4) s << juce::String::fromUTF8 ("  [ENCALLAT: talls seguits]");
        s << "\n";
        if (! full) return s;
        // el que ha passat al motor els 3 segons d'abans
        juce::String ev;
        for (const auto& e : events)
            if (e.last > last.at - 3000000000LL && e.first <= last.at)
                ev << "    " << clock (e.first) << "  " << e.what << (e.count > 1 ? juce::String::fromUTF8 (" ×") + juce::String (e.count) : juce::String()) << "\n";
        s << (ev.isEmpty() ? juce::String::fromUTF8 ("    (abans, res al motor)\n") : juce::String::fromUTF8 ("    abans:\n") + ev) << "\n";
        return s;
    }
};

} // namespace motor
