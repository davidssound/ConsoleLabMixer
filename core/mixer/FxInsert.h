// mixer/FxInsert.h - Els efectes de Console Lab (els del rack de la WING, wingfx/: reverbs, delays, modulació, pitch,
// EQ, dinàmica, channel strips...) com a inserts d'una tira. Sense JUCE.
//
// A l'escena, un insert d'efecte és com un efecte de la WING: { "on", "uid", "type": "fx", "name", "mdl": "HALL",
// "fxmix": 100, ...les claus del model }. wing::detail::fxOf en treu la configuració del motor (wing::Fx), i sona amb
// el mateix que fa servir la WING: un motor de la M32 (m32::FxProcessor), el processador propi (NativeChain) o el
// Combinator de 5 bandes.
//
// Fils: FxRack (fil de missatges) guarda un FxInsert per uid i li passa la configuració nova quan canvia (set). El fil
// d'àudio la copia a l'inici del bloc si no l'està escrivint ningú (sense esperar mai: si hi és, ho fa al bloc
// següent). Res de memòria nova al fil d'àudio: el processador es prepara quan es crea.
#pragma once
#include <atomic>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <thread>
#include <type_traits>
#include "MixerState.h"
#include "../WingModel.h"                           // wing::detail::fxOf, findFxModel
#include "../WingEngine.h"                          // NativeChain
#include "../FxDsp.h"
#include "../WingCombinator.h"

namespace mixer {

class FxInsert : public InsertProcessor
{
public:
    static constexpr int kMax = 256;                // (= Engine::kChunk: el motor no en passa mai més)
    static_assert (std::is_trivially_copyable<wing::Fx>::value, "wing::Fx s'ha de poder copiar al fil d'àudio");

    explicit FxInsert (double sampleRate) : fs (sampleRate > 0 ? sampleRate : 48000.0)
    {
        proc = std::make_unique<m32::FxProcessor>();
        proc->prepare (fs, kMax);
        cmb.prepare (fs);
    }
    double rate() const { return fs; }

    // (fil de missatges) La configuració nova (la copia el fil d'àudio al bloc següent)
    void set (const wing::Fx& f)
    {
        while (busy.exchange (true, std::memory_order_acquire)) std::this_thread::yield();
        shared = f;
        dirty.store (true, std::memory_order_relaxed);
        busy.store (false, std::memory_order_release);
    }

    // (fil d'àudio) R = nullptr: tira mono (l'efecte rep el mateix als dos costats i en torna la mitjana)
    void process (float* a, float* b, int n) override
    {
        if (dirty.load (std::memory_order_relaxed) && ! busy.exchange (true, std::memory_order_acquire))
        {
            if (dirty.exchange (false, std::memory_order_relaxed)) { cfg = shared; configure(); }
            busy.store (false, std::memory_order_release);
        }
        if (cfg.type < 0 || n <= 0 || n > kMax) return;                 // sense efecte (o no s'emula): passa
        float* L = tmpL.data();
        float* R = tmpR.data();
        std::copy (a, a + n, L);
        std::copy (b != nullptr ? b : a, (b != nullptr ? b : a) + n, R);
        float gr = 0.0f;
        if (cfg.type == wing::kNativeFx) { nat.process (L, R, n); gr = nat.grDb; }
        else if (cfg.type == wing::kCombinatorFx) { cmb.process (L, R, n); gr = cmb.grDb; }
        else
        {
            proc->processReal (cfg.type, cfg.real.data(), L, R, n);
            gr = proc->gainReductionDb();
            if (cfg.outDb != 0.0f) { const float og = wing::Engine::dbGain (cfg.outDb); for (int i = 0; i < n; ++i) { L[i] *= og; R[i] *= og; } }
        }
        grDb.store (std::abs (gr), std::memory_order_relaxed);
        // sec / processat (fxmix)
        const float mx = cfg.mix;
        for (int i = 0; i < n; ++i)
        {
            const float wl = b != nullptr ? L[i] : 0.5f * (L[i] + R[i]);
            a[i] += (wl - a[i]) * mx;
            if (b != nullptr) b[i] += (R[i] - b[i]) * mx;
        }
    }
    int latency() const override { return 0; }

    std::atomic<float> grDb { 0.0f };               // la reducció de guany (dinàmica), per a la interfície

private:
    void configure()
    {
        if (cfg.type == wing::kNativeFx) nat.configure (cfg.nat, fs);
        else if (cfg.type == wing::kCombinatorFx) cmb.configure (cfg.cmb);
    }

    double fs;
    std::unique_ptr<m32::FxProcessor> proc;
    wing::Engine::NativeChain nat;
    wing::Combinator5 cmb;
    wing::Fx cfg, shared;
    std::atomic<bool> busy { false }, dirty { false };
    std::array<float, kMax> tmpL {}, tmpR {};
};

// Els efectes de l'escena, per uid (fil de missatges). Es fa servir com el PluginRack de l'app: beginResolve,
// resolve per a cada insert "fx" (des de Model::state), endResolve (treu els que ja no hi són).
class FxRack
{
public:
    void setRate (double r) { rate = r > 0 ? r : 48000.0; }
    void beginResolve() { alive.clear(); }
    std::shared_ptr<InsertProcessor> resolve (const wing::JValue& ins)
    {
        const wing::JValue* u = ins.child ("uid");
        if (u == nullptr || u->str().empty()) return nullptr;
        const std::string uid = u->str();
        alive.insert (uid);
        Item& it = items[uid];
        if (it.fx == nullptr || it.fx->rate() != rate) { it.fx = std::make_shared<FxInsert> (rate); it.sig.clear(); }
        // només si ha canviat (el que hi ha a l'escena, menys l'ON, que ja mira el motor)
        wing::JValue v = ins;
        v.members.erase (std::remove_if (v.members.begin(), v.members.end(), [] (const auto& m) { return m.first == "on"; }), v.members.end());
        std::string sig = wing::serialize (v);
        if (sig != it.sig) { it.sig = std::move (sig); it.fx->set (wing::detail::fxOf (&ins)); }
        return it.fx;
    }
    void endResolve()
    {
        for (auto it = items.begin(); it != items.end();)
            it = alive.count (it->first) ? std::next (it) : items.erase (it);    // (el pla vell en guarda una còpia)
    }
    FxInsert* find (const std::string& uid) { auto it = items.find (uid); return it != items.end() ? it->second.fx.get() : nullptr; }
    int size() const { return (int) items.size(); }

private:
    struct Item { std::shared_ptr<FxInsert> fx; std::string sig; };
    std::map<std::string, Item> items;
    std::set<std::string> alive;
    double rate = 48000.0;
};

} // namespace mixer
