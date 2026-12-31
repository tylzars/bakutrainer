#include <nitro/os.h>
#include <stdio.h>
#include <Main/clib.h>
#include <Main/Save/save_blocks.h>
#include <Main/System/random_angle.h>
#include <Main/System/screen_fade.h>
#include <Main/System/game_math.h>
#include <Main/System/bg_image.h>
#include <Main/System/state_flow.h>
#include <Main/Scene/stage_info_panel.h>
#include <Main/Scene/mode_select.h>
#include <nitro/mi.h>
#include <Main/System/prompt_screen.h>
#include <Main/System/sound_control.h>
#include <Main/System/game_util.h>
#include <Main/Scene/stage_data.h>
#include <Main/Scene/stage_camera.h>
#include <Main/Scene/stage_map_menu.h>
#include <Main/Scene/move_object.h>
#include <Main/Minigame/three_in_row.h>
#include <Main/Graphics/sprite_slots.h>
#include <Main/Scene/stage_progress.h>
#include <Main/Graphics/text_draw.h>
#include <Main/Graphics/vram_cache.h>
#include <Main/Graphics/model.h>
#include <Main/Graphics/texture_blocks.h>
#include <Main/Sound/wave_player.h>
#include <Main/System/file_loader.h>
#include <Main/Map/map_entries.h>
#include <Main/Map/map_floor.h>
#include <Main/Graphics/script_data.h>
#include <Main/Input/touch_buttons.h>
#include <Main/System/system_init.h>
#include <Main/Graphics/gx_pool.h>

StageInfo gStageInfos[3];
FollowerGroup gFollowerGroup;
StageRec gStages[STAGE_MAX];
GameWork gGameWork;

void ClearPanelState(void) {
    gGameWork.mPanelState = 0;
}

void SetStageCameraFar(int stage) {
    StageRec *rec = &gStages[stage];
    int distancePerFrame = rec->mDistancePerFrame >> 4;
    int height;

    if (stage < 0 || stage >= STAGE_MAX) {
        OS_Terminate();
    }
    gMapState.mCamera.mLookAtGoal.x = rec->mLookAtPos.x;
    gMapState.mCamera.mLookAtGoal.z = rec->mLookAtPos.z;
    gMapState.mCamera.mLookAtGoal.y = rec->mLookAtPos.y;
    gMapState.mCamera.mPosGoal.x = rec->mPos.x - 400 * FX_SinCosTable_[(rec->mCameraAngle >> 4) * 2];
    gMapState.mCamera.mPosGoal.z = rec->mPos.z + 400 * FX_SinCosTable_[(rec->mCameraAngle >> 4) * 2 + 1];
    height = rec->mPos.y + MapRangeFromZero(distancePerFrame, 0xc00, 0x320000, 0x4b0000);
    gMapState.mCamera.mPosGoal.y = height;
    if (height > 0x5dc000) {
        gMapState.mCamera.mPosGoal.y = 0x5dc000;
    }
    EaseCameraToGoals();
}

void SetStageCameraNear(int stage) {
    StageRec *rec = &gStages[stage];

    if (stage < 0 || stage >= STAGE_MAX) {
        OS_Terminate();
    }
    gMapState.mCamera.mLookAtGoal.x = rec->mLookAtPos.x;
    gMapState.mCamera.mLookAtGoal.z = rec->mLookAtPos.z;
    gMapState.mCamera.mLookAtGoal.y = rec->mLookAtPos.y;
    gMapState.mCamera.mPosGoal.x = rec->mPos.x - 300 * FX_SinCosTable_[(rec->mCameraAngle >> 4) * 2];
    gMapState.mCamera.mPosGoal.z = rec->mPos.z + 300 * FX_SinCosTable_[(rec->mCameraAngle >> 4) * 2 + 1];
    gMapState.mCamera.mPosGoal.y = rec->mPos.y + 0x64000;
    EaseCameraToGoals();
}

void UpdateStageCamera(int stage) {
    if (stage < -1 || stage >= STAGE_MAX) {
        OS_Terminate();
    }
    if (stage != -1) {
        if (gGameWork.mPanelState <= 1) {
            SetStageCameraFar(stage);
        } else {
            SetStageCameraNear(stage);
        }
        return;
    }
    gGameWork.mStageMapView.mCameraPos.x = gGameWork.mStageMapView.mLookAt.x - 600 * FX_SinCosTable_[0];
    gGameWork.mStageMapView.mCameraPos.z = gGameWork.mStageMapView.mLookAt.z + 600 * FX_SinCosTable_[1];
    gGameWork.mStageMapView.mCameraPos.y = gGameWork.mStageMapView.mLookAt.y + 0x3e8000;
    EaseVecToward(&gMapState.mCamera.mLookAtGoal, gGameWork.mStageMapView.mLookAt,
                  gGameWork.mStageMapView.mCameraEaseDivisor);
    EaseVecToward(&gMapState.mCamera.mPosGoal, gGameWork.mStageMapView.mCameraPos,
                  gGameWork.mStageMapView.mCameraEaseDivisor);
    EaseCameraToGoals();
}

// Draws the counted objects in view, and on type 0xa the number they still have.
void DrawCountedMapObjects(void) {
    int i;
    DrawParams params;
    char text[12];
    s32 pos[2];
    CountedMapObject *obj;

    for (i = 0; i < gGameWork.mCountedObjectCount; i++) {
        obj = &gGameWork.mCountedObjects[i];
        if (obj->mModel.mId != 0) {
            SetDrawParams(&params, obj->mPosX << 9, 0, obj->mPosZ << 9, 0x1000, obj->mAngle << 8, 0, 0xff, 0x100);
            if (IsBoxInView(&params.mPos, 0x12c000, 0x190000, 0x190000) == 1) {
                UpdateAndDrawModel(&obj->mModel, &params, 0);
                if (obj->mKind == 10) {
                    sprintf(text, "%d", obj->mRemaining);
                    ProjectToScreen(&params, pos);
                    DrawText(pos[0], pos[1], gFont02f6, text, 2, 0x82, 0x10, 1);
                }
            }
        }
    }
}

// Applies the map object the stage touches (turn back, speed up, push out, send on, move to its pair), then draws all.
void ApplyAndDrawContactMapObjects(int stage) {
    StageRec *rec = &gStages[stage];
    s32 stageX = rec->mPos.x / 512;
    s32 stageZ = rec->mPos.z / 512;
    int moved = 0;
    ContactMapObject *object;
    ContactMapObject *drawObject;
    int i;
    int distance;
    int dx;
    int dz;
    DrawParams params;
    Vec3 pos;

    if (stage < 0 || stage >= STAGE_MAX) {
        OS_Terminate();
    }
    object = gGameWork.mContactObjects;
    for (i = 0; i < gGameWork.mContactObjectCount; i++, object++) {
        dx = object->mPosX - stageX;
        dz = object->mPosZ - stageZ;
        if (object->mKind == 0x19) {
            distance = Length2d(dx, dz);
            if (distance < 400) {
                break;
            }
        } else if (object->mKind == 0x14) {
            if (abs(dx) < 400 && abs(dz) < 800) {
                object->mNearFrames++;
                object->mModel.mSignals |= 1;
                if (object->mNearFrames > (object->mTriggerDelay + 1) * 6) {
                    rec->mMoveAngle += 0x8000;
                    rec->mDistancePerFrame += 0x2000;
                    object->mNearFrames = 0;
                    AddMapObjectTimeOrScore(rec, 0x14, i);
                    object->mModel.mSignals |= 2;
                    PlayWaveKeepAlive(0x2b, 0x64, 0, 0x40, 0xffff, 0);
                }
            } else {
                object->mNearFrames = 0;
            }
        } else {
            distance = abs(dx) + abs(dz);
            if (distance < 400) {
                break;
            }
        }
    }
    if (i != gGameWork.mContactObjectCount) {
        switch (object->mKind) {
            case 0xf:
                rec->mPos = rec->mPrevPos;
                rec->mMoveAngle += 0x8000;
                rec->mDistancePerFrame = 0x2000;
                AddMapObjectTimeOrScore(rec, 0xf, i);
                break;
            case 0x19: {
                int pushScale = 0x32000 / distance;
                int pushX = stageX - object->mPosX;
                int pushZ = stageZ - object->mPosZ;
                pushX *= pushScale;
                pushZ *= pushScale;
                rec->mPos.x = pushX + (object->mPosX << 9);
                rec->mPos.z = pushZ + (object->mPosZ << 9);
                rec->mMoveAngle = AngleOfVector(rec->mPos.x / 512 - object->mPosX, rec->mPos.z / 512 - object->mPosZ);
                rec->mDistancePerFrame += 0x4000;
                PlayWaveKeepAlive(0x28, 0x64, 0, 0x40, 0xffff, 0);
                break;
            }
            case 0x23:
                rec->mMoveAngle = ((object->mQuarterTurns + 1) & 3) << 14;
                rec->mDistancePerFrame = 0x14000;
                PlayWaveKeepAlive(1, 0x64, 0, 0x40, 0xffff, 0);
                break;
            case 0x28:
                moved = 1;
                if (rec->mMetPairObject == 0) {
                    u8 key = object->mTargetId;
                    ContactMapObject *targetObject = gGameWork.mContactObjects;
                    int j;

                    SetFaded(moved);
                    PlayWaveKeepAlive(0x59, 0x64, 0, 0x40, 0xffff, 0);
                    rec->mDistancePerFrame = 0;
                    for (j = 0; j < gGameWork.mContactObjectCount; j++, targetObject++) {
                        if (targetObject->mKind == 0x28 && targetObject->mId == key) {
                            rec->mPos.x = targetObject->mPosX << 9;
                            rec->mPos.z = targetObject->mPosZ << 9;
                            break;
                        }
                    }
                }
                break;
        }
    } else {
        rec->mPrevPos = rec->mPos;
    }
    rec->mMetPairObject = moved;
    drawObject = gGameWork.mContactObjects;
    i = 0;
    while (i < gGameWork.mContactObjectCount) {
        pos.x = drawObject->mPosX << 9;
        pos.z = drawObject->mPosZ << 9;
        pos.y = 0;
        if (IsBoxInView(&pos, 0x190000, 0x190000, 0x190000) == 1) {
            switch (drawObject->mKind) {
                case 0x19:
                    if (drawObject == object) {
                        drawObject->mModel.mSignals |= 1;
                    }
                    SetDrawParams(&params, pos.x, pos.y, pos.z, 0x1000, 0, 0, 0xff, 0x100);
                    UpdateAndDrawModel(&drawObject->mModel, &params, 0);
                    break;
                case 0x14:
                    pos.y = 0;
                    SetDrawParams(&params, pos.x, pos.y, pos.z, 0x1000, ((drawObject->mQuarterTurns + 1) & 3) << 14, 0,
                                  0xff, 0x100);
                    UpdateAndDrawModel(&drawObject->mModel, &params, 0);
                    break;
                case 0x28:
                    pos.y = 0;
                    SetDrawParams(&params, pos.x, pos.y, pos.z, 0x1000, ((drawObject->mQuarterTurns + 1) & 3) << 14, 0,
                                  0xff, 0x100);
                    UpdateAndDrawModel(&drawObject->mModel, &params, 0);
                    break;
                case 0xf:
                    pos.y = 0;
                    SetDrawParams(&params, pos.x, pos.y, pos.z, 0x1000, ((drawObject->mQuarterTurns + 1) & 3) << 14, 0,
                                  0xff, 0x100);
                    DrawModelFile(0xc87, &params, 0);
                    break;
                case 0x23:
                    pos.y = 0;
                    SetDrawParams(&params, pos.x, pos.y, pos.z, 0x1000, drawObject->mQuarterTurns << 14, 0, 0xff,
                                  0x100);
                    DrawModelFile(0xc8a, &params, 0);
                    break;
            }
        }
        drawObject++;
        i++;
    }
}

