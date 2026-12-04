// mixer/MixerModel.h - El xou del Console Lab Mixer (JSON; abans en dèiem "escena") i els canvis des de la interfície.
//
//   { "type": "consolelab.mixer", "version": 1, "nextId": 12,
//     "strips": [ { "id": 1, "kind": "ch" | "bus" | "mtx" | "main", "name": "CH 1", "color": "E0562B", "stereo": false,
//                   "in": { "l": 0, "r": -1 },                       entrades físiques (0 = la 1; -1 = cap)
//                   "trim": 0, "inv": false, "lc": { "on": false, "f": 80 }, "hc": { "on": false, "f": 18000 },
//                   "gate": { "mdl": "GATE", "on": false, ...les claus del model },     wingdyn/ o un circuit
//                          o { "mdl": "PLUGIN", "on": true, "plugin": { ...com un insert de plugin } }   un VST3 / AU al lloc
//                   "eq": { "on": true, "bands": [ { "on": true, "shape": "BELL", "f": 1000, "g": 0, "q": 1, "slope": 12 }, ... ] },
//                          l'EQ és la de la Pro-Q 3 (ProEq.h): "shape" BELL, LSHV, LCUT, HSHV, HCUT, NOTCH, BP, TILT, FTILT;
//                          "slope" en dB/oct (0: Brickwall); fins a 24 bandes. Les escenes d'abans ("type": "PEQ"...)
//                          es converteixen en obrir-les (migrateEq). Dinàmica (Bell, prestatgeries, Tilt): "range" (dB,
//                          ±30; 0 o sense: estàtica), "dyn" (encesa; per defecte no), "auto" (el llindar Auto; per
//                          defecte sí) i "thr" (dBFS, -90..0, si no és Auto)
//                   "dyn": { "mdl": "COMP", "on": false, ... },
//                   "ins": [ { "on": true, "type": "plugin", "mix": 100, ... } ],    (l'app els omple; vegeu InsertResolver;
//                          "mix": sec / processat 0..100 %, el fa l'app; sense: 100)
//                          o { "on": true, "uid": ..., "type": "fx", "name": "Hall Reverb", "mdl": "HALL", "fxmix": 100, ...claus }
//                   "dly": { "on": false, "ms": 0 },    DELAY: després dels inserts, abans del pre-fader (0..500 ms; la
//                          latència no el compensa: és el retard que es vol)
//                   "mute": false, "fdr": 0, "pan": 0,
//                   "sends": [ { "to": 9, "on": true, "lvl": 0, "tap": "in" | "pre" | "post", "pan": 0 } ],
//                   "mode": "pre" | "post" | "sub" } ],     (només els busos) com hi arriben TOTS els envios: el mode del bus
//                          mana sobre el "tap" de cada envio; "sub" (subgrup): post-fader i post-pan a 0 dB, només ON
//     "outs": [ { "phys": 0, "strip": 9, "tap": "post", "side": "L" } ],  sortides físiques (0 = la 1)
//     "allOrder": [ 3, 9, 1, ... ],                          l'ordre de CANALS -> TOTS (lliure: canals i busos barrejats)
//     "rec": { "src": [ { "strip": 9, "tap": "post" } ] },   el que es grava (recSources; sense: el primer main)
//     "gangs": [ { "name": "GANG 1", "color": "RRGGBB", "on": true, "strips": [ 3, 4 ], "mods": [ "fader" ] } ],
//                                                            GANGS: les tires que es mouen juntes (vegeu GANGS)
//     "safe": { "outs": false, "rec": true,                RECALL SAFE de les seccions globals (les escenes no les toquen)
//               "mods": [ "mute" ] },                        i dels mòduls de totes les tires
//     "scenes": { ... } }                                    les escenes del xou (Scenes.h): a part (show(); no és a snapshot())
//
// "safe" a una tira: RECALL SAFE (les escenes no la toquen): true, sencera; o uns mòduls ([ "eq", "mute" ]; vegeu
// modsOf). No és a la signatura i les escenes no el canvien.
//
// "color": el color que tria l'usuari (RRGGBB); un número (les escenes d'abans) o "": cap. "colorStrong": FORT (el
// tenyit es veu més; per defecte, no).
//
// El monitor no és del xou: cada control té el seu (els seus SOLO i els seus valors) i el motor fa un monitor per a cada
// control. Aquest model en guarda un (el del control que el fa servir): els solos (soloed()) i els valors (monitor():
//   { "src": 0, "lvl": 0, "dim": false, "dimDb": -20, "mono": false, "excl": false, "chTap": "pre", "busTap": "post",
//     "sofCue": false }
// "src": la font sense solo (0: el primer main; -1: cap), PFL / AFL dels solos; "sofCue" (SOF > CUE): amb el SOF encès,
// el control fa SOLO al bus o la matriu del SOF (el motor no el fa servir). No es desen al xou ni compten com a canvi.
// Les escenes d'abans amb "mon" i sortides amb "strip": -2 (el monitor a la targeta del motor) en perden aquesta part.
//
// Totes les tires són iguals; la mena (canal, bus, matriu, main) només canvia els valors de quan es creen i com es
// mostren. L'ordre sempre va per grups: canals, busos, mains, matrius (dins de cada grup, el que triï l'usuari). La
// pàgina CANALS -> TOTS en pot tenir un altre, lliure ("allOrder"), que només és per mostrar-les. Els envios fan un graf lliure: qualsevol tira a qualsevol altra, mentre no faci un bucle (canSend).
#pragma once
#include <algorithm>
#include <cstdlib>
#include <functional>
#include <cstdio>
#include <map>
#include <random>
#include <string>
#include <vector>
#include "MixerState.h"
#include "../WingSnap.h"
#include "../wingdyn/All.h"
#include "../WingModel.h"                           // Model::optionAt, numberText
#include "../M32Map.h"                              // la llei del fader (els GANGS la mouen en recorregut)
#include "../WingFx.h"
#include "../../fxkit/FxUnit.h"                     // fxkit::find, fillDefaults: els efectes dels inserts (també els circuits de fxkit)

namespace mixer {

// L'app hi dona el processador de cada insert (un plugin obert); nullptr: buit. slot: la posició a "ins", o
// kGateSlot / kDynSlot per al plugin dels llocs GATE i COMP
using InsertResolver = std::function<std::shared_ptr<InsertProcessor> (int stripId, int slot, const wing::JValue& ins)>;

// Un plugin (VST3 / AU) al lloc GATE o COMP, en lloc d'un model de dinàmica: "mdl": "PLUGIN" i "plugin": { "uid",
// "type": "plugin", "name", "desc", "state"... } (els camps d'un insert de plugin)
inline constexpr const char* kPluginModel = "PLUGIN";
inline constexpr int kGateSlot = -1, kDynSlot = -2;

// Un model de dinàmica: de la WING (wingdyn/) o un circuit de Console Lab
inline const wing::DynModel* findDyn (const std::string& code)
{
    if (const wing::DynModel* m = wing::findDynModel (code)) return m;
    if (const wing::DynModel* m = wing::findCircuit (code)) return m;
    return fxkit::dyn::findCircuit (code);                        // (els circuits de fxkit: SPLTD-C)
}

class Model
{
public:
    using JValue = wing::JValue;

    Model() { newScene(); }

    // ---- Escena -------------------------------------------------------------------------------------------
    // Una escena nova: el main (estèreo, a les sortides 1-2) i "channels" canals mono (entrades 1..n) al main
    void newScene (int channels = 8)
    {
        root = JValue();
        scenes = JValue(); scenes.type = JValue::Object;
        root.make ("type")->setString ("consolelab.mixer");
        root.make ("version")->setNumber (1);
        root.make ("nextId")->setNumber (1);
        arr (root, "strips");
        arr (root, "outs");
        addStrip (Kind::Main, true);
        for (int k = 0; k < channels; ++k) addStrip (Kind::Channel, false);
        groupOrder();
        ensureMon();
        solos.clear(); ++soloVer; ++showVer;
        changed();
    }
    bool load (const std::string& text, std::string* err = nullptr)
    {
        JValue v;
        wing::Parser p (text);
        if (! p.parse (v) || ! v.isObject()) { if (err) *err = "no és un JSON"; return false; }
        const JValue* t = v.child ("type");
        if (t == nullptr || t->str() != "consolelab.mixer") { if (err) *err = "no és una escena del Console Lab Mixer"; return false; }
        root = std::move (v);
        // les escenes, a part (el desfer no les guarda)
        scenes = JValue(); scenes.type = JValue::Object;
        for (auto it = root.members.begin(); it != root.members.end(); ++it)
            if (it->first == "scenes") { if (it->second.isObject()) scenes = std::move (it->second); root.members.erase (it); break; }
        if (root.child ("strips") == nullptr) arr (root, "strips");
        if (root.child ("outs") == nullptr) arr (root, "outs");
        int top = 0;
        for (const auto& s : strips()->items) top = std::max (top, (int) num (&s, "id", 0));
        if (root.child ("nextId") == nullptr || root.child ("nextId")->number() <= top) root.make ("nextId")->setNumber (top + 1);
        groupOrder();
        // (les d'abans: el monitor era del xou, i podia sortir per la targeta del motor)
        eraseKey (root, "mon");
        eraseIf (*root.child ("outs"), [] (const JValue& o) { return (int) num (&o, "strip", -1) == kMonitorId; });
        ensureMon();
        busModes();
        for (auto& x : strips()->items) if (JValue* e = x.child ("eq")) migrateEq (*e);
        solos.clear(); ++soloVer; ++showVer;
        changed();
        return true;
    }

