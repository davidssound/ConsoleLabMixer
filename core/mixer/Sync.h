// mixer/Sync.h - Un motor, diversos controls: el motor té el xou de debò i cada control (la interfície) en té una
// còpia (un altre Model). Es passen els canvis, no el xou sencer. Sense JUCE (es prova amb mixer_tests).
//
// Un canvi (op) és un vector JSON:
//   [ "s", camí, valor ]               posa el valor (crea les claus que hi faltin)
//   [ "d", camí ]                      treu la clau (o l'element)
//   [ "a", camí, on, quants, [nous] ]  a un vector: treu 'quants' elements des d'on i hi posa els nous
//   [ "o", camí, clau, [ordre], [nous], [trets] ]  a un vector amb clau (vegeu més avall): treu els elements de 'trets',
//                                      hi posa els 'nous' (sencers) i els deixa en l'ordre d''ordre'. Un element que
//                                      no hi és a 'ordre' (l'ha posat un altre control mentrestant) es queda després
//                                      del que tenia al davant; un de l'ordre que ja no hi és (l'ha tret un altre), no.
// Vectors amb clau: d'objectes que tenen, tots, un valor diferent a "id" (les tires), "uid" (els inserts), "to" (els
// envios) o "phys" (les sortides). Els seus elements es diuen per la clau, no per la posició: així, si dos controls
// n'afegeixen o en treuen alhora, cadascun toca el seu.
// El camí és un vector de segments: una clau ("fdr"), una posició (2) o un element d'un vector amb clau ("#id:12": el
// que té "id": 12; el valor, en JSON; una clau que comença amb '#' va amb un altre '#' al davant). El primer segment diu l'arbre: "r" (el xou:
// Model::tree), "s" (les escenes: Model::show), "solos" (els solos: un vector d'ids; només "s") o "t" (l'estat del
// motor, que no és del model: Status).
//
// Com van:
//  - Cada costat té, a part del seu Model, una còpia del que ja sap l'altre (la base). take() compara el model amb la
//    base (l'arrel si la versió ha canviat; les escenes, si showVersion; els solos) i torna les ops; la base les aplica.
//  - El motor (Hub) és qui mana: aplica les ops de cada control en l'ordre que arriben i les reenvia als altres; a
//    qui les ha enviat, li diu que les ha aplicat (ack). Els canvis que fa el motor (cridar una escena, desfer, l'estat
//    dels plugins...) surten del seu take(), a tots.
//  - Un control (Control) aplica de seguida el que fa (la interfície llegeix el seu model) i ho envia. A part, guarda el
//    que ja ha confirmat el motor (el que arriba del motor i les seves ops quan arriba l'ack). Si arriba un canvi d'un
//    altre mentre té ops seves per confirmar, el model es refà: el confirmat i, a sobre, les seves ops en ordre (és el
//    que farà el motor quan les rebi). Així tots acaben exactament igual que el motor.
//  - Per si de cas, digest(): el control el pot comparar amb el del motor quan no té res per confirmar.
#pragma once
#include <algorithm>
#include <climits>
#include <cstdint>
#include <deque>
#include <map>
#include <set>
#include <string>
#include <vector>
#include "MixerModel.h"