// Draws the time-or-score objects in view and adds the time or score of the first one the stage reaches.
void DrawMapObjectsAndAddTimeOrScore(int stage) {
    StageRec *rec = &gStages[stage];
    s32 stageX = rec->mPos.x / 512;
    s32 stageZ = rec->mPos.z / 512;
    DrawParams params;
    Vec3 pos;
    int i;
    TimeOrScoreMapObject *obj = gGameWork.mTimeOrScoreObjects;
    int found;
    int dx;
    int dz;

    if (stage < 0 || stage >= STAGE_MAX) {
        OS_Terminate();
    }
    SetDrawParams(&params, 0, 0, 0, 0x1000, 0, 2, 0xff, 0);
    i = 0;
    pos.y = 0;
    found = -1;
    while (i < gGameWork.mTimeOrScoreObjectCount) {
        if (obj->mPresent == TRUE) {
            pos.x = obj->mPosX << 9;
            pos.z = obj->mPosZ << 9;
            if (IsBoxInView(&pos, 0x190000, 0x190000, 0x190000) == 1) {
                params.mPos.x = pos.x;
                params.mPos.z = pos.z;
                if (obj->mKind == 0x1e) {
                    UpdateAndDrawModel(&obj->mModel, &params, 0);
                }
                if (found == -1) {
                    dx = obj->mPosX;
                    dz = obj->mPosZ;
                    dx -= stageX;
                    dz -= stageZ;
                    if (abs(dx) + abs(dz) < 400) {
                        found = i;
                    }
                }
            }
        }
        i++;
        obj++;
    }
    if (found != -1) {
        obj = &gGameWork.mTimeOrScoreObjects[found];
        if (obj->mKind == 0x1e) {
            AddMapObjectTimeOrScore(rec, 0x1e, found);
            obj->mPresent = FALSE;
            PlayWaveKeepAlive(0xe0, 0x64, 0, 0x40, 0xffff, 0);
        }
    }
}

// Fills mCountedObjects, mContactObjects, mTimeOrScoreObjects and mFollowerEntries and their counts, by entry type,
// from the map entry list in chunk 0x5514. Also clears gFollowerGroup and sets its defaults (mSlowRange 600,
// mNearDistance 0x640, mUseRingTest 1). Called by state 4's set-up.
void SetupMapObjects(void) {
    int followerEntryCount = 0;
    int countedObjectCount = 0;
    int contactObjectCount = 0;
    int timeOrScoreObjectCount = 0;
    u16 entryCount;
    u16 *entry;
    Vec3 pos;
    u8 flags;

    memset(gGameWork.mFollowerEntries, 0, 0x384);
    memset(&gGameWork.mFixedTargetRing, 0, 0x10);
    memset(&gFollowerGroup, 0, sizeof(gFollowerGroup));
    gGameWork.mScoreObjectRemaining = 0;
    entry = GetMapChunk(0x5514);
    entryCount = *entry;
    entry += 2;
    while (entryCount-- != 0) {
        int extra = *entry & 0xf;
        int type = (*entry >> 4) & 0x7f;

        GetMapEntryPosByIndex(entry[1], &pos, &flags);
        if (type == 0xf) {
            gGameWork.mContactObjects[contactObjectCount].mKind = type;
            gGameWork.mContactObjects[contactObjectCount].mPosX = pos.x / 512;
            gGameWork.mContactObjects[contactObjectCount].mPosZ = pos.z / 512;
            gGameWork.mContactObjects[contactObjectCount].mTimeHundredsSubtracted = ReadBits(entry + 2, 0, 3);
            contactObjectCount++;
        } else if (type == 0x14) {
            gGameWork.mContactObjects[contactObjectCount].mKind = type;
            gGameWork.mContactObjects[contactObjectCount].mPosX = pos.x / 512;
            gGameWork.mContactObjects[contactObjectCount].mPosZ = pos.z / 512;
            gGameWork.mContactObjects[contactObjectCount].mTriggerDelay = ReadBits(entry + 2, 0, 1);
            gGameWork.mContactObjects[contactObjectCount].mNearFrames = 0;
            gGameWork.mContactObjects[contactObjectCount].mQuarterTurns = (u32) flags >> 6;
            InitModel(&gGameWork.mContactObjects[contactObjectCount].mModel, 0, 0, 0, gStageCameraModelScripts[6]);
            contactObjectCount++;
        } else if (type == 0x19) {
            gGameWork.mContactObjects[contactObjectCount].mKind = type;
            gGameWork.mContactObjects[contactObjectCount].mPosX = pos.x / 512;
            gGameWork.mContactObjects[contactObjectCount].mPosZ = pos.z / 512;
            InitModel(&gGameWork.mContactObjects[contactObjectCount].mModel, 0, 0, 0, gStageCameraModelScripts[0]);
            contactObjectCount++;
        } else if (type == 0x1e) {
            gGameWork.mTimeOrScoreObjects[timeOrScoreObjectCount].mKind = type;
            gGameWork.mTimeOrScoreObjects[timeOrScoreObjectCount].mPosX = pos.x / 512;
            gGameWork.mTimeOrScoreObjects[timeOrScoreObjectCount].mPosZ = pos.z / 512;
            gGameWork.mTimeOrScoreObjects[timeOrScoreObjectCount].mPresent = TRUE;
            gGameWork.mTimeOrScoreObjects[timeOrScoreObjectCount].mAmountAndIsTime[1] = ReadBits(entry + 2, 0, 0);
            gGameWork.mTimeOrScoreObjects[timeOrScoreObjectCount].mAmountAndIsTime[0] = ReadBits(entry + 2, 1, 7);
            if (gGameWork.mTimeOrScoreObjects[timeOrScoreObjectCount].mAmountAndIsTime[1] == 0) {
                InitModel(&gGameWork.mTimeOrScoreObjects[timeOrScoreObjectCount].mModel, 0xc89, 0xc88, 2, 0);
                gGameWork.mScoreObjectRemaining++;
            } else {
                InitModel(&gGameWork.mTimeOrScoreObjects[timeOrScoreObjectCount].mModel, 0xc8c, 0xc8b, 2, 0);
            }
            timeOrScoreObjectCount++;
        } else if (type == 0x23) {
            gGameWork.mContactObjects[contactObjectCount].mKind = type;
            gGameWork.mContactObjects[contactObjectCount].mPosX = pos.x / 512;
            gGameWork.mContactObjects[contactObjectCount].mPosZ = pos.z / 512;
            gGameWork.mContactObjects[contactObjectCount].mQuarterTurns = (u32) flags >> 6;
            contactObjectCount++;
        } else if (type == 0x28) {
            gGameWork.mContactObjects[contactObjectCount].mKind = type;
            gGameWork.mContactObjects[contactObjectCount].mPosX = pos.x / 512;
            gGameWork.mContactObjects[contactObjectCount].mPosZ = pos.z / 512;
            gGameWork.mContactObjects[contactObjectCount].mTargetId = ReadBits(entry + 2, 0, 3);
            gGameWork.mContactObjects[contactObjectCount].mId = ReadBits(entry + 2, 4, 7);
            InitModel(&gGameWork.mContactObjects[contactObjectCount].mModel, 0xc8e, 0xc8d, 2, 0);
            contactObjectCount++;
        } else if (type == 5) {
            gGameWork.mFollowerEntries[followerEntryCount].mPos = pos;
            gGameWork.mFollowerEntries[followerEntryCount].mKind = ReadBits(entry + 2, 0, 0);
            gGameWork.mFollowerEntries[followerEntryCount].mPresent = TRUE;
            followerEntryCount++;
        } else if (type == 0xa || type == 0x2d) {
            gGameWork.mCountedObjects[countedObjectCount].mPosX = pos.x / 512;
            gGameWork.mCountedObjects[countedObjectCount].mPosZ = pos.z / 512;
            gGameWork.mCountedObjects[countedObjectCount].mAngle = flags;
            gGameWork.mCountedObjects[countedObjectCount].mKind = type;
            if (type == 0xa) {
                gGameWork.mCountedObjects[countedObjectCount].mRemaining = ReadBits(entry + 2, 0, 2);
                InitModel(&gGameWork.mCountedObjects[countedObjectCount].mModel, 0, 0, 0, gStageCameraModelScripts[1]);
            } else if (type == 0x2d) {
                gGameWork.mCountedObjects[countedObjectCount].mUnk_187 = ReadBits(entry + 2, 0, 2);
                gGameWork.mCountedObjects[countedObjectCount].mRemaining = 0x20;
                InitModel(&gGameWork.mCountedObjects[countedObjectCount].mModel, 0, 0, 0, gStageCameraModelScripts[2]);
            }
            countedObjectCount++;
        }
        entry += extra + 2;
    }
    if (countedObjectCount >= 8) {
        OS_Terminate();
    }
    gGameWork.mCountedObjectCount = countedObjectCount;
    if (followerEntryCount >= 0x20) {
        OS_Terminate();
    }
    gGameWork.mFollowerEntryCount = followerEntryCount;
    if (contactObjectCount >= 0x30) {
        OS_Terminate();
    }
    gGameWork.mContactObjectCount = contactObjectCount;
    if (timeOrScoreObjectCount >= 0x20) {
        OS_Terminate();
    }
    gGameWork.mTimeOrScoreObjectCount = timeOrScoreObjectCount;
    gFollowerGroup.mFollowerCount = 1;
    gFollowerGroup.mSlowRange = 600;
    gFollowerGroup.mNearDistance = 0x640;
    gFollowerGroup.mUseRingTest = TRUE;
}

void UpdateFollowers(int stage) {
    StageRec *rec = &gStages[stage];
    int followerCount;
    int i;

    if (stage < 0 || stage >= STAGE_MAX) {
        OS_Terminate();
    }
    followerCount = 0;
    for (i = 0; i < gGameWork.mFollowerEntryCount; i++) {
        if (i >= 0x20) {
            OS_Terminate();
        }
        if (followerCount >= 0x11) {
            OS_Terminate();
        }
        if (gGameWork.mFollowerEntries[i].mPresent != 0) {
            int dx = abs(gGameWork.mFollowerEntries[i].mPos.x - rec->mPos.x);
            int dz = abs(gGameWork.mFollowerEntries[i].mPos.z - rec->mPos.z);
            if (dx + dz < 0x4b0000) {
                gFollowerGroup.mFollowers[followerCount].mPos.x = gGameWork.mFollowerEntries[i].mPos.x / 512;
                gFollowerGroup.mFollowers[followerCount].mPos.y = gGameWork.mFollowerEntries[i].mPos.y / 512;
                gFollowerGroup.mFollowers[followerCount].mPos.z = gGameWork.mFollowerEntries[i].mPos.z / 512;
                gFollowerGroup.mFollowers[followerCount].mDiameter = 300;
                gFollowerGroup.mFollowers[followerCount].mMaxDistancePerFrame = 32.0f;
                gFollowerGroup.mFollowers[followerCount].mFollowerEntryIndex = i;
                gGameWork.mFollowerEntries[i].mInRange = TRUE;
                followerCount++;
            } else {
                gGameWork.mFollowerEntries[i].mInRange = FALSE;
            }
        }
    }
    if (gGameWork.mFixedTargetTimer != 0) {
        gGameWork.mFixedTargetTimer--;
        gFollowerGroup.mFollowers[followerCount].mPos.x = gGameWork.mFixedTargetX;
        gFollowerGroup.mFollowers[followerCount].mPos.z = gGameWork.mFixedTargetZ;
        gFollowerGroup.mFollowers[followerCount].mDiameter = 0;
        gFollowerGroup.mTargetFixed = TRUE;
    } else {
        gFollowerGroup.mFollowers[followerCount].mPos.x = rec->mPos.x / 512;
        gFollowerGroup.mFollowers[followerCount].mPos.y = rec->mPos.y / 512;
        gFollowerGroup.mFollowers[followerCount].mPos.z = rec->mPos.z / 512;
        gFollowerGroup.mFollowers[followerCount].mDiameter = 900;
        gFollowerGroup.mFollowers[followerCount].mMaxDistancePerFrame = 0;
        gFollowerGroup.mTargetFixed = FALSE;
    }
    gFollowerGroup.mFollowerCount = followerCount;
    MoveFollowers(&gFollowerGroup);
    for (i = 0; i < followerCount; i++) {
        int entryIndex = gFollowerGroup.mFollowers[i].mFollowerEntryIndex;
        if (gGameWork.mFollowerEntries[entryIndex].mInRange == TRUE) {
            gGameWork.mFollowerEntries[entryIndex].mPos.x = 512.0f * gFollowerGroup.mFollowers[i].mPos.x;
            gGameWork.mFollowerEntries[entryIndex].mPos.y = 512.0f * gFollowerGroup.mFollowers[i].mPos.y;
            gGameWork.mFollowerEntries[entryIndex].mPos.z = 512.0f * gFollowerGroup.mFollowers[i].mPos.z;
        }
    }
    for (i = 0; i < gGameWork.mFollowerEntryCount; i++) {
        if (gGameWork.mFollowerEntries[i].mInRange == TRUE) {
            if (IsMapCellMarkedInViewDistance(gGameWork.mFollowerEntries[i].mPos.x,
                                              gGameWork.mFollowerEntries[i].mPos.z) == 1) {
                ProjectToScreen(&gGameWork.mFollowerEntries[i], gGameWork.mFollowerEntries[i].mScreenPos);
            }
        }
    }
    for (i = 0; i < gGameWork.mFollowerEntryCount; i++) {
        if (gGameWork.mFollowerEntries[i].mInRange == TRUE) {
            DrawModelFileBelowPos(&gGameWork.mFollowerEntries[i].mPos, 0x38400, 0x400);
            DrawSprite(gGameWork.mFollowerEntries[i].mKind == 0 ? 0xe24 : 0xe23,
                       gGameWork.mFollowerEntries[i].mScreenPos[0], gGameWork.mFollowerEntries[i].mScreenPos[1], 0, 1);
        }
    }
}

