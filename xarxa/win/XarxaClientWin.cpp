// win/XarxaClientWin.cpp - Parlar amb la xarxa des d'una app, a Windows (vegeu XarxaClientWin.h).
#include "XarxaClientWin.h"
#include "XarxaWin.h"

namespace xarxa::client {

namespace {
win::Net& net()
{
    static win::Net n;
    return n;
}
bool opened() { return net().open(); }
}

bool available() { return win::asioInstalled() && opened(); }

bool getConfig (Config& c)
{
    if (! opened()) return false;
    c = net().locked ([] (comu::Shared& s) { return comu::config (s); });
    return true;
}
bool getState (State& st)
{
    if (! opened()) return false;
    st = net().locked ([] (comu::Shared& s) { return comu::state (s, (double) win::ticks(), win::ticksPerSecond()); });
    return true;
}
bool setConfig (const Config& c) { return opened() && net().setConfig (c); }
bool setLock (const Lock& l)
{
    if (! opened()) return false;
    return net().locked ([&] (comu::Shared& s) { return comu::follow (s, l, (double) win::ticks(), win::ticksPerSecond()); });
}
bool setService (const ServiceState& v)
{
    if (! opened()) return false;
    return net().locked ([&] (comu::Shared& s) { return comu::setService (s, v); });
}
bool getService (ServiceState& v)
{
    if (! opened()) return false;
    v = net().locked ([] (comu::Shared& s) { return comu::service (s); });
    return true;
}
double now() { return win::seconds(); }
std::string processName (int pid) { return pid > 0 ? win::exeName ((uint32_t) pid) : std::string(); }

std::vector<Hardware> hardware()
{
    std::vector<Hardware> v;
    ServiceState s;
    if (! getService (s) || s.time <= 0 || now() - s.time > 3.0) return v;
    for (const auto& h : s.hardware) v.push_back ({ h.uid, h.name, h.inputs, h.outputs });
    return v;
}

} // namespace xarxa::client
