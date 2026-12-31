#include <Main/Scene/battle_screen.h>
#include <Main/Input/touch_buttons.h>
#include <Main/Save/save_blocks.h>
#include <Main/System/random_angle.h>
#include <Main/System/screen_fade.h>
#include <Main/System/game_math.h>
#include <Main/System/bg_image.h>
#include <Main/Scene/stage_progress.h>
#include <Main/Scene/stage_info_panel.h>
#include <Main/Scene/stage_map_menu.h>
#include <stdio.h>
#include <Main/System/game_util.h>
#include <Main/Scene/language_menu.h>
#include <Main/System/prompt_screen.h>
#include <Main/System/sound_control.h>
#include <Main/System/state_flow.h>
#include <Main/Graphics/text_draw.h>
#include <Main/Graphics/vram_cache.h>
#include <Main/Graphics/model.h>
#include <Main/Graphics/texture_blocks.h>
#include <Main/Sound/wave_player.h>
#include <Main/Graphics/sprite_script.h>
#include <Main/Map/map_entries.h>
#include <Main/Graphics/script_data.h>
#include <Main/System/system_init.h>
#include <Main/Graphics/gx_pool.h>
#include <Main/clib.h>
#include <nitro/fx.h>
#include <nitro/os.h>
#include <registers.h>

// Cursor step that confirms the stage choice in UpdateBattleStagePick (the other steps are -1, 0 and 1).
#define SELECT_CONFIRM 0x55

// Values of gGameWork.mBattleState, the state UpdateBattleScreen switches on. The first state is the table of kind
// values.
#define BATTLE_STATE_STAGE_PICK 0
#define BATTLE_STATE_ENTRY_PICK 1
#define BATTLE_STATE_COMPARE 10
#define BATTLE_STATE_KIND_VALUES 21

BattleView gBattleView;
StageRec gBattleSlotStages[3];

// Layout placeholders: no code reads these two tables and the link drops them.
// Matching: the compiler sorts this file's constant data by size together with the local initialisers in the functions
// below. With these two taking part, the initialisers land at the original's offsets.
const u8 battle_unused0[8] = {0};
const u8 battle_unused1[8] = {0};

void BattleScreenCameraActionNop(void) {}

// Adds touch button 0x190 and draws its sprite; the callers test its release like the end of the stage model's
// animation.
void DrawAnimEndButton(void) {
    AddTouchButtonWithSounds(0x190, 0, 0xa2, 0, 0, 0xd5, 0, 0x17d);
    DrawSprite((gTouchInput.mTrail.mTouchState.mButtonState == (TOUCH_DOWN | 0x190)) + 0xd5, 0, 0xa2, 0x8e, 2);
}

void DrawConfirmButton(void) {
    AddTouchButtonWithSounds(0xc8, 0xff, 0xa2, 0, 0, 0x15, 0, 0x17d);
    DrawSprite((gTouchInput.mTrail.mTouchState.mButtonState == (TOUCH_DOWN | 0xc8)) + 0x15, 0xff, 0xa2, 0x8e, 2);
}

void SetupStageModels(int stageId) {
    s32 secondModelId;
    StopBattleViewModel();
    StartModel(&gGameWork.mModel[0], 0, 0, 0, gModelAndSpriteScripts[stageId]);
    gGameWork.mModel[0].mNodeIndex = 1;
    secondModelId = gGameWork.mModel[0].mSecondModelId;
    if (secondModelId != 0) {
        InitModel(&gGameWork.mModel[1], secondModelId, secondModelId + 1, 4, 0);
    } else {
        gGameWork.mModel[1].mId = 0;
    }
}

// Draws gGameWork's two models at mModelPos (mModel[1] only while it is set) and plays their sounds. When
// mModel[0]'s mViewModelVariant is not negative, starts gBattleView.mModel[1] with that value and clears it. Then runs
// UpdateBattleViewModel, which draws gBattleView.mModel[1] and ends it once its animation has ended.
void DrawBattleModels(void) {
    int flags = 0;
    u16 color = PackColor(0x1f, 0x15, 0xc);
    u16 modelId;
    SetLightFromAngles(flags, 0xf618, 14 << 12, color);
    modelId = gGameWork.mModel[1].mId;
    flags |= 8;
    if (modelId != 0) {
        s32 half = (gGameWork.mModel[0].mFirstAnim.mId - gGameWork.mModel[0].mId) / 2;
        gGameWork.mModel[1].mFirstAnim = gGameWork.mModel[0].mFirstAnim;
        gGameWork.mModel[1].mFirstAnim.mId = modelId + half + 1;
        gGameWork.mModel[1].mPrevAnim = gGameWork.mModel[1].mFirstAnim;
        gGameWork.mModel[1].mFlagBits |= 0x80;
        UpdateAndDrawModel(&gGameWork.mModel[1], &gGameWork.mModelPos, flags);
        PlayObjectSe(&gGameWork.mModel[1]);
    }
    gGameWork.mModel[0].mFlagBits |= 0x80;
    UpdateAndDrawModel(&gGameWork.mModel[0], &gGameWork.mModelPos, flags);
    PlayObjectSe(&gGameWork.mModel[0]);
    if (gGameWork.mModel[0].mViewModelVariant >= 0) {
        StartBattleViewModel(gGameWork.mModel[0].mViewModelVariant);
        gGameWork.mModel[0].mViewModelVariant = -1;
    }
    UpdateBattleViewModel();
}

// Sets the camera goals to map entry ids 0 (look-at) and 1 (position) and eases the camera one step toward them.
void SetCameraFromMapEntries0And1(void) {
    GetMapEntryPosById(0, &gMapState.mCamera.mLookAtGoal);
    GetMapEntryPosById(1, &gMapState.mCamera.mPosGoal);
    EaseCameraToGoals();
}

// Sets the camera goals to map entry ids 0 (look-at) and 2 (position) and eases the camera one step toward them.
void SetCameraFromMapEntries0And2(void) {
    GetMapEntryPosById(0, &gMapState.mCamera.mLookAtGoal);
    GetMapEntryPosById(2, &gMapState.mCamera.mPosGoal);
    EaseCameraToGoals();
}

void SetCameraFromModel(void) {
    Vec3 pos;
    s32 wholeFrame, nextFrame, rest;
    u16 animValues[4];
    animValues[0] = 0;
    {
        u8 table[17] = {0, 0, 1, 0, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 0};
        SplitAnimFrameAndAdvance(
            gGameWork.mModel[0].mCameraAnimId,
            table[gGameWork.mModel[0].mEventKey & 0x1f] == 0 ? &gGameWork.mModel[0].mFirstAnim.mPlayFrames
                                                             : &animValues[0],
            gGameWork.mModel[0].mFirstAnim.mFramesPerAnimFrame, 0, &wholeFrame, &nextFrame, &rest, 1);
    }
    ReadAnimFileNode(gGameWork.mModel[0].mCameraAnimId, NULL, &pos, 0, wholeFrame, nextFrame, rest, 2);
    gMapState.mCamera.mLookAtGoal.x = pos.x + gGameWork.mModelPos.x;
    gMapState.mCamera.mLookAtGoal.z = pos.z + gGameWork.mModelPos.z;
    gMapState.mCamera.mLookAtGoal.y = pos.y + gGameWork.mModelPos.y;
    ReadAnimFileNode(gGameWork.mModel[0].mCameraAnimId, &animValues[1], &pos, 0, wholeFrame, nextFrame, rest, 1);
    gMapState.mCamera.mPosGoal.x = pos.x + gGameWork.mModelPos.x;
    gMapState.mCamera.mPosGoal.z = pos.z + gGameWork.mModelPos.z;
    gMapState.mCamera.mPosGoal.y = pos.y + gGameWork.mModelPos.y;
    EaseCameraToGoals();
    if ((animValues[1] >> 9) > 5 && (animValues[1] >> 9) < 0x78) {
        StartFieldOfViewBlend(animValues[1] >> 9);
    }
}