// One follower's step, run by MoveFollowers (called from UpdateFollowers) for each follower whose
// mMaxDistancePerFrame is not 0: the ring test (a hit puts it back at mPrevPos), the sector distances to the other
// followers and the speed from the follower found ahead. angle is unused.
void UpdateFollower(FollowerGroup *followers, int index, u16 angle) {
    int bestIdx = 0;
    Follower *follower = &followers->mFollowers[index];
    StageRec *rec = &gStages[gGameWork.mSelectedStageIndex];
    int bestDist;
    int j;
    Follower *other;

    if (gGameWork.mSelectedStageIndex < 0 || gGameWork.mSelectedStageIndex >= STAGE_MAX) {
        OS_Terminate();
    }
    if (follower->mFollowerEntryIndex >= 0x20) {
        OS_Terminate();
    }
    bestDist = followers->mNearDistance;
    for (j = 0; j < 8; j++) {
        follower->mSectorDistances[j] = 30000;
    }
    if (followers->mUseRingTest == TRUE) {
        Vec3 pos;
        pos.x = 512.0f * follower->mPos.x;
        pos.y = 512.0f * follower->mPos.y;
        pos.z = 512.0f * follower->mPos.z;
        if (FindNearestRingSegment(&pos, follower->mDiameter, 0x6e, 0, 0x13, 0)) {
            if ((gMapState.mCamera.mNearestRingKey & 0x10) && gGameWork.mFixedTargetTimer != 0 &&
                gGameWork.mFollowerEntries[follower->mFollowerEntryIndex].mKind == 0 &&
                gGameWork.mFixedTargetRing == gMapState.mCamera.mNearestRing &&
                gGameWork.mCountedObjects[gGameWork.mFixedTargetObjectIndex].mRemaining > 0) {
                gGameWork.mCountedObjects[gGameWork.mFixedTargetObjectIndex].mModel.mSignals |= 1;
                gGameWork.mCountedObjects[gGameWork.mFixedTargetObjectIndex].mRemaining--;
                if (gGameWork.mCountedObjects[gGameWork.mFixedTargetObjectIndex].mRemaining == 0) {
                    SetLinkedRingKeys(gGameWork.mFixedTargetRing, 0, 0);
                    gGameWork.mCountedObjects[gGameWork.mFixedTargetObjectIndex].mModel.mSignals |= 2;
                    PlayWaveKeepAlive(0xdb, 0x64, 0, 0x40, 0xffff, 0);
                } else {
                    PlayWaveKeepAlive(0xdd, 0x64, 0, 0x40, 0xffff, 0);
                }
                gGameWork.mFollowerEntries[follower->mFollowerEntryIndex].mPresent = FALSE;
                gGameWork.mFollowerEntries[follower->mFollowerEntryIndex].mInRange = FALSE;
            }
            {
                u32 segmentAngle = GetNearestSegmentAngle();
                int cross = Cross2d(gMapState.mCamera.mNearestSegmentStart.x, gMapState.mCamera.mNearestSegmentStart.z,
                                    gMapState.mCamera.mNearestSegmentEnd.x, gMapState.mCamera.mNearestSegmentEnd.z,
                                    follower->mPos.x, follower->mPos.z);
                follower->mPos = follower->mPrevPos;
                follower->mAngle = segmentAngle + (SIGN_OF(cross) << 14);
                follower->mTargetAngle = follower->mAngle;
            }
        }
    }
    j = 0;
    if (j < followers->mFollowerCount + 1) {
        other = followers->mFollowers;
        do {
            int dx;
            int dz;
            int dist;

            if (j != index) {
                dx = other->mPos.x - follower->mPos.x;
                dz = other->mPos.z - follower->mPos.z;
                dist = Length2d(dx, dz);
                if (dist < followers->mNearDistance) {
                    u32 direction = AngleOfVector(dx, dz);
                    const s16 *sinCosMinusQuarter = &FX_SinCosTable_[((u16) (direction - 0x4000) >> 4) * 2];
                    int ownEdgeX = follower->mPos.x + (follower->mDiameter * sinCosMinusQuarter[0] / 2 / 0x1000);
                    int ownEdgeZ = follower->mPos.z - (follower->mDiameter * sinCosMinusQuarter[1] / 2 / 0x1000);
                    const s16 *sinCosPlusQuarter = &FX_SinCosTable_[((u16) (direction + 0x4000) >> 4) * 2];
                    int otherEdgeX = other->mPos.x + (other->mDiameter * sinCosPlusQuarter[0] / 2 / 0x1000);
                    int otherEdgeZ = other->mPos.z - (other->mDiameter * sinCosPlusQuarter[1] / 2 / 0x1000);
                    u32 span = AngleDistance(direction, AngleOfVector(otherEdgeX - ownEdgeX, otherEdgeZ - ownEdgeZ));
                    u16 sweepAngle = direction - (u16) span;
                    u32 sweepEnd = direction + span;

                    while (IsAngleIncreasing(sweepEnd, sweepAngle) == TRUE) {
                        u16 sector = ((sweepAngle + 0x1000) / 0x2000) & 7;
                        if (follower->mSectorDistances[sector] > dist) {
                            follower->mSectorDistances[sector] = dist;
                        }
                        sweepAngle += 0x200;
                    }
                    if (follower->mSectorDistances[(u32) follower->mAngle >> 13] < bestDist) {
                        bestDist = dist;
                        bestIdx = j;
                    }
                }
            }
            other++;
            j++;
        } while (j < followers->mFollowerCount + 1);
    }
    if (bestDist < followers->mNearDistance) {
        int meanDiameter = (follower->mDiameter + followers->mFollowers[bestIdx].mDiameter) / 2;
        int limit = followers->mSlowRange + meanDiameter;

        bestDist = (bestDist >= limit) ? limit : bestDist;
        follower->mDistancePerFrame =
            follower->mMaxDistancePerFrame * MapRange(bestDist, meanDiameter, limit, 0, 0x400) / 1024.0f;
        follower->mNeighbourAhead = TRUE;
        if (follower->mDistancePerFrame < 0.1) {
            if (gGameWork.mFollowerEntries[follower->mFollowerEntryIndex].mKind == 1 &&
                bestIdx == followers->mFollowerCount && gFollowerGroup.mTargetFixed == FALSE) {
                gGameWork.mFollowerEntries[follower->mFollowerEntryIndex].mPresent = FALSE;
                gGameWork.mFollowerEntries[follower->mFollowerEntryIndex].mInRange = FALSE;
                AddMapObjectTimeOrScore(rec, 5, -1);
            }
        }
    } else {
        follower->mNeighbourAhead = FALSE;
        if (follower->mDistancePerFrame != follower->mMaxDistancePerFrame) {
            follower->mDistancePerFrame =
                follower->mDistancePerFrame + (follower->mMaxDistancePerFrame - follower->mDistancePerFrame) / 16.0f;
        }
    }
}

void MoveFollowers(FollowerGroup *followers) {
    Follower *target = &followers->mFollowers[followers->mFollowerCount];
    int i;

    if (followers->mFollowerCount >= 0x11) {
        OS_Terminate();
    }
    for (i = 0; i < followers->mFollowerCount; i++) {
        Follower *follower = &followers->mFollowers[i];
        const s16 *sinCosAngle;
        const s16 *sinCosTarget;
        float angleOffsetX;
        float angleOffsetZ;
        float targetOffsetX;
        float targetOffsetZ;
        float aimX;
        float aimZ;
        u32 angleToTarget;
        int angleDiff;
        int bestSector;
        u32 targetSector;
        int bestDistance;
        int j;

        sinCosAngle = &FX_SinCosTable_[(follower->mAngle >> 4) * 2];
        angleOffsetX = (follower->mDiameter * sinCosAngle[0] * 2) / 0x1000;
        angleOffsetZ = (follower->mDiameter * -sinCosAngle[1] * 2) / 0x1000;
        sinCosTarget = &FX_SinCosTable_[(follower->mTargetAngle >> 4) * 2];
        targetOffsetX = (follower->mDiameter * sinCosTarget[0] * 3) / 0x1000;
        targetOffsetZ = (follower->mDiameter * -sinCosTarget[1] * 3) / 0x1000;
        aimX = angleOffsetX + follower->mPos.x;
        aimZ = angleOffsetZ + follower->mPos.z;
        aimX = targetOffsetX + aimX;
        aimZ = targetOffsetZ + aimZ;
        angleDiff = AngleDelta(follower->mAngle, (u16) AngleOfVector(aimX - follower->mPos.x, aimZ - follower->mPos.z));
        if (abs(angleDiff) > 0x100) {
            follower->mAngle += angleDiff / 8;
        }
        if (0 != follower->mMaxDistancePerFrame) {
            UpdateFollower(followers, i, follower->mAngle);
        }
        follower->mPrevPos = follower->mPos;
        follower->mPos.x =
            follower->mPos.x + follower->mDistancePerFrame * FX_SinCosTable_[(follower->mAngle >> 4) * 2] / 4096.0f;
        follower->mPos.z =
            follower->mPos.z - follower->mDistancePerFrame * FX_SinCosTable_[(follower->mAngle >> 4) * 2 + 1] / 4096.0f;
        angleToTarget = AngleOfVector(target->mPos.x - follower->mPos.x, target->mPos.z - follower->mPos.z);
        if (follower->mNeighbourAhead == TRUE && 2.0f * follower->mDistancePerFrame < follower->mMaxDistancePerFrame) {
            bestDistance = 0;
            targetSector = angleToTarget >> 13;

            for (j = 0; j < 4; j++) {
                int off = (j & 1) ? -(j / 2 + 1) : (j / 2 + 1);
                int candidate = (targetSector + off) & 7;
                if (follower->mSectorDistances[candidate] > bestDistance) {
                    bestDistance = follower->mSectorDistances[candidate];
                    bestSector = candidate;
                }
            }
            if (bestDistance > follower->mDiameter) {
                angleToTarget = (u16) ((bestSector << 13) + 0x1000);
            }
        }
        angleDiff = AngleDelta(follower->mTargetAngle, angleToTarget);
        if (abs(angleDiff) > 0x100) {
            follower->mTargetAngle = follower->mTargetAngle + angleDiff / 8;
        } else {
            follower->mTargetAngle = angleToTarget;
        }
    }
}

#pragma thumb off
BOOL SelectStageOnTap(int stage, int *outStage) {
    StageRec *rec = &gStages[stage];

    if (gSystemState.mTouchReleased && rec->mVisible == TRUE) {
        if ((int) Length2d(gSystemState.mTouchX - rec->mScreenX, gSystemState.mTouchY - rec->mScreenY) < 0x10) {
            if ((int) Length2d(gSystemState.mTouchX - gGameWork.mStageMapView.mTouchPressX,
                               gSystemState.mTouchY - gGameWork.mStageMapView.mTouchPressY) < 6) {
                *outStage = stage;
                PlayWaveKeepAlive(0x167, 0x64, 0, 0x40, 0xffff, 0);
                return 1;
            }
        }
    }
    return 0;
}
#pragma thumb on

static inline s32 sinIdx(int angle) {
    return FX_SinCosTable_[(angle >> 4) * 2];
}

static inline s32 cosIdx(int angle) {
    return FX_SinCosTable_[(angle >> 4) * 2 + 1];
}

#pragma thumb off

