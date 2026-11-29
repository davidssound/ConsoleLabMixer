// MultiCard.cpp - Diverses targetes de so a la vegada (vegeu MultiCard.h): l'agregat de CoreAudio.
#include "MultiCard.h"

#if defined (__APPLE__)
#include <CoreAudio/CoreAudio.h>
#include <CoreFoundation/CoreFoundation.h>
#include <algorithm>
#include <cmath>

namespace multicard {
namespace {

AudioObjectPropertyAddress addr (AudioObjectPropertySelector s, AudioObjectPropertyScope sc = kAudioObjectPropertyScopeGlobal)
{
    return { s, sc, kAudioObjectPropertyElementMain };
}
std::string str (CFStringRef s)
{
    if (s == nullptr) return {};
    char buf[512] = {};
    if (! CFStringGetCString (s, buf, sizeof (buf), kCFStringEncodingUTF8)) return {};
    return buf;
}
std::string stringProp (AudioObjectID id, AudioObjectPropertySelector sel)
{
    CFStringRef s = nullptr;
    UInt32 size = sizeof (s);
    const auto a = addr (sel);
    if (AudioObjectGetPropertyData (id, &a, 0, nullptr, &size, &s) != noErr || s == nullptr) return {};
    std::string r = str (s);
    CFRelease (s);
    return r;
}
int channels (AudioObjectID id, AudioObjectPropertyScope scope)
{
    const auto a = addr (kAudioDevicePropertyStreamConfiguration, scope);
    UInt32 size = 0;
    if (AudioObjectGetPropertyDataSize (id, &a, 0, nullptr, &size) != noErr || size == 0) return 0;
    std::vector<char> mem (size);
    auto* bl = reinterpret_cast<AudioBufferList*> (mem.data());
    if (AudioObjectGetPropertyData (id, &a, 0, nullptr, &size, bl) != noErr) return 0;
    int n = 0;
    for (UInt32 i = 0; i < bl->mNumberBuffers; ++i) n += (int) bl->mBuffers[i].mNumberChannels;
    return n;
}
std::vector<AudioObjectID> devices()
{
    const auto a = addr (kAudioHardwarePropertyDevices);
    UInt32 size = 0;
    if (AudioObjectGetPropertyDataSize (kAudioObjectSystemObject, &a, 0, nullptr, &size) != noErr) return {};
    std::vector<AudioObjectID> ids (size / sizeof (AudioObjectID));
    if (AudioObjectGetPropertyData (kAudioObjectSystemObject, &a, 0, nullptr, &size, ids.data()) != noErr) return {};
    return ids;
}
AudioObjectID find (const std::string& uid)
{
    for (auto id : devices()) if (stringProp (id, kAudioDevicePropertyDeviceUID) == uid) return id;
    return kAudioObjectUnknown;
}
CFStringRef cf (const std::string& s) { return CFStringCreateWithCString (kCFAllocatorDefault, s.c_str(), kCFStringEncodingUTF8); }
// Que el HAL publiqui els canvis (un agregat nou triga una mica a tenir els canals)
void settle (double seconds) { CFRunLoopRunInMode (kCFRunLoopDefaultMode, seconds, false); }

} // namespace

std::vector<Device> list()
{
    std::vector<Device> out;
    for (auto id : devices())
    {
        UInt32 transport = 0, size = sizeof (transport);
        const auto t = addr (kAudioDevicePropertyTransportType);
        AudioObjectGetPropertyData (id, &t, 0, nullptr, &size, &transport);
        if (transport == kAudioDeviceTransportTypeAggregate) continue;
        Device d;
        d.uid = stringProp (id, kAudioDevicePropertyDeviceUID);
        d.name = stringProp (id, kAudioObjectPropertyName);
        d.ins = channels (id, kAudioObjectPropertyScopeInput);
        d.outs = channels (id, kAudioObjectPropertyScopeOutput);
        Float64 r = 0; size = sizeof (r);
        const auto ra = addr (kAudioDevicePropertyNominalSampleRate);
        if (AudioObjectGetPropertyData (id, &ra, 0, nullptr, &size, &r) == noErr) d.rate = r;
        if (! d.uid.empty() && (d.ins > 0 || d.outs > 0)) out.push_back (d);
    }
    return out;
}

bool exists() { return find (kUid) != kAudioObjectUnknown; }

std::vector<std::string> order (const char* aggUid)
{
    const AudioObjectID agg = find (aggUid);
    if (agg == kAudioObjectUnknown) return {};
    const auto a = addr (kAudioAggregateDevicePropertyActiveSubDeviceList);
    UInt32 size = 0;
    if (AudioObjectGetPropertyDataSize (agg, &a, 0, nullptr, &size) != noErr || size == 0) return {};
    std::vector<AudioObjectID> ids (size / sizeof (AudioObjectID));
    if (AudioObjectGetPropertyData (agg, &a, 0, nullptr, &size, ids.data()) != noErr) return {};
    std::vector<std::string> out;
    for (auto id : ids) out.push_back (stringProp (id, kAudioDevicePropertyDeviceUID));
    return out;
}

bool setRate (const std::string& deviceUid, double rate)
{
    const AudioObjectID id = find (deviceUid);
    if (id == kAudioObjectUnknown || rate <= 0) return false;
    const auto ra = addr (kAudioDevicePropertyNominalSampleRate);
    Float64 now = 0; UInt32 size = sizeof (now);
    if (AudioObjectGetPropertyData (id, &ra, 0, nullptr, &size, &now) == noErr && std::abs (now - rate) < 0.5) return true;
    // la pot fer? (les freqüències que diu la targeta: valors o franges)
    bool can = false;
    const auto av = addr (kAudioDevicePropertyAvailableNominalSampleRates);
    if (AudioObjectGetPropertyDataSize (id, &av, 0, nullptr, &size) == noErr && size > 0)
    {
        std::vector<AudioValueRange> rs (size / sizeof (AudioValueRange));
        if (AudioObjectGetPropertyData (id, &av, 0, nullptr, &size, rs.data()) == noErr)
            for (const auto& r : rs) can = can || (rate >= r.mMinimum - 0.5 && rate <= r.mMaximum + 0.5);
    }
    Float64 want = rate;
    if (! can || AudioObjectSetPropertyData (id, &ra, 0, nullptr, sizeof (want), &want) != noErr) return false;
    // (el HAL hi arriba una mica després)
    for (int i = 0; i < 20; ++i)
    {
        size = sizeof (now);
        if (AudioObjectGetPropertyData (id, &ra, 0, nullptr, &size, &now) == noErr && std::abs (now - rate) < 0.5) return true;
        settle (0.05);
    }
    return false;
}

int syncRates (double rate, std::vector<std::string>& failed, const char* aggUid)
{
    if (rate <= 0) return 0;
    int changed = 0;
    for (const auto& u : order (aggUid))
    {
        const AudioObjectID id = find (u);
        if (id == kAudioObjectUnknown) continue;
        const auto ra = addr (kAudioDevicePropertyNominalSampleRate);
        Float64 now = 0; UInt32 size = sizeof (now);
        if (AudioObjectGetPropertyData (id, &ra, 0, nullptr, &size, &now) == noErr && std::abs (now - rate) < 0.5) continue;
        if (setRate (u, rate)) ++changed;
        else failed.push_back (stringProp (id, kAudioObjectPropertyName));
    }
    return changed;
}

void destroy (const char* aggUid)
{
    const AudioObjectID id = find (aggUid);
    if (id != kAudioObjectUnknown) { AudioHardwareDestroyAggregateDevice (id); settle (0.1); }
}

bool create (const std::vector<std::string>& uids, const std::string& clock, std::string& err, const char* aggUid)
{
    if (uids.size() < 2) { err = "Calen dues targetes o més."; return false; }
    for (const auto& u : uids) if (find (u) == kAudioObjectUnknown) { err = "No hi ha la targeta " + u + "."; return false; }
    destroy (aggUid);
    const std::string main = std::find (uids.begin(), uids.end(), clock) != uids.end() ? clock : uids.front();

    CFMutableArrayRef subs = CFArrayCreateMutable (kCFAllocatorDefault, 0, &kCFTypeArrayCallBacks);
    for (const auto& u : uids)
    {
        CFMutableDictionaryRef sd = CFDictionaryCreateMutable (kCFAllocatorDefault, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        CFStringRef su = cf (u);
        const int drift = u == main ? 0 : 1;                 // (les que no fan de rellotge corregeixen la deriva)
        CFNumberRef dn = CFNumberCreate (kCFAllocatorDefault, kCFNumberIntType, &drift);
        CFDictionarySetValue (sd, CFSTR (kAudioSubDeviceUIDKey), su);
        CFDictionarySetValue (sd, CFSTR (kAudioSubDeviceDriftCompensationKey), dn);
        CFArrayAppendValue (subs, sd);
        CFRelease (dn); CFRelease (su); CFRelease (sd);
    }
    CFMutableDictionaryRef desc = CFDictionaryCreateMutable (kCFAllocatorDefault, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFStringRef name = cf (aggUid == std::string (kUid) ? kName : kTestName), uid = cf (aggUid), mainUid = cf (main);
    const int one = 1, zero = 0;
    CFNumberRef yes = CFNumberCreate (kCFAllocatorDefault, kCFNumberIntType, &one), no = CFNumberCreate (kCFAllocatorDefault, kCFNumberIntType, &zero);
    CFDictionarySetValue (desc, CFSTR (kAudioAggregateDeviceNameKey), name);
    CFDictionarySetValue (desc, CFSTR (kAudioAggregateDeviceUIDKey), uid);
    CFDictionarySetValue (desc, CFSTR (kAudioAggregateDeviceIsPrivateKey), yes);       // (només el veu l'app)
    CFDictionarySetValue (desc, CFSTR (kAudioAggregateDeviceIsStackedKey), no);
    CFDictionarySetValue (desc, CFSTR (kAudioAggregateDeviceSubDeviceListKey), subs);
    CFDictionarySetValue (desc, CFSTR (kAudioAggregateDeviceMainSubDeviceKey), mainUid);
    AudioObjectID agg = kAudioObjectUnknown;
    const OSStatus st = AudioHardwareCreateAggregateDevice (desc, &agg);
    CFRelease (yes); CFRelease (no); CFRelease (name); CFRelease (uid); CFRelease (mainUid); CFRelease (subs); CFRelease (desc);
    if (st != noErr || agg == kAudioObjectUnknown) { err = "CoreAudio no ha fet l'agregat (error " + std::to_string ((int) st) + ")."; return false; }
    // (el HAL hi posa les targetes una mica després)
    for (int i = 0; i < 20 && channels (agg, kAudioObjectPropertyScopeInput) + channels (agg, kAudioObjectPropertyScopeOutput) == 0; ++i) settle (0.05);
    if (channels (agg, kAudioObjectPropertyScopeInput) + channels (agg, kAudioObjectPropertyScopeOutput) == 0)
    {
        destroy (aggUid);
        err = "L'agregat ha sortit sense canals.";
        return false;
    }
    return true;
}

} // namespace multicard

#else

namespace multicard {
std::vector<Device> list() { return {}; }
bool create (const std::vector<std::string>&, const std::string&, std::string& err, const char*) { err = "Només al Mac."; return false; }
void destroy (const char*) {}
bool exists() { return false; }
std::vector<std::string> order (const char*) { return {}; }
int syncRates (double, std::vector<std::string>&, const char*) { return 0; }
bool setRate (const std::string&, double) { return false; }
} // namespace multicard

#endif