namespace mixer::sync {

using wing::JValue;

// ---- Valors -------------------------------------------------------------------------------------------------------
inline JValue text (const std::string& s) { JValue v; v.setString (s); return v; }
inline JValue number (double d) { JValue v; v.setNumber (d); return v; }
inline JValue array() { JValue v; v.type = JValue::Array; return v; }
inline JValue object() { JValue v; v.type = JValue::Object; return v; }

// Iguals (els objectes, sense mirar l'ordre de les claus)
inline bool same (const JValue& a, const JValue& b)
{
    if (a.type != b.type) return false;
    switch (a.type)
    {
        case JValue::Null: return true;
        case JValue::Object:
        {
            if (a.members.size() != b.members.size()) return false;
            for (size_t i = 0; i < a.members.size(); ++i)
            {
                const auto& m = a.members[i];
                const JValue* o = b.members[i].first == m.first ? &b.members[i].second : b.child (m.first);
                if (o == nullptr || ! same (m.second, *o)) return false;
            }
            return true;
        }
        case JValue::Array:
        {
            if (a.items.size() != b.items.size()) return false;
            for (size_t i = 0; i < a.items.size(); ++i) if (! same (a.items[i], b.items[i])) return false;
            return true;
        }
        default: return a.raw == b.raw;
    }
}

// Un resum (els objectes, sense mirar l'ordre de les claus): per comparar dos costats sense passar el xou
inline uint64_t hashText (const std::string& s, uint64_t h = 1469598103934665603ull)
{
    for (unsigned char c : s) { h ^= c; h *= 1099511628211ull; }
    return h;
}
inline uint64_t mix (uint64_t h) { h ^= h >> 33; h *= 0xff51afd7ed558ccdull; h ^= h >> 33; h *= 0xc4ceb9fe1a85ec53ull; h ^= h >> 33; return h; }
inline uint64_t hash (const JValue& v)
{
    switch (v.type)
    {
        case JValue::Null: return 0x9e3779b97f4a7c15ull;
        case JValue::Object:
        {
            uint64_t h = 0x51ed270b27ull;
            for (const auto& m : v.members) h += mix (hashText (m.first) ^ (hash (m.second) * 31));
            return mix (h);
        }
        case JValue::Array:
        {
            uint64_t h = 0xa076bull;
            for (const auto& x : v.items) h = mix (h * 1099511628211ull ^ hash (x));
            return h;
        }
        default: return hashText (v.raw, (uint64_t) v.type * 7919u + 1469598103934665603ull);
    }
}

// El text JSON compacte (com wing::serialize, però sense reservar memòria de més; un null buit, "null")
inline void write (const JValue& v, std::string& out)
{
    switch (v.type)
    {
        case JValue::Object:
        {
            out += '{';
            for (size_t i = 0; i < v.members.size(); ++i)
            {
                if (i) out += ',';
                wing::writeKey (out, v.members[i].first);
                out += ':';
                write (v.members[i].second, out);
            }
            out += '}';
            break;
        }
        case JValue::Array:
        {
            out += '[';
            for (size_t i = 0; i < v.items.size(); ++i) { if (i) out += ','; write (v.items[i], out); }
            out += ']';
            break;
        }
        case JValue::Null: out += "null"; break;
        default: out += v.raw.empty() ? std::string ("null") : v.raw; break;
    }
}
inline std::string write (const JValue& v) { std::string s; write (v, s); return s; }
inline bool read (const std::string& s, JValue& v) { v = JValue(); wing::Parser p (s); return p.parse (v); }

// ---- Camins ---------------------------------------------------------------------------------------------------------
inline JValue keySeg (const std::string& k) { return text (! k.empty() && k[0] == '#' ? "#" + k : k); }
inline JValue elemSeg (const std::string& field, const std::string& raw) { return text ("#" + field + ":" + raw); }
// Un segment "#camp:valor": el camp i el valor (torna false si és una clau)
inline bool segElem (const JValue& s, std::string& field, std::string& raw)
{
    if (s.type != JValue::String) return false;
    const std::string t = s.str();
    if (t.size() < 2 || t[0] != '#' || t[1] == '#') return false;
    const auto c = t.find (':');
    if (c == std::string::npos) return false;
    field = t.substr (1, c - 1); raw = t.substr (c + 1);
    return true;
}
inline std::string segKey (const JValue& s) { std::string t = s.str(); return ! t.empty() && t[0] == '#' ? t.substr (1) : t; }

// La clau d'un element (nullptr: no en té)
inline const JValue* keyOf (const JValue& o, const std::string& field)
{
    const JValue* v = o.type == JValue::Object ? o.child (field) : nullptr;
    return v != nullptr && (v->type == JValue::Number || v->type == JValue::String) ? v : nullptr;
}
// El camp que fa de clau en aquest vector ("": és buit, qualsevol; nullptr: cap)
inline const char* keyField (const JValue& a)
{
    if (a.items.empty()) return "";
    if (a.items.front().type != JValue::Object) return nullptr;
    static thread_local std::vector<const std::string*> keys;
    for (const char* f : { "id", "uid", "to", "phys" })
    {
        keys.clear();
        for (const auto& x : a.items)
        {
            const JValue* k = keyOf (x, f);
            if (k == nullptr) break;
            keys.push_back (&k->raw);
        }
        if (keys.size() != a.items.size()) continue;
        std::sort (keys.begin(), keys.end(), [] (const std::string* x, const std::string* y) { return *x < *y; });
        bool unique = true;
        for (size_t i = 1; unique && i < keys.size(); ++i) unique = *keys[i - 1] != *keys[i];
        if (unique) return f;
    }
    return nullptr;
}
inline JValue* byKey (JValue& a, const std::string& field, const std::string& raw)
{
    for (auto& x : a.items) if (const JValue* k = keyOf (x, field); k != nullptr && k->raw == raw) return &x;
    return nullptr;
}
inline bool isElem (const JValue& seg) { std::string f, r; return segElem (seg, f, r); }

// Un pas del camí dins de v (create: les claus que hi faltin, buides); nullptr si no hi és
inline JValue* step (JValue& v, const JValue& seg, bool create)
{
    std::string field, raw;
    if (seg.type == JValue::Number)
    {
        const double k = seg.number();
        return v.type == JValue::Array && k >= 0 && k < (double) v.items.size() ? &v.items[(size_t) k] : nullptr;
    }
    if (segElem (seg, field, raw)) return v.type == JValue::Array ? byKey (v, field, raw) : nullptr;
    const std::string key = segKey (seg);
    if (v.type != JValue::Object)
    {
        if (! create || v.type != JValue::Null) return nullptr;
        v = object();
    }
    if (JValue* c = v.child (key)) return c;
    if (! create) return nullptr;
    v.members.emplace_back (key, JValue());
    return &v.members.back().second;
}

// Aplica una op a l'arbre t, amb el camí a partir del segment 'from' (el primer diu l'arbre). Torna si ha pogut.
inline bool apply (JValue& t, const JValue& op, size_t from = 1)
{
    if (op.type != JValue::Array || op.items.size() < 2 || op.items[1].type != JValue::Array) return false;
    const std::string kind = op.items[0].str();
    const auto& path = op.items[1].items;
    if (path.size() < from) return false;
    if (kind == "s" && op.items.size() >= 3)
    {
        if (path.size() == from) { t = op.items[2]; return true; }
        JValue* p = &t;
        for (size_t i = from; p != nullptr && i + 1 < path.size(); ++i) p = step (*p, path[i], true);
        if (p == nullptr) return false;
        const JValue& last = path.back();
        if (last.type == JValue::Number && p->type == JValue::Array && last.number() == (double) p->items.size())
        {
            p->items.push_back (op.items[2]);                          // (una posició nova al final)
            return true;
        }
        if (JValue* c = step (*p, last, ! isElem (last) && last.type != JValue::Number)) { *c = op.items[2]; return true; }
        return false;
    }
    JValue* p = &t;
    if (kind == "d")
    {
        if (path.size() == from) return false;
        for (size_t i = from; p != nullptr && i + 1 < path.size(); ++i) p = step (*p, path[i], false);
        if (p == nullptr) return false;
        const JValue& last = path.back();
        std::string field, raw;
        if (p->type == JValue::Object && last.type == JValue::String && ! segElem (last, field, raw))
        {
            const std::string key = segKey (last);
            const auto n = p->members.size();
            p->members.erase (std::remove_if (p->members.begin(), p->members.end(), [&] (const auto& m) { return m.first == key; }), p->members.end());
            return p->members.size() != n;
        }
        if (p->type != JValue::Array) return false;
        for (size_t i = 0; i < p->items.size(); ++i)
            if (last.type == JValue::Number ? (double) i == last.number()
                                            : segElem (last, field, raw) && keyOf (p->items[i], field) != nullptr && keyOf (p->items[i], field)->raw == raw)
            {
                p->items.erase (p->items.begin() + (std::ptrdiff_t) i);
                return true;
            }
        return false;
    }
    for (size_t i = from; p != nullptr && i < path.size(); ++i) p = step (*p, path[i], false);
    if (p == nullptr || p->type != JValue::Array) return false;
    if (kind == "a" && op.items.size() >= 5 && op.items[4].type == JValue::Array)
    {
        const size_t n = p->items.size();
        const size_t at = (size_t) std::clamp (op.items[2].number(), 0.0, (double) n);
        const size_t rm = (size_t) std::clamp (op.items[3].number(), 0.0, (double) (n - at));
        p->items.erase (p->items.begin() + (std::ptrdiff_t) at, p->items.begin() + (std::ptrdiff_t) (at + rm));
        p->items.insert (p->items.begin() + (std::ptrdiff_t) at, op.items[4].items.begin(), op.items[4].items.end());
        return true;
    }
    if (kind == "o" && op.items.size() >= 5 && op.items[3].type == JValue::Array && op.items[4].type == JValue::Array)
    {
        const std::string field = op.items[2].str();
        auto rawOf = [&] (const JValue& x) { const JValue* k = keyOf (x, field); return k != nullptr ? k->raw : std::string(); };
        std::set<std::string> gone, named;
        if (op.items.size() >= 6) for (const auto& x : op.items[5].items) gone.insert (x.raw);
        for (const auto& x : op.items[3].items) named.insert (x.raw);
        // el que queda dels d'ara (en el seu ordre) i els nous
        std::vector<JValue> cur;
        for (auto& x : p->items) if (gone.count (rawOf (x)) == 0) cur.push_back (std::move (x));
        for (const auto& n : op.items[4].items)
            if (! rawOf (n).empty() && byKey (*p, field, rawOf (n)) == nullptr) cur.push_back (n);
        // en l'ordre de l'op; els que no hi diu, després del que tenien al davant
        std::map<std::string, size_t> at;
        for (size_t i = 0; i < cur.size(); ++i) at.emplace (rawOf (cur[i]), i);
        std::vector<JValue> out;
        std::vector<bool> used (cur.size(), false);
        auto placeFollowers = [&] (size_t i)
        {
            for (size_t j = i + 1; j < cur.size() && named.count (rawOf (cur[j])) == 0 && ! used[j]; ++j) { used[j] = true; out.push_back (std::move (cur[j])); }
        };
        for (size_t j = 0; j < cur.size() && named.count (rawOf (cur[j])) == 0; ++j) { used[j] = true; out.push_back (std::move (cur[j])); }
        for (const auto& x : op.items[3].items)
        {
            const auto it = at.find (x.raw);
            if (it == at.end() || used[it->second]) continue;
            used[it->second] = true;
            out.push_back (std::move (cur[it->second]));
            placeFollowers (it->second);
        }
        for (size_t j = 0; j < cur.size(); ++j) if (! used[j]) out.push_back (std::move (cur[j]));
        p->items = std::move (out);
        return true;
    }
    return false;
}

// ---- Diferències: les ops que porten d'a a b ----------------------------------------------------------------------------
// El camí mentre es recorre l'arbre: punters (sense memòria nova); en JSON, només quan surt una op
struct Seg { const std::string* key = nullptr; size_t index = 0; const char* field = nullptr; const std::string* raw = nullptr; };
inline JValue pathJson (const char* tree, const std::vector<Seg>& st)
{
    JValue p = array();
    p.items.reserve (st.size() + 1);
    p.items.push_back (text (tree));
    for (const auto& g : st)
        p.items.push_back (g.key != nullptr ? keySeg (*g.key) : g.field != nullptr ? elemSeg (g.field, *g.raw) : number ((double) g.index));
    return p;
}
inline JValue op (const char* kind, const JValue& path)
{
    JValue o = array();
    o.items.push_back (text (kind));
    o.items.push_back (path);
    return o;
}
struct Differ
{
    const char* tree;
    JValue& ops;
    std::vector<Seg> st;

