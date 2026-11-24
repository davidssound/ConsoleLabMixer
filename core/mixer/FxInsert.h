// mixer/FxInsert.h - Els efectes de Console Lab (els del rack de la WING) com a inserts d'una tira. Sense JUCE.
//
// L'efecte és una fxkit::Unit (fxkit/FxUnit.h, compartit amb M32Emu): el so, l'estat i els mesuradors són allà. Aquí
// només hi ha com es connecta al mesclador: FxInsert (l'InsertProcessor que crida el motor) i FxRack (un per uid).
//
// A l'escena, un insert d'efecte és com un efecte de la WING: { "on", "uid", "type": "fx", "name", "mdl": "HALL",
// "fxmix": 100, ...les claus del model }: és l'estat de la unitat (més "on", "uid", "type" i "name", que són de l'insert).
//
// Fils: FxRack (fil de missatges) passa l'estat nou a la unitat quan canvia (Unit::setState). El fil d'àudio el copia a
// l'inici del bloc si no l'està escrivint ningú (sense esperar mai). Res de memòria nova al fil d'àudio.
#pragma once
#include <map>
#include <memory>
#include <set>
#include <string>
#include "MixerState.h"
#include "../../fxkit/FxUnit.h"

namespace mixer {

class FxInsert : public InsertProcessor
{
public:
    explicit FxInsert (double sampleRate) : unit (sampleRate) {}
    double rate() const { return unit.rate(); }
    void set (const wing::Fx& f) { unit.setConfig (f); }                   // (fil de missatges)
    void process (float* a, float* b, int n) override { unit.process (a, b, n); }
    int latency() const override { return unit.latency(); }

    fxkit::Unit unit;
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
        if (sig != it.sig) { it.sig = std::move (sig); it.fx->unit.setState (ins); }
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
