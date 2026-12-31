#include <nitro/os.h>
#include <nitro/gx.h>
#include <stdlib.h>
#include <Main/System/random_angle.h>
#include <Main/System/game_math.h>
#include <Main/System/system_init.h>
#include <Main/Scene/stage_info_panel.h>
#include <Main/System/game_util.h>
#include <Main/clib.h>
#include <Main/Graphics/sprite_slots.h>
#include <Main/System/prompt_screen.h>
#include <Main/System/sound_control.h>
#include <Main/Scene/field_objects.h>
#include <stdio.h>
#include <Main/Scene/mode_select.h>
#include <Main/Graphics/text_draw.h>
#include <Main/Graphics/model.h>
#include <Main/Sound/wave_player.h>
#include <Main/Map/map_entries.h>
#include <Main/Graphics/script_data.h>
#include <Main/System/state_flow.h>

// Tables of the mode: the mode's value table (rows of 7), the object patterns (rows of 252) and the pattern lists (rows
// of 10).
#define FIELD_TABLE 0xda0
#define FIELD_PATTERN_TABLE 0xda1
#define FIELD_PATTERN_LIST_TABLE 0xd9f
#define FIELD_TABLE_ROW_SIZE 7
#define FIELD_PATTERN_ROW_SIZE 252
#define FIELD_PATTERN_LIST_ROW_SIZE 10
// Limits of mStageOffset.mX.
#define FIELD_OFFSET_MIN_X (-0x106800)
#define FIELD_OFFSET_MAX_X (50 << 10)
// Steps of the stage's speed along y and x per frame, and of a drive along x.
#define FIELD_SPEED_STEP_Y (50 << 12)
#define FIELD_SPEED_STEP_X (25 << 12)
#define FIELD_DRIVE_STEP (50 << 12)
static const u16 sFieldMapIds[6] = {0xd67, 0xd6f, 0xd77, 0xd7f, 0xd87, 0xd8f};
// Model file per FieldObject kind, drawn for kinds 1 and 4 while mUnapplied is set; entries 0, 2 and 3 are never read.
static const u32 sFieldObjectModelIds[5] = {0, 0xd97, 0xd9b, 0xd9d, 0xd9e};

FieldObjects gFieldObjects;

s32 GetFieldTableValue(int row, int column) {
    return GetFileValue(FIELD_TABLE, column + row * FIELD_TABLE_ROW_SIZE);
}

s32 GetFieldPatternValue(int row, int column) {
    return GetFileValue(FIELD_PATTERN_TABLE, column + row * FIELD_PATTERN_ROW_SIZE);
}

s32 GetFieldPatternListValue(int row, int column) {
    return GetFileValue(FIELD_PATTERN_LIST_TABLE, column + row * FIELD_PATTERN_LIST_ROW_SIZE);
}

void GetGridCell(s32 x, s32 z, s32 *outGroup, s32 *outSub, s32 *outRow) {
    s32 cellH = (gFieldObjects.mInfo.mGridEndZ - gFieldObjects.mInfo.mGridStartZ) / FIELD_GRID_CELLS;
    s32 cellW = (gFieldObjects.mInfo.mFirstGroupEndX - gFieldObjects.mInfo.mGridStartX) / FIELD_GRID_CELLS;
    *outSub = (x - gFieldObjects.mInfo.mGridStartX) / cellW;
    *outRow = (z - gFieldObjects.mInfo.mGridStartZ) / cellH;
    *outGroup = *outSub / FIELD_GRID_CELLS;
    *outSub = *outSub % FIELD_GRID_CELLS;
}

void DrawFieldObjects(void) {
    int group, i, j;
    FieldObject *object;
    for (group = 0; group < FIELD_GROUP_COUNT; group++) {
        for (i = 0; i < FIELD_GRID_CELLS; i++) {
            for (j = 0; j < FIELD_GRID_CELLS; j++) {
                object = &gFieldObjects.mGrid[group][i][j];
                switch (object->mKind) {
                    case 0:
                    case 2:
                        break;
                    case 1:
                        if (object->mUnapplied != 0) {
                            DrawModelFile(sFieldObjectModelIds[object->mKind], &object->mPosX, 0);
                        } else {
                            UpdateAndDrawModel(object->mModel, &object->mPosX, 0);
                        }
                        break;
                    case 3:
                        UpdateAndDrawModel(object->mModel, &object->mPosX, 0);
                        break;
                    case 4:
                        if (object->mUnapplied != 0) {
                            DrawModelFile(sFieldObjectModelIds[object->mKind], &object->mPosX, 0);
                        }
                        break;
                }
            }
        }
    }
    for (i = 0; i < FIELD_LIST_SIZE; i++) {
        object = &gFieldObjects.mList[i];
        if (object->mKind != 0) {
            UpdateAndDrawModel(object->mModel, &object->mPosX, 0);
        }
    }
}

