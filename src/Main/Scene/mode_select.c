#include <Main/System/random_angle.h>
#include <Main/Minigame/stage_minigame.h>
#include <Main/Scene/stage_info_panel.h>
#include <Main/System/game_util.h>
#include <Main/Scene/stage_scene.h>
#include <Main/System/prompt_screen.h>
#include <Main/System/state_flow.h>
#include <Main/Scene/mode_select.h>
#include <Main/Scene/field_objects.h>
#include <Main/Graphics/text_draw.h>
#include <Main/Graphics/model.h>
#include <Main/Graphics/texture_blocks.h>
#include <Main/Sound/wave_player.h>
#include <Main/Graphics/script_data.h>
#include <Main/System/system_init.h>
#include <stdio.h>

ModeSelectState gModeSelectState;
s32 gKeepSelectedMode;

static const u32 sThresholdNotMetWaveIds[2] = {0xe9, 0xf0};
static const u32 sThresholdMetWaveIds[3] = {0xf7, 0xfe, 0x105};
static const s32 sModeStates[5] = {14, 15, 16, 17, 4};
static const s32 sModePrompts[5] = {41, 40, 42, 43, 44};
static const s32 sModeButtonIds[5] = {0x301, 0x300, 0x302, 0x304, 0x303};

u32 gPrevTimeRemaining = 1800;

// Selects mode 'mode' and stores its best score and its score threshold for the selected stage's grade (row
// grade - 1 of the mode's table; 0 for a mode outside 0..4).
void SelectMode(int mode) {
    int stageIndex;
    u8 tableRow;
    stageIndex = gGameWork.mSelectedStageIndex;
    if (stageIndex < 0) {
        stageIndex = 0;
    }
    tableRow = gStages[stageIndex].mInfo.mGrade - 1;
    gModeInfo.mMode = mode;
    switch (mode) {
        case 0:
            gModeSelectState.mScoreThreshold = GetSceneScoreThreshold(tableRow);
            break;
        case 1:
            gModeSelectState.mScoreThreshold = GetParticleGameScoreThreshold(tableRow);
            break;
        case 2:
            gModeSelectState.mScoreThreshold = GetFieldScoreThreshold(tableRow);
            break;
        case 3:
            gModeSelectState.mScoreThreshold = GetFallingBlocksScoreThreshold(tableRow);
            break;
        case 4:
            gModeSelectState.mScoreThreshold = GetMapObjectModeScoreThreshold(tableRow);
            break;
        default:
            gModeSelectState.mScoreThreshold = 0;
            break;
    }
    gModeSelectState.mBestScore = gModeInfo.mBestScores[gModeInfo.mMode];
}

void SetupModeSelect(void) {
    ResetAndSetupGraphics(0, 0x10d1, gStages[gGameWork.mSelectedStageIndex].mInfo.mStageId + 0xdb3, 32, 16, 130, 2);
    SetupGxDisplay();
    if (gKeepSelectedMode == FALSE) {
        SelectMode(4);
    } else {
        gKeepSelectedMode = FALSE;
    }
}

