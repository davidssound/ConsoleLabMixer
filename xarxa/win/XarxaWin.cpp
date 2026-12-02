// win/XarxaWin.cpp - La xarxa a Windows: la memòria compartida, el mutex, l'hora, els processos, el temps real i el
// temporitzador (vegeu XarxaWin.h). Es compila dins l'ASIO, el servei, el gestor i l'eina clmxarxa.
#ifndef NOMINMAX
 #define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
 #define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <mmsystem.h>
#include <avrt.h>
#include <sddl.h>
#include <shellapi.h>
#include "XarxaWin.h"
#include <cstdio>
#include <cwchar>
#include <vector>

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
 #define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

namespace xarxa::win {

namespace {

// (el nom porta la versió de la disposició del bloc: dues versions no es trepitgen)
const std::wstring kMapName = L"Local\\ConsoleLabXarxa." + std::to_wstring (comu::kVersion);
const std::wstring kMutexName = kMapName + L".mutex";

std::wstring wide (const std::string& s)
{
    if (s.empty()) return {};
    const int n = MultiByteToWideChar (CP_UTF8, 0, s.data(), (int) s.size(), nullptr, 0);
    std::wstring w ((size_t) n, L'\0');
    MultiByteToWideChar (CP_UTF8, 0, s.data(), (int) s.size(), w.data(), n);
    return w;
}
std::string utf8 (const std::wstring& w)
{
    if (w.empty()) return {};
    const int n = WideCharToMultiByte (CP_UTF8, 0, w.data(), (int) w.size(), nullptr, 0, nullptr, nullptr);
    std::string s ((size_t) n, '\0');
    WideCharToMultiByte (CP_UTF8, 0, w.data(), (int) w.size(), s.data(), n, nullptr, nullptr);
    return s;
}
// "C:\...\reaper.exe" -> "reaper"
std::string baseName (const std::wstring& path)
{
    std::wstring f = path.substr (path.find_last_of (L"\\/") == std::wstring::npos ? 0 : path.find_last_of (L"\\/") + 1);
    if (f.size() > 4 && _wcsicmp (f.c_str() + f.size() - 4, L".exe") == 0) f.resize (f.size() - 4);
    return utf8 (f);
}
// Tothom de la sessió hi pot entrar, també els programes amb una altra integritat (un DAW obert com a administrador i
// el gestor, sense)
struct Security
{
    SECURITY_ATTRIBUTES sa {};
    PSECURITY_DESCRIPTOR sd = nullptr;
    Security()
    {
        sa.nLength = sizeof (sa);
        sa.bInheritHandle = FALSE;
        if (ConvertStringSecurityDescriptorToSecurityDescriptorW (L"D:(A;;GA;;;WD)S:(ML;;NW;;;LW)", SDDL_REVISION_1, &sd, nullptr)) sa.lpSecurityDescriptor = sd;
    }
    ~Security() { if (sd != nullptr) LocalFree (sd); }
};
std::wstring appData()
{
    wchar_t buf[MAX_PATH] = {};
    const DWORD n = GetEnvironmentVariableW (L"APPDATA", buf, MAX_PATH);
    return n > 0 && n < MAX_PATH ? std::wstring (buf, n) : std::wstring();
}
bool writeFile (const std::wstring& path, const std::string& data)
{
    const std::wstring tmp = path + L".nou";
    HANDLE f = CreateFileW (tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const bool ok = WriteFile (f, data.data(), (DWORD) data.size(), &written, nullptr) && written == (DWORD) data.size();
    CloseHandle (f);
    return ok && MoveFileExW (tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}

} // namespace

int64_t ticks()
{
    LARGE_INTEGER t;
    QueryPerformanceCounter (&t);
    return (int64_t) t.QuadPart;
}
double ticksPerSecond()
{
    static const double f = [] { LARGE_INTEGER x; QueryPerformanceFrequency (&x); return (double) x.QuadPart; }();
    return f;
}
uint32_t processId() { return (uint32_t) GetCurrentProcessId(); }

uint64_t processCreated (uint32_t pid)
{
    HANDLE h = pid == 0 ? GetCurrentProcess() : OpenProcess (PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (h == nullptr) return 0;
    FILETIME created {}, exited {}, kernel {}, user {};
    uint64_t r = 0;
    if (GetProcessTimes (h, &created, &exited, &kernel, &user)) r = ((uint64_t) created.dwHighDateTime << 32) | created.dwLowDateTime;
    if (pid != 0) CloseHandle (h);
    return r;
}
bool alive (uint32_t pid, uint64_t created)
{
    HANDLE h = OpenProcess (PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (h == nullptr) return GetLastError() == ERROR_ACCESS_DENIED;            // (hi és, però no el podem mirar)
    DWORD code = 0;
    FILETIME c {}, e {}, k {}, u {};
    const bool running = GetExitCodeProcess (h, &code) && code == STILL_ACTIVE;
    const bool same = GetProcessTimes (h, &c, &e, &k, &u) && (((uint64_t) c.dwHighDateTime << 32) | c.dwLowDateTime) == created;
    CloseHandle (h);
    return running && same;
}
std::string exeName (uint32_t pid)
{
    if (pid == 0) return baseName (wide (exePath()));
    HANDLE h = OpenProcess (PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (h == nullptr) return {};
    wchar_t buf[MAX_PATH * 2] = {};
    DWORD n = MAX_PATH * 2;
    const bool ok = QueryFullProcessImageNameW (h, 0, buf, &n) != 0;
    CloseHandle (h);
    return ok ? baseName (std::wstring (buf, n)) : std::string();
}
std::string exePath()
{
    wchar_t buf[MAX_PATH * 2] = {};
    const DWORD n = GetModuleFileNameW (nullptr, buf, MAX_PATH * 2);
    return utf8 (std::wstring (buf, n));
}
std::string moduleDir (const void* address)
{
    HMODULE m = nullptr;
    if (! GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR) address, &m)) return {};
    wchar_t buf[MAX_PATH * 2] = {};
    const DWORD n = GetModuleFileNameW (m, buf, MAX_PATH * 2);
    std::wstring p (buf, n);
    const auto slash = p.find_last_of (L"\\/");
    return utf8 (slash == std::wstring::npos ? std::wstring() : p.substr (0, slash));
}
std::string configPath()
{
    const std::wstring a = appData();
    return a.empty() ? std::string() : utf8 (a + L"\\Console Lab\\Xarxa\\xarxa.json");
}
bool loadConfig (Config& c)
{
    const std::wstring path = wide (configPath());
    if (path.empty()) return false;
    HANDLE f = CreateFileW (path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size {};
    std::string data;
    if (GetFileSizeEx (f, &size) && size.QuadPart > 0 && size.QuadPart < comu::kConfigSize)
    {
        data.resize ((size_t) size.QuadPart);
        DWORD got = 0;
        if (! ReadFile (f, data.data(), (DWORD) data.size(), &got, nullptr)) got = 0;
        data.resize (got);
    }
    CloseHandle (f);
    return text::fromText (data, c);
}
bool asioInstalled()
{
    HKEY k = nullptr;
    const std::wstring key = L"SOFTWARE\\ASIO\\" + wide (kAsioName);
    if (RegOpenKeyExW (HKEY_LOCAL_MACHINE, key.c_str(), 0, KEY_READ | KEY_WOW64_64KEY, &k) != ERROR_SUCCESS) return false;
    RegCloseKey (k);
    return true;
}
bool launch (const std::string& path, const std::string& args)
{
    const auto r = (INT_PTR) ShellExecuteW (nullptr, L"open", wide (path).c_str(), args.empty() ? nullptr : wide (args).c_str(), nullptr, SW_SHOWNORMAL);
    return r > 32;
}

// ---- El temps real ----
Realtime::Realtime()
{
    DWORD index = 0;
    task = AvSetMmThreadCharacteristicsW (L"Pro Audio", &index);
    if (task != nullptr) AvSetMmThreadPriority ((HANDLE) task, AVRT_PRIORITY_HIGH);
    else SetThreadPriority (GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
}
Realtime::~Realtime()
{
    if (task != nullptr) AvRevertMmThreadCharacteristics ((HANDLE) task);
}

// ---- La memòria compartida ----
bool Net::open()
{
    if (shared_ != nullptr) return true;
    err.clear();
    Security sec;
    mutex = CreateMutexW (&sec.sa, FALSE, kMutexName.c_str());
    if (mutex == nullptr) { err = "no es pot crear el mutex de la xarxa (error " + std::to_string (GetLastError()) + ")"; return false; }
    lock();
    const auto size = (uint64_t) comu::kSize;
    mapping = CreateFileMappingW (INVALID_HANDLE_VALUE, &sec.sa, PAGE_READWRITE, (DWORD) (size >> 32), (DWORD) (size & 0xFFFFFFFFu), kMapName.c_str());
    void* view = mapping != nullptr ? MapViewOfFile (mapping, FILE_MAP_ALL_ACCESS, 0, 0, (SIZE_T) size) : nullptr;
    bool ok = view != nullptr;
    if (! ok) err = "no es pot obrir la memòria de la xarxa (error " + std::to_string (GetLastError()) + ")";
    else
    {
        Config saved;
        loadConfig (saved);
        ok = comu::attach (view, saved, (double) ticks(), ticksPerSecond());
        if (! ok) err = "la xarxa la té oberta un programa amb una altra versió de CLM (tanca'l i torna-ho a provar)";
    }
    if (ok) shared_ = (comu::Shared*) view;
    ReleaseMutex ((HANDLE) mutex);
    if (! ok)
    {
        if (view != nullptr) UnmapViewOfFile (view);
        close();
    }
    return ok;
}
void Net::close()
{
    if (shared_ != nullptr) UnmapViewOfFile (shared_);
    shared_ = nullptr;
    if (mapping != nullptr) CloseHandle ((HANDLE) mapping);
    mapping = nullptr;
    if (mutex != nullptr) CloseHandle ((HANDLE) mutex);
    mutex = nullptr;
}
void Net::lock()
{
    // (WAIT_ABANDONED: un programa ha petat amb el mutex; ara és nostre, i el bloc segueix sent vàlid)
    WaitForSingleObject ((HANDLE) mutex, INFINITE);
}
void Net::unlock() { ReleaseMutex ((HANDLE) mutex); }

bool Net::setConfig (const Config& c)
{
    if (shared_ == nullptr) return false;
    Guard g (*this);
    const std::string t = comu::apply (*shared_, c, (double) ticks(), ticksPerSecond());
    if (t.empty()) return false;
    const std::wstring a = appData();
    if (! a.empty())
    {
        CreateDirectoryW ((a + L"\\Console Lab").c_str(), nullptr);
        CreateDirectoryW ((a + L"\\Console Lab\\Xarxa").c_str(), nullptr);
        writeFile (wide (configPath()), t);
    }
    return true;
}

// ---- El temporitzador ----
Ticker::Ticker()
{
    timer = CreateWaitableTimerExW (nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (timer == nullptr)
    {
        timer = CreateWaitableTimerExW (nullptr, nullptr, 0, TIMER_ALL_ACCESS);
        coarse = true;
        timeBeginPeriod (1);
    }
}
Ticker::~Ticker()
{
    if (timer != nullptr) CloseHandle ((HANDLE) timer);
    if (coarse) timeEndPeriod (1);
}
bool Ticker::waitUntil (double host, const std::atomic<bool>& run, bool precise)
{
    const double tps = ticksPerSecond();
    const double margin = precise ? (coarse ? 1.5e-3 : 0.2e-3) * tps : 0.0;     // (els últims instants, espera activa)
    for (;;)
    {
        if (! run.load (std::memory_order_relaxed)) return false;
        const double left = host - (double) ticks();
        if (left <= 0) return true;
        if (left > margin)
        {
            LARGE_INTEGER due;
            due.QuadPart = -(LONGLONG) ((left - margin) / tps * 1.0e7);     // (relatiu, en unitats de 100 ns)
            if (due.QuadPart >= 0) due.QuadPart = -1;
            if (timer != nullptr && SetWaitableTimer ((HANDLE) timer, &due, 0, nullptr, nullptr, FALSE)) WaitForSingleObject ((HANDLE) timer, 50);
            else Sleep (1);
            continue;
        }
        YieldProcessor();
    }
}
void Ticker::sleep (double s)
{
    std::atomic<bool> run { true };
    waitUntil ((double) ticks() + s * ticksPerSecond(), run, false);
}

} // namespace xarxa::win