void EmptyGridGroup(u8 group) {
    int i, j;
    for (i = 0; i < FIELD_GRID_CELLS; i++) {
        for (j = 0; j < FIELD_GRID_CELLS; j++) {
            gFieldObjects.mGrid[group][i][j].mKind = 0;
            gFieldObjects.mGrid[group][i][j].mListIndex = -1;
        }
    }
}

void FillGridGroup(u8 group, u8 pattern) {
    int cellX, cellZ;
    s32 width = gFieldObjects.mInfo.mFirstGroupEndX - gFieldObjects.mInfo.mGridStartX;
    s32 height = gFieldObjects.mInfo.mGridEndZ - gFieldObjects.mInfo.mGridStartZ;
    s32 cellW = width / FIELD_GRID_CELLS;
    s32 cellH = height / FIELD_GRID_CELLS;
    int listIndex;
    FieldObject *obj;
    for (cellX = 0; cellX < FIELD_GRID_CELLS; cellX++) {
        obj = gFieldObjects.mGrid[group][cellX];
        for (cellZ = 0; cellZ < FIELD_GRID_CELLS; cellZ++) {
            obj->mUnapplied = 1;
            obj->mPosX = gFieldObjects.mInfo.mGridStartX + group * width + cellX * cellW + cellW / 2;
            obj->mPosY = gFieldObjects.mInfo.mGridY;
            obj->mPosZ = gFieldObjects.mInfo.mGridStartZ + cellZ * cellH + cellH / 2;
            obj->mMoveDirZ = -1;
            obj->mListIndex = -1;
            obj->mKind = gFieldObjects.mPatterns[pattern][cellX][cellZ];
            switch (obj->mKind) {
                case 2:
                    InitModel(obj->mModel, 0, 0, 0, gSceneModelScripts[9]);
                    obj->mMatAnimMask = -1;
                    obj->mSrtAnimMask = -1;
                    obj->mTexAnimMask = -1;
                    break;
                case 3:
                    InitModel(obj->mModel, 0, 0, 0, gSceneModelScripts[10]);
                    obj->mMatAnimMask = -1;
                    obj->mSrtAnimMask = -1;
                    obj->mTexAnimMask = -1;
                    break;
            }
            if (obj->mKind == 2) {
                for (listIndex = 0; listIndex < FIELD_LIST_SIZE; listIndex++) {
                    if (gFieldObjects.mList[listIndex].mKind == 0) {
                        obj->mListIndex = listIndex;
                        gFieldObjects.mList[listIndex] = *obj;
                        break;
                    }
                }
            }
            obj++;
        }
    }
}

void MoveListObjects(void) {
    int i = 0;
    FieldObject *object = gFieldObjects.mList;
    s32 half = ((gFieldObjects.mInfo.mGridEndZ - gFieldObjects.mInfo.mGridStartZ) / FIELD_GRID_CELLS - 1) / 2;
    for (; i < FIELD_LIST_SIZE; i++, object++) {
        if (object->mKind != 2) {
            continue;
        }
        if (object->mUnapplied != 0) {
            s32 col, sub, row;
            GetGridCell(object->mPosX, object->mPosZ - half, &col, &sub, &row);
            if (gFieldObjects.mGrid[col][sub][row].mKind == 2) {
                gFieldObjects.mGrid[col][sub][row].mKind = 0;
                gFieldObjects.mGrid[col][sub][row].mListIndex = -1;
            }
            GetGridCell(object->mPosX, object->mPosZ + half, &col, &sub, &row);
            if (gFieldObjects.mGrid[col][sub][row].mKind == 2) {
                gFieldObjects.mGrid[col][sub][row].mKind = 0;
                gFieldObjects.mGrid[col][sub][row].mListIndex = -1;
            }
            object->mPosZ += object->mMoveDirZ * (50 << 10) / 2;
            if (object->mPosZ < gMapState.mCamera.mMotion.mLookAtBlendPoint.z - 0x177000) {
                object->mPosZ = gMapState.mCamera.mMotion.mLookAtBlendPoint.z - 0x177000;
                object->mMoveDirZ = -object->mMoveDirZ;
            } else if (object->mPosZ > gMapState.mCamera.mMotion.mLookAtBlendPoint.z + (150 << 12)) {
                object->mPosZ = gMapState.mCamera.mMotion.mLookAtBlendPoint.z + (150 << 12);
                object->mMoveDirZ = -object->mMoveDirZ;
            }
            GetGridCell(object->mPosX, object->mPosZ - half, &col, &sub, &row);
            if (gFieldObjects.mGrid[col][sub][row].mKind == 0) {
                gFieldObjects.mGrid[col][sub][row].mKind = 2;
                gFieldObjects.mGrid[col][sub][row].mListIndex = i;
            }
            GetGridCell(object->mPosX, object->mPosZ + half, &col, &sub, &row);
            if (gFieldObjects.mGrid[col][sub][row].mKind == 0) {
                gFieldObjects.mGrid[col][sub][row].mKind = 2;
                gFieldObjects.mGrid[col][sub][row].mListIndex = i;
            }
        } else {
            s32 col, sub, row;
            GetGridCell(object->mPosX, object->mPosZ - half, &col, &sub, &row);
            if (gFieldObjects.mGrid[col][sub][row].mKind == 2) {
                gFieldObjects.mGrid[col][sub][row].mKind = 0;
            }
            GetGridCell(object->mPosX, object->mPosZ + half, &col, &sub, &row);
            if (gFieldObjects.mGrid[col][sub][row].mKind == 2) {
                gFieldObjects.mGrid[col][sub][row].mKind = 0;
            }
        }
    }
}

