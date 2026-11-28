// mixer/Scenes.h - Les escenes del xou: les escenes (les cançons) i, a dins, les sub-escenes (les parts). Cada
// sub-escena és una foto de la taula (Model::picture), amb el seu abast (Model::Scope: els mòduls de cada tira, i si
// crida les E/S, el monitor i la gravació) i, si vol, una hora de timecode (Timecode.h) que la fa saltar.
//
//   Model::show():  { "list": [ { "name": "Cançó 1", "pc": 0,                      0: el Program Change és la posició
//                                 "subs": [ { "name": "Intro", "tc": "01:00:00:00",   "": sense timecode
//                                             "scope": { "mods": [ "mute" ],          els de totes les tires
//                                                        "strips": [ { "id": 9, "mods": [ "mute", "ins" ] } ],   les que en tenen uns altres
//                                                        "outs": true, "mon": false, "rec": false },
//                                                        (les d'abans: "all", "strips": [ 3, 5 ] i "mods": 255 es llegeixen)
//                                             "snap": { ...la taula, com al fitxer, sense "scenes" } } ] } ],
//                     "chase": "song" }      el timecode mira les sub-escenes de la cançó d'ara ("song") o de tot el xou ("show")
//
// Les escenes no són a la foto del desfer (Model::snapshot); cridar-ne una sí que hi és (es pot desfer). Totes les
// posicions comencen a 0; a la interfície i al MIDI, a 1.
#pragma once
#include <algorithm>
#include <limits>
#include "MixerModel.h"
#include "Timecode.h"