// Per-frame step of stage index. Clamps mDistancePerFrame to -0x20000..0x20000 and, on a touch press, records the
// touch point in mStageMapView.
// While the stage's mEventKey is not 1, or mPanelState is 3, 4, 6, 7 or 8, it then only turns the selected stage by
// the decaying spin mMicGaugeValue, or lets a tap select another stage (panel states 0..2). The touch drag that would
// set the spin here needs panel state 3 or 4 with flags bit 0 clear, which no call reaches in this build: state 10 sets
// bit 0 in panel states 3 to 5, and state 4 keeps panel state 0.
// Otherwise it moves the stage along mMoveAngle, keeps it on the ground, and handles its hits with other stages and
// the map (FindNearestRingSegment).
void UpdateStageMotion(int index, int *selectedStage, int flags) {
    StageRec *rec = &gStages[index];
    int hit = FALSE;
    int i;
    s32 x;
    s32 z;
    s32 ground;
    Vec3 old;
    Vec3 push;
    u32 segmentAngle;
    int ringHit;
    s32 turn;
    s32 otherOffsetX;
    s32 otherOffsetZ;
    u16 angle;
    s32 speed;
    s32 rollAngle;

    if (index < 0 || index >= STAGE_MAX) {
        OS_Terminate();
    }
    rec->mDistancePerFrame = (rec->mDistancePerFrame < 0x20000 ? rec->mDistancePerFrame : 0x20000) < -0x20000
                                 ? -0x20000
                                 : (rec->mDistancePerFrame < 0x20000 ? rec->mDistancePerFrame : 0x20000);
    if (gSystemState.mTouchPressed) {
        gGameWork.mStageMapView.mTouchPressX = gSystemState.mTouchX;
        gGameWork.mStageMapView.mTouchPressY = gSystemState.mTouchY;
    }
    if (rec->mEventKey != 1 || gGameWork.mPanelState == 3 || gGameWork.mPanelState == 4 || gGameWork.mPanelState == 6 ||
        gGameWork.mPanelState == 7 || gGameWork.mPanelState == 8) {
        if (index == *selectedStage) {
            if (!(flags & 1) && (gGameWork.mPanelState == 3 || gGameWork.mPanelState == 4)) {
                if (gSystemState.mTouchPressed) {
                    gGameWork.mPrevTouchX = gSystemState.mTouchX;
                    gGameWork.mPrevTouchY = gSystemState.mTouchY;
                    gGameWork.mMicGaugeValue = 0;
                } else if (gSystemState.mTouchDown) {
                    gGameWork.mMicGaugeValue += (gSystemState.mTouchX - gGameWork.mPrevTouchX) << 7;
                    gGameWork.mPrevTouchX = gSystemState.mTouchX;
                }
            }
            rec->mMoveAngle -= gGameWork.mMicGaugeValue;
            gGameWork.mMicGaugeValue = gGameWork.mMicGaugeValue * 31 / 32;
            return;
        }
        if (gGameWork.mPanelState > 2) {
            return;
        }
        if (SelectStageOnTap(index, selectedStage) != TRUE) {
            return;
        }
        rec->mSignals |= 2;
        return;
    }
    if (!(flags & 1)) {
        if (index == *selectedStage) {
            if (gSystemState.mTouchReleased) {
                int lastPoint = gTouchInput.mTrail.mTouchState.mTrailCount - 1;
                if (lastPoint < 30 && lastPoint > 1) {
                    s32 dx = (gTouchInput.mTrail.mPoints[lastPoint].mX - gTouchInput.mTrail.mPoints[0].mX) / 4;
                    s32 dy = (gTouchInput.mTrail.mPoints[lastPoint].mY - gTouchInput.mTrail.mPoints[0].mY) / 4;
                    int len = Length2d(dx, dy);
                    if (len > 8) {
                        dx = (dx << 3) / len;
                        dy = (dy << 3) / len;
                        Length2d(dx, dy);
                    }
                    dx = (dx << 12) + rec->mDistancePerFrame * sinIdx(rec->mMoveAngle) / 4096;
                    dy = (dy << 12) + rec->mDistancePerFrame * -cosIdx(rec->mMoveAngle) / 4096;
                    rec->mMoveAngle = AngleOfVector(dx, dy);
                    len = Length2d(dx, dy);
                    rec->mDistancePerFrame = len < 0x14000 ? len : 0x14000;
                }
            } else if (gSystemState.mTouchDown) {
                int lastTrailPoint = gTouchInput.mTrail.mTouchState.mTrailCount - 1;
                if (lastTrailPoint > 4) {
                    if ((int) Length2d(gTouchInput.mTrail.mPoints[lastTrailPoint].mX -
                                           (gTouchInput.mTrail.mPoints + lastTrailPoint - 4)->mX,
                                       gTouchInput.mTrail.mPoints[lastTrailPoint].mY -
                                           (gTouchInput.mTrail.mPoints + lastTrailPoint - 4)->mY) < 4) {
                        rec->mDistancePerFrame -= 3276.8;
                    }
                }
            }
        } else {
            SelectStageOnTap(index, selectedStage);
        }
    }
    speed = rec->mDistancePerFrame - 204.8;
    rec->mDistancePerFrame = speed;
    if (speed <= 0) {
        rec->mDistancePerFrame = 0;
        return;
    }
    // Matching: rollAngle is loaded before speed is scaled and stored after the position copy. Adding in one statement
    // (or with +=) gives the load and the multiply other registers.
    rollAngle = rec->mRollAngle;
    speed = speed * 0xc0 >> 12;
    rollAngle = rollAngle + speed;
    old = rec->mPos;
    rec->mRollAngle = rollAngle;
    x = rec->mDistancePerFrame * sinIdx(rec->mMoveAngle) >> 12;
    z = rec->mDistancePerFrame * -cosIdx(rec->mMoveAngle) >> 12;
    rec->mPos.x += x;
    rec->mPos.z += z;
    ground = GetFloorHeightEx(rec->mPos.x, rec->mPos.z, rec->mPos.y + 0xc800, 0, 0, NULL, &push) + 0x32000;
    if (rec->mDistancePerFrame != 0) {
        PlayWaveKeepAlive(0x1c4, MapRangeFromZero(abs(rec->mDistancePerFrame >> 12), 0x20, 0, 0x4b), 1, 0x40, 0xffff,
                          0);
    }
    if (push.y != 0x1000) {
        rec->mPos.x += push.x;
        rec->mPos.z += push.z;
        rec->mRollAngle -= 0x50;
    }
    if (ground >= rec->mPos.y) {
        rec->mPos.y = ground;
        rec->mPosYPerFrame = 0.0f;
    } else {
        rec->mPos.y = rec->mPos.y - rec->mPosYPerFrame;
        if (rec->mPosYPerFrame < 51200.0f) {
            rec->mPosYPerFrame += 5120.0f;
        }
    }
    if (!(flags & 2) && rec->mDistancePerFrame != 0) {
        for (i = 0; i < gGameWork.mStageCount; i++) {
            StageRec *other;
            u32 otherDirection;
            int diff;
            s32 along;
            s32 across;
            s32 *counts = gGameWork.mStageCounts;

            if (i == index) {
                continue;
            }
            other = &gStages[i];
            otherOffsetX = (other->mPos.x - rec->mPos.x) / 512;
            otherOffsetZ = (other->mPos.z - rec->mPos.z) / 512;
            if (LengthSquared2d64(otherOffsetX, otherOffsetZ) >= 0x60e64) {
                continue;
            }
            otherDirection = AngleOfVector(otherOffsetX, otherOffsetZ);
            diff = AngleDelta(rec->mMoveAngle, otherDirection);
            if (abs(diff) >= 0x3000) {
                continue;
            }
            along = rec->mDistancePerFrame * cosIdx(abs(diff)) / 4096;
            x = along * sinIdx((u16) (otherDirection + 0x8000)) / 4096;
            z = along * -cosIdx((u16) (otherDirection + 0x8000)) / 4096;
            across = rec->mDistancePerFrame * sinIdx(abs(diff)) / 4096;
            x += across * sinIdx((u16) (rec->mMoveAngle - diff)) / 4096;
            z += across * -cosIdx((u16) (rec->mMoveAngle - diff)) / 4096;
            if (counts[2] < 3 && gGameWork.mPanelState != 2) {
                other->mMoveAngle = AngleOfVector(-x, -z);
                other->mDistancePerFrame = Length2d(x, z) >> 1;
                if (other->mEventKey != 1) {
                    other->mDistancePerFrame = 0;
                }
            }
            PlayWaveKeepAlive(0x30, 100, 0, 0x40, 0xffff, 0);
            if ((u32) gGameWork.mProgressState >= 99) {
                AddPercent(rec, -4, 0, 0);
                AddPercent(other, -4, 0, 0);
            }
            hit = TRUE;
        }
    }
    if (hit == TRUE) {
        rec->mMoveAngle = AngleOfVector(x, z);
        rec->mDistancePerFrame = Length2d(x, z);
    }
    {
        int mask = 1;
        if (FindNearestRingSegment(&rec->mPos, 400, 200, 0, 0x400, 0)) {
            s32 oz = old.z / 512;
            s32 ox = old.x / 512;
            if (Cross2d(gMapState.mCamera.mNearestSegmentStart.x, gMapState.mCamera.mNearestSegmentStart.z,
                        gMapState.mCamera.mNearestSegmentEnd.x, gMapState.mCamera.mNearestSegmentEnd.z, ox, oz) > 0) {
                if (AngleDistance(
                        AngleOfVector(gMapState.mCamera.mNearestPoint.x - ox, gMapState.mCamera.mNearestPoint.z - oz),
                        rec->mMoveAngle) < 0x4000) {
                    mask |= 0x400;
                }
            }
        }
        ringHit = FindNearestRingSegment(&rec->mPos, 400, 200, 0, mask, 0);
    }
    if (ringHit == 0) {
        return;
    }
    segmentAngle = GetNearestSegmentAngle();
    PlayWaveKeepAlive(0x30, 100, 0, 0x40, 0xffff, 0);
    turn = Cross2d(gMapState.mCamera.mNearestSegmentStart.x, gMapState.mCamera.mNearestSegmentStart.z,
                   gMapState.mCamera.mNearestSegmentEnd.x, gMapState.mCamera.mNearestSegmentEnd.z, old.x / 512,
                   old.z / 512);
    turn = SIGN_OF(turn);
    turn = -(turn * 0x4000);
    if (!(ringHit & 0x10000000)) {
        angle = segmentAngle - turn + AngleDelta(rec->mMoveAngle, (u16) (segmentAngle + turn));
    } else {
        angle = segmentAngle - turn;
    }
    if (gMapState.mCamera.mNearestRingKey & 0x10) {
        s32 nearestX = gMapState.mCamera.mNearestPoint.x;
        s32 nearestZ = gMapState.mCamera.mNearestPoint.z;
        int j;
        u32 best;
        int near;

        gGameWork.mFixedTargetTimer = 600;
        best = -1;
        for (j = 0; j < gGameWork.mCountedObjectCount; j++) {
            u32 dist =
                abs(gGameWork.mCountedObjects[j].mPosX - nearestX) + abs(gGameWork.mCountedObjects[j].mPosZ - nearestZ);
            if (dist < best) {
                best = dist;
                near = j;
            }
        }
        gGameWork.mFixedTargetX = gGameWork.mCountedObjects[near].mPosX;
        gGameWork.mFixedTargetZ = gGameWork.mCountedObjects[near].mPosZ;
        gGameWork.mFixedTargetObjectIndex = near;
        gGameWork.mFixedTargetRing = gMapState.mCamera.mNearestRing;
    }
    if (gMapState.mCamera.mNearestRingKey & 2) {
        void *key = GetFirstLinkedRing(gMapState.mCamera.mNearestRing);
        int count = gGameWork.mCountedObjectCount;
        s32 damage;

        for (i = 0; i < count; i++) {
            CountedMapObject *linkedObject = &gGameWork.mCountedObjects[i];
            if (linkedObject->mKind == 0x2d && linkedObject->mFirstLinkedRing == key) {
                break;
            }
        }
        if (i == count) {
            int j;
            u32 best = -1;
            int near;
            for (j = 0; j < gGameWork.mCountedObjectCount; j++) {
                CountedMapObject *candidate = &gGameWork.mCountedObjects[j];
                s32 dx = candidate->mPosX - rec->mPos.x / 512;
                s32 dz = candidate->mPosZ - rec->mPos.z / 512;
                u32 dist = abs(dx) + abs(dz);
                if (dist < best) {
                    best = dist;
                    near = j;
                }
            }
            gGameWork.mCountedObjects[near].mFirstLinkedRing = key;
            i = near;
        }
        damage = abs(rec->mDistancePerFrame * cosIdx((u16) AngleDistance(angle, rec->mMoveAngle)) / 4096 >> 12);
        gGameWork.mCountedObjects[i].mRemaining -= damage;
        if (gGameWork.mCountedObjects[i].mRemaining < 0) {
            SetLinkedRingKeys(gMapState.mCamera.mNearestRing, 0, 0);
            gGameWork.mCountedObjects[i].mModel.mSignals |= 2;
            PlayWaveKeepAlive(0xda, 100, 0, 0x40, 0xffff, 0);
        } else {
            gGameWork.mCountedObjects[i].mModel.mSignals |= 1;
        }
    }
    rec->mDistancePerFrame -= rec->mDistancePerFrame / 2 < 1 ? 1 : rec->mDistancePerFrame / 2;
    rec->mPos = old;
    rec->mMoveAngle = angle;
    gGameWork.mSelectedStageModel.mModel.mSignals |= 1;
}
#pragma thumb on