void ShiftGridGroups(void) {
    int group, i, j, fillGroup;
    for (group = 0; group < 3; group++) {
        for (i = 0; i < FIELD_GRID_CELLS; i++) {
            for (j = 0; j < FIELD_GRID_CELLS; j++) {
                s16 listIndex = gFieldObjects.mGrid[group][i][j].mListIndex;
                if (listIndex >= 0) {
                    gFieldObjects.mList[listIndex].mKind = 0;
                }
            }
        }
    }
    for (i = 0; i < FIELD_LIST_SIZE; i++) {
        if (gFieldObjects.mList[i].mKind != 0) {
            gFieldObjects.mList[i].mPosX -= gFieldObjects.mGridShiftDistance << 9;
        }
    }
    for (i = 0; i < FIELD_GRID_CELLS; i++) {
        for (j = 0; j < FIELD_GRID_CELLS; j++) {
            gFieldObjects.mGrid[0][i][j] = gFieldObjects.mGrid[3][i][j];
            gFieldObjects.mGrid[0][i][j].mPosX -= gFieldObjects.mGridShiftDistance << 9;
        }
    }
    for (fillGroup = 1; fillGroup < FIELD_GROUP_COUNT; fillGroup++) {
        if (gFieldObjects.mEndTimer != 0) {
            {
                u8 patternListIndex = RandomRange(0, gFieldObjects.mPatternListCount - 2);
                FillGridGroup(fillGroup, gFieldObjects.mPatternList[patternListIndex]);
            }
        } else {
            EmptyGridGroup(fillGroup);
        }
    }
}

// Always 0 in this build: UpdateField's touch and key input for the x speed never runs; the drive steps (its other
// branch) always run instead.
BOOL IsXInputEnabled(void) {
    return FALSE;
}

BOOL IsYInputEnabled(void) {
    if (gFieldObjects.mDrivePlusX != FALSE || gFieldObjects.mDriveTimer == 0) {
        return TRUE;
    }
    return FALSE;
}

// Unlike StartDrivePlusX it does not wait for a running drive. It restarts over one of either direction and zeroes
// the x speed.
void StartDriveMinusX(s32 distance, u32 milliseconds) {
    if (gFieldObjects.mBelowMinX == FALSE && gFieldObjects.mEndTimer != 0) {
        gFieldObjects.mDrivePlusX = FALSE;
        gFieldObjects.mDriveStartOffset = gFieldObjects.mStageOffset;
        gFieldObjects.mDriveDistance = distance;
        gFieldObjects.mDriveTimer = milliseconds * 60 / 1000;
        gFieldObjects.mOffsetSpeedX = 0;
    }
}

void StartDrivePlusX(s32 distance, u32 milliseconds) {
    if (gFieldObjects.mDriveTimer == 0 && gFieldObjects.mAboveMaxX == FALSE && gFieldObjects.mEndTimer != 0) {
        gFieldObjects.mDrivePlusX = TRUE;
        gFieldObjects.mDriveStartOffset = gFieldObjects.mStageOffset;
        gFieldObjects.mDriveDistance = distance;
        gFieldObjects.mDriveTimer = milliseconds * 60 / 1000;
    }
}

