// XarxaClient.h - Parlar amb la xarxa (Xarxa.h) des d'una app (el gestor, l'eina clmxarxa, el servei): si hi és,
// llegir i escriure la configuració, llegir l'estat, les targetes (i les seves fonts de rellotge), els noms dels
// programes. Al Mac, amb el driver (CoreAudio, el de les apps); a Windows, amb la memòria compartida
// (win/XarxaClientWin.h). La mateixa interfície a tots dos:
//   available(), getConfig, setConfig, getState, getService, setService, setLock, hardware(), clockSources,
//   setClockSource, processName, programName, now()
#pragma once
#include "Xarxa.h"
#include <string>
#include <vector>

#if defined (_WIN32)
 #include "win/XarxaClientWin.h"
#else
#include "XarxaCF.h"
#include <CoreAudio/CoreAudio.h>
#include <libproc.h>

namespace xarxa::client {

inline AudioObjectPropertyAddress addr (AudioObjectPropertySelector s, AudioObjectPropertyScope sc = kAudioObjectPropertyScopeGlobal)
{
    return { s, sc, kAudioObjectPropertyElementMain };
}

// El driver (kAudioObjectUnknown: no és instal·lat, o el coreaudiod no l'ha carregat)
inline AudioObjectID driver()
{
    CFStringRef bid = cf::cfstr (kDriverBundleId);
    AudioObjectID id = kAudioObjectUnknown;
    UInt32 size = sizeof (id);
    const auto a = addr (kAudioHardwarePropertyTranslateBundleIDToPlugIn);
    const OSStatus st = AudioObjectGetPropertyData (kAudioObjectSystemObject, &a, sizeof (bid), &bid, &size, &id);
    CFRelease (bid);
    return st == noErr ? id : kAudioObjectUnknown;
}

// Si el driver hi és (instal·lat, i el coreaudiod l'ha carregat)
inline bool available() { return driver() != kAudioObjectUnknown; }
// L'hora de l'estat del servei (ServiceState::time), en segons
inline double now() { return CFAbsoluteTimeGetCurrent(); }

inline bool getPlist (AudioObjectPropertySelector sel, CFPropertyListRef& out)
{
    out = nullptr;
    const AudioObjectID d = driver();
    if (d == kAudioObjectUnknown) return false;
    UInt32 size = sizeof (out);
    const auto a = addr (sel);
    return AudioObjectGetPropertyData (d, &a, 0, nullptr, &size, &out) == noErr && out != nullptr;
}
inline bool getConfig (Config& c)
{
    CFPropertyListRef p = nullptr;
    if (! getPlist (kPropConfig, p)) return false;
    const bool ok = cf::fromPlist (p, c);
    CFRelease (p);
    return ok;
}
inline bool getState (State& s)
{
    CFPropertyListRef p = nullptr;
    if (! getPlist (kPropState, p)) return false;
    const bool ok = cf::fromPlist (p, s);
    CFRelease (p);
    return ok;
}
// Una propietat pròpia del driver (se'n queda el plist: l'allibera)
inline bool setPlist (AudioObjectPropertySelector sel, CFPropertyListRef p)
{
    const AudioObjectID d = driver();
    OSStatus st = kAudioHardwareBadObjectError;
    if (d != kAudioObjectUnknown)
    {
        const auto a = addr (sel);
        st = AudioObjectSetPropertyData (d, &a, 0, nullptr, sizeof (p), &p);
    }
    CFRelease (p);
    return st == noErr;
}
// La configuració sencera (el driver la valida: vegeu normalize)
inline bool setConfig (const Config& c) { return setPlist (kPropConfig, cf::toPlist (c)); }
// El servei: el rellotge de la targeta mestra i el seu estat
inline bool setLock (const Lock& l) { return setPlist (kPropClock, cf::toPlist (l)); }
inline bool setService (const ServiceState& s) { return setPlist (kPropService, cf::toPlist (s)); }
inline bool getService (ServiceState& s)
{
    CFPropertyListRef p = nullptr;
    if (! getPlist (kPropService, p)) return false;
    const bool ok = cf::fromPlist (p, s);
    CFRelease (p);
    return ok;
}

// Un dispositiu pel seu UID (kAudioObjectUnknown: no hi és)
inline AudioObjectID deviceByUid (const std::string& uid)
{
    CFStringRef u = cf::cfstr (uid);
    AudioObjectID id = kAudioObjectUnknown;
    UInt32 size = sizeof (id);
    const auto a = addr (kAudioHardwarePropertyTranslateUIDToDevice);
    const OSStatus st = AudioObjectGetPropertyData (kAudioObjectSystemObject, &a, sizeof (u), &u, &size, &id);
    CFRelease (u);
    return st == noErr ? id : kAudioObjectUnknown;
}
// Els canals d'un dispositiu en una direcció (la suma dels seus streams)
inline int deviceChannels (AudioObjectID dev, AudioObjectPropertyScope scope)
{
    const auto a = addr (kAudioDevicePropertyStreamConfiguration, scope);
    UInt32 size = 0;
    if (AudioObjectGetPropertyDataSize (dev, &a, 0, nullptr, &size) != noErr || size == 0) return 0;
    std::vector<AudioBufferList> buf (size / sizeof (AudioBufferList) + 1);     // (alineat)
    auto* abl = buf.data();
    if (AudioObjectGetPropertyData (dev, &a, 0, nullptr, &size, abl) != noErr) return 0;
    int n = 0;
    for (UInt32 i = 0; i < abl->mNumberBuffers; ++i) n += (int) abl->mBuffers[i].mNumberChannels;
    return n;
}
inline std::string deviceString (AudioObjectID dev, AudioObjectPropertySelector sel)
{
    CFStringRef s = nullptr;
    UInt32 size = sizeof (s);
    const auto a = addr (sel);
    if (AudioObjectGetPropertyData (dev, &a, 0, nullptr, &size, &s) != noErr || s == nullptr) return {};
    std::string r = cf::string (s);
    CFRelease (s);
    return r;
}
// Les targetes del Mac que poden ser a la xarxa: totes menys els dispositius de la xarxa mateixa
struct Hardware { std::string uid, name; int inputs = 0, outputs = 0; };
inline std::vector<Hardware> hardware()
{
    std::vector<Hardware> v;
    const auto a = addr (kAudioHardwarePropertyDevices);
    UInt32 size = 0;
    if (AudioObjectGetPropertyDataSize (kAudioObjectSystemObject, &a, 0, nullptr, &size) != noErr) return v;
    std::vector<AudioObjectID> ids (size / sizeof (AudioObjectID));
    if (AudioObjectGetPropertyData (kAudioObjectSystemObject, &a, 0, nullptr, &size, ids.data()) != noErr) return v;
    for (auto id : ids)
    {
        Hardware h { deviceString (id, kAudioDevicePropertyDeviceUID), deviceString (id, kAudioObjectPropertyName),
                     deviceChannels (id, kAudioObjectPropertyScopeInput), deviceChannels (id, kAudioObjectPropertyScopeOutput) };
        if (h.uid.empty() || h.uid.rfind (kDeviceUid, 0) == 0) continue;       // (CLM, CLM Targetes i els dispositius propis)
        v.push_back (h);
    }
    return v;
}

// Les fonts de rellotge d'una targeta (les seves: interna, word clock, ADAT, S/PDIF...), com a Configuració d'Àudio
// MIDI. Buida si no se'n pot triar cap (si només en té una o no en diu res)
struct ClockSource { UInt32 id = 0; std::string name; bool current = false; };
inline AudioObjectPropertyScope clockScope (AudioObjectID dev)          // (n'hi ha que la tenen en una direcció)
{
    for (auto sc : { kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyScopeOutput, kAudioObjectPropertyScopeInput })
        if (const auto a = addr (kAudioDevicePropertyClockSource, sc); AudioObjectHasProperty (dev, &a)) return sc;
    return 0;
}
inline std::vector<ClockSource> clockSources (const std::string& uid)
{
    std::vector<ClockSource> v;
    const AudioObjectID dev = deviceByUid (uid);
    const AudioObjectPropertyScope sc = dev != kAudioObjectUnknown ? clockScope (dev) : 0;
    if (sc == 0) return v;
    const auto a = addr (kAudioDevicePropertyClockSources, sc);
    UInt32 size = 0;
    if (AudioObjectGetPropertyDataSize (dev, &a, 0, nullptr, &size) != noErr || size < 2 * sizeof (UInt32)) return v;
    std::vector<UInt32> ids (size / sizeof (UInt32));
    if (AudioObjectGetPropertyData (dev, &a, 0, nullptr, &size, ids.data()) != noErr) return v;
    ids.resize (size / sizeof (UInt32));
    UInt32 cur = 0, cs = sizeof (cur);
    const auto c = addr (kAudioDevicePropertyClockSource, sc);
    const bool known = AudioObjectGetPropertyData (dev, &c, 0, nullptr, &cs, &cur) == noErr;
    const auto n = addr (kAudioDevicePropertyClockSourceNameForIDCFString, sc);
    for (UInt32 id : ids)
    {
        CFStringRef name = nullptr;
        AudioValueTranslation t { &id, sizeof (id), &name, sizeof (name) };
        UInt32 ts = sizeof (t);
        std::string text;
        if (AudioObjectGetPropertyData (dev, &n, 0, nullptr, &ts, &t) == noErr && name != nullptr) { text = cf::string (name); CFRelease (name); }
        v.push_back ({ id, text.empty() ? "Font " + std::to_string (id) : text, known && id == cur });
    }
    return v;
}
inline bool setClockSource (const std::string& uid, UInt32 id)
{
    const AudioObjectID dev = deviceByUid (uid);
    const AudioObjectPropertyScope sc = dev != kAudioObjectUnknown ? clockScope (dev) : 0;
    const auto a = addr (kAudioDevicePropertyClockSource, sc);
    return sc != 0 && AudioObjectSetPropertyData (dev, &a, 0, nullptr, sizeof (id), &id) == noErr;
}

// El dispositiu CLM, tal com el veuen les apps (kAudioObjectUnknown: el driver no hi és)
inline AudioObjectID device()
{
    CFStringRef u = cf::cfstr (kDeviceUid);
    AudioObjectID id = kAudioObjectUnknown;
    UInt32 size = sizeof (id);
    const auto a = addr (kAudioHardwarePropertyTranslateUIDToDevice);
    const OSStatus st = AudioObjectGetPropertyData (kAudioObjectSystemObject, &a, sizeof (u), &u, &size, &id);
    CFRelease (u);
    return st == noErr ? id : kAudioObjectUnknown;
}

// El nom de l'app d'un procés ("/Applications/REAPER.app/Contents/MacOS/REAPER": "REAPER"); "" si no hi és
inline std::string processName (int pid)
{
    char path[PROC_PIDPATHINFO_MAXSIZE] = {};
    if (pid <= 0 || proc_pidpath (pid, path, sizeof (path)) <= 0) return {};
    const std::string p = path;
    if (const auto a = p.find (".app/"); a != std::string::npos)
    {
        const auto s = p.rfind ('/', a);
        return p.substr (s + 1, a - s - 1);
    }
    return p.substr (p.rfind ('/') + 1);
}

} // namespace xarxa::client
#endif

namespace xarxa::client {

// El nom d'un programa: el que li ha posat l'usuari; si no, el de l'app (si és oberta) o el final de l'id
// ("com.cockos.reaper": "reaper"). Les còpies de més ("... #2") el porten al final
inline std::string programName (const std::string& id, const Config& c, const State& s)
{
    if (auto n = c.nameOf (id); ! n.empty()) return n;
    if (isCard (id)) { const Card* k = c.card (cardUid (id)); return k != nullptr ? k->name : cardUid (id); }
    const auto h = id.rfind (" #");
    const std::string copy = h != std::string::npos ? id.substr (h) : std::string();
    for (const auto& cl : s.clients)
        if (cl.program == id)
            if (auto n = processName (cl.pid); ! n.empty()) return n + copy;
    return shortName (id);
}

} // namespace xarxa::client
