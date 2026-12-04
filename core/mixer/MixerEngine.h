// mixer/MixerEngine.h - El so del Console Lab Mixer.
//
// Cada tira (canal, bus, matriu o main: totes iguals) fa: entrada (entrades físiques i els envios que li arriben) ->
// guany i fase -> LO CUT / HI CUT -> GATE -> EQ -> COMP -> inserts -> DELAY -> [pre] -> mute, fader i pan -> [post].
// El DELAY (0..500 ms) és el retard que es vol (alinear micros o altaveus): la compensació de latència no el compta.
// Els llocs GATE i COMP fan servir el processador propi de la WING (wing::Engine::NativeChain) amb qualsevol model de
// dinàmica (wingdyn/) o circuit de Console Lab.
//
// El graf és lliure: qualsevol tira pot enviar a qualsevol altra mentre no faci un bucle (el model no ho deixa; si en
// arriba un, aquí es descarta l'envio). Cada tira LLEGEIX el que li arriba de les seves fonts i només escriu els seus
// buffers: les tires d'un mateix nivell del graf (que no depenen l'una de l'altra) es fan en paral·lel (TaskPool).
//
// Latència: cada tira en té una (circuit 1176, plugins); cada envio es retarda perquè tot arribi alineat a la tira
// que el rep, i les sortides físiques també s'alineen entre elles.
//
// Sense talls quan canvia la latència (un plugin que entra, surt o s'apaga): els retards de compensació treballen
// sempre (també a 0), així sempre tenen el so d'abans, i quan canvia el retard passen del vell al nou amb un fos
// encreuat (kFadeMs) en lloc de saltar. Un insert que entra deixa passar el so sec mentre s'omple (la seva latència)
// i després fon cap al processat; un que s'apaga fon cap al sec. (Si se'n treu un d'encès, l'app primer l'apaga.)
//
// Monitors (solo): un per control (MixState::mons), que es fan després de totes les tires (al fil d'àudio, sense
// paral·lel: només sumen). A cada un hi arriben les tires amb SOLO d'aquell control (PFL: pre; AFL: post) o, si no en té
// cap, la seva font (el main). Les fonts s'alineen entre elles i amb les sortides del main; un solo no canvia mai la
// latència del main. Una font que surt d'un monitor fa una rampa a zero (es queda un pla més, amb guany 0) i una que hi
// entra, una rampa des de zero: sense clics. El so de cada monitor va al seu MonRing (l'app l'envia al control) i, si
// el control ho tria (MonCfg::phys), també directe a dues sortides de la targeta.
//
// Fils: publish() (fil de missatges) fa un pla nou (ordre, nivells, retards, objectes de cada tira) i el passa al fil
// d'àudio sense bloquejar; el fil d'àudio el pren a l'inici del bloc i torna el vell, que s'esborra al fil de
// missatges (collect). El fil d'àudio no demana memòria ni n'allibera.
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <map>
#include <memory>
#include <thread>
#include <vector>
#include "MixerState.h"
#include "TaskPool.h"
#include "../WingEngine.h"
#include "../Rta.h"                                // m32::Rta: l'analitzador de l'EQ

namespace mixer {

class Engine
{
public:
    static constexpr int kChunk = 256;               // el bloc es fa a trossos d'aquesta mida
    static constexpr int kMaxPhys = 256;             // entrades i sortides físiques
    static constexpr double kFadeMs = 20.0;          // el fos quan canvia un retard o entra / surt un insert
    static constexpr int kMaxIns = 16;               // inserts per tira amb fos (els de més, sense)

    // Mesuradors d'una tira (el fil d'àudio hi escriu el pic; la interfície el llegeix i el posa a zero)
    // gateGr no és un pic: és la reducció del GATE ara mateix (la del final de l'últim bloc, amb una resolució de
    // kGateMeter mostres), perquè la barra segueixi l'atac, el hold i l'alliberament de la porta. Es llegeix sense posar-lo
    // a zero (si la porta és apagada, val 0).
    struct Meters
    {
        std::atomic<float> inL { 0 }, inR { 0 };       // després del guany d'entrada (el nivell que veuen GATE i COMP)
        std::atomic<float> preL { 0 }, preR { 0 }, postL { 0 }, postR { 0 }, gateGr { 0 }, dynGr { 0 };   // GR en dB (positiu)
        std::array<std::atomic<float>, pq::kMaxBands> eqDyn {};   // la variació d'ara (dB) de cada banda dinàmica de l'EQ
        std::atomic<float> cost { -1 };               // el que costa la tira: ns per mostra, mitjana (-1: encara no)
    };
    static constexpr int kGateMeter = 32;

    Engine() = default;
    ~Engine() { delete pending.exchange (nullptr); delete current; collect(); }

    // Fil de missatges. Després d'un canvi de freqüència cal tornar a publicar (els filtres es tornen a fer).
    void prepare (double sampleRate)
    {
        fs.store (sampleRate > 0 ? sampleRate : 48000.0);
        reg.clear();
    }
    void setRunner (TaskRunner* r) { runner.store (r != nullptr ? r : &serial); }

