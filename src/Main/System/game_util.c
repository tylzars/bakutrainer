#include <Main/Input/touch_buttons.h>
#include <Main/System/random_angle.h>
#include <Main/System/game_math.h>
#include <Main/System/state_flow.h>
#include <Main/System/game_util.h>
#include <Main/Graphics/text_draw.h>
#include <Main/Graphics/model.h>
#include <Main/Sound/wave_player.h>
#include <Main/Graphics/sprite_script.h>
#include <Main/Map/map_entries.h>
#include <Main/Graphics/script_data.h>
#include <Main/System/system_init.h>
#include <Main/clib.h>
#include <nitro/fx.h>
#include <nitro/gx.h>
#include <nitro/os.h>
#include <stdarg.h>
#include <stdio.h>

// DrawFormattedTextOnLayer2 and DrawFormattedTextOnLayer1 draw with font gFont0b70, width 240.
void DrawFormattedTextOnLayer2(int textX, int textY, const char *format, ...) {
    char buf[256];
    va_list args;
    va_start(args, format);
    vsprintf(buf, format, args);
    DrawText(textX, textY, gFont0b70, buf, 0, 240, 16, 2);
}

void DrawFormattedTextOnLayer1(int textX, int textY, const char *format, ...) {
    char buf[256];
    va_list args;
    va_start(args, format);
    vsprintf(buf, format, args);
    DrawText(textX, textY, gFont0b70, buf, 0, 240, 16, 1);
}

// Does nothing; UpdateLangMenu calls it with 0x10 or 0x20 and a format string.
void LangMenuFormatNop(int line, const char *format, ...) {}

// Moves *value toward target by 1/steps of the distance (at least one unit); returns 1 while it is still moving.
int EaseToward(s32 *value, s32 target, int steps) {
    if (steps <= 1) {
        *value = target;
    } else if (*value != target) {
        s32 diff = target - *value;
        s32 sign = diff != 0 ? (diff >> 31) | 1 : 0;
        s32 step = diff / steps;
        *value += step + sign;
        return 1;
    }
    return 0;
}

// EaseToward for each component; returns how many components are still moving.
int EaseVecToward(VecFx32 *vec, VecFx32 target, int steps) {
    int moving = 0;
    moving += EaseToward(&vec->x, target.x, steps);
    moving += EaseToward(&vec->y, target.y, steps);
    moving += EaseToward(&vec->z, target.z, steps);
    return moving;
}

// Moves *angle toward target by 1/steps of the distance. When more than 0x8000 apart it heads for target + 0xffff
// instead and wraps back below 0x10000, which is the shorter way only when target is below *angle.
int EaseAngleToward(s32 *angle, s32 target, int steps) {
    int moving;
    s32 distance = target - *angle;
    s32 wrapTarget = target + 0xffff;
    if (distance < 0) {
        distance = -distance;
    }
    if (distance > 0x8000) {
        moving = EaseToward(angle, wrapTarget, steps);
        if (*angle > 0xffff) {
            *angle -= 0xffff;
        }
    } else {
        moving = EaseToward(angle, target, steps);
    }
    return moving;
}

// Moves *value toward zero by delta and stops at zero.
int MoveTowardZero(s32 *value, int delta) {
    s8 sign = *value != 0 ? (*value >> 31) | 1 : 0;
    *value = *value + -sign * delta;
    if (sign != (*value != 0 ? (*value >> 31) | 1 : 0)) {
        *value = 0;
    }
    return *value;
}

void DrawModelFileAtPos(u32 modelFileId, const VecFx32 *pos, u32 framePlusOne, u32 angle, int scale, int flags) {
    DrawParams drawParams;
    memset(&drawParams, 0, sizeof(drawParams));
    drawParams.mPos.x = pos->x;
    drawParams.mPos.y = pos->y;
    drawParams.mPos.z = pos->z;
    drawParams.mUnk_38 = angle;
    if (scale != 0) {
        drawParams.mUnk_43 = 2;
        drawParams.mUnk_28 = scale;
    }
    if (framePlusOne != 0) {
        drawParams.mUnk_34 = -1;
        drawParams.mUnk_30 = -1;
        drawParams.mUnk_2c = -1;
        drawParams.mUnk_3e = framePlusOne - 1;
    }
    DrawModelFile(modelFileId, &drawParams, flags);
}

