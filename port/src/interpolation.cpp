#include "interpolation.hpp"
#include "Camera.hpp"
#include "Car.hpp"
#include "Game.hpp"
#include "Hud.hpp"
#include "Object_3C.hpp"
#include "char.hpp"
#include "Ped.hpp"
#include "Player.hpp"
#include "collide.hpp"
#include "sprite.hpp"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

namespace PortInterp
{
namespace
{
// Fix16 units: one block is 16384. A sprite or the camera moving further in one step jumped (respawn,
// teleport, a new use of the same sprite): it is drawn where it is.
const s32 kMaxStepMove = 2 * 16384;
const s32 kMaxCameraStepMove = 4 * 16384;
// Ang16 units: 1440 a turn. A sprite turning more than this in one step snapped round.
const s32 kMaxStepTurn = 360;
const s32 kTurn = 1440;
// Grid cells around the last drawn view whose sprites are kept: what one step can bring into view.
const s32 kMargin = (kMaxStepMove + kMaxCameraStepMove) / 16384 + 2;

// Fix16 pixels of a 480 line screen, scaled to the screen's height: an arrow moving further in one step
// found a new target or came back into view.
const s32 kMaxArrowStepMove = 64 * 16384;
const s32 kArrowScreenHeight = 480;
const s32 kNumHudArrows = sizeof(gHud_2B00->mArrows.mArray) / sizeof(gHud_2B00->mArrows.mArray[0]);
// The HUD's arrows, then the marker over the player under a roof.
const s32 kNumArrows = kNumHudArrows + 1;

const s32 kNumSprites = sizeof(gSpritePool->mPool.mPool) / sizeof(gSpritePool->mPool.mPool[0]);
// Past this many, the sprites are drawn where they are.
const s32 kMaxKept = 512;
// The kept sprites and the objects drawn on a car or a ped.
const s32 kMaxSaved = 2 * kMaxKept;

struct Pose
{
    s32 mX;
    s32 mY;
    s32 mZ;
    s16 mRot;
    s16 mId; // 0: no live sprite, or not kept
};

struct Shape
{
    SpriteShape* mpShape;
    u8 mBytes[sizeof(SpriteShape)];

    void Save(SpriteShape* pShape)
    {
        mpShape = pShape;
        if (pShape)
        {
            memcpy(mBytes, pShape, sizeof(SpriteShape));
        }
    }

    bool UpToDate() const
    {
        return mpShape && reinterpret_cast<const SpriteShape*>(mBytes)->mBboxUpToDate;
    }

