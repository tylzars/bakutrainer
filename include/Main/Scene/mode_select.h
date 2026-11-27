#pragma once

#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

// Modes of gModeInfo.mMode, in the order of their score-threshold getters.
#define MODE_SCENE 0
#define MODE_PARTICLE_GAME 1
#define MODE_FIELD 2
#define MODE_FALLING_BLOCKS 3
#define MODE_MAP_OBJECT 4
// Touch button ids of the mode screen's mode buttons.
#define MODE_BUTTON_SCENE 0x301
#define MODE_BUTTON_PARTICLE_GAME 0x300
#define MODE_BUTTON_FIELD 0x302
#define MODE_BUTTON_FALLING_BLOCKS 0x304
#define MODE_BUTTON_MAP_OBJECT 0x303
// Frames the mode slide holds, then its start offset, speed and end offset (1/256 pixel).
#define MODE_SLIDE_HOLD_FRAMES 120
#define MODE_SLIDE_START_X (6 << 14)
#define MODE_SLIDE_SPEED (30 << 8)
#define MODE_SLIDE_END_X (-65536)
// Values of ModeSelectState.mSlideState (GetModeSlideState).
#define MODE_SLIDE_STATE_NONE 0
// The slide every mode starts with; it moves out and ends.
#define MODE_SLIDE_STATE_START 1
// The slide a mode ends with; it stays, and the caller then goes to the result screen.
#define MODE_SLIDE_STATE_END 2

// State of the mode selection screen, and of the slide every mode shows at its start and end.
typedef struct ModeSelectState {
    s32 mScoreThreshold;
    s32 mBestScore;
    u8 mSlideState;
    u8 mPad_09[3];
    s32 mSlideX;
    s32 mSlideHoldTimer;
    // StartModeSlide's b. Every start slide passes 0, so it is read only for the end slide. The modes pass it on to
    // StartResultScreen (gModeInfo.mScoreThresholdMet).
    s32 mScoreThresholdMet;
} ModeSelectState;

extern s32 gKeepSelectedMode;
extern ModeSelectState gModeSelectState;
extern u32 gPrevTimeRemaining;

void SelectMode(int mode);
void SetupModeSelect(void);
void DrawModeSelect(void);
void UpdateModeSelect(void);
void LeaveModeSelect(void);
void StartResultScreen(int scoreThresholdMet, u32 score);
void ModeSelectScoreNop(u32 value);
void AddCappedAt999Shifted(u32 *value, u32 add, int shift);
void AddCappedAt5999(u32 *value, u32 add);
BOOL UpdateTimeRemaining(u32 value);
void StartModeSlide(int isStartSlide, int thresholdMet);
BOOL UpdateModeSlide(int layer);
u8 GetModeSlideState(void);
s32 GetScoreThresholdMet(void);

#ifdef __cplusplus
}
#endif