    // ---- L'EQ (la Pro-Q 3: ProEq.h) ------------------------------------------------------------------------
    int eqBandCount (int id) const { const JValue* v = node (strip (id), "eq/bands"); return v ? (int) v->items.size() : 0; }
    // Una banda nova al final (torna la posició; -1: ja n'hi ha 24, o la tira no hi és)
    int addEqBand (int id, int shape, double f, double g, double q, int slope = 12)
    {
        JValue* e = node (strip (id), "eq");
        if (e == nullptr) return -1;
        JValue* v = e->child ("bands");
        if (v == nullptr || v->type != JValue::Array) v = &arr (*e, "bands");
        if ((int) v->items.size() >= pq::kMaxBands) return -1;
        v->items.push_back (eqBand (shape, f, g, q, slope));
        changed();
        return (int) v->items.size() - 1;
    }
    bool removeEqBand (int id, int k)
    {
        JValue* v = node (strip (id), "eq/bands");
        if (v == nullptr || k < 0 || k >= (int) v->items.size()) return false;
        v->items.erase (v->items.begin() + k);
        changed();
        return true;
    }
    static JValue eqBand (int shape, double f, double g, double q, int slope)
    {
        JValue b; b.type = JValue::Object;
        b.make ("on")->setBool (true);
        b.make ("shape")->setString (pq::shapeKey (shape));
        b.make ("f")->setNumber (std::clamp (f, pq::kMinF, pq::kMaxF));
        b.make ("g")->setNumber (std::clamp (g, -pq::kMaxG, pq::kMaxG));
        b.make ("q")->setNumber (std::clamp (q, pq::kMinQ, pq::kMaxQ));
        b.make ("slope")->setNumber (slope);
        dynKeys (b);
        return b;
    }
    // Les claus de la dinàmica d'una banda (les que hi falten): apagada, rang 0, llindar Auto
    static void dynKeys (JValue& b)
    {
        if (b.child ("dyn") == nullptr) b.make ("dyn")->setBool (false);
        if (b.child ("range") == nullptr) b.make ("range")->setNumber (0);
        if (b.child ("auto") == nullptr) b.make ("auto")->setBool (true);
        if (b.child ("thr") == nullptr) b.make ("thr")->setNumber (-30);
    }
    // Les bandes d'abans (l'EQ de la WING: "type" LCUT, LSHV, PEQ, VEQ, HSHV, HCUT; Q de RBJ) -> la Pro-Q, amb el mateix
    // so: la campana amb Q·√2, les prestatgeries amb la Q que fa la mateixa forma, els talls de 12 dB/oct amb Q 1. Les
    // bandes planes (0 dB) no hi passen (la Pro-Q comença sense bandes). A totes, les claus de la dinàmica que hi faltin.
    static void migrateEq (JValue& eq)
    {
        JValue* v = eq.child ("bands");
        if (v == nullptr || v->type != JValue::Array) return;
        JValue out; out.type = JValue::Array;
        bool old = false;
        for (const auto& b : v->items)
        {
            if (b.child ("type") == nullptr) { out.items.push_back (b); continue; }
            old = true;
            const std::string t = text (&b, "type");
            const double f = num (&b, "f", 1000), g = num (&b, "g", 0), q = num (&b, "q", 1);
            if (t == "LCUT") { out.items.push_back (eqBand (pq::LowCut, f, 0, 1, 12)); continue; }
            if (t == "HCUT") { out.items.push_back (eqBand (pq::HighCut, f, 0, 1, 12)); continue; }
            if (std::abs (g) < 0.01) continue;
            if (t == "LSHV" || t == "HSHV")
                out.items.push_back (eqBand (t == "LSHV" ? pq::LowShelf : pq::HighShelf, f, g, pq::detail::qForShelf (std::clamp (q, 0.3, 1.5)), 12));
            else if (t == "VEQ") out.items.push_back (eqBand (pq::Bell, f, g, std::max (q, 0.05) * 1.41421356 * (0.4 + 0.6 * std::min (std::abs (g), 15.0) / 15.0), 12));
            else out.items.push_back (eqBand (pq::Bell, f, g, std::max (q, 0.05) * 1.41421356, 12));
        }
        if (old) *v = out;
        for (auto& b : v->items) if (b.type == JValue::Object) dynKeys (b);
    }
    std::string save() const
    {
        std::string out;
        if (scenes.members.empty()) wing::serializePretty (root, out, "\n", 2, 0);
        else { JValue all = root; *all.make ("scenes") = scenes; wing::serializePretty (all, out, "\n", 2, 0); }
        return out + "\n";
    }
    // Desfer / refer: el xou sencer en JSON compacte (menys les escenes), i tornar-hi (els solos es queden, si la tira
    // encara hi és; les escenes, les d'ara)
    std::string snapshot() const { std::string out; wing::serialize (root, out); return out; }
    bool restore (const std::string& text)
    {
        const auto keep = solos;
        JValue sc = scenes;
        if (! load (text)) return false;
        scenes = std::move (sc);
        for (int id : keep) if (strip (id) != nullptr) solos.push_back (id);
        ++soloVer;
        return true;
    }
    uint64_t version() const { return ver; }                 // puja a cada canvi de l'escena
    uint64_t stateVersion() const { return ver + soloVer + monVer; }  // també amb el monitor (cal un pla nou)
    uint64_t soloVersion() const { return soloVer; }         // només els solos
    uint64_t monitorVersion() const { return monVer; }       // només els valors del monitor (monitor())
    uint64_t showVersion() const { return showVer; }         // només les escenes (show(); touchShow)

    // ---- La rèplica (Sync.h): el motor i cada control (la interfície) tenen el seu Model, i es passen els canvis -----
    // L'arbre del xou (sense les escenes) per escriure-hi el que arriba de l'altre costat; després, remoteChanged.
    JValue& tree() { return root; }
    // Hi ha arribat un canvi de l'altre costat (de l'arrel i, si show, de les escenes)
    void remoteChanged (bool show) { changed(); if (show) ++showVer; }
    // Els solos que diu l'altre costat (les tires que no hi són, fora)
    void setSoloed (const std::vector<int>& ids)
    {
        std::vector<int> v;
        for (int id : ids) if (strip (id) != nullptr && std::find (v.begin(), v.end(), id) == v.end()) v.push_back (id);
        if (v != solos) { solos = std::move (v); ++soloVer; }
    }

    // ---- Tires --------------------------------------------------------------------------------------------
    // L'ordre dels grups: canals, busos, mains, matrius
    static int groupOf (Kind k) { return k == Kind::Channel ? 0 : k == Kind::Bus ? 1 : k == Kind::Main ? 2 : 3; }
    // On comença i on acaba (l'últim + 1) el grup d'aquesta mena
    std::pair<int, int> groupRange (Kind k) const
    {
        const auto& list = strips()->items;
        int a = 0;
        while (a < (int) list.size() && groupOf (kindOf (text (&list[(size_t) a], "kind"))) < groupOf (k)) ++a;
        int b = a;
        while (b < (int) list.size() && groupOf (kindOf (text (&list[(size_t) b], "kind"))) == groupOf (k)) ++b;
        return { a, b };
    }
    // Crea una tira (a la posició "at" dins del seu grup, o al final del grup) i en torna l'id
    int addStrip (Kind k, bool stereo, int at = -1)
    {
        const int id = (int) root.child ("nextId")->number (1);
        root.make ("nextId")->setNumber (id + 1);
        JValue s; s.type = JValue::Object;
        s.make ("id")->setNumber (id);
        s.make ("kind")->setString (kindKey (k));
        int n = 1;
        for (const auto& x : strips()->items) if (text (&x, "kind") == kindKey (k)) ++n;
        static const char* prefix[] = { "CH", "BUS", "MTX", "MAIN" };
        s.make ("name")->setString (std::string (prefix[(int) k]) + " " + std::to_string (n));
        s.make ("color")->setString ("");                        // (cap: el tria l'usuari)
        s.make ("stereo")->setBool (stereo);
        // entrada: els canals, la primera entrada física que no fa servir cap altre canal
        int inL = -1, inR = -1;
        if (k == Kind::Channel)
        {
            std::vector<bool> used (512, false);
            for (const auto& x : strips()->items)
                for (const char* side : { "in/l", "in/r" }) { const int u = (int) num (&x, side, -1); if (u >= 0 && u < 512) used[(size_t) u] = true; }
            int f = 0;
            while (f < 511 && (used[(size_t) f] || (stereo && used[(size_t) f + 1]))) ++f;
            inL = f; inR = stereo ? f + 1 : -1;
        }
        s.make ("in/l")->setNumber (inL);
        s.make ("in/r")->setNumber (inR);
        s.make ("trim")->setNumber (0);
        s.make ("inv")->setBool (false);
        s.make ("lc/on")->setBool (false); s.make ("lc/f")->setNumber (80);
        s.make ("hc/on")->setBool (false); s.make ("hc/f")->setNumber (18000);
        s.make ("gate");
        s.make ("eq/on")->setBool (true);
        arr (*s.child ("eq"), "bands");                  // (buida, com la Pro-Q: les bandes es posen al gràfic)
        s.make ("dyn");
        arr (s, "ins");
        s.make ("dly/on")->setBool (false); s.make ("dly/ms")->setNumber (0);
        if (k == Kind::Bus) s.make ("mode")->setString ("post");
        s.make ("mute")->setBool (false);
        s.make ("fdr")->setNumber (0);
        s.make ("pan")->setNumber (0);
        arr (s, "sends");
        auto& list = strips()->items;
        const auto [ga, gb] = groupRange (k);
        list.insert (list.begin() + (at < 0 ? gb : std::clamp (at, ga, gb)), s);
        JValue* sj = strip (id);
        slotModel (*sj->child ("gate"), "GATE");
        slotModel (*sj->child ("dyn"), "COMP");
        // canals i busos: al primer main; el main, a les sortides 1-2 si són lliures
        if (k == Kind::Channel || k == Kind::Bus)
            for (const auto& x : strips()->items)
                if (text (&x, "kind") == "main") { addSend (id, (int) num (&x, "id", 0), 0.0f, TapPost); break; }
        if (k == Kind::Main && findOut (0) == nullptr && findOut (1) == nullptr) { setOut (0, id, TapPost, 0); setOut (1, id, TapPost, 1); }
        changed();
        return id;
    }
    // Un bus amb aquest mode ("pre", "post" o "sub": com hi arriben els envios; vegeu busMode)
    int addBus (const std::string& mode, bool stereo = true)
    {
        const int id = addStrip (Kind::Bus, stereo);
        setText (id, "mode", mode == "pre" || mode == "sub" ? mode : std::string ("post"));
        return id;
    }
    bool removeStrip (int id)
    {
        auto& list = strips()->items;
        const auto it = std::find_if (list.begin(), list.end(), [&] (const JValue& x) { return (int) num (&x, "id", 0) == id; });
        if (it == list.end()) return false;
        list.erase (it);
        for (auto& x : list) if (JValue* sn = x.child ("sends")) eraseIf (*sn, [&] (const JValue& s) { return (int) num (&s, "to", -1) == id; });
        eraseIf (*root.child ("outs"), [&] (const JValue& o) { return (int) num (&o, "strip", -1) == id; });
        solos.erase (std::remove (solos.begin(), solos.end(), id), solos.end());
        for (int g = 0; g < gangCount(); ++g)
            if (JValue* a = gangAt (g)->child ("strips")) eraseIf (*a, [&] (const JValue& e) { return (int) e.number (-1) == id; });
        changed();
        return true;
    }
    bool moveStrip (int id, int pos)
    {
        auto& list = strips()->items;
        const int from = indexOf (id);
        if (from < 0) return false;
        const auto [ga, gb] = groupRange (kind (id));
        pos = std::clamp (pos, ga, gb - 1);                                   // (dins del seu grup)
        if (pos == from) return false;
        JValue s = list[(size_t) from];
        list.erase (list.begin() + from);
        list.insert (list.begin() + pos, s);
        changed();
        return true;
    }
    std::vector<int> stripIds() const
    {
        std::vector<int> ids;
        for (const auto& x : strips()->items) ids.push_back ((int) num (&x, "id", 0));
        return ids;
    }
    int indexOf (int id) const
    {
        const auto& list = strips()->items;
        for (size_t k = 0; k < list.size(); ++k) if ((int) num (&list[k], "id", 0) == id) return (int) k;
        return -1;
    }
    JValue* strip (int id) { const int k = indexOf (id); return k < 0 ? nullptr : &strips()->items[(size_t) k]; }
    const JValue* strip (int id) const { const int k = indexOf (id); return k < 0 ? nullptr : &strips()->items[(size_t) k]; }
    Kind kind (int id) const { return kindOf (getText (id, "kind")); }
    bool stereo (int id) const { return getFlag (id, "stereo"); }
    std::string name (int id) const { return getText (id, "name"); }
    // Mono <-> estèreo: un canal agafa (o deixa) l'entrada del costat
    void setStereo (int id, bool st)
    {
        JValue* s = strip (id);
        if (s == nullptr || getFlag (id, "stereo") == st) return;
        s->make ("stereo")->setBool (st);
        const int l = (int) num (s, "in/l", -1);
        s->make ("in/r")->setNumber (st && l >= 0 ? l + 1 : -1);
        changed();
    }

