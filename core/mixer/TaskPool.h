// mixer/TaskPool.h - Reparteix la feina del fil d'àudio entre diversos fils (els nuclis del Mac).
//
// parallelFor (n, fn, ctx) crida fn (ctx, i) per a i = 0..n-1 i torna quan totes han acabat. El fil que crida també
// treballa. Sense memòria nova ni bloquejos al fil que crida: només operacions atòmiques (i, si algun fil dorm, un
// notify). Els fils esperen girant una estona curta (setSpin) i després dormen; si un avís es perd, es desperten sols
// al cap de 2 ms (i mentrestant el fil que crida fa la feina).
//
// rest(): el bloc s'ha acabat i el següent és més lluny del que girarien (l'app ho sap: el període de la targeta), i
// els fils que giren se'n van a dormir ara. Girar fins a l'últim microsegon per dormir igualment és CPU de temps real
// llençada: als nuclis ràpids, els que necessiten la targeta (coreaudiod) i les altres apps.
//
// Fils actius (setActive): només hi treballen els primers k; la resta dormen. Amb poca feina (blocs curts, poques
// tires) val més tenir pocs fils: cada nivell del graf espera el fil més lent, i un fil de més és una ocasió més que el
// sistema el desperti tard.
//
// onSetup (k) es crida a dins de cada fil quan comença i cada vegada que es demana refreshThreads() (l'app hi posa la
// prioritat de temps real i l'uneix al workgroup d'àudio del Mac, que canvia amb la targeta).
//
// La feina (ticket, 64 bits) = generació (32) | total (16) | següent índex (16). Un fil només agafa un índex amb un
// compare-and-swap sobre el ticket de la feina que veu: si la feina ja ha canviat, falla i no toca res.
#pragma once
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>
#if defined (__x86_64__) || defined (_M_X64)
 #include <immintrin.h>
#endif

namespace mixer {

inline void cpuPause()
{
#if defined (__x86_64__) || defined (_M_X64)
    _mm_pause();
#elif defined (__aarch64__)
    __asm__ __volatile__ ("yield");
#endif
}

// Sense fils: ho fa tot el que crida
class TaskRunner
{
public:
    virtual ~TaskRunner() = default;
    virtual int workers() const { return 0; }
    virtual void parallelFor (int n, void (*fn) (void*, int), void* ctx) { for (int i = 0; i < n; ++i) fn (ctx, i); }
};

class TaskPool : public TaskRunner
{
public:
    explicit TaskPool (int numWorkers, std::function<void (int)> onSetup = {}, int spinMicros = 300)
        : setup (std::move (onSetup)), spinUs (spinMicros), activeN (numWorkers)
    {
        for (int k = 0; k < numWorkers; ++k)
            threads.emplace_back ([this, k] { loop (k); });
    }
    ~TaskPool() override
    {
        quit.store (true);
        { std::lock_guard<std::mutex> l (m); }
        cv.notify_all();
        for (auto& t : threads) t.join();
    }
    int workers() const override { return (int) threads.size(); }

    // Quants fils hi treballen (0: ho fa tot el que crida). Des de qualsevol fil.
    void setActive (int k)
    {
        k = k < 0 ? 0 : k > workers() ? workers() : k;
        if (activeN.exchange (k) != k) { { std::lock_guard<std::mutex> l (m); } cv.notify_all(); }
    }
    int active() const { return activeN.load (std::memory_order_relaxed); }
    // Quanta estona giren els fils esperant feina abans de dormir (microsegons)
    void setSpin (int micros) { spinUs.store (micros < 0 ? 0 : micros, std::memory_order_relaxed); }
    int spin() const { return spinUs.load (std::memory_order_relaxed); }
    // (el fil que crida, entre dues parallelFor) Els fils que giren esperant feina, a dormir ara (la parallelFor
    // següent els desperta, com sempre que dormen)
    void rest() { resting.store (true, std::memory_order_relaxed); }
    // Torna a cridar onSetup a cada fil (quan acabi el que fa)
    void refreshThreads() { setupGen.fetch_add (1); { std::lock_guard<std::mutex> l (m); } cv.notify_all(); }