void SetupBattleScreen(void) {
    u16 mapFiles[6] = {0xf87, 0xf49, 0xf98, 0xf76, 0xf65, 0xfa8};
    u16 markerFileBases[6] = {0xf88, 0xf4a, 0xf99, 0xf77, 0xf66, 0xfa9};
    int sel;
    u32 i;
    ResetVramBanks();
    ReleaseTextureLayers();
    ReleaseGxPool();
    SetupTextureLayer(0x10cb, 0x10ca, 0x10cc, 0x80, 1);
    SetupTextureLayer(0x10cb, 0x10ca, 0x10cc, 0x82, 2);
    InitGxPool(0x1c7, 0x1c6, 0x100, 16);
    SetLcdSwap(1);
    {
        BOOL ok = FALSE;
        if (gGameWork.mSelectedNodeIndex >= 0 && gGameWork.mSelectedNodeIndex < MAP_NODE_COUNT) {
            ok = TRUE;
        }
        if (ok == FALSE) {
            OS_Terminate();
        }
    }
    sel = GetNodeValue(gGameWork.mSelectedNodeIndex, 14);
    if (!((u32) sel < 6)) {
        OS_Terminate();
    }
    LoadImage(sel + 0xf5f, 2);
    SetupGxDisplay();
    RequestTrack(1, 0x4c);
    gGameWork.mBattleState = BATTLE_STATE_KIND_VALUES;
    gGameWork.mPairRightLevel = 0;
    gGameWork.mPairLeftLevel = 0;
    gBattleView.mState.mFirstSide = 2;
    gBattleView.mState.mUnk_0b = 0x7f;
    gBattleView.mState.mUnk_0c = gBattleView.mState.mUnk_0b;
    gBattleView.mState.mPickSide = 0;
    gBattleView.mState.mKindValueRow = GetNodeValue(gGameWork.mSelectedNodeIndex, 18);
    gBattleView.mState.mPickIndices[1] = 0;
    gBattleView.mState.mPickIndices[0] = gBattleView.mState.mPickIndices[1];
    gBattleView.mState.mPickSide = 0;
    gBattleView.mModel[1].mId = 0;
    memset(&gGameWork.mBattleStateLevel, 0, 0x12);
    FillEmptySlots();
    for (i = 0; i < 3; i++) {
        StageRec *rec = GetSlotStage(i);
        if (rec != NULL) {
            rec = GetSlotStage(i);
            memcpy(&gBattleSlotStages[i], rec, sizeof(StageRec));
            gBattleSlotStages[i].mInfo.mStageIndex = ((u32) rec - (u32) gStages) / sizeof(StageRec);
        } else {
            gBattleSlotStages[i].mInfo.mValue = -9999;
        }
        gStageInfos[i].mStageIndex = -1;
    }
    for (i = 0; i < 39; i++) {
        gGameWork.mBattleSlotFlags[i] = BATTLE_SLOT_NOT_PICKED;
    }
    CopyFileChunkToFixedAddress(0x10d0);
    SetupMap(mapFiles[sel], 0, markerFileBases[sel], 0, 0, 0);
    gMapState.mCamera.mActionCallback = BattleScreenCameraActionNop;
    gMapState.mCamera.mView.mDrawLimit = 25 << 6;
    gMapState.mCamera.mView.mViewDistance = 0x128e000;
    gMapState.mCamera.mEaseShift = 1;
    memset(&gGameWork.mModelPos, 0, 0x44);
    gGameWork.mModelAnimMasks.x = -1;
    gGameWork.mModelAnimMasks.y = -1;
    gGameWork.mModelAnimMasks.z = -1;
    GetMapEntryPosById(0, &gGameWork.mModelPos);
    gGameWork.mModelDrawMode &= ~7;
    SetupStageModels(gBattleSlotStages[0].mInfo.mStageId);
    gGameWork.mSideSprites[0].mEnded = 1;
    gGameWork.mSideSprites[1].mEnded = 1;
}

void UpdateBattleScreen(void) {
    switch (gGameWork.mBattleState) {
        case BATTLE_STATE_KIND_VALUES:
            UpdateBattleKindValues();
            break;
        case BATTLE_STATE_STAGE_PICK:
            UpdateBattleStagePick();
            break;
        case BATTLE_STATE_ENTRY_PICK:
            UpdateBattleEntryPick((gBattleView.mState.mEntryPickCount ^ gBattleView.mState.mFirstSide) & 1);
            break;
        case BATTLE_STATE_COMPARE:
            UpdateBattleCompare();
            break;
    }
}

void LeaveBattleScreen(void) {
    ResetScreenObjAndAnimSlots();
}

BOOL IsStageInfosOutClear(void) {
    if ((gGameWork.mBattleSlotFlags[0] & BATTLE_STAGE_INFOS_OUT) == 0) {
        return TRUE;
    }
    return FALSE;
}

// Stores column kind + 3 of the battle's row of table 0x1e7 as each record's mKindValue. Restarts mKindValueLevel,
// with which the stage pick counts the new values into the shown numbers.
void LoadKindValues(void) {
    int i;
    int base = gBattleView.mState.mKindValueRow * 7;
    for (i = 0; i < 3; i++) {
        gBattleSlotStages[i].mInfo.mKindValue = GetFileValue(0x1e7, base + (gBattleSlotStages[i].mInfo.mKind + 3));
        gStageInfos[i].mKindValue = GetFileValue(0x1e7, base + (gStageInfos[i].mKind + 3));
    }
    gBattleView.mState.mKindValueLevel = 0;
}

int GetPercentOfBattleTotal(StageInfo *info) {
    int percent = GetFileValue(0x1e8, 19);
    return GetBattleTotal(info) * percent / 100;
}

void SetupBattleSides(int slotIndex, int stageInfoIndex) {
    int i;
    memcpy(&gBattleView.mSide[0], &gBattleSlotStages[slotIndex].mInfo, sizeof(StageInfo));
    memcpy(&gBattleView.mSide[1], &gStageInfos[stageInfoIndex], sizeof(StageInfo));
    gGameWork.mBattleSlotFlags[slotIndex] &= ~BATTLE_SLOT_NOT_PICKED;
    for (i = 0; i < 2; i++) {
        gBattleView.mSide[i].mSkipEntry = FALSE;
        gBattleView.mSide[i].mTriplePending = FALSE;
        gBattleView.mSide[i].mAdded = 0;
        gBattleView.mSide[i].mOthersHalfSum = 0;
        gBattleView.mSide[i].mOthersHalfSumAdded = FALSE;
        gBattleView.mSide[i].mPrevBattleTotal = 0;
    }
    for (i = 0; i < 3; i++) {
        if (i != slotIndex && gBattleSlotStages[i].mInfo.mValue > -5000) {
            gBattleView.mSide[0].mOthersHalfSum += GetValuePlusKindValue(&gBattleSlotStages[i].mInfo) / 2;
        }
        {
            StageInfo *info = &gStageInfos[i];
            if (i != stageInfoIndex && info->mValue > -5000) {
                gBattleView.mSide[1].mOthersHalfSum += GetValuePlusKindValue(info) / 2;
            }
        }
    }
    // i is 3 here, one past mSide[1]: the original writes this word too.
    gBattleView.mSide[i].mSubtracted = 0;
}

// Returns the kind of the side whose total is subtracted from the other side's, or -1 for none.
int FindSubtractingKind(void) {
    int i;
    for (i = 0; i < 2; i++) {
        u8 listedKind = GetFileValue(0x10d5, gBattleView.mSide[i].mKind * 2 + 2);
        if (listedKind == gBattleView.mSide[i ^ 1].mKind) {
            return gBattleView.mSide[i ^ 1].mKind;
        }
    }
    return -1;
}

void SetSidesSubtracted(void) {
    int i;
    for (i = 0; i < 2; i++) {
        u8 listedKind = GetFileValue(0x10d5, gBattleView.mSide[i].mKind * 2 + 2);
        if (listedKind == gBattleView.mSide[i ^ 1].mKind) {
            gBattleView.mSide[i].mSubtracted = GetPercentOfBattleTotal(&gBattleView.mSide[i ^ 1]);
        } else {
            gBattleView.mSide[i].mSubtracted = 0;
        }
    }
}

// mValue + mKindValue - mSubtracted + mAdded, plus mOthersHalfSum while mOthersHalfSumAdded is 1; at least 0.
int GetBattleTotal(const StageInfo *info) {
    int sum = info->mAdded + (info->mValue + info->mKindValue - info->mSubtracted);
    if (info->mOthersHalfSumAdded == TRUE) {
        sum += info->mOthersHalfSum;
    }
    if (sum < 0) {
        sum = 0;
    }
    return sum;
}

// -9999 for a record that is out.
int GetValuePlusKindValue(const StageInfo *info) {
    if (info->mValue < -5000) {
        return -9999;
    }
    return info->mValue + info->mKindValue;
}

int FindTableEntryIndexUnbounded(int id) {
    int row = 0;
    if (id != GetFileValue(0x1d9, 2)) {
        int index = 2;
        do {
            index += 20;
            row++;
        } while (id != GetFileValue(0x1d9, index));
    }
    return row;
}

void StartBattleViewModel(int variant) {
    switch (variant) {
        case 0:
            InitModel(&gBattleView.mModel[1], 0x239, 0x238, 2, 0);
            gBattleView.mState.mDrawAtModelPos = FALSE;
            break;
        case 1:
            InitModel(&gBattleView.mModel[1], 0x23f, 0x23e, 1, 0);
            gBattleView.mState.mDrawAtModelPos = TRUE;
            break;
        case 2:
            InitModel(&gBattleView.mModel[1], 0x23d, 0x23c, 1, 0);
            gBattleView.mState.mDrawAtModelPos = FALSE;
            break;
        case 3:
            InitModel(&gBattleView.mModel[1], 0x23b, 0x23a, 1, 0);
            gBattleView.mState.mDrawAtModelPos = FALSE;
            break;
    }
}

void StopBattleViewModel(void) {
    gBattleView.mModel[1].mId = 0;
}

void UpdateBattleViewModel(void) {
    if (gBattleView.mModel[1].mId != 0) {
        if (gBattleView.mState.mDrawAtModelPos == FALSE) {
            UpdateAndDrawModelOrtho(&gBattleView.mModel[1], 0x80, 0x60, 0x1000, 0, 0x100);
        } else {
            UpdateAndDrawModel(&gBattleView.mModel[1], &gGameWork.mModelPos, 0);
        }
        if (gBattleView.mModel[1].mAnimEnded == TRUE) {
            gBattleView.mModel[1].mId = 0;
        }
    }
}