void ApplyFieldObject(FieldObject *obj) {
    char text[32];
    s32 pos[2];
    switch (obj->mKind) {
        case 1:
        case 2:
            if (obj->mUnapplied == 0) {
                break;
            }
            obj->mUnapplied = 0;
            StartDriveMinusX(250 << 10, 250 << 1);
            PlayWaveKeepAlive(48, 100, 0, 64, 0xffff, 0);
            if (obj->mKind == 2) {
                obj = &gFieldObjects.mList[obj->mListIndex];
            }
            InitModel(obj->mModel, 0, 0, 0, gSceneModelScripts[11]);
            obj->mMatAnimMask = -1;
            obj->mSrtAnimMask = -1;
            obj->mTexAnimMask = -1;
            gFieldObjects.mNoScoreTimer = gFieldObjects.mNoScoreFrameCount;
            return;
        case 3:
            StartDrivePlusX(25 << 12, 0x15e);
            if (obj->mUnapplied == 0) {
                break;
            }
            obj->mUnapplied = 0;
            PlayWaveKeepAlive(1, 100, 0, 64, 0xffff, 0);
            return;
        case 4:
            if (obj->mUnapplied == 0) {
                break;
            }
            ProjectToScreen(&obj->mPosX, pos);
            obj->mUnapplied = 0;
            AddCappedAt5999(&gFieldObjects.mEndTimer, 60000 * gFieldObjects.mAddSeconds / 1000);
            sprintf(text, "+%d'", gFieldObjects.mAddSeconds);
            AddTextObjSlot(text, 2, gFont02f6, 30, pos[0], pos[1], 0, -128, 100, 1, 0);
            PlayWaveKeepAlive(117, 100, 0, 64, 0xffff, 0);
            break;
    }
}

void ApplyObjectsAtStage(void) {
    s32 col, sub, row;
    s32 quarter = ((gFieldObjects.mInfo.mGridEndZ - gFieldObjects.mInfo.mGridStartZ) / FIELD_GRID_CELLS) / 4;
    GetGridCell(gFieldObjects.mStagePos.x, gFieldObjects.mStagePos.z - quarter, &col, &sub, &row);
    if (gFieldObjects.mGrid[col][sub][row].mKind != 0) {
        ApplyFieldObject(&gFieldObjects.mGrid[col][sub][row]);
    }
    GetGridCell(gFieldObjects.mStagePos.x, gFieldObjects.mStagePos.z + quarter, &col, &sub, &row);
    if (gFieldObjects.mGrid[col][sub][row].mKind != 0) {
        ApplyFieldObject(&gFieldObjects.mGrid[col][sub][row]);
    }
}

void SetupFieldCameraAndInfo(void) {
    void *entry;
    gMapState.mCamera.mView.mViewDistance = 0x186a000;
    gMapState.mCamera.mView.mDrawLimit = 0x578;
    SetupCameraBlend(1, 1, 1);
    SetupCameraBlend(8, 0, 1);
    gMapState.mCamera.mView.mLookAtRestartDist = 1;
    gMapState.mCamera.mMotion.mPosBlendPoint.x = gMapState.mCamera.mMotion.mLookAtBlendPoint.x;
    gFieldObjects.mScrollOrigin = gMapState.mCamera.mMotion.mLookAtBlendPoint;
    entry = GetMapEntry(2, 0);
    if (entry == NULL) {
        OS_Terminate();
    }
    gFieldObjects.mInfo.mMapEntry2Pos.x = GetMapEntryX(entry);
    gFieldObjects.mInfo.mMapEntry2Pos.y = GetMapEntryY(entry);
    gFieldObjects.mInfo.mMapEntry2Pos.z = GetMapEntryZ(entry);
    gFieldObjects.mInfo.mCameraOffset.x =
        gMapState.mCamera.mMotion.mPosBlendPoint.x - gMapState.mCamera.mMotion.mLookAtBlendPoint.x;
    gFieldObjects.mInfo.mCameraOffset.y =
        gMapState.mCamera.mMotion.mPosBlendPoint.y - gMapState.mCamera.mMotion.mLookAtBlendPoint.y;
    gFieldObjects.mInfo.mCameraOffset.z =
        gMapState.mCamera.mMotion.mPosBlendPoint.z - gMapState.mCamera.mMotion.mLookAtBlendPoint.z;
    gFieldObjects.mInfo.mScrolledDistance = 0;
    entry = GetMapEntry(3, 0);
    if (entry == NULL) {
        OS_Terminate();
    }
    gFieldObjects.mInfo.mGridStartX = GetMapEntryX(entry);
    gFieldObjects.mInfo.mGridY = GetMapEntryY(entry);
    gFieldObjects.mInfo.mGridStartZ = GetMapEntryZ(entry);
    entry = GetMapEntry(4, 0);
    if (entry == NULL) {
        OS_Terminate();
    }
    gFieldObjects.mInfo.mFirstGroupEndX = GetMapEntryX(entry);
    gFieldObjects.mInfo.mMapEntry4Y = GetMapEntryY(entry);
    gFieldObjects.mInfo.mGridEndZ = GetMapEntryZ(entry);
    gMapState.mCamera.mView.mFogDepth = 0;
    gMapState.mCamera.mView.mFogColor = 0;
    gMapState.mCamera.mView.mFogSpan = 0;
    gMapState.mCamera.mUnk_5b_1 = 0;
    StartFieldOfViewBlend(0x12);
    gMapState.mCamera.mView.mFieldOfViewAngle = gMapState.mCamera.mView.mFieldOfViewGoal;
    gMapState.mCamera.mView.mFieldOfViewFrames = 0;
}

