// The 1999 CD's Residential multiplayer scripts, made the 2004 freeware's (port/docs/netcode.md)
#pragma once
#include <stdint.h>

namespace CdScripts
{
// The CRC-32 of data file <path>, the freeware's for a CD Residential script, whose loaded <scriptData> it then fixes
uint32_t Fix(const char* path, uint8_t* scriptData);
} // namespace CdScripts
