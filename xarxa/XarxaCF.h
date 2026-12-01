// XarxaCF.h - La configuració i l'estat de la xarxa (Xarxa.h) com a CFPropertyList: el que viatja entre les apps i el
// driver (les propietats kPropConfig i kPropState) i el que el driver desa. CoreFoundation.
//   Config: { "rate": 48000, "programs": [ { "id", "name" } ], "cards": [ { "uid", "name", "inputs", "outputs" } ],
//             "master": "UID", "devices": [ "programa" ], "routes": [ { "in", "tx", "txch", "rx" } ] }
//   State:  { "rate": 48000, "clients": [ { "program", "pid", "running", "used" } ], "clock": "UID" }
//   Lock:   { "uid", "offset", "sample", "host", "tpf" }
//   ServiceState: { "time", "cards": [ { "uid", "present", "running", "ratio", "dropouts", "error" } ] }
#pragma once
#include "Xarxa.h"
#include <CoreFoundation/CoreFoundation.h>
#include <cstring>

namespace xarxa::cf {

inline CFStringRef cfstr (const std::string& s)
{
    CFStringRef r = CFStringCreateWithCString (kCFAllocatorDefault, s.c_str(), kCFStringEncodingUTF8);
    return r != nullptr ? r : CFSTR ("");
}
inline std::string string (CFTypeRef t)
{
    if (t == nullptr || CFGetTypeID (t) != CFStringGetTypeID()) return {};
    const auto s = (CFStringRef) t;
    if (const char* p = CFStringGetCStringPtr (s, kCFStringEncodingUTF8)) return p;
    const CFIndex n = CFStringGetMaximumSizeForEncoding (CFStringGetLength (s), kCFStringEncodingUTF8) + 1;
    std::string r ((size_t) n, '\0');
    if (! CFStringGetCString (s, r.data(), n, kCFStringEncodingUTF8)) return {};
    r.resize (std::strlen (r.c_str()));
    return r;
}
inline double number (CFTypeRef t, double def = 0)
{
    double v = def;
    if (t != nullptr && CFGetTypeID (t) == CFNumberGetTypeID()) CFNumberGetValue ((CFNumberRef) t, kCFNumberDoubleType, &v);
    return v;
}
inline bool boolean (CFTypeRef t) { return t != nullptr && CFGetTypeID (t) == CFBooleanGetTypeID() && CFBooleanGetValue ((CFBooleanRef) t); }

inline CFMutableDictionaryRef dict() { return CFDictionaryCreateMutable (kCFAllocatorDefault, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks); }
inline CFMutableArrayRef array() { return CFArrayCreateMutable (kCFAllocatorDefault, 0, &kCFTypeArrayCallBacks); }
inline void append (CFMutableArrayRef a, CFTypeRef v) { CFArrayAppendValue (a, v); CFRelease (v); }
// (put es queda el valor: l'allibera)
inline void put (CFMutableDictionaryRef d, const char* key, CFTypeRef v)
{
    CFStringRef k = cfstr (key);
    CFDictionarySetValue (d, k, v);
    CFRelease (k);
    CFRelease (v);
}
inline void put (CFMutableDictionaryRef d, const char* key, double v) { put (d, key, CFNumberCreate (kCFAllocatorDefault, kCFNumberDoubleType, &v)); }
inline void put (CFMutableDictionaryRef d, const char* key, int v) { put (d, key, CFNumberCreate (kCFAllocatorDefault, kCFNumberIntType, &v)); }
inline void put (CFMutableDictionaryRef d, const char* key, const std::string& v) { put (d, key, (CFTypeRef) cfstr (v)); }
inline void put (CFMutableDictionaryRef d, const char* key, bool v) { put (d, key, CFRetain (v ? kCFBooleanTrue : kCFBooleanFalse)); }
inline CFTypeRef get (CFTypeRef d, const char* key)
{
    if (d == nullptr || CFGetTypeID (d) != CFDictionaryGetTypeID()) return nullptr;
    CFStringRef k = cfstr (key);
    CFTypeRef v = CFDictionaryGetValue ((CFDictionaryRef) d, k);
    CFRelease (k);
    return v;
}
template <typename F> void each (CFTypeRef a, F f)
{
    if (a == nullptr || CFGetTypeID (a) != CFArrayGetTypeID()) return;
    for (CFIndex i = 0; i < CFArrayGetCount ((CFArrayRef) a); ++i) f ((CFTypeRef) CFArrayGetValueAtIndex ((CFArrayRef) a, i));
}

inline CFDictionaryRef toPlist (const Config& c)
{
    auto d = dict();
    put (d, "rate", c.rate);
    auto ps = array();
    for (const auto& x : c.programs)
    {
        auto e = dict();
        put (e, "id", x.id);
        put (e, "name", x.name);
        append (ps, e);
    }
    put (d, "programs", ps);
    auto cards = array();
    for (const auto& x : c.cards)
    {
        auto e = dict();
        put (e, "uid", x.uid);
        put (e, "name", x.name);
        put (e, "inputs", x.inputs);
        put (e, "outputs", x.outputs);
        append (cards, e);
    }
    put (d, "cards", cards);
    put (d, "master", c.master);
    auto devs = array();
    for (const auto& x : c.devices) append (devs, cfstr (x));
    put (d, "devices", devs);
    auto routes = array();
    for (const auto& r : c.routes)
    {
        auto e = dict();
        put (e, "in", r.in);
        put (e, "tx", r.tx);
        put (e, "txch", r.txCh);
        if (! r.rx.empty()) put (e, "rx", r.rx);
        append (routes, e);
    }
    put (d, "routes", routes);
    return d;
}
inline bool fromPlist (CFTypeRef p, Config& c)
{
    if (p == nullptr || CFGetTypeID (p) != CFDictionaryGetTypeID()) return false;
    c = {};
    c.rate = number (get (p, "rate"), 48000);
    each (get (p, "programs"), [&] (CFTypeRef e) { c.programs.push_back ({ string (get (e, "id")), string (get (e, "name")) }); });
    each (get (p, "cards"), [&] (CFTypeRef e) {
        c.cards.push_back ({ string (get (e, "uid")), string (get (e, "name")), (int) number (get (e, "inputs")), (int) number (get (e, "outputs")) });
    });
    c.master = string (get (p, "master"));
    each (get (p, "devices"), [&] (CFTypeRef e) { c.devices.push_back (string (e)); });
    each (get (p, "routes"), [&] (CFTypeRef e) {
        c.routes.push_back ({ (int) number (get (e, "in"), -1), string (get (e, "tx")), (int) number (get (e, "txch")), string (get (e, "rx")) });
    });
    return true;
}

inline CFDictionaryRef toPlist (const State& s)
{
    auto d = dict();
    put (d, "rate", s.rate);
    auto cl = array();
    for (const auto& x : s.clients)
    {
        auto e = dict();
        put (e, "program", x.program);
        put (e, "pid", x.pid);
        put (e, "running", x.running);
        put (e, "used", x.used);
        append (cl, e);
    }
    put (d, "clients", cl);
    put (d, "clock", s.clock);
    return d;
}
inline bool fromPlist (CFTypeRef p, State& s)
{
    if (p == nullptr || CFGetTypeID (p) != CFDictionaryGetTypeID()) return false;
    s = {};
    s.rate = number (get (p, "rate"), 48000);
    each (get (p, "clients"), [&] (CFTypeRef e) {
        s.clients.push_back ({ string (get (e, "program")), (int) number (get (e, "pid")), boolean (get (e, "running")), boolean (get (e, "used")) });
    });
    s.clock = string (get (p, "clock"));
    return true;
}

inline CFDictionaryRef toPlist (const Lock& l)
{
    auto d = dict();
    put (d, "uid", l.uid);
    put (d, "offset", l.offset);
    put (d, "sample", l.sample);
    put (d, "host", l.host);
    put (d, "tpf", l.ticksPerFrame);
    return d;
}
inline bool fromPlist (CFTypeRef p, Lock& l)
{
    if (p == nullptr || CFGetTypeID (p) != CFDictionaryGetTypeID()) return false;
    l = {};
    l.uid = string (get (p, "uid"));
    l.offset = number (get (p, "offset"));
    l.sample = number (get (p, "sample"));
    l.host = number (get (p, "host"));
    l.ticksPerFrame = number (get (p, "tpf"));
    return true;
}

inline CFDictionaryRef toPlist (const ServiceState& s)
{
    auto d = dict();
    put (d, "time", s.time);
    auto cards = array();
    for (const auto& x : s.cards)
    {
        auto e = dict();
        put (e, "uid", x.uid);
        put (e, "present", x.present);
        put (e, "running", x.running);
        put (e, "ratio", x.ratio);
        put (e, "dropouts", x.dropouts);
        put (e, "error", x.error);
        append (cards, e);
    }
    put (d, "cards", cards);
    return d;
}
inline bool fromPlist (CFTypeRef p, ServiceState& s)
{
    if (p == nullptr || CFGetTypeID (p) != CFDictionaryGetTypeID()) return false;
    s = {};
    s.time = number (get (p, "time"));
    each (get (p, "cards"), [&] (CFTypeRef e) {
        s.cards.push_back ({ string (get (e, "uid")), boolean (get (e, "present")), boolean (get (e, "running")), number (get (e, "ratio"), 1.0),
                             (int) number (get (e, "dropouts")), string (get (e, "error")) });
    });
    return true;
}

} // namespace xarxa::cf