// Estimate, for FindBestSide1Entry, of side's total minus the other side's after the table entry in row `row`. It
// writes nothing. Unlike ApplyTableEntry, kinds 3 and 4 score a bonus while the other side's triple is pending and
// fewer than 2 turns were taken, kind 12 scores no change, and kinds 15 and 16 ignore mTriplePending.
int GetTableEntryTotalDiff(int side, int row) {
    StageInfo *mine = &gBattleView.mSide[side];
    StageInfo *other = &gBattleView.mSide[side ^ 1];
    int base = row * 20;
    int kind = GetFileValue(0x1d9, base + 3);
    int amount = GetFileValue(0x1d9, base + 4);
    int requiredKind = GetFileValue(0x1d9, base + 5);
    int myPower = GetBattleTotal(mine);
    int result = myPower;
    int otherPower = GetBattleTotal(other);
    switch (kind) {
        case 0:
        case 1:
            if (mine->mOthersHalfSumAdded == FALSE && myPower < otherPower) {
                int boosted = myPower + mine->mOthersHalfSum;
                if (boosted > otherPower) {
                    result = boosted;
                }
            }
            break;
        case 3:
        case 4:
            if (other->mTriplePending == TRUE && gBattleView.mState.mEntryPickCount < 2) {
                result = myPower + MapRangeFromZero(gGameWork.mSelectedNodeIndex, MAP_NODE_COUNT, 40, 150) * 3;
            }
            break;
        case 5:
            if (mine->mSubtracted > 0) {
                result = myPower + mine->mSubtracted * 2;
            }
            break;
        case 11:
            otherPower = 0;
            break;
        case 6:
            result = otherPower;
            otherPower = myPower;
            break;
        case 7:
            result = myPower - mine->mKindValue;
            otherPower = otherPower - other->mKindValue;
            break;
        case 8:
            result = myPower + mine->mKindValue;
            otherPower = otherPower + other->mKindValue;
            break;
        case 2:
            if (other->mPrevBattleTotal > 0) {
                otherPower = other->mPrevBattleTotal;
            }
            break;
        case 13:
            if (mine->mTriplePending == TRUE) {
                amount *= 3;
            }
            result += amount;
            break;
        case 14:
            if (mine->mTriplePending == TRUE) {
                amount *= 3;
            }
            result += amount;
            if (other->mKind == mine->mKind) {
                otherPower += amount;
            }
            break;
        case 15:
            if (other->mKind == requiredKind) {
                result = myPower + amount;
            }
            break;
        case 16:
            result = myPower + amount;
            otherPower -= amount;
            break;
    }
    return result - otherPower;
}

void ApplyTableEntry(void) {
    int side = gBattleView.mApplySide;
    StageInfo *mine = &gBattleView.mSide[side];
    StageInfo *other = &gBattleView.mSide[side ^ 1];
    int base = gBattleView.mState.mTableEntryIndex * 20;
    int kind;
    int amount;
    int requiredKind;
    int done = FALSE;
    kind = GetFileValue(0x1d9, base + 3);
    amount = GetFileValue(0x1d9, base + 4);
    requiredKind = GetFileValue(0x1d9, base + 5);
    switch (kind) {
        case 0:
        case 1:
            mine->mOthersHalfSumAdded = TRUE;
            done = TRUE;
            break;
        case 3:
            gBattleView.mState.mEntryPickCount = 4;
            done = TRUE;
            break;
        case 4:
            other->mSkipEntry = TRUE;
            done = TRUE;
            break;
        case 5:
            if (mine->mSubtracted > 0) {
                mine->mSubtracted = -mine->mSubtracted;
                done = TRUE;
            }
            break;
        case 11:
            other->mAdded = -GetBattleTotal(other);
            done = TRUE;
            break;
        case 6: {
            int myPower = GetBattleTotal(mine);
            int otherPower = GetBattleTotal(other);
            mine->mAdded += otherPower - myPower;
            other->mAdded += myPower - otherPower;
            done = TRUE;
            break;
        }
        case 7:
            mine->mKindValue = 0;
            other->mKindValue = 0;
            done = TRUE;
            break;
        case 8:
            mine->mKindValue <<= 1;
            other->mKindValue <<= 1;
            done = TRUE;
            break;
        case 2:
            if (other->mPrevBattleTotal > 0) {
                other->mAdded += other->mPrevBattleTotal - GetBattleTotal(other);
            }
            done = FALSE;
            break;
        case 12:
            mine->mTriplePending = TRUE;
            done = TRUE;
            break;
        case 13:
            if (mine->mTriplePending == TRUE) {
                amount *= 3;
                mine->mTriplePending = FALSE;
            }
            mine->mValue += amount;
            PlayWaveKeepAlive(amount > 0 ? 0xe2 : 0xe1, 100, 0, 64, 0xffff, 0);
            done = TRUE;
            break;
        case 14:
            if (mine->mTriplePending == TRUE) {
                amount *= 3;
                mine->mTriplePending = FALSE;
            }
            mine->mValue += amount;
            PlayWaveKeepAlive(amount > 0 ? 0xe2 : 0xe1, 100, 0, 64, 0xffff, 0);
            if (other->mKind == mine->mKind) {
                other->mValue += amount;
            }
            done = TRUE;
            break;
        case 15:
            if (other->mKind == requiredKind) {
                if (mine->mTriplePending == TRUE) {
                    amount *= 3;
                    mine->mTriplePending = FALSE;
                }
                mine->mValue += amount;
                PlayWaveKeepAlive(amount > 0 ? 0xe1 : 0xe2, 100, 0, 64, 0xffff, 0);
                done = TRUE;
            }
            break;
        case 16:
            if (mine->mTriplePending == TRUE) {
                amount *= 3;
                mine->mTriplePending = FALSE;
            }
            if (mine->mStageIndex != -1) {
                PlayWaveKeepAlive(amount > 0 ? 0xe2 : 0xe1, 100, 0, 64, 0xffff, 0);
            } else if (other->mStageIndex != -1) {
                PlayWaveKeepAlive(amount > 0 ? 0xe1 : 0xe2, 100, 0, 64, 0xffff, 0);
            }
            other->mValue -= amount;
            mine->mValue += amount;
            done = TRUE;
            break;
    }
    gBattleView.mState.mApplyDone = done;
}

int ComparePickIndicesWithBestPair(void) {
    int i;
    int j;
    int bestDiff;
    int bestOther;
    int bestOwn;
    StageInfo *own;
    i = 0;
    bestDiff = -5000;
    own = gStageInfos;
    for (; i < 3; own++, i++) {
        StageRec *rec = gBattleSlotStages;
        for (j = 0; j < 3; j++, rec++) {
            int infoValue = GetValuePlusKindValue(own);
            int slotValue = GetValuePlusKindValue(&rec->mInfo);
            if (infoValue > -5000 && slotValue > -5000 && infoValue - slotValue > bestDiff) {
                bestDiff = infoValue - slotValue;
                bestOther = j;
                bestOwn = i;
            }
        }
    }
    if (gBattleView.mState.mPickIndices[0] != bestOther) {
        return 1;
    }
    if (gBattleView.mState.mPickIndices[1] != bestOwn) {
        return 2;
    }
    return 0;
}

int FindBestSide1Entry(void) {
    StageInfo *side = &gBattleView.mSide[1];
    int best = -5000;
    int bestIndex = -5000 >> 13;
    int i;
    if (side->mSkipEntry != TRUE) {
        for (i = 0; i < 5; i++) {
            if (side->mTableEntryIds[i] >= 0) {
                int score = GetTableEntryTotalDiff(1, FindTableEntryIndexUnbounded(side->mTableEntryIds[i]));
                if (score > best) {
                    best = score;
                    bestIndex = i;
                }
            }
        }
    }
    return bestIndex;
}

// Only when othersHalfSumAdded is 1: each record still in of list `which` (0 gBattleSlotStages, 1 gStageInfos) loses
// half of its mValue + mKindValue.
void SubtractHalfFromList(int which, int othersHalfSumAdded) {
    int i;
    if (othersHalfSumAdded == 1) {
        for (i = 0; i < 3; i++) {
            StageInfo *info = (which == 0) ? &gBattleSlotStages[i].mInfo : &gStageInfos[i];
            if (info->mValue > -5000) {
                info->mValue -= (info->mValue + info->mKindValue) / 2;
            }
        }
    }
}

// Draws two sprite pairs at y 44 and 55: the first at x 255 plus MapRangeFromZero(*a, 0x4000, 150, 0), the second at
// the negated value for *b.
void DrawLevelSpritePairs(u16 *rightLevel, u16 *leftLevel) {
    int rightOffset = MapRangeFromZero(*rightLevel, 0x4000, 150, 0);
    int leftOffset = MapRangeFromZero(*leftLevel, 0x4000, 150, 0);
    int nodeValue = GetNodeValue(gGameWork.mSelectedNodeIndex, 7);
    DrawSprite(0x1195, rightOffset + 255, 44, 150, 2);
    DrawSprite(0x1196, rightOffset + 255, 55, 150, 2);
    leftOffset = -leftOffset;
    DrawSprite(nodeValue + 0x11b6, leftOffset, 44, 150, 2);
    DrawSprite(nodeValue + 0x11ba, leftOffset, 55, 150, 2);
}

void DrawBattleStageInfo(StageInfo *info) {
    char numBuf[8];
    char textBuf[8];
    GetValuePlusKindValue(info);
    DrawSprite(0x801082 + info->mKind, 0, 30, 150, 1);
    DrawText(5, 19, gFont02f6, GetText(info->mStageId + 98), 0, 250, 0, 1);
    DrawSprite(0x80113f, 5, 191, 150, 1);
    DrawSprite(0xf8d, 0, 121, 250, 1);
    DrawText(37, 131, gFont02f6, GetText(13), 2, 250, 0, 1);
    DrawSprite(0xf4a, 39, 163, 250, 1);
    DrawSprite(0xf4a + info->mGrade, 39, 163, 250, 1);
    DrawSprite(0xf38, 71, 139, 148, 1);
    DrawText(133, 131, gFont02f6, GetText(24), 2, 250, 0, 1);
    DrawSprite(0xf42 + info->mKind, 116, 170, 250, 1);
    *FormatDecimal(GetValuePlusKindValue(info), numBuf) = 0;
    DrawText(116, 170, gNumberFont0a3e, numBuf, 0, 250, 10, 1);
    if (IsValueAtMax(info)) {
        DrawSprite(0xf57 + (gSystemState.mElapsedFrames % 60 <= 3), 130, 187, 140, 1);
    }
    sprintf(textBuf, "+%d", GetPercentOfBattleTotal(info));
    DrawText(190, 164, gNumberFont0a2d, textBuf, 0, 250, 10, 1);
    DrawText(232, 179, gFont02f6, GetText(15), 1, 250, 0, 1);
    DrawSprite(GetFileValue(0x10d5, info->mKind * 2 + 3) + 0xf32, 242, 175, 248, 1);
}