void UpdateFieldScrollAndScore(void) {
    s32 step = (((((gFieldObjects.mScrollSpeed >> 8) * 100000) / 3600) << 9) / 60);
    s32 remain;
    gFieldObjects.mInfo.mScrolledDistance += step;
    remain = gFieldObjects.mInfo.mScrolledDistance;
    while (remain > 0) {
        gMapState.mCamera.mMotion.mLookAtBlendPoint.x = gFieldObjects.mScrollOrigin.x + remain;
        remain = gFieldObjects.mInfo.mScrolledDistance - (gFieldObjects.mGridShiftDistance << 9);
        if (remain >= 0) {
            gFieldObjects.mInfo.mScrolledDistance = remain;
            ShiftGridGroups();
        }
    }
    gMapState.mCamera.mMotion.mPosBlendPoint.x =
        gMapState.mCamera.mMotion.mLookAtBlendPoint.x + gFieldObjects.mInfo.mCameraOffset.x;
    gMapState.mCamera.mMotion.mPosBlendPoint.y =
        gMapState.mCamera.mMotion.mLookAtBlendPoint.y + gFieldObjects.mInfo.mCameraOffset.y;
    gMapState.mCamera.mMotion.mPosBlendPoint.z =
        gMapState.mCamera.mMotion.mLookAtBlendPoint.z + gFieldObjects.mInfo.mCameraOffset.z;
    if (gFieldObjects.mNoScoreTimer != 0) {
        gFieldObjects.mNoScoreTimer--;
    }
    if (gFieldObjects.mEndTimer != 0 && gFieldObjects.mNoScoreTimer == 0) {
        s32 cellW = (gFieldObjects.mInfo.mFirstGroupEndX - gFieldObjects.mInfo.mGridStartX) / FIELD_GRID_CELLS;
        AddCappedAt999Shifted(&gFieldObjects.mScore,
                              MapRange(gFieldObjects.mScrollSpeed >> 8, gFieldObjects.mMinScrollSpeed >> 8,
                                       gFieldObjects.mMaxScrollSpeed >> 8, 8, 256) *
                                  step / cellW,
                              8);
    }
    UpdateCamera();
}

