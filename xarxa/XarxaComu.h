// XarxaComu.h - La xarxa a Windows (vegeu Xarxa.h): el que comparteixen, a la memòria compartida (win/XarxaWin.h), tots
// els programes que tenen l'ASIO CLM obert (win/XarxaAsio.cpp), el servei de les targetes, el gestor i l'eina clmxarxa.
// Sense Windows: les proves el fan servir al Mac, amb un bloc de memòria normal.
//
// És el que fa el driver del Mac (XarxaDriver.cpp), però repartit: allà tot passa dins el coreaudiod, i aquí cada
// programa porta el driver a dins i tots es troben en aquest bloc:
//   - Els clients (kClients): cada procés que obre CLM en té un, amb el seu programa (com al Mac: l'executable; dues
//     còpies, "... #2") i l'anell de les seves 64 sortides. Si dos clients són del mateix procés, se sumen.
//   - Les targetes com a fonts: les seves entrades, que hi escriu el servei (un anell per targeta).
//   - Les rutes, ja traduïdes per al fil d'àudio: la font (programa i canal) de cada destinació. Les destinacions, com al
//     Mac: les entrades de CLM, les sortides de les targetes i les entrades pròpies dels programes que en tenen.
//   - El rellotge de la xarxa: una línia de temps sobre l'hora del sistema (QueryPerformanceCounter), o la de la targeta
//     mestra (el servei hi passa on és: Lock). Un canvi de freqüència en comença una altra (a un múltiple de kPeriod).
//   - La configuració (text: XarxaText.h; la desa al disc qui la canvia) i l'estat del servei.
//
// Fils: els d'àudio (de qualsevol procés) només llegeixen i escriuen els anells, les rutes i el rellotge: atòmics, sense
// bloquejar ni reservar memòria. La resta ("Locked") va amb el mutex del sistema (qui crida l'ha de tenir). La memòria
// no s'allibera mai mentre algú la té oberta: un client que es treu no deixa cap punter penjat (com a molt, uns
// instants de silenci o de so vell a qui el llegia).
#pragma once
#include "Xarxa.h"
#include "XarxaRing.h"
#include "XarxaText.h"
#include <atomic>
#include <cmath>
#include <cstring>
#include <new>
#include <string>

namespace xarxa::comu {

inline constexpr uint32_t kMagic = 0x584D4C43;          // "CLMX"
inline constexpr uint32_t kVersion = 2;                 // (si canvia la disposició del bloc; un altre nom: win/XarxaWin.cpp)
inline constexpr int kClients = 32;                     // els processos que tenen CLM obert alhora
inline constexpr int64_t kRing = 16384, kGuard = 4096;  // l'anell: mostres per canal; el buffer més gran (ASIO: 2048)
using Ops = RingOps<kRing, kGuard>;
inline constexpr int kOwnBase = kInputs + kCardChannels;            // les destinacions: les entrades de CLM, les sortides de
inline constexpr int kDests = kOwnBase + kMaxDevices * kChannels;   // les targetes i les entrades pròpies (per llocs)
inline constexpr int kIdSize = 128;
inline constexpr int kConfigSize = 512 * 1024;
inline constexpr int kServiceSize = 128 * 1024;
inline constexpr double kPeriod = 16384;                // una línia de temps nova comença a un múltiple d'aquest
inline constexpr double kRunningSeconds = 0.5;          // un client "sona" si hi ha escrit fa menys d'això

static_assert (std::atomic<uint32_t>::is_always_lock_free && std::atomic<int64_t>::is_always_lock_free
               && std::atomic<uint64_t>::is_always_lock_free && std::atomic<double>::is_always_lock_free,
               "la memòria compartida necessita atòmics sense bloqueig");

// El rellotge: l'hora de la xarxa (mostres) = base + (host - anchor) / tpf. host: l'hora del sistema (ticks)
struct Clock
{
    double anchor = 0, base = 0, tpf = 1, rate = 48000;
    uint64_t seed = 0;                                  // canvia a cada línia de temps nova (0: encara no n'hi ha)
    double sampleAt (double host) const { return base + (host - anchor) / tpf; }
    double hostAt (double sample) const { return anchor + (sample - base) * tpf; }
};
struct SharedClock                                      // (seqlock: un sol escriptor alhora, el que té el mutex)
{
    std::atomic<uint32_t> seq { 0 };
    std::atomic<double> anchor { 0 }, base { 0 }, tpf { 1 }, rate { 48000 };
    std::atomic<uint64_t> seed { 0 };

