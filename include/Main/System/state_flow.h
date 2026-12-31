#pragma once

#include "types.h"
#include <nitro/fx.h>
#include <Main/Scene/stage_data.h>
#include <Main/Scene/move_object.h>
#include <Main/Minigame/falling_blocks.h>
#include <Main/Scene/stage_camera.h>

#ifdef __cplusplus
extern "C" {
#endif

// Main loop state. PushState stops the program at 25 queued states. mValues holds values the states pass on (a prompt
// number, a selection, a state to push), set by SetFlowValue and read by GetFlowValue.
#define QUEUE_SIZE 0x1c
#define FLOW_VALUE_COUNT 24
// Index of mValues that holds the line id the prompt's script starts at.
#define FLOW_VALUE_LINE_ID 0x17
// Index of mValues that holds the prompt number (set by StartPrompt and UpdateLangMenu, read by the prompt screen).
#define FLOW_VALUE_PROMPT 0x14
// Index of mValues that holds the selected entry of the language menu.
#define FLOW_VALUE_LANG_MENU_SELECTED 0x15
// Index of mValues that holds the state SetupPrompt pushes (0 = none; cleared after the push).
#define FLOW_VALUE_NEXT_STATE 0x16
typedef struct GameFlow {
    // Counted up once per pass of the main loop (main); never read.
    u32 mLoopFrames;
    u32 mState;
    u32 mPrevState;
    u32 mNextState;
    // 1 makes the main loop leave and enter the state again even if it did not change. Only PopStateEx sets it, from a
    // parameter its only caller passes as 0, so it is never 1 in this build.
    s32 mReenterRequested;
    u32 mQueueCount;
    u8 mQueue[QUEUE_SIZE];
    u32 mValues[FLOW_VALUE_COUNT];
    s32 mStateFlag;
} GameFlow;

// Game states, as the index of gStateEnterFuncs / gStateUpdateFuncs / gStateLeaveFuncs (named after their handlers; 0,
// 8 and 11 have no handlers). States 2 (state menu) and 7 (recap) are not named here: nothing passes their number.
#define GAME_STATE_TITLE_SCREEN 1
#define GAME_STATE_PROMPT 3
#define GAME_STATE_MAP_OBJECT_MODE 4
#define GAME_STATE_THREE_IN_ROW 5
#define GAME_STATE_MAP_MENU 6
#define GAME_STATE_SLOT_SCREEN 9
#define GAME_STATE_STAGE_MAP 10
#define GAME_STATE_LANG_MENU 12
#define GAME_STATE_MODE_SELECT 13
#define GAME_STATE_SCENE 14
#define GAME_STATE_PARTICLE_GAME 15
#define GAME_STATE_FIELD 16
#define GAME_STATE_FALLING_BLOCKS 17
#define GAME_STATE_RESULT_SCREEN 18
#define GAME_STATE_BATTLE_SCREEN 19
#define GAME_STATE_SLOT_NODE_STAGES 20
#define GAME_STATE_SHARED_MODEL_VIEWER 21
#define GAME_STATE_BATTLE_MODEL_VIEWER 22
#define GAME_STATE_SPHERE_MODEL 23
#define GAME_STATE_PAGE_VIEWER 24
#define STATE_COUNT 25

typedef void (*StateFunc)(void);

extern GameFlow gGameFlow;

extern const u8 gStatePromptScreenEnabled[STATE_COUNT];
extern const StateFunc gStateEnterFuncs[STATE_COUNT];
extern const StateFunc gStateUpdateFuncs[STATE_COUNT];
extern const StateFunc gStateLeaveFuncs[STATE_COUNT];

typedef struct ModeInfo {
    s32 mSceneState;
    s32 mMode;
    // The row of the mode's value tables: mInfo.mGrade - 1 of the selected stage (checked 0..11), set when a mode
    // starts.
    s32 mTableRow;
    s32 mScoreThresholdMet;
    u32 mScore;
    s32 mBestScores[5];
} ModeInfo;
extern ModeInfo gModeInfo;

// The language, the two mic settings and the chosen save slot.
typedef struct LanguageMicAndSaveSlot {
    // Saved under the key "LANGUAGE".
    u32 mLanguage;
    // Mic setting: SetupMic's second argument.
    u32 mMicGain;
    // Mic setting, at most 7. UpdateMicBandsAndGetLevel tests the mic against the level (8 - mMicLevel) * 25. It also
    // picks the entries of sMicGaugeMinPerFrame and sMicGaugeMaxPerFrame.
    u32 mMicLevel;
    s32 mSaveSlot;
} LanguageMicAndSaveSlot;
extern LanguageMicAndSaveSlot gLanguageMicAndSaveSlot;

// An entry of gGameWork.mPercentObjects; mPercentObjectCount counts the used ones. Used only by
// ClearPercentObjects..AddRandomPercentObject in stage_camera.c. StartPercentObjectMove removes the kind-1 entry that
// the selected stage comes within range of.
typedef struct PercentObject {
    Model mModel;
    Vec3 mPos;
    // 0 = free. Kind 1 gets a model and is drawn; only kind 1 is ever added in this build.
    s32 mKind;
} PercentObject;

typedef struct StageMapView {
    Vec3 mCameraPos;
    Vec3 mLookAt;
    Vec3 mDragStartPos;
    s32 mTouchPressX;
    s32 mTouchPressY;
    // Touch position on the previous frame of the gauge drag in panel state 8 (UpdatePanel).
    s32 mPrevTouchX;
    s32 mPrevTouchY;
    s32 mCameraEaseDivisor;
    // x offset of the map menu's buttons, added for 0x101 and subtracted for 0x102; set to 0x28, then eased to 0.
    s32 mMapButtonOffsetX;
    s32 mPanelButtonOffsetX;
    s32 mTextButtonOffsetY;
} StageMapView;

// The stage's character: its model, the draw parameters and the countdown (time left, then the count).
typedef struct SelectedStageModel {
    Model mModel;
    DrawParams mDraw;
    // Frames left: UpdateMapObjectModeTimer counts it down in state 4 and calls StartModeSlide(0, ...) at 0. Also the
    // time DrawModeScoreAndTime draws; AddMapObjectTimeOrScore adds its signed time amounts to it.
    s32 mEndTimer;
    u32 mScore;
} SelectedStageModel;

// Map menu (state 6) state. The touch drag moves the cursor by mCursorXPerFrame and mCursorZPerFrame each frame.
// mReachedNodeModel is drawn at the reached node. The two sprites start when the cursor snaps to a node.
typedef struct MapMenu {
    DrawParams mCursor;
    s32 mCursorXPerFrame;
    u8 mUnk_48[4];
    s32 mCursorZPerFrame;
    Model mReachedNodeModel;
    Sprite mNodeInfoSprite;
    // Started with mNodeInfoSprite when the cursor snaps to a node; never updated or drawn.
    Sprite mUndrawnNodeSprite;
    // Weight out of 0x200 of the camera's second point against the first (0x200 keeps the second point, 0x100 is
    // halfway); UpdateMapCursorAndCamera eases it toward mTargetBlend.
    s32 mBlend;
    // 0x100 once the cursor snaps to a node; 0x200 at set-up and when button 0x101 or 0x102 hides the node info.
    s32 mTargetBlend;
    // The delay before the cursor shows: 0xb4 at set-up, counted down while the cursor sprites are hidden. Snapping
    // to a node also waits for 0. A touch press off buttons 0x101 and 0x102 zeroes it.
    s32 mDelayTimer;
    // Set when the cursor is moved onto the selected node; 0 while no node is selected or mDelayTimer is not 0.
    u8 mCursorSnapped;
    // 0 once the cursor snaps to a node: the node info and buttons 0x101 and 0x102 are drawn. 1 at set-up and after
    // button 0x101 or 0x102: the touch drag can move the cursor, and only button 0x102 is drawn, which then leaves the
    // menu.
    u8 mNodeInfoHidden;
    u8 mUnk_3de[2];
} MapMenu;

// Bits of gGameWork.mBattleSlotFlags[slot], set by the battle screen (battle_screen.c) for the three stage slots.
// The slot's total was not lower and its grade was below the other side's; the grade is then raised by one.
#define BATTLE_SLOT_GRADE_UP 1
// Set until the slot's stage is picked into a compare.
#define BATTLE_SLOT_NOT_PICKED 2
// The slot's record stayed in at its last compare that set a record out.
#define BATTLE_SLOT_KEPT 4
// Entry 0 only: set when every gStageInfos record is out at the end, cleared when every slot copy is out.
#define BATTLE_STAGE_INFOS_OUT 0x80

// Large block of game state shared by several screens; only the members the code touches are named.
typedef struct GameWork {
    u16 mPrevMoveAngle;
    // The mic gauge state raises it while the stage turns and lowers it each call; nothing else reads it.
    u16 mStageTurnValue;
    u8 mUnk_0004;
    u8 mUnk_0005[3];
    CountedMapObject mCountedObjects[8];
    u8 mCountedObjectCount;
    u8 mUnk_0c49[3];
    u16 *mFixedTargetRing;
    s32 mFixedTargetX;
    s32 mFixedTargetZ;
    u8 mFixedTargetObjectIndex;
    u8 mUnk_0c59;
    u16 mFixedTargetTimer;
    // Touch x on the previous frame of UpdateStageMotion's touch drag, a path no call reaches in this build.
    u8 mPrevTouchX;
    u8 mPrevTouchY;
    u8 mUnk_0c5e[2];
    // Stage index per slot of the slot screen (state 9); -1 = empty.
    s32 mSlotStages[3];
    s32 mUnk_c6c[3];
    // 1 when there are more than 3 stages (SetupSlotScreen). On the slot screen it gates the unslotted stage, button
    // 0x200, the slot cursor and buttons 0x109 and 0x110. It also picks image 0x10ce or 0x10cd, the offset of the slot
    // row and the highlight of the selected slot.
    u8 mUnslottedVisible;
    u8 mSelectedSlotIndex;
    u8 mUnk_c7a[2];
    Vec3 mAmountAnimVec;
    Vec3 mAmountAnimPos;
    s32 mAmountAnimWhole;
    s32 mAmountAnimNext;
    s32 mAmountAnimRest;
    u16 mAmountAnimRot[3];
    u16 mAmountAnimFrame;
    u16 mAmountAnimId;
    u8 mUnk_caa[2];
    Model mModel[2];
    // First member of a 0x44-byte block (up to mModelDrawMode) laid out as DrawParams: the battle models' draw
    // parameters.
    Vec3 mModelPos;
    u8 mUnk_fa8[0xfc8 - 0xfa8];
    Vec3 mModelAnimMasks;
    u8 mUnk_fd4[0xfdf - 0xfd4];
    u8 mModelDrawMode;
    u8 mBattleState;
    u8 mUnk_fe1;
    u16 mPairRightLevel;
    u16 mPairLeftLevel;
    // One per row of the stage pick, but the records of both rows appear by [0]. The stage pick clears it together
    // with mSideListEndLevel and mUnk_fec (8 bytes).
    u16 mSideListLevels[2];
    // Raised once both mSideListLevels are full; nothing reads it.
    u16 mSideListEndLevel;
    u16 mUnk_fec;
    u16 mBattleStateLevel;
    u16 mBattleStateSecondLevel;
    u16 mBlendLevel;
    // Counted by IsEntryPickDone while side 1's pick is awaited (the pick is done once it passes 90); reset after each
    // turn.
    u16 mEntryFrames;
    // The entry pick sets 0x4000 when its start animations are over; the compare counts calls in it.
    u16 mEntryStartDone;
    // Entry pick: 0 before, 1 while the subtracting model plays, 0x4000 after. The stage pick counts frames in it
    // before the computer picks.
    u16 mSubtractStep;
    u16 mEntryStartStep;
    u16 mEntryPanelXLevel;
    u16 mEntryPanelYLevel;
    s32 mChoiceOrder[3];
    s16 mChoiceGroupTextIndex;
    s16 mChoiceTextIndices[3];
    ContactMapObject mContactObjects[48];
    u8 mContactObjectCount;
    u8 mUnk_5a55[3];
    TimeOrScoreMapObject mTimeOrScoreObjects[32];
    u8 mTimeOrScoreObjectCount;
    u8 mScoreObjectRemaining;
    u8 mUnk_8ada[2];
    FollowerEntry mFollowerEntries[32];
    u8 mFollowerEntryCount;
    u8 mUnk_8e5d[3];
    SelectedStageModel mSelectedStageModel;
    PercentObject mPercentObjects[8];
    Model mMapEntry0Model;
    s32 mStageCounts[3];
    MoveObj mMoveObj;
    s32 mGaugeHitCount;
    s32 mGaugePercentAdded;
    s32 mGaugeZoneFrames;
    s32 mTouchGaugeValue;
    s32 mGaugeModelFrameIndex;
    // The gauge countdown. In panel states 3 and 4 it counts up to 11 instead, as the frame of a sprite.
    s32 mGaugeTimer;
    s32 mMicNonzeroLevelCount;
    s32 mUnk_a118;
    s32 mUnk_a11c;
    s32 mTextImageIndex;
    s32 mSavedTextImageIndex;
    s32 mTextId;
    s32 mSavedTextId;
    s32 mTextOffsetY;
    s32 mTextTimer;
    s32 mSavedTextTimer;
    u8 mTextImageChanged;
    u8 mGaugeType;
    u8 mPercentGained;
    u8 mGaugeTargetIndex;
    u8 mGaugeHitTargetIndex;
    u8 mGaugeWidthIndex;
    u8 mGaugeMaxZone;
    u8 mGaugeResult;
    u8 mGaugeWaitingForZero;
    s8 mGaugeHitFrameIndex;
    u8 mPanelState;
    u8 mKeepCameraOnSetup;
    u8 mGaugeStopped;
    u8 mPercentObjectCount;
    u8 mSelectionSignalPending;
    u8 mImageLoadRequested;
    u8 mSaveRequested;
    u8 mGaugeDrainPending;
    u8 mUnk_a14e[2];
    MapMenu mMapMenu;
    s32 mReachedNodeIndex;
    s32 mSelectedNodeIndex;
    s32 mNodeState;
    u32 mNodeStageCount;
    s32 mNodeStages[8];
    // Set to 1 instead of raising mReachedNodeIndex past node 24 (stage_minigame.c); IsReachedNodeSelected returns 0
    // once it is set. Kept in the save record.
    s32 mLastNodeDone;
    s32 mProgressState;
    s32 mUnk_a568;
    u8 mButton0aDrawState;
    u8 mButton0cDrawState;
    u8 mButton0dDrawState;
    // The draw state of button 0xb, and of button 0x5a in panel state 0.
    u8 mButton0bDrawState;
    // Set to 1 by StartPercentObjectMove when it removes a kind-1 mPercentObjects entry and cleared only by
    // ResetProgress; mProgressState 3 waits for it in state 10.
    u8 mPercentObjectRemoved;
    u8 mUnk_a571[3];
    StageMapView mStageMapView;
    u8 mUnk_a5b8[0xa5d0 - 0xa5b8];
    // 0 from a touch press that hit no button until a frame with neither touch down nor release. While it is 0,
    // TestButton reports no button, and only then do the camera drag of panel state 0 (state 10) and the map menu's
    // cursor drag move.
    u8 mButtonsEnabled;
    u8 mUnk_a5d1[3];
    Sprite mSelectionSprite;
    Sprite mSideSprites[2];
    s32 mPrevSelectedStageIndex;
    s32 mSelectedStageIndex;
    // The value of the mic gauge; while a stage is dragged, its spin per frame.
    s32 mMicGaugeValue;
    u16 mPanelLevel;
    // StageRec records in gStages.
    u8 mStageCount;
    // StageInfo records in gStageInfos (at most 3).
    u8 mStageInfoCount;
    u8 mUnk_a8f0;
    u8 mPanelRow;
    u8 mMapIndex;
    // Only [0..2] belong to the stage slots (the battle set-up writes all 39); [0] also holds BATTLE_STAGE_INFOS_OUT.
    u8 mBattleSlotFlags[39];
    u8 mFirstTitleSetup;
    u8 mViewerReturnsToMap;
} GameWork;
extern GameWork gGameWork;

u16 LookupLanguageFileId(int index);
const char *GetText(int id);
const char *GetLanguageText(int id, int index);
void InitGameFlow(void);
void ClearStateQueueAndFlag(void);
void ReenterState(void);
void PushState(int state);
void PopState(void);
void PopStateEx(u32 flag);
u32 GetState(void);
u32 GetNextState(void);
void SetFlowValue(u32 index, u32 value);
u32 GetFlowValue(u32 index);
void SetStateFlag(s32 value);
s32 GetStateFlag(void);

#ifdef __cplusplus
}
#endif