void DrawModeSelect(void) {
    char text[32];
    StageRec *rec = &gStages[gGameWork.mSelectedStageIndex];
    DrawStageInfo(gGameWork.mSelectedStageIndex, 2);
    DrawText(48, 17, gFont02f6, GetText(26), 0, 200, 16, 1);
    DrawButton(255, 161, 161 + 96, 21, 0, 0, 0x17d, 1);
    DrawButton(0, 161, 161 + 97, 14, 0, 0, 90, 1);
    DrawButtonHeldWhenSelected(67, 61, 0, 0, 140, 0x303, sModeButtonIds[gModeInfo.mMode], 0x11dc, 0, 0, 140 + 219, 1, 0,
                               0, 0);
    if (rec->mInfo.mGrade > 1) {
        DrawButtonHeldWhenSelected(29, 84, 0, 0, 140, 0x300, sModeButtonIds[gModeInfo.mMode], 0x11d8, 0, 0, 140 + 219,
                                   1, 0, 0, 0);
    }
    if (rec->mInfo.mGrade > 2) {
        DrawButtonHeldWhenSelected(67, 106, 0, 0, 140, 0x301, sModeButtonIds[gModeInfo.mMode], 0x11d4, 0, 0, 140 + 219,
                                   1, 0, 0, 0);
    }
    if (rec->mInfo.mGrade > 3) {
        DrawButtonHeldWhenSelected(29, 129, 0, 0, 140, 0x302, sModeButtonIds[gModeInfo.mMode], 0x11da, 0, 0, 140 + 219,
                                   1, 0, 0, 0);
    }
    if (rec->mInfo.mGrade > 4) {
        DrawButtonHeldWhenSelected(67, 152, 0, 0, 140, 0x304, sModeButtonIds[gModeInfo.mMode], 0x11d6, 0, 0, 140 + 219,
                                   1, 0, 0, 0);
    }
    DrawText(99, 108, gFont0751, GetText(gModeInfo.mMode + 31), 0, 200, 16, 1);
    DrawText(106, 129, gFont02f6, GetText(28), 0, 200, 16, 1);
    sprintf(text, "%d", gModeSelectState.mScoreThreshold);
    DrawText(215, 129, gFont02f6, text, 0, 200, 16, 1);
    DrawText(106, 144, gFont02f6, GetText(29), 0, 200, 16, 1);
    sprintf(text, "%d", gModeSelectState.mBestScore);
    DrawText(215, 144, gFont02f6, text, 0, 200, 16, 1);
    DrawButton(153, 181, 50 << 4, 0x11de, 0, 0, 0x167, 1);
    DrawText(153, 181, gFont02f6, GetText(30), 2, 200, 16, 1);
}

// Handles the screen's touch buttons, then draws it.
//   0x102          goes to game state 10
//   0x300-0x304    select a mode
//   0x101          enters the selected mode's game state (through its prompt while its best score is 0)
//   0x320          shows the mode's prompt with state 13 to follow, keeping the selected mode (gKeepSelectedMode)
void UpdateModeSelect(void) {
    int idx;
    if (TestButton(0x20000000, 0x102)) {
        PushState(10);
        PopState();
    }
    if (TestButton(0x20000000, 0x300)) {
        SelectMode(1);
    } else if (TestButton(0x20000000, 0x301)) {
        SelectMode(0);
    } else if (TestButton(0x20000000, 0x302)) {
        SelectMode(2);
    } else if (TestButton(0x20000000, 0x304)) {
        SelectMode(3);
    } else if (TestButton(0x20000000, 0x303)) {
        SelectMode(4);
    }
    if (TestButton(0x20000000, 0x101)) {
        idx = gModeInfo.mMode;
        if (gModeInfo.mBestScores[idx] == 0) {
            StartPrompt(sModePrompts[idx], sModeStates[idx]);
        } else {
            PushState(sModeStates[idx]);
            PopState();
        }
    }
    if (TestButton(0x20000000, 0x320)) {
        gKeepSelectedMode = TRUE;
        StartPrompt(sModePrompts[gModeInfo.mMode], 13);
    }
    DrawModeSelect();
}

void LeaveModeSelect(void) {
    ResetScreenObjAndAnimSlots();
}

void StartResultScreen(int scoreThresholdMet, u32 score) {
    gModeInfo.mScoreThresholdMet = scoreThresholdMet;
    gModeInfo.mScore = score;
    PushState(18);
    PopState();
}

// Empty; each mode calls it every frame with its score.
void ModeSelectScoreNop(u32 value) {}

// Adds 'add' to *value and limits the result to 999 << shift.
void AddCappedAt999Shifted(u32 *value, u32 add, int shift) {
    *value += add;
    *value = *value < (999 << shift) ? *value : (999 << shift);
}

void AddCappedAt5999(u32 *value, u32 add) {
    *value += add;
    *value = *value < 5999 ? *value : 5999;
}