    // Fil de missatges: el pla per a aquest estat
    void publish (const MixState& st)
    {
        collect();
        const double rate = fs.load();
        auto* p = new Plan();
        p->fs = rate;
        p->fade = std::max (1, (int) std::lround (rate * kFadeMs * 0.001));
        std::map<int, int> index;                     // id -> posició al pla
        for (const auto& s : st.strips) index[s.id] = (int) p->strips.size(), p->strips.emplace_back();
        const int n = (int) p->strips.size();

        // Envios (arestes) i ordre: Kahn; el que fa bucle es descarta
        struct E { int src, dst; const SendCfg* s; };
        std::vector<E> edges;
        for (const auto& s : st.strips)
            for (const auto& snd : s.sends)
            {
                auto it = index.find (snd.to);
                if (it != index.end() && it->second != index[s.id]) edges.push_back ({ index[s.id], it->second, &snd });
            }
        std::vector<int> indeg ((size_t) n, 0), level ((size_t) n, 0), order;
        std::vector<std::vector<int>> outE ((size_t) n);
        for (int k = 0; k < (int) edges.size(); ++k) { indeg[(size_t) edges[(size_t) k].dst]++; outE[(size_t) edges[(size_t) k].src].push_back (k); }
        for (int i = 0; i < n; ++i) if (indeg[(size_t) i] == 0) order.push_back (i);
        for (size_t h = 0; h < order.size(); ++h)
            for (int k : outE[(size_t) order[h]])
            {
                const int d = edges[(size_t) k].dst;
                level[(size_t) d] = std::max (level[(size_t) d], level[(size_t) order[h]] + 1);
                if (--indeg[(size_t) d] == 0) order.push_back (d);
            }
        std::vector<bool> placed ((size_t) n, false);
        for (int i : order) placed[(size_t) i] = true;

        // Latència de cada tira i arribada (A: quan arriba el senyal a l'entrada, respecte a les entrades físiques)
        std::vector<int> lat ((size_t) n, 0), arr ((size_t) n, 0);
        for (const auto& s : st.strips)
        {
            int l = 0;
            if (s.gate.on && s.gate.cfg.fet.on) l += wing::Fet1176Circuit::kLatency;
            if (s.dyn.on && s.dyn.cfg.fet.on) l += wing::Fet1176Circuit::kLatency;
            for (const DynSlotCfg* sl : { &s.gate, &s.dyn }) if (sl->on && sl->proc) l += std::max (0, sl->proc->latency());   // (un plugin al lloc)
            for (const auto& in : s.ins) if (in.on && in.proc) l += std::max (0, in.proc->latency());
            lat[(size_t) index[s.id]] = l;
        }
        auto tapT = [&] (int i, int tap) { return arr[(size_t) i] + (tap == TapInput ? 0 : lat[(size_t) i]); };
        for (int i : order)
            for (int k : outE[(size_t) i])
            {
                const E& e = edges[(size_t) k];
                arr[(size_t) e.dst] = std::max (arr[(size_t) e.dst], tapT (e.src, e.s->tap));
            }

        // Les tires
        int maxLevel = 0;
        for (const auto& s : st.strips)
        {
            const int i = index[s.id];
            if (! placed[(size_t) i]) continue;
            PlanStrip& ps = p->strips[(size_t) i];
            auto& r = reg.strips[s.id];
            if (r.dsp == nullptr) { r.dsp = std::make_shared<StripDsp>(); r.sig.clear(); }
            if (r.sig != s.sig || r.cfg == nullptr) { r.sig = s.sig; ++r.ver; }
            r.cfg = std::make_shared<StripCfg> (s);
            r.cfg->sends.clear();
            ps.dsp = r.dsp; ps.cfg = r.cfg; ps.ver = r.ver;
            ps.latency = lat[(size_t) i];
            r.latency = ps.latency;
            ps.physDelay = arr[(size_t) i];
            ps.physDl = nullptr;                      // (només les tires que reben envios: les altres no en tindran mai)
            // DELAY: des que n'hi ha hagut un, el retard hi és sempre (apagat: a 0, amb fos); el primer comença a 0 i fon cap al temps
            {
                const int chans = s.stereo ? 2 : 1;
                ps.dlySamples = s.dlyOn ? std::clamp ((int) std::lround (s.dlyMs * 0.001 * rate), 0, (int) std::lround (kMaxDelayMs * 0.001 * rate)) : 0;
                if (r.dly != nullptr && r.dly->chans != chans) r.dly = nullptr;          // (ha passat a mono / estèreo)
                if (r.dly == nullptr && ps.dlySamples > 0)
                {
                    // de la mida màxima (no creix mentre sona); comença a 0 i sense so d'abans (encara no el veu el fil d'àudio)
                    r.dly = std::make_shared<Delay> ((int) std::lround (kMaxDelayMs * 0.001 * rate), chans);
                    for (int k = 0; k < chans; ++k) { r.dly->cur[k] = 0; r.dly->fpos[k] = p->fade; r.dly->hist[k] = 0; }
                }
                ps.dly = r.dly;
            }
            ps.meters = r.meters != nullptr ? r.meters : (r.meters = std::make_shared<Meters>());
            maxLevel = std::max (maxLevel, level[(size_t) i]);
        }
        std::map<std::pair<int, int>, bool> keepEdges;
        for (const auto& e : edges)
        {
            if (! placed[(size_t) e.src] || ! placed[(size_t) e.dst]) continue;
            const int srcId = st.strips[(size_t) e.src].id, dstId = st.strips[(size_t) e.dst].id;
            auto& r = reg.edges[{ srcId, dstId }];
            keepEdges[{ srcId, dstId }] = true;
            if (r.dsp == nullptr) r.dsp = std::make_shared<EdgeDsp>();
            PlanEdge pe;
            pe.src = e.src; pe.tap = e.s->tap; pe.dsp = r.dsp;
            pe.delay = arr[(size_t) e.dst] - tapT (e.src, e.s->tap);
            pe.dl = needDelay (r.dl, pe.delay, 2);
            const StripCfg& src = st.strips[(size_t) e.src];
            const StripCfg& dst = st.strips[(size_t) e.dst];
            pe.srcMono = ! src.stereo && e.s->tap != TapPost;
            gains (pe, e.s->on ? e.s->lvl : -200.0f, e.s->pan, pe.srcMono, dst.stereo);
            p->strips[(size_t) e.dst].in.push_back (pe);
        }
        for (const auto& s : st.strips)
        {
            PlanStrip& ps = p->strips[(size_t) index[s.id]];
            if (! ps.in.empty() && ps.cfg != nullptr) ps.physDl = needDelay (reg.strips[s.id].physDl, ps.physDelay, 2);
        }
        // Nivells, i quanta feina té el més ample (una tira = 1; un plugin, 4 més)
        p->levels.assign ((size_t) maxLevel + 1, {});
        for (int i : order) p->levels[(size_t) level[(size_t) i]].push_back (i);
        int widest = 0;
        levelIds.assign (p->levels.size(), {});
        for (size_t l = 0; l < p->levels.size(); ++l)
            for (int i : p->levels[l]) levelIds[l].push_back (st.strips[(size_t) i].id);
        for (const auto& lv : p->levels)
        {
            int u = 0;
            for (int i : lv)
            {
                u += 1;
                if (const auto& cfg = p->strips[(size_t) i].cfg)
                {
                    for (const auto& in : cfg->ins) if (in.on && in.proc) u += 4;
                    for (const DynSlotCfg* sl : { &cfg->gate, &cfg->dyn }) if (sl->on && sl->proc) u += 4;
                }
            }
            widest = std::max (widest, u);
        }
        work = widest;

        // Sortides físiques: alineades al senyal que arriba més tard
        int maxT = 0;
        std::vector<std::pair<OutCfg, int>> outs;
        for (const auto& o : st.outs)
        {
            auto it = index.find (o.strip);
            if (it == index.end() || ! placed[(size_t) it->second] || o.phys < 0 || o.phys >= kMaxPhys) continue;
            outs.push_back ({ o, it->second });
            maxT = std::max (maxT, tapT (it->second, o.tap));
        }
        std::map<int, bool> keepOuts;
        for (const auto& [o, i] : outs)
        {
            auto& r = reg.outs[o.phys];
            keepOuts[o.phys] = true;
            PlanOut po;
            po.phys = o.phys; po.src = i; po.tap = o.tap;
            po.side = (! st.strips[(size_t) i].stereo && o.tap != TapPost) ? 0 : std::clamp (o.side, 0, 1);
            po.delay = maxT - tapT (i, o.tap);
            po.dl = needDelay (r.dl, po.delay, 1);
            p->outs.push_back (po);
        }
        p->latency = maxT;

        // Els monitors (un per control): les fonts, alineades al senyal que arriba més tard (com a mínim, amb el main)
        std::map<int, bool> keepMons;
        for (const auto& mc : st.mons)
        {
            if (keepMons.count (mc.key)) continue;
            keepMons[mc.key] = true;
            auto& rm = reg.mon[mc.key];
            if (rm.dsp == nullptr) rm.dsp = std::make_shared<MonDsp>();
            if (rm.meters == nullptr) rm.meters = std::make_shared<Meters>();
            PlanMon pm;
            pm.key = mc.key; pm.dsp = rm.dsp; pm.meters = rm.meters; pm.out = mc.out;
            pm.phys = mc.phys >= 0 && mc.phys < kMaxPhys ? mc.phys : -1;
            int monT = maxT;
            std::map<std::pair<int, int>, bool> keep;                 // (id, presa)
            for (const auto& m : mc.src)
            {
                auto it = index.find (m.strip);
                if (it == index.end() || ! placed[(size_t) it->second] || keep.count ({ m.strip, m.tap })) continue;
                keep[{ m.strip, m.tap }] = true;
                monT = std::max (monT, tapT (it->second, m.tap));
            }
            auto edge = [&] (int srcId, int tap, bool on)
            {
                auto it = index.find (srcId);
                if (it == index.end() || ! placed[(size_t) it->second]) return;
                const int i = it->second;
                auto& r = rm.src[{ srcId, tap }];
                if (r.dsp == nullptr) r.dsp = std::make_shared<EdgeDsp>();
                PlanEdge pe;
                pe.src = i; pe.tap = tap; pe.dsp = r.dsp;
                pe.delay = std::max (0, monT - tapT (i, tap));
                pe.dl = needDelay (r.dl, pe.delay, 2);
                pe.srcMono = ! st.strips[(size_t) i].stereo && tap != TapPost;
                // a 0 dB: una presa mono, igual als dos costats (com el PFL d'una taula); estèreo, L a L i R a R
                const float g = on ? 1.0f : 0.0f;
                pe.gain[0] = g; pe.gain[1] = 0.0f; pe.gain[2] = pe.srcMono ? g : 0.0f; pe.gain[3] = pe.srcMono ? 0.0f : g;
                pm.in.push_back (pe);
            };
            for (const auto& [k, on] : keep) edge (k.first, k.second, true);
            for (auto it = rm.src.begin(); it != rm.src.end();)
                if (keep.count (it->first)) ++it;
                else { edge (it->first.first, it->first.second, false); it = rm.src.erase (it); }   // (rampa a zero; el pla següent ja no la porta)
            pm.gain = wing::Engine::dbGain (mc.lvl) * (mc.dim ? wing::Engine::dbGain (mc.dimDb) : 1.0f);
            pm.mono = mc.mono;
            p->mons.push_back (std::move (pm));
        }
        for (auto it = reg.mon.begin(); it != reg.mon.end();)
            it = keepMons.count (it->first) ? std::next (it) : reg.mon.erase (it);

        // Gravar: cada font, alineada a la que arriba més tard (les pistes queden a lloc entre elles)
        {
            int recT = 0;
            for (const auto& r : recSrc)
                if (auto it = index.find (r.strip); it != index.end() && placed[(size_t) it->second]) recT = std::max (recT, tapT (it->second, r.tap));
            std::map<std::pair<int, int>, bool> keepRec;
            recMono.clear();
            for (int k = 0; k < (int) recSrc.size(); ++k)
            {
                const auto& r = recSrc[(size_t) k];
                auto it = index.find (r.strip);
                if (it == index.end() || ! placed[(size_t) it->second]) { recMono.push_back (false); continue; }   // (ja no hi és: res)
                const int i = it->second;
                auto pr = std::make_unique<PlanRec>();
                pr->k = k; pr->src = i; pr->tap = r.tap;
                pr->mono = ! st.strips[(size_t) i].stereo && r.tap != TapPost;
                pr->delay = recT - tapT (i, r.tap);
                keepRec[{ r.strip, r.tap }] = true;
                pr->dl = needDelay (reg.rec[{ r.strip, r.tap }].dl, pr->delay, 2);
                recMono.push_back (pr->mono);
                p->rec.push_back (std::move (pr));
            }
            for (auto it = reg.rec.begin(); it != reg.rec.end();) it = keepRec.count (it->first) ? std::next (it) : reg.rec.erase (it);
        }

        // Escoltar: l'anell de cada tira es queda mentre s'escolti (l'entrada; i, a part, els de la mescla automàtica: el
        // d'abans del fader, el de l'entrada i el de l'entrada del main)
        struct Set { int tap; const std::vector<int>& ids; std::map<int, std::shared_ptr<MonRing>>& rings; int frames; };
        const std::vector<int> mixIds = preMixId >= 0 && ! preListenIds.empty() ? std::vector<int> { preMixId } : std::vector<int> {};
        for (const Set& set : { Set { TapInput, listenIds, reg.listen, 1 << 16 }, Set { TapPre, preListenIds, reg.pre, 1 << 15 },
                                Set { TapInput, preListenIds, reg.preIn, 1 << 15 }, Set { TapInput, mixIds, reg.mix, 1 << 15 } })
        {
            std::map<int, std::shared_ptr<MonRing>> keep;
            for (int id : set.ids)
                if (auto it = index.find (id); it != index.end() && placed[(size_t) it->second] && keep.count (id) == 0)
                {
                    auto& r = set.rings[id];
                    if (r == nullptr) r = std::make_shared<MonRing> (set.frames);
                    keep[id] = r;
                    p->listen.push_back ({ it->second, set.tap, r });
                }
            set.rings.swap (keep);
        }
        // (la mescla automàtica) quan arriba al main el so d'abans del fader de cada tira
        preAlign.clear();
        if (auto m = index.find (preMixId); m != index.end() && placed[(size_t) m->second])
            for (int id : preListenIds)
                if (auto it = index.find (id); it != index.end() && placed[(size_t) it->second])
                    preAlign[id] = arr[(size_t) m->second] - tapT (it->second, TapPre);

        // El que ja no hi és surt del registre (el pla vell en guarda una còpia fins que es retira)
        for (auto it = reg.strips.begin(); it != reg.strips.end();)
            it = index.count (it->first) ? std::next (it) : reg.strips.erase (it);
        for (auto it = reg.edges.begin(); it != reg.edges.end();)
            it = keepEdges.count (it->first) ? std::next (it) : reg.edges.erase (it);
        for (auto it = reg.outs.begin(); it != reg.outs.end();)
            it = keepOuts.count (it->first) ? std::next (it) : reg.outs.erase (it);

        delete pending.exchange (p);                  // (si el fil d'àudio encara no havia pres l'anterior)
    }