void SetStateFlagTo1(void) {
    SetStateFlag(1);
}

void UpdateBattleCompare(void) {
    static s32 sWavePlayed;
    char text[8];
    s32 cur[2];
    s32 hp[2];
    int sideA = gBattleView.mState.mPickIndices[0];
    int sideB = gBattleView.mState.mPickIndices[1];
    int i;
    int x;
    int y;
    StageInfo *info;
    StageInfo *pa = &gBattleView.mSide[0];
    StageInfo *pb = &gBattleView.mSide[1];
    hp[0] = GetBattleTotal(pa);
    hp[1] = GetBattleTotal(pb);
    DrawLevelSpritePairs(&gGameWork.mPairRightLevel, &gGameWork.mPairLeftLevel);
    if (gGameWork.mBattleStateLevel == 0x4000) {
        AddLevel(&gGameWork.mBattleStateSecondLevel, 400);
    } else if (gGameWork.mBattleStateLevel != 0) {
        if (hp[0] > hp[1]) {
            if (gStageInfos[sideB].mValue > -5000) {
                StartSprite(&gGameWork.mSideSprites[1], gSpriteScripts[pb->mKind + 33]);
                gBattleSlotStages[sideA].mInfo.mValue = hp[0] - hp[1] - gBattleSlotStages[sideA].mInfo.mKindValue;
                memcpy(gBattleSlotStages[sideA].mInfo.mTableEntryIds, gBattleView.mSide[0].mTableEntryIds, 10);
                gStageInfos[sideB].mValue = -9999;
                gBattleView.mState.mKeptSide = 0;
                gGameWork.mBattleSlotFlags[sideA] |= BATTLE_SLOT_KEPT;
                SubtractHalfFromList(1, pb->mOthersHalfSumAdded);
                pb->mOthersHalfSumAdded = FALSE;
            }
        } else if (gBattleSlotStages[sideA].mInfo.mValue > -5000) {
            gStageInfos[sideB].mValue = hp[1] - hp[0] - gStageInfos[sideB].mKindValue;
            memcpy(gStageInfos[sideB].mTableEntryIds, gBattleView.mSide[1].mTableEntryIds, 10);
            gBattleSlotStages[sideA].mInfo.mValue = -9999;
            gBattleView.mState.mKeptSide = 1;
            gGameWork.mBattleSlotFlags[sideA] &= ~BATTLE_SLOT_KEPT;
            SubtractHalfFromList(0, pa->mOthersHalfSumAdded);
            pa->mOthersHalfSumAdded = FALSE;
            StartSprite(&gGameWork.mSideSprites[0], gSpriteScripts[pa->mKind + 33]);
            if (hp[1] == 0) {
                gStageInfos[sideB].mValue = -9999;
                StartSprite(&gGameWork.mSideSprites[1], gSpriteScripts[pb->mKind + 33]);
            }
        }
        if (hp[0] >= hp[1]) {
            if (gBattleView.mSide[0].mGrade < gBattleView.mSide[1].mGrade) {
                gGameWork.mBattleSlotFlags[sideA] |= BATTLE_SLOT_GRADE_UP;
            }
        }
    }
    i = 0;
    {
        u8 startX[2] = {0x9d, 0x61};
        u8 startY[2] = {0x5d, 0x5d};
        info = &gBattleView.mSide[0];
        for (; i < 2; info++, i++) {
            if (hp[i] > hp[i ^ 1] || gGameWork.mBattleStateLevel < 10) {
                x = MapRangeFromZero(gGameWork.mBattleStateSecondLevel, 0x4000, startX[i], info->mBattleX);
                y = MapRangeFromZero(gGameWork.mBattleStateSecondLevel, 0x4000, startY[i], info->mBattleY);
                DrawSprite(info->mStageId + ((i == 1 ? 0x10000 : 0) + 0x1089), x, y, 250, 2);
                DrawSprite(0x41088, x, y, 252, 2);
                if (gGameWork.mSideSprites[i].mEnded == 0) {
                    DrawSprite(UpdateSprite(&gGameWork.mSideSprites[i]), x, y, 240, 2);
                }
                cur[i] = GetBattleTotal(info);
                *FormatDecimal(cur[i], text) = 0;
                DrawText(x - 10, y - 40, gNumberFont0a82, text, 0, 96, 0, 2);
                DrawSprite(info->mKind + 0x11a1, x - 10, y - 40, 240, 2);
                if (gBattleView.mState.mChangeFrames[i] < 18) {
                    DrawSprite(gBattleView.mState.mChangeFrames[i]++ / 3 + 0x11a7, x - 10, y - 40, 100, 2);
                }
            } else {
                int frame = MapRangeFromZero(gGameWork.mBattleStateLevel, 0x4000, 0, 20);
                if (gGameWork.mBattleStateLevel < 0x4000) {
                    DrawSprite(frame + 0xfec + info->mKind * 21, startX[i], startY[i], 100, 2);
                    if (frame == 1 && sWavePlayed == 0) {
                        sWavePlayed = 1;
                        PlayWaveKeepAlive(42, 100, 0, 64, 0xffff, 0);
                    } else if (frame > 1) {
                        sWavePlayed = 0;
                    }
                }
            }
        }
    }
    if (gGameWork.mBattleStateSecondLevel == 0 && gGameWork.mBattleStateLevel == 0) {
        if (cur[0] > 0 && cur[1] > 0) {
            u16 tick = gGameWork.mEntryStartDone++;
            if (tick & 1) {
                s32 amount = cur[0];
                s32 otherAmount = cur[1];
                if (amount > 10) {
                    amount = 10;
                }
                if (otherAmount > 10) {
                    otherAmount = 10;
                }
                if (amount >= otherAmount) {
                    amount = otherAmount;
                }
                gBattleView.mSide[0].mSubtracted += amount;
                gBattleView.mSide[1].mSubtracted += amount;
            }
        } else {
            gBattleView.mState.mChangeFrames[1] = 0;
            gBattleView.mState.mChangeFrames[0] = gBattleView.mState.mChangeFrames[1];
            reg_G2S_DB_BLDCNT = 0x2848;
            reg_G2S_DB_BLDALPHA = 0;
        }
    }
    if (gGameWork.mBattleStateSecondLevel < 0x4000) {
        if (!(cur[0] > 0 && cur[1] > 0) && gGameWork.mBattleStateLevel < 10) {
            s16 phase = gGameWork.mModel[0].mCompareStep;
            if (phase == 0) {
                SetupStageModels(cur[0] <= 0 ? gBattleView.mSide[1].mStageId : gBattleView.mSide[0].mStageId);
                gGameWork.mModel[0].mSignals |= 0x10;
                gGameWork.mBattleStateLevel = 1;
            } else if (phase == 1 && (gGameWork.mModel[0].mAnimEnded == TRUE ||
                                      gTouchInput.mTrail.mTouchState.mButtonState == (TOUCH_RELEASED | 0x190))) {
                SetupStageModels(cur[0] <= 0 ? gBattleView.mSide[0].mStageId : gBattleView.mSide[1].mStageId);
                gGameWork.mModel[0].mSignals |= 2;
            } else if (phase == 2 && (gGameWork.mModel[0].mAnimEnded == TRUE ||
                                      gTouchInput.mTrail.mTouchState.mButtonState == (TOUCH_RELEASED | 0x190))) {
                int id = GetNodeValue(gGameWork.mSelectedNodeIndex, 7) + 23;
                AddLevel(&gGameWork.mBattleStateLevel, 480);
                SetFaded(1);
                if (cur[0] <= 0) {
                    id = 11;
                }
                // Sets mAnimEnded, so that the test below switches to the shared model at once.
                gGameWork.mModel[0].mFlagBits |= 0x400;
                SetupSharedModel(id, 0);
            }
        }
        if (gGameWork.mModel[0].mCompareStep != 2 || gGameWork.mModel[0].mAnimEnded != TRUE) {
            SetCameraFromModel();
            DrawMap(gMapState.mCamera.mPosGoal.x, gMapState.mCamera.mPosGoal.z);
            DrawAnimEndButton();
            DrawBattleModels();
        } else {
            DrawSharedModel();
            AddLevel(&gGameWork.mBattleStateLevel, 480);
        }
    }
    if (gGameWork.mBattleStateLevel == 0x4000 && gGameWork.mBattleStateSecondLevel == 0x4000) {
        if (gBattleSlotStages[0].mInfo.mValue < -5000 && gBattleSlotStages[1].mInfo.mValue < -5000 &&
            gBattleSlotStages[2].mInfo.mValue < -5000) {
            gGameWork.mBattleSlotFlags[0] &= ~BATTLE_STAGE_INFOS_OUT;
            SetStateFlagTo1();
            return;
        }
        if (gStageInfos[0].mValue < -5000 && gStageInfos[1].mValue < -5000 && gStageInfos[2].mValue < -5000) {
            gGameWork.mBattleSlotFlags[0] |= BATTLE_STAGE_INFOS_OUT;
            SetStateFlagTo1();
            return;
        }
        gBattleView.mState.mFirstSide ^= 1;
        gGameWork.mBattleState = BATTLE_STATE_STAGE_PICK;
        gBattleView.mState.mModelsSetUpFor = -1;
        gGameWork.mBattleStateSecondLevel = 0;
        SetFaded(1);
    }
}

