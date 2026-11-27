#pragma once

#include "types.h"
#include <Main/Scene/stage_data.h>

#ifdef __cplusplus
extern "C" {
#endif
// AddStage / FindStage list: the StageRec list (gStages).
#define STAGE_LIST_RECS 0
// AddStage / FindStage list: the StageInfo list (gStageInfos).
#define STAGE_LIST_INFOS 1

void UpdateProgress(void);
BOOL IsReachedNodeSelected(void);
void UpdateNodeState(void);
void SetupNodeStageInfos(u32 node, int mode);
void ApplyBattleSlotFlagsAndSetNodeStages(int node, int flags);
void SetRandomStageSpritesAddPercent(void);
void LoadStageInfo(StageInfo *info);
void SetRandomStageSprite(StageInfo *info);
void SetOtherStageSprite(StageInfo *info);
void PickTableEntries(StageInfo *info);
int PickWeightedTableEntry(StageInfo *info);
void ResetStages(int readingSave);
int AddStage(int list, int id);
int FindStage(int list, int id);
BOOL AddValue(StageRec *rec, int delta);
BOOL AddPercent(StageRec *rec, int amount, int playSound, int addObjSlot);
BOOL AddGrade(StageRec *rec, int delta);
BOOL IsValueAtMax(StageInfo *info);
void ResetSlots(int readingSave);
int SetSlotStage(int slot, int stage);
StageRec *GetSlotStage(int slot);
int FindStageSlot(int stage);
void FillEmptySlots(void);
int FindFirstUnslottedStage(void);
int FindNextUnslottedStage(int stage);
int FindLastUnslottedStage(void);
int FindPrevUnslottedStage(int stage);

extern const u8 gSlotOrder[3];

#ifdef __cplusplus
}
#endif
