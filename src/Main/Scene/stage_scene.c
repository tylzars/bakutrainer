#include <Main/Input/touch_buttons.h>
#include <Main/System/random_angle.h>
#include <Main/System/screen_fade.h>
#include <Main/System/game_math.h>
#include <Main/System/system_init.h>
#include <Main/Scene/stage_info_panel.h>
#include <Main/System/sound_control.h>
#include <Main/System/game_util.h>
#include <Main/Scene/mode_select.h>
#include <Main/Scene/move_object.h>
#include <Main/Scene/stage_scene.h>
#include <Main/Graphics/sprite_slots.h>
#include <Main/Graphics/text_draw.h>
#include <Main/Graphics/model.h>
#include <Main/Sound/wave_player.h>
#include <Main/Graphics/sprite_script.h>
#include <Main/Map/map_entries.h>
#include <Main/Graphics/script_data.h>
#include <Main/System/state_flow.h>
#include <Main/Graphics/gx_pool.h>
#include <Main/clib.h>
#include <nitro/fx.h>
#include <nitro/gx.h>
#include <nitro/os.h>

// Values of gModeInfo.mSceneState, the state UpdateScene switches on. START adds the first popups; in RUN the
// timers count; END waits for the model, then ends the mode.
#define SCENE_STATE_START 0
#define SCENE_STATE_RUN 1
// Set when a touched kind-3 popup brings mKind3TouchesRemaining to 0. The timers stop, touches are ignored and the
// popups still update. That popup's slot, in POPUP_STATE_END_SCENE, moves the state on to END at the next update.
#define SCENE_STATE_POPUPS_ONLY 2
#define SCENE_STATE_END 3

// Values of PopupSlot.mState, the state UpdatePopups switches on. 6 is a case of that switch but is never stored.
#define POPUP_STATE_WAIT 0
#define POPUP_STATE_APPEAR 1
#define POPUP_STATE_SHOWN 2
#define POPUP_STATE_DISAPPEAR 3
#define POPUP_STATE_TOUCHED 4
#define POPUP_STATE_END_SCENE 5
#define POPUP_STATE_FREE 7

const u16 gSceneMapIds[6] = {0xd10, 0xd14, 0xd18, 0xd1c, 0xd20, 0xd24};
const s32 gKind3TouchPositions[3][2] = {{28, 90}, {48, 90}, {68, 90}};

// The stage scene object; the code reaches it through gScene.
Scene gSceneObject;
Scene *gScene = &gSceneObject;

void GetMapEntryPos(int entryId, Vec3 *out) {
    void *entry = GetMapEntry(entryId, 0);
    if (entry == NULL) {
        OS_Terminate();
    }
    out->x = GetMapEntryX(entry);
    out->y = GetMapEntryY(entry);
    out->z = GetMapEntryZ(entry);
}

void StartShake(int ms) {
    gScene->mShakeTimer = (SCENE_FRAMES_PER_SECOND * (u32) ms) / 1000;
}

void SetupSceneCamera(void) {
    gMapState.mCamera.mView.mViewDistance = 0x030d4000;
    gMapState.mCamera.mView.mDrawLimit = 0x640;
    SetupCameraBlend(1, 1, 1);
    SetupCameraBlend(8, 0, 1);
    gMapState.mCamera.mView.mLookAtRestartDist = 1;
    GetMapEntryPos(1, &gScene->mMapEntry1Pos);
    GetMapEntryPos(0, &gScene->mMapEntry0Pos);
    GetMapEntryPos(2, &gScene->mMapEntry2Pos);
    GetMapEntryPos(4, &gScene->mMapEntry4Pos);
    memset(&gScene->mShakeTarget, 0, sizeof(Vec3));
    memset(&gScene->mShakeOffset, 0, sizeof(Vec3));
    memset(&gScene->mShakePerFrame, 0, sizeof(Vec3));
    gScene->mShakeFrameIndex = 0;
    gScene->mShakeTimer = 0;
    gMapState.mCamera.mView.mFogDepth = 0;
    gMapState.mCamera.mView.mFogColor = 0;
    gMapState.mCamera.mView.mFogSpan = 0;
    gMapState.mCamera.mUnk_5b_1 = 0;
    StartFieldOfViewBlend(25);
    gMapState.mCamera.mView.mFieldOfViewAngle = gMapState.mCamera.mView.mFieldOfViewGoal;
    gMapState.mCamera.mView.mFieldOfViewFrames = 0;
}