    void emit (const char* kind, const JValue* value)
    {
        JValue o = op (kind, pathJson (tree, st));
        if (value != nullptr) o.items.push_back (*value);
        ops.items.push_back (std::move (o));
    }
    void run (const JValue& a, const JValue& b)
    {
        if (a.type != b.type) { emit ("s", &b); return; }
        if (a.type == JValue::Object)
        {
            for (size_t i = 0; i < b.members.size(); ++i)
            {
                const auto& m = b.members[i];
                const JValue* o = i < a.members.size() && a.members[i].first == m.first ? &a.members[i].second : a.child (m.first);
                if (o != nullptr && o->type == m.second.type && o->type != JValue::Object && o->type != JValue::Array)
                {
                    if (o->raw == m.second.raw || o->type == JValue::Null) continue;          // (el cas de quasi sempre)
                }
                st.push_back ({ &m.first });
                if (o != nullptr) run (*o, m.second); else emit ("s", &m.second);
                st.pop_back();
            }
            if (a.members.size() > b.members.size() || ! sameKeys (a, b))
                for (const auto& m : a.members)
                    if (b.child (m.first) == nullptr) { st.push_back ({ &m.first }); emit ("d", nullptr); st.pop_back(); }
            return;
        }
        if (a.type == JValue::Array) { runArray (a, b); return; }
        if (a.type != JValue::Null && a.raw != b.raw) emit ("s", &b);
    }
    static bool sameKeys (const JValue& a, const JValue& b)
    {
        if (a.members.size() != b.members.size()) return false;
        for (size_t i = 0; i < a.members.size(); ++i) if (a.members[i].first != b.members[i].first) return false;
        return true;
    }
    void runArray (const JValue& a, const JValue& b)
    {
        const char* fa = keyField (a);
        const char* fb = keyField (b);
        if (fa != nullptr && fb != nullptr && (*fa == 0 || *fb == 0 || std::string (fa) == fb) && (*fa != 0 || *fb != 0))
        {
            const char* f = *fa != 0 ? fa : fb;
            bool sameOrder = a.items.size() == b.items.size();
            for (size_t i = 0; sameOrder && i < a.items.size(); ++i) sameOrder = keyOf (a.items[i], f)->raw == keyOf (b.items[i], f)->raw;
            std::map<std::string, const JValue*> old;
            if (! sameOrder)
            {
                for (const auto& x : a.items) old[keyOf (x, f)->raw] = &x;
                JValue o = op ("o", pathJson (tree, st)), keys = array(), fresh = array(), gone = array();
                o.items.push_back (text (f));
                std::set<std::string> now;
                for (const auto& x : b.items)
                {
                    keys.items.push_back (*keyOf (x, f));
                    now.insert (keyOf (x, f)->raw);
                    if (old.count (keyOf (x, f)->raw) == 0) fresh.items.push_back (x);
                }
                for (const auto& x : a.items) if (now.count (keyOf (x, f)->raw) == 0) gone.items.push_back (*keyOf (x, f));
                o.items.push_back (std::move (keys));
                o.items.push_back (std::move (fresh));
                o.items.push_back (std::move (gone));
                ops.items.push_back (std::move (o));
            }
            for (size_t i = 0; i < b.items.size(); ++i)
            {
                const std::string& k = keyOf (b.items[i], f)->raw;
                const JValue* o = sameOrder ? &a.items[i] : (old.count (k) ? old[k] : nullptr);
                if (o == nullptr) continue;                               // (nou: ja és a l'"o")
                st.push_back ({ nullptr, 0, f, &k });
                run (*o, b.items[i]);
                st.pop_back();
            }
            return;
        }
        const size_t n = a.items.size(), m = b.items.size();
        if (n == m)
        {
            for (size_t i = 0; i < n; ++i) { st.push_back ({ nullptr, i }); run (a.items[i], b.items[i]); st.pop_back(); }
            return;
        }
        // mida diferent: el que és igual al principi i al final es queda; el del mig, de nou
        size_t p = 0, q = 0;
        while (p < std::min (n, m) && same (a.items[p], b.items[p])) ++p;
        while (q < std::min (n, m) - p && same (a.items[n - 1 - q], b.items[m - 1 - q])) ++q;
        JValue o = op ("a", pathJson (tree, st)), add = array();
        o.items.push_back (number ((double) p));
        o.items.push_back (number ((double) (n - p - q)));
        add.items.assign (b.items.begin() + (std::ptrdiff_t) p, b.items.begin() + (std::ptrdiff_t) (m - q));
        o.items.push_back (std::move (add));
        ops.items.push_back (std::move (o));
    }
};
inline JValue diff (const JValue& a, const JValue& b, const char* tree)
{
    JValue ops = array();
    Differ d { tree, ops, {} };
    d.st.reserve (16);
    d.run (a, b);
    return ops;
}

// Un camí és dins d'un altre (o és el mateix)?
inline bool under (const JValue& path, const JValue& top)
{
    if (path.items.size() < top.items.size()) return false;
    for (size_t i = 0; i < top.items.size(); ++i)
    {
        const JValue& a = path.items[i];
        const JValue& b = top.items[i];
        if (a.type != b.type || (a.type == JValue::Number ? a.number() != b.number() : a.raw != b.raw)) return false;
    }
    return true;
}
inline const JValue& pathOf (const JValue& op) { static const JValue none = array(); return op.type == JValue::Array && op.items.size() >= 2 ? op.items[1] : none; }
inline std::string kindOf (const JValue& op) { return op.type == JValue::Array && ! op.items.empty() ? op.items[0].str() : std::string(); }
inline std::string treeOf (const JValue& op) { const JValue& p = pathOf (op); return p.items.empty() ? std::string() : p.items[0].str(); }

// ---- Un arbre i la seva base (l'estat del motor, "t": només el motor l'escriu) --------------------------------------------
class Tree
{
public:
    JValue now = object();                        // el que hi ha (el motor l'omple; al control, el que ha arribat)
    // (el motor) els canvis des de l'última vegada
    JValue take() { JValue ops = diff (base, now, "t"); for (const auto& o : ops.items) apply (base, o); return ops; }
    // (el control) una op que arriba
    bool applyOp (const JValue& o) { return apply (now, o); }
    void reset() { base = now; }
private:
    JValue base = object();
};

// ---- El model i la base (el que ja sap l'altre costat) -------------------------------------------------------------------
class Mirror
{
public:
    // master: el motor (si els solos que arriben no hi són tots, les tires que falten fora, ho torna a dir a tothom)
    explicit Mirror (Model& m, bool master = false) : model (m), isMaster (master) { reset(); }

