#include <nitro/os.h>
#include <Main/System/random_angle.h>
#include <Main/Scene/stage_data.h>
#include <Main/System/state_flow.h>
#include <Main/System/prompt_screen.h>
#include <Main/Scene/battle_screen.h>
#include <Main/Scene/stage_info_panel.h>
#include <Main/Scene/stage_progress.h>
#include <Main/Scene/stage_map_menu.h>
#include <Main/Graphics/sprite_slots.h>
#include <Main/Graphics/text_draw.h>
#include <Main/Sound/wave_player.h>
#include <Main/clib.h>

// The three slot positions, in the order SetupNodeStageInfos and FillEmptySlots walk them.
const u8 gSlotOrder[3] = {1, 0, 2};

void UpdateProgress(void) {
    StageRec *rec;
    int stage = gGameWork.mSelectedStageIndex;
    int idx;

    if (stage != -1) {
        rec = &gStages[stage];
    } else {
        rec = NULL;
    }
    switch ((u32) gGameWork.mProgressState) {
        case 0:
            break;
        case 1:
            if (GetState() == GAME_STATE_STAGE_MAP && gGameWork.mPanelState <= 1) {
                gGameWork.mProgressState = 2;
                StartPrompt(1, 10);
                SetTextAndImage(0x4c, 2, 0x1e0);
            }
            break;
        case 2:
            if (GetState() == GAME_STATE_STAGE_MAP && gGameWork.mSelectedStageIndex == 0) {
                gGameWork.mProgressState = 3;
                SetTextAndImage(0x54, 1, 0x1e0);
                rec->mSpriteShown = TRUE;
            }
            break;
        case 3:
            if (GetState() == GAME_STATE_STAGE_MAP && gGameWork.mPercentObjectRemoved != FALSE) {
                gGameWork.mProgressState = 4;
                SetTextAndImage(0x55, 1, 0x1e0);
            }
            break;
        case 4:
            if (GetState() == GAME_STATE_STAGE_MAP && gStages[0].mPolygonGroupIndex == gStages[0].mInfo.mKind) {
                gGameWork.mProgressState = 5;
                gGameWork.mButton0aDrawState = 2;
                SetTextAndImage(0x4d, 1, 0x1e0);
            }
            break;
        case 5:
            if (GetState() == GAME_STATE_STAGE_MAP) {
                u8 panelState = gGameWork.mPanelState;
                if (panelState == 6 || panelState == 7 || panelState == 8 || panelState == 3) {
                    gGameWork.mButton0aDrawState = 1;
                    gGameWork.mProgressState = 6;
                }
            }
            break;
        case 6:
            if (GetState() == GAME_STATE_STAGE_MAP && gGameWork.mPanelState <= 1) {
                gGameWork.mProgressState = 7;
                SetTextAndImage(0x56, 1, 0x1e0);
            }
            break;
        case 7:
            if (GetState() == GAME_STATE_STAGE_MAP && gGameWork.mPanelState <= 2 &&
                gStages[0].mInfo.mPercent == STAGE_PERCENT_MAX && gGameWork.mTextId == -1) {
                gGameWork.mProgressState = 8;
                gGameWork.mButton0cDrawState = 2;
                gGameWork.mSelectedStageIndex = 0;
                gGameWork.mPanelState = 1;
                SetTextAndImage(0x4f, 1, 0x1e0);
            }
            break;
        case 8:
            if (GetState() == GAME_STATE_MODE_SELECT) {
                gGameWork.mProgressState = 9;
                StartPrompt(0x27, 13);
            }
            break;
        case 9:
            if (GetState() == GAME_STATE_MAP_OBJECT_MODE) {
                gGameWork.mProgressState = 10;
                gGameWork.mButton0cDrawState = 1;
            }
            break;
        case 10:
            if (GetState() == GAME_STATE_STAGE_MAP) {
                gGameWork.mProgressState = 11;
                gGameWork.mButton0dDrawState = 2;
                StartPrompt(2, 10);
                SetTextAndImage(0x4e, 1, 0x1e0);
            }
            break;
        case 11:
            if (GetState() == GAME_STATE_MAP_MENU) {
                gGameWork.mProgressState = 12;
                StartPrompt(4, 6);
            }
            break;
        case 12:
            if (GetState() == GAME_STATE_STAGE_MAP && gGameWork.mPanelState <= 1 && gGameWork.mReachedNodeIndex == 1) {
                gGameWork.mProgressState = 13;
                gGameWork.mButton0dDrawState = 0;
                SetTextAndImage(0x57, 1, 0x1e0);
            }
            break;
        case 13:
            idx = FindStage(STAGE_LIST_RECS, 0x12);
            if (idx == -1) {
                OS_Terminate();
            }
            if (GetState() == GAME_STATE_STAGE_MAP && gStages[idx].mPolygonGroupIndex == gStages[idx].mInfo.mKind) {
                gGameWork.mProgressState = 14;
                SetTextAndImage(0x56, 1, 0x1e0);
            }
            break;
        case 14:
            idx = FindStage(STAGE_LIST_RECS, 0x12);
            if (idx == -1) {
                OS_Terminate();
            }
            if (GetState() == GAME_STATE_STAGE_MAP && gGameWork.mPanelState <= 2 &&
                gStages[idx].mInfo.mPercent == STAGE_PERCENT_MAX && gGameWork.mTextId == -1) {
                gGameWork.mProgressState = 15;
                gGameWork.mButton0cDrawState = 2;
                gGameWork.mSelectedStageIndex = idx;
                gGameWork.mPanelState = 1;
                SetTextAndImage(0x58, 1, 0x1e0);
            }
            break;
        case 15:
            idx = FindStage(STAGE_LIST_RECS, 0x12);
            if (idx == -1) {
                OS_Terminate();
            }
            if ((GetState() == GAME_STATE_MAP_OBJECT_MODE || GetState() == GAME_STATE_PARTICLE_GAME) &&
                gGameWork.mSelectedStageIndex == idx) {
                gGameWork.mProgressState = 16;
                gGameWork.mButton0cDrawState = 1;
                gGameWork.mButton0dDrawState = 2;
                SetTextAndImage(0x4e, 1, 0x1e0);
            }
            break;
        case 16:
            if (GetState() == GAME_STATE_STAGE_MAP && gGameWork.mPanelState <= 1 && gGameWork.mReachedNodeIndex == 2) {
                gGameWork.mProgressState = 17;
                gGameWork.mButton0dDrawState = 0;
                gGameWork.mButton0bDrawState = 2;
                SetTextAndImage(0x50, 1, 0x1e0);
            }
            break;
        case 17:
            if (GetState() == GAME_STATE_SLOT_SCREEN) {
                gGameWork.mProgressState = 99;
                gGameWork.mButton0aDrawState = 1;
                gGameWork.mButton0cDrawState = 1;
                gGameWork.mButton0dDrawState = 1;
                gGameWork.mButton0bDrawState = 1;
                StartPrompt(0x2d, 9);
                SetTextAndImage(-1, 0, 0);
            }
            break;
        case 98:
            gGameWork.mButton0aDrawState = 1;
            gGameWork.mButton0cDrawState = 1;
            gGameWork.mButton0dDrawState = 1;
            gGameWork.mButton0bDrawState = 1;
            gGameWork.mProgressState = 99;
            SetTextAndImage(-1, 0, 0);
            break;
        case 99:
            break;
    }
}

