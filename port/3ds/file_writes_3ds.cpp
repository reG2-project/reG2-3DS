// The saves' writes (.svg files), counted so that what was read of them from the SD card can be kept until one; with
// GTA2_3DS_PROF, SD calls over 5 ms in the log.
#include <3ds.h>
#include <SDL3/SDL_log.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

extern "C" {
FILE* __real_fopen(const char* pPath, const char* pMode);
DIR* __real_opendir(const char* pPath);
int __real_stat(const char* pPath, struct stat* pStat);
int __real_remove(const char* pPath);
int __real_rename(const char* pFrom, const char* pTo);
}

namespace
{
unsigned sWrites;

bool IsSave(const char* pPath)
{
    return strstr(pPath, ".svg") != NULL;
}


void LogSlow(const char* pCall, const char* pPath, u64 start)
{
    const double ms = (svcGetSystemTick() - start) / (SYSCLOCK_ARM11 / 1000.0);
    if (ms > 5.0 && getenv("GTA2_3DS_PROF"))
    {
        SDL_Log("io slow: %s %s %.1f ms", pCall, pPath, ms);
    }
}
} // namespace

unsigned port_SaveWrites()
{
    return sWrites;
}

extern "C" {
FILE* __wrap_fopen(const char* pPath, const char* pMode)
{
    sWrites += strpbrk(pMode, "wa+") && IsSave(pPath);
    const u64 start = svcGetSystemTick();
    FILE* pFile = __real_fopen(pPath, pMode);
    LogSlow("fopen", pPath, start);
    return pFile;
}

DIR* __wrap_opendir(const char* pPath)
{
    const u64 start = svcGetSystemTick();
    DIR* pDir = __real_opendir(pPath);
    LogSlow("opendir", pPath, start);
    return pDir;
}

int __wrap_stat(const char* pPath, struct stat* pStat)
{
    const u64 start = svcGetSystemTick();
    const int result = __real_stat(pPath, pStat);
    LogSlow("stat", pPath, start);
    return result;
}

int __wrap_remove(const char* pPath)
{
    sWrites += IsSave(pPath);
    return __real_remove(pPath);
}

int __wrap_rename(const char* pFrom, const char* pTo)
{
    sWrites += IsSave(pFrom) || IsSave(pTo);
    return __real_rename(pFrom, pTo);
}
}