// mode is the side. Side 0 is done on key bit 1; side 1 once gGameWork.mEntryFrames, which this counts up, passes
// 90. Either side is done when it skips (mSkipEntry) or on touch state 0x200000c8 (button 200).
BOOL IsEntryPickDone(StageInfo *info, int mode) {
    if (info->mSkipEntry == TRUE || (mode == 0 && (gSystemState.mKeysPressed & 1)) ||
        gTouchInput.mTrail.mTouchState.mButtonState == (TOUCH_RELEASED | 0xc8) ||
        (mode == 1 && gGameWork.mEntryFrames++ > 90)) {
        return TRUE;
    }
    return FALSE;
}

int GetEntryStartSharedModelIndex(int order) {
    if (gBattleView.mState.mFirstSide ^ (order == 0)) {
        return 1;
    }
    return GetNodeValue(gGameWork.mSelectedNodeIndex, 7) + 2;
}

int GetEntryStartWaveId(int order) {
    static const s32 sEntryStartWaveIds[4] = {2, 0x1a1, 0x33, 0x17e};
    if (gBattleView.mState.mFirstSide ^ (order == 0)) {
        return gLanguageMicAndSaveSlot.mLanguage + 0x6b;
    }
    return gLanguageMicAndSaveSlot.mLanguage + sEntryStartWaveIds[GetNodeValue(gGameWork.mSelectedNodeIndex, 7)];
}