void UpdateSceneCamera(void) {
    CameraMotion *cam = &gMapState.mCamera.mMotion;
    Vec3 posTarget;
    Vec3 lookAtTarget;
    posTarget.x =
        MapRange(gScene->mEndTimer, 0, gScene->mEndTimerMax, gScene->mMapEntry2Pos.x >> 8, gScene->mMapEntry1Pos.x >> 8)
        << 8;
    posTarget.y =
        MapRange(gScene->mEndTimer, 0, gScene->mEndTimerMax, gScene->mMapEntry2Pos.y >> 8, gScene->mMapEntry1Pos.y >> 8)
        << 8;
    posTarget.z =
        MapRange(gScene->mEndTimer, 0, gScene->mEndTimerMax, gScene->mMapEntry2Pos.z >> 8, gScene->mMapEntry1Pos.z >> 8)
        << 8;
    lookAtTarget.x =
        MapRange(gScene->mEndTimer, 0, gScene->mEndTimerMax, gScene->mMapEntry4Pos.x >> 8, gScene->mMapEntry0Pos.x >> 8)
        << 8;
    lookAtTarget.y =
        MapRange(gScene->mEndTimer, 0, gScene->mEndTimerMax, gScene->mMapEntry4Pos.y >> 8, gScene->mMapEntry0Pos.y >> 8)
        << 8;
    lookAtTarget.z =
        MapRange(gScene->mEndTimer, 0, gScene->mEndTimerMax, gScene->mMapEntry4Pos.z >> 8, gScene->mMapEntry0Pos.z >> 8)
        << 8;
    EaseVecToward(&cam->mPosBlendPoint, posTarget, 4);
    EaseVecToward(&cam->mLookAtBlendPoint, lookAtTarget, 4);
    if (gScene->mShakeTimer != 0) {
        gScene->mShakeTimer--;
        gScene->mShakeFrameIndex = (gScene->mShakeFrameIndex + 1) % 3;
        if (gScene->mShakeFrameIndex == 0) {
            gScene->mShakeTarget.x = ((NextRandom() & 7) - 5) << 12;
            gScene->mShakeTarget.y = ((NextRandom() & 7) - 5) << 12;
            gScene->mShakeTarget.z = ((NextRandom() & 7) - 5) << 12;
            gScene->mShakePerFrame.x = (gScene->mShakeTarget.x - gScene->mShakeOffset.x) / 2;
            gScene->mShakePerFrame.y = (gScene->mShakeTarget.y - gScene->mShakeOffset.y) / 2;
            gScene->mShakePerFrame.z = (gScene->mShakeTarget.z - gScene->mShakeOffset.z) / 2;
        }
        gScene->mShakeOffset.x += gScene->mShakePerFrame.x;
        gScene->mShakeOffset.y += gScene->mShakePerFrame.y;
        gScene->mShakeOffset.z += gScene->mShakePerFrame.z;
        cam->mLookAtBlendPoint.x += gScene->mShakeOffset.x;
        cam->mLookAtBlendPoint.y += gScene->mShakeOffset.y;
        cam->mLookAtBlendPoint.z += gScene->mShakeOffset.z;
    }
    UpdateCamera();
}