    // ---- Gravar: les fonts (tira i presa; "rec": { "src": [ { "strip": 1, "tap": "post" } ] }). Una escena sense:
    // el primer main, post-fader. No toca el so (el motor les rep a part: Engine::setRecord). -------------------
    struct RecSource { int strip = 0; int tap = TapPost; };
    std::vector<RecSource> recSources() const
    {
        std::vector<RecSource> v;
        const JValue* src = node (&root, "rec/src");
        if (src == nullptr || src->type != JValue::Array)
        {
            for (int id : stripIds()) if (kind (id) == Kind::Main) { v.push_back ({ id, TapPost }); break; }
            return v;
        }
        for (const auto& e : src->items)
        {
            const int id = (int) num (&e, "strip", -1);
            if (strip (id) != nullptr) v.push_back ({ id, tapOf (text (&e, "tap")) });
        }
        return v;
    }
    void setRecSources (const std::vector<RecSource>& v)
    {
        JValue* r = root.child ("rec");
        if (r == nullptr || r->type != JValue::Object) { r = root.make ("rec"); r->type = JValue::Object; r->members.clear(); }
        JValue& a = arr (*r, "src");
        a.items.clear();
        for (const auto& x : v)
        {
            JValue e; e.type = JValue::Object;
            e.make ("strip")->setNumber (x.strip); e.make ("tap")->setString (tapKey (x.tap));
            a.items.push_back (e);
        }
        changed();
    }

    // ---- L'ordre de CANALS -> TOTS: lliure (canals, busos, mains i matrius barrejats) ----------------------
    // És a part de l'ordre del model (que va sempre per grups) i només és per mostrar-les. Si no n'hi ha cap, és el del
    // model. Les tires que no hi són (noves) van després de l'última de la seva mena.
    bool hasAllOrder() const { const JValue* v = root.child ("allOrder"); return v != nullptr && v->type == JValue::Array && ! v->items.empty(); }
    std::vector<int> allOrder() const
    {
        const auto ids = stripIds();
        if (! hasAllOrder()) return ids;
        std::vector<int> out;
        for (const auto& e : root.child ("allOrder")->items)
        {
            const int id = (int) e.number (-1);
            if (indexOf (id) >= 0 && std::find (out.begin(), out.end(), id) == out.end()) out.push_back (id);
        }
        for (int id : ids)
        {
            if (std::find (out.begin(), out.end(), id) != out.end()) continue;
            int at = -1;
            for (int i = 0; i < (int) out.size(); ++i) if (kind (out[(size_t) i]) == kind (id)) at = i;
            out.insert (at < 0 ? out.end() : out.begin() + at + 1, id);
        }
        return out;
    }
    // Mou una tira a la posició pos de l'ordre de TOTS (el crea, si no n'hi havia)
    bool moveInAll (int id, int pos)
    {
        auto o = allOrder();
        const auto it = std::find (o.begin(), o.end(), id);
        if (it == o.end()) return false;
        const int from = (int) (it - o.begin());
        pos = std::clamp (pos, 0, (int) o.size() - 1);
        if (pos == from && hasAllOrder()) return false;
        o.erase (it);
        o.insert (o.begin() + pos, id);
        JValue& a = arr (root, "allOrder");
        a.items.clear();
        for (int x : o) { JValue n; n.setNumber (x); a.items.push_back (n); }
        changed();
        return true;
    }
    // TOTS torna a anar per grups (l'ordre del model)
    void clearAllOrder() { if (hasAllOrder()) { arr (root, "allOrder").items.clear(); changed(); } }

    // ---- Color d'una tira (RRGGBB; "": cap) -----------------------------------------------------------------
    std::string colour (int id) const
    {
        const JValue* v = node (strip (id), "color");
        return v != nullptr && v->type == JValue::String && v->str().size() == 6 ? v->str() : std::string();
    }
    void setColour (int id, const std::string& rrggbb) { setText (id, "color", rrggbb); }
    bool colourStrong (int id) const { return getFlag (id, "colorStrong"); }
    void setColourStrong (int id, bool on) { setFlag (id, "colorStrong", on); }

    // ---- Busos: com hi arriben els envios (PRE, POST o SUBGRUP) -----------------------------------------
    // TapPre, TapPost o -1 = subgrup
    static constexpr int kSub = -1;
    int busMode (int id) const
    {
        const std::string m = getText (id, "mode");
        return m == "pre" ? TapPre : m == "sub" ? kSub : TapPost;
    }

    // ---- Valors d'una tira (camí: "fdr", "gate/thr", "eq/bands/2/g", "sends/0/lvl") ----------------------
    // (id = kMonitorId: els valors del monitor, "lvl", "dim", "src"...: no són del xou)
    bool has (int id, const std::string& path) const { return node (obj (id), path) != nullptr; }
    double getNum (int id, const std::string& path, double def = 0.0) const { return num (obj (id), path, def); }
    bool getFlag (int id, const std::string& path) const { const JValue* v = node (obj (id), path); return v && v->boolean(); }
    std::string getText (int id, const std::string& path) const { return text (obj (id), path); }
    // (si la tira és d'un GANG encès que lliga aquest valor, el moviment es fa també a les altres: vegeu GANGS)
    void setNum (int id, const std::string& path, double v)
    {
        JValue* j = make (obj (id), path);
        if (j == nullptr) return;
        const bool had = j->type == JValue::Number;
        const double old = j->number (v);
        j->setNumber (v);
        forGang (id, path, [&] (int m, const std::string& p)
        {
            JValue* t = make (strip (m), p);
            if (t == nullptr) return;
            const Law l = had ? lawOf (m, p) : Law {};
            t->setNumber (l.kind == Law::Same || t->type != JValue::Number ? v : l.move (t->number(), old, v));
        });
        touch (id);
    }
    void setFlag (int id, const std::string& path, bool b)
    {
        JValue* j = make (obj (id), path);
        if (j == nullptr) return;
        j->setBool (b);
        forGang (id, path, [&] (int m, const std::string& p) { if (JValue* t = make (strip (m), p)) t->setBool (b); });
        touch (id);
    }
    void setText (int id, const std::string& path, const std::string& s)
    {
        JValue* j = make (obj (id), path);
        if (j == nullptr) return;
        j->setString (s);
        forGang (id, path, [&] (int m, const std::string& p) { if (JValue* t = make (strip (m), p)) t->setString (s); });
        touch (id);
    }
    // Només a aquesta tira (encara que sigui d'un gang)
    void setFlagAlone (int id, const std::string& path, bool b) { if (JValue* j = make (obj (id), path)) { j->setBool (b); touch (id); } }
    void setNumAlone (int id, const std::string& path, double v) { if (JValue* j = make (obj (id), path)) { j->setNumber (v); touch (id); } }
    void setTextAlone (int id, const std::string& path, const std::string& v) { if (JValue* j = make (obj (id), path)) { j->setString (v); touch (id); } }