    // Fil de missatges: esborra els plans que el fil d'àudio ja no fa servir
    void collect()
    {
        for (auto& r : retired)
            if (Plan* p = r.exchange (nullptr)) delete p;
    }

    // Mesuradors d'una tira (fil de missatges; nullptr si no hi és)
    std::shared_ptr<Meters> meters (int id) const
    {
        auto it = reg.strips.find (id);
        return it != reg.strips.end() ? it->second.meters : nullptr;
    }
    int latency() const { return publishedLatency.load(); }    // la latència de les sortides (mostres)
    // (fil de missatges) La latència d'una tira a l'últim pla (els seus GATE / COMP i inserts encesos), en mostres
    int stripLatency (int id) const { auto it = reg.strips.find (id); return it != reg.strips.end() ? it->second.latency : 0; }
    double sampleRate() const { return fs.load(); }

    // (fil d'àudio, després de process) La tira que més ha trigat des de l'última vegada: { id, microsegons } ({ -1, 0 }:
    // cap). Per al registre de talls de l'app: si un bloc arriba tard, de qui és la culpa.
    std::pair<int, int> takeSlowest()
    {
        const uint64_t v = slowest.exchange (0, std::memory_order_relaxed);
        if (v == 0) return { -1, 0 };
        return { (int) (v & 0xfffff), (int) (v >> 20) };
    }

    // ---- RTA (l'analitzador de l'EQ): una sola tira cada vegada, la que mira la interfície ----------------------
    // (fil de missatges) La tira que s'analitza (-1: cap, no costa res) i on: abans de l'EQ (després del GATE) o després
    void setRta (int id, bool postEq) { rtaPost.store (postEq, std::memory_order_relaxed); rtaId.store (id, std::memory_order_relaxed); }
    // (fil de missatges) L'espectre de la tira: 'bands' bandes logarítmiques de 20 Hz a 20 kHz, en dBFS. Torna false si
    // des de l'última vegada no hi ha arribat res (la tira no sona al pla o l'RTA és apagat).
    bool rtaSpectrum (std::vector<float>& db, int bands)
    {
        const uint32_t n = rtaBlocks.load (std::memory_order_acquire);
        if (n == rtaSeen) return false;
        rtaSeen = n;
        rta.compute (db, bands, fs.load());
        return true;
    }
    // (fil de missatges) La feina del nivell més ample del graf de l'últim pla: una tira = 1, un plugin = 4 més.
    // L'app en treu quants fils hi posa (TaskPool::setActive).
    int parallelWork() const { return work; }

