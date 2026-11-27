#include <Main/Input/touch_buttons.h>
#include <Main/Save/save_blocks.h>
#include <Main/System/screen_fade.h>
#include <Main/System/game_math.h>
#include <Main/System/bg_image.h>
#include <Main/System/system_init.h>
#include <Main/System/sound_control.h>
#include <Main/System/game_util.h>
#include <Main/Scene/move_object.h>
#include <Main/Graphics/model.h>
#include <Main/Graphics/sprite_script.h>
#include <Main/Map/map_entries.h>
#include <Main/Graphics/script_data.h>
#include <Main/Graphics/gx_pool.h>
#include <Main/Graphics/texture_blocks.h>
#include <Main/clib.h>
#include <nitro/fx.h>
#include <nitro/gx.h>
#include <nitro/os.h>

void SetupMoveObj(MoveObj *moveObj, int sprite, int model, const Vec2i *pos, int drawOrder, int layer, int repeat) {
    moveObj->mPresent = TRUE;
    moveObj->mX = pos->x << 8;
    moveObj->mY = pos->y << 8;
    moveObj->mRepeat = repeat;
    moveObj->mDrawOrder = drawOrder;
    moveObj->mLayer = layer;
    moveObj->mSpeed = 0;
    moveObj->mFlags = 0;
    moveObj->mArrived = FALSE;
    moveObj->mTrailStart = 0;
    moveObj->mTrailEnd = 0;
    if (sprite < 0 && model < 0) {
        OS_Terminate();
    }
    if (sprite >= 0) {
        moveObj->mFlags |= 1;
        StartSprite(moveObj, gSpriteScripts[sprite]);
    }
    if (model >= 0) {
        moveObj->mFlags |= 2;
        moveObj->mScale = 0x1000;
    }
    UpdateMoveObj(moveObj, NULL);
    ClearAnimTracks();
}

void StartMoveObj(MoveObj *moveObj, int speed, const Vec2i *target, int limit) {
    moveObj->mSpeed = speed;
    moveObj->mTargetX = target->x << 8;
    moveObj->mTargetY = target->y << 8;
    moveObj->mStartX = moveObj->mX;
    moveObj->mStartY = moveObj->mY;
    moveObj->mProgress = 0;
    moveObj->mStayAtTarget = limit;
    moveObj->mArrived = FALSE;
}

void SetMoveObjTrail(MoveObj *moveObj, u16 trailStart, u16 trailEnd) {
    u16 i;
    int count = trailEnd - trailStart;
    if (count >= TRAIL_LEN) {
        count = TRAIL_LEN;
    }
    if ((u16) count != 0) {
        moveObj->mTrailStart = trailStart;
        moveObj->mTrailEnd = trailEnd;
        for (i = 0; i < TRAIL_LEN; i++) {
            moveObj->mTrail[i].x = -25600;
            moveObj->mTrail[i].y = -25600;
        }
    }
}

void StopMoveObj(MoveObj *moveObj) {
    moveObj->mPresent = FALSE;
    moveObj->mSpeed = 0;
}

BOOL UpdateMoveObj(MoveObj *moveObj, const Vec2i *pos) {
    int result = 0;
    if (moveObj->mPresent != 0) {
        int keep = TRUE;
        if (moveObj->mFlags & 1) {
            UpdateSprite(moveObj);
            if (moveObj->mSprite.mEnded == 0) {
                keep = FALSE;
            }
        }
        if (moveObj->mFlags & 2) {
            UpdateModelScript(&moveObj->mModel);
            if (moveObj->mModel.mReachedStep == 0) {
                keep = FALSE;
            }
            PlayObjectSe(&moveObj->mModel);
        }
        if (pos != NULL) {
            moveObj->mX = pos->x << 8;
            moveObj->mY = pos->y << 8;
        } else if (moveObj->mSpeed != 0) {
            int dx, dy;
            int oldX, oldY;
            int dist;
            int targetX, targetY;
            oldX = moveObj->mX;
            oldY = moveObj->mY;
            dx = (moveObj->mTargetX - moveObj->mStartX) >> 8;
            dy = (moveObj->mTargetY - moveObj->mStartY) >> 8;
            dist = Length2d(dx, dy);
            moveObj->mX = moveObj->mStartX + (moveObj->mProgress * dx) / (dist + 1);
            moveObj->mY = moveObj->mStartY + (moveObj->mProgress * dy) / (dist + 1);
            moveObj->mProgress += moveObj->mSpeed;
            targetX = moveObj->mTargetX;
            if (((oldX - targetX) != 0 ? (((oldX - targetX) >> 31) | 1) : 0) !=
                ((moveObj->mX - targetX) != 0 ? (((moveObj->mX - targetX) >> 31) | 1) : 0)) {
                moveObj->mX = targetX;
            }
            targetY = moveObj->mTargetY;
            if (((oldY - targetY) != 0 ? (((oldY - targetY) >> 31) | 1) : 0) !=
                ((moveObj->mY - targetY) != 0 ? (((moveObj->mY - targetY) >> 31) | 1) : 0)) {
                moveObj->mY = targetY;
            }
            if (moveObj->mX == moveObj->mTargetX && moveObj->mY == moveObj->mTargetY) {
                if (moveObj->mStayAtTarget == 0) {
                    int same = TRUE;
                    int i;
                    dx = moveObj->mTrailEnd - moveObj->mTrailStart;
                    if (dx > 0) {
                        for (i = 0; i < dx; i++) {
                            if (moveObj->mTargetX != moveObj->mTrail[i].x ||
                                moveObj->mTargetY != moveObj->mTrail[i].y) {
                                same = FALSE;
                                break;
                            }
                        }
                    }
                    if (same) {
                        keep = TRUE;
                        moveObj->mRepeat = 0;
                    }
                }
                if (moveObj->mArrived == FALSE) {
                    result = 1;
                    moveObj->mArrived = TRUE;
                }
            }
        }
        {
            int n = moveObj->mTrailEnd - moveObj->mTrailStart;
            if (n > 0) {
                int i = n - 1;
                for (; i > 0; i--) {
                    moveObj->mTrail[i] = moveObj->mTrail[i - 1];
                }
                moveObj->mTrail[0].x = moveObj->mX;
                moveObj->mTrail[0].y = moveObj->mY;
            }
        }
        if (keep && moveObj->mRepeat == 0) {
            moveObj->mPresent = FALSE;
        }
    }
    return result;
}