    // ---- GANGS: tires que es mouen juntes ------------------------------------------------------------------
    // "gangs": [ { "name": "GANG 1", "color": "RRGGBB", "on": true, "strips": [ 3, 4 ], "mods": [ "fader", "mute" ] } ]
    // Quan es toca un valor d'una tira d'un gang encès (setNum, setFlag, setText; setDynModel) i el valor és d'un dels
    // mòduls del gang (modOfPath), el mateix moviment es fa a les altres tires del gang:
    //   - els valors continus, en relatiu (lawOf): el fader i el nivell dels envios, en recorregut de fader; les
    //     freqüències i la Q, en proporció; la resta (dB, pan, ms, %), sumant-hi la diferència. Sempre dins del rang
    //     del valor (el que passa del límit s'hi queda: com en una taula, la diferència es perd)
    //   - els botons, les opcions i els números que no són continus (el pendent d'una banda...): el mateix valor
    //   - només on l'altra tira en té un d'igual (gangPath): la mateixa banda de l'EQ, l'envio al mateix destí, el
    //     mateix model de GATE / COMP, el mateix efecte o plugin a la mateixa posició d'insert
    // Una tira és, com a molt, d'un gang. El nom i el color (ModName) no es lliguen. Les escenes no toquen els gangs
    // (són del xou, com l'ordre de TOTS) i el que mouen es crida com sempre (cada tira, el seu valor).
    int gangCount() const { const JValue* g = root.child ("gangs"); return g != nullptr && g->type == JValue::Array ? (int) g->items.size() : 0; }
    std::string gangName (int g) const { return text (gangAt (g), "name"); }
    std::string gangColour (int g) const { return text (gangAt (g), "color"); }
    bool gangOn (int g) const { const JValue* v = node (gangAt (g), "on"); return v == nullptr || v->boolean(); }
    unsigned gangMods (int g) const { return modsOf (node (gangAt (g), "mods")) & kGangMods; }
    // Les tires del gang (les que hi són, en l'ordre del model)
    std::vector<int> gangStrips (int g) const
    {
        std::vector<int> out;
        const JValue* a = node (gangAt (g), "strips");
        if (a == nullptr) return out;
        for (int id : stripIds())
            for (const auto& e : a->items) if ((int) e.number (-1) == id) { out.push_back (id); break; }
        return out;
    }
    // El gang d'una tira (-1: cap)
    int gangOf (int id) const
    {
        if (strip (id) == nullptr) return -1;
        for (int g = 0; g < gangCount(); ++g)
            if (const JValue* a = gangAt (g)->child ("strips"))
                for (const auto& e : a->items) if ((int) e.number (-1) == id) return g;
        return -1;
    }
    // Un gang nou, al final (torna la posició)
    int addGang (const std::string& name, const std::string& rrggbb, unsigned mods = ModFader | ModMute)
    {
        JValue* a = root.child ("gangs");
        if (a == nullptr || a->type != JValue::Array) a = &arr (root, "gangs");
        JValue g; g.type = JValue::Object;
        g.make ("name")->setString (name);
        g.make ("color")->setString (rrggbb);
        g.make ("on")->setBool (true);
        arr (g, "strips");
        *g.make ("mods") = modsJson (mods & kGangMods);
        a->items.push_back (g);
        changed();
        return (int) a->items.size() - 1;
    }
    void removeGang (int g)
    {
        JValue* a = root.child ("gangs");
        if (gangAt (g) == nullptr) return;
        a->items.erase (a->items.begin() + g);
        changed();
    }
    void setGangName (int g, const std::string& n) { if (JValue* v = gangAt (g); v != nullptr && gangName (g) != n) { v->make ("name")->setString (n); changed(); } }
    void setGangColour (int g, const std::string& c) { if (JValue* v = gangAt (g); v != nullptr && gangColour (g) != c) { v->make ("color")->setString (c); changed(); } }
    void setGangOn (int g, bool on) { if (JValue* v = gangAt (g); v != nullptr && gangOn (g) != on) { v->make ("on")->setBool (on); changed(); } }
    void setGangMods (int g, unsigned m) { if (JValue* v = gangAt (g); v != nullptr && gangMods (g) != (m & kGangMods)) { *v->make ("mods") = modsJson (m & kGangMods); changed(); } }
    // Les tires del gang (les que eren d'un altre gang en surten)
    void setGangStrips (int g, const std::vector<int>& ids)
    {
        JValue* v = gangAt (g);
        if (v == nullptr) return;
        for (int o = 0; o < gangCount(); ++o)
            if (o != g)
                if (JValue* s = gangAt (o)->child ("strips"))
                    eraseIf (*s, [&] (const JValue& e) { return std::find (ids.begin(), ids.end(), (int) e.number (-1)) != ids.end(); });
        JValue& a = arr (*v, "strips");
        for (int id : ids) if (strip (id) != nullptr) { JValue n; n.setNumber (id); a.items.push_back (n); }
        changed();
    }
    // De quin mòdul és un valor d'una tira (0: de cap que es lligui: l'entrada física, el nom, el SAFE...)
    static unsigned modOfPath (const std::string& path)
    {
        const std::string h = path.substr (0, path.find ('/'));
        if (h == "trim" || h == "inv" || h == "lc" || h == "hc") return ModInput;
        if (h == "gate") return ModGate;
        if (h == "eq")   return ModEq;
        if (h == "dyn")  return ModDyn;
        if (h == "ins")  return ModInserts;
        if (h == "dly")  return ModDelay;
        if (h == "sends" || h == "mode") return ModSends;
        if (h == "fdr")  return ModFader;
        if (h == "pan")  return ModPan;
        if (h == "mute") return ModMute;
        return 0;
    }
    // El mateix valor a l'altra tira del gang (dst): el camí, o "" si no en té un d'igual
    std::string gangPath (int src, int dst, const std::string& path) const
    {
        const JValue* a = strip (src);
        const JValue* b = strip (dst);
        if (a == nullptr || b == nullptr) return {};
        std::vector<std::string> seg;
        for (size_t p = 0;;) { const size_t q = path.find ('/', p); seg.push_back (path.substr (p, q - p)); if (q == std::string::npos) break; p = q + 1; }
        const std::string& h = seg[0];
        auto rest = [&] (size_t from) { std::string r; for (size_t k = from; k < seg.size(); ++k) r += "/" + seg[k]; return r; };
        if (h == "sends")
        {
            if (seg.size() < 3) return {};
            const int k = sendIndex (dst, (int) num (a, "sends/" + seg[1] + "/to", -1));
            return k < 0 ? std::string() : "sends/" + std::to_string (k) + rest (2);
        }
        if (h == "mode") return kind (dst) == Kind::Bus ? path : std::string();
        if (h == "eq")
        {
            if (seg.size() >= 3 && seg[1] == "bands") return node (b, "eq/bands/" + seg[2]) != nullptr ? path : std::string();
            return node (b, "eq") != nullptr ? path : std::string();
        }
        if (h == "gate" || h == "dyn")
        {
            if (seg.size() < 2 || node (b, h) == nullptr || seg[1] == "mdl") return {};
            if (seg[1] == "on") return path;
            const std::string m = text (a, h + "/mdl");
            return m != kPluginModel && m == text (b, h + "/mdl") ? path : std::string();
        }
        if (h == "ins")
        {
            if (seg.size() < 3 || seg[2] == "uid") return {};
            const std::string p = "ins/" + seg[1];
            if (node (b, p) == nullptr) return {};
            for (const char* k : { "type", "mdl", "name" }) if (text (a, p + "/" + k) != text (b, p + "/" + k)) return {};
            return path;
        }
        return modOfPath (path) != 0 ? path : std::string();
    }
    // Com es mou un valor en relatiu (Same: el mateix valor)
    struct Law
    {
        enum Kind { Same, Add, Ratio, Fader } kind = Same;
        double lo = -1e300, hi = 1e300;
        double move (double cur, double old, double v) const
        {
            if (kind == Fader)
            {
                const double pos = std::clamp ((double) m32::map::dbToFader ((float) cur) + m32::map::dbToFader ((float) v) - m32::map::dbToFader ((float) old), 0.0, 1.0);
                return pos <= 0.0005 ? -144.0 : (double) m32::map::faderToDb ((float) pos);
            }
            if (kind == Ratio && old > 0 && cur > 0 && v > 0) return std::clamp (cur * v / old, lo, hi);
            if (kind == Add) return std::clamp (cur + v - old, lo, hi);
            return v;
        }
    };
    Law lawOf (int id, const std::string& path) const
    {
        const size_t sl = path.rfind ('/');
        const std::string k = sl == std::string::npos ? path : path.substr (sl + 1);
        const std::string h = path.substr (0, path.find ('/'));
        auto add = [] (double lo, double hi) { return Law { Law::Add, lo, hi }; };
        auto ratio = [] (double lo, double hi) { return Law { Law::Ratio, lo, hi }; };
        if (path == "fdr" || (h == "sends" && k == "lvl")) return Law { Law::Fader };
        if (path == "pan" || (h == "sends" && k == "pan")) return add (-100, 100);
        if (path == "trim")   return add (-24, 24);
        if (path == "lc/f")   return ratio (20, 1000);
        if (path == "hc/f")   return ratio (1000, 20000);
        if (path == "dly/ms") return add (0, kMaxDelayMs);
        if (h == "eq")
        {
            if (k == "f")     return ratio (pq::kMinF, pq::kMaxF);
            if (k == "q")     return ratio (pq::kMinQ, pq::kMaxQ);
            if (k == "g")     return add (-pq::kMaxG, pq::kMaxG);
            if (k == "range") return add (-pq::kMaxRange, pq::kMaxRange);
            if (k == "thr")   return add (pq::kMinThr, 0);
            return {};
        }
        if (h == "gate" || h == "dyn")
            if (const wing::DynModel* m = findDyn (getText (id, h + "/mdl")))
                for (const auto& p : m->params)
                    if (p.key == k && ! p.isBool && p.opts == nullptr && p.specials == nullptr)
                        return p.log && p.lo > 0 ? ratio (p.lo, p.hi) : add (p.lo, p.hi);
        if (h == "ins")
        {
            if (k == "mix" || k == "fxmix") return add (0, 100);
            if (const fxkit::Info* i = fxkit::find (getText (id, path.substr (0, sl) + "/mdl")))
                for (const auto& p : i->params)
                    if (p.key == k && p.type == fxkit::Param::Number)
                        return p.log && p.lo > 0 ? ratio (p.lo, p.hi) : add (p.lo, p.hi);
        }
        return {};
    }