    // La base = el model (després d'un xou sencer)
    void reset()
    {
        baseRoot = model.tree(); baseShow = model.show(); baseSolos = model.soloed();
        seenVer = model.version(); seenShow = model.showVersion(); seenSolo = model.soloVersion();
    }
    // Els canvis del model des de l'última vegada (vector d'ops, buit: cap). force: l'arrel encara que la versió no
    // hagi canviat (els canvis "quiet": l'estat dels plugins)
    JValue take (bool force = false)
    {
        JValue ops = array();
        auto add = [&] (JValue o, JValue& base) { for (const auto& x : o.items) { apply (base, x); ops.items.push_back (x); } };
        if (force || model.version() != seenVer) add (diff (baseRoot, model.tree(), "r"), baseRoot);
        if (model.showVersion() != seenShow) add (diff (baseShow, model.show(), "s"), baseShow);
        if (model.soloed() != baseSolos)
        {
            baseSolos = model.soloed();
            JValue p = array(), ids = array();
            p.items.push_back (text ("solos"));
            for (int id : baseSolos) ids.items.push_back (number (id));
            JValue o = op ("s", p);
            o.items.push_back (std::move (ids));
            ops.items.push_back (std::move (o));
        }
        seenVer = model.version(); seenShow = model.showVersion(); seenSolo = model.soloVersion();
        return ops;
    }
    // Una op que arriba de l'altre costat: al model i a la base (abans, take(): si no, els canvis locals es barregen).
    // Després de totes, settle().
    bool applyOp (const JValue& o)
    {
        const std::string t = treeOf (o);
        if (t == "r") { const bool ok = apply (model.tree(), o) && apply (baseRoot, o); touchedRoot |= ok; return ok; }
        if (t == "s") { const bool ok = apply (model.show(), o) && apply (baseShow, o); touchedShow |= ok; return ok; }
        if (t == "solos" && kindOf (o) == "s" && o.items.size() >= 3)
        {
            std::vector<int> v;
            for (const auto& x : o.items[2].items) v.push_back ((int) x.number());
            pendingSolos = v; touchedSolos = true;
            return true;
        }
        return false;
    }
    void settle()
    {
        if (touchedRoot || touchedShow) model.remoteChanged (touchedShow);
        if (touchedSolos || touchedRoot)
        {
            // (els solos de les tires que ja no hi són, fora; si no n'ha arribat cap de nou, els d'ara)
            model.setSoloed (touchedSolos ? pendingSolos : model.soloed());
            baseSolos = isMaster && touchedSolos ? pendingSolos : model.soloed();
        }
        touchedRoot = touchedShow = touchedSolos = false;
        seenVer = model.version(); seenShow = model.showVersion(); seenSolo = model.soloVersion();
    }
    // Tot el xou en un objecte (per a un control que arriba)
    JValue full() const
    {
        JValue o = object();
        o.members.emplace_back ("r", model.tree());
        o.members.emplace_back ("s", model.show());
        JValue ids = array();
        for (int id : model.soloed()) ids.items.push_back (number (id));
        o.members.emplace_back ("solos", std::move (ids));
        return o;
    }
    // (el control) el xou sencer que arriba: model i base
    void setFull (const JValue& f)
    {
        if (const JValue* r = f.child ("r")) model.tree() = *r;
        if (const JValue* s = f.child ("s")) model.show() = *s;
        model.remoteChanged (true);
        std::vector<int> v;
        if (const JValue* so = f.child ("solos")) for (const auto& x : so->items) v.push_back ((int) x.number());
        model.setSoloed (v);
        reset();
    }

private:
    Model& model;
    bool isMaster = false;
    JValue baseRoot, baseShow;
    std::vector<int> baseSolos, pendingSolos;
    uint64_t seenVer = 0, seenShow = 0, seenSolo = 0;
    bool touchedRoot = false, touchedShow = false, touchedSolos = false;
};

// Un resum del xou (l'arrel, les escenes i els solos)
inline uint64_t digest (const Model& m)
{
    uint64_t h = mix (hash (m.picture()) + 0x1234567ull * hash (m.show()));
    for (int id : m.soloed()) h = mix (h ^ (uint64_t) (id + 7));
    return h;
}

// ---- El motor ------------------------------------------------------------------------------------------------------------
// Per a cada missatge d'un control: primer local() (el que ha canviat el motor, a tots), després fromControl (les ops del
// control, al model; s'han de reenviar als altres, i un ack a ell).
class Hub
{
public:
    explicit Hub (Model& m) : mirror (m, true) {}
    JValue local (bool force = false) { return mirror.take (force); }
    void fromControl (const JValue& ops) { for (const auto& o : ops.items) mirror.applyOp (o); mirror.settle(); }
    JValue full() const { return mirror.full(); }
private:
    Mirror mirror;
};

// ---- Un control ----------------------------------------------------------------------------------------------------------
class Control
{
public:
    explicit Control (Model& m) : model (m), mirror (m) { confirm(); }

