// win/XarxaWin.h - La xarxa a Windows: el que necessiten del sistema l'ASIO (XarxaAsio.cpp), el servei de les targetes,
// el gestor i l'eina clmxarxa. La feina és a XarxaWin.cpp: aquesta capçalera no porta <windows.h> (les seves macros topen
// amb JUCE).
//   - Net: la memòria compartida de la xarxa (XarxaComu.h) i el seu mutex. El primer que l'obre la prepara amb la
//     configuració desada (%APPDATA%\Console Lab\Xarxa\xarxa.json); qui canvia la configuració, la desa. La tenen oberta
//     tots els que fan servir la xarxa; quan l'últim la tanca, desapareix (la configuració, al disc).
//   - L'hora del sistema (QueryPerformanceCounter), els processos (el nom de l'executable; si encara hi són), el fil en
//     temps real (MMCSS, "Pro Audio") i Ticker: esperar fins a una hora precisa (el ritme de la xarxa).
// Els noms de la memòria i del mutex són de la sessió de l'usuari (Local\), i porten la versió de la disposició.
#pragma once
#include "../XarxaComu.h"
#include <atomic>
#include <string>

namespace xarxa::win {

// El CLSID de l'ASIO CLM (el COM el registra a HKCR\CLSID, i HKLM\SOFTWARE\ASIO\CLM hi apunta): {A54F5408-E258-42E4-BE68-E8BB09EC871B}
struct Guid { uint32_t a; uint16_t b, c; uint8_t d[8]; };
inline constexpr Guid kAsioClsid { 0xA54F5408, 0xE258, 0x42E4, { 0xBE, 0x68, 0xE8, 0xBB, 0x09, 0xEC, 0x87, 0x1B } };
inline constexpr const char* kAsioName = "CLM";                         // el nom de l'ASIO (el de la clau del registre)
inline constexpr const char* kManagerExe = "Console Lab Xarxa.exe";     // el gestor: l'obre el "tauler" de l'ASIO
inline constexpr long kAsioTimesSelector = 0x434C4D74;                  // ("CLMt") ASIOFuture: les hores de la xarxa del cicle
struct CycleTimes { int64_t input = 0, output = 0; };                   // (les proves: clmxarxa prova)

int64_t ticks();                                    // QueryPerformanceCounter
double ticksPerSecond();
inline double seconds() { return (double) ticks() / ticksPerSecond(); }
uint32_t processId();
uint64_t processCreated (uint32_t pid);             // quan va començar (0: no hi és); 0: aquest procés
bool alive (uint32_t pid, uint64_t created);        // encara hi és (el mateix: un pid es pot repetir)
std::string exeName (uint32_t pid);                 // l'executable sense ".exe" ("reaper"; "" si no hi és); 0: aquest
std::string exePath();                              // el d'aquest procés
std::string moduleDir (const void* address);        // la carpeta del mòdul (l'exe o la DLL) on és aquesta adreça
std::string configPath();                           // %APPDATA%\Console Lab\Xarxa\xarxa.json
bool loadConfig (Config& c);
bool asioInstalled();                               // HKLM\SOFTWARE\ASIO\CLM
bool launch (const std::string& path, const std::string& args = {});   // engega un programa (sense esperar-lo)

// El fil que el crea, en temps real (MMCSS "Pro Audio", com els dels controladors ASIO) mentre existeix
class Realtime
{
public:
    Realtime();
    ~Realtime();
    Realtime (const Realtime&) = delete;
    Realtime& operator= (const Realtime&) = delete;
private:
    void* task = nullptr;
};

class Net
{
public:
    Net() = default;
    ~Net() { close(); }
    Net (const Net&) = delete;
    Net& operator= (const Net&) = delete;

    bool open();                                    // (si ja és oberta, res) false: error()
    void close();
    bool isOpen() const { return shared_ != nullptr; }
    const std::string& error() const { return err; }
    comu::Shared& shared() { return *shared_; }     // (oberta)

    // Amb el mutex (bloqueja: mai des del fil d'àudio). f (comu::Shared&)
    void lock();
    void unlock();
    template <typename F> auto locked (F&& f)
    {
        Guard g (*this);
        return f (*shared_);
    }
    // Una configuració nova: s'aplica (comu::apply) i es desa
    bool setConfig (const Config& c);

private:
    struct Guard
    {
        Net& n;
        explicit Guard (Net& x) : n (x) { n.lock(); }
        ~Guard() { n.unlock(); }
    };
    void* mapping = nullptr;
    void* mutex = nullptr;
    comu::Shared* shared_ = nullptr;
    std::string err;
};

// Esperar fins a una hora del sistema (ticks): dorm amb un temporitzador d'alta resolució i, els últims instants, espera
// activa. Un per fil
class Ticker
{
public:
    Ticker();
    ~Ticker();
    Ticker (const Ticker&) = delete;
    Ticker& operator= (const Ticker&) = delete;
    // false: run ha passat a false. precise: els últims 0,2 ms, espera activa (l'ASIO: qui escriu té un buffer de marge,
    // i amb buffers petits cada dècima compta); si no, només el temporitzador (pot arribar mig mil·lisegon tard)
    bool waitUntil (double host, const std::atomic<bool>& run, bool precise = true);
    void sleep (double seconds);
private:
    void* timer = nullptr;
    bool coarse = false;                            // (sense temporitzador d'alta resolució: Windows 10 anterior al 1803)
};

} // namespace xarxa::win