    // ---- SOLO (no és de l'escena) -------------------------------------------------------------------------
    bool solo (int id) const { return std::find (solos.begin(), solos.end(), id) != solos.end(); }
    bool anySolo() const { return ! solos.empty(); }
    const std::vector<int>& soloed() const { return solos; }
    // Amb "EXCLUSIU" (mon/excl), encendre'n un apaga els altres
    void setSolo (int id, bool on)
    {
        if (strip (id) == nullptr || solo (id) == on) return;
        if (on) { if (getFlag (kMonitorId, "excl")) solos.clear(); solos.push_back (id); }
        else solos.erase (std::remove (solos.begin(), solos.end(), id), solos.end());
        ++soloVer;
    }
    void clearSolo() { if (! solos.empty()) { solos.clear(); ++soloVer; } }
    // La presa d'un solo: els canals, chTap del monitor (PFL per defecte); busos, matrius i mains, busTap (AFL)
    int soloTap (int id) const { return soloTapOf (id, mon); }
    int soloTapOf (int id, const JValue& m) const
    {
        const bool ch = kind (id) == Kind::Channel;
        const std::string t = text (&m, ch ? "chTap" : "busTap");
        return t.empty() ? (ch ? TapPre : TapPost) : tapOf (t) == TapPost ? TapPost : TapPre;
    }

    // ---- El monitor d'un control (no és del xou) ------------------------------------------------------------
    // Els valors (vegeu la capçalera). setMonitor: uns d'un altre lloc (la configuració del control), amb els que hi faltin
    const JValue& monitor() const { return mon; }
    void setMonitor (const JValue& v)
    {
        mon = v;
        if (! mon.isObject()) { mon = JValue(); mon.type = JValue::Object; }
        ensureMon();
        ++monVer;
    }
    // La font sense solo d'uns valors: la tira (-1: cap). "src" 0, o una tira que no hi és: el primer main
    int monitorSource (const JValue& m) const
    {
        const int s = (int) num (&m, "src", 0);
        if (s < 0) return -1;
        if (s > 0 && strip (s) != nullptr) return s;
        for (const auto& x : strips()->items) if (text (&x, "kind") == "main") return (int) num (&x, "id", -1);
        return -1;
    }
    // Un monitor amb aquests solos i aquests valors (els d'un control: el motor en fa un per a cadascun), amb les tires
    // d'ara (les que no hi són, fora). Els solos o, si no n'hi ha cap, la font (post)
    MonCfg monitorCfg (const std::vector<int>& ids, const JValue& m) const
    {
        MonCfg c;
        for (int id : ids) if (strip (id) != nullptr) c.src.push_back ({ id, soloTapOf (id, m) });
        if (c.src.empty()) if (const int s = monitorSource (m); s > 0) c.src.push_back ({ s, TapPost });
        c.lvl = (float) num (&m, "lvl", 0);
        c.dim = flag (&m, "dim");
        c.dimDb = (float) num (&m, "dimDb", -20);
        c.mono = flag (&m, "mono");
        return c;
    }
    MonCfg monitorCfg() const { return monitorCfg (solos, mon); }       // (el d'aquest model)

    // GATE o COMP (slot "gate" / "dyn"): un model nou, amb els seus valors per defecte (es queda l'ON)
    // Posa un plugin al lloc "gate" o "dyn" (fields: els camps d'un insert de plugin); es queda l'ON del lloc
    bool setDynPlugin (int id, const std::string& slot, const std::vector<std::pair<std::string, std::string>>& fields)
    {
        JValue* s = strip (id);
        JValue* v = s != nullptr && (slot == "gate" || slot == "dyn") ? s->child (slot) : nullptr;
        if (v == nullptr) return false;
        const bool on = flag (v, "on");
        *v = JValue();
        v->type = JValue::Object;
        v->make ("mdl")->setString (kPluginModel);
        v->make ("on")->setBool (on);
        JValue* p = v->make ("plugin");
        p->type = JValue::Object;
        for (const auto& [k, t] : fields) p->make (k)->setString (t);
        changed();
        return true;
    }
    static bool isPluginSlot (const JValue* slot) { return slot != nullptr && text (slot, "mdl") == kPluginModel; }
    // Els plugins (VST3 / AU) d'una tira: on és cadascun ("ins/2", "gate/plugin", "dyn/plugin")
    std::vector<std::string> pluginPaths (int id) const
    {
        std::vector<std::string> r;
        const JValue* s = strip (id);
        for (const char* sl : { "gate", "dyn" })
            if (isPluginSlot (node (s, sl)) && node (s, std::string (sl) + "/plugin") != nullptr) r.push_back (std::string (sl) + "/plugin");
        for (int k = 0; k < insertCount (id); ++k)
            if (getText (id, "ins/" + std::to_string (k) + "/type") != "fx") r.push_back ("ins/" + std::to_string (k));
        return r;
    }
    // Un uid nou (per a un plugin copiat: cada un és un altre plugin)
    static std::string freshUid()
    {
        static std::mt19937_64 r { std::random_device {}() };
        char b[40];
        std::snprintf (b, sizeof b, "%016llx%016llx", (unsigned long long) r(), (unsigned long long) r());
        return b;
    }

    // (en un gang que lliga el GATE o la DINÀMICA, també a les altres tires, si no hi tenen un plugin)
    void setDynModel (int id, const std::string& slot, const std::string& code)
    {
        if (findDyn (code) == nullptr || ! dynModelOne (id, slot, code)) return;
        const int g = gangOf (id);
        if (g >= 0 && gangOn (g) && (gangMods (g) & modOfPath (slot)) != 0)
            for (int m : gangStrips (g))
                if (m != id && getText (m, slot + "/mdl") != kPluginModel) dynModelOne (m, slot, code);
        changed();
    }
    bool dynModelOne (int id, const std::string& slot, const std::string& code)
    {
        JValue* s = strip (id);
        JValue* v = s ? s->child (slot) : nullptr;
        if (v == nullptr) return false;
        const bool on = v->child ("on") && v->child ("on")->boolean();
        *v = JValue();
        slotModel (*v, code);
        v->make ("on")->setBool (on);
        return true;
    }

    // ---- Copiar i enganxar una secció d'una tira: "gate", "eq" o "dyn" (el model, l'ON i tots els valors) -------
    static bool isSection (const std::string& key) { return key == "gate" || key == "eq" || key == "dyn"; }
    JValue copySection (int id, const std::string& key) const
    {
        const JValue* v = isSection (key) ? node (strip (id), key) : nullptr;
        return v != nullptr ? *v : JValue();
    }
    // Torna false si no es pot (la tira no hi és, o el que s'enganxa no és una secció d'aquesta mena)
    bool pasteSection (int id, const std::string& key, const JValue& v)
    {
        JValue* s = strip (id);
        if (s == nullptr || ! isSection (key) || v.type != JValue::Object) return false;
        if (key == "eq" && (node (&v, "bands") == nullptr || node (&v, "bands")->type != JValue::Array)) return false;
        const wing::DynModel* dm = key == "eq" ? nullptr : findDyn (text (&v, "mdl"));
        const bool plug = key != "eq" && isPluginSlot (&v);
        if (key != "eq" && dm == nullptr && ! plug) return false;
        JValue* dst = s->make (key);
        *dst = v;
        if (key == "eq") migrateEq (*dst);                             // (un EQ copiat d'una escena d'abans)
        if (dm != nullptr) fillParams (*dst, dm->params);              // (els valors que hi faltin, per defecte)
        if (plug) if (JValue* u = node (dst, "plugin/uid")) u->setString (freshUid());   // (un altre plugin, amb el mateix estat)
        changed();
        return true;
    }

