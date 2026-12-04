// win/XarxaAsio.cpp - L'ASIO de la xarxa (Windows; vegeu Xarxa.h): "CLM", un controlador ASIO que cada programa carrega
// dins seu (una DLL COM: ConsoleLabXarxa.dll, registrada amb regsvr32 per tools\instal_xarxa.ps1). Tots es troben a la
// memòria compartida (XarxaComu.h, XarxaWin.h): és la xarxa del Mac, però sense el coreaudiod al mig.
//
// Cada programa que l'obre és un client: el seu programa (l'executable) i l'anell de les seves 64 sortides. Les 64
// entrades són les de CLM (les de tothom) o, si el programa té entrades pròpies, les seves.
//
// El ritme: un fil en temps real per programa (MMCSS "Pro Audio") que es desperta a cada múltiple del buffer de l'hora
// de la xarxa (el rellotge del sistema, o el de la targeta mestra, que hi posa el servei). A cada cicle (l'hora N):
//   - les entrades: el que arriba a cada destinació a [N - buffer, N) (l'anell de la seva font: ja hi és);
//   - el programa (bufferSwitch);
//   - les sortides, a l'anell del client, a [N + buffer, N + 2 buffer).
// Així, entre dos programes la latència és la d'un cable (el buffer de sortida d'un i el d'entrada de l'altre), com al
// Mac, i qui escriu té un buffer sencer de marge abans que ningú hi llegeixi.
//
// Els talls: si el programa fa tard i algú llegeix les seves sortides abans que hi siguin (XarxaComu.h: lose), se li
// diu (kAsioOverload, abans del bloc següent): així el programa sap quan s'ha perdut so de debò, i no un bloc que
// només ha trigat una mica més del que dura (la xarxa hi té marge).
//
// La freqüència és la de tota la xarxa: si un programa la canvia (setSampleRate), canvia per a tots, i els altres ASIO
// ho diuen al seu programa (sampleRateDidChange i kAsioResetRequest), que torna a obrir CLM.
//
// Fils: el del programa (init, createBuffers, start...), el d'àudio (el nostre: sense bloquejar ni reservar memòria) i
// un de manteniment (cada 200 ms: la freqüència, que el nostre client encara hi sigui, els processos que han petat).
#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#include <objbase.h>
#include "asiosys.h"
#include "asio.h"
#include "iasiodrv.h"
#include "XarxaWin.h"
#include <atomic>
#include <cmath>
#include <cstring>
#include <new>
#include <thread>
#include <vector>

using namespace xarxa;

