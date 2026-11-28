// WinRealtime.cpp - Windows: els fils de les tires en temps real, com el de la targeta (MMCSS, la tasca "Pro Audio",
// la mateixa que fan servir els controladors ASIO). A part de MixerMain.cpp: <windows.h> hi porta macros que hi topen.
// Només es compila a Windows (CMakeLists.txt).

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <avrt.h>

// Sense període (la targeta encara no ha arrencat): prioritat alta normal. Amb període: MMCSS (un sol cop per fil; el
// sistema hi reserva la CPU i en treu la resta de programes)
void winMakeRealtime (double periodMs)
{
    thread_local HANDLE task = nullptr;
    if (task != nullptr) return;
    if (periodMs <= 0.0) { SetThreadPriority (GetCurrentThread(), THREAD_PRIORITY_HIGHEST); return; }
    DWORD index = 0;
    task = AvSetMmThreadCharacteristicsW (L"Pro Audio", &index);
    if (task != nullptr) AvSetMmThreadPriority (task, AVRT_PRIORITY_HIGH);
    else SetThreadPriority (GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
}
