// mixer/TaskPool.h - Reparteix la feina del fil d'àudio entre diversos fils (els nuclis del Mac).
//
// parallelFor (n, fn, ctx) crida fn (ctx, i) per a i = 0..n-1 i torna quan totes han acabat. El fil que crida també
// treballa. Sense memòria nova ni bloquejos al fil que crida: només operacions atòmiques (i, si algun fil dorm, un
// notify). Els fils esperen girant una estona curta (spinUs) i després dormen; si un avís es perd, es desperten sols
// al cap de 2 ms (i mentrestant el fil que crida fa la feina).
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
    // onStart (k): es crida a dins de cada fil quan comença (l'app hi posa la prioritat de temps real)
    explicit TaskPool (int numWorkers, std::function<void (int)> onStart = {}, int spinMicros = 300) : spinUs (spinMicros)
    {
        for (int k = 0; k < numWorkers; ++k)
            threads.emplace_back ([this, k, onStart] { if (onStart) onStart (k); loop(); });
    }
    ~TaskPool() override
    {
        quit.store (true);
        { std::lock_guard<std::mutex> l (m); }
        cv.notify_all();
        for (auto& t : threads) t.join();
    }
    int workers() const override { return (int) threads.size(); }

    void parallelFor (int n, void (*f) (void*, int), void* c) override
    {
        if (n <= 1 || threads.empty() || n > 0xffff) { TaskRunner::parallelFor (n, f, c); return; }
        fn.store (f, std::memory_order_relaxed);
        ctx.store (c, std::memory_order_relaxed);
        done.store (0, std::memory_order_relaxed);
        ++gen;
        ticket.store (((uint64_t) gen << 32) | ((uint64_t) n << 16), std::memory_order_release);
        if (sleeping.load (std::memory_order_relaxed) > 0) cv.notify_all();
        work();
        while (done.load (std::memory_order_acquire) < n) cpuPause();
    }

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
    void loop()
    {
        using clock = std::chrono::steady_clock;
        while (! quit.load (std::memory_order_relaxed))
        {
            if (work()) continue;
            const auto until = clock::now() + std::chrono::microseconds (spinUs);
            bool got = false;
            while (clock::now() < until && ! quit.load (std::memory_order_relaxed))
            {
                if (pending()) { got = true; break; }
                for (int k = 0; k < 32; ++k) cpuPause();
            }
            if (got) continue;
            sleeping.fetch_add (1);
            {
                std::unique_lock<std::mutex> l (m);
                cv.wait_for (l, std::chrono::milliseconds (2), [this] { return quit.load() || pending(); });
            }
            sleeping.fetch_sub (1);
        }
    }

    std::vector<std::thread> threads;
    std::atomic<uint64_t> ticket { 0 };
    std::atomic<void (*) (void*, int)> fn { nullptr };
    std::atomic<void*> ctx { nullptr };
    std::atomic<int> done { 0 }, sleeping { 0 };
    std::atomic<bool> quit { false };
    uint32_t gen = 0;                                      // (només el fil que crida)
    std::mutex m;
    std::condition_variable cv;
    int spinUs;
};

} // namespace mixer