    // El que ha canviat aquí des de l'última vegada, per enviar-ho: { "seq": n, "ops": [...] } (Null: res)
    JValue outgoing (bool force = false)
    {
        JValue ops = mirror.take (force);
        if (ops.items.empty()) return {};
        pending.push_back ({ ++seq, ops });
        JValue m = object();
        m.members.emplace_back ("seq", number (seq));
        m.members.emplace_back ("ops", std::move (ops));
        return m;
    }
    // El motor ja ha aplicat fins a la n: passen a confirmades
    void acked (uint32_t n)
    {
        while (! pending.empty() && pending.front().first <= n)
        {
            for (const auto& o : pending.front().second.items) applyConfirmed (o);
            pending.pop_front();
        }
    }
    bool waiting() const { return ! pending.empty(); }
    uint32_t lastSeq() const { return seq; }

    // Les ops que arriben del motor (d'un altre control o del motor), en l'ordre del motor. Abans, outgoing() (i enviar-ho)
    void incoming (const JValue& ops)
    {
        if (ops.items.empty()) return;
        bool show = false;
        for (const auto& o : ops.items) { applyConfirmed (o); show |= treeOf (o) == "s"; }
        if (pending.empty())
        {
            for (const auto& o : ops.items) mirror.applyOp (o);
            mirror.settle();
            return;
        }
        rebuild (show);
    }
    // El xou sencer (en connectar-se). ackSeq: l'última op nostra que el motor ja hi té; les de després s'hi tornen a
    // aplicar (el motor les aplicarà)
    void full (const JValue& f, uint32_t ackSeq)
    {
        while (! pending.empty() && pending.front().first <= ackSeq) pending.pop_front();
        if (const JValue* r = f.child ("r")) cRoot = *r;
        if (const JValue* sh = f.child ("s")) cShow = *sh;
        cSolos.clear();
        if (const JValue* so = f.child ("solos")) for (const auto& x : so->items) cSolos.push_back ((int) x.number());
        rebuild (true);
    }

private:
    Model& model;
    Mirror mirror;                                   // la base: el que ja s'ha enviat (per treure els canvis d'aquí)
    JValue cRoot, cShow;                             // el que ha confirmat el motor
    std::vector<int> cSolos;
    uint32_t seq = 0;
    std::deque<std::pair<uint32_t, JValue>> pending;