void UpdateBattleEntryPick(int side) {
    u8 curX[2] = {157, 97};
    u8 curY[2] = {93, 93};
    char numText[8];
    u8 otherX0[4] = {138, 188, 19, 69};
    u8 otherY0[4] = {187, 162, 79, 54};
    u8 otherX1[4] = {177, 207, 47, 77};
    u8 otherY1[4] = {118, 93, 93, 68};
    char valueText[8];
    int iconA;
    int spriteA;
    int spriteB;
    int iconB;
    int spriteC;
    int baseId;
    int kind;
    int kindId;
    int active;
    int i, j, otherIndex;
    int x, y;
    int flags;
    StageInfo *info;
    StageInfo *other;

    AddLevel(&gGameWork.mBattleStateLevel, 400);
    active = 0;
    if (gGameWork.mBattleStateLevel == 0x4000) {
        DrawLevelSpritePairs(&gGameWork.mPairRightLevel, &gGameWork.mPairLeftLevel);
        if (gGameWork.mEntryStartDone == 0x4000) {
            AddLevel(&gGameWork.mBattleStateSecondLevel, 400);
            if (gGameWork.mBattleStateSecondLevel < 0x4000) {
                reg_G2S_DB_BLDALPHA = MapRangeFromZero(gGameWork.mBattleStateSecondLevel, 0x4000, 0, 16);
            } else if (gGameWork.mSubtractStep == 0x4000) {
                int blendLevel;
                EaseLevel(&gGameWork.mBlendLevel, 4);
                blendLevel = MapRangeFromZero(gGameWork.mBlendLevel, 0x4000, 0, 8);
                reg_G2S_DB_BLDCNT = 0x2840;
                reg_G2S_DB_BLDALPHA = (blendLevel << 8) + 16 - blendLevel;
            } else if (gGameWork.mSubtractStep == 0) {
                j = FindSubtractingKind();
                if (j != -1) {
                    SetFaded(1);
                    ResetTexCache();
                    ResetPlttCache();
                    SetupSharedModel(j + 12, 0);
                    gGameWork.mSubtractStep = 1;
                    gBattleView.mState.mSubtractedSide = gBattleView.mSide[0].mKind == j;
                    gBattleView.mState.mSubtractedTarget =
                        GetPercentOfBattleTotal(&gBattleView.mSide[(gBattleView.mState.mSubtractedSide & 0x7f) ^ 1]);
                } else {
                    gGameWork.mSubtractStep = 0x4000;
                }
            } else if (gGameWork.mSubtractStep == 1) {
                DrawSharedModel();
                if (GetSharedModelPlayFrames() > 50) {
                    int slideOffset =
                        MapRange(GetSharedModelPlayFrames() < 100 ? GetSharedModelPlayFrames() : 100, 50, 100, 100, 0);
                    *FormatDecimal(GetBattleTotal(&gBattleView.mSide[gBattleView.mState.mSubtractedSide & 0x7f]),
                                   valueText) = 0;
                    DrawSprite(gBattleView.mSide[gBattleView.mState.mSubtractedSide & 0x7f].mKind + 0xf42, 106,
                               slideOffset + 168, 200, 1);
                    DrawText(106, slideOffset + 168, gNumberFont0a3e, valueText, 0, 96, 0, 1);
                    if (GetSharedModelPlayFrames() >= 100) {
                        if (GetSharedModelPlayFrames() <= 250) {
                            gBattleView.mSide[gBattleView.mState.mSubtractedSide & 0x7f].mSubtracted =
                                MapRange(GetSharedModelPlayFrames(), 100, 250, 0, gBattleView.mState.mSubtractedTarget);
                        } else {
                            if (!(gBattleView.mState.mSubtractedSide & 0x80)) {
                                SetSidesSubtracted();
                                gBattleView.mState.mSubtractedSide |= 0x80;
                            }
                            if (IsSharedModelDone() == TRUE) {
                                SetFaded(1);
                                gGameWork.mSubtractStep = 0x4000;
                            }
                        }
                    }
                }
            }
        } else {
            switch (gGameWork.mEntryStartStep) {
                case 0:
                    SetupSharedModel(GetEntryStartSharedModelIndex(0), 0);
                    gGameWork.mEntryStartStep++;
                    SetFaded(1);
                    PlayWaveKeepAlive(GetEntryStartWaveId(0), 100, 0, 64, 0xffff, 0);
                    break;
                case 1:
                    DrawSharedModel();
                    if (IsSharedModelDone() == TRUE) {
                        gGameWork.mEntryStartStep++;
                        SetupStageModels(gBattleView.mSide[gBattleView.mState.mFirstSide].mStageId);
                        SetFaded(1);
                    }
                    break;
                case 2:
                    DrawAnimEndButton();
                    active = 1;
                    gGameWork.mModel[0].mSignals |= 1;
                    DrawBattleModels();
                    if (gGameWork.mModel[0].mAnimEnded == TRUE ||
                        gTouchInput.mTrail.mTouchState.mButtonState == (TOUCH_RELEASED | 0x190)) {
                        SetupSharedModel(GetEntryStartSharedModelIndex(1), 0);
                        gGameWork.mEntryStartStep++;
                        SetFaded(1);
                        PlayWaveKeepAlive(GetEntryStartWaveId(1), 100, 0, 64, 0xffff, 0);
                    }
                    break;
                case 3:
                    DrawSharedModel();
                    if (IsSharedModelDone() == TRUE) {
                        gGameWork.mEntryStartStep++;
                        SetupStageModels(gBattleView.mSide[gBattleView.mState.mFirstSide ^ 1].mStageId);
                        SetFaded(1);
                    }
                    break;
                case 4:
                    DrawAnimEndButton();
                    active = 1;
                    gGameWork.mModel[0].mSignals |= 1;
                    DrawBattleModels();
                    if (gGameWork.mModel[0].mAnimEnded == TRUE ||
                        gTouchInput.mTrail.mTouchState.mButtonState == (TOUCH_RELEASED | 0x190)) {
                        gGameWork.mEntryStartStep = 6;
                        SetFaded(1);
                        if (gGameWork.mModel[0].mAnimEnded == TRUE ||
                            gTouchInput.mTrail.mTouchState.mButtonState == (TOUCH_RELEASED | 0x190)) {
                            gGameWork.mEntryStartDone = 0x4000;
                        }
                    }
                    break;
            }
        }
    } else {
        reg_G2S_DB_BLDCNT = 0x2848;
        reg_G2S_DB_BLDALPHA = active;
    }

    otherIndex = 0;
    for (i = 0; i < 2; i++) {
        for (j = 0; j < 3; j++) {
            flags = 0;
            if (j == gBattleView.mState.mPickIndices[i]) {
                info = &gBattleView.mSide[i];
                x = MapRangeFromZero(gGameWork.mBattleStateLevel, 0x4000, info->mBattleX, curX[i]);
                y = MapRangeFromZero(gGameWork.mBattleStateLevel, 0x4000, info->mBattleY, curY[i]);
                if (i == gBattleView.mState.mSubtractedSide ||
                    (gBattleView.mState.mChangeFrames[i] < 18 && gBattleView.mState.mTotalFell[i] == 1)) {
                    x += RandomRange(-2, 2);
                }
            } else {
                info = (i == 0) ? &gBattleSlotStages[j].mInfo : &gStageInfos[j];
                if (gBattleView.mSide[i].mOthersHalfSumAdded == FALSE) {
                    x = otherX0[otherIndex];
                    y = otherY0[otherIndex];
                    flags = (gGameWork.mEntryStartDone == 0x4000) ? 0x40000 : -1;
                } else {
                    x = otherX1[otherIndex];
                    y = otherY1[otherIndex];
                    flags = 0;
                }
                otherIndex++;
            }
            if (info->mValue > -5000) {
                DrawSprite(flags | (((i == 1) ? 0x10000 : 0) + 0x1089 + info->mStageId), x, y, 250, 2);
                DrawSprite(0x41088, x, y, 252, 2);
            }
            if (j == gBattleView.mState.mPickIndices[i]) {
                if (i == side && gGameWork.mEntryStartDone == 0x4000) {
                    int frame = (gSystemState.mElapsedFrames >> 2) & 7;
                    DrawSprite(frame + 0x11be + (i == 1) * 8, x, y, 251, 2);
                }
                if (gGameWork.mSideSprites[i].mEnded == 0) {
                    DrawSprite(UpdateSprite(&gGameWork.mSideSprites[i]), x, y, 240, 2);
                }
                *FormatDecimal(GetBattleTotal(info), numText) = 0;
                DrawText(x - 10, y - 40, gNumberFont0a82, numText, 0, 96, 0, 2);
                DrawSprite(info->mKind + 0x11a1, x - 10, y - 40, 240, 2);
                if (gBattleView.mState.mChangeFrames[i] < 18) {
                    DrawSprite(gBattleView.mState.mChangeFrames[i] / 3 + 0x11a7, x - 10, y - 40, 100, 2);
                }
            }
        }
        if (gBattleView.mState.mChangeFrames[i] < 18) {
            gBattleView.mState.mChangeFrames[i]++;
        }
    }

    info = &gBattleView.mSide[side];
    other = &gBattleView.mSide[side ^ 1];
    if (gGameWork.mSubtractStep == 0x4000) {
        int baseX = (side == 0) ? 100 : 0;
        DrawSprite(0xfeb, baseX + 78, 152, 150, 2);
        for (j = 0; j < 5; j++) {
            if (info->mTableEntryIds[j] >= 0) {
                int slotX = j * 26 + 24;
                GetTableEntrySpriteIds(info, info->mTableEntryIds[j], &iconA, &iconB);
                GetTableEntryInfoIds(info, info->mTableEntryIds[j], &baseId, &spriteA, &spriteB, &spriteC, &kind,
                                     &kindId);
                AddTouchButtonWithSounds(j, baseX + slotX, 141, 0, 0, 0x10b4, 0, (side == 0) ? 0x167 : 0);
                if (side == 0 || (gBattleView.mState.mEntryCursor == j && gGameWork.mEntryFrames > 10)) {
                    DrawSprite(iconA, baseX + slotX, 141, 148, 2);
                    DrawSprite(iconB, baseX + slotX + 8, 137, 146, 2);
                } else {
                    DrawSprite(0x1194, baseX + slotX, 141, 148, 2);
                }
                if (gBattleView.mState.mEntryCursor == j && info->mSkipEntry == FALSE) {
                    int panelX = MapRangeFromZero(gGameWork.mEntryPanelXLevel, 0x4000, -50, 53);
                    int panelY = MapRangeFromZero(gGameWork.mEntryPanelYLevel, 0x4000, 80, 0);
                    int textId0, textId1;
                    EaseLevel(&gGameWork.mEntryPanelXLevel, 4);
                    EaseLevel(&gGameWork.mEntryPanelYLevel, 4);
                    DrawSprite(UpdateSprite(&gGameWork.mSelectionSprite), baseX + slotX, 141, 147, 2);
                    DrawSprite(spriteA, panelX, 133, 150, 1);
                    DrawSprite(spriteB, panelX, 133, 140, 1);
                    panelX += 25;
                    DrawSprite(spriteC, panelX, 123, 130, 1);
                    DrawSprite(0x80113f, 5, panelY + 191, 250, 1);
                    if (kind == 14) {
                        textId0 = info->mKind + 184;
                        textId1 = info->mKind + 172;
                    } else if (kind == 15) {
                        textId0 = kindId + 190;
                        textId1 = kindId + 178;
                    } else {
                        textId0 = baseId + 138;
                        textId1 = baseId + 155;
                    }
                    DrawText(95, panelY + 147, gFont02f6, GetText(textId0), 0, 240, 16, 1);
                    panelY += 164;
                    DrawText(18, panelY, gFont0217, GetText(textId1), 0, 232, 10, 1);
                }
            }
        }
        if (gBattleView.mState.mModelsSetUpFor != side) {
            gBattleView.mState.mModelsSetUpFor = side;
            SetupStageModels(gBattleView.mSide[side].mStageId);
        }
        gGameWork.mModel[0].mSignals |= 4;
        DrawBattleModels();
        if (GetBattleTotal(info) <= 0 || GetBattleTotal(other) <= 0) {
            gGameWork.mBattleState = BATTLE_STATE_COMPARE;
            memset(&gGameWork.mBattleStateLevel, 0, 18);
        } else if (gBattleView.mState.mEntryTimer == 60) {
            if (side == 0) {
                int prev = gBattleView.mState.mEntryCursor;
                u32 touch = gTouchInput.mTrail.mTouchState.mButtonState;
                int pos = (u16) touch;
                if ((touch & TOUCH_PRESSED) && pos != 0xffff && pos < 200) {
                    gBattleView.mState.mEntryCursor = pos;
                }
                if (gSystemState.mKeysPressed & 0x10) {
                    do {
                        gBattleView.mState.mEntryCursor++;
                        if (gBattleView.mState.mEntryCursor == 5) {
                            gBattleView.mState.mEntryCursor = 0;
                        }
                    } while (info->mTableEntryIds[gBattleView.mState.mEntryCursor] == -1);
                } else if (gSystemState.mKeysPressed & 0x20) {
                    do {
                        gBattleView.mState.mEntryCursor--;
                        if (gBattleView.mState.mEntryCursor < 0) {
                            gBattleView.mState.mEntryCursor = 4;
                        }
                    } while (info->mTableEntryIds[gBattleView.mState.mEntryCursor] == -1);
                }
                if (prev != gBattleView.mState.mEntryCursor) {
                    gGameWork.mEntryPanelXLevel = 0;
                }
                if (gSystemState.mKeysPressed & 2) {
                    info->mSkipEntry = TRUE;
                }
            } else {
                gBattleView.mState.mEntryCursor = FindBestSide1Entry();
                if (gBattleView.mState.mEntryCursor < 0) {
                    info->mSkipEntry = TRUE;
                }
            }
            if (info->mTableEntryIds[gBattleView.mState.mEntryCursor] == -1) {
                gBattleView.mState.mEntryCursor++;
                if (gBattleView.mState.mEntryCursor == 5) {
                    gBattleView.mState.mEntryCursor = 0;
                }
            }
            if (IsEntryPickDone(info, side) == TRUE) {
                gBattleView.mState.mApplyDone = 0;
                if (info->mTableEntryIds[gBattleView.mState.mEntryCursor] >= 0 && info->mSkipEntry == FALSE) {
                    int oldA = GetBattleTotal(info);
                    int oldB = GetBattleTotal(other);
                    int newA, newB;
                    gBattleView.mApplySide = side;
                    gBattleView.mState.mTableEntryIndex =
                        FindTableEntryIndexUnbounded(info->mTableEntryIds[gBattleView.mState.mEntryCursor]);
                    ApplyTableEntry();
                    if (info->mStageIndex != -1 &&
                        GetTableEntryValue(FindTableEntryIndex(info->mTableEntryIds[gBattleView.mState.mEntryCursor]),
                                           9) == 1) {
                        gStages[info->mStageIndex].mInfo.mTableEntryIds[gBattleView.mState.mEntryCursor] = -1;
                    }
                    info->mTableEntryIds[gBattleView.mState.mEntryCursor] = -1;
                    newA = GetBattleTotal(info);
                    newB = GetBattleTotal(other);
                    info->mPrevBattleTotal = oldA;
                    other->mPrevBattleTotal = oldB;
                    if (oldA != newA) {
                        gBattleView.mState.mChangeFrames[side] = 0;
                        if (oldA < newA) {
                            gGameWork.mModel[0].mSignals |= 8;
                            gBattleView.mState.mTotalFell[side] = 0;
                            StartSprite(&gGameWork.mSideSprites[side], gSpriteScripts[32]);
                        } else {
                            gBattleView.mState.mTotalFell[side] = 1;
                            StartSprite(&gGameWork.mSideSprites[side], gSpriteScripts[info->mKind + 33]);
                        }
                    }
                    if (oldB != newB) {
                        gBattleView.mState.mChangeFrames[side ^ 1] = 0;
                        if (oldB < newB) {
                            gBattleView.mState.mTotalFell[side ^ 1] = 0;
                            StartSprite(&gGameWork.mSideSprites[side ^ 1], gSpriteScripts[32]);
                        } else {
                            gBattleView.mState.mTotalFell[side ^ 1] = 1;
                            StartSprite(&gGameWork.mSideSprites[side ^ 1], gSpriteScripts[other->mKind + 33]);
                        }
                    }
                }
                gGameWork.mEntryFrames = 0;
                gBattleView.mState.mEntryTimer = 59;
                info->mSkipEntry = FALSE;
            }
        } else if (gBattleView.mState.mEntryTimer == 0) {
            gBattleView.mState.mEntryPickCount++;
            if (gBattleView.mState.mEntryPickCount > 3) {
                gGameWork.mBattleState = BATTLE_STATE_COMPARE;
                memset(&gGameWork.mBattleStateLevel, 0, 18);
            }
            gBattleView.mState.mEntryCursor = 0;
            gBattleView.mState.mEntryTimer = 60;
        } else if (gBattleView.mModel[1].mId == 0) {
            gBattleView.mState.mEntryTimer--;
        }
        if (!((gBattleView.mState.mEntryPickCount ^ gBattleView.mState.mFirstSide) & 1) &&
            gBattleView.mState.mEntryTimer == 60 && gBattleView.mState.mEntryPickCount <= 3) {
            if (info->mTableEntryIds[gBattleView.mState.mEntryCursor] >= 0) {
                DrawConfirmButton();
            }
            AddTouchButtonWithSounds(201, 128, 179, 0, 0, 0x10b2, 0, 0x167);
            DrawSprite((gTouchInput.mTrail.mTouchState.mButtonState == (TOUCH_DOWN | 0xc9)) + 0x10b2, 128, 179, 142, 2);
            DrawText(128, 179, gFont02f6, GetText(61), 2, 250, 0, 2);
            if (gTouchInput.mTrail.mTouchState.mButtonState == (TOUCH_RELEASED | 0xc9)) {
                info->mSkipEntry = TRUE;
            }
        }
    }
    if (!(gGameWork.mEntryStartStep & 1) && (gGameWork.mSubtractStep == 0 || gGameWork.mSubtractStep == 0x4000)) {
        if (gBattleView.mState.mModelsSetUpFor == -1 && active == 0) {
            SetCameraFromMapEntries0And1();
        } else {
            SetCameraFromModel();
        }
        DrawMap(gMapState.mCamera.mPosGoal.x, gMapState.mCamera.mPosGoal.z);
    }
}

