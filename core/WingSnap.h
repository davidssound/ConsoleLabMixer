// WingSnap.h - Memòries (snapshots) de la Behringer WING: fitxers .snap de WING Edit / la taula.
//
// Un .snap és JSON compacte: {"type":"snapshot.8","creator":"WING Edit",...,"ae_data":{...},"ce_data":{...}}
//   ae_data = motor d'àudio (cfg, io, ch 1-40, aux 1-8, bus 1-16, main 1-4, mtx 1-8, dca 1-16, mgrp 1-8, fx 1-16...)
//   ce_data = superfície de control (capes, usuari, GPIO, safes, DAW, MIDI...)
//
// Per poder tornar a desar un fitxer que la WING obri sense problemes, es guarda l'arbre SENCER tal com
// ve, amb el text original de cada valor; només es reescriuen els valors que es canvien. Si no es toca
// res, el fitxer desat és idèntic byte a byte a l'original. Els números nous s'escriuen com la WING
// (10 xifres significatives, exponent sense zeros: 7.450580597e-8).
#pragma once
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace wing {

struct JValue
{
    enum Type { Null, Bool, Number, String, Object, Array };
    Type type = Null;
    std::string raw;                                           // text original del valor (escalars)
    std::vector<std::pair<std::string, JValue>> members;       // objecte (en l'ordre del fitxer); la clau, en text cru
    std::vector<JValue> items;                                 // vector

    bool isObject() const { return type == Object; }

    // ---- Lectura ---------------------------------------------------------------------------
    const JValue* child (const std::string& key) const
    {
        for (const auto& m : members) if (m.first == key) return &m.second;
        return nullptr;
    }
    JValue* child (const std::string& key)
    {
        for (auto& m : members) if (m.first == key) return &m.second;
        return nullptr;
    }
    // Camí amb barres: "ae_data/ch/1/fdr"
    const JValue* at (const std::string& path) const
    {
        const JValue* v = this;
        size_t a = 0;
        while (v != nullptr && a <= path.size())
        {
            const size_t b = path.find ('/', a);
            const std::string key = path.substr (a, b == std::string::npos ? std::string::npos : b - a);
            if (! key.empty()) v = v->child (key);
            if (b == std::string::npos) break;
            a = b + 1;
        }
        return v;
    }
    JValue* at (const std::string& path) { return const_cast<JValue*> (static_cast<const JValue*> (this)->at (path)); }
    // Com at(), però crea els objectes i el valor que faltin (al final de cada objecte, com fa la WING)
    JValue* make (const std::string& path)
    {
        JValue* v = this;
        size_t a = 0;
        while (a <= path.size())
        {
            const size_t b = path.find ('/', a);
            const std::string key = path.substr (a, b == std::string::npos ? std::string::npos : b - a);
            if (! key.empty())
            {
                if (v->type != Object) { v->type = Object; v->raw.clear(); }
                JValue* c = v->child (key);
                if (c == nullptr) { v->members.emplace_back (key, JValue()); c = &v->members.back().second; }
                v = c;
            }
            if (b == std::string::npos) break;
            a = b + 1;
        }
        return v;
    }

    double number (double def = 0.0) const { return type == Number ? std::strtod (raw.c_str(), nullptr) : (type == Bool ? (raw == "true") : def); }
    bool boolean (bool def = false) const { return type == Bool ? raw == "true" : (type == Number ? number() != 0.0 : def); }
    std::string str() const
    {
        if (type != String || raw.size() < 2) return {};
        std::string out;
        for (size_t i = 1; i + 1 < raw.size(); ++i)
        {
            char c = raw[i];
            if (c == '\\' && i + 2 < raw.size())
            {
                const char e = raw[++i];
                switch (e)
                {
                    case 'n': c = '\n'; break;
                    case 't': c = '\t'; break;
                    case 'r': c = '\r'; break;
                    case 'b': c = '\b'; break;
                    case 'f': c = '\f'; break;
                    case 'u':
                    {
                        const unsigned cp = (unsigned) std::strtoul (raw.substr (i + 1, 4).c_str(), nullptr, 16);
                        i += 4;
                        if (cp < 0x80) out += (char) cp;
                        else if (cp < 0x800) { out += (char) (0xC0 | (cp >> 6)); out += (char) (0x80 | (cp & 0x3F)); }
                        else { out += (char) (0xE0 | (cp >> 12)); out += (char) (0x80 | ((cp >> 6) & 0x3F)); out += (char) (0x80 | (cp & 0x3F)); }
                        continue;
                    }
                    default: c = e; break;
                }
            }
            out += c;
        }
        return out;
    }

    // ---- Escriptura (només el valor que canvia) -------------------------------------------
    static std::string formatNumber (double v)
    {
        char b[40];
        std::snprintf (b, sizeof (b), "%.10g", v);
        std::string s (b);
        const auto e = s.find ('e');                        // "e-08" -> "e-8", "e+05" -> "e+5" (com la WING)
        if (e != std::string::npos)
        {
            size_t d = e + 1;
            if (d < s.size() && (s[d] == '-' || s[d] == '+')) ++d;
            while (d + 1 < s.size() && s[d] == '0') s.erase (d, 1);
        }
        if (s == "-0") s = "0";
        return s;
    }
    void setNumber (double v) { type = Number; raw = formatNumber (v); }
    void setBool (bool b)     { type = Bool; raw = b ? "true" : "false"; }
    void setString (const std::string& s)
    {
        type = String;
        raw = "\"";
        for (unsigned char c : s)
        {
            if (c == '"' || c == '\\') { raw += '\\'; raw += (char) c; }
            else if (c < 0x20) { char b[8]; std::snprintf (b, sizeof (b), "\\u%04x", c); raw += b; }
            else raw += (char) c;
        }
        raw += '"';
    }
};

// ---- Lectura i escriptura del text -----------------------------------------------------------
class Parser
{
public:
    explicit Parser (const std::string& t) : s (t) {}

    bool parse (JValue& out)
    {
        pos = 0;
        ws();
        if (! value (out)) return false;
        ws();
        return pos == s.size();
    }
    std::string error;

private:
    const std::string& s;
    size_t pos = 0;

    void ws() { while (pos < s.size() && (s[pos] == ' ' || s[pos] == '\n' || s[pos] == '\r' || s[pos] == '\t')) ++pos; }
    bool fail (const char* what) { error = std::string (what) + " a la posició " + std::to_string (pos); return false; }

    bool stringToken (std::string& raw)
    {
        if (pos >= s.size() || s[pos] != '"') return fail ("s'esperava un text");
        const size_t a = pos++;
        while (pos < s.size() && s[pos] != '"') { if (s[pos] == '\\') ++pos; ++pos; }
        if (pos >= s.size()) return fail ("text sense tancar");
        ++pos;
        raw = s.substr (a, pos - a);
        return true;
    }

    bool value (JValue& v)
    {
        ws();
        if (pos >= s.size()) return fail ("final inesperat");
        const char c = s[pos];
        if (c == '{')
        {
            v.type = JValue::Object;
            ++pos; ws();
            if (pos < s.size() && s[pos] == '}') { ++pos; return true; }
            while (true)
            {
                std::string key;
                ws();
                if (! stringToken (key)) return false;
                ws();
                if (pos >= s.size() || s[pos] != ':') return fail ("s'esperava ':'");
                ++pos;
                JValue child;
                if (! value (child)) return false;
                JValue tmp; tmp.raw = key; tmp.type = JValue::String;
                v.members.emplace_back (tmp.str(), std::move (child));
                ws();
                if (pos < s.size() && s[pos] == ',') { ++pos; continue; }
                if (pos < s.size() && s[pos] == '}') { ++pos; return true; }
                return fail ("s'esperava ',' o '}'");
            }
        }
        if (c == '[')
        {
            v.type = JValue::Array;
            ++pos; ws();
            if (pos < s.size() && s[pos] == ']') { ++pos; return true; }
            while (true)
            {
                JValue item;
                if (! value (item)) return false;
                v.items.push_back (std::move (item));
                ws();
                if (pos < s.size() && s[pos] == ',') { ++pos; continue; }
                if (pos < s.size() && s[pos] == ']') { ++pos; return true; }
                return fail ("s'esperava ',' o ']'");
            }
        }
        if (c == '"') { v.type = JValue::String; return stringToken (v.raw); }
        const size_t a = pos;
        while (pos < s.size() && std::strchr (",}] \n\r\t", s[pos]) == nullptr) ++pos;
        v.raw = s.substr (a, pos - a);
        if (v.raw == "true" || v.raw == "false") v.type = JValue::Bool;
        else if (v.raw == "null") v.type = JValue::Null;
        else if (! v.raw.empty() && (std::isdigit ((unsigned char) v.raw[0]) || v.raw[0] == '-')) v.type = JValue::Number;
        else return fail ("valor desconegut");
        return true;
    }
};

inline void writeKey (std::string& out, const std::string& key)
{
    JValue k; k.setString (key);
    out += k.raw;
}

inline void serialize (const JValue& v, std::string& out)
{
    switch (v.type)
    {
        case JValue::Object:
        {
            out += '{';
            bool first = true;
            for (const auto& m : v.members)
            {
                if (! first) out += ',';
                first = false;
                writeKey (out, m.first);
                out += ':';
                serialize (m.second, out);
            }
            out += '}';
            break;
        }
        case JValue::Array:
        {
            out += '[';
            for (size_t i = 0; i < v.items.size(); ++i) { if (i) out += ','; serialize (v.items[i], out); }
            out += ']';
            break;
        }
        default: out += v.raw; break;
    }
}

inline std::string serialize (const JValue& v) { std::string out; out.reserve (300000); serialize (v, out); return out; }

// Amb salts de línia i sagnat (com JSON.stringify (x, null, 2)): el format de WING Edit 3.x ("clau": valor, CRLF)
inline void serializePretty (const JValue& v, std::string& out, const std::string& eol, int indent, int depth)
{
    auto pad = [&] (int d) { out.append ((size_t) (indent * d), ' '); };
    switch (v.type)
    {
        case JValue::Object:
        {
            if (v.members.empty()) { out += "{}"; break; }
            out += '{';
            bool first = true;
            for (const auto& m : v.members)
            {
                if (! first) out += ',';
                first = false;
                out += eol; pad (depth + 1);
                writeKey (out, m.first);
                out += ": ";
                serializePretty (m.second, out, eol, indent, depth + 1);
            }
            out += eol; pad (depth); out += '}';
            break;
        }
        case JValue::Array:
        {
            if (v.items.empty()) { out += "[]"; break; }
            out += '[';
            for (size_t i = 0; i < v.items.size(); ++i)
            {
                if (i) out += ',';
                out += eol; pad (depth + 1);
                serializePretty (v.items[i], out, eol, indent, depth + 1);
            }
            out += eol; pad (depth); out += ']';
            break;
        }
        default: out += v.raw; break;
    }
}

// ---- Una memòria de la WING ------------------------------------------------------------------
struct Snapshot
{
    JValue root;
    std::string error;
    // El format del fitxer, per desar-lo igual: compacte (WING Edit 1.x) o amb salts de línia i sagnat (WING Edit 3.x)
    bool pretty = false;
    std::string eol = "\r\n", tail;
    int indent = 2;

    bool load (const std::string& text)
    {
        root = JValue();
        Parser p (text);
        if (! p.parse (root)) { error = p.error; return false; }
        if (! root.isObject() || root.child ("ae_data") == nullptr) { error = "no és una memòria de la WING (falta ae_data)"; return false; }
        error.clear();
        // el format: si després de la primera { hi ha un salt de línia, és el format amb sagnat
        pretty = false; tail.clear();
        const size_t b = text.find ('{');
        if (b != std::string::npos && b + 1 < text.size() && (text[b + 1] == '\n' || text[b + 1] == '\r'))
        {
            pretty = true;
            eol = text.compare (b + 1, 2, "\r\n") == 0 ? "\r\n" : "\n";
            size_t i = b + 1 + eol.size(), n = 0;
            while (i + n < text.size() && text[i + n] == ' ') ++n;
            indent = n > 0 ? (int) n : 2;
        }
        const size_t e = text.find_last_not_of (" \t\r\n");
        if (e != std::string::npos) tail = text.substr (e + 1);          // el que hi ha després de l'última }
        return true;
    }
    std::string save() const
    {
        std::string out;
        if (! pretty) out = serialize (root);
        else { out.reserve (1000000); serializePretty (root, out, eol, indent, 0); }
        return out + tail;
    }

    std::string type() const    { const auto* v = root.child ("type");    return v ? v->str() : std::string(); }
    std::string creator() const { const auto* v = root.child ("creator"); return v ? v->str() : std::string(); }
    std::string version() const { const auto* v = root.child ("creator_vers"); return v ? v->str() : std::string(); }

    const JValue* ae (const std::string& path) const { return root.at ("ae_data/" + path); }
    JValue* ae (const std::string& path)             { return root.at ("ae_data/" + path); }

    // Comptes de l'estructura (el que hi hagi al fitxer)
    int count (const std::string& section) const
    {
        const auto* v = ae (section);
        return v != nullptr && v->isObject() ? (int) v->members.size() : 0;
    }
};

} // namespace wing