    // ---- Quants fils, segons el que costa cada tira de debò -----------------------------------------------------
    // Cada tira es mesura al fil d'àudio (Meters::cost: el temps de runStrip, sense la reconfiguració). Amb això, la
    // feina de cada nivell: el que costa cada tira (ns per mostra). Les que encara no s'han mesurat (acaben d'entrar)
    // compten com la mitjana de les mesurades; si no n'hi ha cap de mesurada, torna buit.
    std::vector<std::vector<float>> levelCosts() const
    {
        std::vector<std::vector<float>> c (levelIds.size());
        double sum = 0; int n = 0;
        for (size_t l = 0; l < levelIds.size(); ++l)
            for (int id : levelIds[l])
            {
                auto it = reg.strips.find (id);
                const float v = it != reg.strips.end() && it->second.meters != nullptr ? it->second.meters->cost.load (std::memory_order_relaxed) : -1.0f;
                c[l].push_back (v);
                if (v >= 0) { sum += v; ++n; }
            }
        if (n == 0) return {};
        for (auto& lv : c) for (auto& v : lv) if (v < 0) v = (float) (sum / n);
        return c;
    }
    // Els fils de més (a part del que crida) que convenen per a aquesta feina, de 0 a maxExtra. block: mostres per bloc.
    // Cada nivell es reparteix com ho fa TaskPool (cada fil agafa la tira següent quan acaba l'anterior) i cada fil de
    // més hi suma kThreadNs (despertar-lo, esperar-lo i el risc que el sistema el desperti tard): un fil de més només
    // val la pena si li toca prou feina. (4 us: amb 96 kHz / 64 i 22 tires amb 4 plugins surten 4 fils de més, els
    // que hi anaven millor a la mesura.) Es tria el mínim de fils que queda a menys d'un kSlack del millor temps.
    static constexpr double kThreadNs = 4000.0, kSlack = 0.10;
    static int bestThreads (const std::vector<std::vector<float>>& costs, int block, int maxExtra)
    {
        if (costs.empty() || maxExtra <= 0) return 0;
        const int len = std::clamp (block, 1, kChunk);
        auto timeWith = [&] (int extra)
        {
            double t = 0;
            std::array<double, 64> busy {};
            const int w = std::min (extra + 1, (int) busy.size());
            for (const auto& lv : costs)
            {
                if (lv.size() <= 1 || extra == 0) { for (float v : lv) t += (double) v * len; continue; }   // (sèrie)
                std::fill (busy.begin(), busy.begin() + w, 0.0);
                for (float v : lv) *std::min_element (busy.begin(), busy.begin() + w) += (double) v * len;
                t += *std::max_element (busy.begin(), busy.begin() + w) + kThreadNs * extra;
            }
            return t;
        };
        std::vector<double> t ((size_t) maxExtra + 1);
        for (int k = 0; k <= maxExtra; ++k) t[(size_t) k] = timeWith (k);
        const double best = *std::min_element (t.begin(), t.end());
        for (int k = 0; k <= maxExtra; ++k) if (t[(size_t) k] <= best * (1.0 + kSlack)) return k;
        return maxExtra;
    }
    // (fil de missatges) El mesurador d'un monitor (postL / postR; takePeak). nullptr: no n'hi ha cap amb aquesta clau
    std::shared_ptr<Meters> monitorMeters (int key) const
    {
        auto it = reg.mon.find (key);
        return it != reg.mon.end() ? it->second.meters : nullptr;
    }

    // ---- Gravar: unes preses de tires (alineades entre elles, com les sortides) cap a un RecordSink ------------
    // El sink rep cada tros al fil d'àudio: no pot reservar memòria ni bloquejar (l'app hi posa ThreadedWriter).
    struct RecordSink
    {
        virtual ~RecordSink() = default;
        virtual void record (int k, const float* L, const float* R, int n) = 0;      // k: la font; R nullptr: mono
    };
    struct RecSrc { int strip = 0; int tap = TapPost; };
    // (fil de missatges) Les fonts: valen des del pla següent (cal publish). Una presa mono (d'una tira mono, abans del
    // fader) arriba en mono.
    void setRecord (std::vector<RecSrc> src) { recSrc = std::move (src); }
    const std::vector<RecSrc>& recordSources() const { return recSrc; }
    // (fil de missatges) On van (nullptr: enlloc). Quan torna, el fil d'àudio ja no fa servir el sink d'abans.
    void setRecordSink (RecordSink* s)
    {
        sink.store (s, std::memory_order_seq_cst);
        while (sinkBusy.load (std::memory_order_seq_cst)) std::this_thread::yield();
    }
    // (fil de missatges) Si la font k de l'últim pla és mono
    bool recordMono (int k) const { return k >= 0 && k < (int) recMono.size() && recMono[(size_t) k]; }

    // ---- Escoltar (reconèixer què entra per cada canal: l'app, src/Escolta.h) --------------------------------------
    // (fil de missatges) Les tires que s'escolten: valen des del pla següent (cal publish). L'entrada de cadascuna
    // (TapInput: després del guany i la fase) va al seu MonRing (L / R; una tira mono, el mateix a tots dos), que es
    // guarda mentre la tira s'escolti. Si el lector no hi arriba, el que no hi cap es perd.
    void setListen (std::vector<int> ids) { listenIds = std::move (ids); }
    // (fil de missatges) L'anell d'una tira (nullptr: no s'escolta). Un sol lector, des de qualsevol fil
    std::shared_ptr<MonRing> listenRing (int id) const { auto it = reg.listen.find (id); return it != reg.listen.end() ? it->second : nullptr; }
    // (fil de missatges; la mescla automàtica: src/MotorSession.h, mixer/AutoMix.h) El mateix, però en uns altres anells:
    // el so d'abans del fader (preRing: TapPre, després del processat i els inserts, abans del mute i el fader) i, al
    // costat, l'entrada (preInRing: TapInput, el que veu la porta). Els dos d'una tira s'escriuen alhora i amb les
    // mateixes mostres: llegint-ne tantes de l'un com de l'altre, van junts
    // A més, l'entrada del main (mixRing: TapInput de mixId, la suma del que hi arriba, abans del seu processat), i quantes
    // mostres després hi arriba el so d'abans del fader de cada tira (preDelay; -1: no se sap). Tots aquests anells es
    // fan alhora (quan canvien les tires o el main, o amb restartPreListen: tots de nou al pla següent), i així la mostra
    // k de l'un és del mateix moment que la k de qualsevol altre (mentre no se'n perdi cap: dropped)
    void setPreListen (std::vector<int> ids, int mixId = -1)
    {
        std::sort (ids.begin(), ids.end());
        if (ids != preListenIds || mixId != preMixId) restartPreListen();
        preListenIds = std::move (ids);
        preMixId = mixId;
    }
    void restartPreListen() { reg.pre.clear(); reg.preIn.clear(); reg.mix.clear(); }
    std::shared_ptr<MonRing> preRing (int id) const { auto it = reg.pre.find (id); return it != reg.pre.end() ? it->second : nullptr; }
    std::shared_ptr<MonRing> preInRing (int id) const { auto it = reg.preIn.find (id); return it != reg.preIn.end() ? it->second : nullptr; }
    std::shared_ptr<MonRing> mixRing() const { return reg.mix.empty() ? nullptr : reg.mix.begin()->second; }
    int preDelay (int id) const { auto it = preAlign.find (id); return it != preAlign.end() ? it->second : -1; }