// One frame of the stage choice before a round. Brings in both sides' three stage panels and their values, and moves
// the cursor (picked panel, keys, or ComparePickIndicesWithBestPair's choice after a delay). Starts the round once
// both chosen stages are still in play and the choice is confirmed.
void UpdateBattleStagePick(void) {
    u8 xs[6] = {118, 168, 218, 29, 79, 129};
    u8 ys[6] = {177, 152, 127, 129, 104, 79};
    char text[8];
    int spriteIdBits;
    int selecting = FALSE;
    int i;
    int j;
    int move;
    StageInfo *info;

    if (gGameWork.mBattleStateLevel == 0) {
        memset(gGameWork.mSideListLevels, 0, 8);
        gBattleView.mState.mPickIndices[1] = 0;
        gBattleView.mState.mPickIndices[0] = gBattleView.mState.mPickIndices[1];
        gGameWork.mModel[1].mId = 0;
        gGameWork.mModel[0].mFlagBits |= 0x10;
        gBattleView.mState.mModelsSetUpFor = -2;
    }
    AddLevel(&gGameWork.mBattleStateLevel, 400);
    if (gGameWork.mBattleStateLevel == 0x4000) {
        AddLevel(&gGameWork.mBattleStateSecondLevel, 400);
        if (gGameWork.mBattleStateSecondLevel < 0x4000) {
            reg_G2S_DB_BLDALPHA = MapRangeFromZero(gGameWork.mBattleStateSecondLevel, 0x4000, 0, 16);
        } else {
            int level;
            EaseLevel(&gGameWork.mBlendLevel, 4);
            level = MapRangeFromZero(gGameWork.mBlendLevel, 0x4000, 0, 8);
            reg_G2S_DB_BLDCNT = 0x2840;
            reg_G2S_DB_BLDALPHA = (level << 8) + 16 - level;
            AddLevel(&gGameWork.mPairRightLevel, 800);
        }
    }
    if (gGameWork.mSideListLevels[0] == 0x4000) {
        AddLevel(&gGameWork.mPairLeftLevel, 800);
        if (gGameWork.mSideListLevels[1] == 0x4000) {
            AddLevel(&gGameWork.mSideListEndLevel, 800);
        }
    }
    DrawLevelSpritePairs(&gGameWork.mPairRightLevel, &gGameWork.mPairLeftLevel);
    if (gGameWork.mPairRightLevel == 0x4000) {
        for (i = 0; i < 2; i++) {
            if (i != 0 && gGameWork.mPairLeftLevel != 0x4000) {
                continue;
            }
            AddLevel(&gGameWork.mSideListLevels[i], 170);
            for (j = 0; j < 3; j++) {
                info = i == 0 ? &gBattleSlotStages[j].mInfo : &gStageInfos[j];
                if (GetValuePlusKindValue(info) > -5000) {
                    int x = xs[i * 3 + j];
                    int y = ys[i * 3 + j];
                    int levelTrim = (2 - j) * 1920;
                    if (gGameWork.mSideListLevels[0] >= j * 1920) {
                        int hit;
                        spriteIdBits = MapRangeFromZero(gGameWork.mSideListLevels[i] < 0x4000 - levelTrim
                                                            ? gGameWork.mSideListLevels[i]
                                                            : 0x4000 - levelTrim,
                                                        0x4000 - levelTrim, 0, 23);
                        if (gGameWork.mSideListLevels[i] < 0x4000) {
                            DrawSprite(spriteIdBits + 0x106a, x, y, 248, 2);
                        }
                        if (spriteIdBits >= 16) {
                            spriteIdBits =
                                (gGameWork.mBattleStateSecondLevel == 0x4000 ||
                                 (gBattleView.mState.mKeptSide == i && j == gBattleView.mState.mPickIndices[i]))
                                    ? 0
                                    : 0x40000;
                            AddTouchButtonWithSounds(j + 16 + i * 4, x, y, 0, 0, 0x1089, 0, 0x167);
                            DrawSprite(spriteIdBits | (info->mStageId + ((i == 1 ? 0x10000 : 0) + 0x1089)), x, y, 250,
                                       2);
                            DrawSprite(0x41088, x, y, 252, 2);
                            info->mBattleX = x;
                            info->mBattleY = y;
                            hit = FALSE;
                            if (i == 0) {
                                if (gGameWork.mBattleSlotFlags[j] & BATTLE_SLOT_GRADE_UP) {
                                    hit = TRUE;
                                }
                            } else {
                                int pickIndex = gBattleView.mState.mPickIndices[0];
                                if (!(gGameWork.mBattleSlotFlags[pickIndex] & BATTLE_SLOT_GRADE_UP) &&
                                    gBattleSlotStages[pickIndex].mInfo.mGrade < gStageInfos[j].mGrade) {
                                    hit = TRUE;
                                }
                            }
                            if (hit == TRUE) {
                                DrawSprite(MapRangeFromZero(gSystemState.mElapsedFrames & 31, 31, 0, 8) + 0x11ad,
                                           x + 22, y - 5, 230, 2);
                            }
                        }
                    }
                }
            }
        }
    }
    if (gBattleView.mState.mKindValueLevel > 0x3f6a && gBattleView.mState.mKindValueLevel < 0x4000) {
        gBattleView.mState.mChangeFrames[0] = 0;
    }
    AddLevel(&gBattleView.mState.mKindValueLevel, 150);
    for (j = 0; j < 2; j++) {
        for (i = 0; i < 3; i++) {
            int shownValue;
            info = j == 0 ? &gBattleSlotStages[i].mInfo : &gStageInfos[i];
            shownValue = GetValuePlusKindValue(info);
            shownValue -= MapRangeFromZero(gBattleView.mState.mKindValueLevel, 0x4000, info->mKindValue, 0);
            if (shownValue > -5000) {
                int x = MapRangeFromZero(gGameWork.mBattleStateLevel, 0x4000, info->mBattleX, xs[j * 3 + i]) - 10;
                int y = MapRangeFromZero(gGameWork.mBattleStateLevel, 0x4000, info->mBattleY, ys[j * 3 + i]) - 40;
                *FormatDecimal(shownValue, text) = 0;
                DrawText(x, y, gNumberFont0a82, text, 0, 96, 0, 2);
                DrawSprite(info->mKind + 0x11a1, x, y, 240, 2);
                if (gBattleView.mState.mChangeFrames[0] < 18 && info->mKindValue != 0) {
                    DrawSprite(gBattleView.mState.mChangeFrames[0] / 3 + 0x11a7, x, y, 100, 2);
                }
            }
        }
    }
    if (gBattleView.mState.mChangeFrames[0] < 18) {
        gBattleView.mState.mChangeFrames[0]++;
    }
    move = 0;
    if (gGameWork.mSideListLevels[1] == 0x4000) {
        DrawBattleStageInfo(gBattleView.mState.mPickSide == 0
                                ? &gBattleSlotStages[gBattleView.mState.mPickIndices[0]].mInfo
                                : &gStageInfos[gBattleView.mState.mPickIndices[1]]);
        selecting = TRUE;
        if (gBattleView.mState.mFirstSide == 0) {
            u32 pick = gTouchInput.mTrail.mTouchState.mButtonState;
            u16 keys;
            if ((pick & TOUCH_DOWN) && (u16) pick != 0xffff) {
                int buttonIndex = (u16) pick - 16;
                int col = buttonIndex % 4;
                int row = buttonIndex / 4;
                if (row < 2) {
                    gBattleView.mState.mPickSide = row;
                    gBattleView.mState.mPickIndices[gBattleView.mState.mPickSide] = col;
                }
            }
            keys = gSystemState.mKeysPressed;
            if (keys & 0x40) {
                if (gBattleView.mState.mPickSide == 0) {
                    gBattleView.mState.mPickSide = 1;
                }
            } else if (keys & 0x80) {
                if (gBattleView.mState.mPickSide == 1) {
                    gBattleView.mState.mPickSide = 0;
                }
            }
            if (keys & 0x10) {
                move = 1;
            } else if (keys & 0x20) {
                move = -1;
            } else if (keys & 1) {
                move = SELECT_CONFIRM;
            }
        } else if (gGameWork.mSubtractStep < 60) {
            gGameWork.mSubtractStep++;
        } else {
            int pickResult = ComparePickIndicesWithBestPair();
            move = 1;
            if (pickResult & 1) {
                gBattleView.mState.mPickSide = 0;
            } else if (pickResult & 2) {
                gBattleView.mState.mPickSide = 1;
            } else {
                move = SELECT_CONFIRM;
            }
            gGameWork.mSubtractStep = 0;
        }
    }
    if (move != 0 && move != SELECT_CONFIRM) {
        do {
            int pickIndex;
            j = gBattleView.mState.mPickSide;
            gBattleView.mState.mPickIndices[j] = move + gBattleView.mState.mPickIndices[j];
            if (gBattleView.mState.mPickIndices[j] > 2) {
                gBattleView.mState.mPickIndices[j] = 0;
            } else if (gBattleView.mState.mPickIndices[j] < 0) {
                gBattleView.mState.mPickIndices[j] = 2;
            }
            pickIndex = gBattleView.mState.mPickIndices[j];
            info = j == 0 ? &gBattleSlotStages[pickIndex].mInfo : &gStageInfos[pickIndex];
        } while (GetValuePlusKindValue(info) <= -5000);
    }
    if (gGameWork.mSideListLevels[1] == 0x4000) {
        for (j = 0; j < 2; j++) {
            int pickIndex;
            int yi;
            int hi;
            for (;;) {
                pickIndex = gBattleView.mState.mPickIndices[j];
                if (GetValuePlusKindValue(j == 0 ? &gBattleSlotStages[pickIndex].mInfo : &gStageInfos[pickIndex]) >
                    -5000) {
                    break;
                }
                gBattleView.mState.mPickIndices[j]++;
                if (gBattleView.mState.mPickIndices[j] > 2) {
                    gBattleView.mState.mPickIndices[j] = 0;
                }
            }
            spriteIdBits = j == gBattleView.mState.mPickSide ? (gSystemState.mElapsedFrames >> 2) & 7 : 0;
            yi = j == 0 ? pickIndex : pickIndex + 3;
            hi = j == 1 ? 1 : 0;
            DrawSprite(spriteIdBits + (hi * 8 + 0x11be), xs[j == 0 ? pickIndex : pickIndex + 3], ys[yi], 251, 2);
        }
        if (move == SELECT_CONFIRM || gTouchInput.mTrail.mTouchState.mButtonState == (TOUCH_RELEASED | 0xc8)) {
            if (gBattleSlotStages[gBattleView.mState.mPickIndices[0]].mInfo.mValue > -5000 &&
                gStageInfos[gBattleView.mState.mPickIndices[1]].mValue > -5000) {
                gGameWork.mBattleState = BATTLE_STATE_ENTRY_PICK;
                gBattleView.mState.mChangeFrames[1] = 0xff;
                gBattleView.mState.mChangeFrames[0] = gBattleView.mState.mChangeFrames[1];
                gBattleView.mState.mEntryCursor = 0;
                gBattleView.mState.mEntryPickCount = 0;
                gBattleView.mState.mEntryTimer = 60;
                gBattleView.mState.mSubtractedSide = -1;
                gBattleView.mState.mModelsSetUpFor = -1;
                gBattleView.mState.mTotalFell[1] = 0;
                gBattleView.mState.mTotalFell[0] = gBattleView.mState.mTotalFell[1];
                SetupBattleSides(gBattleView.mState.mPickIndices[0], gBattleView.mState.mPickIndices[1]);
                memset(&gGameWork.mBattleStateLevel, 0, 18);
                FreeVramBanks(VRAM_USE_IMAGE_LAYER1);
                InitGxPool(0x1c7, 0x1c6, 0x100, 16);
                return;
            }
        }
        if (gBattleView.mState.mFirstSide == 0) {
            DrawConfirmButton();
        }
        gGameWork.mModel[0].mSignals |= 4;
    } else {
        gGameWork.mModel[0].mSignals |= 1;
    }
    {
        int cur = gBattleView.mState.mPickSide;
        int pickIndex = gBattleView.mState.mPickIndices[cur];
        u8 id = cur == 1 ? gStageInfos[pickIndex].mStageId : gBattleSlotStages[pickIndex].mInfo.mStageId;
        if (gBattleView.mState.mModelsSetUpFor != id) {
            SetupStageModels(id);
            gGameWork.mModel[0].mFlagBits |= 0x80;
            gGameWork.mModel[0].mFlagBits |= 0x20;
            if (gBattleView.mState.mModelsSetUpFor == -2) {
                StartBattleViewModel(1);
            }
            gBattleView.mState.mModelsSetUpFor = id;
        }
    }
    if (selecting == FALSE) {
        SetCameraFromMapEntries0And2();
        gMapState.mCamera.mEaseShift = 4;
        UpdateBattleViewModel();
    } else {
        SetCameraFromModel();
        DrawBattleModels();
    }
    DrawMap(gMapState.mCamera.mPosGoal.x, gMapState.mCamera.mPosGoal.z);
}