namespace {

constexpr long kMinBuffer = 32, kMaxBuffer = 2048, kPreferredBuffer = 256;
static_assert (kMaxBuffer <= comu::kGuard, "el buffer més gran ha de cabre al marge de l'anell");

const GUID kClsid { win::kAsioClsid.a, win::kAsioClsid.b, win::kAsioClsid.c,
                    { win::kAsioClsid.d[0], win::kAsioClsid.d[1], win::kAsioClsid.d[2], win::kAsioClsid.d[3],
                      win::kAsioClsid.d[4], win::kAsioClsid.d[5], win::kAsioClsid.d[6], win::kAsioClsid.d[7] } };
HINSTANCE gModule = nullptr;
std::atomic<long> gObjects { 0 }, gLocks { 0 };

// Els textos que reben els programes van en la pàgina de codis del sistema (no en UTF-8)
void toAnsi (const std::string& s, char* dst, int size)
{
    dst[0] = 0;
    const int n = MultiByteToWideChar (CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    if (n <= 0) return;
    std::wstring w ((size_t) n, L'\0');
    MultiByteToWideChar (CP_UTF8, 0, s.c_str(), -1, w.data(), n);
    if (WideCharToMultiByte (CP_ACP, 0, w.c_str(), -1, dst, size, nullptr, nullptr) == 0) dst[size - 1] = 0;
}
template <typename T> void put64 (T& v, int64_t x)
{
    v.hi = (unsigned long) ((uint64_t) x >> 32);
    v.lo = (unsigned long) ((uint64_t) x & 0xFFFFFFFFu);
}

class Driver final : public IASIO
{
public:
    Driver() { ++gObjects; }
    ~Driver()
    {
        disposeBuffers();
        houseRun = false;
        if (house.joinable()) house.join();
        if (inited) net.locked ([&] (comu::Shared& s) { comu::close (s, slot.load(), gen); });
        net.close();
        --gObjects;
    }

    // ---- IUnknown (els programes demanen la interfície amb el mateix CLSID) ----
    HRESULT STDMETHODCALLTYPE QueryInterface (REFIID riid, void** out) override
    {
        if (out == nullptr) return E_POINTER;
        if (IsEqualIID (riid, IID_IUnknown) || IsEqualIID (riid, kClsid)) { *out = static_cast<IASIO*> (this); AddRef(); return S_OK; }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG) ++refs; }
    ULONG STDMETHODCALLTYPE Release() override
    {
        const long r = --refs;
        if (r == 0) delete this;
        return (ULONG) r;
    }

    // ---- IASIO ----
    ASIOBool init (void*) override
    {
        if (inited) return ASIOTrue;
        if (! net.open()) { error = net.error(); return ASIOFalse; }
        const uint32_t pid = win::processId();
        const uint64_t created = win::processCreated (0);
        const std::string exe = win::exeName (0);
        const int sl = net.locked ([&] (comu::Shared& s) {
            comu::reap (s, win::alive);
            return comu::open (s, pid, created, exe, gen);
        });
        if (sl < 0) { error = "Massa programes amb CLM obert alhora (" + std::to_string (comu::kClients) + ")"; net.close(); return ASIOFalse; }
        slot = sl;
        inited = true;
        comu::Clock c;
        hostRate = comu::clock (net.shared(), c) ? c.rate : 48000;
        houseRun = true;
        house = std::thread ([this] { housekeeping(); });
        return ASIOTrue;
    }
    void getDriverName (char* name) override { std::strcpy (name, win::kAsioName); }
    long getDriverVersion() override { return 1; }
    void getErrorMessage (char* s) override { toAnsi (error.empty() ? std::string ("Cap error") : error, s, 124); }

    ASIOError start() override
    {
        if (callbacks == nullptr) return ASE_NotPresent;
        if (running.load()) return ASE_OK;
        position = 0;
        running = true;
        io = std::thread ([this] { run(); });
        return ASE_OK;
    }
    ASIOError stop() override
    {
        running = false;
        if (io.joinable()) io.join();
        if (liveSlot >= 0 && liveSlot == slot.load()) comu::end (net.shared(), liveSlot);   // (ja no sona: cap tall a comptar)
        liveSlot = -1;
        return ASE_OK;
    }
    ASIOError getChannels (long* ins, long* outs) override
    {
        if (! inited) return ASE_NotPresent;
        if (ins != nullptr) *ins = kInputs;
        if (outs != nullptr) *outs = kChannels;
        return ASE_OK;
    }
    // Com un cable: un buffer d'anada (el que s'escriu sona a la xarxa el cicle següent) i un de tornada
    ASIOError getLatencies (long* in, long* out) override
    {
        const long b = bufSize > 0 ? bufSize : kPreferredBuffer;
        if (in != nullptr) *in = b;
        if (out != nullptr) *out = b;
        return ASE_OK;
    }
    ASIOError getBufferSize (long* minSize, long* maxSize, long* preferred, long* granularity) override
    {
        if (minSize != nullptr) *minSize = kMinBuffer;
        if (maxSize != nullptr) *maxSize = kMaxBuffer;
        if (preferred != nullptr) *preferred = kPreferredBuffer;
        if (granularity != nullptr) *granularity = -1;              // (potències de 2)
        return ASE_OK;
    }
    ASIOError canSampleRate (ASIOSampleRate r) override { return rateOk (r) ? ASE_OK : ASE_NoClock; }
    ASIOError getSampleRate (ASIOSampleRate* r) override
    {
        if (r == nullptr) return ASE_InvalidParameter;
        comu::Clock c;
        if (! inited || ! comu::clock (net.shared(), c)) return ASE_NoClock;
        *r = c.rate;
        return ASE_OK;
    }
    // La de tota la xarxa: canvia per a tots
    ASIOError setSampleRate (ASIOSampleRate r) override
    {
        if (! inited) return ASE_NotPresent;
        if (! rateOk (r)) return ASE_NoClock;
        comu::Clock c;
        if (comu::clock (net.shared(), c) && std::abs (c.rate - r) < 0.5) { hostRate = r; return ASE_OK; }
        Config cfg = net.locked ([] (comu::Shared& s) { return comu::config (s); });
        cfg.rate = r;
        hostRate = r;                                       // (aquest programa ja ho sap)
        return net.setConfig (cfg) ? ASE_OK : ASE_HWMalfunction;
    }
    ASIOError getClockSources (ASIOClockSource* clocks, long* n) override
    {
        if (clocks == nullptr || n == nullptr || *n < 1) return ASE_InvalidParameter;
        clocks[0].index = 0;
        clocks[0].associatedChannel = -1;
        clocks[0].associatedGroup = -1;
        clocks[0].isCurrentSource = ASIOTrue;
        std::strcpy (clocks[0].name, "Xarxa CLM");
        *n = 1;
        return ASE_OK;
    }
    ASIOError setClockSource (long ref) override { return ref == 0 ? ASE_OK : ASE_InvalidParameter; }
    ASIOError getSamplePosition (ASIOSamples* pos, ASIOTimeStamp* ts) override
    {
        if (! running.load()) return ASE_SPNotAdvancing;
        if (pos != nullptr) put64 (*pos, lastPos.load());
        if (ts != nullptr) put64 (*ts, (int64_t) lastSys.load());
        return ASE_OK;
    }
    ASIOError getChannelInfo (ASIOChannelInfo* info) override
    {
        if (info == nullptr || info->channel < 0 || info->channel >= (info->isInput ? kInputs : kChannels)) return ASE_InvalidParameter;
        const int ch = (int) info->channel;
        info->isActive = (info->isInput ? inActive[ch] : outActive[ch]) ? ASIOTrue : ASIOFalse;
        info->channelGroup = 0;
        info->type = ASIOSTFloat32LSB;
        bool own = false;
        if (info->isInput && inited) own = comu::inputBase (net.shared(), net.shared().slots[slot.load()].program.load()) != 0;
        toAnsi (std::string ("CLM ") + (info->isInput ? "IN " : "OUT ") + std::to_string (ch + 1) + (own ? " (pròpia)" : ""), info->name, 32);
        return ASE_OK;
    }
    ASIOError createBuffers (ASIOBufferInfo* infos, long n, long size, ASIOCallbacks* cb) override
    {
        if (! inited || cb == nullptr || infos == nullptr || running.load()) return ASE_InvalidMode;
        if (size < kMinBuffer || size > kMaxBuffer || (size & (size - 1)) != 0) return ASE_InvalidMode;
        disposeBuffers();
        bufSize = size;
        inMem.assign ((size_t) kInputs * 2 * (size_t) size, 0.0f);       // (canal per canal: les dues meitats seguides)
        outMem.assign ((size_t) kChannels * 2 * (size_t) size, 0.0f);
        for (long i = 0; i < n; ++i)
        {
            auto& b = infos[i];
            const int max = b.isInput ? kInputs : kChannels;
            if (b.channelNum < 0 || b.channelNum >= max) { disposeBuffers(); return ASE_InvalidParameter; }
            float* base = (b.isInput ? inMem.data() : outMem.data()) + (size_t) b.channelNum * 2 * (size_t) size;
            b.buffers[0] = base;
            b.buffers[1] = base + size;
            (b.isInput ? inActive : outActive)[b.channelNum] = true;
        }
        comu::Clock c;
        if (comu::clock (net.shared(), c)) hostRate = c.rate;  // (la que el programa acaba de veure)
        callbacks = cb;
        timeInfo = cb->asioMessage != nullptr && cb->asioMessage (kAsioSelectorSupported, kAsioSupportsTimeInfo, nullptr, nullptr) == 1
                && cb->asioMessage (kAsioSupportsTimeInfo, 0, nullptr, nullptr) == 1;
        resetSupported = cb->asioMessage != nullptr && cb->asioMessage (kAsioSelectorSupported, kAsioResetRequest, nullptr, nullptr) == 1;
        overloadSupported = cb->asioMessage != nullptr && cb->asioMessage (kAsioSelectorSupported, kAsioOverload, nullptr, nullptr) == 1;
        return ASE_OK;
    }
    ASIOError disposeBuffers() override
    {
        stop();
        callbacks = nullptr;
        bufSize = 0;
        inMem.clear();
        outMem.clear();
        for (auto& a : inActive) a = false;
        for (auto& a : outActive) a = false;
        return ASE_OK;
    }
    // El tauler: el gestor de la xarxa (al costat de la DLL)
    ASIOError controlPanel() override
    {
        const std::string dir = win::moduleDir ((const void*) &gModule);
        return ! dir.empty() && win::launch (dir + "\\" + win::kManagerExe) ? ASE_OK : ASE_NotPresent;
    }
    ASIOError future (long selector, void* opt) override
    {
        switch (selector)
        {
            case kAsioCanTimeInfo: return ASE_SUCCESS;
            // (avisa dels talls: kAsioOverload. JUCE hi vol ASE_OK, no ASE_SUCCESS: si no, no els compta)
            case kAsioCanReportOverload: return ASE_OK;
            case win::kAsioTimesSelector:
                if (opt == nullptr) return ASE_InvalidParameter;
                *(win::CycleTimes*) opt = { cycleIn.load(), cycleOut.load() };
                return ASE_SUCCESS;
            default: return ASE_NotPresent;
        }
    }
    // (cal que el programa ompli les sortides dins bufferSwitch: no l'oferim, perquè ningú no s'esperi a fer-ho després)
    ASIOError outputReady() override { return ASE_NotPresent; }

private:
    std::atomic<long> refs { 1 };
    win::Net net;
    bool inited = false;
    std::atomic<int> slot { -1 };
    uint64_t gen = 0;
    std::string error;
    // Els buffers (es fan a createBuffers, abans d'engegar; el fil d'àudio només hi llegeix i escriu)
    long bufSize = 0;
    std::vector<float> inMem, outMem;
    bool inActive[kInputs] = {}, outActive[kChannels] = {};
    std::atomic<ASIOCallbacks*> callbacks { nullptr };
    bool timeInfo = false, resetSupported = false, overloadSupported = false;
    std::atomic<double> hostRate { 48000 };                 // la que sap el programa
    // L'àudio
    std::atomic<bool> running { false };
    std::thread io;
    int64_t position = 0;
    int liveSlot = -1;                                      // (el fil d'àudio) el lloc on sonem (comu::begin)
    uint32_t seenTalls = 0;                                 // (el fil d'àudio) els talls ja avisats
    std::atomic<int64_t> lastPos { 0 }, cycleIn { 0 }, cycleOut { 0 };
    std::atomic<uint64_t> lastSys { 0 };
    // El manteniment
    std::atomic<bool> houseRun { false };
    std::thread house;

    // ---- El fil d'àudio ----
    void run()
    {
        win::Realtime rt;
        win::Ticker ticker;
        auto& s = net.shared();
        const int64_t B = bufSize;
        comu::Clock c;
        uint64_t seed = 0;
        int64_t next = 0;
        int index = 0;
        while (running.load (std::memory_order_relaxed))
        {
            if (! comu::clock (s, c)) { ticker.sleep (0.001); continue; }
            if (c.seed != seed)                                 // (la primera vegada, o una línia de temps nova)
            {
                seed = c.seed;
                liveSlot = -1;                                  // (l'anell, de nou: comu::begin)
                next = ((int64_t) std::floor (c.sampleAt ((double) win::ticks()) / (double) B) + 1) * B;
            }
            if (! ticker.waitUntil (c.hostAt ((double) next), running)) break;
            if (! comu::clock (s, c) || c.seed != seed) continue;
            const double now = c.sampleAt ((double) win::ticks());
            if (now - (double) next > 2.0 * (double) B) next = (int64_t) std::floor (now / (double) B) * B;   // (anem tard: al cicle d'ara)
            cycle (s, next, index, B);
            index ^= 1;
            next += B;
        }
    }
    void cycle (comu::Shared& s, int64_t N, int index, int64_t B)
    {
        const int sl = slot.load (std::memory_order_relaxed);
        if (sl != liveSlot)                                 // (engega, una línia de temps nova o un lloc nou: el vell,
        {                                                   // si algú ens l'ha tret, ja no és nostre ni sona)
            comu::begin (s, sl);
            liveSlot = sl;
            seenTalls = s.slots[sl].talls.load (std::memory_order_acquire);
        }
        const int base = comu::inputBase (s, s.slots[sl].program.load (std::memory_order_relaxed));
        float* in = inMem.data() + (size_t) index * (size_t) B;
        comu::fill (s, base, kInputs, N - B, (int) B, [&] (int d) { return comu::Out { in + (size_t) d * 2 * (size_t) B, 1 }; });
        cycleIn.store (N - B, std::memory_order_relaxed);
        cycleOut.store (N + B, std::memory_order_relaxed);
        const uint64_t sys = (uint64_t) timeGetTime() * 1000000ull;     // (ASIO: nanosegons, de timeGetTime)
        lastPos.store (position, std::memory_order_relaxed);
        lastSys.store (sys, std::memory_order_relaxed);
        ASIOCallbacks* cb = callbacks.load (std::memory_order_relaxed);
        // els talls nous (algú ha llegit les nostres sortides abans que hi fossin): un avís per tall (com a molt 8)
        if (const uint32_t t = s.slots[sl].talls.load (std::memory_order_acquire); t != seenTalls)
        {
            if (overloadSupported)
                for (uint32_t k = 0; k < t - seenTalls && k < 8; ++k) cb->asioMessage (kAsioOverload, 0, nullptr, nullptr);
            seenTalls = t;
        }
        if (timeInfo)
        {
            ASIOTime t {};
            t.timeInfo.speed = 1.0;
            put64 (t.timeInfo.systemTime, (int64_t) sys);
            put64 (t.timeInfo.samplePosition, position);
            t.timeInfo.sampleRate = hostRate.load (std::memory_order_relaxed);
            t.timeInfo.flags = kSystemTimeValid | kSamplePositionValid | kSampleRateValid | kSpeedValid;
            cb->bufferSwitchTimeInfo (&t, index, ASIOTrue);
        }
        else
            cb->bufferSwitch (index, ASIOTrue);
        const float* out = outMem.data() + (size_t) index * (size_t) B;
        comu::write (s, sl, N + B, (int) B, (uint64_t) win::ticks(), [&] (int ch, int i) { return out[(size_t) ch * 2 * (size_t) B + (size_t) i]; });
        position += B;
    }

    // ---- El manteniment ----
    void housekeeping()
    {
        win::Ticker ticker;
        for (int n = 0; houseRun.load(); ++n)
        {
            ticker.sleep (0.2);
            if (! houseRun.load()) break;
            auto& s = net.shared();
            // La freqüència de la xarxa ha canviat (un altre programa): que aquest torni a obrir CLM
            comu::Clock c;
            ASIOCallbacks* cb = callbacks.load();
            if (comu::clock (s, c) && cb != nullptr && std::abs (c.rate - hostRate.load()) > 0.5)
            {
                hostRate = c.rate;
                if (cb->sampleRateDidChange != nullptr) cb->sampleRateDidChange (c.rate);
                if (resetSupported) cb->asioMessage (kAsioResetRequest, 0, nullptr, nullptr);
            }
            // El nostre client encara hi és (si algú l'hagués tret per error, un de nou: no escriguem al d'un altre)
            net.locked ([&] (comu::Shared& sh) {
                const int sl = slot.load();
                if (sl >= 0 && sh.slots[sl].busy.load() != 0 && sh.slots[sl].gen.load() == gen) return;
                const int again = comu::open (sh, win::processId(), win::processCreated (0), win::exeName (0), gen);
                if (again >= 0) slot = again;
            });
            if (n % 10 == 0) net.locked ([] (comu::Shared& sh) { comu::reap (sh, win::alive); });
        }
    }
};

// ---- La fàbrica COM ----
class Factory final : public IClassFactory
{
public:
    HRESULT STDMETHODCALLTYPE QueryInterface (REFIID riid, void** out) override
    {
        if (out == nullptr) return E_POINTER;
        if (IsEqualIID (riid, IID_IUnknown) || IsEqualIID (riid, IID_IClassFactory)) { *out = static_cast<IClassFactory*> (this); return S_OK; }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return 2; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE CreateInstance (IUnknown* outer, REFIID riid, void** out) override
    {
        if (out == nullptr) return E_POINTER;
        *out = nullptr;
        if (outer != nullptr) return CLASS_E_NOAGGREGATION;
        auto* d = new (std::nothrow) Driver();
        if (d == nullptr) return E_OUTOFMEMORY;
        const HRESULT hr = d->QueryInterface (riid, out);
        d->Release();                                       // (si QueryInterface ha anat bé, ara és del programa)
        return hr;
    }
    HRESULT STDMETHODCALLTYPE LockServer (BOOL lock) override
    {
        if (lock) ++gLocks; else --gLocks;
        return S_OK;
    }
};
Factory gFactory;

// ---- El registre ----
std::wstring clsidText()
{
    wchar_t buf[64] = {};
    StringFromGUID2 (kClsid, buf, 64);
    return buf;
}
bool setValue (HKEY root, const std::wstring& key, const wchar_t* name, const std::wstring& value, REGSAM view)
{
    HKEY k = nullptr;
    if (RegCreateKeyExW (root, key.c_str(), 0, nullptr, 0, KEY_WRITE | view, nullptr, &k, nullptr) != ERROR_SUCCESS) return false;
    const LSTATUS st = RegSetValueExW (k, name, 0, REG_SZ, (const BYTE*) value.c_str(), (DWORD) ((value.size() + 1) * sizeof (wchar_t)));
    RegCloseKey (k);
    return st == ERROR_SUCCESS;
}
const std::wstring kAsioKey = L"SOFTWARE\\ASIO\\CLM";

} // namespace

BOOL WINAPI DllMain (HINSTANCE h, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH) { gModule = h; DisableThreadLibraryCalls (h); }
    return TRUE;
}