    // Fil d'àudio. in[k] / out[k]: canals de la targeta (nullptr = no n'hi ha)
    void process (const float* const* in, int numIn, float* const* out, int numOut, int n)
    {
        if (Plan* p = pending.exchange (nullptr))
        {
            if (current == nullptr || retire (current)) current = p;
            else
            {
                // No hi ha lloc per retirar el vell (el fil de missatges no ha fet collect): es queda el vell i el nou
                // torna a esperar (si mentrestant n'ha arribat un altre, el nou es retira sense fer-se servir)
                Plan* expected = nullptr;
                if (! pending.compare_exchange_strong (expected, p)) retire (p);
            }
            publishedLatency.store (current->latency);
        }
        for (int k = 0; k < numOut; ++k) if (out[k] != nullptr) std::fill (out[k], out[k] + n, 0.0f);
        Plan* p = current;
        if (p == nullptr || p->fs != fs.load (std::memory_order_relaxed)) return;
        TaskRunner* run = runner.load (std::memory_order_relaxed);
        const int rid = rtaId.load (std::memory_order_relaxed);
        const bool rpost = rtaPost.load (std::memory_order_relaxed);
        for (int off = 0; off < n; off += kChunk)
        {
            Ctx c { this, p, nullptr, in, numIn, off, std::min (kChunk, n - off), rid, rpost };
            for (const auto& lv : p->levels)
            {
                c.level = &lv;
                run->parallelFor ((int) lv.size(), &Engine::task, &c);
            }
            for (auto& l : p->listen)                  // escoltar: l'entrada de les tires (o el d'abans del fader), als seus anells
            {
                const StripDsp& d = *p->strips[(size_t) l.src].dsp;
                l.ring->write (d.tap (l.tap, 0), d.tap (l.tap, 1), c.len);
            }
            for (auto& m : p->mons) runMonitor (*p, m, c.len);
            for (auto& o : p->outs)
            {
                if (o.phys >= numOut || out[o.phys] == nullptr) continue;
                const float* s = p->strips[(size_t) o.src].dsp->tap (o.tap, o.side);
                float* dst = out[o.phys] + off;
                if (o.dl != nullptr) o.dl->run (0, s, dst, c.len, o.delay, p->fade);
                else std::copy (s, s + c.len, dst);
            }
            // el monitor d'un control que el vol directe a la targeta (trepitja el que hi surti)
            for (auto& m : p->mons)
            {
                if (m.phys < 0 || m.phys >= numOut || out[m.phys] == nullptr) continue;
                const float* L = m.dsp->L.data();
                const float* R = m.dsp->R.data();
                float* dL = out[m.phys] + off;
                if (m.phys + 1 < numOut && out[m.phys + 1] != nullptr) { std::copy (L, L + c.len, dL); std::copy (R, R + c.len, out[m.phys + 1] + off); }
                else for (int i = 0; i < c.len; ++i) dL[i] = 0.5f * (L[i] + R[i]);      // (l'última sortida, sola)
            }
            // gravar
            if (! p->rec.empty())
            {
                sinkBusy.store (true, std::memory_order_seq_cst);
                RecordSink* rs = sink.load (std::memory_order_seq_cst);
                for (size_t k = 0; k < p->rec.size(); ++k)
                {
                    auto& r = *p->rec[k];
                    const auto& sd = *p->strips[(size_t) r.src].dsp;
                    r.dl->run (0, sd.tap (r.tap, 0), r.L.data(), c.len, r.delay, p->fade);
                    if (! r.mono) r.dl->run (1, sd.tap (r.tap, 1), r.R.data(), c.len, r.delay, p->fade);
                    if (rs != nullptr) rs->record (r.k, r.L.data(), r.mono ? nullptr : r.R.data(), c.len);
                }
                sinkBusy.store (false, std::memory_order_seq_cst);
            }
        }
    }

private:
    // ---- Peces --------------------------------------------------------------------------------------------
    struct Ramp
    {
        float cur = 0.0f;
        void add (float* dst, const float* src, int len, float target)
        {
            if (cur == 0.0f && target == 0.0f) return;
            if (cur == target) { const float g = cur; for (int i = 0; i < len; ++i) dst[i] += src[i] * g; return; }
            const float step = (target - cur) / (float) len, g0 = cur;
            for (int i = 0; i < len; ++i) dst[i] += src[i] * (g0 + step * (float) (i + 1));
            cur = target;
        }
        void mul (const float* src, float* dst, int len, float target)
        {
            if (cur == target) { const float g = cur; for (int i = 0; i < len; ++i) dst[i] = src[i] * g; return; }
            const float step = (target - cur) / (float) len, g0 = cur;
            for (int i = 0; i < len; ++i) dst[i] = src[i] * (g0 + step * (float) (i + 1));
            cur = target;
        }
    };

    // Retard de 1 o 2 canals (capacitat fixa, potència de 2). Treballa sempre (també amb 0 mostres): així té el so
    // d'abans i, quan el retard canvia, passa del vell al nou amb un fos encreuat (sense salt ni silenci). Si cal un
    // retard més gran que la capacitat, se'n fa un de nou (fil de missatges) que, el primer cop que sona (fil d'àudio),
    // copia el so i l'estat del vell (prev).
    static constexpr int kMinDelay = 8192 - kChunk;  // (un buffer de 8192: 85 ms a 96 kHz)
    struct Delay
    {
        std::vector<float> buf[2];
        int mask = 0, chans = 0, w[2] {};
        int cur[2] { -1, -1 }, from[2] {}, fpos[2] {};   // el retard d'ara, el d'abans i on és el fos (fil d'àudio)
        std::shared_ptr<Delay> prev;                   // el que substitueix (fins que n'ha copiat el so)
        std::atomic<bool> seeded { false };
        // Un retard nou que encara no té el so d'abans (el DELAY d'una tira quan s'encén): quantes mostres hi ha entrat
        // (-1: ja és tot ple, o no cal). El que surt d'abans que hi entrés res és silenci, i el començament entra amb un
        // fos: si no, el so retardat començaria de cop (un clic).
        int hist[2] { -1, -1 };
        explicit Delay (int capacity, int numChans) : chans (numChans)
        {
            int c = 1; while (c < capacity + kChunk) c <<= 1;
            mask = c - 1;
            for (int k = 0; k < chans; ++k) buf[k].assign ((size_t) c, 0.0f);
        }
        int capacity() const { return mask + 1 - kChunk; }
        // Com run, però si no hi ha retard ni fos només desa el so (per si després cal) i torna 'in' (sense copiar)
        const float* pass (int ch, const float* in, float* tmp, int n, int d, int fade)
        {
            if (d != 0 || cur[ch] != 0 || fpos[ch] < fade || hist[ch] >= 0 || ! seeded.load (std::memory_order_relaxed)) { run (ch, in, tmp, n, d, fade); return tmp; }
            float* b = buf[ch].data();
            const int p = w[ch], first = std::min (n, mask + 1 - p);
            std::copy (in, in + first, b + p);
            std::copy (in + first, in + n, b);
            w[ch] = (p + n) & mask;
            return in;
        }
        void run (int ch, const float* in, float* out, int n, int d, int fade)
        {
            if (! seeded.load (std::memory_order_relaxed)) seed();
            float* b = buf[ch].data();
            int p = w[ch];
            if (cur[ch] < 0) { cur[ch] = d; fpos[ch] = fade; }            // la primera vegada: sense fos
            else if (d != cur[ch]) { from[ch] = cur[ch]; cur[ch] = d; fpos[ch] = 0; }
            const int c0 = cur[ch];
            if (hist[ch] >= 0)
            {
                // (el so que hi ha entrat: h mostres; la més vella entra amb un fos de 'fade' mostres)
                const int f0 = from[ch];
                int fp = fpos[ch], h = hist[ch];
                auto at = [&] (int dd)
                {
                    const int k = h - 1 - dd;                          // quantes mostres després de la primera
                    if (k < 0) return 0.0f;
                    const float v = b[(p - dd) & mask];
                    return k < fade && dd > 0 ? v * fadeShape ((float) (k + 1) / (float) fade) : v;   // (sense retard: el so d'ara, ja sonava)
                };
                for (int i = 0; i < n; ++i)
                {
                    b[p] = in[i];
                    ++h;
                    const float nw = at (c0);
                    if (fp < fade) { const float x = fadeShape ((float) (fp + 1) / (float) fade); const float old = at (f0); out[i] = old + (nw - old) * x; ++fp; }
                    else out[i] = nw;
                    p = (p + 1) & mask;
                }
                fpos[ch] = fp;
                hist[ch] = h > mask + fade ? -1 : h;                   // (ple: com els altres)
                w[ch] = p;
                return;
            }
            if (fpos[ch] >= fade)
            {
                for (int i = 0; i < n; ++i) { b[p] = in[i]; out[i] = b[(p - c0) & mask]; p = (p + 1) & mask; }
            }
            else
            {
                const int f0 = from[ch];
                int fp = fpos[ch];
                for (int i = 0; i < n; ++i)
                {
                    b[p] = in[i];
                    const float nw = b[(p - c0) & mask];
                    if (fp < fade)
                    {
                        const float x = fadeShape ((float) (fp + 1) / (float) fade);
                        const float old = b[(p - f0) & mask];
                        out[i] = old + (nw - old) * x;
                        ++fp;
                    }
                    else out[i] = nw;
                    p = (p + 1) & mask;
                }
                fpos[ch] = fp;
            }
            w[ch] = p;
        }
        // (fil d'àudio, la primera vegada) el so i l'estat del retard que substitueix
        void seed()
        {
            if (Delay* o = prev.get())
            {
                const int on = o->mask + 1;
                for (int k = 0; k < std::min (chans, o->chans); ++k)
                {
                    for (int i = 0; i < on && i <= mask; ++i)
                        buf[k][(size_t) ((w[k] - 1 - i) & mask)] = o->buf[k][(size_t) ((o->w[k] - 1 - i) & o->mask)];
                    cur[k] = o->cur[k]; from[k] = o->from[k]; fpos[k] = o->fpos[k];
                }
            }
            seeded.store (true, std::memory_order_release);
        }
    };
    // De 0 a 1, suau (cosinus): el pes del so nou en un fos
    static float fadeShape (float x) { return 0.5f - 0.5f * std::cos (3.14159265f * x); }
    // El pla en guarda una còpia (shared_ptr): si el registre en fa un de nou o el treu, el vell viu fins que el pla es
    // retira i s'esborra al fil de missatges (collect), mai mentre el fil d'àudio encara el fa servir
    static std::shared_ptr<Delay> needDelay (std::shared_ptr<Delay>& d, int samples, int chans)
    {
        if (d != nullptr && d->capacity() >= samples) return d;
        auto nd = std::make_shared<Delay> (std::max (kMinDelay, samples * 2), chans);
        if (d != nullptr)
        {
            if (d->seeded.load (std::memory_order_acquire)) d->prev.reset();      // (el fil d'àudio ja no el mira)
            nd->prev = d;
        }
        d = nd;
        return d;
    }