void SetupField(void) {
    s32 stageIndex = gGameWork.mSelectedStageIndex;
    u16 mapArgs[5];
    s32 i, j, k;
    s8 value;
    BOOL ok;
    if (stageIndex < 0) {
        stageIndex = 0;
    }
    gFieldObjects.mStage = gStages[stageIndex].mInfo;
    gModeInfo.mTableRow = gFieldObjects.mStage.mGrade - 1;
    ok = FALSE;
    if (gModeInfo.mTableRow >= 0 && gModeInfo.mTableRow < STAGE_GRADE_MAX) {
        ok = TRUE;
    }
    if (ok == FALSE) {
        OS_Terminate();
    }
    ResetAndSetupGraphics(0, 0, 0xdb3 + gFieldObjects.mStage.mStageId, 0x100, 16, 1, 0x82);
    SetupGxDisplay();
    RequestTrack(2, 0x4c);
    GetSetupMapArgs(sFieldMapIds[gFieldObjects.mStage.mKind], &mapArgs[4], &mapArgs[3], &mapArgs[2], &mapArgs[1],
                    &mapArgs[0], NULL);
    SetupMap(mapArgs[4], mapArgs[2], mapArgs[3], 0, mapArgs[1], mapArgs[0]);
    UpdateSystemAndWait();
    SetupFieldCameraAndInfo();
    G3X_SetClearColor(0x7fff, 8, 0x7fff, 0, 0);
    {
        s64 dx = (gFieldObjects.mInfo.mMapEntry2Pos.x - gFieldObjects.mScrollOrigin.x) / 512;
        s64 dz = (gFieldObjects.mInfo.mMapEntry2Pos.z - gFieldObjects.mScrollOrigin.z) / 512;
        gFieldObjects.mGridShiftDistance = SqrtU64(dx * dx + dz * dz);
    }
    InitModel(&gFieldObjects.mStageModel, 0, 0, 0, gStageSphereModelScripts[gFieldObjects.mStage.mStageId]);
    gFieldObjects.mStageAngle = 3 << 14;
    gFieldObjects.mStagePos = gMapState.mCamera.mMotion.mLookAtBlendPoint;
    gFieldObjects.mStageDrawMode = (gFieldObjects.mStageDrawMode & ~7) | 2;
    gFieldObjects.mStageScale = 2 << 18;
    gFieldObjects.mStageSignals |= 1;
    gFieldObjects.mStageOffset.mX = FIELD_OFFSET_MIN_X;
    gFieldObjects.mStageOffset.mY = -0x70800;
    gFieldObjects.mOffsetSpeedX = 0;
    gFieldObjects.mOffsetSpeedY = 0;
    gFieldObjects.mStagePos.x += gFieldObjects.mStageOffset.mX;
    gFieldObjects.mStagePos.z += gFieldObjects.mStageOffset.mY;
    gFieldObjects.mDriveDistance = 0;
    gFieldObjects.mDriveTimer = 0;
    gFieldObjects.mBelowMinX = FALSE;
    gFieldObjects.mAboveMaxX = FALSE;
    gFieldObjects.mMinScrollSpeed = GetFieldTableValue(gModeInfo.mTableRow, 2) << 8;
    gFieldObjects.mMaxScrollSpeed = GetFieldTableValue(gModeInfo.mTableRow, 3) << 8;
    gFieldObjects.mPatternListColumn = GetFieldTableValue(gModeInfo.mTableRow, 4) - 1;
    gFieldObjects.mEndFrameCount = GetFieldTableValue(gModeInfo.mTableRow, 5) * 60000 / 1000;
    gFieldObjects.mScoreThreshold = GetFieldTableValue(gModeInfo.mTableRow, 6);
    gFieldObjects.mAddSeconds = GetFieldTableValue(gModeInfo.mTableRow, 7);
    gFieldObjects.mNoScoreFrameCount = GetFieldTableValue(gModeInfo.mTableRow, 8) * 60 / 1000;
    memset(gFieldObjects.mPatterns, 0, sizeof(gFieldObjects.mPatterns));
    for (i = 0; i < 42; i++) {
        for (j = 0; j < 6; j++) {
            for (k = 0; k < 8; k++) {
                gFieldObjects.mPatterns[i][k][j + 1] = GetFieldPatternValue(k, j + (i * 6 + 2));
            }
        }
    }
    memset(gFieldObjects.mPatternList, 0, sizeof(gFieldObjects.mPatternList));
    if (!(gFieldObjects.mPatternListColumn < FIELD_PATTERN_LIST_ROW_SIZE)) {
        OS_Terminate();
    }
    gFieldObjects.mPatternListCount = 0;
    do {
        value = GetFieldPatternListValue(gFieldObjects.mPatternListCount, gFieldObjects.mPatternListColumn + 2);
        gFieldObjects.mPatternList[gFieldObjects.mPatternListCount] = value - 1;
        gFieldObjects.mPatternListCount++;
    } while (value >= 0);
    for (i = 0; i < FIELD_GROUP_COUNT; i++) {
        EmptyGridGroup(i);
    }
    for (i = 0; i < FIELD_LIST_SIZE; i++) {
        gFieldObjects.mList[i].mKind = 0;
    }
    for (i = 2; i < 4; i++) {
        FillGridGroup(i, gFieldObjects.mPatternList[RandomRange(0, gFieldObjects.mPatternListCount - 2)]);
    }
    gFieldObjects.mUnk_000[0] = 0;
    gFieldObjects.mEndTimer = gFieldObjects.mEndFrameCount;
    gFieldObjects.mScore = 0;
    gFieldObjects.mNoScoreTimer = 0;
    gFieldObjects.mScrollSpeed = gFieldObjects.mMinScrollSpeed;
    StartModeSlide(TRUE, FALSE);
}

void DrawField(void) {
    DrawModeScoreAndTime(gGameWork.mSelectedStageIndex, gFieldObjects.mScore >> 8, gModeSelectState.mScoreThreshold,
                         gFieldObjects.mEndTimer, 2);
    DrawMap(gMapState.mCamera.mMotion.mLookAtBlendPoint.x, gMapState.mCamera.mMotion.mLookAtBlendPoint.z);
    UpdateAndDrawModel(&gFieldObjects.mStageModel, &gFieldObjects.mStagePos, 0);
    DrawFieldObjects();
}