void SetupScene(void) {
    u16 area[5];
    int i;
    int stage = gGameWork.mSelectedStageIndex;
    int ok;
    if (stage < 0) {
        stage = 0;
    }
    gScene->mStage = gStages[stage].mInfo;
    gModeInfo.mTableRow = gScene->mStage.mGrade - 1;
    ok = FALSE;
    if (gModeInfo.mTableRow >= 0 && gModeInfo.mTableRow < STAGE_GRADE_MAX) {
        ok = TRUE;
    }
    if (!ok) {
        OS_Terminate();
    }
    ResetAndSetupGraphics(0, 0, gScene->mStage.mStageId + 0xdb3, 0x180, 16, 0, 2);
    SetupGxDisplay();
    RequestTrack(4, 0x4c);
    GetSetupMapArgs(gSceneMapIds[gScene->mStage.mKind], &area[4], &area[3], &area[2], &area[1], &area[0], 0);
    SetupMap(area[4], area[2], area[3], 0, area[1], area[0]);
    UpdateSystemAndWait();
    SetupSceneCamera();
    G3X_SetClearColor(0, 8, 0x7fff, 0, 0);
    memset(&gScene->mDraw, 0, sizeof(DrawParams));
    GetMapEntryPosById(3, &gScene->mDraw.mPos);
    gScene->mDraw.mDrawMode = 0;
    InitModel(&gScene->mModel, 0, 0, 0, gSceneModelScripts[gScene->mStage.mKind + 1]);
    gScene->mBasePos = gScene->mDraw.mPos;
    InitModel(&gScene->mOrthoModel, 0, 0, 0, gSceneModelScripts[0]);
    gModeInfo.mSceneState = SCENE_STATE_START;
    gScene->mPopupRow = gModeInfo.mTableRow - 1;
    gScene->mScore = 0;
    gScene->mRowTimer = 0;
    LoadSceneValues();
    AdvancePopupRow();
    ClearNumber();
    for (i = 0; i < POPUP_SLOT_COUNT; i++) {
        gScene->mSlots[i].mState = POPUP_STATE_FREE;
    }
    StartModeSlide(TRUE, FALSE);
}

void UpdateScene(void) {
    u8 slideState;
    int busy;
    ModeSelectScoreNop(gScene->mScore);
    slideState = GetModeSlideState();
    if (slideState != MODE_SLIDE_STATE_NONE) {
        UpdateSceneCamera();
        DrawScene();
        busy = UpdateModeSlide(1);
        if (slideState == MODE_SLIDE_STATE_END && busy == FALSE) {
            StartResultScreen(GetScoreThresholdMet(), gScene->mScore);
        }
        return;
    }
    UpdateSceneCamera();
    DrawScene();
    EaseVecToward(&gScene->mDraw.mPos, gScene->mBasePos, 12);
    switch (gModeInfo.mSceneState) {
        case SCENE_STATE_START:
            AddPopups();
            gModeInfo.mSceneState = SCENE_STATE_RUN;
        case SCENE_STATE_RUN:
            gScene->mRowTimer--;
            if (gScene->mRowTimer <= 0) {
                AdvancePopupRow();
            }
            gScene->mPopupTimer--;
            if (gScene->mPopupTimer <= 0) {
                AddPopups();
            }
            gScene->mEndTimer--;
            if (gScene->mEndTimer <= 0) {
                gModeInfo.mSceneState = SCENE_STATE_END;
                gScene->mModel.mSignals |= 2;
            }
        case SCENE_STATE_POPUPS_ONLY:
            UpdatePopups();
            break;
        case SCENE_STATE_END:
            if (gScene->mModel.mReachedStep) {
                StartModeSlide(FALSE, gScene->mScore >= gScene->mScoreThreshold);
            }
            break;
    }
}

void LeaveScene(void) {
    SetFaded(3);
    ReleaseGxPool();
}