void UpdateBattleKindValues(void) {
    char text[8];
    int i;
    int j;
    int side;
    int from;
    int base = gBattleView.mState.mKindValueRow * 7;
    int kind;
    int otherSide;
    int value;
    DrawLevelSpritePairs(&gGameWork.mPairRightLevel, &gGameWork.mPairLeftLevel);
    if (gGameWork.mPairRightLevel == 0) {
        gBattleView.mState.mChangeFrames[0] = 0xff;
    }
    if (gGameWork.mBattleStateLevel == 0) {
        DrawSprite(0x8011d0, 128, 36, 200, 1);
        DrawText(128, 36, gFont02f6, GetText(68), 2, 240, 16, 1);
        for (j = 0; j < 3; j++) {
            for (i = 0; i < 2; i++) {
                kind = j * 2 + i;
                value = GetFileValue(0x1e7, kind + 3 + base);
                DrawSprite(0x11ce, i * 110 + 67, j * 34 + 76, 210, 1);
                DrawSprite(kind + 0xebe, i * 110 + 46, j * 34 + 71, 200, 1);
                *FormatDecimal(value, text) = 0;
                DrawText(i * 110 + 67, j * 34 + 76, gFont0751, text, 0, 250, 100, 1);
            }
        }
        SetCameraFromMapEntries0And1();
        DrawMap(gMapState.mCamera.mPosGoal.x, gMapState.mCamera.mPosGoal.z);
        DrawSprite(0xec4, 128, 45, 100, 2);
        DrawSprite(0x11cf, 127, 153, 200, 2);
        DrawText(127, 153, gFont02f6, GetText(69), 2, 240, 16, 2);
        DrawConfirmButton();
        EaseLevel(&gGameWork.mPairRightLevel, 4);
        EaseLevel(&gGameWork.mPairLeftLevel, 4);
        EaseLevel(&gGameWork.mBattleStateSecondLevel, 4);
    } else {
        DrawSharedModel();
        EaseLevel(&gGameWork.mPairRightLevel, -8);
        EaseLevel(&gGameWork.mPairLeftLevel, -8);
    }
    side = 0;
    {
        s16 start[2] = {-5000, 5256};
        u8 end[2] = {39, 196};
        s8 step[2] = {10, -10};
        for (; side < 2; side++) {
            otherSide = 1 - side;
            from = start[otherSide];
            for (i = 0; i < 3; i++) {
                StageInfo *info = (side == 0) ? &gBattleSlotStages[2 - i].mInfo : &gStageInfos[2 - i];
                if (GetValuePlusKindValue(info) > -5000) {
                    int x = MapRange(gGameWork.mBattleStateSecondLevel, 0, 0x4000, from,
                                     end[otherSide] + i * step[otherSide]);
                    int y = i * 20 + 70;
                    info->mBattleX = x + 10;
                    info->mBattleY = y + 40;
                    *FormatDecimal(GetValuePlusKindValue(info), text) = 0;
                    DrawSprite(info->mKind + 0x11a1, x, y, 150, 2);
                    DrawText(x, y, gNumberFont0a82, text, 0, 96, 0, 2);
                }
            }
        }
    }
    if (gGameWork.mBattleStateLevel == 0) {
        if ((gSystemState.mKeysPressed & 1) || gTouchInput.mTrail.mTouchState.mButtonState == (TOUCH_RELEASED | 0xc8)) {
            SetFaded(1);
            ResetTexCache();
            SetupSharedModel(GetNodeValue(gGameWork.mSelectedNodeIndex, 7) + 19, 0);
            PlayWaveKeepAlive(91, 100, 0, 64, 0xffff, 0);
            gGameWork.mBattleStateLevel = 1;
        }
    } else if (IsSharedModelDone() == TRUE) {
        int id;
        SetFaded(1);
        gGameWork.mBattleState = BATTLE_STATE_STAGE_PICK;
        gGameWork.mPairRightLevel = 0;
        gGameWork.mPairLeftLevel = 0;
        gBattleView.mState.mPickSide = 0;
        gBattleView.mState.mFirstSide = 0;
        gBattleView.mState.mModelsSetUpFor = -1;
        id = GetNodeValue(gGameWork.mSelectedNodeIndex, 14);
        memset(&gGameWork.mBattleStateLevel, 0, 18);
        reg_G2S_DB_BLDCNT = 0x2848;
        reg_G2S_DB_BLDALPHA = 0;
        *(vu16 *) 0x05000400 = 0;
        LoadImage(id + 0xf59, 2);
        LoadKindValues();
    }
}