void UpdateField(void) {
    s32 pos[2];
    u8 slideState;
    ModeSelectScoreNop(gFieldObjects.mScore >> 8);
    slideState = GetModeSlideState();
    if (slideState != MODE_SLIDE_STATE_NONE) {
        int busy;
        UpdateCamera();
        DrawField();
        busy = UpdateModeSlide(1);
        if (slideState == MODE_SLIDE_STATE_END && busy == FALSE) {
            StartResultScreen(GetScoreThresholdMet(), gFieldObjects.mScore >> 8);
        }
        return;
    }
    UpdateFieldScrollAndScore();
    gFieldObjects.mOffsetSpeedX =
        (gFieldObjects.mOffsetSpeedX < 0x2ee000 ? gFieldObjects.mOffsetSpeedX : 0x2ee000) < -0x2ee000
            ? -0x2ee000
            : (gFieldObjects.mOffsetSpeedX < 0x2ee000 ? gFieldObjects.mOffsetSpeedX : 0x2ee000);
    gFieldObjects.mOffsetSpeedY =
        (gFieldObjects.mOffsetSpeedY < 0x2ee000 ? gFieldObjects.mOffsetSpeedY : 0x2ee000) < -0x2ee000
            ? -0x2ee000
            : (gFieldObjects.mOffsetSpeedY < 0x2ee000 ? gFieldObjects.mOffsetSpeedY : 0x2ee000);
    gFieldObjects.mStageOffset.mX += gFieldObjects.mOffsetSpeedX / 60;
    gFieldObjects.mStageOffset.mY += gFieldObjects.mOffsetSpeedY / 60;
    if (gFieldObjects.mDriveTimer == 0 && gFieldObjects.mEndTimer != 0) {
        if (gFieldObjects.mStageOffset.mX < FIELD_OFFSET_MIN_X ||
            (gFieldObjects.mStageOffset.mX > FIELD_OFFSET_MAX_X && gFieldObjects.mAboveMaxX == FALSE)) {
            gFieldObjects.mOffsetSpeedX = 0;
        }
        if (gFieldObjects.mBelowMinX != 0) {
            if (gFieldObjects.mStageOffset.mX < FIELD_OFFSET_MIN_X) {
                gFieldObjects.mStageOffset.mX += 25 << 10;
            } else {
                gFieldObjects.mBelowMinX = FALSE;
            }
            if (gFieldObjects.mStageOffset.mX > FIELD_OFFSET_MAX_X) {
                gFieldObjects.mStageOffset.mX = FIELD_OFFSET_MAX_X;
            }
        } else if (gFieldObjects.mAboveMaxX != 0) {
            if (gFieldObjects.mStageOffset.mX < FIELD_OFFSET_MAX_X) {
                gFieldObjects.mAboveMaxX = FALSE;
            }
        } else {
            gFieldObjects.mStageOffset.mX =
                (gFieldObjects.mStageOffset.mX < (50 << 10) ? gFieldObjects.mStageOffset.mX : 50 << 10) < -0x106800
                    ? -0x106800
                    : (gFieldObjects.mStageOffset.mX < (50 << 10) ? gFieldObjects.mStageOffset.mX : 50 << 10);
        }
    }
    if (gFieldObjects.mStageOffset.mY < -0x177000 || gFieldObjects.mStageOffset.mY > (150 << 12)) {
        gFieldObjects.mOffsetSpeedY = 0;
    }
    gFieldObjects.mStageOffset.mY =
        (gFieldObjects.mStageOffset.mY < (150 << 12) ? gFieldObjects.mStageOffset.mY : 150 << 12) < -0x177000
            ? -0x177000
            : (gFieldObjects.mStageOffset.mY < (150 << 12) ? gFieldObjects.mStageOffset.mY : 150 << 12);
    ProjectToScreen(&gFieldObjects.mStagePos, pos);
    if (gFieldObjects.mEndTimer != 0) {
        if (IsYInputEnabled()) {
            if (gSystemState.mTouchDown) {
                s32 diff = gSystemState.mTouchY - pos[1];
                if (abs(diff) > 5) {
                    gFieldObjects.mOffsetSpeedY += SIGN_OF(diff) * FIELD_SPEED_STEP_Y;
                } else {
                    gFieldObjects.mOffsetSpeedY >>= 1;
                }
            } else if (gSystemState.mKeysDown & 0x40) {
                gFieldObjects.mOffsetSpeedY -= FIELD_SPEED_STEP_Y;
            } else if (gSystemState.mKeysDown & 0x80) {
                gFieldObjects.mOffsetSpeedY += FIELD_SPEED_STEP_Y;
            } else {
                MoveTowardZero(&gFieldObjects.mOffsetSpeedY, FIELD_SPEED_STEP_Y);
            }
        }
        if (IsXInputEnabled()) {
            if (gSystemState.mTouchDown) {
                s32 diff = gSystemState.mTouchX - pos[0];
                if (abs(diff) > 5) {
                    gFieldObjects.mOffsetSpeedX += SIGN_OF(diff) * FIELD_SPEED_STEP_X;
                } else {
                    gFieldObjects.mOffsetSpeedX >>= 1;
                }
            } else if (gSystemState.mKeysDown & 0x20) {
                gFieldObjects.mOffsetSpeedX -= FIELD_SPEED_STEP_X;
            } else if (gSystemState.mKeysDown & 0x10) {
                gFieldObjects.mOffsetSpeedX += FIELD_SPEED_STEP_X;
            } else {
                MoveTowardZero(&gFieldObjects.mOffsetSpeedX, FIELD_SPEED_STEP_X);
            }
        } else {
            switch (gFieldObjects.mDrivePlusX) {
                case FALSE:
                    if (gFieldObjects.mDriveTimer != 0) {
                        MoveTowardZero(&gFieldObjects.mOffsetSpeedY, FIELD_SPEED_STEP_Y);
                        gFieldObjects.mDriveTimer--;
                        if (gFieldObjects.mStageOffset.mX >
                            gFieldObjects.mDriveStartOffset.mX - gFieldObjects.mDriveDistance) {
                            gFieldObjects.mOffsetSpeedX -= FIELD_DRIVE_STEP;
                        } else {
                            MoveTowardZero(&gFieldObjects.mOffsetSpeedX, FIELD_SPEED_STEP_X);
                        }
                    } else {
                        gFieldObjects.mOffsetSpeedX = 0;
                        gFieldObjects.mDriveDistance = 0;
                    }
                    if (gFieldObjects.mStageOffset.mX < FIELD_OFFSET_MIN_X) {
                        gFieldObjects.mBelowMinX = TRUE;
                    }
                    break;
                case TRUE:
                    if (gFieldObjects.mDriveTimer != 0) {
                        gFieldObjects.mDriveTimer--;
                        if (gFieldObjects.mStageOffset.mX <
                            gFieldObjects.mDriveStartOffset.mX + gFieldObjects.mDriveDistance) {
                            gFieldObjects.mOffsetSpeedX += FIELD_DRIVE_STEP;
                        } else {
                            MoveTowardZero(&gFieldObjects.mOffsetSpeedX, FIELD_SPEED_STEP_X);
                        }
                    } else if (gFieldObjects.mStageOffset.mX > gFieldObjects.mDriveStartOffset.mX) {
                        gFieldObjects.mOffsetSpeedX -= FIELD_SPEED_STEP_X;
                    } else {
                        gFieldObjects.mOffsetSpeedX = 0;
                        gFieldObjects.mDriveDistance = 0;
                    }
                    if (gFieldObjects.mStageOffset.mX > FIELD_OFFSET_MAX_X) {
                        gFieldObjects.mAboveMaxX = TRUE;
                    }
                    break;
            }
        }
    }
    gFieldObjects.mStagePos = gMapState.mCamera.mMotion.mLookAtBlendPoint;
    gFieldObjects.mStagePos.x += gFieldObjects.mStageOffset.mX;
    gFieldObjects.mStagePos.z += gFieldObjects.mStageOffset.mY;
    EaseToward(&gFieldObjects.mScrollSpeed,
               MapRange(gFieldObjects.mStageOffset.mX / (50 << 10), -31, 1, gFieldObjects.mMinScrollSpeed >> 8,
                        gFieldObjects.mMaxScrollSpeed >> 8)
                   << 8,
               2);
    MoveListObjects();
    ApplyObjectsAtStage();
    if (gFieldObjects.mEndTimer != 0) {
        gFieldObjects.mEndTimer--;
        if (gFieldObjects.mEndTimer == 0) {
            gFieldObjects.mDriveTimer = 0;
        }
    } else {
        gFieldObjects.mOffsetSpeedX -= FIELD_SPEED_STEP_X;
        if (gFieldObjects.mScrollSpeed <= 0) {
            int scoreMet = (gFieldObjects.mScore >> 8) >= gFieldObjects.mScoreThreshold;
            gFieldObjects.mScrollSpeed = 0;
            StartModeSlide(FALSE, scoreMet);
        }
    }
    DrawField();
}

void LeaveField(void) {
    ResetScreenObjAndAnimSlots();
}

int GetFieldScoreThreshold(u8 tableRow) {
    return GetFieldTableValue(tableRow, 6);
}