static const u16 sMapMarkerFileIds[24] = {
    2528, 2628, 2739, 2827, 2935, 3061, 608,  3216, 708,  792,  909,  1048,
    1188, 1288, 1397, 1481, 1596, 1732, 1866, 1966, 2075, 2161, 2269, 2395,
};

// Matching: the three tables are defined in this order (sMapMarkerFileIds, sMapFileIds, sMapIndices) so the compiler's
// size sort lays them out as in the original, with the bss objects above declared first.
static const u16 sMapFileIds[24] = {
    2527, 2627, 2738, 2826, 2934, 3060, 607,  3215, 707,  791,  908,  1047,
    1187, 1287, 1396, 1480, 1595, 1731, 1865, 1965, 2074, 2160, 2268, 2394,
};

static const u16 sMapIndices[4][6] = {
    {0, 1, 2, 3, 4, 5},
    {6, 7, 8, 9, 10, 11},
    {12, 13, 14, 15, 16, 17},
    {18, 19, 20, 21, 22, 23},
};

// Value of the mode's table at the row and column; column 2 is the time in seconds, column 3 the score threshold.
int GetMapObjectModeTableValue(int row, int column) {
    return GetFileValue(0xd61, column + row * 2);
}

// Loads the map and the stage of the mode, sets up its map objects, time and score, and starts the slide.
void SetupMapObjectMode(void) {
    int stage;
    SelectedStageModel *modeState;
    StageRec *rec;
    u8 resumed;
    int row;

    stage = gGameWork.mSelectedStageIndex;
    modeState = &gGameWork.mSelectedStageModel;
    resumed = stage != -1;
    gGameWork.mSelectedStageIndex = stage == -1 ? 0 : stage;
    {
        BOOL ok = FALSE;
        if (gGameWork.mSelectedStageIndex >= 0 && gGameWork.mSelectedStageIndex < STAGE_MAX) {
            ok = TRUE;
        }
        if (ok == FALSE) {
            OS_Terminate();
        }
    }
    rec = &gStages[gGameWork.mSelectedStageIndex];
    if (resumed == 1) {
        if (rec->mInfo.mGrade > STAGE_GRADE_MAX) {
            OS_Terminate();
        }
        if (rec->mInfo.mKind >= 6) {
            OS_Terminate();
        }
        row = (rec->mInfo.mGrade - 1) / 3;
        if (row > 4) {
            OS_Terminate();
        }
        gGameWork.mMapIndex = sMapIndices[row][rec->mInfo.mKind];
        if (gGameWork.mMapIndex >= 24) {
            OS_Terminate();
        }
    }
    ResetVramBanks();
    ReleaseTextureLayers();
    LoadImage(rec->mInfo.mStageId + 0xdb3, 2);
    SetupTextureLayer(0x10cb, 0x10ca, 0x10cc, 0, 1);
    SetupTextureLayer(0x10cb, 0x10ca, 0x10cc, 0, 2);
    SetLcdSwap(0);
    InitGxPool(0x1c7, 0x1c6, 0x180, 0x10);
    SetupMap(sMapFileIds[gGameWork.mMapIndex], 0, sMapMarkerFileIds[gGameWork.mMapIndex], 0, 0, 0);
    gMapState.mCamera.mActionCallback = StageCameraActionNop;
    gMapState.mCamera.mView.mDrawLimit = 0x640;
    gMapState.mCamera.mView.mViewDistance = 0x186a000;
    RequestTrack(3, 0x4c);
    MI_CpuFill8(&rec->mDraw, 0, sizeof(rec->mDraw));
    GetMapEntryPosById(0, &rec->mPos);
    rec->mDraw.mDrawMode = 2;
    rec->mDraw.mScale = 2 << 19;
    rec->mDistancePerFrame = 0;
    rec->mCameraAngle = 0;
    InitModel(rec, 0, 0, 0, gStageSphereModelScripts[rec->mInfo.mStageId]);
    rec->mLookAtPos = rec->mPos;
    InitModel(&gGameWork.mSelectedStageModel, 0, 0, 0, gStageCameraModelScripts[5]);
    gGameWork.mSelectedStageModel.mDraw = rec->mDraw;
    gGameWork.mSelectedStageModel.mDraw.mTexAnimMask = -1;
    gGameWork.mSelectedStageModel.mDraw.mSrtAnimMask = -1;
    gGameWork.mSelectedStageModel.mDraw.mMatAnimMask = -1;
    gGameWork.mSelectedStageModel.mDraw.mThirdAngle = 0;
    gGameWork.mSelectedStageModel.mDraw.mSecondAngle = gGameWork.mSelectedStageModel.mDraw.mThirdAngle;
    gMapState.mCamera.mEaseShift = 4;
    GetMapEntryPosById(0, &gMapState.mCamera.mLookAt);
    gMapState.mCamera.mPos = gMapState.mCamera.mLookAt;
    gMapState.mCamera.mPos.y += 0x6d6000;
    ClearPanelState();
    SetupMapObjects();
    modeState->mEndTimer = GetMapObjectModeTableValue(rec->mInfo.mGrade - 1, 2) * 60000 / 1000;
    modeState->mScore = 0;
    StartModeSlide(TRUE, FALSE);
}

// Per-frame step of the mode: draws the stage and the map objects, then moves the stage until the slide ends.
void UpdateMapObjectMode(void) {
    int stage = gGameWork.mSelectedStageIndex;
    SelectedStageModel *modeState = &gGameWork.mSelectedStageModel;
    StageRec *rec = &gStages[stage];
    Vec3 pos;
    u8 slideState;
    int busy;

    if (stage >= STAGE_MAX) {
        OS_Terminate();
    }
    DrawModeScoreAndTime(gGameWork.mSelectedStageIndex, modeState->mScore, gModeSelectState.mScoreThreshold,
                         modeState->mEndTimer, 2);
    SetStageCameraFar(stage);
    rec->mLookAtPos = rec->mPos;
    DrawModelFileBelowPos(&rec->mPos, 0x70800, 0x800);
    UpdateAndDrawModel(rec, &rec->mPos, 0);
    PlayObjectSe(rec);
    ProjectToScreen(&rec->mPos, &rec->mScreenX);
    UpdateModelScript(&gGameWork.mSelectedStageModel.mModel);
    if (gGameWork.mSelectedStageModel.mModel.mEventKey != 1) {
        gGameWork.mSelectedStageModel.mDraw.mPos = rec->mPos;
        DrawModelFileEx(gGameWork.mSelectedStageModel.mModel.mId, &gGameWork.mSelectedStageModel.mDraw,
                        &gGameWork.mSelectedStageModel, 0);
    } else {
        ClearAnimTracks();
    }
    pos.x = gMapState.mCamera.mLookAt.x;
    pos.z = gMapState.mCamera.mLookAt.z;
    pos.y = -0x19000;
    DrawModelFileAtPos(gGameWork.mMapIndex + 0xfbe, &pos, (gSystemState.mElapsedFrames >> 1) % 100, 0, 0x3000, 0);
    DrawMap(gMapState.mCamera.mLookAt.x, gMapState.mCamera.mLookAt.z);
    UpdateFollowers(stage);
    DrawCountedMapObjects();
    ApplyAndDrawContactMapObjects(stage);
    DrawMapObjectsAndAddTimeOrScore(stage);
    slideState = GetModeSlideState();
    if (slideState != MODE_SLIDE_STATE_NONE) {
        busy = UpdateModeSlide(1);
        if (slideState == MODE_SLIDE_STATE_END && busy == 0) {
            StartResultScreen(GetScoreThresholdMet(), modeState->mScore);
        }
        return;
    }
    UpdateStageMotion(stage, &gGameWork.mSelectedStageIndex, 2);
    UpdateMapObjectModeTimer(stage);
}

void LeaveMapObjectMode(void) {
    ResetScreenObjAndAnimSlots();
    RemoveCachedFile(sMapFileIds[gGameWork.mMapIndex]);
    ResetVramBanks();
}

int GetMapObjectModeScoreThreshold(u8 tableRow) {
    return GetMapObjectModeTableValue(tableRow, 3);
}

// Counts the mode's time down and starts the closing slide when it runs out or no score object is left.
void UpdateMapObjectModeTimer(int stage) {
    SelectedStageModel *modeState = &gGameWork.mSelectedStageModel;
    StageRec *rec = &gStages[stage];

    if (stage < 0 || stage >= STAGE_MAX) {
        OS_Terminate();
    }
    modeState->mEndTimer--;
    ModeSelectScoreNop(modeState->mScore);
    if (modeState->mEndTimer <= 0 || gGameWork.mScoreObjectRemaining == 0) {
        StartModeSlide(FALSE, modeState->mScore >= GetMapObjectModeTableValue(rec->mInfo.mGrade - 1, 3));
    }
}

void AddStageAmountObjSlots(StageRec *rec, int kind, int amount) {
    char text[32];
    ObjSlot *slot;

    if (kind == 0xf49) {
        FormatSignedSeconds(amount, text);
    } else if (amount > 0) {
        sprintf(text, "+%d", amount < 0 ? -amount : amount);
    } else {
        sprintf(text, "-%d", amount < 0 ? -amount : amount);
    }
    slot = FindObjSlot(AddSpriteObjSlot(kind, 0, 30, 0, -15, 0, -256, 110, 1, 0));
    slot->mPos = rec->mPos;
    slot->mUsePos = TRUE;
    slot = FindObjSlot(AddTextObjSlot(text, 2, gFont02f6, 30, 0, 0, 0, -256, 100, 1, 0));
    slot->mPos = rec->mPos;
    slot->mUsePos = TRUE;
}

// What meeting a map object of type `kind` gives the mode:
//   - types 0xf (mTimeHundredsSubtracted * 100 of the object `index`), 0x14 and 5 (100 each) take time off mEndTimer
//   and signal
//     gGameWork.mSelectedStageModel's model (bit 2 for 0x14, else bit 0);
//   - type 0x1e adds mAmountAndIsTime[0] * 300 time or, for a score object ([1] 0), [0] * 100 score, and
//     counts down mScoreObjectRemaining.
// The amount is shown at the stage (AddStageAmountObjSlots).
void AddMapObjectTimeOrScore(StageRec *rec, int kind, int index) {
    SelectedStageModel *modeState = &gGameWork.mSelectedStageModel;
    int time, score;
    time = score = 0;

    switch ((u32) kind) {
        case 0xf:
            if (index < 0 || index >= gGameWork.mContactObjectCount) {
                OS_Terminate();
            }
            time = -gGameWork.mContactObjects[index].mTimeHundredsSubtracted * 100;
            gGameWork.mSelectedStageModel.mModel.mSignals |= 1;
            break;
        case 0x14:
            time = -100;
            gGameWork.mSelectedStageModel.mModel.mSignals |= 4;
            break;
        case 5:
            time = -100;
            gGameWork.mSelectedStageModel.mModel.mSignals |= 1;
            break;
        case 0x1e:
            if (index < 0 || index >= gGameWork.mTimeOrScoreObjectCount) {
                OS_Terminate();
            }
            if (gGameWork.mTimeOrScoreObjects[index].mAmountAndIsTime[1] == 0) {
                gGameWork.mScoreObjectRemaining--;
                score = gGameWork.mTimeOrScoreObjects[index].mAmountAndIsTime[0] * 100;
            } else {
                time = gGameWork.mTimeOrScoreObjects[index].mAmountAndIsTime[0] * 300;
            }
            break;
    }
    if (time != 0 || score != 0) {
        ProjectToScreen(&rec->mPos, &rec->mScreenX);
    }
    if (time != 0) {
        modeState->mEndTimer += time;
        AddStageAmountObjSlots(rec, 0xf49, time);
    } else if (score != 0) {
        if (score <= 0) {
            OS_Terminate();
        }
        AddCappedAt999Shifted(&modeState->mScore, score, 0);
        AddStageAmountObjSlots(rec, 0xf48, score);
    }
}