    void store (const Clock& c)
    {
        seq.fetch_add (1, std::memory_order_acq_rel);   // (senar: s'està escrivint)
        anchor.store (c.anchor, std::memory_order_relaxed);
        base.store (c.base, std::memory_order_relaxed);
        tpf.store (c.tpf, std::memory_order_relaxed);
        rate.store (c.rate, std::memory_order_relaxed);
        seed.store (c.seed, std::memory_order_relaxed);
        seq.fetch_add (1, std::memory_order_release);
    }
    bool load (Clock& c) const
    {
        for (int tries = 0; tries < 64; ++tries)
        {
            const uint32_t s1 = seq.load (std::memory_order_acquire);
            if (s1 & 1u) continue;
            c.anchor = anchor.load (std::memory_order_relaxed);
            c.base = base.load (std::memory_order_relaxed);
            c.tpf = tpf.load (std::memory_order_relaxed);
            c.rate = rate.load (std::memory_order_relaxed);
            c.seed = seed.load (std::memory_order_relaxed);
            std::atomic_thread_fence (std::memory_order_acquire);
            if (seq.load (std::memory_order_relaxed) == s1) return c.seed != 0;
        }
        return false;
    }
};

struct Slot                                             // un client: un procés que té CLM obert
{
    std::atomic<uint32_t> busy { 0 };
    std::atomic<int32_t> program { -1 };                // el seu programa (programs); -1: no n'hi ha cap de lliure
    std::atomic<uint64_t> lastOut { 0 };                // l'hora (host) de l'última escriptura (0: encara cap)
    std::atomic<uint64_t> gen { 0 };                    // (cada client nou, un més: close no treu el d'un altre)
    uint32_t pid = 0;                                   // (Locked)
    uint64_t created = 0;                               // (Locked) quan va començar el procés (un pid es pot repetir)
    char programId[kIdSize] = {};                       // (Locked)
    RingMarks marks;
    // Els talls (vegeu lose): mentre sona (live), qui llegeix les seves sortides compta les mostres que encara no hi
    // són. lateEnd: fins on s'ha comptat; lost: les mostres perdudes; talls: els trossos (un de seguit és un tall)
    std::atomic<int32_t> live { 0 };
    mutable std::atomic<int64_t> lateEnd { RingMarks::kNever }, lost { 0 };
    mutable std::atomic<uint32_t> talls { 0 };
    float data[kChannels * kRing];                      // les seves sortides, canal per canal
};
struct CardSource                                       // una targeta com a font: les seves entrades (des de base)
{
    std::atomic<int32_t> program { -1 }, base { 0 }, channels { 0 };   // channels 0: cap
    std::atomic<uint32_t> gen { 0 };                    // +1 cada vegada que el lloc canvia (qui hi escriu, ho mira)
    RingMarks marks;
    char uid[kIdSize] = {};                             // (Locked)
};

struct Shared
{
    std::atomic<uint32_t> magic { 0 }, version { 0 };
    uint64_t size = 0;
    SharedClock clock;
    std::atomic<uint64_t> configGen { 0 };              // +1 a cada configuració nova (els drivers en miren la freqüència)
    std::atomic<uint32_t> route[kDests];                // la font de cada destinació: vegeu routeCode (0: cap)
    std::atomic<int32_t> ownProgram[kMaxDevices];       // el programa de cada lloc d'entrades pròpies (-1: cap)
    // (Locked)
    char programs[kMaxPrograms][kIdSize];               // l'id de cada programa ("": lliure)
    char ownId[kMaxDevices][kIdSize];                   // el programa de cada lloc d'entrades pròpies
    double wantRate = 48000;
    char lockUid[kIdSize] = {};                         // la targeta que fa de rellotge ("": l'intern)
    double lockOffset = 0;
    uint32_t configLen = 0, serviceLen = 0;
    char configText[kConfigSize];
    char serviceText[kServiceSize];
    CardSource cards[kMaxCards];
    Slot slots[kClients];
    float cardData[kCardChannels * kRing];              // les entrades de les targetes, canal per canal (des de base)
};
inline constexpr size_t kSize = sizeof (Shared);

inline uint32_t routeCode (int program, int ch) { return ((uint32_t) (program + 1) << 8) | (uint32_t) ch; }
inline void copyId (char (&dst)[kIdSize], const std::string& s)
{
    const size_t n = std::min (s.size(), (size_t) kIdSize - 1);
    std::memcpy (dst, s.data(), n);
    dst[n] = 0;
}
inline std::string idOf (const char (&src)[kIdSize]) { return std::string (src, strnlen (src, (size_t) kIdSize)); }

// ---- Locked ------------------------------------------------------------------------------------------------------

inline Config config (const Shared& s)
{
    Config c;
    if (! text::fromText (std::string (s.configText, std::min<size_t> (s.configLen, (size_t) kConfigSize)), c)) c = {};
    normalize (c);
    return c;
}
inline ServiceState service (const Shared& s)
{
    ServiceState v;
    if (! text::fromText (std::string (s.serviceText, std::min<size_t> (s.serviceLen, (size_t) kServiceSize)), v)) v = {};
    return v;
}
inline bool setService (Shared& s, const ServiceState& v)
{
    const std::string t = text::toText (v);
    if (t.size() > (size_t) kServiceSize) return false;
    std::memcpy (s.serviceText, t.data(), t.size());
    s.serviceLen = (uint32_t) t.size();
    return true;
}

// El rellotge intern a aquesta freqüència. La línia de temps continua més enllà de l'anterior (i el seed avisa del salt)
inline void setClock (Shared& s, double rate, double now, double tps)
{
    Clock old;
    const bool had = s.clock.load (old);
    Clock c;
    c.anchor = now;
    c.tpf = tps / rate;
    c.rate = rate;
    c.base = had ? (std::floor (old.sampleAt (now) / kPeriod) + 2) * kPeriod : 0;
    c.seed = had ? old.seed + 1 : 1;
    s.clock.store (c);
    s.lockUid[0] = 0;
    s.lockOffset = 0;
}
// El rellotge de la targeta mestra (vegeu Lock). Un salt d'offset (o una altra targeta) és una línia de temps nova. Sense
// targeta (uid buit), torna l'intern
inline bool follow (Shared& s, const Lock& l, double now, double tps)
{
    Clock old;
    s.clock.load (old);
    if (l.uid.empty()) { if (s.lockUid[0] != 0) setClock (s, old.rate, now, tps); return true; }
    const double nominal = tps / old.rate;
    if (l.host <= 0 || std::abs (l.ticksPerFrame / nominal - 1.0) > 0.01) return false;     // (una deriva de més de l'1%: no)
    Clock c;
    c.anchor = l.host;
    c.base = l.sample + l.offset;
    c.tpf = l.ticksPerFrame;
    c.rate = old.rate;
    c.seed = l.uid != idOf (s.lockUid) || l.offset != s.lockOffset ? old.seed + 1 : old.seed;
    copyId (s.lockUid, l.uid);
    s.lockOffset = l.offset;
    s.clock.store (c);
    return true;
}

// Si un programa encara fa falta: té clients, rutes, nom o entrades pròpies (o és una targeta de la xarxa)
inline bool needed (const Shared& s, int p, const Config& c)
{
    const std::string id = idOf (s.programs[p]);
    for (const auto& sl : s.slots) if (sl.busy.load() != 0 && sl.program.load() == p) return true;
    if (! c.nameOf (id).empty() || c.hasDevice (id) || (isCard (id) && c.card (cardUid (id)) != nullptr)) return true;
    return std::any_of (c.routes.begin(), c.routes.end(), [&] (const Route& r) { return r.tx == id; });
}
// El número d'un programa (el fa nou si cal; si no n'hi ha cap de lliure, en recupera un que ja no fa falta). -1: cap
inline int programIndex (Shared& s, const std::string& id, const Config& c)
{
    int free = -1;
    for (int p = 0; p < kMaxPrograms; ++p)
    {
        if (s.programs[p][0] != 0 && idOf (s.programs[p]) == id) return p;
        if (free < 0 && s.programs[p][0] == 0) free = p;
    }
    for (int p = 0; p < kMaxPrograms && free < 0; ++p) if (! needed (s, p, c)) free = p;
    if (free >= 0) copyId (s.programs[free], id);
    return free;
}

// Fa que les rutes, les targetes i les entrades pròpies siguin les de la configuració (al moment). Si la freqüència
// canvia, el rellotge intern a la nova (la mestra, el servei la torna a enganxar). Les rutes dels programes que no hi
// caben, fora. Torna el text de la configuració (el que es desa); buit si no hi cap
inline std::string apply (Shared& s, Config want, double now, double tps)
{
    normalize (want);
    // Les entrades pròpies: els programes que ja en tenien es queden el seu lloc; els que ja no, fora; els nous, un lliure
    for (int k = 0; k < kMaxDevices; ++k)
        if (s.ownId[k][0] != 0 && ! want.hasDevice (idOf (s.ownId[k]))) { s.ownId[k][0] = 0; s.ownProgram[k].store (-1, std::memory_order_release); }
    for (const auto& p : want.devices)
    {
        int slot = -1;
        for (int k = 0; k < kMaxDevices && slot < 0; ++k) if (s.ownId[k][0] != 0 && idOf (s.ownId[k]) == p) slot = k;
        for (int k = 0; k < kMaxDevices && slot < 0; ++k) if (s.ownId[k][0] == 0) { slot = k; copyId (s.ownId[k], p); }
        if (slot >= 0) s.ownProgram[slot].store (programIndex (s, p, want), std::memory_order_release);
    }
    // Les targetes com a fonts: les que no canvien es queden (amb el seu anell); les altres, de nou
    int base = 0;
    bool used[kMaxCards] = {};
    for (const auto& k : want.cards)
    {
        int slot = -1;
        for (int i = 0; i < kMaxCards && slot < 0; ++i) if (! used[i] && s.cards[i].channels.load() > 0 && idOf (s.cards[i].uid) == k.uid) slot = i;
        for (int i = 0; i < kMaxCards && slot < 0; ++i) if (! used[i] && s.cards[i].channels.load() == 0) slot = i;
        if (slot >= 0 && k.inputs > 0)
        {
            auto& cs = s.cards[slot];
            used[slot] = true;
            if (idOf (cs.uid) != k.uid || cs.base.load() != base || cs.channels.load() != k.inputs)
            {
                cs.channels.store (0, std::memory_order_release);
                cs.gen.fetch_add (1, std::memory_order_acq_rel);
                Ops::clear (cs.marks);
                copyId (cs.uid, k.uid);
                cs.base.store (base, std::memory_order_relaxed);
                cs.program.store (programIndex (s, cardId (k.uid), want), std::memory_order_relaxed);
                cs.channels.store (k.inputs, std::memory_order_release);
            }
        }
        base += k.inputs;
    }
    for (int i = 0; i < kMaxCards; ++i)
        if (! used[i] && s.cards[i].channels.load() > 0)
        {
            s.cards[i].channels.store (0, std::memory_order_release);
            s.cards[i].gen.fetch_add (1, std::memory_order_acq_rel);
            s.cards[i].uid[0] = 0;
        }
    // Les rutes
    std::vector<uint32_t> codes ((size_t) kDests, 0);
    std::vector<Route> kept;
    std::vector<int> outBase;
    int o = 0;
    for (const auto& k : want.cards) { outBase.push_back (o); o += k.outputs; }
    for (const auto& r : want.routes)
    {
        int d = -1;
        if (r.rx.empty()) d = r.in;
        else if (isCard (r.rx))
        {
            for (size_t k = 0; k < want.cards.size(); ++k) if (cardId (want.cards[k].uid) == r.rx) d = kInputs + outBase[k] + r.in;
        }
        else
            for (int k = 0; k < kMaxDevices; ++k) if (s.ownId[k][0] != 0 && idOf (s.ownId[k]) == r.rx) d = kOwnBase + k * kChannels + r.in;
        const int tp = d >= 0 ? programIndex (s, r.tx, want) : -1;
        if (tp < 0 || d < 0 || d >= kDests) continue;
        codes[(size_t) d] = routeCode (tp, r.txCh);
        kept.push_back (r);
    }
    want.routes = kept;
    const std::string t = text::toText (want);
    if (t.size() > (size_t) kConfigSize) return {};
    for (int d = 0; d < kDests; ++d) s.route[d].store (codes[(size_t) d], std::memory_order_release);
    if (want.rate != s.wantRate) { s.wantRate = want.rate; setClock (s, want.rate, now, tps); }
    std::memcpy (s.configText, t.data(), t.size());
    s.configLen = (uint32_t) t.size();
    s.configGen.fetch_add (1, std::memory_order_release);
    return t;
}

// El bloc a punt (el primer que l'obre): la configuració desada i el rellotge intern. Si ja hi era, res. false: és
// d'una altra versió (un programa amb un ASIO vell obert)
inline bool attach (void* mem, const Config& saved, double now, double tps)
{
    auto* s = (Shared*) mem;
    const uint32_t m = s->magic.load (std::memory_order_acquire);
    if (m == kMagic) return s->version.load() == kVersion && s->size == kSize;
    if (m != 0) return false;
    s = new (mem) Shared;                               // (sense "()": no posa a zero tot el bloc, que ja ho és)
    for (auto& r : s->route) r.store (0, std::memory_order_relaxed);
    for (auto& o : s->ownProgram) o.store (-1, std::memory_order_relaxed);
    s->size = kSize;
    s->wantRate = rateOk (saved.rate) ? saved.rate : 48000;
    setClock (*s, s->wantRate, now, tps);
    apply (*s, saved, now, tps);
    s->version.store (kVersion, std::memory_order_relaxed);
    s->magic.store (kMagic, std::memory_order_release);
    return true;
}

// Un procés obre CLM: el seu programa (el del mateix procés, si ja hi és; si no, el de l'executable; si un altre procés
// ja el fa servir, "... #2"...) i el seu anell. Torna el lloc (-1: no n'hi ha cap de lliure); gen, per a close
inline int open (Shared& s, uint32_t pid, uint64_t created, const std::string& exe, uint64_t& gen)
{
    std::string id;
    for (const auto& sl : s.slots) if (sl.busy.load() != 0 && sl.pid == pid && sl.created == created) id = idOf (sl.programId);
    if (id.empty())
    {
        const std::string base = exe.empty() ? "pid " + std::to_string (pid) : exe;
        auto taken = [&] (const std::string& x) {
            for (const auto& sl : s.slots) if (sl.busy.load() != 0 && idOf (sl.programId) == x) return true;
            return false;
        };
        id = base;
        for (int k = 2; taken (id); ++k) id = base + " #" + std::to_string (k);
    }
    for (int i = 0; i < kClients; ++i)
    {
        auto& sl = s.slots[i];
        if (sl.busy.load() != 0) continue;
        sl.pid = pid;
        sl.created = created;
        copyId (sl.programId, id);
        Ops::clear (sl.marks);
        sl.live.store (0);
        sl.lastOut.store (0);
        sl.program.store (programIndex (s, id, config (s)), std::memory_order_relaxed);
        gen = sl.gen.fetch_add (1) + 1;
        sl.busy.store (1, std::memory_order_release);
        return i;
    }
    return -1;
}
inline void close (Shared& s, int slot, uint64_t gen)
{
    if (slot < 0 || slot >= kClients) return;
    auto& sl = s.slots[slot];
    if (sl.busy.load() == 0 || sl.gen.load() != gen) return;
    sl.live.store (0, std::memory_order_release);
    sl.busy.store (0, std::memory_order_release);
    sl.program.store (-1, std::memory_order_release);
}
// Els clients dels processos que ja no hi són (un programa que ha petat sense tancar CLM). alive (pid, created)
template <typename Alive> int reap (Shared& s, Alive alive)
{
    int n = 0;
    for (auto& sl : s.slots)
        if (sl.busy.load() != 0 && ! alive (sl.pid, sl.created))
        {
            sl.live.store (0, std::memory_order_release);
            sl.busy.store (0, std::memory_order_release);
            sl.program.store (-1, std::memory_order_release);
            ++n;
        }
    return n;
}

inline State state (const Shared& s, double now, double tps)
{
    State st;
    Clock c;
    st.rate = s.clock.load (c) ? c.rate : s.wantRate;
    for (const auto& sl : s.slots)
    {
        if (sl.busy.load() == 0) continue;
        const uint64_t t = sl.lastOut.load (std::memory_order_relaxed);
        st.clients.push_back ({ idOf (sl.programId), (int) sl.pid, t != 0 && now - (double) t < kRunningSeconds * tps, t != 0 });
    }
    st.clock = idOf (s.lockUid);
    return st;
}

// ---- El fil d'àudio (sense bloquejar) ----------------------------------------------------------------------------

inline bool clock (const Shared& s, Clock& c) { return s.clock.load (c); }

// On comencen les entrades d'un programa: les seves, si en té (kOwnBase + ...); si no, les de CLM (0)
inline int inputBase (const Shared& s, int program)
{
    if (program < 0) return 0;
    for (int k = 0; k < kMaxDevices; ++k) if (s.ownProgram[k].load (std::memory_order_acquire) == program) return kOwnBase + k * kChannels;
    return 0;
}

// Els talls d'un client. Tothom llegeix mostres d'abans d'ara (l'ASIO, el servei: a now - buffer) i el client les
// escriu un buffer per endavant (a now + buffer): si quan algú les llegeix encara no hi són, el client ha fet tard i
// s'han perdut (es llegeixen com a silenci). Ho compta qui llegeix (fill), i el client mateix quan salta cicles (write:
// el forat no hi serà mai). Només mentre sona (begin/end: ni abans de començar, ni aturat, ni en una línia de temps
// nova) i si el forat és a prop del que ha escrit (un salt del rellotge no és un tall). Els d'un mateix client
// s'avisen (win/XarxaAsio.cpp: kAsioOverload).

// (fil d'àudio) Les mostres [from, to) d'aquest client s'han perdut. Si diversos les llegeixen, es compten un cop; un
// tros que comença on acabava l'anterior és el mateix tall
inline void lose (const Slot& sl, int64_t from, int64_t to)
{
    int64_t le = sl.lateEnd.load (std::memory_order_acquire);
    for (;;)
    {
        const int64_t a = std::max (from, le);
        if (a >= to) return;
        if (sl.lateEnd.compare_exchange_weak (le, to, std::memory_order_acq_rel, std::memory_order_acquire))
        {
            sl.lost.fetch_add (to - a, std::memory_order_relaxed);
            if (from > le) sl.talls.fetch_add (1, std::memory_order_release);
            return;
        }
    }
}
// (el fil d'àudio del client) Comença a sonar, o torna a començar (una línia de temps nova): l'anell, de nou (fins que
// hi escrigui, no hi ha res a comptar). end: s'atura
inline void begin (Shared& s, int slot)
{
    auto& sl = s.slots[slot];
    Ops::clear (sl.marks);
    sl.lateEnd.store (RingMarks::kNever, std::memory_order_relaxed);
    sl.live.store (1, std::memory_order_release);
}
inline void end (Shared& s, int slot) { s.slots[slot].live.store (0, std::memory_order_release); }

// Les sortides d'un client: n mostres des de l'hora t0; get (c, i), la mostra i del canal c. host: l'hora d'ara
template <typename Get> void write (Shared& s, int slot, int64_t t0, int n, uint64_t host, Get&& get)
{
    auto& sl = s.slots[slot];
    if (sl.live.load (std::memory_order_relaxed) != 0)                      // (ha saltat cicles: el forat, perdut)
        if (const int64_t e = sl.marks.end.load (std::memory_order_relaxed); e != RingMarks::kNever && t0 > e && t0 - e < kRing - kGuard)
            lose (sl, e, t0);
    Ops::write (sl.marks, sl.data, kChannels, t0, n, get);
    sl.lastOut.store (host == 0 ? 1 : host, std::memory_order_relaxed);
}
// Les entrades d'una targeta (el servei): la del lloc slot, si encara és seu (gen: vegeu cardSlot)
template <typename Get> void writeCard (Shared& s, int slot, uint32_t gen, int64_t t0, int n, Get&& get)
{
    if (slot < 0 || slot >= kMaxCards) return;
    auto& cs = s.cards[slot];
    const int ch = cs.channels.load (std::memory_order_acquire);
    if (ch <= 0 || cs.gen.load (std::memory_order_acquire) != gen) return;
    Ops::write (cs.marks, s.cardData + (size_t) cs.base.load (std::memory_order_relaxed) * (size_t) kRing, ch, t0, n, get);
}
// El lloc (a cards) de la targeta uid i la seva generació; -1 si no hi és (o no té entrades). (Locked: el servei el mira
// en engegar el pont)
inline int cardSlot (const Shared& s, const std::string& uid, uint32_t& gen)
{
    for (int i = 0; i < kMaxCards; ++i)
        if (s.cards[i].channels.load() > 0 && idOf (s.cards[i].uid) == uid) { gen = s.cards[i].gen.load(); return i; }
    return -1;
}

// Les destinacions [first, first + count): cada una, de la seva font (la suma dels clients d'aquell programa, o la
// targeta); si no en té, silenci. dest (d) torna on va la destinació first + d: { punter, stride } (punter nul: res)
struct Out { float* p = nullptr; int stride = 1; };
template <typename Dest> void fill (const Shared& s, int first, int count, int64_t t0, int frames, Dest&& dest)
{
    const RingMarks* marks[kClients + kMaxCards];
    const float* data[kClients + kMaxCards];
    const Slot* client[kClients + kMaxCards];           // (els clients que sonen: se'n compten els talls; si no, nul)
    bool used[kClients + kMaxCards];
    int programs[kClients + kMaxCards], chans[kClients + kMaxCards];
    int n = 0;
    for (const auto& sl : s.slots)
        if (sl.busy.load (std::memory_order_acquire) != 0)
            if (const int p = sl.program.load (std::memory_order_relaxed); p >= 0)
            {
                client[n] = sl.live.load (std::memory_order_acquire) != 0 ? &sl : nullptr; used[n] = false;
                marks[n] = &sl.marks; data[n] = sl.data; programs[n] = p; chans[n++] = kChannels;
            }
    for (const auto& cs : s.cards)
        if (const int ch = cs.channels.load (std::memory_order_acquire); ch > 0)
        {
            client[n] = nullptr; used[n] = false;
            marks[n] = &cs.marks; data[n] = s.cardData + (size_t) cs.base.load (std::memory_order_relaxed) * (size_t) kRing;
            programs[n] = cs.program.load (std::memory_order_relaxed); chans[n++] = ch;
        }
    for (int d = 0; d < count && first + d < kDests; ++d)
    {
        const Out o = dest (d);
        if (o.p == nullptr) continue;
        const uint32_t code = s.route[first + d].load (std::memory_order_acquire);
        bool any = false;
        if (code != 0)
        {
            const int tp = (int) (code >> 8) - 1, tc = (int) (code & 0xFF);
            for (int k = 0; k < n; ++k)
                if (programs[k] == tp && tc < chans[k]) { Ops::read (*marks[k], data[k], tc, t0, frames, o.p, o.stride, any); any = true; used[k] = true; }
        }
        if (! any) for (int i = 0; i < frames; ++i) o.p[(size_t) i * (size_t) o.stride] = 0.0f;
    }
    // els talls: el que hem llegit dels clients que sonen i encara no hi era (vegeu lose)
    for (int k = 0; k < n; ++k)
        if (client[k] != nullptr && used[k])
            if (const int64_t e = marks[k]->end.load (std::memory_order_acquire); e != RingMarks::kNever && t0 + frames > e && t0 + frames - e < kRing - kGuard)
                lose (*client[k], std::max (t0, e), t0 + frames);
}

} // namespace xarxa::comu
