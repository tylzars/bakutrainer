#pragma once

#include "types.h"
#include <Main/Scene/stage_data.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct Pos2 {
    s32 mX;
    s32 mY;
} Pos2;

// Extent of the playing field in 8 x 8 cells.
typedef struct FieldInfo {
    // Position of map entry id 2 (SetupFieldCameraAndInfo), from which mGridShiftDistance is measured.
    Vec3 mMapEntry2Pos;
    Vec3 mCameraOffset;
    s32 mScrolledDistance;
    s32 mGridStartX;
    s32 mGridY;
    s32 mGridStartZ;
    s32 mFirstGroupEndX;
    s32 mMapEntry4Y;
    s32 mGridEndZ;
} FieldInfo;

// Cells along each side of a grid group, groups in the grid, and entries of the object list.
#define FIELD_GRID_CELLS 8
#define FIELD_GROUP_COUNT 4
#define FIELD_LIST_SIZE 128
// One object of the field; the field has 4 x 8 x 8 of them in a grid plus a list of 128.
typedef struct FieldObject {
// Effect not yet applied: 1 for every grid object (FillGridGroup), 0 once ApplyFieldObject has applied it. A list
// copy keeps its own value.
    u8 mUnapplied;
    u8 mKind;
    u8 mUnk_02[2];
    s32 mPosX;
    s32 mPosY;
    s32 mPosZ;
    u8 mUnk_10[0x20];
    // The animation masks of the DrawParams layout that starts at mPosX; all bits set with the model.
    s32 mTexAnimMask;
    s32 mSrtAnimMask;
    s32 mMatAnimMask;
    u8 mUnk_3c[0xc];
    u8 mModel[0x178];
    s8 mMoveDirZ;
    u8 mUnk_1c1;
    s16 mListIndex;
} FieldObject;

typedef struct FieldObjects {
    u8 mUnk_000[4];
    u32 mEndTimer;
    // In 1/256 units; the mode's score is mScore >> 8 (at most 999).
    u32 mScore;
    s32 mNoScoreTimer;
    // Bytes 0x010-0x240 have StageRec's layout: the stage's Model (this, mStageSignals and mUnk_148), mStage as its
    // mInfo, and from mStagePos the 0x44 bytes of draw parameters passed to UpdateAndDrawModel (mStageScale,
    // mStageAngle and mStageDrawMode are their mScale, mAngle and mDrawMode).
    u8 mStageModel[0x134];
    u32 mStageSignals;
    u8 mUnk_148[0x40];
    StageInfo mStage;
    u8 mPad_1ae[2];
    Vec3 mStagePos;
    u8 mUnk_1bc[0x1c];
    u32 mStageScale;
    u8 mUnk_1dc[0xc];
    u16 mStageAngle;
    u8 mUnk_1ea[9];
    u8 mStageDrawMode;
    u8 mUnk_1f4[0x4c];
    // Offset of the stage from the scroll position (the camera's mLookAtBlendPoint): mX along x, mY along z.
    Pos2 mStageOffset;
    // Change of mStageOffset.mX per 60 frames; a sixtieth is added each frame.
    s32 mOffsetSpeedX;
    // The same for mStageOffset.mY, which moves the stage along z.
    s32 mOffsetSpeedY;
    Pos2 mDriveStartOffset;
    s32 mDriveDistance;
    u32 mDriveTimer;
    u8 mDrivePlusX;
    u8 mUnk_261[3];
    // Set while mEndTimer runs, mDrivePlusX is 0 and mStageOffset.mX is below -0x106800; it then blocks
    // StartDriveMinusX. Cleared, while no drive runs, once the offset is back at or above that bound.
    s32 mBelowMinX;
    s32 mAboveMaxX;
    // The x / z distance from mScrollOrigin to mInfo.mMapEntry2Pos, in units of 512. The grid groups shift each time
    // the scroll passes it.
    s32 mGridShiftDistance;
    s32 mScrollSpeed;
    Vec3 mScrollOrigin;
    FieldInfo mInfo;
    FieldObject mGrid[FIELD_GROUP_COUNT][FIELD_GRID_CELLS][FIELD_GRID_CELLS];
    FieldObject mList[FIELD_LIST_SIZE];
    u8 mPatterns[64][8][8];
    u8 mPatternList[0x40];
    // Entries of mPatternList, including the one stored for the negative value that ends the table's list.
    u8 mPatternListCount;
    u8 mUnk_2b8f5[3];
    u32 mMinScrollSpeed;
    u32 mMaxScrollSpeed;
    u32 mPatternListColumn;
    u32 mEndFrameCount;
    u32 mScoreThreshold;
    u32 mAddSeconds;
    u32 mNoScoreFrameCount;
} FieldObjects;

extern FieldObjects gFieldObjects;

s32 GetFieldTableValue(int row, int column);
s32 GetFieldPatternValue(int row, int column);
s32 GetFieldPatternListValue(int row, int column);
void GetGridCell(s32 x, s32 z, s32 *outGroup, s32 *outSub, s32 *outRow);
void DrawFieldObjects(void);
void EmptyGridGroup(u8 group);
void FillGridGroup(u8 group, u8 pattern);
void MoveListObjects(void);
void ShiftGridGroups(void);
BOOL IsXInputEnabled(void);
BOOL IsYInputEnabled(void);
void StartDriveMinusX(s32 distance, u32 milliseconds);
void StartDrivePlusX(s32 distance, u32 milliseconds);
void ApplyFieldObject(FieldObject *obj);
void ApplyObjectsAtStage(void);
void SetupFieldCameraAndInfo(void);
void UpdateFieldScrollAndScore(void);
void SetupField(void);
void DrawField(void);
void UpdateField(void);
void LeaveField(void);
int GetFieldScoreThreshold(u8 tableRow);

#ifdef __cplusplus
}
#endif