// Places every stage on the map with the camera, the percent objects, the panel and the move object.
void SetupStageMap(void) {
    StageMapView *panel = &gGameWork.mStageMapView;
    DrawParams params;
    Vec3 offset;
    int i;
    StageRec *rec;
    int dx;
    int dz;

    ResetVramBanks();
    MI_CpuFill8(&params, 0, sizeof(params));
    ReleaseTextureLayers();
    SetupTextureLayer(0x10cb, 0x10ca, 0x10cc, 0, 1);
    SetupTextureLayer(0x10cb, 0x10ca, 0x10cc, 2, 2);
    SetLcdSwap(0);
    InitGxPool(0x1c7, 0x1c6, 0x180, 0x10);
    SetupMap(0x1db, 0, 0x1dc, 0, 0, 0);
    gMapState.mCamera.mActionCallback = StageCameraActionNop;
    gMapState.mCamera.mView.mDrawLimit = 0x640;
    RequestTrackDelayed(6, 0x4c, 3);
    gMapState.mCamera.mView.mViewDistance = 0x186a000;
    GetMapEntryPosById(0, &offset);
    StartFieldOfViewBlend(0x18);
    gMapState.mCamera.mEaseShift = 0;
    if (gGameWork.mKeepCameraOnSetup == FALSE) {
        GetMapEntryPosById(0, &gMapState.mCamera.mLookAtGoal);
        GetMapEntryPosById(0, &gGameWork.mStageMapView.mLookAt);
        gMapState.mCamera.mPosGoal = gMapState.mCamera.mLookAtGoal;
        gMapState.mCamera.mPosGoal.y += 0xcb2000;
        gMapState.mCamera.mPosGoal.z += 0x32000;
        gGameWork.mStageMapView.mCameraEaseDivisor = 0x80;
    } else {
        gGameWork.mKeepCameraOnSetup = FALSE;
    }
    params.mDrawMode = 2;
    params.mScale = 2 << 19;
    for (i = 0; i < gGameWork.mStageCount; i++) {
        rec = &gStages[i];
        InitModel(rec, 0, 0, 0, gStageSphereModelScripts[rec->mInfo.mStageId]);
        rec->mDraw = params;
        rec->mMoveAngle = NextRandom();
        rec->mDistancePerFrame = 0;
        rec->mCameraAngle = 0;
        if (rec->mNoStoredOffset == -1) {
            GetMapEntryPosById(0, &rec->mPos);
            rec->mDistancePerFrame = 0x6000;
        } else {
            rec->mPos.x = offset.x + rec->mStoredOffsetX;
            rec->mPos.z = offset.z + rec->mStoredOffsetZ;
        }
        rec->mPos.y = offset.y + 0x32000;
        rec->mPos.y = GetFloorHeightEx(rec->mPos.x, rec->mPos.z, rec->mPos.y + 0xc800, 0, 0, 0, 0) + 0x32000;
        rec->mLookAtPos = rec->mPos;
    }
    if (gGameWork.mSelectedStageIndex == -1) {
        gGameWork.mPanelState = 0;
    } else {
        gGameWork.mPanelState = 1;
        {
            BOOL ok = FALSE;
            if (gGameWork.mSelectedStageIndex >= 0 && gGameWork.mSelectedStageIndex < STAGE_MAX) {
                ok = TRUE;
            }
            if (ok == FALSE) {
                OS_Terminate();
            }
        }
        rec = &gStages[gGameWork.mSelectedStageIndex];
        dx = rec->mPos.x - gMapState.mCamera.mLookAtGoal.x;
        dz = rec->mPos.z - gMapState.mCamera.mLookAtGoal.z;
        gMapState.mCamera.mLookAtGoal.x += dx;
        gMapState.mCamera.mLookAtGoal.z += dz;
        gMapState.mCamera.mPosGoal.x += dx;
        gMapState.mCamera.mPosGoal.z += dz;
    }
    FillEmptySlots();
    ClearPercentObjects();
    AddRandomPercentObject();
    panel->mPanelButtonOffsetX = 0x28;
    gGameWork.mPrevSelectedStageIndex = -1;
    gGameWork.mButtonsEnabled = TRUE;
    InitModel(&gGameWork.mMapEntry0Model, 0, 0, 2, gStageCameraModelScripts[3]);
    gGameWork.mGaugeModelFrameIndex = -1;
    LoadStageOrTextImage(gGameWork.mSelectedStageIndex, 2);
    gGameWork.mImageLoadRequested = FALSE;
    InitModel(&gGameWork.mSelectedStageModel, 0, 0, 0, gStageCameraModelScripts[5]);
    SetDrawParams(&gGameWork.mSelectedStageModel.mDraw, 0, 0, 0, 6 << 18, 0, 2, 0, 0x100);
    if (gGameWork.mSelectionSignalPending == TRUE) {
        gGameWork.mSelectionSignalPending = FALSE;
        gGameWork.mMapEntry0Model.mSignals |= 1;
        if (gGameWork.mSelectedStageIndex != -1) {
            gGameWork.mSelectedStageModel.mModel.mSignals |= 4;
        }
    }
    if (gGameWork.mSaveRequested == TRUE) {
        RunSaveScreen(0);
        gGameWork.mSaveRequested = FALSE;
    }
    StopMoveObj(&gGameWork.mMoveObj);
}

int CompareKeysDescending(const u16 *left, const u16 *right) {
    return *right - *left;
}

typedef struct SortEntry {
    u16 mKey;
    u16 mStage;
} SortEntry;

// Per-frame step of the stage map: draws the stages in speed order and steps their motion, the camera and the panel.
void UpdateStageMap(void) {
    s32 *counts = gGameWork.mStageCounts;
    DrawParams view;
    SortEntry order[64];
    DrawParams params;
    Vec3 camPos;
    Vec3 marker;
    s32 dist;
    StageMapView *panel = &gGameWork.mStageMapView;
    int flags;
    int i;
    int j;
    StageRec *rec;

    UpdateStageInput();
    memset(order, 0, gGameWork.mStageCount * 2);
    memset(counts, 0, 0xc);
    for (i = 0; i < gGameWork.mStageCount; i++) {
        StageRec *rec = &gStages[i];
        if (i == gGameWork.mSelectedStageIndex) {
            order[i].mKey = 0xffff;
        } else if (rec->mEventKey != 1) {
            order[i].mKey = 0xfffe;
        } else if (rec->mDistancePerFrame > 0x1000) {
            order[i].mKey = (rec->mDistancePerFrame >> 12) + 1;
        }
        order[i].mStage = i;
        if (rec->mSpriteShown == TRUE) {
            counts[0]++;
        }
        if (rec->mDistancePerFrame != 0) {
            counts[2]++;
        }
        if (rec->mDistancePerFrame != 0 || rec->mEventKey != 1) {
            counts[1]++;
        }
    }
    qsort(order, gGameWork.mStageCount, 4, (int (*)(const void *, const void *)) CompareKeysDescending);
    GetMapEntryPosById(0, &camPos);
    UpdateStageCamera(gGameWork.mSelectedStageIndex);
    UpdateRandomStage();
    for (j = 0; j < gGameWork.mStageCount; j++) {
        int stageIndex = order[j].mStage;
        int frontCount;
        rec = &gStages[stageIndex];
        params = rec->mDraw;
        rec->mLookAtPos = params.mPos;
        rec->mVisible = IsBoxInView(&rec->mPos, 0x64000, 0x64000, 0x64000);
        if (rec->mVisible == TRUE || stageIndex == gGameWork.mSelectedStageIndex) {
            ProjectToScreen(&rec->mPos, &rec->mScreenX);
            frontCount = (gGameWork.mPanelState == 0 || gGameWork.mPanelState == 1) ? 2 : 1;
            if (order[j].mKey != 0 && j < frontCount) {
                rec->mModelId = rec->mInfo.mStageId * 6 + 0xfd8;
            } else {
                rec->mModelId = rec->mInfo.mStageId * 6 + 0xfdb;
            }
            if (rec->mEventKey != 1 || rec->mSignals != 0 || stageIndex == gGameWork.mSelectedStageIndex) {
                if (rec->mEventKey != 1 && gGameWork.mAmountAnimId != 0 &&
                    stageIndex == gGameWork.mSelectedStageIndex) {
                    SplitAnimFrameAndAdvance(gGameWork.mAmountAnimId, &gGameWork.mAmountAnimFrame, 2, 1,
                                             &gGameWork.mAmountAnimWhole, &gGameWork.mAmountAnimNext,
                                             &gGameWork.mAmountAnimRest, 1);
                    ReadAnimFileNode(gGameWork.mAmountAnimId, gGameWork.mAmountAnimRot, &gGameWork.mAmountAnimPos,
                                     &gGameWork.mAmountAnimVec, gGameWork.mAmountAnimWhole, gGameWork.mAmountAnimWhole,
                                     gGameWork.mAmountAnimRest, 0);
                    params.mSecondAngle += gGameWork.mAmountAnimRot[0];
                    params.mAngle += gGameWork.mAmountAnimRot[1];
                    params.mThirdAngle += gGameWork.mAmountAnimRot[2];
                    params.mPos.x += gGameWork.mAmountAnimPos.x * gGameWork.mAmountAnimVec.x;
                    params.mPos.y += gGameWork.mAmountAnimPos.y * gGameWork.mAmountAnimVec.y;
                    params.mPos.z += gGameWork.mAmountAnimPos.z * gGameWork.mAmountAnimVec.z;
                    rec->mLookAtPos = params.mPos;
                }
                if (gGameWork.mGaugeModelFrameIndex != -1 && stageIndex == gGameWork.mSelectedStageIndex) {
                    SetModelFrameIndex((Model *) rec, gGameWork.mGaugeModelFrameIndex);
                }
                UpdateAndDrawModel(rec, &params, 0x10);
                PlayObjectSe(rec);
            } else {
                DrawModelFileEx(rec->mModelId, &params, rec, 0x10);
            }
            if (stageIndex == gGameWork.mSelectedStageIndex) {
                UpdateModelScript(&gGameWork.mSelectedStageModel.mModel);
                if (gGameWork.mSelectedStageModel.mModel.mEventKey != 1) {
                    gGameWork.mSelectedStageModel.mDraw.mPos = rec->mPos;
                    DrawModelFileEx(gGameWork.mSelectedStageModel.mModel.mId, &gGameWork.mSelectedStageModel.mDraw.mPos,
                                    &gGameWork.mSelectedStageModel.mModel, 0);
                } else {
                    ClearAnimTracks();
                }
                marker = params.mPos;
                marker.y -= 0x19000;
                DrawModelFileBelowPos(&params.mPos, 0x70800, 0x800);
            }
            if (gGameWork.mPanelState <= 1) {
                if (stageIndex == gGameWork.mSelectedStageIndex) {
                    DrawModelFileAtPos(0x10c8, &marker, 0, gSystemState.mElapsedFrames << 10, 0x100000, 0);
                    StartPercentObjectMove(rec);
                }
                if (rec->mInSlot == TRUE && (u32) gGameWork.mProgressState >= 0x11) {
                    DrawStageSprite(rec, 0, 0x76, 0, 0x15, 0xc8);
                }
                DrawStageSprite(rec, 1, 0x77, 0xc, 0x11, 0xc8);
            } else if (gGameWork.mPanelState == 2 || gGameWork.mPanelState == 5) {
                if (stageIndex == gGameWork.mSelectedStageIndex && gGameWork.mGaugeStopped == FALSE) {
                    StartPercentObjectMove(rec);
                    if (rec->mInSlot == TRUE && (u32) gGameWork.mProgressState >= 0x11) {
                        DrawStageSprite(rec, 0, 0x76, 0, 0x15, 0xc8);
                    }
                    DrawStageSprite(rec, 1, rec->mInfo.mStageSprite + 0x42, 0xc, 0x11, 0xc8);
                }
            }
        }
        flags = 4;
        if (gGameWork.mButtonsEnabled == TRUE || (u8) (gGameWork.mPanelState + 253) <= 2) {
            flags |= 1;
        }
        UpdateStageMotion(stageIndex, &gGameWork.mSelectedStageIndex, flags);
    }
    UpdateStageMoveObj();
    GetMapEntryPosById(0, &view.mPos);
    SetDrawParams(&view, view.mPos.x, view.mPos.y, view.mPos.z, 0x1000, 0, 0, 0, 0x100);
    UpdateAndDrawModel(&gGameWork.mMapEntry0Model, &view, 0);
    DrawPercentObjects();
    DrawMap(gMapState.mCamera.mLookAt.x, gMapState.mCamera.mLookAt.z);
    if (gGameWork.mPrevSelectedStageIndex != gGameWork.mSelectedStageIndex) {
        if (gGameWork.mSelectedStageIndex == -1) {
            gGameWork.mPanelState = 0;
        } else if (gGameWork.mPrevSelectedStageIndex == -1) {
            gGameWork.mPanelState = 1;
        }
        gGameWork.mImageLoadRequested = TRUE;
        gGameWork.mPanelLevel = 0;
        gGameWork.mPrevSelectedStageIndex = gGameWork.mSelectedStageIndex;
        panel->mPanelButtonOffsetX = 0x28;
        StopStageMoveObjAndClearObjSlots();
    }
    UpdateTextAndStageInfo();
    if (gGameWork.mImageLoadRequested == TRUE) {
        LoadStageOrTextImage(gGameWork.mSelectedStageIndex, 2);
        gGameWork.mImageLoadRequested = FALSE;
    }
    if (gGameWork.mPanelState == 0 && gGameWork.mButtonsEnabled == FALSE) {
        if (gSystemState.mTouchPressed) {
            gGameWork.mStageMapView.mCameraEaseDivisor = 4;
            gGameWork.mStageMapView.mTouchPressX = gSystemState.mTouchX;
            gGameWork.mStageMapView.mTouchPressY = gSystemState.mTouchY;
            gGameWork.mStageMapView.mDragStartPos = gGameWork.mStageMapView.mLookAt;
        }
        if (gSystemState.mTouchDown) {
            gGameWork.mStageMapView.mLookAt.x =
                gGameWork.mStageMapView.mDragStartPos.x +
                (gGameWork.mStageMapView.mTouchPressX - gSystemState.mTouchX) * (0xe << 10);
            gGameWork.mStageMapView.mLookAt.z =
                gGameWork.mStageMapView.mDragStartPos.z +
                (gGameWork.mStageMapView.mTouchPressY - gSystemState.mTouchY) * (0xe << 10);
            dist = Length2d((gGameWork.mStageMapView.mLookAt.x - camPos.x) / 512,
                            (gGameWork.mStageMapView.mLookAt.z - camPos.z) / 512);
            if (dist > 0x3200) {
                s32 scale = (0x3200 << 9) / dist;
                s32 dx = (gGameWork.mStageMapView.mLookAt.x - camPos.x) / 512;
                s32 dz = (gGameWork.mStageMapView.mLookAt.z - camPos.z) / 512;
                dx *= scale;
                dz *= scale;
                gGameWork.mStageMapView.mLookAt.x = camPos.x + dx;
                gGameWork.mStageMapView.mLookAt.z = camPos.z + dz;
            }
        }
    }
    UpdatePanel(gGameWork.mSelectedStageIndex);
    gMapState.mCamera.mEaseShift = 4;
}