// `index` is a map entry id (group in the high byte, key in the low byte).
void DrawModelFileAtMapEntry(u32 modelFileId, int index, int framePlusOne, int angle, int scale, int flags) {
    VecFx32 entryPos;
    GetMapEntryPosById(index, &entryPos);
    DrawModelFileAtPos(modelFileId, &entryPos, framePlusOne, angle, scale, flags);
}

// Draws model file 0x1c5 at *src with y lowered by dy, at the scale given.
void DrawModelFileBelowPos(const VecFx32 *src, int dy, int scale) {
    VecFx32 loweredPos = *src;
    loweredPos.y -= dy;
    DrawModelFileAtPos(0x1c5, &loweredPos, 0, 0, scale, 0x38000006);
}

u32 MaxAbs3(int valueX, int valueY, int valueZ) {
    u32 absX = valueX < 0 ? -valueX : valueX;
    u32 absY = valueY < 0 ? -valueY : valueY;
    u32 absZ = valueZ < 0 ? -valueZ : valueZ;
    return (absX < absZ ? absZ : absX) < absY ? absY : (absX < absZ ? absZ : absX);
}

u32 MaxAbsDeltaXz(const VecFx32 *start, const VecFx32 *end) {
    return MaxAbs3(end->x - start->x, 0, end->z - start->z);
}

void DrawButton(int screenX, int screenY, int buttonId, int spriteId, int textId, int keyMask, int waveId,
                int touchEnabled) {
    DrawButtonEx(screenX, screenY, 0, 0, 140, buttonId, spriteId, GetText(textId), 0, 0, keyMask, waveId, touchEnabled,
                 0, 0, 0);
}

// Draws a button; with buttonId equal to selectedButtonId it uses sprite spriteId + 1, the held look, held or not.
void DrawButtonHeldWhenSelected(int screenX, int screenY, int halfWidth, int halfHeight, int prio, int buttonId,
                                int selectedButtonId, int spriteId, int text, int keyMask, int waveId, int touchEnabled,
                                int spriteHidden, int noHeldSprite, int heldMode) {
    if (buttonId == selectedButtonId) {
        DrawButtonEx(screenX, screenY, halfWidth, halfHeight, prio, buttonId, spriteId + 1, (const char *) text, 0, 0,
                     keyMask, waveId, touchEnabled, spriteHidden, 1, heldMode);
    } else {
        DrawButtonEx(screenX, screenY, halfWidth, halfHeight, prio, buttonId, spriteId, (const char *) text, 0, 0,
                     keyMask, waveId, touchEnabled, spriteHidden, noHeldSprite, heldMode);
    }
}

// While *drawState is not 0, draws a button: + 4 without touch; with touch + 2 in alternate 10-frame blocks if it is 2.
void DrawButtonIfStateSet(int screenX, int screenY, int halfWidth, int halfHeight, int prio, int buttonId, int spriteId,
                          const char *text, const void *customFont, int align, int keyMask, int waveId,
                          int touchEnabled, int spriteHidden, int noHeldSprite, int heldMode, const u8 *drawState) {
    if (*drawState != 0) {
        if (touchEnabled == 1) {
            spriteId += (*drawState == 2 && ((gSystemState.mElapsedFrames / 10) & 1) == 0) ? 2 : 0;
        } else {
            spriteId += 4;
        }
        DrawButtonEx(screenX, screenY, halfWidth, halfHeight, prio, buttonId, spriteId, text, customFont, align,
                     keyMask, waveId, touchEnabled, spriteHidden, noHeldSprite, heldMode);
    }
}