    // ---- Una tira -----------------------------------------------------------------------------------------
    struct StripDsp
    {
        std::array<float, kChunk> inL {}, inR {}, tinL {}, tinR {}, preL {}, preR {}, postL {}, postR {}, tmpL {}, tmpR {};
        bool stereo = false;
        m32::Biquad lc[2], hc[2];
        pq::Eq eq;                                       // l'EQ (la Pro-Q 3): les bandes, també les dinàmiques
        bool eqOn = false, eqDyn = false, dynShown = false;
        wing::Engine::NativeChain gate, dyn;
        fxkit::dyn::Unit gateK, dynK;                 // (els models que fa sonar fxkit::dyn: WAVE, SPLTD-C)
        bool gateKit = false, dynKit = false;
        bool gateOn = false, dynOn = false;
        Ramp trimL { 1.0f }, trimR { 1.0f }, fdrL, fdrR;
        uint64_t applied = 0;
        // El fos de cada insert (per processador): mix 0 = sec, 1 = processat; hold = mostres de sec abans de fondre
        // (la latència de l'insert, mentre s'omple)
        struct InsFade { const InsertProcessor* p = nullptr; float mix = 0.0f; int hold = 0; bool used = false; };
        std::array<InsFade, kMaxIns> fx {};
        std::array<float, kChunk> dryL {}, dryR {};
        bool started = false;

        // L'entrada d'un envio o d'una sortida: el buffer de la presa (mono: L)
        const float* tap (int t, int side) const
        {
            if (t == TapPost) return side == 0 ? postL.data() : postR.data();
            const bool r = side == 1 && stereo;
            if (t == TapInput) return r ? tinR.data() : tinL.data();
            return r ? preR.data() : preL.data();
        }

        // Els inserts i els plugins dels llocs GATE / COMP, amb el fos quan n'entra un o se n'apaga un (la primera
        // vegada que sona la tira, sense). Per bloc: beginFades, faded per a cada un, endFades.
        void beginFades() { for (auto& f : fx) f.used = false; }
        void endFades()
        {
            for (auto& f : fx) if (! f.used) f = InsFade();
            started = true;
        }
        void faded (InsertProcessor* proc, bool on, float* L, float* R, int len, int fade)
        {
            if (proc == nullptr) return;
            InsFade* f = nullptr;
            for (auto& s : fx) if (s.p == proc) { f = &s; break; }
            if (f == nullptr)
            {
                if (! on) return;
                for (auto& s : fx) if (s.p == nullptr) { f = &s; break; }
                if (f == nullptr) { proc->process (L, R, len); return; }              // (massa inserts: sense fos)
                f->p = proc;
                f->mix = started ? 0.0f : 1.0f;
                f->hold = started ? std::max (0, proc->latency()) : 0;
            }
            f->used = true;
            const float target = on ? 1.0f : 0.0f;
            if (f->mix == 0.0f && target == 0.0f) return;                              // apagat
            if (f->mix == 1.0f && target == 1.0f) { proc->process (L, R, len); return; }
            std::copy (L, L + len, dryL.data());
            if (R) std::copy (R, R + len, dryR.data());
            proc->process (L, R, len);
            const float step = 1.0f / (float) std::max (1, fade);
            float mix = f->mix;
            int hold = f->hold;
            for (int i = 0; i < len; ++i)
            {
                if (hold > 0 && target > 0.0f) --hold;
                else mix = target > mix ? std::min (target, mix + step) : std::max (target, mix - step);
                const float x = fadeShape (mix);
                L[i] = dryL[(size_t) i] + (L[i] - dryL[(size_t) i]) * x;
                if (R) R[i] = dryR[(size_t) i] + (R[i] - dryR[(size_t) i]) * x;
            }
            f->mix = mix;
            f->hold = hold;
        }

        void apply (const StripCfg& c, double fs)
        {
            const bool wasStereo = stereo;
            stereo = c.stereo;
            for (int k = 0; k < 2; ++k)
            {
                if (c.lc) lc[k].setPass (true, fs, c.lcf, 0.7071); else lc[k].bypass = true;
                if (c.hc) hc[k].setPass (false, fs, c.hcf, 0.7071); else hc[k].bypass = true;
            }
            eqOn = c.eqOn;
            // (al fil d'àudio: pq::Eq no reserva memòria. L'estat de les seccions es queda: sense clics en moure una
            // banda; les seccions noves comencen de zero)
            eq.configure (c.eq.data(), (int) c.eq.size(), fs);
            eqDyn = false;
            for (const auto& b : c.eq) eqDyn = eqDyn || pq::isDynamic (b);
            gateOn = c.gate.on && c.gate.emulated;
            dynOn = c.dyn.on && c.dyn.emulated;
            gateKit = gateOn && c.gate.kit.kind != fxkit::dyn::kNone;      // (WAVE, SPLTD-C: fxkit::dyn)
            dynKit = dynOn && c.dyn.kit.kind != fxkit::dyn::kNone;
            if (gateKit) gateK.configure (c.gate.kit, fs); else if (gateOn) gate.configure (c.gate.cfg, fs);
            if (dynKit) dynK.configure (c.dyn.kit, fs); else if (dynOn) dyn.configure (c.dyn.cfg, fs);
            if (wasStereo != stereo) { for (auto& b : lc) b.reset(); for (auto& b : hc) b.reset(); }
        }