void UpdateStageInput(void) {
    u16 keys = gSystemState.mKeysPressed;

    if (keys & 0x10) {
        if (gGameWork.mPanelState <= 1) {
            int next;
            if (gGameWork.mSelectedStageIndex < gGameWork.mStageCount - 1) {
                next = gGameWork.mSelectedStageIndex + 1;
            } else {
                next = 0;
            }
            gGameWork.mSelectedStageIndex = next;
        }
    }
    if (keys & 0x20) {
        if (gGameWork.mPanelState <= 1) {
            int prev;
            if (gGameWork.mSelectedStageIndex > 0) {
                prev = gGameWork.mSelectedStageIndex - 1;
            } else {
                prev = gGameWork.mStageCount - 1;
            }
            gGameWork.mSelectedStageIndex = prev;
        }
    }
    if (gGameWork.mPanelState == 0 || gGameWork.mPanelState == 1 || gGameWork.mPanelState == 2 ||
        (u8) (gGameWork.mPanelState + 250) <= 2) {
        if (gSystemState.mTouchPressed == TRUE) {
            if (!TestButton(TOUCH_PRESSED, 0x5a) && !TestButton(TOUCH_PRESSED, 0xa) &&
                !TestButton(TOUCH_PRESSED, 0xb) && !TestButton(TOUCH_PRESSED, 0xc) && !TestButton(TOUCH_PRESSED, 0xd) &&
                !TestButton(TOUCH_PRESSED, 0xe) && !TestButton(TOUCH_PRESSED, 0xf) &&
                !TestButton(TOUCH_PRESSED, 0x10) && !TestButton(TOUCH_PRESSED, 0x11) &&
                !TestButton(TOUCH_PRESSED, 0x21) && !TestButton(TOUCH_PRESSED, 0x111) &&
                !TestButton(TOUCH_PRESSED, 0x112)) {
                gGameWork.mButtonsEnabled = FALSE;
            }
        }
        if (!gSystemState.mTouchDown && !gSystemState.mTouchReleased) {
            gGameWork.mButtonsEnabled = TRUE;
        }
    } else {
        gGameWork.mButtonsEnabled = TRUE;
    }
}

void LeaveStageMap(void) {
    GetNextState();
    StoreStageOffsets();
    ResetScreenObjAndAnimSlots();
    ResetVramBanks();
}

void StoreStageOffsets(void) {
    if (GetState() == GAME_STATE_STAGE_MAP) {
        Vec3 pos;
        StageRec *rec;
        int i;

        GetMapEntryPosById(0, &pos);
        for (i = 0; i < gGameWork.mStageCount; i++) {
            rec = &gStages[i];
            rec->mStoredOffsetX = rec->mPos.x - pos.x;
            rec->mNoStoredOffset = 0;
            rec->mStoredOffsetZ = rec->mPos.z - pos.z;
        }
    }
}

// Stores in mPolygonGroupIndex the first polygon group of 10..15 that holds the stage's position (IsPosInMapPoly),
// minus 10, or 99 when none does.
void FindStagePolygonGroup(int stage) {
    StageRec *rec = &gStages[stage];
    int i;

    if (stage < 0 || stage >= STAGE_MAX) {
        OS_Terminate();
    }
    for (i = 10; i < 16; i++) {
        if (IsPosInMapPoly(i, 0, &rec->mPos) == 1) {
            if (rec->mPolygonGroupIndex != i - 10) {
                rec->mPolygonGroupIndex = i - 10;
            }
            break;
        }
    }
    if (i == 16) {
        rec->mPolygonGroupIndex = 99;
    }
}

// Called every frame of state 10; does nothing while mPanelState > 2. Picks a random stage. Unless that stage is the
// selected one, moving or out of view, or the panel is in state 2, it may start a random turn or move or change its
// mSpriteShown. About one call in 0x40 / mStageCount + 8 then updates that stage's polygon group. It adds 2 percent if
// the group equals mInfo.mKind, or -2 when it is another group and mProgressState is 99 or more. While
// mPercentObjectCount < 4, one call in 512 also runs AddRandomPercentObject.
void UpdateRandomStage(void) {
    s32 *counts = gGameWork.mStageCounts;
    int result = 0;
    int stageIndex;
    StageRec *rec;
    int interval;

    if (gGameWork.mPanelState > 2) {
        return;
    }
    stageIndex = RandomRange(0, gGameWork.mStageCount - 1);
    if (!((stageIndex >= 0) & (stageIndex < gGameWork.mStageCount))) {
        OS_Terminate();
    }
    rec = &gStages[stageIndex];
    if (gGameWork.mPercentObjectCount < 4 && !(NextRandom() & 0x1ff)) {
        AddRandomPercentObject();
    }
    if (stageIndex != gGameWork.mSelectedStageIndex && rec->mDistancePerFrame == 0 && rec->mVisible != 0 &&
        gGameWork.mPanelState != 2) {
        switch ((u8) NextRandom()) {
            case 0:
                if (counts[1] == 0) {
                    rec->mMoveAngle = NextRandom();
                    rec->mSignals |= 4;
                }
                break;
            case 1:
                if (counts[1] == 0) {
                    rec->mMoveAngle = NextRandom();
                    rec->mDistancePerFrame = 0x4000;
                }
                break;
            case 2:
                if (rec->mInfo.mStageSprite >= 4) {
                    OS_Terminate();
                }
                if (rec->mInfo.mPercent < STAGE_PERCENT_MAX) {
                    rec->mSpriteShown = counts[0] < 3 ? TRUE : rec->mSpriteShown;
                } else {
                    rec->mSpriteShown = FALSE;
                }
                break;
        }
    }
    interval = 0x40 / gGameWork.mStageCount + 8;
    if (NextRandom() % interval != 0) {
        return;
    }
    FindStagePolygonGroup(stageIndex);
    if (rec->mPolygonGroupIndex == rec->mInfo.mKind) {
        result = 2;
    } else if (rec->mPolygonGroupIndex != 99 && (u32) gGameWork.mProgressState >= 0x63) {
        result = -2;
    }
    if (stageIndex == gGameWork.mSelectedStageIndex) {
        if (result == 2) {
            gGameWork.mSelectedStageModel.mModel.mSignals |= 1;
        } else if (result == -2) {
            gGameWork.mSelectedStageModel.mModel.mSignals |= 4;
        }
    }
    AddPercent(rec, result, 0, stageIndex == gGameWork.mSelectedStageIndex ? 1 : 0);
}

void ClearPercentObjects(void) {
    int i;

    gGameWork.mPercentObjectCount = 0;
    for (i = 0; i < 8; i++) {
        gGameWork.mPercentObjects[i].mKind = 0;
    }
}

int AddPercentObject(int kind) {
    int i;

    if (kind == 0) {
        OS_Terminate();
    }
    for (i = 0; i < 8; i++) {
        if (gGameWork.mPercentObjects[i].mKind == 0) {
            PercentObject *entry = &gGameWork.mPercentObjects[i];
            entry->mKind = kind;
            if (entry->mKind == 1) {
                InitModel(&entry->mModel, 0, 0, 2, gStageCameraModelScripts[4]);
            }
            gGameWork.mPercentObjectCount++;
            return i;
        }
    }
    return -1;
}

void RemovePercentObject(u32 index) {
    if (index >= 8) {
        OS_Terminate();
    }
    if (gGameWork.mPercentObjects[index].mKind == 0) {
        OS_Terminate();
    }
    gGameWork.mPercentObjects[index].mKind = 0;
    gGameWork.mPercentObjectCount--;
}

void DrawPercentObjects(void) {
    DrawParams params;
    PercentObject *entries = gGameWork.mPercentObjects;
    int i;

    for (i = 0; i < 8; i++) {
        if (gGameWork.mPercentObjects[i].mKind != 0 && entries[i].mKind == 1) {
            SetDrawParams(&params, entries[i].mPos.x, entries[i].mPos.y, entries[i].mPos.z, 0x100000, 0, 2, 0, 0x100);
            UpdateAndDrawModel(&entries[i], &params, 0);
        }
    }
}

// Finds the percent object within range of the record (FindPercentObjectNear). If it is kind 1: removes it, starts
// the move object from the record's screen point, plays sound 0xe0 (PlayWaveKeepAlive) and sets mPercentObjectRemoved.
// UpdateStageMoveObj adds 10 percent to the record when the move ends. Called for the selected stage in panel states
// 0..2 and 5.
void StartPercentObjectMove(StageRec *rec) {
    int index = FindPercentObjectNear(&rec->mPos);

    if (index != -1) {
        PercentObject *entry = &gGameWork.mPercentObjects[index];

        if (entry->mKind == 1) {
            RemovePercentObject(index);
            StartStageMoveObj(rec, rec->mScreenX, rec->mScreenY, 0x3e, 0x5e, 1);
            PlayWaveKeepAlive(0xe0, 0x64, 0, 0x40, 0xffff, 0);
            gGameWork.mPercentObjectRemoved = TRUE;
        }
    }
}

// Index of the first used (kind not 0) mPercentObjects entry with (|dx| + |dz|) / 0xc800 < 8 from pos, or -1.
int FindPercentObjectNear(Vec3 *pos) {
    PercentObject *entries = gGameWork.mPercentObjects;
    int i;

    for (i = 0; i < 8; i++) {
        if (gGameWork.mPercentObjects[i].mKind != 0) {
            s32 dx = entries[i].mPos.x - pos->x;
            s32 dz = entries[i].mPos.z - pos->z;
            u8 inRange = (abs(dx) + abs(dz)) / 0xc800 < 8;

            if (inRange == TRUE) {
                return i;
            }
        }
    }
    return -1;
}

