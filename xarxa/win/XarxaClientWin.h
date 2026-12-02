// win/XarxaClientWin.h - Parlar amb la xarxa des d'una app, a Windows (vegeu XarxaClient.h, que l'inclou): amb la
// memòria compartida (XarxaWin.h), oberta la primera vegada que cal i fins que l'app plega. La feina és a
// XarxaClientWin.cpp (sense <windows.h> aquí: el gestor és de JUCE).
//   - Les targetes de l'ordinador les diu el servei (l'estat del servei: ServiceState::hardware): a Windows, saber els
//     canals d'un ASIO vol dir obrir-lo, i molts només admeten un programa alhora.
//   - Les fonts de rellotge de les targetes no es poden triar d'aquí (cada ASIO té el seu tauler).
#pragma once
#include "../Xarxa.h"
#include <cstdint>
#include <string>
#include <vector>

namespace xarxa::client {

bool available();                       // l'ASIO CLM és instal·lat i la xarxa és oberta (si no hi era, l'obre)
bool getConfig (Config& c);
bool getState (State& s);
bool setConfig (const Config& c);       // (la desa)
bool setLock (const Lock& l);
bool setService (const ServiceState& s);
bool getService (ServiceState& s);
double now();                           // (segons: l'hora de ServiceState::time)
std::string processName (int pid);      // l'executable sense ".exe" ("" si no hi és)

struct Hardware { std::string uid, name; int inputs = 0, outputs = 0; };     // (-1 canals: no se sap)
std::vector<Hardware> hardware();       // les que diu el servei (si no és engegat, cap)

struct ClockSource { uint32_t id = 0; std::string name; bool current = false; };
inline std::vector<ClockSource> clockSources (const std::string&) { return {}; }
inline bool setClockSource (const std::string&, uint32_t) { return false; }

} // namespace xarxa::client