// Draws button buttonId at (screenX, screenY), on layer 2 while the LCDs are swapped, else layer 1.
// The sprite is spriteId, + 1 while held (only with noHeldSprite 0, heldMode 0 and mButtonsEnabled set).
// It is drawn only when spriteHidden is 0, and with heldMode 1 only while the button is held.
// Text, if given, is drawn at the same point with customFont (or gFont0a91), align and width 200.
// With touchEnabled 1 it also adds touch button buttonId with keyMask, and plays waveId when it is released. The touch
// area is halfWidth by halfHeight around the point (if halfWidth is not 0), else AddTouchButtonEx uses spriteId's.
void DrawButtonEx(int screenX, int screenY, int halfWidth, int halfHeight, int prio, int buttonId, int spriteId,
                  const char *text, const void *customFont, int align, int keyMask, int waveId, int touchEnabled,
                  int spriteHidden, int noHeldSprite, int heldMode) {
    int layer = IsLcdSwapped() ? 2 : 1;
    int drawSpriteId = spriteId;
    if (noHeldSprite == 0 && gGameWork.mButtonsEnabled != 0 && heldMode == 0) {
        drawSpriteId = spriteId + (gTouchInput.mTrail.mTouchState.mButtonState == buttonId + 0x40000000);
    }
    if (spriteHidden == 0 && (heldMode != 1 || gTouchInput.mTrail.mTouchState.mButtonState == buttonId + 0x40000000)) {
        DrawSpriteReturnOne(drawSpriteId, screenX, screenY, prio, -1, layer);
    }
    if (text != NULL) {
        const void *font = customFont;
        if (font == NULL) {
            font = gFont0a91;
        }
        DrawText(screenX, screenY, font, text, align, 200, 16, layer);
    }
    if (touchEnabled == 1) {
        if (halfWidth != 0) {
            AddTouchButtonEx(buttonId, screenX - halfWidth, screenY - halfHeight, screenX + halfWidth,
                             screenY + halfHeight, -1, 0, 0, keyMask);
        } else {
            AddTouchButtonEx(buttonId, screenX, screenY, 0, 0, spriteId, 0, 0, keyMask);
        }
        if (waveId != 0 && TestButton(0x20000000, buttonId)) {
            PlayWaveKeepAlive(waveId, 100, 0, 64, 0xffff, 0);
        }
    }
}

BOOL TestButton(u32 mask, u32 id) {
    if (gGameWork.mButtonsEnabled == 0) {
        return FALSE;
    }
    if ((mask & gTouchInput.mTrail.mTouchState.mButtonState) &&
        (u16) gTouchInput.mTrail.mTouchState.mButtonState == id) {
        return TRUE;
    }
    return FALSE;
}

// 1 when the button state has a flag of mask and its id is in lo..hi. Unlike TestButton, it does not check
// mButtonsEnabled.
BOOL TestButtonRange(u32 mask, u32 lo, u32 hi) {
    if ((mask & gTouchInput.mTrail.mTouchState.mButtonState) &&
        (u16) gTouchInput.mTrail.mTouchState.mButtonState >= lo &&
        (u16) gTouchInput.mTrail.mTouchState.mButtonState <= hi) {
        return TRUE;
    }
    return FALSE;
}

// Writes weight (at most 16) and 16 - weight to the screens in screenMask (1: 0x04000050 pair, 2: 0x04001050 pair).
void SetScreenWeightRegisters(int screenMask, int weight) {
    if ((u32) weight >= 16) {
        weight = 16;
    }
    if (screenMask & 1) {
        *(vu16 *) 0x04000050 = 0x2840;
        *(vu16 *) 0x04000052 = (weight << 8) + (16 - weight);
    }
    if (screenMask & 2) {
        *(vu16 *) 0x04001050 = 0x2840;
        *(vu16 *) 0x04001052 = (weight << 8) + (16 - weight);
    }
}

u16 PackColor(u32 red, u32 green, u32 blue) {
    return red | (green << 5) | (blue << 10);
}