// Adds a kind-1 mPercentObjects entry at a random point around map entry 0 (x and z moved by -0x3f..0x40 steps of
// 0xc800, y raised by 0x19000), unless an entry already lies near that point (FindPercentObjectNear) or all 8 are used.
void AddRandomPercentObject(void) {
    Vec3 pos;
    int index;

    GetMapEntryPosById(0, &pos);
    pos.x += (0x40 - (NextRandom() & 0x7f)) * 0xc800;
    pos.z += (0x40 - (NextRandom() & 0x7f)) * 0xc800;
    pos.y += 0x19000;
    if (FindPercentObjectNear(&pos) == -1) {
        index = AddPercentObject(1);
        if (index != -1) {
            PercentObject *entry = &gGameWork.mPercentObjects[index];

            entry->mPos = pos;
        }
    }
}

// Eases the record's sprite offset index (0..2) toward mulX and mulY times a scale set by mPanelState (0x200 in state
// 0, 0x280 in state 1, else 0x500), and draws sprite there. Does nothing while mVisible is 0. Sprite 0 is not drawn,
// and index 1 only while mSpriteShown is set, on alternate 32-frame halves.
void DrawStageSprite(StageRec *rec, int index, int sprite, int mulX, int mulY, int prio) {
    int scale;
    StageOffset *offset;

    if (rec->mVisible != 0) {
        if ((u32) index >= 3) {
            OS_Terminate();
        }
        offset = &rec->mSpriteOffsets[index];
        switch (gGameWork.mPanelState) {
            case 0:
                scale = 0x200;
                break;
            case 1:
                scale = 0x280;
                break;
            default:
                scale = 0x500;
                break;
        }
        if (index == 1 && rec->mSpriteShown == FALSE) {
            sprite = 0;
        }
        if (index == 1 && !((gSystemState.mElapsedFrames >> 5) & 1)) {
            sprite = 0;
        }
        mulX = mulX * scale;
        mulY = mulY * scale;
        EaseToward(&offset->x, mulX, 8);
        EaseToward(&offset->y, mulY, 8);
        if (sprite != 0) {
            DrawSprite(sprite, rec->mScreenX + offset->x / 512, rec->mScreenY - offset->y / 512, prio, 1);
        }
    }
}

// Starts the move object carrying the record. With mode 1 it moves from (x, y) to the record's percent position
// (PercentToX of mInfo.mPercent, 0x5e - 252); otherwise the reverse. unused1 and unused2 are not read.
void StartStageMoveObj(StageRec *rec, int x, int y, int unused1, int unused2, int mode) {
    MoveObj *moveObj = &gGameWork.mMoveObj;
    Vec2i pos;
    int percentX;

    moveObj->mStageRec = rec;
    percentX = PercentToX(rec->mInfo.mPercent);
    pos.x = mode == 1 ? x : percentX;
    pos.y = mode == 1 ? y : 0x5e;
    pos.y += mode == 1 ? 0 : -252;
    SetupMoveObj(moveObj, 0x1f, -1, &pos, 0x3c, 1, 1);
    SetMoveObjTrail(moveObj, 1, 7);
    pos.x = mode == 1 ? percentX : x;
    pos.y = mode == 1 ? 0x5e : y;
    pos.y += mode == 1 ? -252 : 0;
    StartMoveObj(moveObj, 0x800, &pos, 0);
}

void StopStageMoveObjAndClearObjSlots(void) {
    StopMoveObj(&gGameWork.mMoveObj);
    ClearObjSlots();
}

// Runs the move object; when it has ended, adds 10 percent to the record it carries (AddPercent(rec, 10, 1, 1)).
void UpdateStageMoveObj(void) {
    MoveObj *moveObj = &gGameWork.mMoveObj;

    if (moveObj->mPresent == TRUE) {
        UpdateMoveObj(moveObj, NULL);
        if (moveObj->mPresent == TRUE) {
            DrawMoveObj(moveObj);
            return;
        }
        if (moveObj->mStageRec == NULL) {
            OS_Terminate();
        }
        AddPercent(moveObj->mStageRec, 10, 1, 1);
    }
}

void MapMenuCameraActionNop(void) {}

// Per-frame update of the map menu's cursor and camera. Eases the camera's look-at toward lookAt, and its position
// toward cameraPos blended toward lookAt by mBlend (eased toward mTargetBlend; 0x200 = cameraPos itself). Draws the
// cursor sprites once mDelayTimer is 0. Moves the cursor by the touch drag (within 0x320 of map entry 0), and lookAt
// and cameraPos a sixteenth of the way toward the cursor in x and z.
void UpdateMapCursorAndCamera(Vec3 *lookAt, Vec3 *cameraPos) {
    MapMenu *mapMenu = &gGameWork.mMapMenu;
    Vec3 entryPos;
    s32 cursorScreen[2];
    s32 cursorScreenForTouch[2];

    GetMapEntryPosById(0, &entryPos);
    gGameWork.mStageMapView.mLookAt.x = lookAt->x;
    gGameWork.mStageMapView.mLookAt.y = lookAt->y;
    gGameWork.mStageMapView.mLookAt.z = lookAt->z;
    gGameWork.mStageMapView.mCameraPos.x = cameraPos->x;
    gGameWork.mStageMapView.mCameraPos.y = cameraPos->y;
    gGameWork.mStageMapView.mCameraPos.z = cameraPos->z;
    EaseToward(&mapMenu->mBlend, mapMenu->mTargetBlend, 0x20);
    if (mapMenu->mBlend != 0x200) {
        gGameWork.mStageMapView.mCameraPos.x =
            (gGameWork.mStageMapView.mLookAt.x - gGameWork.mStageMapView.mCameraPos.x) * mapMenu->mBlend / 512;
        gGameWork.mStageMapView.mCameraPos.y =
            (gGameWork.mStageMapView.mLookAt.y - gGameWork.mStageMapView.mCameraPos.y) * mapMenu->mBlend / 512;
        gGameWork.mStageMapView.mCameraPos.z =
            (gGameWork.mStageMapView.mLookAt.z - gGameWork.mStageMapView.mCameraPos.z) * mapMenu->mBlend / 512;
        gGameWork.mStageMapView.mCameraPos.x = gGameWork.mStageMapView.mLookAt.x - gGameWork.mStageMapView.mCameraPos.x;
        gGameWork.mStageMapView.mCameraPos.y = gGameWork.mStageMapView.mLookAt.y - gGameWork.mStageMapView.mCameraPos.y;
        gGameWork.mStageMapView.mCameraPos.z = gGameWork.mStageMapView.mLookAt.z - gGameWork.mStageMapView.mCameraPos.z;
    }
    EaseVecToward(&gMapState.mCamera.mPos, gGameWork.mStageMapView.mCameraPos,
                  gGameWork.mStageMapView.mCameraEaseDivisor);
    EaseVecToward(&gMapState.mCamera.mLookAt, gGameWork.mStageMapView.mLookAt,
                  gGameWork.mStageMapView.mCameraEaseDivisor);
    UpdateCameraFieldOfView();
    SetupCameraView();
    ProjectToScreen(mapMenu, cursorScreen);
    if (mapMenu->mDelayTimer == 0) {
        DrawSprite(0xe25, 0x7f, cursorScreen[1], 0xdc, 1);
        DrawSprite(0xe26, cursorScreen[0], 0x5f, 0xd2, 1);
        DrawSprite(0xe29, cursorScreen[0], cursorScreen[1], 0xc8, 1);
        DrawSprite(0xe2e, cursorScreen[0], cursorScreen[1], 0xbe, 1);
    } else {
        mapMenu->mDelayTimer--;
    }
    if (gSystemState.mTouchDown == TRUE && TestButton(TOUCH_DOWN, 0x101) == FALSE &&
        TestButton(TOUCH_DOWN, 0x102) == FALSE && gGameWork.mButtonsEnabled == FALSE &&
        mapMenu->mNodeInfoHidden == TRUE) {
        s32 dx;
        s32 dy;

        ProjectToScreen(mapMenu, cursorScreenForTouch);
        dy = gSystemState.mTouchY - cursorScreenForTouch[1];
        dx = gSystemState.mTouchX - cursorScreenForTouch[0];
        mapMenu->mCursorXPerFrame = (dx << 9) / 16;
        mapMenu->mCursorZPerFrame = (dy << 9) / 16;
    }
    if (mapMenu->mCursorXPerFrame != 0 || mapMenu->mCursorZPerFrame != 0) {
        s32 cursorDistance;

        mapMenu->mCursor.mPos.x += mapMenu->mCursorXPerFrame;
        mapMenu->mCursor.mPos.z += mapMenu->mCursorZPerFrame;
        mapMenu->mCursor.mPos.y = GetFloorHeight(mapMenu->mCursor.mPos.x, mapMenu->mCursor.mPos.z,
                                                 mapMenu->mCursor.mPos.y + 0x32000, 0, 0, 0) +
                                  0x1900;
        cursorDistance =
            Length2d((mapMenu->mCursor.mPos.x - entryPos.x) / 512, (mapMenu->mCursor.mPos.z - entryPos.z) / 512);
        if (cursorDistance > 0x320) {
            s32 scale = 0x64000 / cursorDistance;
            s32 dx = (mapMenu->mCursor.mPos.x - entryPos.x) / 512;
            s32 dz = (mapMenu->mCursor.mPos.z - entryPos.z) / 512;

            dx *= scale;
            dz *= scale;
            mapMenu->mCursor.mPos.x = entryPos.x + dx;
            mapMenu->mCursor.mPos.z = entryPos.z + dz;
        }
    }
    EaseToward(&mapMenu->mCursorXPerFrame, 0, 0x10);
    EaseToward(&mapMenu->mCursorZPerFrame, 0, 0x10);
    {
        s32 shiftZ = (mapMenu->mCursor.mPos.z - lookAt->z) / 16;

        cameraPos->z += shiftZ;
        lookAt->z += shiftZ;
    }
    {
        s32 shiftX = (mapMenu->mCursor.mPos.x - lookAt->x) / 16;

        cameraPos->x += shiftX;
        lookAt->x += shiftX;
    }
}

void SetupMapMenu(void) {
    MapMenu *mapMenu = &gGameWork.mMapMenu;

    ResetVramBanks();
    ReleaseTextureLayers();
    SetupTextureLayer(0x10cb, 0x10ca, 0x10cc, 0x82, 2);
    SetupTextureLayer(0x10cb, 0x10ca, 0x10cc, 0, 1);
    LoadImage(0xda3, 2);
    SetLcdSwap(0);
    SetScreenWeightRegisters(2, 0x10);
    InitGxPool(0x1c7, 0x1c6, 0x100, 0x10);
    SetupMap(0xdda, 0, 0xddb, 0, 0, 0);
    gMapState.mCamera.mActionCallback = MapMenuCameraActionNop;
    gMapState.mCamera.mView.mDrawLimit = 0x640;
    gMapState.mCamera.mView.mViewDistance = 0x9c4000;
    GetMapEntryPosById(0, &gMapMenuLookAt);
    GetMapEntryPosById(1, &gMapMenuCameraPos);
    GetMapEntryPosById(0, &gMapState.mCamera.mPos);
    GetMapEntryPosById(0, &gMapState.mCamera.mLookAt);
    gMapState.mCamera.mPos.z += 0x352000;
    gMapState.mCamera.mLookAt.y += 0x32000;
    gGameWork.mStageMapView.mCameraEaseDivisor = 0x80;
    SetCameraFieldOfViewDegrees(8);
    memset(mapMenu, 0, 0x44);
    mapMenu->mCursor.mDrawMode = 2;
    mapMenu->mCursor.mScale = 0x8000;
    GetMapEntryPosById(gGameWork.mReachedNodeIndex + MAP_NODE_POS_ID, &mapMenu->mCursor.mPos);
    mapMenu->mCursor.mPos.y += 0x1900;
    mapMenu->mCursorSnapped = FALSE;
    mapMenu->mNodeInfoHidden = TRUE;
    gGameWork.mButtonsEnabled = TRUE;
    mapMenu->mTargetBlend = 0x200;
    mapMenu->mBlend = mapMenu->mTargetBlend;
    gGameWork.mStageMapView.mMapButtonOffsetX = 0x28;
    mapMenu->mCursorXPerFrame = 0;
    mapMenu->mCursorZPerFrame = 0;
    mapMenu->mDelayTimer = 0xb4;
    StartModel(&mapMenu->mReachedNodeModel, 0xde5, 0xde4, 2, 0);
    if ((u32) gGameWork.mProgressState > 0xc) {
        PlayWaveKeepAlive(0x59, 0x64, 0, 0x40, 0xffff, 0);
    }
}