// Stores the new time value and plays the countdown sound when it falls below one of the thresholds. Returns 1 while
// the value is nonzero and at most 600, and the clock low bits are at most 8.
BOOL UpdateTimeRemaining(u32 value) {
    u32 prev = gPrevTimeRemaining;
    if ((prev >= 600 && value < 600) || (prev >= 300 && value < 300) || (prev >= 240 && value < 240) ||
        (prev >= 180 && value < 180) || (prev >= 120 && value < 120) || (prev >= 60 && value < 60)) {
        PlayWaveKeepAlive(361, 100, 0, 64, 0xffff, 0);
    }
    gPrevTimeRemaining = value;
    if (value <= 600 && value != 0 && (gSystemState.mElapsedFrames & 0x1f) <= 8) {
        return TRUE;
    }
    return FALSE;
}

void StartModeSlide(int isStartSlide, int thresholdMet) {
    gModeSelectState.mSlideState = isStartSlide == TRUE ? MODE_SLIDE_STATE_START : MODE_SLIDE_STATE_END;
    gModeSelectState.mSlideX = 6 << 14;
    gModeSelectState.mSlideHoldTimer = 120;
    gModeSelectState.mScoreThresholdMet = thresholdMet;
    if (isStartSlide == FALSE) {
        if (thresholdMet == TRUE) {
            PlayWaveKeepAlive(gLanguageMicAndSaveSlot.mLanguage + sThresholdMetWaveIds[NextRandom() % 3], 100, 0, 64,
                              0xffff, 0);
        } else if (thresholdMet == FALSE) {
            PlayWaveKeepAlive(gLanguageMicAndSaveSlot.mLanguage + sThresholdNotMetWaveIds[NextRandom() & 1], 100, 0, 64,
                              0xffff, 0);
        }
    }
}

BOOL UpdateModeSlide(int layer) {
    s32 nextSlideX;
    switch (gModeSelectState.mSlideState) {
        case MODE_SLIDE_STATE_START:
            if (gModeSelectState.mSlideHoldTimer != 0) {
                nextSlideX = gModeSelectState.mSlideX - (30 << 8);
                if (nextSlideX < 0) {
                    nextSlideX = 0;
                }
                gModeSelectState.mSlideX = nextSlideX;
                if (nextSlideX == 0) {
                    gModeSelectState.mSlideHoldTimer--;
                }
            } else {
                nextSlideX = gModeSelectState.mSlideX - (30 << 8);
                if (nextSlideX < -65536) {
                    nextSlideX = -65536;
                }
                gModeSelectState.mSlideX = nextSlideX;
                if (nextSlideX == -65536) {
                    gModeSelectState.mSlideState = MODE_SLIDE_STATE_NONE;
                    return FALSE;
                }
            }
            DrawSprite(gLanguageMicAndSaveSlot.mLanguage + 0xe77, (gModeSelectState.mSlideX >> 8) + 128, 96, 10, layer);
            return TRUE;
        case MODE_SLIDE_STATE_END: {
            int id = gModeSelectState.mScoreThresholdMet == TRUE ? 0xec5 : 0xe7d;
            if (gModeSelectState.mSlideHoldTimer != 0) {
                nextSlideX = gModeSelectState.mSlideX - (30 << 8);
                if (nextSlideX < 0) {
                    nextSlideX = 0;
                }
                gModeSelectState.mSlideX = nextSlideX;
                if (nextSlideX == 0) {
                    gModeSelectState.mSlideHoldTimer--;
                }
            } else {
                return FALSE;
            }
            DrawSprite(id + gLanguageMicAndSaveSlot.mLanguage, (gModeSelectState.mSlideX >> 8) + 128, 96, 10, layer);
            return TRUE;
        }
        default:
            return FALSE;
    }
}

u8 GetModeSlideState(void) {
    return gModeSelectState.mSlideState;
}

s32 GetScoreThresholdMet(void) {
    return gModeSelectState.mScoreThresholdMet;
}
