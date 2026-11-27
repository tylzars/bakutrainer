#include <Main/System/screen_fade.h>
#include <Main/Scene/stage_progress.h>
#include <Main/Scene/stage_info_panel.h>
#include <Main/System/game_util.h>
#include <Main/Scene/move_object.h>
#include <Main/System/prompt_screen.h>
#include <Main/System/sound_control.h>
#include <Main/Scene/language_menu.h>
#include <Main/System/state_flow.h>
#include <Main/Scene/result_screen.h>
#include <Main/Scene/mode_select.h>
#include <Main/Graphics/text_draw.h>
#include <Main/Graphics/model.h>
#include <Main/Graphics/texture_blocks.h>
#include <Main/Graphics/sprite_script.h>
#include <Main/Graphics/script_data.h>
#include <Main/Input/touch_buttons.h>
#include <Main/System/system_init.h>
#include <stdio.h>
#include <stdlib.h>

// Values of gResultState.mState (and of mPendingState, the state it moves to after a fade): the shared model plays,
// the score and the amounts are shown, the picked table entry is offered.
#define RESULT_STATE_MODEL 0
#define RESULT_STATE_SCORE 1
#define RESULT_STATE_TABLE_ENTRY 2

// Frames of RESULT_STATE_SCORE at which each part of the result shows or starts to move.
#define RESULT_FRAME_SCORE 18
#define RESULT_FRAME_GAIN_SHOWN 36
#define RESULT_FRAME_PERCENT_MOVES 36
#define RESULT_FRAME_GAIN_MOVES 54
#define RESULT_FRAME_BEST_SHOWN 72
#define RESULT_FRAME_NEW_BEST 90
#define RESULT_FRAME_NEW_BEST_GAIN 108
// Frames an amount takes to fall to 0.
#define RESULT_GAIN_FRAMES 60
// Frames RESULT_STATE_MODEL waits after the shared model ends.
#define RESULT_MODEL_HOLD_FRAMES 60
// mEntryCursor value that selects the picked table entry (the stage's own entries are 0..4).
#define RESULT_CURSOR_PICKED 5
// Touch button of the picked table entry.
#define RESULT_BUTTON_PICKED_ENTRY 0x505
// Touch buttons: the picked id replaces an entry, or no entry is replaced.
#define RESULT_BUTTON_REPLACE 0x200
#define RESULT_BUTTON_NO_REPLACE 0x201
// Speed of the slide-in of the table entry screen (1/256 pixel per frame).
#define RESULT_SLIDE_SPEED (5 << 10)
// File that holds the start amounts.
#define RESULT_AMOUNT_FILE 488
static const u32 sResultSharedModelIndices[2] = {11, 0};
static const u32 sModeSpriteIds[5] = {0x11d4, 0x11d8, 0x11da, 0x11d6, 0x11dc};

ResultRemainder gResultRemainder;
ResultState gResultState;

// Runs SetRandomStageSpritesAddPercent (every stage gets a new random mStageSprite, and 10 percent more if not in a
// slot), saves (RunSaveScreen(0)) and goes to game state 10. Called by button 0x101 in RESULT_STATE_SCORE when no table
// entry was picked, and in RESULT_STATE_TABLE_ENTRY.
void RunSaveScreenAndCloseResultScreen(void) {
    SetRandomStageSpritesAddPercent();
    RunSaveScreen(0);
    PushState(GAME_STATE_STAGE_MAP);
    PopState();
}

