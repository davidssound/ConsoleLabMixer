// XarxaText.h - La configuració i l'estat del servei de la xarxa (Xarxa.h) com a text (JSON): el que hi ha a la memòria
// compartida de Windows i el que s'hi desa al disc (al Mac, plists: XarxaCF.h). Les mateixes claus que XarxaCF.h, i
// l'estat del servei porta també les targetes de l'ordinador ("hardware"). Sense dependències: les proves el fan servir
// al Mac.
//   Config:       { "rate", "programs": [ { "id", "name" } ], "cards": [ { "uid", "name", "inputs", "outputs" } ],
//                   "master", "devices": [ "programa" ], "routes": [ { "in", "tx", "txch", "rx" } ] }
//   ServiceState: { "time", "cards": [ { "uid", "present", "running", "ratio", "dropouts", "error" } ],
//                   "hardware": [ { "uid", "name", "inputs", "outputs" } ] }
// Els nombres s'escriuen i es llegeixen sense el locale (amb una coma decimal, el text no seria JSON).
#pragma once
#include "Xarxa.h"
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace xarxa::text {

// ---- Escriure ---------------------------------------------------------------------------------------------------
inline void putString (std::string& o, const std::string& s)
{
    o += '"';
    for (const char ch : s)
    {
        const auto u = (unsigned char) ch;
        if (ch == '"') o += "\\\"";
        else if (ch == '\\') o += "\\\\";
        else if (ch == '\n') o += "\\n";
        else if (ch == '\r') o += "\\r";
        else if (ch == '\t') o += "\\t";
        else if (u < 0x20) { char b[8]; std::snprintf (b, sizeof (b), "\\u%04x", (unsigned) u); o += b; }
        else o += ch;                                   // (UTF-8 tal qual)
    }
    o += '"';
}
inline void putNumber (std::string& o, double v)
{
    if (! std::isfinite (v)) v = 0;
    char b[40];
    if (v == std::floor (v) && std::abs (v) < 1.0e15) std::snprintf (b, sizeof (b), "%lld", (long long) v);
    else std::snprintf (b, sizeof (b), "%.17g", v);
    for (char* p = b; *p != 0; ++p) if (*p == ',') *p = '.';     // (el locale)
    o += b;
}
struct Writer
{
    std::string out;
    bool first = true;
    void open (char c) { sep(); out += c; first = true; }
    void close (char c) { out += c; first = false; }
    void key (const char* k) { sep(); putString (out, k); out += ':'; first = true; }
    void str (const std::string& s) { sep(); putString (out, s); }
    void num (double v) { sep(); putNumber (out, v); }
    void boolean (bool v) { sep(); out += v ? "true" : "false"; }
private:
    void sep() { if (! first) out += ','; first = false; }
};

// ---- Llegir -----------------------------------------------------------------------------------------------------
struct Value
{
    enum Type { Null, Bool, Number, String, Array, Object } type = Null;
    bool b = false;
    double n = 0;
    std::string s;
    std::vector<Value> items;                           // (Array; Object: els valors)
    std::vector<std::string> keys;                      // (Object)

    const Value* get (const char* k) const
    {
        if (type != Object) return nullptr;
        for (size_t i = 0; i < keys.size(); ++i) if (keys[i] == k) return &items[i];
        return nullptr;
    }
};
inline double number (const Value* v, double def = 0) { return v != nullptr && v->type == Value::Number ? v->n : def; }
inline std::string string (const Value* v) { return v != nullptr && v->type == Value::String ? v->s : std::string(); }
inline bool boolean (const Value* v) { return v != nullptr && v->type == Value::Bool && v->b; }
template <typename F> void each (const Value* v, F f)
{
    if (v != nullptr && v->type == Value::Array) for (const auto& x : v->items) f (x);
}

class Parser
{
public:
    explicit Parser (const std::string& t) : p (t.data()), e (t.data() + t.size()) {}
    bool parse (Value& v)
    {
        if (! value (v, 0)) return false;
        space();
        return p == e;
    }

private:
    const char* p;
    const char* const e;

    void space() { while (p < e && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) ++p; }
    bool lit (const char* w)
    {
        const char* q = p;
        for (; *w != 0; ++w, ++q) if (q >= e || *q != *w) return false;
        p = q;
        return true;
    }
    bool value (Value& v, int depth)
    {
        if (depth > 32) return false;                   // (un text dolent no ha de buidar la pila)
        space();
        if (p >= e) return false;
        if (*p == '{')
        {
            ++p;
            v.type = Value::Object;
            space();
            if (p < e && *p == '}') { ++p; return true; }
            for (;;)
            {
                std::string k;
                space();
                if (! str (k)) return false;
                space();
                if (p >= e || *p++ != ':') return false;
                Value x;
                if (! value (x, depth + 1)) return false;
                v.keys.push_back (std::move (k));
                v.items.push_back (std::move (x));
                space();
                if (p < e && *p == ',') { ++p; continue; }
                if (p < e && *p == '}') { ++p; return true; }
                return false;
            }
        }
        if (*p == '[')
        {
            ++p;
            v.type = Value::Array;
            space();
            if (p < e && *p == ']') { ++p; return true; }
            for (;;)
            {
                Value x;
                if (! value (x, depth + 1)) return false;
                v.items.push_back (std::move (x));
                space();
                if (p < e && *p == ',') { ++p; continue; }
                if (p < e && *p == ']') { ++p; return true; }
                return false;
            }
        }
        if (*p == '"') { v.type = Value::String; return str (v.s); }
        if (lit ("true")) { v.type = Value::Bool; v.b = true; return true; }
        if (lit ("false")) { v.type = Value::Bool; v.b = false; return true; }
        if (lit ("null")) { v.type = Value::Null; return true; }
        v.type = Value::Number;
        return num (v.n);
    }
    static void utf8 (std::string& o, uint32_t c)
    {
        if (c < 0x80) o += (char) c;
        else if (c < 0x800) { o += (char) (0xC0 | (c >> 6)); o += (char) (0x80 | (c & 0x3F)); }
        else if (c < 0x10000) { o += (char) (0xE0 | (c >> 12)); o += (char) (0x80 | ((c >> 6) & 0x3F)); o += (char) (0x80 | (c & 0x3F)); }
        else { o += (char) (0xF0 | (c >> 18)); o += (char) (0x80 | ((c >> 12) & 0x3F)); o += (char) (0x80 | ((c >> 6) & 0x3F)); o += (char) (0x80 | (c & 0x3F)); }
    }
    bool hex4 (uint32_t& c)
    {
        if (e - p < 4) return false;
        c = 0;
        for (int i = 0; i < 4; ++i, ++p)
        {
            const char h = *p;
            c <<= 4;
            if (h >= '0' && h <= '9') c |= (uint32_t) (h - '0');
            else if (h >= 'a' && h <= 'f') c |= (uint32_t) (h - 'a' + 10);
            else if (h >= 'A' && h <= 'F') c |= (uint32_t) (h - 'A' + 10);
            else return false;
        }
        return true;
    }
    bool str (std::string& o)
    {
        if (p >= e || *p != '"') return false;
        ++p;
        while (p < e && *p != '"')
        {
            if (*p != '\\') { o += *p++; continue; }
            if (++p >= e) return false;
            const char k = *p++;
            if (k == 'n') o += '\n';
            else if (k == 'r') o += '\r';
            else if (k == 't') o += '\t';
            else if (k == 'b') o += '\b';
            else if (k == 'f') o += '\f';
            else if (k == 'u')
            {
                uint32_t c = 0;
                if (! hex4 (c)) return false;
                if (c >= 0xD800 && c < 0xDC00 && e - p >= 6 && p[0] == '\\' && p[1] == 'u')     // (un parell UTF-16)
                {
                    p += 2;
                    uint32_t lo = 0;
                    if (! hex4 (lo)) return false;
                    c = 0x10000 + ((c - 0xD800) << 10) + (lo - 0xDC00);
                }
                utf8 (o, c);
            }
            else o += k;                                // (\" \\ \/)
        }
        if (p >= e) return false;
        ++p;
        return true;
    }
    // Sense strtod (depèn del locale): la mantissa entera i la potència de 10
    bool num (double& v)
    {
        const char* start = p;
        bool neg = false;
        if (p < e && (*p == '-' || *p == '+')) neg = *p++ == '-';
        uint64_t m = 0;
        int exp10 = 0, digits = 0;
        bool any = false;
        for (; p < e && *p >= '0' && *p <= '9'; ++p, any = true)
            if (digits < 18) { m = m * 10 + (uint64_t) (*p - '0'); if (m != 0) ++digits; } else ++exp10;
        if (p < e && *p == '.')
            for (++p; p < e && *p >= '0' && *p <= '9'; ++p, any = true)
                if (digits < 18) { m = m * 10 + (uint64_t) (*p - '0'); if (m != 0) ++digits; --exp10; }
        if (! any) { p = start; return false; }
        if (p < e && (*p == 'e' || *p == 'E'))
        {
            ++p;
            bool eneg = false;
            if (p < e && (*p == '-' || *p == '+')) eneg = *p++ == '-';
            int x = 0;
            bool edig = false;
            for (; p < e && *p >= '0' && *p <= '9'; ++p, edig = true) if (x < 10000) x = x * 10 + (*p - '0');
            if (! edig) return false;
            exp10 += eneg ? -x : x;
        }
        v = (double) m * std::pow (10.0, (double) exp10);
        if (neg) v = -v;
        return true;
    }
};
inline bool parse (const std::string& t, Value& v) { v = {}; return Parser (t).parse (v); }

// ---- La configuració ---------------------------------------------------------------------------------------------
inline std::string toText (const Config& c)
{
    Writer w;
    w.open ('{');
    w.key ("rate"); w.num (c.rate);
    w.key ("programs"); w.open ('[');
    for (const auto& x : c.programs) { w.open ('{'); w.key ("id"); w.str (x.id); w.key ("name"); w.str (x.name); w.close ('}'); }
    w.close (']');
    w.key ("cards"); w.open ('[');
    for (const auto& x : c.cards)
    {
        w.open ('{');
        w.key ("uid"); w.str (x.uid);
        w.key ("name"); w.str (x.name);
        w.key ("inputs"); w.num (x.inputs);
        w.key ("outputs"); w.num (x.outputs);
        w.close ('}');
    }
    w.close (']');
    w.key ("master"); w.str (c.master);
    w.key ("devices"); w.open ('[');
    for (const auto& x : c.devices) w.str (x);
    w.close (']');
    w.key ("routes"); w.open ('[');
    for (const auto& r : c.routes)
    {
        w.open ('{');
        w.key ("in"); w.num (r.in);
        w.key ("tx"); w.str (r.tx);
        w.key ("txch"); w.num (r.txCh);
        if (! r.rx.empty()) { w.key ("rx"); w.str (r.rx); }
        w.close ('}');
    }
    w.close (']');
    w.close ('}');
    return w.out;
}
inline bool fromText (const std::string& t, Config& c)
{
    Value v;
    if (! parse (t, v) || v.type != Value::Object) return false;
    c = {};
    c.rate = number (v.get ("rate"), 48000);
    each (v.get ("programs"), [&] (const Value& e) { c.programs.push_back ({ string (e.get ("id")), string (e.get ("name")) }); });
    each (v.get ("cards"), [&] (const Value& e) {
        c.cards.push_back ({ string (e.get ("uid")), string (e.get ("name")), (int) number (e.get ("inputs")), (int) number (e.get ("outputs")) });
    });
    c.master = string (v.get ("master"));
    each (v.get ("devices"), [&] (const Value& e) { c.devices.push_back (string (&e)); });
    each (v.get ("routes"), [&] (const Value& e) {
        c.routes.push_back ({ (int) number (e.get ("in"), -1), string (e.get ("tx")), (int) number (e.get ("txch")), string (e.get ("rx")) });
    });
    return true;
}

// ---- L'estat del servei ------------------------------------------------------------------------------------------
inline std::string toText (const ServiceState& s)
{
    Writer w;
    w.open ('{');
    w.key ("time"); w.num (s.time);
    w.key ("cards"); w.open ('[');
    for (const auto& x : s.cards)
    {
        w.open ('{');
        w.key ("uid"); w.str (x.uid);
        w.key ("present"); w.boolean (x.present);
        w.key ("running"); w.boolean (x.running);
        w.key ("ratio"); w.num (x.ratio);
        w.key ("dropouts"); w.num (x.dropouts);
        w.key ("error"); w.str (x.error);
        w.close ('}');
    }
    w.close (']');
    w.key ("hardware"); w.open ('[');
    for (const auto& x : s.hardware)
    {
        w.open ('{');
        w.key ("uid"); w.str (x.uid);
        w.key ("name"); w.str (x.name);
        w.key ("inputs"); w.num (x.inputs);
        w.key ("outputs"); w.num (x.outputs);
        w.close ('}');
    }
    w.close (']');
    w.close ('}');
    return w.out;
}
inline bool fromText (const std::string& t, ServiceState& s)
{
    Value v;
    if (! parse (t, v) || v.type != Value::Object) return false;
    s = {};
    s.time = number (v.get ("time"));
    each (v.get ("cards"), [&] (const Value& e) {
        s.cards.push_back ({ string (e.get ("uid")), boolean (e.get ("present")), boolean (e.get ("running")), number (e.get ("ratio"), 1.0),
                             (int) number (e.get ("dropouts")), string (e.get ("error")) });
    });
    each (v.get ("hardware"), [&] (const Value& e) {
        s.hardware.push_back ({ string (e.get ("uid")), string (e.get ("name")), (int) number (e.get ("inputs"), -1), (int) number (e.get ("outputs"), -1) });
    });
    return true;
}

} // namespace xarxa::text