namespace mixer::scenes {

using JValue = wing::JValue;

namespace detail {
inline JValue& array (JValue& parent, const char* key)
{
    JValue* v = parent.make (key);
    if (v->type != JValue::Array) { *v = JValue(); v->type = JValue::Array; }
    return *v;
}
inline const JValue* items (const JValue* v, const char* key)
{
    const JValue* a = v != nullptr ? v->child (key) : nullptr;
    return a != nullptr && a->type == JValue::Array ? a : nullptr;
}
}

// ---- Llegir ---------------------------------------------------------------------------------------------------
inline int count (const Model& m) { const JValue* a = detail::items (&m.show(), "list"); return a ? (int) a->items.size() : 0; }
inline const JValue* song (const Model& m, int k)
{
    const JValue* a = detail::items (&m.show(), "list");
    return a != nullptr && k >= 0 && k < (int) a->items.size() ? &a->items[(size_t) k] : nullptr;
}
inline JValue* song (Model& m, int k) { return const_cast<JValue*> (song (static_cast<const Model&> (m), k)); }
inline int subCount (const Model& m, int k) { const JValue* a = detail::items (song (m, k), "subs"); return a ? (int) a->items.size() : 0; }
inline const JValue* sub (const Model& m, int k, int j)
{
    const JValue* a = detail::items (song (m, k), "subs");
    return a != nullptr && j >= 0 && j < (int) a->items.size() ? &a->items[(size_t) j] : nullptr;
}
inline JValue* sub (Model& m, int k, int j) { return const_cast<JValue*> (sub (static_cast<const Model&> (m), k, j)); }
inline std::string songName (const Model& m, int k) { return Model::text (song (m, k), "name"); }
inline std::string subName (const Model& m, int k, int j) { return Model::text (sub (m, k, j), "name"); }
inline bool valid (const Model& m, int k, int j) { return sub (m, k, j) != nullptr; }

// L'hora de timecode d'una sub-escena (false: no en té)
inline bool tcOf (const Model& m, int k, int j, tc::Time& t)
{
    const std::string s = Model::text (sub (m, k, j), "tc");
    return ! s.empty() && tc::parse (s, t);
}
inline std::string tcText (const Model& m, int k, int j) { tc::Time t; return tcOf (m, k, j, t) ? tc::text (t) : std::string(); }

// El Program Change d'una escena (1-16384: amb el banc, CC 0, de 128 en 128): el que s'hi ha posat o la posició
inline int program (const Model& m, int k)
{
    const int pc = (int) Model::num (song (m, k), "pc", 0);
    return pc > 0 ? pc : k + 1;
}
inline bool programIsAuto (const Model& m, int k) { return Model::num (song (m, k), "pc", 0) <= 0; }
// L'escena d'un Program Change (1...): primer, la que el té posat; si no, la d'aquella posició (si no en té un altre)
inline int songForProgram (const Model& m, int pc)
{
    for (int k = 0; k < count (m); ++k) if (! programIsAuto (m, k) && program (m, k) == pc) return k;
    if (pc - 1 < count (m) && programIsAuto (m, pc - 1)) return pc - 1;
    return -1;
}

inline Model::Scope scope (const Model& m, int k, int j)
{
    Model::Scope s;
    const JValue* v = Model::node (sub (m, k, j), "scope");
    if (v == nullptr) return s;
    s.mods = Model::modsOf (v->child ("mods"), Model::ModAll);
    if (const JValue* a = detail::items (v, "strips"))
        for (const auto& e : a->items)
        {
            if (e.type == JValue::Number) { s.strips[(int) e.number (-1)] = s.mods; continue; }  // (les d'abans: "all": false i els id)
            s.strips[(int) Model::num (&e, "id", -1)] = Model::modsOf (e.child ("mods"));
        }
    if (v->child ("all") != nullptr && ! Model::flag (v, "all")) s.mods = 0;
    else if (v->child ("all") != nullptr) s.strips.clear();
    s.outs = v->child ("outs") == nullptr || Model::flag (v, "outs");
    s.mon = Model::flag (v, "mon");
    s.rec = Model::flag (v, "rec");
    return s;
}
inline bool wholeShow (const Model& m) { return Model::text (&m.show(), "chase") == "show"; }

// ---- Canviar ---------------------------------------------------------------------------------------------------
inline JValue& list (Model& m) { return detail::array (m.show(), "list"); }
inline void setScope (Model& m, int k, int j, const Model::Scope& s)
{
    JValue* v = sub (m, k, j);
    if (v == nullptr) return;
    JValue* o = v->make ("scope");
    *o = JValue(); o->type = JValue::Object;
    *o->make ("mods") = Model::modsJson (s.mods);
    JValue& a = detail::array (*o, "strips");
    for (const auto& [id, mm] : s.strips)
    {
        if ((mm & Model::ModAll) == (s.mods & Model::ModAll)) continue;
        JValue n; n.type = JValue::Object;
        n.make ("id")->setNumber (id);
        *n.make ("mods") = Model::modsJson (mm);
        a.items.push_back (n);
    }
    o->make ("outs")->setBool (s.outs);
    o->make ("mon")->setBool (s.mon);
    o->make ("rec")->setBool (s.rec);
    m.touchShow();
}
// Desa la taula d'ara a la sub-escena (l'app hi ha copiat abans l'estat dels plugins: PluginRack::captureStates)
inline void store (Model& m, int k, int j)
{
    if (JValue* v = sub (m, k, j)) { *v->make ("snap") = m.picture(); m.touchShow(); }
}
// L'abast d'una sub-escena nova: res (cap mòdul de cap tira, ni les E/S, el monitor o la gravació). Cridar-la no
// canvia res fins que se'n tria l'abast.
inline Model::Scope emptyScope()
{
    Model::Scope s;
    s.mods = 0; s.outs = false; s.mon = false; s.rec = false;
    return s;
}
// Una sub-escena nova amb la taula d'ara i l'abast buit (emptyScope) (at: la posició; -1, al final). Torna la posició
// (-1: l'escena no hi és)
inline int addSub (Model& m, int k, const std::string& name, int at = -1)
{
    JValue* s = song (m, k);
    if (s == nullptr) return -1;
    JValue& subs = detail::array (*s, "subs");
    JValue n; n.type = JValue::Object;
    n.make ("name")->setString (name);
    n.make ("tc")->setString ("");
    at = at < 0 || at > (int) subs.items.size() ? (int) subs.items.size() : at;
    subs.items.insert (subs.items.begin() + at, n);
    setScope (m, k, at, emptyScope());
    store (m, k, at);
    return at;
}
// Una escena nova, amb una sub-escena (la taula d'ara). Torna la posició
inline int addSong (Model& m, const std::string& name, const std::string& firstSub, int at = -1)
{
    JValue& l = list (m);
    JValue n; n.type = JValue::Object;
    n.make ("name")->setString (name);
    n.make ("pc")->setNumber (0);
    detail::array (n, "subs");
    at = at < 0 || at > (int) l.items.size() ? (int) l.items.size() : at;
    l.items.insert (l.items.begin() + at, n);
    addSub (m, at, firstSub);
    return at;
}
inline bool removeSong (Model& m, int k)
{
    JValue& l = list (m);
    if (k < 0 || k >= (int) l.items.size()) return false;
    l.items.erase (l.items.begin() + k);
    m.touchShow();
    return true;
}
inline bool removeSub (Model& m, int k, int j)
{
    JValue* s = song (m, k);
    if (s == nullptr || sub (m, k, j) == nullptr) return false;
    auto& it = detail::array (*s, "subs").items;
    it.erase (it.begin() + j);
    m.touchShow();
    return true;
}
inline bool moveSong (Model& m, int from, int to)
{
    JValue& l = list (m);
    const int n = (int) l.items.size();
    if (from < 0 || from >= n || to < 0 || to >= n || from == to) return false;
    JValue v = l.items[(size_t) from];
    l.items.erase (l.items.begin() + from);
    l.items.insert (l.items.begin() + to, v);
    m.touchShow();
    return true;
}
inline bool moveSub (Model& m, int k, int from, int to)
{
    JValue* s = song (m, k);
    const int n = subCount (m, k);
    if (s == nullptr || from < 0 || from >= n || to < 0 || to >= n || from == to) return false;
    auto& it = detail::array (*s, "subs").items;
    JValue v = it[(size_t) from];
    it.erase (it.begin() + from);
    it.insert (it.begin() + to, v);
    m.touchShow();
    return true;
}
inline void setSongName (Model& m, int k, const std::string& n) { if (JValue* s = song (m, k)) { s->make ("name")->setString (n); m.touchShow(); } }
inline void setSubName (Model& m, int k, int j, const std::string& n) { if (JValue* s = sub (m, k, j)) { s->make ("name")->setString (n); m.touchShow(); } }
// pc: 1-16384, o 0 (la posició)
inline void setProgram (Model& m, int k, int pc) { if (JValue* s = song (m, k)) { s->make ("pc")->setNumber (std::clamp (pc, 0, 16384)); m.touchShow(); } }
// L'hora de timecode ("": cap). false si no és una hora (no canvia res)
inline bool setTc (Model& m, int k, int j, const std::string& text)
{
    JValue* s = sub (m, k, j);
    if (s == nullptr) return false;
    tc::Time t;
    if (! text.empty() && ! tc::parse (text, t)) return false;
    s->make ("tc")->setString (text.empty() ? std::string() : tc::text (t));
    m.touchShow();
    return true;
}
inline void setWholeShow (Model& m, bool whole) { m.show().make ("chase")->setString (whole ? "show" : "song"); m.touchShow(); }

// ---- Ordenar per timecode --------------------------------------------------------------------------------------
namespace detail {
// L'ordre nou (posició nova -> la vella) d'una llista amb claus (-1: sense hora). Les que no en tenen van enganxades a
// la d'abans (les del principi es queden al principi); amb la mateixa hora, com estaven
inline std::vector<int> chunkOrder (const std::vector<int64_t>& key)
{
    struct Chunk { int64_t key; int from, to; };
    std::vector<Chunk> c;
    for (int i = 0; i < (int) key.size(); ++i)
    {
        if (c.empty() || key[(size_t) i] >= 0) c.push_back ({ c.empty() && key[(size_t) i] < 0 ? std::numeric_limits<int64_t>::min() : key[(size_t) i], i, i + 1 });
        else c.back().to = i + 1;
    }
    std::stable_sort (c.begin(), c.end(), [] (const Chunk& a, const Chunk& b) { return a.key < b.key; });
    std::vector<int> order;
    for (const auto& x : c) for (int i = x.from; i < x.to; ++i) order.push_back (i);
    return order;
}
inline bool reorder (std::vector<JValue>& items, const std::vector<int>& order, std::vector<int>& newPos)
{
    newPos.assign (order.size(), 0);
    bool moved = false;
    for (size_t n = 0; n < order.size(); ++n) { newPos[(size_t) order[n]] = (int) n; moved |= order[n] != (int) n; }
    if (! moved) return false;
    std::vector<JValue> out;
    for (int i : order) out.push_back (std::move (items[(size_t) i]));
    items = std::move (out);
    return true;
}
inline int64_t keyOf (const Model& m, int k, int j) { tc::Time t; return tcOf (m, k, j, t) ? t.key() : -1; }
}
// Ordena per l'hora de timecode les parts de cada escena i, si el timecode mira tot el xou, les escenes (per la seva
// primera hora). Les que no tenen hora van darrere de la d'abans. keep: posicions (escena, part; part -1: l'escena;
// escena -1: cap) que han de seguir el mateix element. Torna si ha canviat res.
inline bool sortByTc (Model& m, const std::vector<std::pair<int, int>*>& keep = {})
{
    bool changed = false;
    std::vector<int> pos;
    for (int k = 0; k < count (m); ++k)
    {
        std::vector<int64_t> key;
        for (int j = 0; j < subCount (m, k); ++j) key.push_back (detail::keyOf (m, k, j));
        if (! detail::reorder (detail::array (*song (m, k), "subs").items, detail::chunkOrder (key), pos)) continue;
        changed = true;
        for (auto* p : keep) if (p != nullptr && p->first == k && p->second >= 0 && p->second < (int) pos.size()) p->second = pos[(size_t) p->second];
    }
    if (wholeShow (m))
    {
        std::vector<int64_t> key;
        for (int k = 0; k < count (m); ++k)
        {
            int64_t first = -1;
            for (int j = 0; j < subCount (m, k); ++j) if (const int64_t q = detail::keyOf (m, k, j); q >= 0 && (first < 0 || q < first)) first = q;
            key.push_back (first);
        }
        if (detail::reorder (list (m).items, detail::chunkOrder (key), pos))
        {
            changed = true;
            for (auto* p : keep) if (p != nullptr && p->first >= 0 && p->first < (int) pos.size()) p->first = pos[(size_t) p->first];
        }
    }
    if (changed) m.touchShow();
    return changed;
}

// ---- Cridar ----------------------------------------------------------------------------------------------------
// Torna on són els plugins cridats (l'app els hi posa l'estat de la foto: PluginRack::applyStates)
inline std::vector<std::pair<int, std::string>> recall (Model& m, int k, int j)
{
    const JValue* v = sub (m, k, j);
    const JValue* snap = v != nullptr ? v->child ("snap") : nullptr;
    if (snap == nullptr || ! snap->isObject()) return {};
    const JValue copy = *snap;                       // (recall canvia el model; la foto és dins de les escenes, a part)
    return m.recall (copy, scope (m, k, j));
}

// La següent (GO) i l'anterior: dins de la cançó i, al final, a la primera de la següent (o a l'última de l'anterior).
// {-1, -1}: no n'hi ha. Sense cap triada (k < 0): la primera.
inline std::pair<int, int> next (const Model& m, int k, int j)
{
    if (k < 0) { for (int a = 0; a < count (m); ++a) if (subCount (m, a) > 0) return { a, 0 }; return { -1, -1 }; }
    if (j + 1 < subCount (m, k)) return { k, j + 1 };
    for (int a = k + 1; a < count (m); ++a) if (subCount (m, a) > 0) return { a, 0 };
    return { -1, -1 };
}
inline std::pair<int, int> prev (const Model& m, int k, int j)
{
    if (k < 0) return { -1, -1 };
    if (j > 0 && j - 1 < subCount (m, k)) return { k, j - 1 };
    for (int a = k - 1; a >= 0; --a) if (subCount (m, a) > 0) return { a, subCount (m, a) - 1 };
    return { -1, -1 };
}
// Un número de cue del MIDI Show Control: "3" (l'escena 3, la primera part) o "3.2" (la part 2). {-1, -1}: no hi és
inline std::pair<int, int> cue (const Model& m, const std::string& number)
{
    const size_t dot = number.find ('.');
    const int k = std::atoi (number.substr (0, dot).c_str()) - 1;
    const int j = dot == std::string::npos ? 0 : std::atoi (number.substr (dot + 1).c_str()) - 1;
    return valid (m, k, j) ? std::pair<int, int> { k, j } : std::pair<int, int> { -1, -1 };
}
// La sub-escena que toca a aquesta hora de timecode: la que té l'hora més alta que no hi passa, dins de la cançó k
// (o de tot el xou, si whole). Amb la mateixa hora, l'última. {-1, -1}: cap (encara no n'ha arribat cap)
inline std::pair<int, int> cueAt (const Model& m, int k, const tc::Time& now, bool whole)
{
    std::pair<int, int> best { -1, -1 };
    int64_t bestKey = -1;
    const int64_t key = now.key();
    const int a0 = whole ? 0 : k, a1 = whole ? count (m) : k + 1;
    for (int a = std::max (0, a0); a < a1 && a < count (m); ++a)
        for (int j = 0; j < subCount (m, a); ++j)
        {
            tc::Time t;
            if (! tcOf (m, a, j, t)) continue;
            const int64_t q = t.key();
            if (q <= key && q >= bestKey) { bestKey = q; best = { a, j }; }
        }
    return best;
}

} // namespace mixer::scenes