void SetupResultScreen(void) {
    int i;
    int imageId;
    int stageIndex;
    s32 amount;
    imageId = gModeInfo.mScoreThresholdMet == TRUE ? 0x1d1 : 0x1ca;
    stageIndex = gGameWork.mSelectedStageIndex;
    if (stageIndex < 0) {
        stageIndex = 0;
    }
    ResetAndSetupGraphics(0, imageId, gStages[stageIndex].mInfo.mStageId + 0xdb3, 256, 16, 1, 2);
    SetupGxDisplay();
    gResultState.mState = RESULT_STATE_MODEL;
    gResultState.mPendingState = -1;
    gResultState.mStateFrames = 0;
    gResultState.mStateFramesEnabled = TRUE;
    gResultState.mStageIndex = stageIndex;
    amount = GetFileValue(RESULT_AMOUNT_FILE, 5) << 8;
    gResultState.mValueGain = amount;
    gResultState.mValueGainTotal = (amount << 8) >> 8;
    amount = GetFileValue(RESULT_AMOUNT_FILE, 7) << 8;
    gResultState.mNewBestValueGain = amount;
    gResultState.mNewBestValueGainTotal = (amount << 8) >> 8;
    gResultState.mNewBestSet = FALSE;
    gResultState.mPercentChange = GetFileValue(RESULT_AMOUNT_FILE, 9) << 8;
    gResultState.mNextButtonVisible = FALSE;
    gResultState.mPickedTableEntryId =
        gModeInfo.mScoreThresholdMet == TRUE ? PickWeightedTableEntry(&gStages[gResultState.mStageIndex].mInfo) : -1;
    gResultState.mEntryDecided = FALSE;
    gResultState.mPrevEntryDecided = FALSE;
    gResultState.mEntryCursor = RESULT_CURSOR_PICKED;
    gResultState.mReplaceEntryIndex = 0;
    for (i = 0; i < 8; i++) {
        gResultState.mSlideOffsets[i] = 0;
    }
    SetupSharedModel(sResultSharedModelIndices[gModeInfo.mScoreThresholdMet], 0);
    StartSprite(&gResultState.mPickedEntrySprite, gSpriteScripts[3]);
    StartSprite(&gResultState.mSecondEntrySprite, gSpriteScripts[4]);
    RequestTrack(gModeInfo.mScoreThresholdMet == TRUE ? 7 : 8, 102);
}