// TRUE when the node under the cursor (mSelectedNodeIndex) is the furthest reached one; FALSE once mLastNodeDone is
// set.
BOOL IsReachedNodeSelected(void) {
    if (gGameWork.mSelectedNodeIndex == -1) {
        OS_Terminate();
    }
    if (gGameWork.mSelectedNodeIndex == gGameWork.mReachedNodeIndex && gGameWork.mLastNodeDone == FALSE) {
        return TRUE;
    }
    return FALSE;
}

void UpdateNodeState(void) {
    switch (gGameWork.mNodeState) {
        case 0:
            break;
        case 1:
            if (GetStateFlag() == 1) {
                if (IsReachedNodeSelected() == TRUE) {
                    int sel;
                    gGameWork.mNodeState = 2;
                    sel = GetNodeValue(gGameWork.mSelectedNodeIndex, 3);
                    SetupNodeStageInfos(gGameWork.mSelectedNodeIndex, 0);
                    StartPrompt(sel, 0x13);
                } else {
                    int sel;
                    gGameWork.mNodeState = 2;
                    sel = GetNodeValue(gGameWork.mSelectedNodeIndex, 5);
                    SetupNodeStageInfos(gGameWork.mSelectedNodeIndex, 1);
                    StartPrompt(sel, 0x13);
                }
            }
            break;
        case 2:
            if (GetStateFlag() == 1) {
                if (IsReachedNodeSelected() == TRUE) {
                    gGameWork.mNodeState = 0;
                    if (IsStageInfosOutClear() == FALSE) {
                        SetRandomStageSpritesAddPercent();
                        ApplyBattleSlotFlagsAndSetNodeStages(gGameWork.mSelectedNodeIndex, 3);
                        PushState(GAME_STATE_SLOT_NODE_STAGES);
                        PopState();
                    } else {
                        SetRandomStageSpritesAddPercent();
                        ApplyBattleSlotFlagsAndSetNodeStages(gGameWork.mSelectedNodeIndex, 1);
                        PushState(GAME_STATE_SLOT_NODE_STAGES);
                        PopState();
                    }
                } else {
                    gGameWork.mNodeState = 0;
                    IsStageInfosOutClear();
                    SetRandomStageSpritesAddPercent();
                    ApplyBattleSlotFlagsAndSetNodeStages(gGameWork.mSelectedNodeIndex, 1);
                    PushState(GAME_STATE_SLOT_NODE_STAGES);
                    PopState();
                }
            }
            break;
    }
}