// The screen position of the object. When y has passed the edge of *layer's screen toward the other screen
// (y < -0x1e00 or y > 0xde00, depending on which screen is on top), switches *layer to the other layer and moves the
// y position by 252.
void GetMoveObjDrawPos(MoveObj *moveObj, int *outX, int *outY, int *layer) {
    int lcdSwapped = IsLcdSwapped();
    *outX = moveObj->mX >> 8;
    *outY = moveObj->mY >> 8;
    if (*layer == 1) {
        if ((lcdSwapped && moveObj->mY > 0xde00) || (!lcdSwapped && moveObj->mY < -0x1e00)) {
            *layer = 2;
            *outY = lcdSwapped ? *outY - 252 : *outY + 252;
            return;
        }
    }
    if (*layer == 2) {
        if ((lcdSwapped && moveObj->mY < -0x1e00) || (!lcdSwapped && moveObj->mY > 0xde00)) {
            *layer = 1;
            *outY = lcdSwapped ? *outY + 252 : *outY - 252;
        }
    }
}

void DrawMoveObj(MoveObj *moveObj) {
    MoveObj trailCopy;
    DrawParams params;
    int screenX;
    int screenY;
    int layer;
    int i;
    if (moveObj->mPresent != 0) {
        if (moveObj->mFlags & 1) {
            layer = moveObj->mLayer;
            if (moveObj->mSpeed == 0 || moveObj->mStayAtTarget != 0 || moveObj->mX != moveObj->mTargetX ||
                moveObj->mY != moveObj->mTargetY) {
                GetMoveObjDrawPos(moveObj, &screenX, &screenY, &layer);
                DrawSpriteReturnOne(moveObj->mSprite.mSpriteId, moveObj->mX >> 8, screenY, moveObj->mDrawOrder, -1,
                                    layer);
            }
            if (moveObj->mTrailEnd - moveObj->mTrailStart > 0) {
                for (i = 0; i < moveObj->mTrailEnd - moveObj->mTrailStart; i++) {
                    trailCopy = *moveObj;
                    trailCopy.mTrailStart = trailCopy.mTrailEnd = 0;
                    trailCopy.mSprite.mSpriteId = moveObj->mSprite.mSpriteId + moveObj->mTrailStart + i;
                    trailCopy.mX = moveObj->mTrail[i].x;
                    trailCopy.mY = moveObj->mTrail[i].y;
                    trailCopy.mDrawOrder = moveObj->mDrawOrder + 1 >= 255 ? 255 : moveObj->mDrawOrder + 1;
                    DrawMoveObj(&trailCopy);
                }
            }
        }
        if (moveObj->mFlags & 2) {
            SetOrthoDrawParams(&params, moveObj->mX >> 8, moveObj->mY >> 8, -0x3000, moveObj->mScale, 0x8000, -1, 0);
            params.mTexAnimMask = -1;
            params.mMatAnimMask = -1;
            DrawModelFileEx(moveObj->mModel.mId, &params, &moveObj->mModel, 0);
            SetupCameraViewEx(0);
        }
    } else {
        ClearAnimTracks();
    }
}

// The screen set-up of many states: one system frame (UpdateSystemAndWait), SetFaded(3), ResetKeys, the release of
// the texture layers and the gx pool, ResetVramBanks, ResetTouchButtons(0, 0), the LCD swap, texture layers 1 and 2
// (with layer1Mode and layer2Mode), the gx pool (with texVramSizeKb and plttVramSizeKb), the images layer1Image on
// layer 1 and layer2Image on layer 2 when not 0, and the 3D display registers (SetupGxDisplay).
void ResetAndSetupGraphics(int lcdSwap, int layer1Image, int layer2Image, int texVramSizeKb, int plttVramSizeKb,
                           int layer1Mode, int layer2Mode) {
    UpdateSystemAndWait();
    SetFaded(3);
    ResetKeys();
    ReleaseTextureLayers();
    ReleaseGxPool();
    ResetVramBanks();
    ResetTouchButtons(0, 0);
    SetLcdSwap(lcdSwap);
    SetupTextureLayer(0x10cb, 0x10ca, 0x10cc, layer1Mode, 1);
    SetupTextureLayer(0x10cb, 0x10ca, 0x10cc, layer2Mode, 2);
    InitGxPool(0x1c7, 0x1c6, texVramSizeKb, plttVramSizeKb);
    if (layer1Image != 0) {
        LoadImage(layer1Image, 1);
    }
    if (layer2Image != 0) {
        LoadImage(layer2Image, 2);
    }
    SetupGxDisplay();
}