void DrawScene(void) {
    DrawModeScoreAndTime(gGameWork.mSelectedStageIndex, gScene->mScore, gModeSelectState.mScoreThreshold,
                         gScene->mEndTimer, 2);
    DrawKind3Touches();
    DrawMap(gMapState.mCamera.mMotion.mLookAtBlendPoint.x, gMapState.mCamera.mMotion.mLookAtBlendPoint.z);
    UpdateAndDrawModel(&gScene->mModel, &gScene->mDraw, 0xb0000002);
    PlayObjectSe(&gScene->mModel);
    UpdateAndDrawModelOrtho(&gScene->mOrthoModel, 255, 0, 0x1000, 0, 0);
    if (gModeInfo.mSceneState < SCENE_STATE_END) {
        DrawNumber();
    }
}

// Draws sprite 0xe3a, and 3 - mKind3TouchesRemaining sprites 0xe39 at gKind3TouchPositions: one per touched kind-3
// popup when the scene starts with 3 of them to touch.
void DrawKind3Touches(void) {
    int touchedCount = 3 - gScene->mKind3TouchesRemaining;
    int i;
    DrawSpriteReturnOne(0xe3a, 8, 84, 100, -1, 2);
    for (i = 0; i < touchedCount; i++) {
        DrawSpriteReturnOne(0xe39, gKind3TouchPositions[i][0], gKind3TouchPositions[i][1], 100, -1, 2);
    }
}

void AdvancePopupRow(void) {
    gScene->mPopupRow++;
    gScene->mRowTimer = gScene->mRowSeconds * SCENE_FRAMES_PER_SECOND;
    if (gScene->mPopupIntervalMs >= gScene->mPopupIntervalMinMs + gScene->mPopupIntervalMsPerRow) {
        gScene->mPopupIntervalMs -= gScene->mPopupIntervalMsPerRow;
    } else {
        gScene->mPopupIntervalMs = gScene->mPopupIntervalMinMs;
    }
    if (gScene->mPopupShowMs >= gScene->mPopupShowMinMs + gScene->mPopupShowMsPerRow) {
        gScene->mPopupShowMs -= gScene->mPopupShowMsPerRow;
    } else {
        gScene->mPopupShowMs = gScene->mPopupShowMinMs;
    }
}

// Restarts mPopupTimer. If a cell is free, steps mPopupRow back while that row of table 0xd64 has a popup count of 0.
// Then starts up to that many popups in free cells: the first of kind 1 when mTouchCount > mKind1TouchThreshold
// (which resets mTouchCount), the rest of a kind picked by the row's four weights.
void AddPopups(void) {
    u32 mask;
    s32 cum[4];
    s32 total;
    int i;
    int startedCount;
    int kind;
    int slot;
    int roll;
    Scene *scene;

    total = -1;
    mask = GetHighBitsMask(POPUP_SLOT_COUNT);
    scene = gScene;
    scene->mPopupTimer = scene->mPopupIntervalMs * SCENE_FRAMES_PER_SECOND / 1000;
    for (i = 0; i < POPUP_SLOT_COUNT; i++) {
        if (gScene->mSlots[i].mState != POPUP_STATE_FREE) {
            mask |= 1 << gScene->mSlots[i].mCellIndex;
        }
    }
    if (mask != -1) {
        do {
            int rowOffset = gScene->mPopupRow * SCENE_POPUP_ROW_SIZE;
            int cellType = GetFileValueType(SCENE_POPUP_ROW_TABLE, rowOffset + 6);
            if (cellType != 2 && cellType != 3) {
                OS_Terminate();
            }
            gScene->mRowPopupCount = GetFileValue(SCENE_POPUP_ROW_TABLE, rowOffset + 6);
            if (gScene->mRowPopupCount == 0) {
                gScene->mPopupRow--;
            }
        } while (gScene->mRowPopupCount == 0);
        for (i = 0; i < 4; i++) {
            total += GetFileValue(SCENE_POPUP_ROW_TABLE, gScene->mPopupRow * SCENE_POPUP_ROW_SIZE + 2 + i);
            cum[i] = total;
        }
        startedCount = 0;
        if (gScene->mTouchCount > gScene->mKind1TouchThreshold) {
            gScene->mTouchCount = 0;
            slot = TakeRandomClearBit(&mask);
            StartPopup(slot, 1, slot);
            startedCount++;
        }
        for (; startedCount < gScene->mRowPopupCount; startedCount++) {
            if (mask == -1) {
                break;
            }
            roll = RandomRange(0, total - 1);
            kind = 0;
            while (cum[kind] < roll) {
                kind++;
            }
            slot = TakeRandomClearBit(&mask);
            StartPopup(slot, kind, slot);
        }
    }
}

