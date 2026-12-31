#pragma once

#include "types.h"
#include <Main/Scene/stage_data.h>

#ifdef __cplusplus
extern "C" {
#endif

void LoadStageOrTextImage(int stage, int layer);
void FormatFrameTime(int frames, char *buf);
void FormatSignedSeconds(int frames, char *buf);
void DrawModeScoreAndTime(int stage, u32 score, int scoreThreshold, int frames, int layer);
int PercentToX(int percent);
void DrawPercentGauge(int stage, int layer);
void DrawStageInfo(int stage, int layer);
void DrawPercentGaugeAndText(int stage, int layer);
void DrawPercentGaugeAndGaugeTypeText(int stage, int layer);
void SetTextAndImage(int textId, int imageIndex, int timer);
void DrawTextPanel(void);
void UpdateTextAndStageInfo(void);
void StartAmountAnimAndWave(StageRec *rec, u8 index, u32 flags);
int MapRangeToIndex(int value, int low, int high, int steps);
void AddAmountObjSlots(int kind, int x, int y, int delta);
void DrawGauge(int value, int minValue, int maxValue, u8 targetIndex, u8 widthIndex, int x, int y, int layer, u8 *state,
               s32 *position);
void StartGauge(u8 type);
void StopGauge(int gained);
void UpdateGauge(u8 zone, int position);
void UpdatePanel(int stage);
void SetupSlotScreen(void);
void UpdateSlotScreen(void);
void LeaveSlotScreen(void);
void UpdateSlotScreenInput(void);
void GetTableEntrySpriteIds(StageInfo *info, int tableEntryId, int *iconId, int *amountSpriteId);
void GetTableEntryInfoIds(StageInfo *info, int tableEntryId, int *textIndex, int *frameId, int *iconId,
                          int *amountSpriteId, int *kind, int *kindId);
void DrawTableEntryButton(StageInfo *info, s16 tableEntryId, u8 isSelected, int buttonId, int buttonX, int buttonY,
                          int layer, int flags);
void DrawTableEntryInfo(StageInfo *info, s16 tableEntryId, int layer, int flags);
void DrawTableEntryRowAndHandleButtons(int stage, int *cursor, int x, int y, int layer, int flags);
void SetupSharedModelViewer(void);
void UpdateSharedModelViewer(void);
void LeaveSharedModelViewer(void);
void BattleModelViewerCameraActionNop(void);
void SetupBattleModelViewer(void);
void UpdateBattleModelViewer(void);
void LeaveBattleModelViewer(void);
void ResetProgress(int readingSave);
void ResetAllProgress(void);
void ResetAndReadSaveSlot(void);
void RunSaveScreen(int mode);
int FindTableEntryIndex(int id);
int GetTableEntryValue(int row, int column);
int GetTableEntryValueById(int id, int column);
int GetNodeValue(int node, int column);
int GetSelectedNodeStageId(int index);

#ifdef __cplusplus
}
#endif