void DrawResultScreenAndHandleButtons(void) {
    char text0[16];
    char text1[16];
    char text2[16];
    char text3[16];
    char text4[16];
    char text5[16];
    char text6[16];
    StageRec *rec;
    int ready;
    int tableEntryId;
    s32 slideOffset;
    if (gResultState.mState != RESULT_STATE_TABLE_ENTRY) {
        DrawStageInfo(gResultState.mStageIndex, 2);
    } else {
        s32 cursor = gResultState.mEntryCursor;
        if (cursor < 0 || (cursor == RESULT_CURSOR_PICKED && gResultState.mPrevEntryDecided != 0) ||
            (cursor >= 0 && cursor < STAGE_ENTRY_COUNT &&
             gStages[gResultState.mStageIndex].mInfo.mTableEntryIds[cursor] < 0)) {
            DrawStageInfo(gResultState.mStageIndex, 1);
        }
    }
    if (gResultState.mState == RESULT_STATE_MODEL) {
        DrawSharedModel();
        return;
    }
    if (gResultState.mState == RESULT_STATE_SCORE) {
        DrawText(51, 21, gFont02f6, GetText(gModeInfo.mMode + 31), 0, 200, 16, 1);
        DrawSprite(sModeSpriteIds[gModeInfo.mMode], 25, 22, 130, 1);
        switch (gModeInfo.mScoreThresholdMet) {
            case TRUE:
                DrawText(89, 66, gFont0751, GetText(44), 2, 200, 16, 1);
                if (gResultState.mStateFrames >= RESULT_FRAME_SCORE) {
                    sprintf(text0, "%d", gModeInfo.mScore);
                    DrawText(35, 128, gFont0751, GetText(43), 0, 200, 16, 1);
                    DrawText(180, 128, gFont0751, text0, 1, 200, 16, 1);
                }
                if (gResultState.mStateFrames >= RESULT_FRAME_GAIN_SHOWN && gResultState.mValueGain > 0) {
                    sprintf(text1, "+G %d", gResultState.mValueGain >> 8);
                    DrawText(140, 143, gFont02f6, text1, 0, 200, 16, 1);
                }
                if (gResultState.mStateFrames >= RESULT_FRAME_BEST_SHOWN) {
                    sprintf(text2, "%d", gModeInfo.mBestScores[gModeInfo.mMode]);
                    DrawText(35, 148, gFont0751, GetText(46), 0, 200, 16, 1);
                    DrawText(180, 148, gFont0751, text2, 1, 200, 16, 1);
                }
                if (gResultState.mNewBestSet != 0 && gResultState.mNewBestValueGain > 0) {
                    sprintf(text3, "+G %d", gResultState.mNewBestValueGain >> 8);
                    DrawText(140, 163, gFont02f6, text3, 0, 200, 16, 1);
                }
                break;
            case FALSE:
                DrawText(89, 66, gFont0751, GetText(45), 2, 200, 16, 1);
                sprintf(text4, "%d", gModeInfo.mScore);
                DrawText(35, 128, gFont0751, GetText(43), 0, 200, 16, 1);
                DrawText(180, 128, gFont0751, text4, 1, 200, 16, 1);
                sprintf(text5, "%d", gModeInfo.mBestScores[gModeInfo.mMode]);
                DrawText(35, 148, gFont0751, GetText(46), 0, 200, 16, 1);
                DrawText(180, 148, gFont0751, text5, 1, 200, 16, 1);
                if (gResultState.mStateFrames >= 18) {
                    if (gResultState.mPercentChange < 0) {
                        sprintf(text6, "%s %d", GetText(10), gResultState.mPercentChange >> 8);
                        DrawText(70, 163, gFont02f6, text6, 0, 200, 16, 1);
                    }
                }
                break;
        }
        if (gResultState.mNextButtonVisible != FALSE) {
            DrawButton(255, 161, 161 + 96, 21, 0, 0, 0x17d, 1);
        }
        return;
    }
    if (gResultState.mState != RESULT_STATE_TABLE_ENTRY) {
        return;
    }
    rec = &gStages[gResultState.mStageIndex];
    tableEntryId = gResultState.mPickedTableEntryId;
    ready = FALSE;
    if (IsFadeState(3, FADE_STATE_CLEAR)) {
        slideOffset = gResultState.mSlideOffsets[0] - RESULT_SLIDE_SPEED;
        if (slideOffset < 0) {
            slideOffset = 0;
        }
        gResultState.mSlideOffsets[0] = slideOffset;
        slideOffset = gResultState.mSlideOffsets[1] + RESULT_SLIDE_SPEED;
        if (slideOffset >= 0) {
            slideOffset = 0;
        }
        gResultState.mSlideOffsets[1] = slideOffset;
        slideOffset = gResultState.mSlideOffsets[2] + RESULT_SLIDE_SPEED;
        if (slideOffset >= 0) {
            slideOffset = 0;
        }
        gResultState.mSlideOffsets[2] = slideOffset;
        slideOffset = gResultState.mSlideOffsets[3] + RESULT_SLIDE_SPEED;
        if (slideOffset >= 0) {
            slideOffset = 0;
        }
        gResultState.mSlideOffsets[3] = slideOffset;
        slideOffset = gResultState.mSlideOffsets[4] - RESULT_SLIDE_SPEED;
        if (slideOffset < 0) {
            slideOffset = 0;
        }
        gResultState.mSlideOffsets[4] = slideOffset;
        if (gResultState.mSlideOffsets[0] == 0 && gResultState.mSlideOffsets[1] == 0 &&
            gResultState.mSlideOffsets[2] == 0 && gResultState.mSlideOffsets[3] == 0 && slideOffset == 0) {
            ready = TRUE;
        }
    }
    if (gResultState.mPrevEntryDecided == TRUE) {
        DrawButton(255, 161, 161 + 96, 21, 0, 0, 0x17d, 1);
    }
    if (gResultState.mEntryDecided == TRUE) {
        DrawButton(0, 161, 161 + 97, 14, 0, 0, 90, 1);
    }
    if (tableEntryId != -1 && gResultState.mEntryDecided == FALSE) {
        DrawText(70 + (gResultState.mSlideOffsets[0] >> 8), 37, gFont0751, GetText(52), 0, 256, 16, 2);
        if (gResultState.mSlideOffsets[0] == 0 && gResultState.mSlideOffsets[1] == 0) {
            UpdateSprite(&gResultState.mPickedEntrySprite);
            DrawSprite(gResultState.mPickedEntrySprite.mSpriteId, 57, 103, 150, 2);
        }
        DrawTableEntryButton(&rec->mInfo, tableEntryId, gResultState.mEntryCursor == RESULT_CURSOR_PICKED,
                             RESULT_BUTTON_PICKED_ENTRY, 57, (gResultState.mSlideOffsets[2] >> 8) + 103, 2, 0);
        if (gResultState.mEntryCursor == RESULT_CURSOR_PICKED) {
            DrawTableEntryInfo(&rec->mInfo, tableEntryId, 1, 0);
        }
        if (TestButton(TOUCH_PRESSED, RESULT_BUTTON_PICKED_ENTRY) && ready) {
            gResultState.mEntryCursor = RESULT_CURSOR_PICKED;
        }
        if (gResultState.mPickedEntrySprite.mEnded != 0) {
            UpdateSprite(&gResultState.mSecondEntrySprite);
            DrawSprite(gResultState.mSecondEntrySprite.mSpriteId, 0, 137, 130, 2);
            if (gResultState.mSecondEntrySprite.mEnded != 0) {
                DrawSprite(0xfb4, gResultState.mReplaceEntryIndex * 26 + 116, 103, 141, 2);
            }
        }
        DrawButtonEx((gResultState.mSlideOffsets[4] >> 8) + 181, 174, 0, 0, 140, RESULT_BUTTON_REPLACE, 0xfb5,
                     GetText(41), gFont02f6, 2, 0, 359, ready, 0, 0, 0);
        if (TestButton(TOUCH_RELEASED, RESULT_BUTTON_REPLACE) && ready) {
            gResultRemainder.mEntryReplaced = TRUE;
            gResultState.mReplacedTableEntryId = rec->mInfo.mTableEntryIds[gResultState.mReplaceEntryIndex];
            rec->mInfo.mTableEntryIds[gResultState.mReplaceEntryIndex] = tableEntryId;
            gResultState.mEntryDecided = TRUE;
        }
        DrawButtonEx((gResultState.mSlideOffsets[3] >> 8) + 73, 174, 0, 0, 140, RESULT_BUTTON_NO_REPLACE, 0xfd7,
                     GetText(61), gFont02f6, 2, 0, 90, ready, 0, 0, 0);
        if (TestButton(TOUCH_RELEASED, RESULT_BUTTON_NO_REPLACE) && ready) {
            gResultRemainder.mEntryReplaced = FALSE;
            gResultState.mEntryDecided = TRUE;
        }
        if (TestButtonRange(TOUCH_PRESSED, 0x500, 0x504) && ready) {
            gResultState.mReplaceEntryIndex = (u16) gTouchInput.mTrail.mTouchState.mButtonState - 0x500;
        }
    }
    if (TestButton(TOUCH_RELEASED, 0x102)) {
        gResultState.mEntryDecided = FALSE;
        if (gResultRemainder.mEntryReplaced != 0) {
            rec->mInfo.mTableEntryIds[gResultState.mReplaceEntryIndex] = gResultState.mReplacedTableEntryId;
        }
    }
    DrawSprite(rec->mInfo.mStageId + 0x1089, (gResultState.mSlideOffsets[1] >> 8) + 40, 45,
               gSystemState.mTextDrawOrder - 4, 2);
    DrawSprite(0x1088, (gResultState.mSlideOffsets[1] >> 8) + 40, 45, gSystemState.mTextDrawOrder - 2, 2);
    DrawTableEntryRowAndHandleButtons(gResultState.mStageIndex, &gResultState.mEntryCursor, 168, 103, 2,
                                      (ready == TRUE ? 0 : 4) + 2);
    gResultState.mPrevEntryDecided = gResultState.mEntryDecided;
}