void StartPopup(int slot, int type, int index) {
    PopupSlot *slots = gScene->mSlots;
    PopupSlot *popup = &slots[slot];
    popup->mState = POPUP_STATE_WAIT;
    popup->mCellIndex = index;
    slots[slot].mKind = type;
    popup->mAppearFrameCount = POPUP_APPEAR_DISAPPEAR_FRAMES;
    popup->mAppearTimer = POPUP_APPEAR_DISAPPEAR_FRAMES;
    popup->mDisappearFrameCount = POPUP_APPEAR_DISAPPEAR_FRAMES;
    popup->mDisappearTimer = POPUP_APPEAR_DISAPPEAR_FRAMES;
    popup->mShowTimer = gScene->mPopupShowMs * SCENE_FRAMES_PER_SECOND / 1000;
    popup->mWaitTimer = 0;
    if (slots[slot].mKind == 2) {
        popup->mAmount = gScene->mKind2Amount;
    } else if (slots[slot].mKind == 1) {
        popup->mAmount = gScene->mKind1Amount;
    } else if (slots[slot].mKind != 3) {
        popup->mAmount = gScene->mKind0Amount;
    }
}

void UpdatePopups(void) {
    int i;
    Scene *scene;
    PopupSlot *popup;
    int popupX;
    int popupY;
    int redraw;

    for (i = 0; i < POPUP_SLOT_COUNT; i++) {
        scene = gScene;
        popup = &scene->mSlots[i];
        redraw = FALSE;
        popupX = POPUP_CELL_X(popup->mCellIndex);
        popupY = POPUP_CELL_Y(popup->mCellIndex);
        switch (popup->mState) {
            case POPUP_STATE_WAIT:
                popup->mWaitTimer--;
                if (popup->mWaitTimer <= 0) {
                    popup->mState = POPUP_STATE_APPEAR;
                }
                break;
            case POPUP_STATE_APPEAR:
                popup->mAppearTimer--;
                DrawSpriteReturnOne(MapRangeClamped(popup->mAppearTimer, popup->mAppearFrameCount, 0, 0, 6) + 0xe85,
                                    popupX, popupY, 0xbe, -1, 1);
                if (popup->mAppearTimer <= 2) {
                    redraw = TRUE;
                }
                if (popup->mAppearTimer <= 0) {
                    popup->mState = POPUP_STATE_SHOWN;
                }
                break;
            case POPUP_STATE_SHOWN:
                popup->mShowTimer--;
                redraw = TRUE;
                if (popup->mShowTimer <= 0) {
                    popup->mState = POPUP_STATE_DISAPPEAR;
                }
                break;
            case POPUP_STATE_DISAPPEAR:
                popup->mDisappearTimer--;
                DrawSpriteReturnOne(MapRangeClamped(popup->mDisappearTimer, popup->mDisappearFrameCount, 0, 6, 0) +
                                        0xe85,
                                    popupX, popupY, 0xbe, -1, 1);
                if (popup->mDisappearTimer <= 0) {
                    popup->mState = POPUP_STATE_FREE;
                }
                break;
            case POPUP_STATE_TOUCHED:
                popup->mDisappearTimer--;
                DrawModelFileOrtho(0xd0f, popupX, popupY, 0x1000, 0x1000, 0, 0xff, 0);
                if (popup->mDisappearTimer <= 0) {
                    popup->mState = POPUP_STATE_FREE;
                }
                break;
            case POPUP_STATE_END_SCENE:
                gModeInfo.mSceneState = SCENE_STATE_END;
                scene->mModel.mSignals |= 2;
                break;
            case 6:
            case POPUP_STATE_FREE:
                break;
        }
        if (redraw == TRUE) {
            DrawModelFileOrtho(popup->mKind + 0xd0b, popupX, popupY, 0x1000, 0x1000, 0, 0xff, 0);
            AddTouchButton(i + POPUP_BUTTON_FIRST, popupX, popupY, 0, 0, 0xe83);
        }
    }
    if (gModeInfo.mSceneState < SCENE_STATE_POPUPS_ONLY && gSystemState.mTouchPressed) {
        if (TestButtonRange(TOUCH_PRESSED, POPUP_BUTTON_FIRST, POPUP_BUTTON_FIRST + POPUP_SLOT_COUNT - 1)) {
            HandlePopupTouch(&gScene->mSlots[(u16) gTouchInput.mTrail.mTouchState.mButtonState - POPUP_BUTTON_FIRST]);
        }
    }
}