// Refills the StageInfo list (gStageInfos) with the three stage ids of the selected node (GetSelectedNodeStageId).
// node is only range-checked; mode is unused.
void SetupNodeStageInfos(u32 node, int mode) {
    int i;

    if (node >= MAP_NODE_COUNT) {
        OS_Terminate();
    }
    gGameWork.mStageInfoCount = 0;
    for (i = 0; i < STAGE_SLOT_COUNT; i++) {
        AddStage(STAGE_LIST_INFOS, GetSelectedNodeStageId(gSlotOrder[i]));
    }
}

// With flags bit 0, applies the battle's slot flags to each slot's stage. BATTLE_SLOT_GRADE_UP raises the grade by
// one, and a stage that was picked loses 10 percent when BATTLE_SLOT_KEPT is set, else 30.
// Then empties mNodeStages and, with flags bit 1, refills it with the node's stages (node values 15..17 that are not
// -1), each found in the stage list or added to it. The first one added becomes the selected stage if none is
// selected.
void ApplyBattleSlotFlagsAndSetNodeStages(int node, int flags) {
    int i;

    if (flags & 1) {
        for (i = 0; i < STAGE_SLOT_COUNT; i++) {
            StageRec *rec = GetSlotStage(i);
            if (rec != NULL) {
                if (gGameWork.mBattleSlotFlags[i] & BATTLE_SLOT_GRADE_UP) {
                    AddGrade(rec, 1);
                }
                if (!(gGameWork.mBattleSlotFlags[i] & BATTLE_SLOT_NOT_PICKED)) {
                    if (gGameWork.mBattleSlotFlags[i] & BATTLE_SLOT_KEPT) {
                        AddPercent(rec, -10, 0, 0);
                    } else {
                        AddPercent(rec, -30, 0, 0);
                    }
                }
            }
        }
    }
    gGameWork.mNodeStageCount = 0;
    if (flags & 2) {
        for (i = 0; i < 3; i++) {
            int sel = GetNodeValue(node, i + 15);
            if (sel != -1) {
                int found = FindStage(STAGE_LIST_RECS, sel);
                if (found == -1) {
                    int stageIndex = AddStage(STAGE_LIST_RECS, sel);
                    gGameWork.mNodeStages[gGameWork.mNodeStageCount++] = stageIndex;
                    if (gGameWork.mSelectedStageIndex == -1) {
                        gGameWork.mSelectedStageIndex = stageIndex;
                        gGameWork.mSelectionSignalPending = TRUE;
                    }
                } else {
                    gGameWork.mNodeStages[gGameWork.mNodeStageCount++] = found;
                }
            }
        }
    }
}

// Gives every stage a new random mInfo.mStageSprite (SetRandomStageSprite) and 10 percent more if it is not in a slot.
void SetRandomStageSpritesAddPercent(void) {
    int i;
    StageRec *rec;

    for (i = 0; i < gGameWork.mStageCount; i++) {
        rec = &gStages[i];
        SetRandomStageSprite(&rec->mInfo);
        if (rec->mInSlot == FALSE) {
            AddPercent(rec, 10, 0, 0);
        }
    }
}