void SetLightFromAngles(u32 num, int verticalAngle, int horizontalAngle, u16 color) {
    VecFx32 direction;
    VecFromAngles(&direction, verticalAngle, horizontalAngle, 127);
    SetLight(num, direction.x, direction.y, direction.z, color);
}

static inline void G3_LightVector(u32 num, fx16 dirX, fx16 dirY, fx16 dirZ) {
    *(vu32 *) 0x040004c8 =
        ((dirX >> 3) & 0x3ff) | (((dirY >> 3) & 0x3ff) << 10) | (((dirZ >> 3) & 0x3ff) << 20) | (num << 30);
}

static inline void G3_LightColor(u32 num, u16 color) {
    *(vu32 *) 0x040004cc = (num << 30) | color;
}

// Sets the direction and color of light num; the light mask is replaced by num's bit, so only that light stays on.
void SetLight(u32 num, s8 dirX, s8 dirY, s8 dirZ, u32 color) {
    G3_LoadMtx43(&gMapState.mViewMtx);
    reg_G3X_MTX_MODE = 2;
    gMapState.mCamera.mView.mLightMask = 0;
    G3_LightVector(num, dirX << 5, dirY << 5, dirZ << 5);
    G3_LightColor(num, color);
    gMapState.mCamera.mView.mLightMask |= 1 << num;
}

void VecFromAngles(VecFx32 *out, int verticalAngle, int horizontalAngle, int scale) {
    int horizontalIndex = (horizontalAngle >> 4) * 2;
    int verticalIndex = (verticalAngle >> 4) * 2;
    out->x = (FX_SinCosTable_[verticalIndex + 1] * FX_SinCosTable_[horizontalIndex + 1]) / 4096;
    out->y = FX_SinCosTable_[verticalIndex];
    out->z = (FX_SinCosTable_[verticalIndex + 1] * FX_SinCosTable_[horizontalIndex]) / 4096;
    out->x = (scale * out->x) / 4096;
    out->y = (scale * out->y) / 4096;
    out->z = (scale * out->z) / 4096;
}

// Sets the camera's field of view, its start and its goal to an angle given in degrees.
void SetCameraFieldOfViewDegrees(u32 degrees) {
    gMapState.mCamera.mView.mFieldOfViewAngle = (degrees << 16) / 360;
    gMapState.mCamera.mView.mFieldOfViewStart = gMapState.mCamera.mView.mFieldOfViewAngle;
    gMapState.mCamera.mView.mFieldOfViewGoal = gMapState.mCamera.mView.mFieldOfViewStart;
}

// Returns the mask of the bits from bit bitIndex up; all bits set for 32 (its only caller passes POPUP_SLOT_COUNT).
u32 GetHighBitsMask(int bitIndex) {
    if (bitIndex == 32) {
        return -1;
    }
    return ~((1 << bitIndex) - 1);
}

int TakeRandomClearBit(u32 *usedMask) {
    u8 bits[32];
    u32 free = ~*usedMask;
    u8 freeCount = 0;
    int bitIndex = 0;
    if (free == 0) {
        return freeCount - 1;
    }
    while (free != 0) {
        if (free & 1) {
            bits[freeCount] = bitIndex;
            freeCount++;
        }
        free >>= 1;
        bitIndex++;
    }
    if (freeCount != 0) {
        u32 pick = bits[RandomRange(0, freeCount - 1)];
        *usedMask |= 1 << pick;
        return pick;
    }
    return -1;
}

int MapRangeClamped(int value, int fromStart, int fromEnd, int toStart, int toEnd) {
    int mapped = MapRange(value, fromStart, fromEnd, toStart, toEnd);
    int lo = toStart < toEnd ? toStart : toEnd;
    int hi = toStart < toEnd ? toEnd : toStart;
    return (mapped < hi ? mapped : hi) < lo ? lo : (mapped < hi ? mapped : hi);
}

void DrawDecimal(int textX, int textY, int value, const void *font, int align, int layer) {
    char buf[16];
    *FormatDecimal(value, buf) = 0;
    DrawText(textX, textY, font, buf, align, 100, 10, layer);
}
