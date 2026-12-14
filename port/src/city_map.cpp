// The pause menu's MAP: the whole city, moved and zoomed, gang territories tinted, the districts' names, the pins, phones
// and targets, a waypoint, and a key of what the level has. The pause menu lays the page out and writes its texts.
#include "minimap.hpp"
#include "prof.hpp"
#include "minimap_internal.hpp"
#if defined(GTA2_PORT_SDL)
#include "Game.hpp"
#include "Gang.hpp"
#include "Hud.hpp"
#include "Draw.hpp"
#include "Frontend.hpp"
#include "Player.hpp"
#include "ScriptManager.hpp"
#include "TextTable.hpp"
#include "enums.hpp"
#include "explored.hpp"
#include "gtx_0x106C.hpp"
#include "hud_screen.hpp"
#include "sprite.hpp"
#include <SDL3/SDL.h>
#include <dinput.h>
#include <algorithm>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <vector>

bool port_DikHeld(DWORD dik);
bool port_TakeMouse(float* pX, float* pY, int* pLeft, int* pRight, int* pWheel);
bool port_MouseLeftDown();
bool port_TwinStickInput(float* pMoveX, float* pMoveY, float* pAimX, float* pAimY);
#endif

namespace PortMinimap
{
#if defined(GTA2_PORT_SDL)
namespace
{
// The view: its middle in blocks, the blocks across its height, opened fitted to the land.
f32 sCityX, sCityY;
f32 sCityRect[4];
f32 sCityAcross;
bool sCityFit;
const f32 kCityMinAcross = 20.0f;
// Opened no further out than this, so that it opens readable on a small screen.
const f32 kCityOpenPixelsPerBlock = 2.0f;
const f32 kCityZoomStep = 1.25f;
f32 sCityMaxAcross = kMapBlocks * 1.05f;
// The mouse: dragging the map since its button went down, and how far it moved (a click if little).
bool sCityDragging;
f32 sCityMouseX, sCityMouseY;
f32 sCityDragTravel;
// Blocks: a click or Enter this close to the waypoint takes it away, further moves it there.
f32 sCityNear = 4.0f;
Uint64 sCityTicks;
// Where DrawCityBase drew, for DrawCityMarkers.
View sCityView;
f32 sCityButtons[4];
const Sprite* spCitySprite;

// How dark the MAP is where the player has never been.
const f32 kUnexploredShade = 0.68f;

// Where the player has never been, darker: each row's runs of such cells, drawn at once.
void DrawUnexplored(const View& v)
{
    using namespace PortExplored;
    const f32 cell = kCellBlocks * v.mPixelsPerBlock;
    const f32 left = v.mCentreX - v.mPlayerX * v.mPixelsPerBlock, top = v.mCentreY - v.mPlayerY * v.mPixelsPerBlock;
    // Only the cells in the page, the rest is clipped.
    const auto first = [cell](f32 from, f32 edge) { return std::max(0, static_cast<s32>(floorf((edge - from) / cell))); };
    const auto last = [cell](f32 from, f32 edge) { return std::min(kCells, static_cast<s32>(ceilf((edge - from) / cell))); };
    const s32 cx0 = first(left, v.mHole[0]), cx1 = last(left, v.mHole[2]);
    const s32 cy0 = first(top, v.mHole[1]), cy1 = last(top, v.mHole[3]);
    std::vector<f32> xyuv;
    for (s32 cy = cy0; cy < cy1; cy++)
    {
        for (s32 cx = cx0; cx < cx1;)
        {
            s32 end = cx;
            while (end < cx1 && !IsExplored((end + 0.5f) * kCellBlocks, (cy + 0.5f) * kCellBlocks))
            {
                end++;
            }
            if (end > cx)
            {
                const f32 l = left + cx * cell, t = top + cy * cell, r = left + end * cell, b = t + cell;
                xyuv.insert(xyuv.end(), {l, t, 0, 0, r, t, 0, 0, r, b, 0, 0, l, t, 0, 0, r, b, 0, 0, l, b, 0, 0});
            }
            cx = end + 1;
        }
    }
    const s32 count = static_cast<s32>(xyuv.size() / 4);
    const std::vector<u32> colours(count, Rgba(0, 0, 0, kUnexploredShade));
    if (count)
    {
        port_DrawMinimap(-1, 0, 0, NULL, 0, xyuv.data(), colours.data(), count);
    }
}


// The key's rows: what the level has, then each gang's territory.
enum Look
{
    kPictureLook,
    kTargetLook,
    kPhoneLook,
    kLockedLook,
    kWaypointLook,
    kTerritoryLook,
    kExploredLook,
};
struct KeyRow
{
    Look mLook;
    Slot mSlot;
    s32 mValue; // a phone's arrow colour, a territory's gang arrow colour, 1 for the unexplored
    const wchar_t* mName;
    wchar_t mGangName[32] = {}; // a territory's: its gang's name in the game's language, over mName
};
std::vector<KeyRow> sKey;

// Zoomed by steps (in for more than 0), keeping the place dx, dy screen pixels from the view's middle where it is on a
// view that tall.
void ZoomCity(f32 steps, f32 dx = 0, f32 dy = 0, f32 height = 1)
{
    const f32 ppb = height / sCityAcross;
    const f32 wx = sCityX + dx / ppb, wy = sCityY + dy / ppb;
    sCityAcross = fminf(fmaxf(sCityAcross * powf(kCityZoomStep, -steps), kCityMinAcross), sCityMaxAcross);
    const f32 ppb2 = height / sCityAcross;
    sCityX = wx - dx / ppb2;
    sCityY = wy - dy / ppb2;
}

// The button under (x, y): 0 zoom in, 1 zoom out, 2 back to the player; -1 none.
s32 ButtonAt(f32 x, f32 y)
{
    const f32* b = sCityButtons;
    if (b[2] <= b[0] || x < b[0] || x >= b[2] || y < b[1] || y >= b[3])
    {
        return -1;
    }
    return static_cast<s32>((x - b[0]) * 3 / (b[2] - b[0]));
}

// Keys, the pad and the mouse; true when the right button asks to go back.
bool HandleInput(f32 left, f32 top, f32 right, f32 bottom, f32 ui)
{
    const f32 height = bottom - top;
    const f32 centreX = (left + right) / 2, centreY = (top + bottom) / 2;
    // Moved by the arrows or WASD while held, the left stick or the d-pad, dragged by the mouse; zoomed by its wheel, under
    // the pointer, and the right stick.
    const Uint64 now = SDL_GetTicks();
    const f32 dt = sCityTicks ? fminf((now - sCityTicks) / 1000.0f, 0.1f) : 0.0f;
    sCityTicks = now;
    float mouseX = 0, mouseY = 0;
    int leftClicks = 0, rightClicks = 0, wheel = 0;
    bool down;
    // On a HUD screen of its own, its pointer alone: the keys, sticks and mouse are the menu's beside it.
    if (PortHudScreen::LayoutPixels())
    {
        // Its press counts as a click, as the mouse's button going down.
        static bool sWasDown;
        down = PortHudScreen::Pointer(&mouseX, &mouseY);
        leftClicks = down && !sWasDown;
        sWasDown = down;
    }
    else
    {
        f32 moveX, moveY, aimX, aimY;
        port_TwinStickInput(&moveX, &moveY, &aimX, &aimY);
        moveX += (port_DikHeld(DIK_RIGHT) || port_DikHeld(DIK_D)) - (port_DikHeld(DIK_LEFT) || port_DikHeld(DIK_A));
        moveY += (port_DikHeld(DIK_DOWN) || port_DikHeld(DIK_S)) - (port_DikHeld(DIK_UP) || port_DikHeld(DIK_W));
        moveX = fminf(fmaxf(moveX, -1.0f), 1.0f);
        moveY = fminf(fmaxf(moveY, -1.0f), 1.0f);
        sCityX += moveX * sCityAcross * 0.75f * dt;
        sCityY += moveY * sCityAcross * 0.75f * dt;
        if (fabsf(aimY) > 0.2f)
        {
            ZoomCity(-aimY * 4.0f * dt);
        }
        port_TakeMouse(&mouseX, &mouseY, &leftClicks, &rightClicks, &wheel);
        down = port_MouseLeftDown();
    }
    const bool inside = mouseX >= left && mouseX < right && mouseY >= top && mouseY < bottom;
    if (wheel && inside)
    {
        ZoomCity(static_cast<f32>(wheel), mouseX - centreX, mouseY - centreY, height);
    }
    if (down && (sCityDragging || inside))
    {
        if (sCityDragging)
        {
            sCityX -= (mouseX - sCityMouseX) * sCityAcross / height;
            sCityY -= (mouseY - sCityMouseY) * sCityAcross / height;
            sCityDragTravel += fabsf(mouseX - sCityMouseX) + fabsf(mouseY - sCityMouseY);
        }
        else
        {
            sCityDragTravel = 0;
        }
        sCityDragging = true;
        sCityMouseX = mouseX;
        sCityMouseY = mouseY;
    }
    else
    {
        // A click, not a drag: a button's, else the waypoint there, or none if it was on it. A tap of a touchpad can press
        // and release between two frames, never seen down: its press counted (leftClicks) at the pointer.
        const bool click = sCityDragging ? sCityDragTravel < 6.0f * ui : leftClicks > 0;
        const f32 clickX = sCityDragging ? sCityMouseX : mouseX, clickY = sCityDragging ? sCityMouseY : mouseY;
        const s32 button = click ? ButtonAt(clickX, clickY) : -1;
        if (button == 0 || button == 1)
        {
            ZoomCity(button == 0 ? 1.0f : -1.0f);
        }
        else if (button == 2)
        {
            CentreCityMap();
        }
        else if (click && clickX >= left && clickX < right && clickY >= top && clickY < bottom)
        {
            const f32 blocksPerPixel = sCityAcross / height;
            ToggleWaypoint(sCityX + (clickX - centreX) * blocksPerPixel, sCityY + (clickY - centreY) * blocksPerPixel, sCityNear);
        }
        sCityDragging = false;
    }
    // The view's middle stays on the land, so the cross can reach any of it at any zoom.
    f32 land[4];
    LandBounds(land);
    sCityX = fminf(fmaxf(sCityX, land[0]), land[2]);
    sCityY = fminf(fmaxf(sCityY, land[1]), land[3]);
    sCityNear = 7.0f * ui * sCityAcross / height; // about the waypoint mark's size
    return rightClicks > 0;
}

// The districts' names in the HUD's text font (the zone name font is hollow, made for a banner), largest first,
// each at its area's middle clear of other names, the markers and the buttons, else just above or below; smaller
// zoomed out, but never under the font's own size.
void DrawLabels(const View& v, const std::vector<Spot>& spots)
{
    const u16 font = static_cast<u16>(gStyleTextFont);
    const f32 scale = fmaxf(v.mUi / 1.5f * fminf(fmaxf(v.mPixelsPerBlock / 8.0f, 0.6f), 1.0f), 1.0f);
    const f32 height = GetLineSpacingFromFontType(font) * scale;
    struct Box
    {
        f32 mL, mT, mR, mB;
    };
    std::vector<Box> placed;
    const auto clear = [&](const Box& b) {
        const f32* k = sCityButtons;
        if (b.mL < v.mHole[0] || b.mR > v.mHole[2] || b.mT < v.mHole[1] || b.mB > v.mHole[3] ||
            (b.mL < k[2] && k[0] < b.mR && b.mT < k[3] && k[1] < b.mB))
        {
            return false;
        }
        for (const Box& o : placed)
        {
            if (b.mL < o.mR && o.mL < b.mR && b.mT < o.mB && o.mT < b.mB)
            {
                return false;
            }
        }
        for (const Spot& s : spots)
        {
            if (s.mX + s.mRadius > b.mL && s.mX - s.mRadius < b.mR && s.mY + s.mRadius > b.mT && s.mY - s.mRadius < b.mB)
            {
                return false;
            }
        }
        return true;
    };
    for (const District& d : sDistricts)
    {
        f32 x, y, out;
        if (sqrtf(d.mArea) * v.mPixelsPerBlock < 30.0f * fmaxf(v.mUi / 1.5f, 1.0f) || !ToScreen(v, d.mX, d.mY, 0.0f, 1.0f, &x, &y, &out))
        {
            continue;
        }
        wchar_t* pName = const_cast<wchar_t*>(d.mName);
        const f32 width = Frontend::GetMaxTextWidth(pName, font) * scale;
        const f32 shifts[3] = {0.0f, -height, height};
        for (f32 shift : shifts)
        {
            const Box b = {x - width / 2, y - height / 2 + shift, x + width / 2, y + height / 2 + shift};
            if (clear(b))
            {
                placed.push_back(b);
                DrawString(pName, Fix16(b.mL), Fix16(b.mT), font, Fix16(scale), palette_types_enum::sprites_2, 0, 0, 0);
                break;
            }
        }
    }
}

// The key: the kinds of pins, phones and targets the level has now, then each gang's territory by its name.
void BuildKey()
{
    sKey.clear();
    sKey.push_back(KeyRow{kPictureLook, kArrowSlot, 0, L"YOU"});
    sKey.push_back(KeyRow{kWaypointLook, kGreyBlipSlot, 0, L"WAYPOINT"});
    bool target = false, phones[4] = {}, locked = false, info = false;
    for (Hud_Arrow& arrow : gHud_2B00->mArrows.mArray)
    {
        const Hud_ArrowTargets& t = arrow.mTargets;
        const ArrowTrace* traces[2] = {&t.mPrimaryTarget, &t.mSecondaryTarget};
        bool shown = false;
        for (const ArrowTrace* pTrace : traces)
        {
            shown |= !pTrace->HasNoTarget() && (!t.mGangInfo.mGang || PhoneShown(ToF(pTrace->mAimX), ToF(pTrace->mAimY), true));
        }
        if (!shown)
        {
            continue;
        }
        const bool job = t.mArrowColour >= 1 && t.mArrowColour <= 3;
        target |= !t.mGangInfo.mGang;
        info |= t.mGangInfo.mGang && !job;
        if (t.mGangInfo.mGang && job)
        {
            phones[t.mArrowColour] = true;
            locked |= !PhoneAvailable(t);
        }
    }
    if (target)
    {
        sKey.push_back(KeyRow{kTargetLook, kGreyBlipSlot, 0, L"JOB TARGET"});
    }
    const struct
    {
        s32 mColour;
        const wchar_t* mName;
    } kPhones[] = {{3, L"EASY JOB"}, {1, L"MEDIUM JOB"}, {2, L"HARD JOB"}};
    for (const auto& phone : kPhones)
    {
        if (phones[phone.mColour])
        {
            sKey.push_back(KeyRow{kPhoneLook, kGreyBlipSlot, phone.mColour, phone.mName});
        }
    }
    if (locked)
    {
        sKey.push_back(KeyRow{kLockedLook, kGreyBlipSlot, 2, L"NEEDS MORE RESPECT"});
    }
    if (info)
    {
        sKey.push_back(KeyRow{kPhoneLook, kGreyBlipSlot, 0, L"GANG INFORMATION"});
    }
    const struct
    {
        Slot mSlot;
        const wchar_t* mName;
    } kPins[] = {{kSaveSlot, L"CHURCH - SAVE"}, {kGarageSlot, L"GARAGE"}, {kCraneSlot, L"CRANE"}, {kStationSlot, L"TRAIN STATION"}};
    for (const auto& kind : kPins)
    {
        for (const Pin& pin : sPins)
        {
            if (pin.mSlot == kind.mSlot && Found(pin))
            {
                sKey.push_back(KeyRow{kPictureLook, kind.mSlot, 0, kind.mName});
                break;
            }
        }
    }
    for (const Gang* pGang : sGangs)
    {
        f32 rgb[3];
        if (GangColour(pGang->mArrowColour, rgb))
        {
            KeyRow row = {kTerritoryLook, kGreyBlipSlot, pGang->mArrowColour, L"TERRITORY", {}};
            // The gang's name as the game writes it in its job briefs (Gang::GetArrowColourText).
            char key[16];
            snprintf(key, sizeof(key), "ganga%d", row.mValue);
            if (gText_0x14 && gText_0x14->KeyExists(key))
            {
                wcsncpy(row.mGangName, gText_0x14->Find(key), 31);
                gText_0x14->StrToUpper(row.mGangName);
            }
            sKey.push_back(row);
        }
    }
    sKey.push_back(KeyRow{kExploredLook, kStyledSlot, 0, L"EXPLORED"});
    sKey.push_back(KeyRow{kExploredLook, kStyledSlot, 1, L"NOT EXPLORED"});
}

// The buttons as keys of the frame's metal, each as large as its third of the row holds.
void DrawButtons(f32 ui)
{
    const f32* b = sCityButtons;
    if (b[2] <= b[0])
    {
        return;
    }
    const s32 scale = IconView(ui).mScale;
    const Slot kKeys[3] = {kZoomInSlot, kZoomOutSlot, kButtonSlot};
    const f32 w = (b[2] - b[0]) / 3, gap = 2.0f * ui;
    for (s32 i = 0; i < 3; i++)
    {
        const Picture& p = sPictures[kKeys[i]][scale];
        const f32 l = b[0] + i * w + gap / 2, r = b[0] + (i + 1) * w - gap / 2;
        const f32 x = (l + r) / 2, y = (b[1] + b[3]) / 2;
        const f32 k = fminf((r - l) / p.mWidth, (b[3] - b[1]) / p.mHeight);
        DrawTurned(kKeys[i], scale, x, y, k, 0.0f, Rgba(1, 1, 1, 1));
        if (kKeys[i] == kButtonSlot)
        {
            DrawTurned(kArrowSlot, scale, x, y, k, 0.0f, Rgba(1, 1, 1, 1));
        }
    }
}
} // namespace

void ResetCityMap()
{
    sCityAcross = 0;
    sKey.clear();
    spCitySprite = NULL;
}
#endif

void OpenCityMap()
{
#if defined(GTA2_PORT_SDL)
    if (ReadySprite())
    {
        BuildStyled();
        BuildKey();
    }
    // Fitted to the land once the page's size is known (DrawCityBase): the whole city, or a bonus level's island.
    sCityFit = true;
    sCityAcross = kMapBlocks;
    sCityDragging = false;
    sCityTicks = 0;
    // The clicks and wheel turns from before it opened are not the MAP's.
    int left, right, wheel;
    float x, y;
    port_TakeMouse(&x, &y, &left, &right, &wheel);
#endif
}

void CentreCityMap()
{
#if defined(GTA2_PORT_SDL)
    if (const Sprite* pSprite = ReadySprite())
    {
        sCityX = ToF(pSprite->mXy.x);
        sCityY = ToF(pSprite->mXy.y);
    }
#endif
}

void ZoomCityMap(s32 steps)
{
#if defined(GTA2_PORT_SDL)
    ZoomCity(static_cast<f32>(steps));
#else
    (void)steps;
#endif
}

void PanCityMap(f32 dx, f32 dy)
{
    const f32 height = sCityRect[3] - sCityRect[1];
    if (height > 0)
    {
        sCityX -= dx * sCityAcross / height;
        sCityY -= dy * sCityAcross / height;
    }
}

void PinchCityMap(f32 factor, f32 x, f32 y)
{
    const f32 height = sCityRect[3] - sCityRect[1];
    if (height > 0 && factor > 0)
    {
        ZoomCity(logf(factor) / logf(kCityZoomStep), x - (sCityRect[0] + sCityRect[2]) / 2, y - (sCityRect[1] + sCityRect[3]) / 2,
                 height);
    }
}

void CityMapRect(f32* pRect)
{
    memcpy(pRect, sCityRect, sizeof(sCityRect));
}

void ToggleCityWaypoint()
{
#if defined(GTA2_PORT_SDL)
    if (sCityAcross > 0)
    {
        ToggleWaypoint(sCityX, sCityY, sCityNear);
    }
#endif
}

bool DrawCityBase(f32 left, f32 top, f32 right, f32 bottom, f32 ui, const f32* pButtons)
{
    PORT_PROF(kDrawHudMapPageCity);
#if defined(GTA2_PORT_SDL)
    spCitySprite = ReadySprite();
    if (!spCitySprite || sCityAcross <= 0)
    {
        spCitySprite = NULL;
        return false;
    }
    const f32 width = right - left, height = bottom - top;
    memcpy(sCityButtons, pButtons, sizeof(sCityButtons));
    sCityRect[0] = left, sCityRect[1] = top, sCityRect[2] = right, sCityRect[3] = bottom;
    // The whole city fits in the page at the furthest zoom, whatever its shape.
    sCityMaxAcross = kMapBlocks * 1.05f * fmaxf(1.0f, height / width);
    if (sCityFit)
    {
        sCityFit = false;
        f32 land[4];
        LandBounds(land);
        sCityX = (land[0] + land[2]) / 2;
        sCityY = (land[1] + land[3]) / 2;
        sCityAcross = fminf(fmaxf(fmaxf(land[3] - land[1], (land[2] - land[0]) * height / width) * 1.06f, kCityMinAcross), sCityMaxAcross);
        // A screen too small to show the whole land readably opens round the player.
        if (height / sCityAcross < kCityOpenPixelsPerBlock)
        {
            sCityAcross = height / kCityOpenPixelsPerBlock;
            sCityX = ToF(spCitySprite->mXy.x);
            sCityY = ToF(spCitySprite->mXy.y);
        }
    }
    PORT_PROF_SECTION(kDrawHudMapPageCityInput);
    const bool back = HandleInput(left, top, right, bottom, ui);
    PORT_PROF_END();

    View& v = sCityView;
    v = IconView(ui);
    v.mHole[0] = left;
    v.mHole[1] = top;
    v.mHole[2] = right;
    v.mHole[3] = bottom;
    v.mCentreX = (left + right) / 2;
    v.mCentreY = (top + bottom) / 2;
    v.mPlayerX = sCityX;
    v.mPlayerY = sCityY;
    v.mPixelsPerBlock = height / sCityAcross;
    port_ClipMinimap(v.mHole);
    PORT_PROF_SECTION(kDrawHudMapPageCityMap);
    DrawMap(v, true);
    PORT_PROF_SECTION(kDrawHudMapPageCityUnexplored);
    DrawUnexplored(v);
    PORT_PROF_END();
    port_ClipMinimap(NULL);
    return back;
#else
    (void)left;
    (void)top;
    (void)right;
    (void)bottom;
    (void)ui;
    (void)pButtons;
    return false;
#endif
}

void DrawCityMarkers()
{
#if defined(GTA2_PORT_SDL)
    if (!spCitySprite)
    {
        return;
    }
    PORT_PROF(kDrawHudMapPageMarkers);
    const View& v = sCityView;
    const f32 ui = v.mUi;
    // Under the markers where they are over the map, so that none is hidden.
    DrawButtons(ui);
    port_ClipMinimap(v.mHole);
    const f32 z = ToF(spCitySprite->mZpos);
    std::vector<Spot> spots;
    DrawMarkers(v, z, true, &spots);
    f32 px, py, out;
    const bool player = ToScreen(v, ToF(spCitySprite->mXy.x), ToF(spCitySprite->mXy.y), 6.0f * ui, 1e9f, &px, &py, &out);
    spots.push_back(Spot{px, py, 12.0f * ui});
    DrawLabels(v, spots);
    DrawMarkers(v, z, true);
    // The cross at the middle, where Enter puts the waypoint.
    const f32 arm = 6.0f * ui, thin = 0.5f * ui;
    DrawRect(v.mCentreX - arm, v.mCentreY - thin, v.mCentreX + arm, v.mCentreY + thin, Rgba(1, 1, 1, 0.7f));
    DrawRect(v.mCentreX - thin, v.mCentreY - arm, v.mCentreX + thin, v.mCentreY + arm, Rgba(1, 1, 1, 0.7f));
    if (player)
    {
        View big = v;
        big.mUi = ui * 1.5f;
        big.mScale = 1;
        DrawPlayer(big, spCitySprite, px, py);
    }
    port_ClipMinimap(NULL);
#endif
}

const wchar_t* LegendName(s32 i)
{
#if defined(GTA2_PORT_SDL)
    if (i < 0 || i >= static_cast<s32>(sKey.size()))
    {
        return NULL;
    }
    const KeyRow& row = sKey[static_cast<size_t>(i)];
    return row.mGangName[0] ? row.mGangName : row.mName;
#else
    (void)i;
    return NULL;
#endif
}

void DrawLegendIcon(s32 i, f32 x, f32 y, f32 ui)
{
#if defined(GTA2_PORT_SDL)
    if (!LegendName(i))
    {
        return;
    }
    const KeyRow& row = sKey[static_cast<size_t>(i)];
    const View v = IconView(ui);
    switch (row.mLook)
    {
        case kTargetLook:
            DrawIcon(v, row.mSlot, x, y, TargetColour(1.0f), kTargetSize);
            break;
        case kPhoneLook:
        case kLockedLook:
            DrawPhone(v, row.mValue, x, y, row.mLook == kLockedLook ? kLockedAlpha : 1.0f);
            break;
        case kWaypointLook:
            DrawIcon(v, kWaypointSlot, x, y, Rgba(1, 1, 1, 1));
            break;
        case kTerritoryLook:
        {
            // The territory's tint behind its gang's icon.
            f32 rgb[3];
            GangColour(row.mValue, rgb);
            const f32 w = 7.0f * ui, h = 5.0f * ui;
            DrawRect(x - w - ui, y - h - ui, x + w + ui, y + h + ui, Rgba(0, 0, 0, 1));
            DrawRect(x - w, y - h, x + w, y + h, Rgba(rgb[0], rgb[1], rgb[2], 1));
            DrawGangIcon(v, row.mValue, x, y, 9.0f);
            break;
        }
        case kExploredLook:
        {
            // A patch of the MAP round the player, darkened as the MAP is for the unexplored.
            const Sprite* pSprite = PlayerSprite();
            const f32 w = 7.0f * ui, h = 5.0f * ui;
            const f32 u = pSprite ? ToF(pSprite->mXy.x) / kMapBlocks : 0.5f, t = pSprite ? ToF(pSprite->mXy.y) / kMapBlocks : 0.5f;
            const f32 du = 7.0f / kMapBlocks, dv = 5.0f / kMapBlocks;
            const f32 l = x - w, r = x + w, top = y - h, b = y + h;
            const f32 xyuv[24] = {l, top, u - du, t - dv, r, top, u + du, t - dv, r, b, u + du, t + dv,
                                  l, top, u - du, t - dv, r, b, u + du, t + dv, l, b, u - du, t + dv};
            const u32 white = Rgba(1, 1, 1, 1);
            const u32 colours[6] = {white, white, white, white, white, white};
            DrawRect(l - ui, top - ui, r + ui, b + ui, Rgba(0, 0, 0, 1));
            DrawPicture(kStyledSlot, 0, xyuv, colours, 6);
            if (row.mValue)
            {
                DrawRect(l, top, r, b, Rgba(0, 0, 0, kUnexploredShade));
            }
            break;
        }
        default:
            DrawIcon(v, row.mSlot, x, y, Rgba(1, 1, 1, 1));
            break;
    }
#else
    (void)i;
    (void)x;
    (void)y;
    (void)ui;
#endif
}

void DrawShade(f32 left, f32 top, f32 right, f32 bottom)
{
#if defined(GTA2_PORT_SDL)
    DrawRect(left, top, right, bottom, Rgba(0.0f, 0.0f, 0.0f, 1.0f));
#else
    (void)left;
    (void)top;
    (void)right;
    (void)bottom;
#endif
}
} // namespace PortMinimap