void LoadStageInfo(StageInfo *info) {
    int base = info->mStageId * STAGE_TABLE_ROW_SIZE;

    info->mKind = GetFileValue(STAGE_TABLE_FILE, base + STAGE_COLUMN_KIND);
    info->mPercent = GetFileValue(STAGE_TABLE_FILE, base + STAGE_COLUMN_PERCENT);
    info->mGrade = GetFileValue(STAGE_TABLE_FILE, base + STAGE_COLUMN_GRADE);
    info->mValue = GetFileValue(STAGE_TABLE_FILE, base + STAGE_COLUMN_VALUE);
    if (info->mKind >= 6) {
        OS_Terminate();
    }
    info->mUnk_14 = 0;
    info->mUnk_00 = 10;
    info->mUnk_02 = 11;
    info->mTableEntryIds[0] = GetFileValue(STAGE_TABLE_FILE, base + 0x17);
    info->mTableEntryIds[1] = GetFileValue(STAGE_TABLE_FILE, base + 0x18);
    info->mTableEntryIds[2] = GetFileValue(STAGE_TABLE_FILE, base + 0x19);
    info->mTableEntryIds[3] = GetFileValue(STAGE_TABLE_FILE, base + 0x1a);
    info->mTableEntryIds[4] = GetFileValue(STAGE_TABLE_FILE, base + 0x1b);
    SetRandomStageSprite(info);
}

// Sets mStageSprite to a random value 0..3.
void SetRandomStageSprite(StageInfo *info) {
    info->mStageSprite = NextRandom() & 3;
}

// Sets mStageSprite to a random value 0..3 other than its current one (adds 1..3, modulo 4).
void SetOtherStageSprite(StageInfo *info) {
    u32 extraStep = NextRandom() % 3;
    info->mStageSprite = (info->mStageSprite + 1 + extraStep) & 3;
}

// Each of the five mTableEntryIds values that is -1 gets an entry id from PickWeightedTableEntry; -2 becomes -1.
void PickTableEntries(StageInfo *info) {
    int i;

    for (i = 0; i < STAGE_ENTRY_COUNT; i++) {
        if (info->mTableEntryIds[i] == -1) {
            info->mTableEntryIds[i] = PickWeightedTableEntry(info);
        } else if (info->mTableEntryIds[i] == -2) {
            info->mTableEntryIds[i] = -1;
        }
    }
}

int PickWeightedTableEntry(StageInfo *info) {
    int i;
    int ok = FALSE;
    int row;
    int off;
    u32 roll;

    if (info->mGrade >= 1 && info->mGrade <= STAGE_GRADE_MAX) {
        ok = TRUE;
    }
    if (!ok) {
        OS_Terminate();
    }
    row = info->mGrade + 9;
    roll = NextRandom() % 10000;
    i = 0;
    off = 0;
    do {
        if (GetFileValue(0x1d9, row + off) >= roll) {
            break;
        }
        i++;
        off += 20;
    } while (i < 100);
    if (i == 100) {
        OS_Terminate();
    }
    return GetFileValue(0x1d9, i * 20 + 2);
}

static void InitStage(int index, int id);
static void InitStageInfo(int index, int id);

// Clears both stage lists and adds stage ids 3, 4 and 5 to the StageInfo list. Only when readingSave is 0, also adds
// stage id 0x19 to the StageRec list.
void ResetStages(int readingSave) {
    memset(gStages, 0, (STAGE_MAX * sizeof(StageRec)));
    memset(gStageInfos, 0, sizeof(gStageInfos));
    gGameWork.mStageCount = 0;
    gGameWork.mStageInfoCount = gGameWork.mStageCount;
    AddStage(STAGE_LIST_INFOS, 3);
    AddStage(STAGE_LIST_INFOS, 4);
    AddStage(STAGE_LIST_INFOS, 5);
    if (readingSave == 0) {
        AddStage(STAGE_LIST_RECS, 0x19);
    }
}