    void confirm() { cRoot = model.tree(); cShow = model.show(); cSolos = model.soloed(); }
    void applyConfirmed (const JValue& o)
    {
        const std::string t = treeOf (o);
        if (t == "r") apply (cRoot, o);
        else if (t == "s") apply (cShow, o);
        else if (t == "solos" && kindOf (o) == "s" && o.items.size() >= 3)
        {
            cSolos.clear();
            for (const auto& x : o.items[2].items) cSolos.push_back ((int) x.number());
        }
    }
    // El model = el confirmat i les nostres ops per confirmar (show: també les escenes)
    void rebuild (bool show)
    {
        for (const auto& [n, mine] : pending) for (const auto& x : mine.items) show |= treeOf (x) == "s";
        model.tree() = cRoot;
        if (show) model.show() = cShow;
        std::vector<int> solos = cSolos;
        for (const auto& [n, mine] : pending)
            for (const auto& x : mine.items)
            {
                const std::string t = treeOf (x);
                if (t == "r") apply (model.tree(), x);
                else if (t == "s") apply (model.show(), x);
                else if (t == "solos" && kindOf (x) == "s" && x.items.size() >= 3)
                {
                    solos.clear();
                    for (const auto& i : x.items[2].items) solos.push_back ((int) i.number());
                }
            }
        model.remoteChanged (show);
        model.setSoloed (solos);
        mirror.reset();
    }
};

} // namespace mixer::sync