STDAPI DllGetClassObject (REFCLSID clsid, REFIID iid, LPVOID* out)
{
    if (out == nullptr) return E_POINTER;
    *out = nullptr;
    if (! IsEqualCLSID (clsid, kClsid)) return CLASS_E_CLASSNOTAVAILABLE;
    return gFactory.QueryInterface (iid, out);
}
STDAPI DllCanUnloadNow() { return gObjects.load() == 0 && gLocks.load() == 0 ? S_OK : S_FALSE; }

// regsvr32 (com a administrador): el COM (HKCR\CLSID) i la llista dels ASIO (HKLM\SOFTWARE\ASIO\CLM)
STDAPI DllRegisterServer()
{
    wchar_t path[MAX_PATH * 2] = {};
    GetModuleFileNameW (gModule, path, MAX_PATH * 2);
    const std::wstring clsidKey = L"CLSID\\" + clsidText();
    const bool ok = setValue (HKEY_CLASSES_ROOT, clsidKey, nullptr, L"Console Lab Xarxa (ASIO CLM)", 0)
                 && setValue (HKEY_CLASSES_ROOT, clsidKey + L"\\InprocServer32", nullptr, path, 0)
                 && setValue (HKEY_CLASSES_ROOT, clsidKey + L"\\InprocServer32", L"ThreadingModel", L"Apartment", 0)
                 && setValue (HKEY_LOCAL_MACHINE, kAsioKey, L"CLSID", clsidText(), KEY_WOW64_64KEY)
                 && setValue (HKEY_LOCAL_MACHINE, kAsioKey, L"Description", L"CLM", KEY_WOW64_64KEY);
    return ok ? S_OK : E_ACCESSDENIED;                     // (cal ser administrador)
}
STDAPI DllUnregisterServer()
{
    RegDeleteTreeW (HKEY_CLASSES_ROOT, (L"CLSID\\" + clsidText()).c_str());
    HKEY asio = nullptr;
    if (RegOpenKeyExW (HKEY_LOCAL_MACHINE, L"SOFTWARE\\ASIO", 0, KEY_ALL_ACCESS | KEY_WOW64_64KEY, &asio) == ERROR_SUCCESS)
    {
        RegDeleteTreeW (asio, L"CLM");
        RegCloseKey (asio);
    }
    return S_OK;
}