    void parallelFor (int n, void (*f) (void*, int), void* c) override
    {
        if (n <= 1 || activeN.load (std::memory_order_relaxed) == 0 || n > 0xffff) { TaskRunner::parallelFor (n, f, c); return; }
        fn.store (f, std::memory_order_relaxed);
        ctx.store (c, std::memory_order_relaxed);
        done.store (0, std::memory_order_relaxed);
        resting.store (false, std::memory_order_relaxed);
        ++gen;
        ticket.store (((uint64_t) gen << 32) | ((uint64_t) n << 16), std::memory_order_release);
        if (sleeping.load (std::memory_order_relaxed) > 0) cv.notify_all();
        work();
        if (done.load (std::memory_order_acquire) < n)
        {
            // (ja no queda res per agafar: espera els fils que encara fan la seva tira; es compta, per al registre de talls)
            const auto t = std::chrono::steady_clock::now();
            while (done.load (std::memory_order_acquire) < n) cpuPause();
            waitNs += std::chrono::duration_cast<std::chrono::nanoseconds> (std::chrono::steady_clock::now() - t).count();
        }
    }
    // (el fil que crida) Quanta estona ha esperat els altres fils des de l'última vegada (ns), i torna a zero
    int64_t takeWaitNs() { const int64_t w = waitNs; waitNs = 0; return w; }

private:
    // Agafa índexs de la feina d'ara fins que no en queden (torna true si n'ha fet algun)
    bool work()
    {
        bool did = false;
        uint64_t v = ticket.load (std::memory_order_acquire);
        for (;;)
        {
            const uint32_t total = (uint32_t) ((v >> 16) & 0xffff), idx = (uint32_t) (v & 0xffff);
            if (idx >= total) return did;
            if (! ticket.compare_exchange_weak (v, v + 1, std::memory_order_acq_rel, std::memory_order_acquire)) continue;
            fn.load (std::memory_order_relaxed) (ctx.load (std::memory_order_relaxed), (int) idx);
            done.fetch_add (1, std::memory_order_acq_rel);
            did = true;
            v = ticket.load (std::memory_order_acquire);
        }
    }
    bool pending() const
    {
        const uint64_t v = ticket.load (std::memory_order_acquire);
        return (v & 0xffff) < ((v >> 16) & 0xffff);
    }
    void loop (int k)
    {
        using clock = std::chrono::steady_clock;
        uint32_t seenSetup = setupGen.load();
        if (setup) setup (k);
        while (! quit.load (std::memory_order_relaxed))
        {
            if (const uint32_t g = setupGen.load(); g != seenSetup) { seenSetup = g; if (setup) setup (k); }
            // un fil que no és actiu dorm (no compta a "sleeping": el fil d'àudio no l'ha de despertar)
            if (k >= activeN.load (std::memory_order_relaxed))
            {
                std::unique_lock<std::mutex> l (m);
                cv.wait_for (l, std::chrono::milliseconds (100), [this, k, seenSetup]
                             { return quit.load() || k < activeN.load() || setupGen.load() != seenSetup; });
                continue;
            }
            if (work()) continue;
            const auto until = clock::now() + std::chrono::microseconds (spinUs.load (std::memory_order_relaxed));
            bool got = false;
            while (clock::now() < until && ! quit.load (std::memory_order_relaxed))
            {
                if (pending()) { got = true; break; }
                if (resting.load (std::memory_order_relaxed)) break;          // (rest: fins al bloc següent, a dormir)
                for (int i = 0; i < 32; ++i) cpuPause();
            }
            if (got) continue;
            sleeping.fetch_add (1);
            {
                std::unique_lock<std::mutex> l (m);
                cv.wait_for (l, std::chrono::milliseconds (2), [this, k, seenSetup]
                             { return quit.load() || pending() || k >= activeN.load() || setupGen.load() != seenSetup; });
            }
            sleeping.fetch_sub (1);
        }
    }

    std::vector<std::thread> threads;
    std::function<void (int)> setup;
    std::atomic<uint64_t> ticket { 0 };
    std::atomic<void (*) (void*, int)> fn { nullptr };
    std::atomic<void*> ctx { nullptr };
    std::atomic<int> done { 0 }, sleeping { 0 };
    std::atomic<int> spinUs, activeN;
    std::atomic<uint32_t> setupGen { 0 };
    std::atomic<bool> quit { false }, resting { false };
    uint32_t gen = 0;                                      // (només el fil que crida)
    int64_t waitNs = 0;                                    // (només el fil que crida)
    std::mutex m;
    std::condition_variable cv;
};

} // namespace mixer