    void Restore(SpriteShape* pCurrent) const
    {
        if (mpShape && pCurrent == mpShape)
        {
            memcpy(mpShape, mBytes, sizeof(SpriteShape));
        }
    }
};

struct Saved
{
    Sprite* mpSprite;
    Pose mPose;
    char_type mZCol;
    Shape mVisual;
    Shape mCollision;
};

// The poses before the step of the kept sprites (sKept, by slot): those of the sprite grids around the drawn view.
Pose sPoses[kNumSprites];
bool sTaken[kNumSprites];
s32 sKept[kMaxKept];
s32 sNumKept;
WorldRect sDrawn;
bool sDrawnValid;
Camera* spCamera;
CameraPos sCameraPos;
bool sValid;

struct ArrowRef
{
    Fix16* mpX;
    Fix16* mpY;
    Ang16* mpRot;
    bool mShown;
    ArrowTrace* mpTraces[2]; // the world places it points to, NULL for the marker
};

// Where a trace aims and at what: a new target is drawn where it is
struct AimPose
{
    s32 mX;
    s32 mY;
    s32 mZ;
    s32 mType;
    const void* mpTarget;
};

struct ArrowPose
{
    s32 mX;
    s32 mY;
    s16 mRot;
    bool mShown; // a hidden arrow keeps the spot it was last shown at
    AimPose mAims[2];
};
ArrowPose sArrows[kNumArrows];
ArrowPose sArrowsDrawn[kNumArrows];
bool sArrowsApplied;

Saved sSaved[kMaxSaved];
s32 sNumSaved;
s32 sSavedAt[kNumSprites]; // each sprite's index in sSaved plus one, 0: none
bool sOnOwner[kNumSprites]; // drawn on the car or ped it is on (ApplyAttached)
u32 sMoved;
u32 sJumped;
u32 sSnapped;
bool sMeasure = getenv("GTA2_LOOP_TRACE") != NULL;
u32 sObjOff;
f32 sObjWorst;
Camera* spAppliedCamera;
u8 sCameraBytes[sizeof(Camera)];

ArrowRef ArrowAt(s32 i)
{
    ArrowRef ref;
    if (i < kNumHudArrows)
    {
        Hud_Arrow& arrow = gHud_2B00->mArrows.mArray[i];
        ref.mpX = &arrow.mScreenPosX;
        ref.mpY = &arrow.mScreenPosY;
        ref.mpRot = &arrow.mRotation;
        ref.mShown = !arrow.HasNeitherTarget() && arrow.IsVisible();
        ref.mpTraces[0] = &arrow.mTargets.mPrimaryTarget;
        ref.mpTraces[1] = &arrow.mTargets.mSecondaryTarget;
    }
    else
    {
        Hud_UnderRoofArrowMarker& marker = gHud_2B00->mUnderRoofArrowMarker;
        ref.mpX = &marker.mScreenX;
        ref.mpY = &marker.mScreenY;
        ref.mpRot = &marker.mRotation;
        ref.mShown = marker.mPedUnderSolid;
        ref.mpTraces[0] = ref.mpTraces[1] = NULL;
    }
    return ref;
}

const void* TargetOf(const ArrowTrace& trace)
{
    switch (trace.mTargetType)
    {
        case ArrowTargetType::Ped_2:
            return trace.mPed;
        case ArrowTargetType::Car_3:
            return trace.mCar;
        case ArrowTargetType::Object_4:
        case ArrowTargetType::InfoPhone_5:
            return trace.mObj;
        case ArrowTargetType::Player_6:
            return trace.mPlayer;
        default:
            return NULL;
    }
}

ArrowPose PoseOf(const ArrowRef& arrow)
{
    ArrowPose pose;
    pose.mX = arrow.mpX->mValue;
    pose.mY = arrow.mpY->mValue;
    pose.mRot = arrow.mpRot->rValue;
    pose.mShown = arrow.mShown;
    for (s32 t = 0; t < 2; t++)
    {
        const ArrowTrace* pTrace = arrow.mpTraces[t];
        AimPose& aim = pose.mAims[t];
        aim = AimPose{};
        if (pTrace)
        {
            aim.mX = pTrace->mAimX.mValue;
            aim.mY = pTrace->mAimY.mValue;
            aim.mZ = pTrace->mAimZ.mValue;
            aim.mType = pTrace->mTargetType;
            aim.mpTarget = TargetOf(*pTrace);
        }
    }
    return pose;
}

Pose PoseOf(const Sprite& sprite)
{
    Pose pose;
    pose.mX = sprite.mXy.x.mValue;
    pose.mY = sprite.mXy.y.mValue;
    pose.mZ = sprite.mZpos.mValue;
    pose.mRot = sprite.mRotation.rValue;
    pose.mId = sprite.mInstanceId;
    return pose;
}

s32 Abs(s32 v)
{
    return v < 0 ? -v : v;
}

s32 Lerp(s32 prev, s32 cur, f32 alpha)
{
    const f64 v = prev + static_cast<f64>(cur - prev) * alpha;
    return static_cast<s32>(v < 0 ? v - 0.5 : v + 0.5);
}

// The shortest way round, in [-720, 720).
s32 TurnBetween(s32 prev, s32 cur)
{
    return ((cur - prev) % kTurn + kTurn + kTurn / 2) % kTurn - kTurn / 2;
}

Camera* ViewCamera()
{
    return gGame_0x40 && gGame_0x40->mDrawPlayer ? &gGame_0x40->mDrawPlayer->mViewCamera : NULL;
}

s32 SlotOf(const Sprite* pSprite)
{
    return static_cast<s32>(pSprite - gSpritePool->mPool.mPool);
}

const Saved* SavedOf(s32 slot)
{
    return sSavedAt[slot] ? &sSaved[sSavedAt[slot] - 1] : NULL;
}

// Its place as the step left it, put back after the draw (Restore). False when full: then it is drawn where it is.
bool Save(Sprite& sprite)
{
    if (sNumSaved >= kMaxSaved)
    {
        return false;
    }
    Saved& saved = sSaved[sNumSaved++];
    saved.mpSprite = &sprite;
    saved.mPose = PoseOf(sprite);
    saved.mZCol = sprite.mZCol;
    saved.mVisual.Save(sprite.mpVisualShape);
    saved.mCollision.Save(sprite.mpCollisionShape != sprite.mpVisualShape ? sprite.mpCollisionShape : NULL);
    sSavedAt[SlotOf(&sprite)] = sNumSaved;
    return true;
}

void ClearSaved()
{
    for (s32 i = 0; i < sNumSaved; i++)
    {
        const s32 slot = SlotOf(sSaved[i].mpSprite);
        sSavedAt[slot] = 0;
        sOnOwner[slot] = false;
    }
    sNumSaved = 0;
}

void ApplySprite(Sprite& sprite, const Pose& prev, f32 alpha)
{
    const Pose cur = PoseOf(sprite);
    if (!cur.mId || cur.mId != prev.mId)
    {
        return;
    }
    const bool moved = cur.mX != prev.mX || cur.mY != prev.mY || cur.mZ != prev.mZ;
    s32 turn = TurnBetween(prev.mRot, cur.mRot);
    if (Abs(turn) > kMaxStepTurn)
    {
        turn = 0;
        sSnapped++;
    }
    if (!moved && !turn)
    {
        return;
    }
    if (Abs(cur.mX - prev.mX) > kMaxStepMove || Abs(cur.mY - prev.mY) > kMaxStepMove || Abs(cur.mZ - prev.mZ) > kMaxStepMove)
    {
        sJumped++;
        return;
    }
    if (!Save(sprite))
    {
        return;
    }
    sMoved++;
    sprite.mXy.x.mValue = Lerp(prev.mX, cur.mX, alpha);
    sprite.mXy.y.mValue = Lerp(prev.mY, cur.mY, alpha);
    sprite.mZpos.mValue = Lerp(prev.mZ, cur.mZ, alpha);
    sprite.mRotation.rValue = static_cast<s16>(cur.mRot - turn + Lerp(0, turn, alpha));
    sprite.mRotation.Normalize();
    sprite.InvalidateZColAndBBoxes();
}

// The caches the draw fills (bounding boxes, z layer) are left as a draw at the real positions leaves them.
void RestoreSprite(const Saved& saved)
{
    Sprite& sprite = *saved.mpSprite;
    const bool visualFilled = sprite.mpVisualShape && sprite.mpVisualShape->mBboxUpToDate && !saved.mVisual.UpToDate();
    const bool collisionFilled = saved.mCollision.mpShape && sprite.mpCollisionShape == saved.mCollision.mpShape &&
                                 sprite.mpCollisionShape->mBboxUpToDate && !saved.mCollision.UpToDate();
    const bool zColFilled = saved.mZCol == -1 && sprite.mZCol != -1;

    sprite.mXy.x.mValue = saved.mPose.mX;
    sprite.mXy.y.mValue = saved.mPose.mY;
    sprite.mZpos.mValue = saved.mPose.mZ;
    sprite.mRotation.rValue = saved.mPose.mRot;
    sprite.mZCol = saved.mZCol;
    saved.mVisual.Restore(sprite.mpVisualShape);
    saved.mCollision.Restore(sprite.mpCollisionShape);
    if (visualFilled)
    {
        sprite.mpVisualShape->mBboxUpToDate = false;
        sprite.mpVisualShape->UpdateRotatedBoundingBox(sprite.mXy.x, sprite.mXy.y, sprite.mZpos, sprite.mRotation);
    }
    if (collisionFilled)
    {
        sprite.mpCollisionShape->mBboxUpToDate = false;
        sprite.UpdateCollisionBoundsIfNeeded();
    }
    if (zColFilled)
    {
        sprite.ComputeZLayer();
    }
}

// Where an object attached to a car goes for a car at <x, y, rot>, as AttachedSprite::UpdateAttached puts it
void AttachedPlace(const AttachedSprite& a, Fix16 x, Fix16 y, Ang16 rot, Fix16* pX, Fix16* pY)
{
    *pX = x;
    *pY = y;
    if (a.mOffsetX != Fix16(0) || a.mOffsetY != Fix16(0))
    {
        Fix16 ox = a.mOffsetX;
        Fix16 oy = a.mOffsetY;
        Ang16::RotateVector(ox, oy, rot);
        *pX = x + ox;
        *pY = y + oy;
    }
}

// The objects on a car (its flames, smoke, lights, a roof turret) or a ped (its fire) drawn where it is drawn: lerped on
// their own, an object made this step (drawn where the step put it) would be off it. Not on a car that turned further
// than a car steers in a step (a train's carriage at a corner, whose lights stay put while it is drawn turning)
const s32 kMaxAttachedTurn = 90;

struct Owner
{
    Sprite* mpSprite;
    SpriteList* mpList;
    Pose mAtStep;
};
std::vector<Owner> sOwners;

void ApplyAttached()
{
    for (size_t i = 0; i < sOwners.size(); i++)
    {
        Sprite* pOwner = sOwners[i].mpSprite;
        const Pose& step = sOwners[i].mAtStep;
        const Pose& before = sPoses[SlotOf(pOwner)];
        if (before.mId != step.mId || Abs(TurnBetween(before.mRot, step.mRot)) > kMaxAttachedTurn)
        {
            continue;
        }
        Fix16 stepX, stepY;
        stepX.mValue = step.mX;
        stepY.mValue = step.mY;
        Ang16 stepRot;
        stepRot.rValue = step.mRot;
        for (AttachedSprite* a = sOwners[i].mpList->mP18; a; a = a->mpNext)
        {
            Sprite* pSprite = a->mpSprite;
            if (!pSprite || !pSprite->AsObject2C())
            {
                continue;
            }
            // Only one the step put on it (an object that left it keeps its own place)
            Fix16 x, y;
            AttachedPlace(*a, stepX, stepY, stepRot, &x, &y);
            const s32 slot = SlotOf(pSprite);
            const Saved* pSaved = SavedOf(slot);
            const Pose real = pSaved ? pSaved->mPose : PoseOf(*pSprite);
            if (Abs(real.mX - x.mValue) > 4 || Abs(real.mY - y.mValue) > 4)
            {
                continue;
            }
            if (!pSaved && !Save(*pSprite))
            {
                continue;
            }
            sOnOwner[slot] = true;
            AttachedPlace(*a, pOwner->mXy.x, pOwner->mXy.y, pOwner->mRotation, &x, &y);
            pSprite->mXy.x = x;
            pSprite->mXy.y = y;
            pSprite->mZpos = pOwner->mZpos;
            pSprite->mRotation = pOwner->mRotation + a->mOffsetRot;
            pSprite->mRotation.Normalize();
            pSprite->InvalidateZColAndBBoxes();
            // On a car, the higher of its layer and the car's, as the step gives it (PropagateMaxZLayer)
            if (pOwner->AsCar() && pSprite->ComputeZLayer() < pOwner->ComputeZLayer())
            {
                pSprite->set_z_col(pOwner->ComputeZLayer());
            }
        }
    }
}

bool IsCarOrPed(const Sprite& sprite)
{
    return sprite.mSpriteTypeEnum == sprite_types_enum::car_2 || sprite.mSpriteTypeEnum == sprite_types_enum::ped_3;
}

// GTA2_LOOP_TRACE's objs: the objects drawn other than between their places before and after the step, and the worst
// of them (blocks)
void Measure(f32 alpha)
{
    sObjOff = 0;
    sObjWorst = 0;
    for (s32 i = 0; sMeasure && i < kNumSprites; i++)
    {
        const Sprite& sprite = gSpritePool->mPool.mPool[i];
        if (!sprite.mInstanceId || IsCarOrPed(sprite) || sOnOwner[i])
        {
            continue;
        }
        const Saved* pSaved = SavedOf(i);
        const Pose cur = pSaved ? pSaved->mPose : PoseOf(sprite);
        const Pose& from = sPoses[i];
        s32 x = cur.mX, y = cur.mY;
        if (from.mId == cur.mId && Abs(cur.mX - from.mX) <= kMaxStepMove && Abs(cur.mY - from.mY) <= kMaxStepMove &&
            Abs(cur.mZ - from.mZ) <= kMaxStepMove)
        {
            x = Lerp(from.mX, cur.mX, alpha);
            y = Lerp(from.mY, cur.mY, alpha);
        }
        const f32 dx = static_cast<f32>(sprite.mXy.x.mValue - x), dy = static_cast<f32>(sprite.mXy.y.mValue - y);
        const f32 off = sqrtf(dx * dx + dy * dy) / 16384.0f;
        if (off > 1.0f / 16)
        {
            sObjOff++;
            sObjWorst = off > sObjWorst ? off : sObjWorst;
        }
    }
}

// Kept for the next draw from this pose; false when the list is full.
bool Keep(Sprite* pSprite, const Pose& pose)
{
    const s32 i = SlotOf(pSprite);
    if (!sTaken[i])
    {
        if (sNumKept >= kMaxKept)
        {
            return false;
        }
        sTaken[i] = true;
        sKept[sNumKept++] = i;
    }
    sPoses[i] = pose;
    return true;
}

s32 Cell(Fix16 v, s32 margin)
{
    const s32 cell = v.ToInt() + margin;
    return cell < 0 ? 0 : (cell > 255 ? 255 : cell);
}

// The sprites a draw would take from this grid in the rect, each once.
void KeepGrid(const SpriteGrid* pGrid, s32 left, s32 right, s32 top, s32 bottom)
{
    for (s32 y = top; pGrid && y <= bottom; y++)
    {
        for (const GridCell* pCell = pGrid->Row(y); pCell && pCell->mX <= right; pCell = pCell->mpNext)
        {
            for (const GridSpriteLink* pLink = pCell->mX >= left ? pCell->mpSpriteLinks : NULL; pLink; pLink = pLink->mpNext)
            {
                Sprite* pSprite = pLink->mpSprite;
                const s32 i = SlotOf(pSprite);
                if (i >= 0 && i < kNumSprites && !sTaken[i] && pSprite->IsTypeAbove1() && !Keep(pSprite, PoseOf(*pSprite)))
                {
                    return;
                }
            }
        }
    }
}
} // namespace

void Snapshot()
{
    for (s32 i = 0; i < sNumKept; i++)
    {
        sTaken[sKept[i]] = false;
        sPoses[sKept[i]].mId = 0;
    }
    sNumKept = 0;
    sValid = gSpritePool && ViewCamera();
    if (!sValid)
    {
        return;
    }
    spCamera = ViewCamera();
    sCameraPos = spCamera->mCurPos;

    WorldRect rect = spCamera->mViewBounds;
    if (sDrawnValid)
    {
        rect.mLeft = sDrawn.mLeft < rect.mLeft ? sDrawn.mLeft : rect.mLeft;
        rect.mRight = sDrawn.mRight > rect.mRight ? sDrawn.mRight : rect.mRight;
        rect.mTop = sDrawn.mTop < rect.mTop ? sDrawn.mTop : rect.mTop;
        rect.mBottom = sDrawn.mBottom > rect.mBottom ? sDrawn.mBottom : rect.mBottom;
    }
    const s32 left = Cell(rect.mLeft, -kMargin);
    const s32 right = Cell(rect.mRight, kMargin);
    const s32 top = Cell(rect.mTop, -kMargin);
    const s32 bottom = Cell(rect.mBottom, kMargin);
    KeepGrid(gSpriteGrid_1, left, right, top, bottom);
    KeepGrid(gSpriteGrid_2, left, right, top, bottom);
    KeepGrid(gSpriteGrid_3, left, right, top, bottom);
    for (s32 i = 0; gHud_2B00 && i < kNumArrows; i++)
    {
        sArrows[i] = PoseOf(ArrowAt(i));
    }
}

void Clear()
{
    sValid = false;
    sDrawnValid = false;
}

void LaidMoving(Sprite* pSprite, s32 dx, s32 dy)
{
    if (!sValid || !gSpritePool)
    {
        return;
    }
    const s32 i = SlotOf(pSprite);
    if (i < 0 || i >= kNumSprites)
    {
        return;
    }
    Pose from = PoseOf(*pSprite);
    from.mX -= dx;
    from.mY -= dy;
    Keep(pSprite, from);
}

void Apply(f32 alpha)
{
    ClearSaved();
    spAppliedCamera = NULL;
    if (!sValid || !gSpritePool || ViewCamera() != spCamera)
    {
        return;
    }
    sOwners.clear();
    for (Car* pCar = gCar_BC_Pool ? gCar_BC_Pool->mPool.mpPrev : NULL; pCar; pCar = pCar->mpNext)
    {
        if (pCar->mCarSprite && pCar->mAttachments.mP18)
        {
            Owner owner = {pCar->mCarSprite, &pCar->mAttachments, PoseOf(*pCar->mCarSprite)};
            sOwners.push_back(owner);
        }
    }
    for (s32 k = 0; k < sNumKept; k++)
    {
        Sprite& sprite = gSpritePool->mPool.mPool[sKept[k]];
        Char* pChar = sprite.mInstanceId ? sprite.AsCharB4() : NULL;
        if (pChar && pChar->mObj2c.mP18)
        {
            Owner owner = {&sprite, &pChar->mObj2c, PoseOf(sprite)};
            sOwners.push_back(owner);
        }
    }
    for (s32 k = 0; k < sNumKept; k++)
    {
        ApplySprite(gSpritePool->mPool.mPool[sKept[k]], sPoses[sKept[k]], alpha);
    }
    ApplyAttached();
    Measure(alpha);

    Camera* pCamera = spCamera;
    const CameraPos cur = pCamera->mCurPos;
    const CameraPos& prev = sCameraPos;
    if (Abs(cur.mX.mValue - prev.mX.mValue) <= kMaxCameraStepMove && Abs(cur.mY.mValue - prev.mY.mValue) <= kMaxCameraStepMove &&
        Abs(cur.mZ.mValue - prev.mZ.mValue) <= kMaxCameraStepMove)
    {
        memcpy(sCameraBytes, pCamera, sizeof(Camera));
        spAppliedCamera = pCamera;
        pCamera->mCurPos.mX.mValue = Lerp(prev.mX.mValue, cur.mX.mValue, alpha);
        pCamera->mCurPos.mY.mValue = Lerp(prev.mY.mValue, cur.mY.mValue, alpha);
        pCamera->mCurPos.mZ.mValue = Lerp(prev.mZ.mValue, cur.mZ.mValue, alpha);
        pCamera->mCurPos.mZoom.mValue = Lerp(prev.mZoom.mValue, cur.mZoom.mValue, alpha);
        pCamera->UpdateBoundaries();
    }

    // The HUD's arrows: their screen spot and angle are worked out once a step, from the player and the camera.
    sArrowsApplied = gHud_2B00 != NULL;
    const s32 height = pCamera->mScreenPxHeight > 0 ? pCamera->mScreenPxHeight : kArrowScreenHeight;
    const s32 maxArrowMove = static_cast<s32>(static_cast<long long>(kMaxArrowStepMove) * height / kArrowScreenHeight);
    for (s32 i = 0; sArrowsApplied && i < kNumArrows; i++)
    {
        const ArrowRef arrow = ArrowAt(i);
        const ArrowPose cur = PoseOf(arrow);
        const ArrowPose& prev = sArrows[i];
        const s32 turn = TurnBetween(prev.mRot, cur.mRot);
        sArrowsDrawn[i] = cur;
        if (prev.mShown && cur.mShown && Abs(cur.mX - prev.mX) <= maxArrowMove && Abs(cur.mY - prev.mY) <= maxArrowMove && Abs(turn) <= kMaxStepTurn)
        {
            arrow.mpX->mValue = Lerp(prev.mX, cur.mX, alpha);
            arrow.mpY->mValue = Lerp(prev.mY, cur.mY, alpha);
            arrow.mpRot->rValue = static_cast<s16>(cur.mRot - turn + Lerp(0, turn, alpha));
            arrow.mpRot->Normalize();
        }
        for (s32 t = 0; arrow.mpTraces[0] && t < 2; t++)
        {
            const AimPose& a = prev.mAims[t];
            const AimPose& b = cur.mAims[t];
            if (a.mType == b.mType && a.mpTarget == b.mpTarget && Abs(b.mX - a.mX) <= kMaxStepMove && Abs(b.mY - a.mY) <= kMaxStepMove &&
                Abs(b.mZ - a.mZ) <= kMaxStepMove)
            {
                arrow.mpTraces[t]->mAimX.mValue = Lerp(a.mX, b.mX, alpha);
                arrow.mpTraces[t]->mAimY.mValue = Lerp(a.mY, b.mY, alpha);
                arrow.mpTraces[t]->mAimZ.mValue = Lerp(a.mZ, b.mZ, alpha);
            }
        }
    }
}

void Drawn()
{
    const Camera* pCamera = ViewCamera();
    sDrawnValid = pCamera != NULL;
    sDrawn = pCamera ? pCamera->mViewBounds : sDrawn;
}

void Restore()
{
    for (s32 i = 0; sArrowsApplied && i < kNumArrows; i++)
    {
        const ArrowRef arrow = ArrowAt(i);
        arrow.mpX->mValue = sArrowsDrawn[i].mX;
        arrow.mpY->mValue = sArrowsDrawn[i].mY;
        arrow.mpRot->rValue = sArrowsDrawn[i].mRot;
        for (s32 t = 0; arrow.mpTraces[0] && t < 2; t++)
        {
            arrow.mpTraces[t]->mAimX.mValue = sArrowsDrawn[i].mAims[t].mX;
            arrow.mpTraces[t]->mAimY.mValue = sArrowsDrawn[i].mAims[t].mY;
            arrow.mpTraces[t]->mAimZ.mValue = sArrowsDrawn[i].mAims[t].mZ;
        }
    }
    sArrowsApplied = false;
    if (spAppliedCamera)
    {
        memcpy(spAppliedCamera, sCameraBytes, sizeof(Camera));
        spAppliedCamera = NULL;
    }
    for (s32 i = sNumSaved; i-- > 0;)
    {
        RestoreSprite(sSaved[i]);
    }
    ClearSaved();
}

bool Steered(const Sprite* pSprite)
{
    const s32 i = gSpritePool ? SlotOf(pSprite) : -1;
    if (i < 0 || i >= kNumSprites)
    {
        return true;
    }
    // In a draw the sprite is drawn turned part of the way: its place at the step is the one saved
    const Saved* pSaved = SavedOf(i);
    const s32 rot = pSaved ? pSaved->mPose.mRot : pSprite->mRotation.rValue;
    return sPoses[i].mId != pSprite->mInstanceId || Abs(TurnBetween(sPoses[i].mRot, rot)) <= kMaxAttachedTurn;
}

void ObjectCounts(u32* pOff, f32* pWorst)
{
    *pOff = sObjOff;
    *pWorst = sObjWorst;
}

void TakeCounts(u32* pMoved, u32* pJumped, u32* pSnapped)
{
    *pMoved = sMoved;
    *pJumped = sJumped;
    *pSnapped = sSnapped;
    sMoved = 0;
    sJumped = 0;
    sSnapped = 0;
}
} // namespace PortInterp