void HandlePopupTouch(PopupSlot *slot) {
    PopupPos pos;

    pos.x = POPUP_CELL_X(slot->mCellIndex);
    pos.y = POPUP_CELL_Y(slot->mCellIndex);
    AddAnimObjSlot(5, pos.x, pos.y, 30, 1);
    slot->mState = POPUP_STATE_TOUCHED;
    slot->mDisappearTimer = 30;
    gScene->mTouchCount++;
    if (slot->mKind == 3) {
        gScene->mKind3TouchesRemaining--;
        gScene->mTouchCount = 0;
        if (gScene->mKind3TouchesRemaining <= 0) {
            slot->mShowTimer = 0;
            slot->mState = POPUP_STATE_END_SCENE;
            gModeInfo.mSceneState = SCENE_STATE_POPUPS_ONLY;
        }
        StartShake(200);
        PlayWaveKeepAlive(0x72, 100, 0, 0x40, 0xffff, 0);
    } else if (slot->mKind == 1) {
        gScene->mEndTimer += gScene->mKind1Amount;
        gScene->mEndTimer = gScene->mEndTimer < gScene->mEndTimerMax ? gScene->mEndTimer : gScene->mEndTimerMax;
        PlayWaveKeepAlive(0x75, 100, 0, 0x40, 0xffff, 0);
    } else if (slot->mKind == 2) {
        AddCappedAt999Shifted(&gScene->mScore, gScene->mKind2Amount, 0);
        ShowNumber(gScene->mKind2Amount, &pos);
        gScene->mDraw.mPos.z = gScene->mBasePos.z - 0xc800;
        PlayWaveKeepAlive(0x74, 100, 0, 0x40, 0xffff, 0);
    } else {
        AddCappedAt999Shifted(&gScene->mScore, gScene->mKind0Amount, 0);
        ShowNumber(gScene->mKind0Amount, &pos);
        gScene->mDraw.mPos.z = gScene->mBasePos.z - 0xc800;
        PlayWaveKeepAlive(0x73, 100, 0, 0x40, 0xffff, 0);
    }
}