    // ---- Copiar i enganxar una tira sencera, o els mòduls que es triïn -----------------------------------
    // Els mòduls (es poden sumar):
    //   ModInput   ENTRADA: trim, inversió de fase, filtres LC / HC (l'entrada física i mono / estèreo, no)
    //   ModGate, ModEq, ModDyn   les seccions (com pasteSection)
    //   ModInserts els plugins i els efectes, amb els seus paràmetres (l'app hi ha copiat abans l'estat dels plugins).
    //              Substitueixen els de la tira; cada un amb un "uid" nou (newUid), perquè és un altre plugin
    //   ModDelay   el DELAY (ON i temps)
    //   ModSends   els enviaments (els que la tira pot fer: el destí hi és i no fa bucle). Substitueixen els de la tira
    //   ModFader   el fader;  ModPan  el pan;  ModMute  el mute
    //   ModName    nom i color
    enum Module : unsigned { ModInput = 1u, ModGate = 2u, ModEq = 4u, ModDyn = 8u, ModInserts = 16u, ModSends = 32u,
                             ModFader = 64u, ModName = 128u, ModMute = 256u, ModPan = 512u, ModDelay = 1024u, ModAll = 2047u };
    // Els mòduls, en l'ordre de la interfície, i el nom de cada un al JSON
    static constexpr int kModules = 11;
    static constexpr unsigned kGangMods = ModAll & ~ModName;   // els que pot lligar un GANG (el nom i el color, no)
    static constexpr unsigned kModOrder[kModules] = { ModInput, ModGate, ModEq, ModDyn, ModInserts, ModDelay, ModSends, ModFader, ModPan, ModMute, ModName };
    static const char* modKey (unsigned bit)
    {
        static constexpr const char* keys[kModules] = { "input", "gate", "eq", "dyn", "ins", "delay", "sends", "fader", "pan", "mute", "name" };
        for (int k = 0; k < kModules; ++k) if (kModOrder[k] == bit) return keys[k];
        return "";
    }
    // Uns mòduls al JSON: [ "eq", "mute" ]; true: tots; false o res: cap; un número: els d'abans (255 = tots; el FADER
    // d'abans era fader, pan i mute)
    static unsigned modsOf (const JValue* v, unsigned def = 0)
    {
        if (v == nullptr) return def;
        if (v->type == JValue::Bool) return v->boolean() ? ModAll : 0;
        if (v->type == JValue::Number)
        {
            const unsigned n = (unsigned) std::max (0.0, v->number()) & 255u;
            if (n == 255u) return ModAll;                              // (tots: també els que han vingut després)
            return n | ((n & ModFader) ? ModMute | ModPan : 0u);
        }
        if (v->type != JValue::Array) return def;
        unsigned m = 0;
        for (const auto& e : v->items)
            for (unsigned bit : kModOrder) if (e.str() == modKey (bit)) m |= bit;
        return m;
    }
    static JValue modsJson (unsigned m)
    {
        JValue a; a.type = JValue::Array;
        for (unsigned bit : kModOrder) if (m & bit) { JValue n; n.setString (modKey (bit)); a.items.push_back (n); }
        return a;
    }
    JValue copyStrip (int id) const { const JValue* s = strip (id); return s != nullptr ? *s : JValue(); }
    // Torna quants mòduls s'han enganxat (0: cap; la tira no hi és o "src" no és una tira)
    int pasteStrip (int id, const JValue& src, unsigned mods, const std::function<std::string()>& newUid)
    {
        JValue* s = strip (id);
        if (s == nullptr || src.type != JValue::Object) return 0;
        int done = 0;
        auto copyKeys = [&] (std::initializer_list<const char*> keys)
        {
            bool any = false;
            for (const char* k : keys) if (const JValue* v = src.child (k)) { *s->make (k) = *v; any = true; }
            if (any) ++done;
        };
        if (mods & ModInput) copyKeys ({ "trim", "inv", "lc", "hc" });
        if (mods & ModGate)  if (const JValue* v = src.child ("gate")) done += pasteSection (id, "gate", *v) ? 1 : 0;
        if (mods & ModEq)    if (const JValue* v = src.child ("eq"))   done += pasteSection (id, "eq", *v) ? 1 : 0;
        if (mods & ModDyn)   if (const JValue* v = src.child ("dyn"))  done += pasteSection (id, "dyn", *v) ? 1 : 0;
        s = strip (id);
        if (mods & ModInserts)
            if (const JValue* v = src.child ("ins"); v != nullptr && v->type == JValue::Array)
            {
                const JValue list = *v;                        // (src pot ser aquesta mateixa tira)
                JValue& dst = arr (*s, "ins");
                dst.items.clear();
                for (const auto& e : list.items)
                {
                    if (e.type != JValue::Object) continue;
                    JValue n = e;
                    if (n.child ("uid") != nullptr && newUid) n.make ("uid")->setString (newUid());
                    dst.items.push_back (n);
                }
                ++done;
            }
        if (mods & ModSends)
            if (const JValue* v = src.child ("sends"); v != nullptr && v->type == JValue::Array)
            {
                const JValue list = *v;                        // (src pot ser aquesta mateixa tira)
                arr (*s, "sends").items.clear();
                for (const auto& e : list.items)
                {
                    const int to = (int) num (&e, "to", -1);
                    if (! canSend (id, to)) continue;
                    strip (id)->child ("sends")->items.push_back (e);
                }
                ++done;
            }
        if (mods & ModDelay) copyKeys ({ "dly" });
        if (mods & ModFader) copyKeys ({ "fdr" });
        if (mods & ModPan)   copyKeys ({ "pan" });
        if (mods & ModMute)  copyKeys ({ "mute" });
        if (mods & ModName)  copyKeys ({ "name", "color", "colorStrong" });
        if (done > 0) changed();
        return done;
    }

    // ---- Escenes (Scenes.h) ---------------------------------------------------------------------------------
    // Les escenes del xou: a part de l'arrel (no són a snapshot(): desfer no les toca). touchShow(): han canviat (es
    // desaran), sense ser un canvi de la taula.
    JValue& show() { return scenes; }
    const JValue& show() const { return scenes; }
    void touchShow() { changed(); ++showVer; }
    // La foto que es desa a una sub-escena: tot el xou menys les escenes
    const JValue& picture() const { return root; }
    // RECALL SAFE: el que les escenes no toquen. Per tira, uns mòduls ("safe" a la tira: true, tots; o [ "mute", ... ]);
    // per a totes les tires, uns mòduls ("safe/mods" a l'arrel); i les seccions globals ("outs": E/S, "rec": la
    // gravació). safe(): la tira sencera
    unsigned safeMods (int id) const { return modsOf (node (strip (id), "safe")); }
    void setSafeMods (int id, unsigned m)
    {
        JValue* s = strip (id);
        m &= ModAll;
        if (s == nullptr || safeMods (id) == m) return;
        if (m == 0) eraseKey (*s, "safe");
        else if (m == ModAll) s->make ("safe")->setBool (true);
        else *s->make ("safe") = modsJson (m);
        changed();
    }
    bool safe (int id) const { return safeMods (id) == ModAll; }
    void setSafe (int id, bool on) { setSafeMods (id, on ? ModAll : 0u); }
    unsigned globalSafeMods() const { return modsOf (node (&root, "safe/mods")); }
    void setGlobalSafeMods (unsigned m)
    {
        m &= ModAll;
        if (globalSafeMods() == m) return;
        *make (&root, "safe/mods") = modsJson (m);
        changed();
    }
    // El que és SAFE d'una tira: els seus mòduls i els de totes
    unsigned safeOf (int id) const { return safeMods (id) | globalSafeMods(); }
    bool globalSafe (const std::string& key) const { return flag (&root, "safe/" + key); }
    void setGlobalSafe (const std::string& key, bool on) { if (globalSafe (key) != on) { root.make ("safe/" + key)->setBool (on); changed(); } }
    // Què crida una sub-escena: els mòduls de cada tira (mods, els de totes, també les que es facin després; strips, les
    // que en tenen uns altres) i les seccions globals
    struct Scope
    {
        unsigned mods = ModAll;
        std::map<int, unsigned> strips;
        bool outs = true, rec = false;
        unsigned of (int id) const { const auto it = strips.find (id); return (it != strips.end() ? it->second : mods) & ModAll; }
    };
    // Crida una foto (picture()) amb aquest abast. Les tires han de ser-hi ara (no se'n creen ni se n'esborren); de cada
    // una, els mòduls de l'abast que no són SAFE (safeOf). Per mòdul:
    //   ModInput  trim, fase, LC / HC (l'entrada física i mono / estèreo, no: són l'estructura)
    //   ModGate, ModEq, ModDyn   la secció sencera (també un plugin al lloc, amb el mateix uid: és el mateix plugin)
    //   ModInserts  la llista d'inserts (els mateixos uid);  ModDelay  el DELAY
    //   ModSends  els envios (els que no fan bucle amb els de les tires que no es criden) i el mode dels busos
    //   ModFader, ModPan, ModMute;  ModName  nom i color
    // Torna on són els plugins que s'han cridat (tira, "ins/2", "gate/plugin"...): l'app els hi posa l'estat de la foto.
    std::vector<std::pair<int, std::string>> recall (const JValue& snap, const Scope& sc)
    {
        std::vector<std::pair<int, std::string>> plugs;
        const JValue* list = snap.child ("strips");
        if (list == nullptr || list->type != JValue::Array) return plugs;
        struct Todo { int id; const JValue* src; unsigned mods; };
        std::vector<Todo> todo;
        for (const auto& x : list->items)
        {
            const int id = (int) num (&x, "id", 0);
            const unsigned mods = strip (id) != nullptr ? sc.of (id) & ~safeOf (id) : 0u;
            if (mods != 0) todo.push_back ({ id, &x, mods });
        }
        for (const auto& td : todo)
        {
            const int id = td.id;
            const JValue* src = td.src;
            const unsigned mods = td.mods;
            JValue* s = strip (id);
            auto copyKeys = [&] (std::initializer_list<const char*> keys) { for (const char* k : keys) if (const JValue* v = src->child (k)) *s->make (k) = *v; };
            if (mods & ModInput) copyKeys ({ "trim", "inv", "lc", "hc" });
            if (mods & ModGate) copyKeys ({ "gate" });
            if (mods & ModEq) { copyKeys ({ "eq" }); if (JValue* e = s->child ("eq")) migrateEq (*e); }
            if (mods & ModDyn) copyKeys ({ "dyn" });
            if (mods & ModInserts) copyKeys ({ "ins" });
            if (mods & ModDelay) copyKeys ({ "dly" });
            if (mods & ModFader) copyKeys ({ "fdr" });
            if (mods & ModPan) copyKeys ({ "pan" });
            if (mods & ModMute) copyKeys ({ "mute" });
            if (mods & ModName) copyKeys ({ "name", "color", "colorStrong" });
            if (mods & ModSends) { if (text (s, "kind") == "bus") copyKeys ({ "mode" }); arr (*s, "sends").items.clear(); }
            for (const auto& p : pluginPaths (id))
                if ((p.rfind ("gate", 0) == 0 && (mods & ModGate)) || (p.rfind ("dyn", 0) == 0 && (mods & ModDyn)) || (p.rfind ("ins", 0) == 0 && (mods & ModInserts)))
                    plugs.push_back ({ id, p });
        }
        // els envios, després de buidar-los tots (si no, un de vell d'una altra tira de la foto podria fer-ne caure un de bo)
        for (const auto& td : todo)
            if (td.mods & ModSends)
                if (const JValue* v = td.src->child ("sends"); v != nullptr && v->type == JValue::Array)
                    for (const auto& e : v->items)
                        if (canSend (td.id, (int) num (&e, "to", -1))) strip (td.id)->child ("sends")->items.push_back (e);
        if (sc.outs && ! globalSafe ("outs"))
            if (const JValue* o = snap.child ("outs"); o != nullptr && o->type == JValue::Array)
            {
                JValue& d = *root.child ("outs");
                d.items.clear();
                for (const auto& e : o->items)
                {
                    const int st = (int) num (&e, "strip", -1);
                    if (strip (st) != nullptr) d.items.push_back (e);
                }
            }
        if (sc.rec && ! globalSafe ("rec"))
        {
            if (const JValue* v = snap.child ("rec")) *root.make ("rec") = *v;
            else eraseKey (root, "rec");
        }
        changed();
        return plugs;
    }