void UpdateResultScreen(void) {
    s32 old;
    s32 prev;
    u32 whole;
    if (gResultState.mPendingState >= 0) {
        if (gResultState.mPendingState == RESULT_STATE_TABLE_ENTRY) {
            if (IsFadeState(3, FADE_STATE_FADED)) {
                gResultState.mState = gResultState.mPendingState;
                gResultState.mPendingState = -1;
                ResetScreenObjAndAnimSlots();
                ResetAndSetupGraphics(1, gStages[gResultState.mStageIndex].mInfo.mStageId + 0xdb3, 456, 128, 16, 1,
                                      130);
                gResultState.mSlideOffsets[0] = 1 << 16;
                gResultState.mSlideOffsets[1] = -0x8000;
                gResultState.mSlideOffsets[2] = -0x8000 << 2;
                gResultState.mSlideOffsets[3] = -0x48000;
                gResultState.mSlideOffsets[4] = 18 << 14;
                gSystemState.mFlags |= 2 << 16;
                StartFadeClear(3);
            }
        } else {
            if (IsFadeState(1, FADE_STATE_FADED)) {
                gResultState.mState = gResultState.mPendingState;
                gResultState.mPendingState = -1;
                gSystemState.mFlags |= 2 << 16;
                StartFadeClear(1);
            }
        }
    }
    if (gResultState.mState == RESULT_STATE_MODEL) {
        if (IsSharedModelDone()) {
            if (++gResultState.mStateFrames >= RESULT_MODEL_HOLD_FRAMES) {
                gResultState.mPendingState = RESULT_STATE_SCORE;
                gResultState.mStateFrames = 0;
                StartFade(1);
                gSystemState.mFlags &= ~(2 << 16);
            }
        }
    } else if (gResultState.mState == RESULT_STATE_SCORE) {
        if (gResultState.mStateFramesEnabled != FALSE) {
            gResultState.mStateFrames++;
        }
        gResultState.mStateFramesEnabled = TRUE;
        switch (gModeInfo.mScoreThresholdMet) {
            case TRUE:
                if (gResultState.mStateFrames >= RESULT_FRAME_GAIN_MOVES && gResultState.mValueGain > 0) {
                    old = gResultState.mValueGain;
                    gResultState.mStateFramesEnabled = FALSE;
                    prev = gResultState.mValueGain - gResultState.mValueGainTotal / RESULT_GAIN_FRAMES;
                    gResultState.mValueGain = prev;
                    if (prev < 0) {
                        prev = 0;
                    }
                    gResultState.mValueGain = prev;
                    gResultRemainder.mValueGainRemainder += old - prev;
                    whole = gResultRemainder.mValueGainRemainder >> 8;
                    if (whole != 0) {
                        if (AddValue(&gStages[gResultState.mStageIndex], whole)) {
                            gResultState.mValueGain = 0;
                        }
                        gResultRemainder.mValueGainRemainder -= gResultRemainder.mValueGainRemainder & ~0xff;
                    }
                }
                if (gResultState.mStateFrames >= RESULT_FRAME_BEST_SHOWN) {
                    if (gModeInfo.mScore > gModeInfo.mBestScores[gModeInfo.mMode]) {
                        if (gResultState.mStateFrames >= RESULT_FRAME_NEW_BEST) {
                            gResultState.mNewBestSet = TRUE;
                            gModeInfo.mBestScores[gModeInfo.mMode] = gModeInfo.mScore;
                        }
                    } else if (gResultState.mNewBestSet == FALSE) {
                        gResultState.mNextButtonVisible = TRUE;
                    }
                }
                if (gResultState.mStateFrames >= RESULT_FRAME_NEW_BEST_GAIN && gResultState.mNewBestSet != 0) {
                    old = gResultState.mNewBestValueGain;
                    if (old > 0) {
                        gResultState.mStateFramesEnabled = FALSE;
                        prev =
                            gResultState.mNewBestValueGain - gResultState.mNewBestValueGainTotal / RESULT_GAIN_FRAMES;
                        gResultState.mNewBestValueGain = prev;
                        if (prev < 0) {
                            prev = 0;
                        }
                        gResultState.mNewBestValueGain = prev;
                        gResultRemainder.mNewBestValueGainRemainder += old - prev;
                        whole = gResultRemainder.mNewBestValueGainRemainder >> 8;
                        if (whole != 0) {
                            if (AddValue(&gStages[gResultState.mStageIndex], whole)) {
                                gResultState.mNewBestValueGain = 0;
                            }
                            gResultRemainder.mNewBestValueGainRemainder -=
                                gResultRemainder.mNewBestValueGainRemainder & ~0xff;
                        }
                    } else {
                        gResultState.mNextButtonVisible = TRUE;
                    }
                }

                break;
            case FALSE:
                if (gResultState.mStateFrames >= RESULT_FRAME_PERCENT_MOVES && gResultState.mPercentChange < 0) {
                    old = gResultState.mPercentChange;
                    gResultState.mStateFramesEnabled = FALSE;
                    gResultState.mPercentChange = old + 128;
                    if (gResultState.mPercentChange > 0) {
                        gResultState.mPercentChange = 0;
                    }
                    gResultRemainder.mPercentChangeRemainder += abs(old) - abs(gResultState.mPercentChange);
                    whole = gResultRemainder.mPercentChangeRemainder >> 8;
                    if (whole != 0) {
                        u32 left = gStages[gResultState.mStageIndex].mInfo.mPercent;
                        if (whole <= left) {
                            gStages[gResultState.mStageIndex].mInfo.mPercent = left - whole;
                        } else {
                            gStages[gResultState.mStageIndex].mInfo.mPercent = 0;
                            gResultState.mPercentChange = 0;
                        }
                        gResultRemainder.mPercentChangeRemainder -= gResultRemainder.mPercentChangeRemainder & ~0xff;
                    }
                }
                if (gResultState.mPercentChange == 0) {
                    gResultState.mNextButtonVisible = TRUE;
                }
                break;
        }
        if (TestButton(TOUCH_RELEASED, 0x101)) {
            if (gResultState.mPickedTableEntryId < 0) {
                RunSaveScreenAndCloseResultScreen();
            } else {
                gResultState.mPendingState = RESULT_STATE_TABLE_ENTRY;
                gResultState.mStateFrames = 0;
                StartFade(3);
                gSystemState.mFlags &= ~(2 << 16);
            }
        }
    } else if (gResultState.mState == RESULT_STATE_TABLE_ENTRY) {
        if (TestButton(TOUCH_RELEASED, 0x101)) {
            RunSaveScreenAndCloseResultScreen();
        }
    }
    DrawResultScreenAndHandleButtons();
}

void LeaveResultScreen(void) {
    ResetScreenObjAndAnimSlots();
    gSystemState.mFlags |= 2 << 16;
}