void LoadSceneValues(void) {
    int base;
    base = gModeInfo.mTableRow * SCENE_THRESHOLD_ROW_SIZE;
    gScene->mEndTimer = GetFileValue(SCENE_THRESHOLD_TABLE, base + 2) * SCENE_FRAMES_PER_SECOND;
    gScene->mEndTimerMax = gScene->mEndTimer;
    base = (gModeInfo.mTableRow + 1) * SCENE_THRESHOLD_ROW_SIZE;
    gScene->mScoreThreshold = GetFileValue(SCENE_THRESHOLD_TABLE, base);
    base = gModeInfo.mTableRow * SCENE_THRESHOLD_ROW_SIZE;
    gScene->mKind3TouchesRemaining = GetFileValue(SCENE_THRESHOLD_TABLE, base + 4);
    base = gModeInfo.mTableRow * SCENE_POPUP_TABLE_ROW_SIZE;
    gScene->mPopupIntervalMs = GetFileValue(SCENE_POPUP_TABLE, base + 2);
    base = gModeInfo.mTableRow * SCENE_POPUP_TABLE_ROW_SIZE;
    gScene->mPopupIntervalMsPerRow = GetFileValue(SCENE_POPUP_TABLE, base + 3);
    base = gModeInfo.mTableRow * SCENE_POPUP_TABLE_ROW_SIZE;
    gScene->mPopupIntervalMinMs = GetFileValue(SCENE_POPUP_TABLE, base + 4);
    base = gModeInfo.mTableRow * SCENE_POPUP_TABLE_ROW_SIZE;
    gScene->mRowSeconds = GetFileValue(SCENE_POPUP_TABLE, base + 5);
    base = gModeInfo.mTableRow * SCENE_POPUP_TABLE_ROW_SIZE;
    gScene->mPopupShowMs = GetFileValue(SCENE_POPUP_TABLE, base + 6);
    base = gModeInfo.mTableRow * SCENE_POPUP_TABLE_ROW_SIZE;
    gScene->mPopupShowMsPerRow = GetFileValue(SCENE_POPUP_TABLE, base + 7);
    base = gModeInfo.mTableRow * SCENE_POPUP_TABLE_ROW_SIZE;
    gScene->mPopupShowMinMs = GetFileValue(SCENE_POPUP_TABLE, base + 8);
    base = (gModeInfo.mTableRow + 1) * SCENE_POPUP_TABLE_ROW_SIZE;
    gScene->mKind0Amount = GetFileValue(SCENE_POPUP_TABLE, base);
    base = gModeInfo.mTableRow * SCENE_POPUP_TABLE_ROW_SIZE;
    gScene->mKind1Amount = GetFileValue(SCENE_POPUP_TABLE, base + 10) * SCENE_FRAMES_PER_SECOND;
    base = gModeInfo.mTableRow * SCENE_POPUP_TABLE_ROW_SIZE;
    gScene->mKind2Amount = GetFileValue(SCENE_POPUP_TABLE, base + 9);
    base = gModeInfo.mTableRow * SCENE_POPUP_TABLE_ROW_SIZE;
    gScene->mKind1TouchThreshold = GetFileValue(SCENE_POPUP_TABLE, base + 12);
}

void ClearNumber(void) {
    gScene->mNumberLevel = 0;
    gScene->mNumber = 0;
}

void ShowNumber(int value, const PopupPos *pos) {
    gScene->mNumberLevel = 0;
    gScene->mPos = *pos;
    gScene->mNumber = value;
}

void DrawNumber(void) {
    Scene *scene = gScene;
    int drawX;
    int drawY;

    if (scene->mNumberLevel < 0x4000 && scene->mNumber != 0) {
        drawX = scene->mPos.x;
        EaseLevel(&scene->mNumberLevel, 12);
        scene = gScene;
        drawY = scene->mPos.y - MapRange(scene->mNumberLevel, 0, 0x4000, 0, 30);
        if (drawY <= 20) {
            drawY = 20;
        }
        DrawDecimal(drawX, drawY, scene->mNumber, gNumberFont0a1d, 2, 1);
    }
}

int GetSceneScoreThreshold(u8 tableRow) {
    return GetFileValue(SCENE_THRESHOLD_TABLE, (tableRow + 1) * SCENE_THRESHOLD_ROW_SIZE);
}