        // rt: l'RTA, si s'analitza aquesta tira (abans de l'EQ o després, rtPost); en mono, (L + R) / 2
        void run (const StripCfg& c, int len, Meters& m, int fade, m32::Rta* rt = nullptr, bool rtPost = true, Delay* dly = nullptr, int dlyD = 0)
        {
            float* L = inL.data();
            float* R = stereo ? inR.data() : nullptr;
            // guany d'entrada i fase
            const float g = wing::Engine::dbGain (c.trim) * (c.inv ? -1.0f : 1.0f);
            trimL.mul (L, L, len, g);
            if (R) trimR.mul (R, R, len, g);
            std::copy (L, L + len, tinL.data());
            if (R) std::copy (R, R + len, tinR.data());
            raise (m.inL, peakOf (L, len));
            raise (m.inR, R ? peakOf (R, len) : 0.0f);
            // LO CUT / HI CUT
            if (! lc[0].bypass || ! hc[0].bypass)
            {
                for (int i = 0; i < len; ++i) L[i] = hc[0].process (lc[0].process (L[i]));
                if (R) for (int i = 0; i < len; ++i) R[i] = hc[1].process (lc[1].process (R[i]));
            }
            beginFades();
            // GATE (o el plugin del lloc)
            faded (c.gate.proc.get(), c.gate.on, L, R, len, fade);
            if (gateOn)
            {
                // a trossos de kGateMeter (sona igual: l'estat del processador és de mostra a mostra): grDb és el
                // màxim de cada crida, i el de l'últim tros és la reducció d'ara
                for (int i = 0; i < len; i += kGateMeter)
                {
                    if (gateKit) gateK.process (L + i, R != nullptr ? R + i : nullptr, std::min (kGateMeter, len - i));
                    else gate.process (L + i, R != nullptr ? R + i : nullptr, std::min (kGateMeter, len - i));
                }
                m.gateGr.store (gateKit ? gateK.grDb : gate.grDb, std::memory_order_relaxed);
            }
            else m.gateGr.store (0.0f, std::memory_order_relaxed);
            if (rt != nullptr && ! rtPost) rtaPush (*rt, L, R, len);
            // EQ
            if (eqOn) eq.process (L, R, len);
            if (eqDyn || dynShown)
            {
                for (int b = 0; b < (int) m.eqDyn.size(); ++b)
                    m.eqDyn[(size_t) b].store (eqOn && eqDyn ? (float) eq.dynDb (b) : 0.0f, std::memory_order_relaxed);
                dynShown = eqDyn;
            }
            if (rt != nullptr && rtPost) rtaPush (*rt, L, R, len);
            // COMP (o el plugin del lloc)
            faded (c.dyn.proc.get(), c.dyn.on, L, R, len, fade);
            if (dynOn)
            {
                if (dynKit) { dynK.process (L, R, len); raise (m.dynGr, dynK.grDb); }
                else { dyn.process (L, R, len); raise (m.dynGr, dyn.grDb); }
            }
            // inserts
            for (const auto& in : c.ins) faded (in.proc.get(), in.on, L, R, len, fade);
            endFades();
            // DELAY i pre-fader (pass: sense retard ni fos, no copia res al buffer de sortida)
            const float* oL = dly != nullptr ? dly->pass (0, L, preL.data(), len, dlyD, fade) : L;
            const float* oR = R == nullptr ? nullptr : dly != nullptr ? dly->pass (1, R, preR.data(), len, dlyD, fade) : R;
            if (oL != preL.data()) std::copy (oL, oL + len, preL.data());
            if (oR == nullptr) std::copy (preL.data(), preL.data() + len, preR.data());
            else if (oR != preR.data()) std::copy (oR, oR + len, preR.data());
            // mute, fader i pan -> post (L/R)
            const float f = c.mute ? 0.0f : wing::Engine::dbGain (c.fdr);
            float gl, gr;
            if (stereo) wing::Engine::balance (c.pan, gl, gr); else wing::Engine::monoPan (c.pan, gl, gr);
            fdrL.mul (preL.data(), postL.data(), len, f * gl);
            fdrR.mul (preR.data(), postR.data(), len, f * gr);
            raise (m.preL, peakOf (preL.data(), len)); raise (m.preR, peakOf (preR.data(), len));
            raise (m.postL, peakOf (postL.data(), len)); raise (m.postR, peakOf (postR.data(), len));
        }
        static void rtaPush (m32::Rta& rt, const float* L, const float* R, int len)
        {
            if (R == nullptr) { rt.push (L, len); return; }
            std::array<float, kChunk> mono;
            for (int i = 0; i < len; ++i) mono[(size_t) i] = 0.5f * (L[i] + R[i]);
            rt.push (mono.data(), len);
        }
    };

    struct EdgeDsp { Ramp g[4]; };                     // L->L, R->L, L->R, R->R

    // ---- El pla -------------------------------------------------------------------------------------------
    struct PlanEdge
    {
        int src = 0, tap = TapPost, delay = 0;
        bool srcMono = false;
        float gain[4] {};                              // L->L, R->L, L->R, R->R
        std::shared_ptr<EdgeDsp> dsp;
        std::shared_ptr<Delay> dl;
    };
    struct PlanStrip
    {
        std::shared_ptr<StripDsp> dsp;
        std::shared_ptr<const StripCfg> cfg;
        std::shared_ptr<Meters> meters;
        uint64_t ver = 0;
        int latency = 0, physDelay = 0;
        std::shared_ptr<Delay> physDl;
        std::shared_ptr<Delay> dly;                    // el DELAY (nullptr: mai n'hi ha hagut)
        int dlySamples = 0;
        std::vector<PlanEdge> in;
    };
    struct PlanOut { int phys = 0, src = 0, tap = TapPost, side = 0, delay = 0; std::shared_ptr<Delay> dl; };
    struct PlanRec { int k = 0, src = 0, tap = TapPost, delay = 0; bool mono = false; std::shared_ptr<Delay> dl; std::array<float, kChunk> L {}, R {}; };
    struct PlanListen { int src = 0, tap = TapInput; std::shared_ptr<MonRing> ring; };
    // El monitor (només el fil d'àudio)
    struct MonDsp
    {
        std::array<float, kChunk> L {}, R {}, tmpL {}, tmpR {};
        Ramp gL, gR;
    };
    struct PlanMon
    {
        int key = 0;
        std::vector<PlanEdge> in;                      // les fonts (els solos, o la font sense solo)
        float gain = 1.0f;                             // nivell i DIM
        bool mono = false;
        std::shared_ptr<MonDsp> dsp;
        std::shared_ptr<Meters> meters;
        std::shared_ptr<MonRing> out;                  // on va el so (nullptr: enlloc)
        int phys = -1;                                 // >= 0: directe a les sortides phys i phys + 1
    };
    struct Plan
    {
        double fs = 48000.0;
        int latency = 0;
        int fade = 960;                                // mostres del fos (kFadeMs)
        std::vector<PlanStrip> strips;
        std::vector<std::vector<int>> levels;
        std::vector<PlanOut> outs;
        std::vector<PlanMon> mons;                     // un per control
        std::vector<std::unique_ptr<PlanRec>> rec;     // les fonts que es graven (k: la posició a setRecord)
        std::vector<PlanListen> listen;                // les tires que s'escolten
    };
    // Guanys d'un envio segons si la font i el destí són mono o estèreo
    static void gains (PlanEdge& e, float db, float pan, bool srcMono, bool dstStereo)
    {
        const float g = wing::Engine::dbGain (db);
        float* k = e.gain;
        k[0] = k[1] = k[2] = k[3] = 0.0f;
        if (! dstStereo) { if (srcMono) k[0] = g; else k[0] = k[1] = 0.5f * g; return; }
        float gl, gr;
        if (srcMono) { wing::Engine::monoPan (pan, gl, gr); k[0] = g * gl; k[2] = g * gr; }
        else         { wing::Engine::balance (pan, gl, gr); k[0] = g * gl; k[3] = g * gr; }
    }

    static float peakOf (const float* x, int n) { float p = 0.0f; for (int i = 0; i < n; ++i) p = std::max (p, std::abs (x[i])); return p; }
    static void raise (std::atomic<float>& a, float v)
    {
        float cur = a.load (std::memory_order_relaxed);
        while (v > cur && ! a.compare_exchange_weak (cur, v, std::memory_order_relaxed)) {}
    }

    struct Ctx
    {
        Engine* e; Plan* p; const std::vector<int>* level;
        const float* const* in; int numIn, off, len;
        int rtaId; bool rtaPost;                       // (llegits un cop per bloc: una sola tira escriu a l'RTA)
    };
    static void task (void* c, int k)
    {
        Ctx& x = *static_cast<Ctx*> (c);
        x.e->runStrip (*x.p, (*x.level)[(size_t) k], x);
    }