    // ---- Inserts (plugins): el que l'app hi posa ("uid", "name", "desc", "state"...) ---------------------
    int insertCount (int id) const { const JValue* v = node (strip (id), "ins"); return v ? (int) v->items.size() : 0; }
    // Afegeix un insert al final (fields: claus de text) i en torna la posició
    int addInsert (int id, const std::vector<std::pair<std::string, std::string>>& fields)
    {
        JValue* s = strip (id);
        if (s == nullptr) return -1;
        JValue* v = s->child ("ins");
        if (v == nullptr || v->type != JValue::Array) v = &arr (*s, "ins");
        JValue e; e.type = JValue::Object;
        e.make ("on")->setBool (true);
        for (const auto& [k, t] : fields) e.make (k)->setString (t);
        v->items.push_back (e);
        changed();
        return (int) v->items.size() - 1;
    }
    bool removeInsert (int id, int k)
    {
        JValue* v = node (strip (id), "ins");
        if (v == nullptr || k < 0 || k >= (int) v->items.size()) return false;
        v->items.erase (v->items.begin() + k);
        changed();
        return true;
    }
    bool moveInsert (int id, int from, int to)
    {
        JValue* v = node (strip (id), "ins");
        if (v == nullptr || from < 0 || from >= (int) v->items.size() || to < 0 || to >= (int) v->items.size() || from == to) return false;
        JValue e = v->items[(size_t) from];
        v->items.erase (v->items.begin() + from);
        v->items.insert (v->items.begin() + to, e);
        changed();
        return true;
    }
    // Un efecte nostre (fxkit: "HALL", "ST-DL", "PSA1-C"...) al final, amb els valors per defecte; torna la posició
    // (-1: no hi és)
    int addFxInsert (int id, const std::string& uid, const std::string& code)
    {
        const fxkit::Info* fm = fxkit::find (code);
        if (fm == nullptr || strip (id) == nullptr) return -1;
        const int k = addInsert (id, { { "uid", uid }, { "type", "fx" }, { "name", fm->name }, { "mdl", fm->code } });
        JValue* e = node (strip (id), "ins/" + std::to_string (k));
        e->make ("fxmix")->setNumber (100);
        fxkit::fillDefaults (*e, *fm);
        return k;
    }
    // Canvia el model d'un efecte nostre (l'insert k): els valors per defecte del model nou; es queden l'ON, l'uid i el
    // MIX. false si no és un efecte nostre o el model no existeix.
    bool setFxModel (int id, int k, const std::string& code)
    {
        const fxkit::Info* fm = fxkit::find (code);
        JValue* e = node (strip (id), "ins/" + std::to_string (k));
        if (fm == nullptr || e == nullptr || text (e, "type") != "fx") return false;
        JValue n; n.type = JValue::Object;
        for (const char* key : { "on", "uid", "type", "fxmix" }) if (const JValue* c = e->child (key)) *n.make (key) = *c;
        n.make ("name")->setString (fm->name);
        n.make ("mdl")->setString (fm->code);
        if (n.child ("fxmix") == nullptr) n.make ("fxmix")->setNumber (100);
        fxkit::fillDefaults (n, *fm);
        *e = n;
        changed();
        return true;
    }
    // Un text sense comptar-ho com a canvi (l'estat dels plugins, que l'app hi copia abans de desar)
    void setQuiet (int id, const std::string& path, const std::string& t) { if (JValue* j = make (strip (id), path)) j->setString (t); }

    // ---- Envios -------------------------------------------------------------------------------------------
    // src pot enviar a dst si no és ella mateixa, no hi envia ja i dst no arriba (pels seus envios) a src
    bool canSend (int src, int dst) const
    {
        if (src == dst || strip (src) == nullptr || strip (dst) == nullptr || sendIndex (src, dst) >= 0) return false;
        return ! reaches (dst, src);
    }
    bool addSend (int src, int dst, float lvl = 0.0f, int tap = TapPost)
    {
        if (! canSend (src, dst)) return false;
        JValue e; e.type = JValue::Object;
        e.make ("to")->setNumber (dst); e.make ("on")->setBool (true); e.make ("lvl")->setNumber (lvl);
        e.make ("tap")->setString (tapKey (tap)); e.make ("pan")->setNumber (0);
        JValue* sn = strip (src)->child ("sends");
        if (sn == nullptr || sn->type != JValue::Array) sn = &arr (*strip (src), "sends");
        sn->items.push_back (e);
        changed();
        return true;
    }
    bool removeSend (int src, int dst)
    {
        const int k = sendIndex (src, dst);
        if (k < 0) return false;
        auto& it = strip (src)->child ("sends")->items;
        it.erase (it.begin() + k);
        changed();
        return true;
    }
    int sendIndex (int src, int dst) const
    {
        const JValue* s = node (strip (src), "sends");
        if (s == nullptr) return -1;
        for (size_t k = 0; k < s->items.size(); ++k) if ((int) num (&s->items[k], "to", -1) == dst) return (int) k;
        return -1;
    }
    std::string sendPath (int src, int dst) const { return "sends/" + std::to_string (sendIndex (src, dst)); }
    std::vector<int> sendTargets (int src) const
    {
        std::vector<int> t;
        if (const JValue* s = node (strip (src), "sends")) for (const auto& e : s->items) t.push_back ((int) num (&e, "to", -1));
        return t;
    }

    // ---- Sortides físiques (una font per sortida) --------------------------------------------------------
    void setOut (int phys, int stripId, int tap, int side)
    {
        clearOutNoChange (phys);
        JValue o; o.type = JValue::Object;
        o.make ("phys")->setNumber (phys); o.make ("strip")->setNumber (stripId);
        o.make ("tap")->setString (tapKey (tap)); o.make ("side")->setString (side == 1 ? "R" : "L");
        root.child ("outs")->items.push_back (o);
        changed();
    }
    void clearOut (int phys) { clearOutNoChange (phys); changed(); }
    const JValue* findOut (int phys) const
    {
        for (const auto& o : root.child ("outs")->items) if ((int) num (&o, "phys", -1) == phys) return &o;
        return nullptr;
    }
    std::vector<OutCfg> outs() const
    {
        std::vector<OutCfg> r;
        for (const auto& o : root.child ("outs")->items)
            r.push_back ({ (int) num (&o, "phys", 0), (int) num (&o, "strip", -1), tapOf (text (&o, "tap")), text (&o, "side") == "R" ? 1 : 0 });
        return r;
    }

    // ---- L'estat per al motor -----------------------------------------------------------------------------
    MixState state (const InsertResolver& ins = {}) const
    {
        MixState st;
        std::map<int, int> modes;                                // els busos: id -> mode
        for (const auto& x : strips()->items)
            if (text (&x, "kind") == "bus") { const int id = (int) num (&x, "id", 0); modes[id] = busMode (id); }
        for (const auto& x : strips()->items)
        {
            StripCfg c;
            c.id = (int) num (&x, "id", 0);
            c.kind = kindOf (text (&x, "kind"));
            c.name = text (&x, "name");
            c.stereo = flag (&x, "stereo");
            c.inL = (int) num (&x, "in/l", -1);
            c.inR = (int) num (&x, "in/r", -1);
            c.trim = (float) num (&x, "trim", 0);
            c.inv = flag (&x, "inv");
            c.lc = flag (&x, "lc/on"); c.lcf = (float) num (&x, "lc/f", 80);
            c.hc = flag (&x, "hc/on"); c.hcf = (float) num (&x, "hc/f", 18000);
            slotCfg (node (&x, "gate"), c.gate);
            slotCfg (node (&x, "dyn"), c.dyn);
            if (ins)
            {
                if (isPluginSlot (node (&x, "gate"))) if (const JValue* p = node (&x, "gate/plugin")) c.gate.proc = ins (c.id, kGateSlot, *p);
                if (isPluginSlot (node (&x, "dyn")))  if (const JValue* p = node (&x, "dyn/plugin"))  c.dyn.proc = ins (c.id, kDynSlot, *p);
            }
            c.eqOn = flag (&x, "eq/on");
            if (const JValue* b = node (&x, "eq/bands"))
                for (const auto& e : b->items)
                {
                    if ((int) c.eq.size() >= pq::kMaxBands) break;
                    pq::Band bd;
                    bd.on = e.child ("on") == nullptr || flag (&e, "on");
                    bd.shape = pq::shapeOf (text (&e, "shape"));
                    bd.f = num (&e, "f", 1000); bd.g = num (&e, "g", 0); bd.q = num (&e, "q", 1);
                    bd.slope = (int) num (&e, "slope", 12);
                    bd.dyn = flag (&e, "dyn");
                    bd.range = num (&e, "range", 0); bd.thr = num (&e, "thr", -30);
                    bd.autoThr = e.child ("auto") == nullptr || flag (&e, "auto");
                    c.eq.push_back (bd);
                }
            if (const JValue* in = node (&x, "ins"))
                for (size_t k = 0; k < in->items.size(); ++k)
                {
                    InsertCfg ic;
                    ic.on = in->items[k].child ("on") == nullptr || flag (&in->items[k], "on");
                    if (ins) ic.proc = ins (c.id, (int) k, in->items[k]);
                    c.ins.push_back (ic);
                }
            c.dlyOn = flag (&x, "dly/on");
            c.dlyMs = std::clamp ((float) num (&x, "dly/ms", 0), 0.0f, kMaxDelayMs);
            c.mute = flag (&x, "mute");
            c.fdr = (float) num (&x, "fdr", 0);
            c.pan = (float) num (&x, "pan", 0);
            if (const JValue* s = node (&x, "sends"))
                for (const auto& e : s->items)
                {
                    // a un bus, mana el mode del bus: PRE, POST o subgrup (post a 0 dB, sense pan propi)
                    const int to = (int) num (&e, "to", -1);
                    int tap = tapOf (text (&e, "tap"));
                    bool sub = false;
                    if (const auto it = modes.find (to); it != modes.end()) { sub = it->second == kSub; tap = sub ? TapPost : it->second; }
                    c.sends.push_back ({ to, e.child ("on") == nullptr || flag (&e, "on"), sub ? 0.0f : (float) num (&e, "lvl", 0),
                                         tap, sub ? 0.0f : (float) num (&e, "pan", 0) });
                }
            // el que canvia el processat: tot menys els envios, el nom, el color, el fader, el pan, el mute, els inserts, el
            // DELAY i el SAFE (els plugins i els efectes es configuren sols; el motor llegeix la llista de c.ins i el DELAY a
            // cada pla)
            JValue sig = x;
            for (const char* k : { "sends", "name", "color", "colorStrong", "fdr", "pan", "mute", "ins", "dly", "safe" })
                sig.members.erase (std::remove_if (sig.members.begin(), sig.members.end(), [k] (const auto& m) { return m.first == k; }), sig.members.end());
            for (const char* sl : { "gate", "dyn" })                // (el plugin d'un lloc també es configura sol)
                if (JValue* g = sig.child (sl))
                    g->members.erase (std::remove_if (g->members.begin(), g->members.end(), [] (const auto& m) { return m.first == "plugin"; }), g->members.end());
            c.sig = wing::serialize (sig);
            st.strips.push_back (std::move (c));
        }
        st.outs = outs();
        return st;                                           // (els monitors els hi posa el motor: un per control, monitorCfg)
    }

