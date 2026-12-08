// Kernel, shell and COM functions the game's platform code calls, on every platform: handles,
// timers, debug output, the CD check, and no network play.
#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <SDL3/SDL.h>
#include "port_platform.hpp"
#include "../../src/net_hooks.hpp" // gPortServer
#include <stdio.h>
#include <stdlib.h>

namespace
{
bool sSuspended;
Uint64 sSuspendStart;
Uint64 sSuspendedNs;

enum class HandleKind
{
    Mutex,
    Event,
};

struct Handle
{
    HandleKind mKind;
};
} // namespace

void port_Suspend(bool suspended)
{
    if (suspended == sSuspended)
    {
        return;
    }
    sSuspended = suspended;
    if (suspended)
    {
        sSuspendStart = SDL_GetTicksNS();
    }
    else
    {
        sSuspendedNs += SDL_GetTicksNS() - sSuspendStart;
    }
    port_SuspendSound(suspended);
}

unsigned long long port_GameTicksNs()
{
    return (sSuspended ? sSuspendStart : SDL_GetTicksNS()) - sSuspendedNs;
}

// GTA2_SPEED=<k>: the game's clock k times faster (tests)
double port_ClockSpeed()
{
    static const double sSpeed = [] {
        const char* speed = SDL_getenv("GTA2_SPEED");
        const double k = speed ? atof(speed) : 1.0;
        return k > 0 ? k : 1.0;
    }();
    return sSpeed;
}

// GTA2_HEADLESS: no window content, no sound, no gamepads (the tests). Read once.
bool port_Headless()
{
    static const bool sHeadless = SDL_getenv("GTA2_HEADLESS") != NULL;
    return sHeadless;
}

bool port_NoMessageBox()
{
    return gPortServer || getenv("GTA2_NO_MESSAGEBOX");
}

extern "C" {

BOOL WINAPI CloseHandle(HANDLE h)
{
    delete static_cast<Handle*>(h);
    return TRUE;
}

HANDLE WINAPI CreateEventA(LPSECURITY_ATTRIBUTES, BOOL, BOOL, LPCSTR)
{
    return new Handle{HandleKind::Event};
}

HANDLE WINAPI CreateMutexA(LPSECURITY_ATTRIBUTES, BOOL, LPCSTR)
{
    return new Handle{HandleKind::Mutex};
}

// One instance per process: no other game holds the mutex.
HANDLE WINAPI OpenMutexA(DWORD, BOOL, LPCSTR)
{
    return NULL;
}

BOOL WINAPI ReleaseMutex(HANDLE)
{
    return TRUE;
}

void WINAPI Sleep(DWORD ms)
{
    SDL_Delay((Uint32)(ms / port_ClockSpeed()));
}

DWORD WINAPI GetTickCount()
{
    return timeGetTime();
}

// In ns: at a large GTA2_SPEED a millisecond holds many steps. Wraps after 49 days / k (71 minutes at k = 1000).
DWORD WINAPI timeGetTime()
{
    return (DWORD)(Uint64)(port_GameTicksNs() / 1e6 * port_ClockSpeed());
}

void WINAPI OutputDebugStringA(LPCSTR s)
{
    static const bool sEnabled = getenv("GTA2_DEBUG_OUTPUT") != NULL;
    if (sEnabled)
    {
        SDL_Log("%s", s);
    }
}

UINT WINAPI GetDriveTypeA(LPCSTR)
{
    return DRIVE_FIXED;
}

HINSTANCE WINAPI ShellExecuteA(HWND, LPCSTR, LPCSTR, LPCSTR, LPCSTR, INT)
{
    return (HINSTANCE)(intptr_t)SE_ERR_FNF;
}

HRESULT WINAPI CoInitialize(LPVOID)
{
    return S_OK;
}

void WINAPI CoUninitialize()
{
}

// Only DirectPlay is created through COM, and the port has no network play.
HRESULT WINAPI CoCreateInstance(REFCLSID, LPUNKNOWN, DWORD, REFIID, LPVOID* ppv)
{
    *ppv = NULL;
    return REGDB_E_CLASSNOTREG;
}

} // extern "C"
