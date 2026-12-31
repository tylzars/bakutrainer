#pragma once

#include "types.h"
#include <nitro/fx.h>

#ifdef __cplusplus
extern "C" {
#endif

// Parameter block for creating a sprite or a model effect.
typedef struct DrawParams {
    Vec3 mPos;
    u16 mReplaceModelIds[8];
    s8 mReplaceIndices[8];
    u8 mReplaceMask;
    u8 mUnk_25[3];
    s32 mScale;
    s32 mTexAnimMask;
    s32 mSrtAnimMask;
    s32 mMatAnimMask;
    // In draw modes 3 and 5 it is the pose node whose matrix the model is drawn with.
    u16 mAngle;
    u16 mSecondAngle;
    u16 mThirdAngle;
    u8 mDrawFrame;
    u8 mTexAnimFrame;
    u8 mMatAnimFrame;
    u8 mPolyIdOffset;
    u8 mInverseScaleNodeIndex;
    u8 mDrawMode : 3;
    u8 mNegateScaleX : 1;
    u8 mNegateScaleZ : 1;
    u8 mUnk_43_5 : 3;
} DrawParams;

void DrawFormattedTextOnLayer2(int textX, int textY, const char *format, ...);
void DrawFormattedTextOnLayer1(int textX, int textY, const char *format, ...);
void LangMenuFormatNop(int line, const char *format, ...);
BOOL EaseToward(s32 *value, s32 target, int steps);
int EaseVecToward(Vec3 *vec, Vec3 target, int steps);
BOOL EaseAngleToward(s32 *angle, s32 target, int steps);
int MoveTowardZero(s32 *value, int delta);
void DrawModelFileAtPos(u32 modelFileId, const Vec3 *pos, u32 framePlusOne, u32 angle, int scale, int flags);
void DrawModelFileAtMapEntry(u32 modelFileId, int index, int framePlusOne, int angle, int scale, int flags);
void DrawModelFileBelowPos(const Vec3 *src, int dy, int scale);
u32 MaxAbs3(int valueX, int valueY, int valueZ);
u32 MaxAbsDeltaXz(const Vec3 *start, const Vec3 *end);
void DrawButton(int screenX, int screenY, int buttonId, int spriteId, int textId, int keyMask, int waveId,
                int touchEnabled);
void DrawButtonHeldWhenSelected(int screenX, int screenY, int halfWidth, int halfHeight, int prio, int buttonId,
                                int selectedButtonId, int spriteId, const char *text, int keyMask, int waveId,
                                int touchEnabled, int spriteHidden, int noHeldSprite, int heldMode);
void DrawButtonIfStateSet(int screenX, int screenY, int halfWidth, int halfHeight, int prio, int buttonId, int spriteId,
                          const char *text, const void *customFont, int align, int keyMask, int waveId,
                          int touchEnabled, int spriteHidden, int noHeldSprite, int heldMode, const u8 *drawState);
void DrawButtonEx(int screenX, int screenY, int halfWidth, int halfHeight, int prio, int buttonId, int spriteId,
                  const char *text, const void *customFont, int align, int keyMask, int waveId, int touchEnabled,
                  int spriteHidden, int noHeldSprite, int heldMode);
BOOL TestButton(u32 mask, u32 id);
BOOL TestButtonRange(u32 mask, u32 lo, u32 hi);
void SetScreenWeightRegisters(int screenMask, u32 weight);
u16 PackColor(u32 red, u32 green, u32 blue);
void SetLightFromAngles(u32 num, int verticalAngle, int horizontalAngle, u16 color);
void SetLight(u32 num, s8 dirX, s8 dirY, s8 dirZ, u32 color);
void VecFromAngles(Vec3 *out, int verticalAngle, int horizontalAngle, int scale);
void SetCameraFieldOfViewDegrees(u32 degrees);
u32 GetHighBitsMask(int bitIndex);
int TakeRandomClearBit(u32 *usedMask);
int MapRangeClamped(int value, int fromStart, int fromEnd, int toStart, int toEnd);
void DrawDecimal(int textX, int textY, int value, const void *font, int align, int layer);

#ifdef __cplusplus
}
#endif
