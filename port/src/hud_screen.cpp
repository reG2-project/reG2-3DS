#include "hud_screen.hpp"
#include "Camera.hpp"

#if defined(GTA2_PORT_SDL)
bool port_SetHudGroup(s32 group);
bool port_HudScreenDue();
bool port_KeepHudGroup(u32 key);
s32 port_HudScreenWidth();
bool port_HudScreenPlace(s32 group, f32* pRect);
bool port_HudScreenPointer(f32* pX, f32* pY);
#endif

namespace PortHudScreen
{
namespace
{
// The brief's text starts at this x of the layout (Hud_Brief::DrawBrief), right of the face.
const s32 kBriefTextX = 64;
const s32 kBriefRightMargin = 4;

bool sLayoutPixels;
bool sDrawn = true;
Fix16 sUiScale;
} // namespace

void SetGroup(Group group)
{
#if defined(GTA2_PORT_SDL)
    const bool taken = port_SetHudGroup(group);
    sDrawn = !taken || port_HudScreenDue();
#else
    const bool taken = false;
#endif
    if (taken == sLayoutPixels)
    {
        return;
    }
    // The HUD's sprites and texts take their size from the UI scale: 1 keeps their pixels.
    if (taken)
    {
        sUiScale = gViewCamera->mUiScale;
        gViewCamera->mUiScale = Fix16(1);
    }
    else
    {
        gViewCamera->mUiScale = sUiScale;
    }
    sLayoutPixels = taken;
}

bool LayoutPixels()
{
    return sLayoutPixels;
}

bool Drawn()
{
    return sDrawn;
}

bool Keep(const wchar_t* pText, u32 state)
{
#if defined(GTA2_PORT_SDL)
    u32 key = 2166136261u ^ state;
    for (; *pText; pText++)
    {
        key = (key ^ (u32)*pText) * 16777619u;
    }
    return port_KeepHudGroup(key);
#else
    return false;
#endif
}

s32 BriefLineWidth(s32 width)
{
#if defined(GTA2_PORT_SDL)
    const s32 screen = port_HudScreenWidth() - kBriefTextX - kBriefRightMargin;
    return screen > 0 && screen < width ? screen : width;
#else
    return width;
#endif
}

bool Place(Group group, f32* pRect)
{
#if defined(GTA2_PORT_SDL)
    return port_HudScreenPlace(group, pRect);
#else
    (void)group;
    (void)pRect;
    return false;
#endif
}

bool Pointer(f32* pX, f32* pY)
{
#if defined(GTA2_PORT_SDL)
    return port_HudScreenPointer(pX, pY);
#else
    (void)pX;
    (void)pY;
    return false;
#endif
}
} // namespace PortHudScreen
