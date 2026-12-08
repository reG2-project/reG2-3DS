// Every hook's definition and default (port/docs/netcode.md, "The game's code"), from net_hooks.hpp's PORT_NET lines.
// port/net/ sets them; the game's code only reads or calls them.
#define PORT_NET_DEFINE
#include "net_hooks.hpp"

PortSoundStats gPortSoundStats;