// Appends stage id to a list and returns its index. List 0: a StageRec in gStages (mStageCount). List 1: a StageInfo
// in gStageInfos (mStageInfoCount, at most 3).
int AddStage(int list, int id) {
    int slot;

    if (id >= STAGE_MAX) {
        OS_Terminate();
    }
    switch (list) {
        case STAGE_LIST_RECS:
            if (gGameWork.mStageCount >= STAGE_MAX) {
                OS_Terminate();
            }
            slot = gGameWork.mStageCount++;
            InitStage(slot, id);
            break;
        case STAGE_LIST_INFOS:
            if (gGameWork.mStageInfoCount >= STAGE_INFO_MAX) {
                OS_Terminate();
            }
            slot = gGameWork.mStageInfoCount++;
            InitStageInfo(slot, id);
            break;
        default:
            if (list != STAGE_LIST_RECS && list != STAGE_LIST_INFOS) {
                OS_Terminate();
            }
            break;
    }
    return slot;
}

static void InitStage(int index, int id) {
    StageRec *rec;

    if (index >= STAGE_MAX) {
        OS_Terminate();
    }
    if (index >= gGameWork.mStageCount) {
        OS_Terminate();
    }
    rec = &gStages[index];
    memset(rec, 0, sizeof(StageRec));
    rec->mPolygonGroupIndex = 99;
    rec->mInfo.mStageId = id;
    LoadStageInfo(&rec->mInfo);
    PickTableEntries(&rec->mInfo);
    rec->mStoredOffsetX = rec->mNoStoredOffset = rec->mStoredOffsetZ = -1;
}

static void InitStageInfo(int index, int id) {
    StageInfo *info;

    if (index >= STAGE_INFO_MAX) {
        OS_Terminate();
    }
    if (index >= gGameWork.mStageInfoCount) {
        OS_Terminate();
    }
    info = &gStageInfos[index];
    // The original clears 0x230 bytes, a StageRec's size, from this StageInfo.
    memset(info, 0, sizeof(StageRec));
    if (id != -1) {
        info->mStageId = id;
        LoadStageInfo(info);
        PickTableEntries(info);
    } else {
        info->mValue = -9999;
    }
}

int FindStage(int list, int id) {
    int i;
    u8 count;
    int stageId;

    if ((u32) id >= STAGE_MAX) {
        OS_Terminate();
    }
    switch (list) {
        case STAGE_LIST_RECS:
            count = gGameWork.mStageCount;
            for (i = 0; i < count; i++) {
                stageId = gStages[i].mInfo.mStageId;
                if (stageId == id) {
                    break;
                }
            }
            if (i == count) {
                i = -1;
            }
            break;
        case STAGE_LIST_INFOS:
            count = gGameWork.mStageInfoCount;
            for (i = 0; i < count; i++) {
                stageId = gStageInfos[i].mStageId;
                if (stageId == id) {
                    break;
                }
            }
            if (i == count) {
                i = -1;
            }
            break;
        default:
            if (list != STAGE_LIST_RECS && list != STAGE_LIST_INFOS) {
                OS_Terminate();
            }
            break;
    }
    return i;
}

BOOL AddValue(StageRec *rec, int delta) {
    StageInfo *info = &rec->mInfo;
    int low;
    int high;

    low = GetFileValue(STAGE_TABLE_FILE, info->mGrade + (info->mStageId * STAGE_TABLE_ROW_SIZE + 4));
    high = GetFileValue(STAGE_TABLE_FILE, info->mGrade + (info->mStageId * STAGE_TABLE_ROW_SIZE + 5));
    info->mValue += delta;
    if (delta > 0 && info->mValue > high) {
        info->mValue = high;
        return TRUE;
    }
    if (delta < 0 && info->mValue < low) {
        info->mValue = low;
        return TRUE;
    }
    return FALSE;
}

// Adds amount to the stage's percent, clamped to 0..100 (TRUE when clamped); reaching 100 clears mSpriteShown.
BOOL AddPercent(StageRec *rec, int amount, int playSound, int addObjSlot) {
    StageInfo *info = &rec->mInfo;
    int value = info->mPercent;

    if (playSound != 0 && amount > 0) {
        PlayWaveKeepAlive(0xe8, 100, 0, 0x40, 0xffff, 0);
    }
    if (addObjSlot != 0 && amount > 0 && gGameWork.mSelectedStageIndex != -1) {
        AddAnimObjSlotEx(0x1e, 0, PercentToX(value), 0x5e, 0, 0, 0x3c, 2);
    }
    value += amount;
    rec->mSpriteShown = value >= STAGE_PERCENT_MAX ? FALSE : rec->mSpriteShown;
    if (value > STAGE_PERCENT_MAX) {
        info->mPercent = STAGE_PERCENT_MAX;
        return TRUE;
    }
    if (value < 0) {
        info->mPercent = 0;
        return TRUE;
    }
    info->mPercent = value;
    return FALSE;
}

