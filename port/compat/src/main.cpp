// Entry point: the log, the game folder as working directory and the setup when it has no game
// data, SDL start-up, then the game's WinMain.
#include "port_platform.hpp"
#include "../../setup/setup.hpp"
#include "reg2_version.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>

void port_RegisterRenderer();

// The options read here, not the game's: how many arguments arg takes with it, -1 for none of these
static int StartArg(const char* arg)
{
    return !strcmp(arg, "--data") ? 1 : !strcmp(arg, "--setup") || !strcmp(arg, "--help") || !strcmp(arg, "-h") ? 0 : -1;
}

// The game folder, and the setup if it has no game data (--setup: the setup screens anyway, to
// replace the data or add the music). Before the game's global constructors, which read the
// registry and data files.
static void EnterGameFolder(int argc, char** argv)
{
    bool forceSetup = false;
    const char* dataDir = NULL;
    for (int i = 1; i < argc; i++)
    {
        if (!strcmp(argv[i], "--help") || !strcmp(argv[i], "-h"))
        {
            printf("reg2 [--data <folder>] [--setup]\n"
                   "  --data <folder>  the game folder, or its data folder\n"
                   "  --setup          the setup screens, to replace the data or add the music\n");
            exit(0);
        }
        forceSetup |= !strcmp(argv[i], "--setup");
        if (!strcmp(argv[i], "--data"))
        {
            if (i + 1 >= argc)
            {
                fprintf(stderr, "reg2: --data <folder>: the game folder, or its data folder\n");
                exit(1);
            }
            dataDir = argv[++i];
        }
    }
#if defined(GTA2_APP_ID)
    // Before the setup's windows and the game's: on Linux the id matches the packages' desktop file (the 3DS has none).
    SDL_SetAppMetadata("reG2", GTA2_VERSION, GTA2_APP_ID);
#endif
    port_StartLog(argc, argv);
    if (!port_PrepareGameFolder(forceSetup, false, dataDir))
    {
        port_LogExit(0);
        exit(0); // a player who left the setup quit
    }
}

#if defined(_WIN32)
__attribute__((constructor(101))) static void EnterGameFolderAtStart()
{
    EnterGameFolder(__argc, __argv);
}
#elif defined(__3DS__)
// newlib passes constructors no arguments.
__attribute__((constructor(101))) static void EnterGameFolderAtStart()
{
    EnterGameFolder(0, NULL);
}
#else
// glibc and macOS pass the program's arguments to constructors.
__attribute__((constructor(101))) static void EnterGameFolderAtStart(int argc, char** argv, char**)
{
    EnterGameFolder(argc, argv);
}
#endif

int main(int argc, char** argv)
{
    // Wine drops SDL_* variables before a Windows program sees them.
    if (const char* driver = getenv("GTA2_AUDIO_DRIVER"))
    {
        SDL_SetHint(SDL_HINT_AUDIO_DRIVER, driver);
    }
    if (const char* file = getenv("GTA2_AUDIO_FILE"))
    {
        SDL_SetHint(SDL_HINT_AUDIO_DISK_OUTPUT_FILE, file);
    }
    std::string cmdLine;
    for (int i = 1; i < argc; i++)
    {
        const int taken = StartArg(argv[i]);
        if (taken < 0)
        {
            cmdLine += (cmdLine.empty() ? "" : " ");
            cmdLine += argv[i];
        }
        i += taken > 0 ? taken : 0;
    }

    if (port_Headless())
    {
        SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
        SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
    }
    // Headless: no gamepads, as their every event poll asks the system for new ones
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS | (port_Headless() ? 0 : SDL_INIT_GAMEPAD)))
    {
        SDL_Log("SDL_Init: %s", SDL_GetError());
        port_LogExit(1);
        return 1;
    }
    // Also on the game's exit() after an error: SDL's audio thread must stop before the heap goes (3DS).
    atexit(SDL_Quit);
    const int sdl = SDL_GetVersion();
    SDL_Log("SDL %d.%d.%d, video driver %s", SDL_VERSIONNUM_MAJOR(sdl), SDL_VERSIONNUM_MINOR(sdl), SDL_VERSIONNUM_MICRO(sdl),
            SDL_GetCurrentVideoDriver());
    port_RegisterRenderer();
    port_InitTestInput();

    const int result = WinMain(reinterpret_cast<HINSTANCE>(1), NULL, &cmdLine[0], SW_SHOWNORMAL);
    port_LogExit(result);
    return result;
}
