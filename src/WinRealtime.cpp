// WinRealtime.cpp - Windows: els fils de les tires en temps real, com el de la targeta (MMCSS, la tasca "Pro Audio",
// la mateixa que fan servir els controladors ASIO); en engegar, que Windows no freni l'app i quins són els nuclis
// ràpids (winAppStart); i la CPU del fil de la interfície (CpuMeter.h: INTERF.). A part de MixerMain.cpp: <windows.h>
// hi porta macros que hi topen. Només es compila a Windows (CMakeLists.txt).

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <avrt.h>
#include <cstdint>
#include <vector>
#if defined (_M_X64) || defined (_M_IX86)
 #include <intrin.h>
#endif

#ifndef PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION
 #define PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION 0x4      // (Windows SDK d'abans de Windows 11)
#endif

// Els nuclis ràpids dels processadors híbrids (Intel de 12a generació i després, Core Ultra: P, E i LP-E): els conjunts
// de CPU de la classe d'eficiència més alta. Buit si tots són iguals. (El fa winAppStart, en engegar: els fils d'àudio
// només el llegeixen.)
static std::vector<ULONG> fastCores;

static void findFastCores()
{
    ULONG len = 0;
    GetSystemCpuSetInformation (nullptr, 0, &len, GetCurrentProcess(), 0);
    if (len == 0) return;
    std::vector<char> buf (len);
    auto* first = reinterpret_cast<SYSTEM_CPU_SET_INFORMATION*> (buf.data());
    if (! GetSystemCpuSetInformation (first, len, &len, GetCurrentProcess(), 0)) return;
    std::vector<std::pair<ULONG, int>> sets;                              // (id, classe)
    int best = -1, worst = 256;
    for (ULONG at = 0; at + sizeof (DWORD) * 2 <= len;)
    {
        const auto* s = reinterpret_cast<const SYSTEM_CPU_SET_INFORMATION*> (buf.data() + at);
        if (s->Size == 0) break;
        if (s->Type == CpuSetInformation)
        {
            const int c = s->CpuSet.EfficiencyClass;
            sets.push_back ({ s->CpuSet.Id, c });
            best = c > best ? c : best;
            worst = c < worst ? c : worst;
        }
        at += s->Size;
    }
    if (best <= worst) return;                                            // (tots iguals: no cal triar)
    for (const auto& s : sets)
        if (s.second == best) fastCores.push_back (s.first);
}

// El fil que crida, als nuclis ràpids (si n'hi ha de lents). És una preferència: si són plens, Windows el pot moure.
// Sense memòria nova (el fil de la targeta la crida, un cop).
void winPreferFastCores()
{
    if (! fastCores.empty()) SetThreadSelectedCpuSets (GetCurrentThread(), fastCores.data(), (ULONG) fastCores.size());
}

// Sense període (la targeta encara no ha arrencat): prioritat alta normal. Amb període: MMCSS (un sol cop per fil; el
// sistema hi reserva la CPU i en treu la resta de programes). I als nuclis ràpids: cada nivell de feina espera el fil
// més lent, i un fil en un nucli lent el fa esperar a tot el bloc.
void winMakeRealtime (double periodMs)
{
    thread_local bool fast = false;
    if (! fast) { fast = true; winPreferFastCores(); }
    thread_local HANDLE task = nullptr;
    if (task != nullptr) return;
    if (periodMs <= 0.0) { SetThreadPriority (GetCurrentThread(), THREAD_PRIORITY_HIGHEST); return; }
    DWORD index = 0;
    task = AvSetMmThreadCharacteristicsW (L"Pro Audio", &index);
    if (task != nullptr) AvSetMmThreadPriority (task, AVRT_PRIORITY_HIGH);
    else SetThreadPriority (GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
}

// En engegar l'app. Que Windows no la freni: Windows 10 i 11 posen en mode d'eficiència (EcoQoS: els nuclis lents,
// freqüència baixa) els programes que no es veuen ni se senten: el motor, darrere del control o minimitzat. "Se senten"
// vol dir pel so de Windows, i l'ASIO no hi passa: Windows no sap que el motor sona. També deixa de fer cas de la
// resolució del rellotge que demanen. (Als Windows que no ho fan, falla i prou.) I quins són els nuclis ràpids.
void winAppStart()
{
    PROCESS_POWER_THROTTLING_STATE s {};
    s.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    s.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED | PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION;
    s.StateMask = 0;                                                       // (cap de les dues: a tota velocitat)
    SetProcessInformation (GetCurrentProcess(), ProcessPowerThrottling, &s, sizeof (s));
    findFastCores();
}

// La CPU que ha fet servir el fil que crida i un rellotge, en la mateixa unitat (CpuMeter: la proporció). Els cicles
// del rellotge del processador (el TSC), que és com Windows porta el temps de cada fil: GetThreadTimes el compta a tics
// del rellotge del sistema (~15,6 ms), i un fil que es desperta amb un temporitzador just després del tic i acaba abans
// del següent (el de la interfície) no hi surt mai. (Als ARM, sense TSC: GetThreadTimes, en segons.)
bool winThreadCpu (double& cpu, double& clock)
{
#if defined (_M_X64) || defined (_M_IX86)
    ULONG64 cycles = 0;
    if (! QueryThreadCycleTime (GetCurrentThread(), &cycles)) return false;
    cpu = (double) cycles;
    clock = (double) __rdtsc();
    return true;
#else
    FILETIME created {}, exited {}, kernel {}, user {};
    LARGE_INTEGER now {}, freq {};
    if (! GetThreadTimes (GetCurrentThread(), &created, &exited, &kernel, &user)) return false;
    QueryPerformanceCounter (&now); QueryPerformanceFrequency (&freq);
    auto seconds = [] (const FILETIME& f) { return (double) (((uint64_t) f.dwHighDateTime << 32) | f.dwLowDateTime) * 1.0e-7; };
    cpu = seconds (kernel) + seconds (user);
    clock = (double) now.QuadPart / (double) freq.QuadPart;
    return true;
#endif
}