    void runStrip (Plan& p, int i, const Ctx& x)
    {
        PlanStrip& ps = p.strips[(size_t) i];
        StripDsp& d = *ps.dsp;
        const StripCfg& c = *ps.cfg;
        const auto tA = std::chrono::steady_clock::now();
        if (d.applied != ps.ver) { d.apply (c, p.fs); d.applied = ps.ver; }
        const auto t0 = std::chrono::steady_clock::now();
        const int len = x.len;
        float* L = d.inL.data();
        float* R = d.stereo ? d.inR.data() : nullptr;
        std::fill (L, L + len, 0.0f);
        if (R) std::fill (R, R + len, 0.0f);
        // entrades físiques (retardades si a la tira també hi arriba algun envio amb latència)
        auto phys = [&] (int k, int ch, float* dst)
        {
            if (k < 0 || k >= x.numIn || x.in[k] == nullptr) return;
            const float* s = x.in[k] + x.off;
            if (ps.physDl != nullptr) ps.physDl->run (ch, s, dst, len, ps.physDelay, p.fade);
            else std::copy (s, s + len, dst);
        };
        phys (c.inL, 0, L);
        if (R) phys (c.inR >= 0 ? c.inR : c.inL, 1, R);
        mixIn (p, ps.in, L, R, d.tmpL.data(), d.tmpR.data(), len);     // envios que hi arriben
        const bool rt = c.id == x.rtaId;
        d.run (c, len, *ps.meters, p.fade, rt ? &rta : nullptr, x.rtaPost, ps.dly.get(), ps.dlySamples);
        if (rt) rtaBlocks.fetch_add (1, std::memory_order_release);
        // el que ha costat (ns per mostra): una mitjana d'uns 50 trossos (la tira la fa un sol fil cada vegada)
        const auto t1 = std::chrono::steady_clock::now();
        const float v = (float) std::chrono::duration<double, std::nano> (t1 - t0).count() / (float) len;
        const float old = ps.meters->cost.load (std::memory_order_relaxed);
        ps.meters->cost.store (old < 0 ? v : old + 0.02f * (v - old), std::memory_order_relaxed);
        // la més lenta del bloc (amb la reconfiguració): (us << 20) | id, el màxim (diversos fils hi escriuen)
        const uint64_t us = (uint64_t) std::min<int64_t> (std::chrono::duration_cast<std::chrono::microseconds> (t1 - tA).count(), 0xfffffff);
        const uint64_t packed = (us << 20) | (uint64_t) (c.id & 0xfffff);
        uint64_t cur = slowest.load (std::memory_order_relaxed);
        while (packed > cur && ! slowest.compare_exchange_weak (cur, packed, std::memory_order_relaxed)) {}
    }

    // Suma a L / R (R = nullptr: mono) el que arriba per aquestes arestes (retardat i amb rampa)
    static void mixIn (Plan& p, std::vector<PlanEdge>& in, float* L, float* R, float* tmpL, float* tmpR, int len)
    {
        for (auto& e : in)
        {
            const StripDsp& s = *p.strips[(size_t) e.src].dsp;
            const float* sl = s.tap (e.tap, 0);
            const float* sr = e.srcMono ? sl : s.tap (e.tap, 1);
            if (e.dl != nullptr)                       // (sempre: així té el so d'abans si el retard canvia)
            {
                sl = e.dl->pass (0, sl, tmpL, len, e.delay, p.fade);
                sr = e.srcMono ? sl : e.dl->pass (1, sr, tmpR, len, e.delay, p.fade);
            }
            EdgeDsp& g = *e.dsp;
            g.g[0].add (L, sl, len, e.gain[0]);
            if (! e.srcMono) g.g[1].add (L, sr, len, e.gain[1]);
            if (R) { g.g[2].add (R, sl, len, e.gain[2]); if (! e.srcMono) g.g[3].add (R, sr, len, e.gain[3]); }
        }
    }

    // Un monitor: les fonts, MONO, nivell i DIM; el mesurador i, si en té, la sortida
    static void runMonitor (Plan& p, PlanMon& m, int len)
    {
        MonDsp& d = *m.dsp;
        float* L = d.L.data();
        float* R = d.R.data();
        std::fill (L, L + len, 0.0f);
        std::fill (R, R + len, 0.0f);
        mixIn (p, m.in, L, R, d.tmpL.data(), d.tmpR.data(), len);
        if (m.mono) for (int i = 0; i < len; ++i) L[i] = R[i] = 0.5f * (L[i] + R[i]);
        d.gL.mul (L, L, len, m.gain);
        d.gR.mul (R, R, len, m.gain);
        raise (m.meters->postL, peakOf (L, len));
        raise (m.meters->postR, peakOf (R, len));
        if (m.out != nullptr) m.out->write (L, R, len);
    }

    bool retire (Plan* p)
    {
        for (auto& r : retired)
        {
            Plan* expected = nullptr;
            if (r.compare_exchange_strong (expected, p)) return true;
        }
        return false;
    }

    // Registre (fil de missatges): els objectes de cada tira, envio i sortida, per id
    struct RegStrip { std::shared_ptr<StripDsp> dsp; std::shared_ptr<StripCfg> cfg; std::shared_ptr<Meters> meters; std::shared_ptr<Delay> physDl, dly; std::string sig; uint64_t ver = 0; int latency = 0; };
    struct RegEdge { std::shared_ptr<EdgeDsp> dsp; std::shared_ptr<Delay> dl; };
    struct RegOut { std::shared_ptr<Delay> dl; };
    struct RegMon { std::map<std::pair<int, int>, RegEdge> src; std::shared_ptr<MonDsp> dsp; std::shared_ptr<Meters> meters; };   // (id, presa) -> una font
    struct Registry
    {
        std::map<int, RegStrip> strips;
        std::map<std::pair<int, int>, RegEdge> edges;
        std::map<int, RegOut> outs;
        std::map<int, RegMon> mon;                     // els monitors, per clau (un per control)
        std::map<std::pair<int, int>, RegOut> rec;     // (id, presa) -> el retard d'una font que es grava
        std::map<int, std::shared_ptr<MonRing>> listen;  // id -> l'anell d'una tira que s'escolta
        std::map<int, std::shared_ptr<MonRing>> pre;     // id -> el d'abans del fader (la mescla automàtica)
        std::map<int, std::shared_ptr<MonRing>> preIn;   // id -> el de l'entrada, al costat (la mescla automàtica)
        std::map<int, std::shared_ptr<MonRing>> mix;     // el main -> el de la seva entrada (la mescla automàtica)
        void clear() { strips.clear(); edges.clear(); outs.clear(); mon.clear(); rec.clear(); listen.clear(); pre.clear(); preIn.clear(); mix.clear(); }
    };
    Registry reg;
    std::vector<RecSrc> recSrc;                        // (fil de missatges) el que es grava
    std::vector<bool> recMono;                         // (fil de missatges) de l'últim pla: quines fonts són mono
    std::vector<int> listenIds;                        // (fil de missatges) les tires que s'escolten
    std::vector<int> preListenIds;                     // (fil de missatges) les d'abans del fader (setPreListen)
    int preMixId = -1;                                 // (fil de missatges) i el main
    std::map<int, int> preAlign;                       // (fil de missatges) id -> preDelay, de l'últim pla
    std::atomic<RecordSink*> sink { nullptr };
    std::atomic<bool> sinkBusy { false };              // (el fil d'àudio hi escriu ara)
    int work = 0;                                      // (fil de missatges)
    std::vector<std::vector<int>> levelIds;            // (fil de missatges) els nivells de l'últim pla, amb els ids

    std::atomic<double> fs { 48000.0 };
    m32::Rta rta;                                    // l'RTA (escriu el fil d'àudio, una sola tira; llegeix la interfície)
    std::atomic<int> rtaId { -1 };
    std::atomic<bool> rtaPost { true };
    std::atomic<uint32_t> rtaBlocks { 0 };
    std::atomic<uint64_t> slowest { 0 };             // (takeSlowest) la tira més lenta des de l'última vegada
    uint32_t rtaSeen = 0;                            // (fil de missatges)
    std::atomic<Plan*> pending { nullptr };
    Plan* current = nullptr;                           // (fil d'àudio)
    std::array<std::atomic<Plan*>, 32> retired {};
    std::atomic<int> publishedLatency { 0 };
    TaskRunner serial;
    std::atomic<TaskRunner*> runner { &serial };
};

} // namespace mixer