    // ---- Lectura de qualsevol node (camí amb barres; els números entren als vectors) ----------------------
    static const JValue* node (const JValue* v, const std::string& path)
    {
        size_t a = 0;
        while (v != nullptr && a <= path.size())
        {
            const size_t b = path.find ('/', a);
            const std::string key = path.substr (a, b == std::string::npos ? std::string::npos : b - a);
            if (! key.empty())
            {
                if (v->type == JValue::Array)
                {
                    char* e = nullptr;
                    const long k = std::strtol (key.c_str(), &e, 10);
                    v = (e != nullptr && *e == 0 && k >= 0 && k < (long) v->items.size()) ? &v->items[(size_t) k] : nullptr;
                }
                else v = v->child (key);
            }
            if (b == std::string::npos) break;
            a = b + 1;
        }
        return v;
    }
    static JValue* node (JValue* v, const std::string& path) { return const_cast<JValue*> (node (static_cast<const JValue*> (v), path)); }
    static double num (const JValue* v, const std::string& path, double def) { const JValue* n = node (v, path); return n && n->type == JValue::Number ? n->number (def) : def; }
    static bool flag (const JValue* v, const std::string& path) { const JValue* n = node (v, path); return n && n->boolean(); }
    static std::string text (const JValue* v, const std::string& path) { const JValue* n = node (v, path); return n ? n->str() : std::string(); }

private:
    JValue root;
    JValue scenes;                                           // les escenes del xou (show(); Scenes.h)
    JValue mon;                                              // el monitor (no és del xou: monitor())
    uint64_t ver = 0, soloVer = 0, showVer = 0, monVer = 0;
    std::vector<int> solos;                                  // (en l'ordre que s'han encès)

    // Un gang (nullptr: no hi és)
    JValue* gangAt (int g) { JValue* a = root.child ("gangs"); return a != nullptr && a->type == JValue::Array && g >= 0 && g < (int) a->items.size() ? &a->items[(size_t) g] : nullptr; }
    const JValue* gangAt (int g) const { const JValue* a = root.child ("gangs"); return a != nullptr && a->type == JValue::Array && g >= 0 && g < (int) a->items.size() ? &a->items[(size_t) g] : nullptr; }
    // f (tira, camí) per a cada altra tira del gang d'id que lliga aquest valor i en té un d'igual
    template <typename F> void forGang (int id, const std::string& path, F f)
    {
        const int g = id == kMonitorId ? -1 : gangOf (id);
        if (g < 0 || ! gangOn (g) || (gangMods (g) & modOfPath (path)) == 0) return;
        for (int m : gangStrips (g))
            if (m != id)
                if (const std::string p = gangPath (id, m, path); ! p.empty()) f (m, p);
    }

    JValue* obj (int id) { return id == kMonitorId ? &mon : strip (id); }
    const JValue* obj (int id) const { return id == kMonitorId ? &mon : strip (id); }
    // Un canvi: del xou, o del monitor (no és del xou: no compta com a canvi)
    void touch (int id) { if (id == kMonitorId) ++monVer; else changed(); }
    // El monitor amb els valors que hi faltin (la font: el primer main)
    void ensureMon()
    {
        JValue* m = &mon;
        if (m->type != JValue::Object) { *m = JValue(); m->type = JValue::Object; }
        auto def = [m] (const char* k) { return m->child (k) == nullptr ? m->make (k) : nullptr; };
        if (JValue* v = def ("src"))    v->setNumber (0);
        if (JValue* v = def ("lvl"))    v->setNumber (0);
        if (JValue* v = def ("dim"))    v->setBool (false);
        if (JValue* v = def ("dimDb"))  v->setNumber (-20);
        if (JValue* v = def ("mono"))   v->setBool (false);
        if (JValue* v = def ("excl"))   v->setBool (false);
        if (JValue* v = def ("chTap"))  v->setString ("pre");
        if (JValue* v = def ("busTap")) v->setString ("post");
        if (JValue* v = def ("sofCue")) v->setBool (false);
    }

    void changed() { ++ver; }
    JValue* strips() { return root.child ("strips"); }
    const JValue* strips() const { return root.child ("strips"); }
    static JValue& arr (JValue& parent, const std::string& key)
    {
        JValue* v = parent.make (key);
        v->type = JValue::Array; v->raw.clear(); v->members.clear();
        return *v;
    }
    static void eraseKey (JValue& o, const std::string& key)
    {
        o.members.erase (std::remove_if (o.members.begin(), o.members.end(), [&] (const auto& m) { return m.first == key; }), o.members.end());
    }
    template <typename F> static void eraseIf (JValue& a, F f) { a.items.erase (std::remove_if (a.items.begin(), a.items.end(), f), a.items.end()); }
    // Com node(), però crea el que falti (si el camí passa per un vector, l'element ja hi ha de ser)
    static JValue* make (JValue* v, const std::string& path)
    {
        if (v == nullptr) return nullptr;
        if (JValue* n = node (v, path)) return n;
        const size_t sl = path.rfind ('/');
        JValue* parent = sl == std::string::npos ? v : make (v, path.substr (0, sl));
        if (parent == nullptr || parent->type == JValue::Array) return nullptr;
        return parent->make (sl == std::string::npos ? path : path.substr (sl + 1));
    }
    // Els busos sense mode (escenes d'abans): el que feien els envios que hi arriben (tots PRE: PRE; algun "sub": SUBGRUP;
    // si no, POST)
    void busModes()
    {
        for (auto& x : strips()->items)
        {
            if (text (&x, "kind") != "bus" || x.child ("mode") != nullptr) continue;
            const int id = (int) num (&x, "id", 0);
            int n = 0, pre = 0, sub = 0;
            for (const auto& y : strips()->items)
                if (const JValue* sn = y.child ("sends"))
                    for (const auto& e : sn->items)
                        if ((int) num (&e, "to", -1) == id) { ++n; const std::string t = text (&e, "tap"); pre += t == "pre"; sub += t == "sub"; }
            x.make ("mode")->setString (sub > 0 ? "sub" : n > 0 && pre == n ? "pre" : "post");
        }
    }
    // Les tires per grups (canals, busos, mains, matrius), sense canviar l'ordre dins de cada grup
    void groupOrder()
    {
        auto& list = strips()->items;
        std::stable_sort (list.begin(), list.end(), [] (const JValue& a, const JValue& b)
                          { return groupOf (kindOf (text (&a, "kind"))) < groupOf (kindOf (text (&b, "kind"))); });
    }
    void clearOutNoChange (int phys) { eraseIf (*root.child ("outs"), [&] (const JValue& o) { return (int) num (&o, "phys", -1) == phys; }); }
    // Hi ha un camí d'envios de a fins a b?
    bool reaches (int a, int b) const
    {
        std::vector<int> stack { a }, seen;
        while (! stack.empty())
        {
            const int x = stack.back(); stack.pop_back();
            if (x == b) return true;
            if (std::find (seen.begin(), seen.end(), x) != seen.end()) continue;
            seen.push_back (x);
            for (int t : sendTargets (x)) stack.push_back (t);
        }
        return false;
    }
    // Un lloc de dinàmica amb el model "code" i els valors per defecte
    static void slotModel (JValue& v, const std::string& code)
    {
        v.type = JValue::Object;
        v.make ("mdl")->setString (code);
        if (v.child ("on") == nullptr) v.make ("on")->setBool (false);
        if (const wing::DynModel* m = findDyn (code)) fillParams (v, m->params);
    }
    // Els valors per defecte dels paràmetres que hi falten (els d'un model de dinàmica o d'efecte)
    static void fillParams (JValue& v, const std::vector<wing::FxP>& params)
    {
        for (const auto& p : params)
        {
            if (v.child (p.key) != nullptr) continue;
            JValue* j = v.make (p.key);
            if (p.isBool) j->setBool (p.def > 0.5);
            else if (p.opts != nullptr) j->setString (wing::Model::optionAt (p.opts, (int) p.def));
            else if (p.specials != nullptr) j->setString (p.defSpecial >= 0 ? wing::Model::optionAt (p.specials, p.defSpecial) : wing::Model::numberText (p.def));
            else j->setNumber (p.def);
        }
    }
    static void slotCfg (const JValue* v, DynSlotCfg& c)
    {
        if (v == nullptr) return;
        c.mdl = text (v, "mdl");
        c.on = flag (v, "on");
        const wing::DynModel* m = findDyn (c.mdl);
        c.emulated = m != nullptr && m->make != nullptr && m->make (wing::FxRead { v }, c.cfg);
        c.kit = fxkit::dyn::cfgOf (v);                               // (WAVE, SPLTD-C: els fa sonar fxkit::dyn)
        if (c.kit.kind != fxkit::dyn::kNone) c.emulated = true;
    }
};

} // namespace mixer