BOOL AddGrade(StageRec *rec, int delta) {
    StageInfo *info = &rec->mInfo;

    info->mGrade += delta;
    if (info->mGrade > STAGE_GRADE_MAX) {
        info->mGrade = STAGE_GRADE_MAX;
        return TRUE;
    }
    return FALSE;
}

BOOL IsValueAtMax(StageInfo *info) {
    if (info->mValue >= GetFileValue(STAGE_TABLE_FILE, info->mGrade + (info->mStageId * STAGE_TABLE_ROW_SIZE + 5))) {
        return TRUE;
    }
    return FALSE;
}

void ResetSlots(int readingSave) {
    int i;

    for (i = 0; i < STAGE_SLOT_COUNT; i++) {
        gGameWork.mSlotStages[i] = -1;
    }
    gGameWork.mUnslottedVisible = FALSE;
    gGameWork.mSelectedSlotIndex = 0;
}

// Puts stage index stage (-1 for none) into slot and clears mInSlot of the stage it replaces. Returns that stage's
// index (-1 for none).
int SetSlotStage(int slot, int stage) {
    int old;
    StageRec *rec;

    if ((u32) slot >= STAGE_SLOT_COUNT) {
        OS_Terminate();
    }
    if (stage >= STAGE_MAX) {
        OS_Terminate();
    }
    old = gGameWork.mSlotStages[slot];
    if (old != -1) {
        if (old >= STAGE_MAX) {
            OS_Terminate();
        }
        rec = &gStages[old];
        rec->mInSlot = FALSE;
    }
    if (stage != -1) {
        if (stage >= gGameWork.mStageCount) {
            OS_Terminate();
        }
        gGameWork.mSlotStages[slot] = stage;
        rec = &gStages[stage];
        rec->mInSlot = TRUE;
    } else {
        gGameWork.mSlotStages[slot] = -1;
    }
    return old;
}

StageRec *GetSlotStage(int slot) {
    int stage;

    if ((u32) slot >= STAGE_SLOT_COUNT) {
        OS_Terminate();
    }
    stage = gGameWork.mSlotStages[slot];
    if (stage >= STAGE_MAX) {
        OS_Terminate();
    }
    if (stage == -1) {
        return NULL;
    }
    return &gStages[stage];
}

int FindStageSlot(int stage) {
    int i;

    if (stage < 0) {
        OS_Terminate();
    }
    for (i = 0; i < STAGE_SLOT_COUNT; i++) {
        if (stage == gGameWork.mSlotStages[i]) {
            return i;
        }
    }
    return -1;
}

// Fills each empty slot with a stage that is in no slot, if there is one. Each SetSlotStage call frees the stage it
// replaces, so the slot ends with the last such stage in index order.
void FillEmptySlots(void) {
    int i;
    int j;
    u8 stage;

    for (i = 0; i < STAGE_SLOT_COUNT; i++) {
        stage = gSlotOrder[i];
        if (GetSlotStage(stage) == NULL) {
            for (j = 0; j < gGameWork.mStageCount; j++) {
                if (gStages[j].mInSlot == FALSE) {
                    SetSlotStage(stage, j);
                }
            }
        }
    }
}

int FindFirstUnslottedStage(void) {
    int i;

    for (i = 0; i < gGameWork.mStageCount; i++) {
        if (gStages[i].mInSlot == FALSE) {
            return i;
        }
    }
    return -1;
}

int FindNextUnslottedStage(int stage) {
    int i;

    if (stage < 0) {
        OS_Terminate();
    }
    for (i = stage + 1; i < gGameWork.mStageCount; i++) {
        if (gStages[i].mInSlot == FALSE) {
            return i;
        }
    }
    return FindFirstUnslottedStage();
}

int FindLastUnslottedStage(void) {
    int i;

    for (i = gGameWork.mStageCount - 1; i >= 0; i--) {
        if (gStages[i].mInSlot == FALSE) {
            return i;
        }
    }
    return -1;
}

int FindPrevUnslottedStage(int stage) {
    int i;

    if (stage < 0) {
        OS_Terminate();
    }
    for (i = stage - 1; i >= 0; i--) {
        if (gStages[i].mInSlot == FALSE) {
            return i;
        }
    }
    return FindLastUnslottedStage();
}
