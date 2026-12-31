#include <nitro/os.h>
#include <Main/clib.h>
#include <nitro/snd.h>
#include <stdio.h>
#include <Main/Input/touch_buttons.h>
#include <Main/Save/save_blocks.h>
#include <Main/Input/mic_input.h>
#include <Main/System/random_angle.h>
#include <Main/System/screen_fade.h>
#include <Main/System/game_math.h>
#include <Main/System/bg_image.h>
#include <Main/Scene/stage_progress.h>
#include <Main/System/sound_control.h>
#include <Main/System/save_data.h>
#include <Main/System/game_util.h>
#include <Main/Graphics/sprite_slots.h>
#include <Main/Scene/mode_select.h>
#include <Main/System/state_flow.h>
#include <Main/Scene/battle_screen.h>
#include <Main/System/prompt_screen.h>
#include <Main/Scene/language_menu.h>
#include <Main/Scene/stage_data.h>
#include <Main/Scene/stage_info_panel.h>
#include <Main/Scene/stage_map_menu.h>
#include <Main/Graphics/text_draw.h>
#include <Main/Graphics/model.h>
#include <Main/Map/map_entries.h>
#include <Main/Graphics/texture_blocks.h>
#include <Main/Sound/wave_player.h>
#include <Main/Graphics/sprite_script.h>
#include <Main/Map/map_floor.h>
#include <Main/Graphics/script_data.h>
#include <Main/Graphics/gx_pool.h>
#include <Main/System/system_init.h>

#define GAUGE_MAX 0x31
#define TABLE_ENTRY_COUNT 100

// Slot screen (state 9) state. The first three fields are used only by the model viewers, mSignalBit and mStageId by
// state 22, and mSharedModelIndex by state 21.
typedef struct SlotAndViewerState {
    u8 mSignalBit;
    u8 mStageId;
    u8 mSharedModelIndex;
    // Set when button 0x200 writes a slot; button 0x101 is drawn only after that.
    u8 mSlotChanged;
    // The stage shown outside the slots (-1 for none); used only while mUnslottedVisible is 1.
    s32 mUnslottedStageIndex;
    // Highlighted entry of the selected stage's row of five (0..4 into mInfo.mTableEntryIds), -1 for none.
    s32 mEntryCursor;
} SlotAndViewerState;

SlotAndViewerState gSlotAndViewerState;

// The three stage indices of mSlotStages as they were when the screen was entered; button 0x102 writes them back.
s32 gSavedSlotStages[3];

// Loads the image for screen `layer` unless that screen already shows it. In state 10 with stage -1 or a text set, the
// image is 0x1e4 + mTextImageIndex; otherwise the stage's image (0xdb3 + its stage id). A stage of -1 outside state 10
// reads gStages[-1]; UpdateSlotScreen passes -1 when no stage is selected.
void LoadStageOrTextImage(int stage, int layer) {
    u16 current;
    int id;

    if (layer == 1) {
        current = gSystemState.mImageIds[0];
    } else {
        current = gSystemState.mImageIds[1];
    }
    if (!(stage >= -1 && stage < STAGE_MAX)) {
        OS_Terminate();
    }
    gGameWork.mTextImageChanged = FALSE;
    if (GetState() == GAME_STATE_STAGE_MAP && (stage == -1 || gGameWork.mTextId != -1)) {
        id = gGameWork.mTextImageIndex + 0x1e4;
        SetScreenWeightRegisters(2, 8);
    } else {
        id = gStages[stage].mInfo.mStageId + 0xdb3;
    }
    if ((u16) id != current) {
        SetFaded(layer);
        LoadImage(id, layer);
    }
}

void FormatFrameTime(int frames, char *buf) {
    int milliseconds;

    if (frames < 0) {
        frames = 0;
    }
    milliseconds = frames * 1000 / 60;
    sprintf(buf, "%d%d:%d%d", milliseconds / 10000 % 10, milliseconds / 1000 % 10, milliseconds / 100 % 10,
            milliseconds / 10 % 10);
}

// Formats frames as whole seconds, rounded up, with a sign: "+n" when frames > 0, else "-n" (0 gives "-0").
void FormatSignedSeconds(int frames, char *buf) {
    int milliseconds;

    milliseconds = (frames >= 0 ? frames : -frames) * 1000 / 60;
    if (milliseconds % 1000 != 0) {
        milliseconds += 1000;
    }
    if (frames > 0) {
        sprintf(buf, "+%d", milliseconds / 1000);
    } else {
        sprintf(buf, "-%d", milliseconds / 1000);
    }
}

// Draws the panel shown while a mode runs: score and scoreThreshold, each as at least three digits, and the time
// remaining from frames while UpdateTimeRemaining(frames) is 0. UpdateTimeRemaining also plays wave 361 when frames
// falls below 600, 300, 240, 180, 120 or 60. stage is only range-checked (-1 counts as 0).
void DrawModeScoreAndTime(int stage, u32 score, int scoreThreshold, int frames, int layer) {
    char time[12];
    char text[32];

    if (stage == -1) {
        stage = 0;
    }
    if (!(stage >= 0 && stage < STAGE_MAX)) {
        OS_Terminate();
    }
    DrawSprite(0xf38, 0xa3, 0x8b, 0xc8, layer);
    DrawSprite(0xf39, 0x53, 0x8b, 0xc8, layer);
    DrawSprite(0xf48, 0x15, 0x8e, 0xc8, layer);
    DrawText(0x23, 0x95, gFont0217, GetText(0x2f), 0, 0xc8, 0x10, layer);
    sprintf(text, "%003d", score);
    DrawText(0x30, 0xb1, gNumberFont0a3e, text, 2, 0x82, 0x10, layer);
    DrawText(0x5f, 0x95, gFont0217, GetText(0x30), 0, 0xc8, 0x10, layer);
    sprintf(text, "%003d", scoreThreshold);
    DrawText(0x7b, 0xb0, gNumberFont0a2d, text, 2, 0x82, 0x10, layer);
    DrawSprite(0xf49, 0xb2, 0x8e, 0xc8, layer);
    DrawText(0xc1, 0x95, gFont0217, GetText(0x31), 0, 0xc8, 0x10, layer);
    if (UpdateTimeRemaining(frames) == FALSE) {
        FormatFrameTime(frames, time);
        DrawText(0xd2, 0xb0, gNumberFont0a3e, time, 2, 0xc8, 0x10, layer);
    }
}

int PercentToX(int percent) {
    int low = percent < STAGE_PERCENT_MAX ? percent : STAGE_PERCENT_MAX;

    if (low < 0) {
        percent = 0;
    } else if (percent >= STAGE_PERCENT_MAX) {
        percent = STAGE_PERCENT_MAX;
    }
    return MapRange(percent, 0, STAGE_PERCENT_MAX, 0, 100) + 14;
}

void DrawPercentGauge(int stage, int layer) {
    StageRec *rec;

    if (stage >= 0) {
        if (!(stage < STAGE_MAX)) {
            OS_Terminate();
        }
        DrawSprite(0xf59, 8, 0x54, 0xa0, layer);
        rec = &gStages[stage];
        DrawSprite(MapRange(rec->mInfo.mPercent, 0, STAGE_PERCENT_MAX, 50, 0) + 0xf5a, 7, 0x58, 0x9f, layer);
        DrawText(0x1c, 0x54, gFont0217, GetText(10), 0, 0xf0, 0x10, layer);
    }
}

// Draws the info of the stage (nothing when its index is negative) and eases mPanelLevel. Always sets
// mTextOffsetY to 0x100 (the offset DrawTextPanel eases to 0), even for a negative index.
void DrawStageInfo(int stage, int layer) {
    StageRec *rec;
    int total;
    char label[8];
    char number[8];

    if (stage >= 0) {
        rec = &gStages[stage];
        total = GetFileValue(0x1e8, 0x13);
        if (!(stage >= 0 && stage < STAGE_MAX)) {
            OS_Terminate();
        }
        EaseLevel(&gGameWork.mPanelLevel, 4);
        MapRange(gGameWork.mPanelLevel, 0, 0x4000, 0x100, 0);
        DrawPercentGauge(stage, layer);
        DrawSprite(0xf8d, 0, 0x79, 0xfa, layer);
        DrawText(0x25, 0x83, gFont02f6, GetText(0xd), 2, 0xfa, 0, layer);
        DrawSprite(0xf4a, 0x27, 0xa3, 0xfa, layer);
        DrawSprite(0xf4a + rec->mInfo.mGrade, 0x27, 0xa3, 0xfa, layer);
        DrawSprite(0xf38, 0x47, 0x8b, 0x94, layer);
        DrawText(0x85, 0x83, gFont02f6, GetText(0x18), 2, 0xfa, 0, layer);
        DrawSprite(0xf42 + rec->mInfo.mKind, 0x74, 0xaa, 0xfa, layer);
        *FormatDecimal(rec->mInfo.mValue, label) = 0;
        DrawText(0x74, 0xaa, gNumberFont0a3e, label, 0, 0xfa, 10, layer);
        if (IsValueAtMax(&rec->mInfo)) {
            DrawSprite(0xf57 + (gSystemState.mElapsedFrames % 60 <= 3 ? 1 : 0), 0x82, 0xbb, 0x8c, layer);
        }
        sprintf(number, "+%d", rec->mInfo.mValue * total / 100);
        DrawText(0xbe, 0xa4, gNumberFont0a2d, number, 0, 0xfa, 10, layer);
        DrawText(0xe8, 0xb3, gFont02f6, GetText(0xf), 1, 0xfa, 0, layer);
        DrawSprite(GetFileValue(0x10d5, rec->mInfo.mKind * 2 + 3) + 0xf32, 0xf2, 0xaf, 0xf8, layer);
    }
    gGameWork.mTextOffsetY = 0x100;
}

// Draws the percent gauge, an animated sprite and two texts of the stage panel.
void DrawPercentGaugeAndText(int stage, int layer) {
    if (stage >= 0) {
        if (!(stage >= 0 && stage < STAGE_MAX)) {
            OS_Terminate();
        }
        EaseLevel(&gGameWork.mPanelLevel, 4);
        MapRange(gGameWork.mPanelLevel, 0, 0x4000, 0x100, 0);
        if (gGameWork.mGaugeTimer < 11) {
            gGameWork.mGaugeTimer += gSystemState.mElapsedFrames & 1;
        }
        DrawPercentGauge(stage, layer);
        DrawSprite(gGameWork.mGaugeTimer + 0x19, 0x1f, 0x83, 0xf8, layer);
        if (gGameWork.mGaugeTimer == 11) {
            DrawText(0x1f, 0x83, gFont02f6, GetText(0x10), 0, 0xdc, 0xd, layer);
            DrawText(0x15, 0x97, gFont0217, GetText(gGameWork.mChoiceGroupTextIndex + 0x229), 0, 0xdc, 0xd, layer);
        }
    }
    gGameWork.mTextOffsetY = 0x100;
}

// Draws the percent gauge and the text of the selected gauge type.
void DrawPercentGaugeAndGaugeTypeText(int stage, int layer) {
    if (stage >= 0) {
        if (!(stage >= 0 && stage < STAGE_MAX)) {
            OS_Terminate();
        }
        DrawPercentGauge(stage, layer);
        DrawText(0x12, 0x96, gFont0217, GetText(gGameWork.mGaugeType + 0x5f), 0, 0xdc, 0x10, layer);
    }
    gGameWork.mTextOffsetY = 0x100;
}

// textId -1 clears the shown text id, image index and timer and their saved copies; -2 clears only the shown ones; -3
// restores the saved copies. Any other textId shows that text with imageIndex for timer frames and saves them. Always
// resets mTextOffsetY to 0x100 and mTextButtonOffsetY to 0x28.
void SetTextAndImage(int textId, int imageIndex, int timer) {
    StageMapView *panel = &gGameWork.mStageMapView;

    if (textId == -1) {
        gGameWork.mSavedTextId = -1;
        gGameWork.mTextId = -1;
        gGameWork.mSavedTextImageIndex = 0;
        gGameWork.mTextImageIndex = 0;
        gGameWork.mSavedTextTimer = 0;
        gGameWork.mTextTimer = 0;
    } else if (textId == -2) {
        gGameWork.mTextId = -1;
        gGameWork.mTextImageIndex = 0;
        gGameWork.mTextTimer = 0;
    } else if (textId == -3) {
        gGameWork.mTextId = gGameWork.mSavedTextId;
        gGameWork.mTextImageIndex = gGameWork.mSavedTextImageIndex;
        gGameWork.mTextTimer = gGameWork.mSavedTextTimer;
    } else {
        gGameWork.mSavedTextId = textId;
        gGameWork.mTextId = textId;
        gGameWork.mSavedTextImageIndex = imageIndex;
        gGameWork.mTextImageIndex = imageIndex;
        gGameWork.mSavedTextTimer = timer;
        gGameWork.mTextTimer = timer;
    }
    gGameWork.mTextOffsetY = 0x100;
    gGameWork.mTextImageChanged = TRUE;
    gGameWork.mImageLoadRequested = TRUE;
    panel->mTextButtonOffsetY = 0x28;
    if (gGameWork.mTextImageIndex < 0) {
        OS_Terminate();
    }
    if (gGameWork.mTextId < -1) {
        OS_Terminate();
    }
}

// Matching: the compiler sorts the file's objects by size, and equal sizes by the whole definition list. Defining
// sGaugeHitCounts first and sAmountAnimIdsEven after sGaugeTypeFrameCounts gives the original .rodata layout.
static const s32 sGaugeHitCounts[3] = {1, 1, 1};
static const u16 sAmountAnimIdsOdd[3] = {0xdac, 0xdad, 0xdae};
static const u32 sAmountWaveIds[3] = {0x25, 0x2c, 0x2e};
static const s32 sGaugeTypeFrameCounts[3] = {1, 1, 0x3c};
static const u16 sAmountAnimIdsEven[3] = {0xdab, 0xdad, 0xdaf};
static const u16 sGaugeTargetCenters[7] = {0xe, 0x13, 0x18, 0x1d, 0x22, 0x27, 0x2c};
static const u16 sGaugeTargetHalfWidths[7] = {8, 7, 6, 5, 4, 4, 4};
static const s32 sGaugeMatchPercents[4] = {10, 10, 10, 20};
static const s32 sGaugePercents[4] = {5, 5, 5, 10};
static const s32 sMicGaugeMinPerFrame[8] = {32, 32, 32, 32, 32, 32, 32, 32};
static const s32 sMicGaugeMaxPerFrame[8] = {128, 158, 188, 218, 248, 278, 308, 338};
static const s32 sGradeTextStarts[12] = {0, 0, 0, 0, 9, 9, 9, 9, 18, 18, 18, 18};
static const u32 sGradeTextCounts[12] = {9, 9, 9, 9, 9, 9, 9, 9, 8, 8, 8, 8};
static const s32 sPermutationsOf3[6][3] = {{0, 1, 2}, {0, 2, 1}, {1, 0, 2}, {1, 2, 0}, {2, 0, 1}, {2, 1, 0}};
static const s32 sStageModelFrameLimits[STAGE_MAX] = {
    0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x10, 0x11, 0x11, 0x11, 0x11,
    0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1d,
    0x11, 0x11, 0x11, 0x10, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x10, 0x10, 0x10,
};

// Eases mTextOffsetY toward 0 and draws the header (text 0x4b). Draws the percent gauge while
// 2 < mProgressState < 99 (stage 0's before 11, then the selected stage's), and, when mTextId is not -1, that text at
// mTextOffsetY + 0xa0. UpdateTextAndStageInfo draws it in panel state 0 even when no text is set.
void DrawTextPanel(void) {
    u32 progressState;

    EaseToward(&gGameWork.mTextOffsetY, 0, 4);
    DrawText(0x30, 0x11, gFont02f6, GetText(0x4b), 0, 0xf0, 0xa, 2);
    progressState = gGameWork.mProgressState;
    if (progressState > 2 && progressState < 99) {
        if (progressState >= 11) {
            DrawPercentGauge(gGameWork.mSelectedStageIndex, 2);
        } else {
            DrawPercentGauge(0, 2);
        }
    }
    if (gGameWork.mTextId != -1) {
        DrawText(0x1b, gGameWork.mTextOffsetY + 0xa0, gFont092d, GetText(gGameWork.mTextId), 0, 200, 10, 2);
        DrawSprite(0x40014, 0xd, gGameWork.mTextOffsetY + 0xa3, 200, 2);
    }
}

// Counts the text timer down (SetTextAndImage(-2) when it runs out), then draws by mPanelState. State 0: the text
// panel. Otherwise the text panel while a text is set, else, for the selected stage, DrawPercentGaugeAndText (states 3
// and 4), DrawPercentGaugeAndGaugeTypeText (6 to 8) or DrawStageInfo (the rest). In panel states 0 and 1 it also shows
// button 0x112, which clears the text, or, when only a saved text is left, button 0x111, which restores it.
void UpdateTextAndStageInfo(void) {
    StageMapView *panel = &gGameWork.mStageMapView;

    if (gGameWork.mTextId == -1) {
        if (gGameWork.mTextTimer > 0) {
            gGameWork.mTextTimer--;
        }
    } else if (gGameWork.mTextTimer <= 0) {
        SetTextAndImage(-2, 0, 0);
    } else {
        gGameWork.mTextTimer--;
    }
    switch (gGameWork.mPanelState) {
        case 0:
            DrawTextPanel();
            break;
        case 3:
        case 4:
            if (gGameWork.mTextId != -1) {
                DrawTextPanel();
            } else {
                DrawPercentGaugeAndText(gGameWork.mSelectedStageIndex, 2);
            }
            break;
        case 6:
        case 7:
        case 8:
            if (gGameWork.mTextId != -1) {
                DrawTextPanel();
            } else {
                DrawPercentGaugeAndGaugeTypeText(gGameWork.mSelectedStageIndex, 2);
            }
            break;
        default:
            if (gGameWork.mTextId != -1) {
                DrawTextPanel();
            } else {
                DrawStageInfo(gGameWork.mSelectedStageIndex, 2);
            }
            break;
    }
    if (gGameWork.mPanelState <= 1) {
        if (gGameWork.mTextId != -1) {
            EaseToward(&panel->mTextButtonOffsetY, 0, 4);
            DrawButtonEx(0x80, panel->mTextButtonOffsetY + 0xc0, 0, 0, 0x8c, 0x112, 0xd1, 0, 0, 0, 0, 0x167, 1, 0, 0,
                         0);
            if (TestButton(TOUCH_RELEASED, 0x112)) {
                SetTextAndImage(-2, 0, 0);
            }
        } else if (gGameWork.mSavedTextId != -1) {
            EaseToward(&panel->mTextButtonOffsetY, 0, 4);
            DrawButtonEx(0x80, panel->mTextButtonOffsetY + 0xc0, 0, 0, 0x8c, 0x111, 0xd3, 0, 0, 0, 0, 0x167, 1, 0, 0,
                         0);
            if (TestButton(TOUCH_RELEASED, 0x111)) {
                SetTextAndImage(-3, 0, 0);
            }
        }
    }
}

// Stores the animation file id and wave picked by index (0 to 2) for the stage record and zeroes the record's motion.
void StartAmountAnimAndWave(StageRec *rec, u8 index, u32 flags) {
    if (index >= 3) {
        OS_Terminate();
    }
    gGameWork.mAmountAnimId = !(gSystemState.mElapsedFrames & 1) ? sAmountAnimIdsEven[index] : sAmountAnimIdsOdd[index];
    gGameWork.mAmountAnimFrame = 0;
    gGameWork.mAmountAnimWhole = 0;
    gGameWork.mAmountAnimNext = 0;
    gGameWork.mAmountAnimRest = 0;
    rec->mMoveAngle = 0;
    rec->mRollAngle = 0;
    rec->mDistancePerFrame = 0;
    rec->mPosYPerFrame = 0;
    rec->mSignals |= flags;
    PlayWaveKeepAlive(sAmountWaveIds[index], 100, 0, 0x40, 0xffff, 0);
}

int MapRangeToIndex(int value, int low, int high, int steps) {
    if ((value < high ? value : high) < low) {
        value = low;
    } else if (value >= high) {
        value = high;
    }
    return MapRange(value, low, high, 0, steps - 1);
}

void AddAmountObjSlots(int kind, int x, int y, int delta) {
    char text[0x20];

    if (delta >= 0) {
        sprintf(text, "+%d", delta >= 0 ? delta : -delta);
    } else if (delta < 0) {
        sprintf(text, "-%d", delta >= 0 ? delta : -delta);
    }
    AddAnimObjSlotEx(kind, 0, x - 0xf, y - 5, 0, 0, 0x98, 1);
    AddTextObjSlot(text, 2, gFont02f6, 0x78, x, y + 6, 0, 0, 0x96, 1, 0);
}

void DrawGauge(int value, int minValue, int maxValue, u8 targetIndex, u8 widthIndex, int x, int y, int layer, u8 *state,
               s32 *position) {
    int hi3;
    int lo3;
    int lo4;
    int pos;
    int mid;
    int lo2;
    int hi2;
    int hi4;
    int mid2;
    int mid4;
    int half;
    int halfWidth;
    int base;
    int lo;
    int hi;
    int rem;
    char text[12];

    if (targetIndex >= 7) {
        OS_Terminate();
    }
    if (widthIndex >= 7) {
        OS_Terminate();
    }
    halfWidth = sGaugeTargetHalfWidths[widthIndex];
    base = sGaugeTargetCenters[targetIndex];
    lo = base - halfWidth;
    lo = (lo < GAUGE_MAX ? lo : GAUGE_MAX) < 0 ? 0 : (lo >= GAUGE_MAX ? GAUGE_MAX : lo);
    hi = base + halfWidth;
    hi = (hi < GAUGE_MAX ? hi : GAUGE_MAX) < 0 ? 0 : (hi >= GAUGE_MAX ? GAUGE_MAX : hi);
    mid = (lo + hi) / 2;
    lo2 = lo * 2 - 1;
    hi2 = hi * 2 + 3;
    mid2 = (lo2 + hi2) / 2;
    if ((value < maxValue ? value : maxValue) < minValue) {
        value = minValue;
    } else if (value >= maxValue) {
        value = maxValue;
    }
    pos = MapRange(value, minValue, maxValue, 0, GAUGE_MAX);
    *position = pos;
    DrawSprite(0xad, x, y, 0xa4, layer);
    DrawSprite(pos + 0x78, x, y, 0xa3, layer);
    DrawSprite(gGameWork.mGaugeType + 0xaa, x, y, 0xa2, layer);
    sprintf(text, "+ %d", gGameWork.mGaugePercentAdded);
    if (gGameWork.mGaugeHitFrameIndex == -1) {
        if (gGameWork.mGaugeType == 0) {
            DrawSprite(0xaf, x - 7, y - mid2, 0xa2, layer);
        } else {
            DrawSprite(0xb4, x - 7, y - lo2, 0xa2, layer);
            DrawSprite(0xaf, x - 7, y - hi2, 0xa2, layer);
        }
        DrawText(x - 0x19, y - mid2 + 3, gFont0217, text, 2, 200, 0x10, layer);
    } else {
        half = gGameWork.mGaugeHitFrameIndex / 2;
        gGameWork.mGaugeHitFrameIndex =
            (gGameWork.mGaugeHitFrameIndex == 0x13) ? -1 : gGameWork.mGaugeHitFrameIndex + 1;
        if (gGameWork.mGaugeHitTargetIndex >= 7) {
            OS_Terminate();
        }
        base = sGaugeTargetCenters[gGameWork.mGaugeHitTargetIndex];
        lo3 = base - halfWidth;
        lo3 = (lo3 < GAUGE_MAX ? lo3 : GAUGE_MAX) < 0 ? 0 : (lo3 >= GAUGE_MAX ? GAUGE_MAX : lo3);
        hi3 = base + halfWidth;
        hi3 = (hi3 < GAUGE_MAX ? hi3 : GAUGE_MAX) < 0 ? 0 : (hi3 >= GAUGE_MAX ? GAUGE_MAX : hi3);
        lo4 = lo3 * 2 - 1;
        hi4 = hi3 * 2 + 3;
        mid4 = (lo4 + hi4) / 2;
        if (gGameWork.mGaugeType == 0) {
            rem = (u32) half % 5;
            DrawSprite(rem + 0xaf, x - 7, y - mid4, 0xa2, layer);
        } else {
            rem = (u32) half % 5;
            DrawSprite(rem + 0xb4, x - 7, y - lo4, 0xa2, layer);
            DrawSprite(rem + 0xaf, x - 7, y - hi4, 0xa2, layer);
        }
        DrawText(x - 0x19, y - mid4 + 3, gFont0217, text, 2, 200, 0x10, layer);
    }
    if (gGameWork.mGaugeType == 0) {
        if (pos < mid) {
            *state = 0;
        } else {
            *state = 2;
        }
    } else if (pos < lo) {
        *state = 0;
    } else if (pos > hi) {
        *state = 2;
    } else {
        *state = 1;
    }
}

void StartGauge(u8 type) {
    StageRec *rec;
    u8 grade;
    int ok;

    if (gGameWork.mSelectedStageIndex == -1) {
        OS_Terminate();
    }
    rec = &gStages[gGameWork.mSelectedStageIndex];
    ok = FALSE;
    grade = rec->mInfo.mGrade;
    if (grade >= 1 && grade <= STAGE_GRADE_MAX) {
        ok = TRUE;
    }
    if (ok == FALSE) {
        OS_Terminate();
    }
    gGameWork.mGaugeType = type;
    gGameWork.mGaugeTimer = 0x3cf;
    gGameWork.mGaugeHitCount = 0;
    gGameWork.mGaugePercentAdded = 0;
    gGameWork.mGaugeZoneFrames = 0;
    gGameWork.mTouchGaugeValue = 0;
    gGameWork.mGaugeTargetIndex = NextRandom() % 7;
    gGameWork.mGaugeWidthIndex = MapRange(rec->mInfo.mGrade, 1, 12, 0, 6);
    gGameWork.mGaugeMaxZone = 0;
    gGameWork.mGaugeResult = 0;
    gGameWork.mGaugeWaitingForZero = FALSE;
    gGameWork.mGaugeHitFrameIndex = -1;
    gGameWork.mGaugeHitTargetIndex = 0;
    gGameWork.mMicNonzeroLevelCount = 0;
    gGameWork.mUnk_a118 = 0;
    gGameWork.mUnk_a11c = 0;
    gGameWork.mGaugeDrainPending = FALSE;
    if (gGameWork.mGaugeType == 0) {
        gSystemState.mVolumeRampLimit = 0x3f;
        SND_SetMasterVolume(0x3f);
        SetupMic(0x400, gLanguageMicAndSaveSlot.mMicGain);
        StartMicSampling(0x82e, 0);
    }
}

// Ends the gauge of the selected stage: moves the panel to state 5, adds the amount ObjSlots for mGaugePercentAdded,
// stops the stage, and releases the microphone when mGaugeType is 0.
void StopGauge(int gained) {
    StageRec *rec;
    int step;

    if (gGameWork.mSelectedStageIndex == -1) {
        OS_Terminate();
    }
    rec = &gStages[gGameWork.mSelectedStageIndex];
    gGameWork.mPercentGained = gained;
    gGameWork.mPanelState = 5;
    gGameWork.mGaugeStopped = TRUE;
    gGameWork.mGaugeModelFrameIndex = -1;
    gGameWork.mPanelLevel = 0;
    step = MapRangeToIndex(gGameWork.mGaugePercentAdded, 0, 20, 3);
    StartAmountAnimAndWave(rec, MapRangeToIndex(gGameWork.mGaugePercentAdded, 0, 20, 3), 1);
    AddAmountObjSlots(step + 0x1b, 0x80, 0x60, gGameWork.mGaugePercentAdded);
    if (gGameWork.mGaugeType >= 3) {
        OS_Terminate();
    }
    if (step == 2 && rec->mSpriteShown == TRUE && rec->mInfo.mStageSprite == gGameWork.mGaugeType) {
        rec->mSpriteShown = FALSE;
        SetOtherStageSprite(&rec->mInfo);
    }
    rec->mDistancePerFrame = 0;
    rec->mPosYPerFrame = 0;
    if (gGameWork.mGaugeType == 0) {
        gSystemState.mVolumeRampLimit = 0x7f;
        SND_SetMasterVolume(0x7f);
        ReleaseMic();
    }
}

void UpdateGauge(u8 zone, int position) {
    StageRec *rec;
    int level;
    int type;
    int amount;

    if (gGameWork.mSelectedStageIndex == -1) {
        OS_Terminate();
    }
    rec = &gStages[gGameWork.mSelectedStageIndex];
    if (gGameWork.mGaugeType > 3) {
        OS_Terminate();
    }
    if (rec->mInfo.mStageId >= STAGE_MAX) {
        OS_Terminate();
    }
    level = sStageModelFrameLimits[rec->mInfo.mStageId] - 6;
    if (level <= 8) {
        OS_Terminate();
    }
    if ((position < GAUGE_MAX ? position : GAUGE_MAX) < 0) {
        position = 0;
    } else if (position >= GAUGE_MAX) {
        position = GAUGE_MAX;
    }
    gGameWork.mGaugeModelFrameIndex = MapRange(position, 0, GAUGE_MAX, 0, level);
    rec->mSignals |= 8;
    if (gGameWork.mGaugeWaitingForZero == TRUE && zone == 0) {
        gGameWork.mGaugeWaitingForZero = FALSE;
    }
    if (gGameWork.mGaugeWaitingForZero == FALSE && zone > gGameWork.mGaugeMaxZone) {
        gGameWork.mGaugeMaxZone = zone;
    }
    gGameWork.mGaugeResult = 0;
    type = gGameWork.mGaugeType;
    switch (type) {
        case 0:
            if (gGameWork.mGaugeMaxZone != 0) {
                if (gGameWork.mGaugeMaxZone == 2) {
                    gGameWork.mGaugeResult = 1;
                }
            }
            break;
        case 1:
            if (zone == 0) {
                if (gGameWork.mGaugeMaxZone != 0) {
                    if (gGameWork.mGaugeMaxZone == 1) {
                        gGameWork.mGaugeResult = 1;
                    } else {
                        gGameWork.mGaugeResult = 2;
                    }
                }
            }
            break;
        case 2:
            if (zone == 1) {
                gGameWork.mGaugeZoneFrames++;
                if (gGameWork.mGaugeZoneFrames >= sGaugeTypeFrameCounts[type]) {
                    gGameWork.mGaugeResult = 1;
                }
            } else if (gGameWork.mGaugeZoneFrames != 0) {
                gGameWork.mGaugeResult = 2;
            }
            break;
    }
    if (gGameWork.mGaugeResult != 0) {
        if (gGameWork.mGaugeResult == 1) {
            PlayWaveKeepAlive(0xdc, 100, 0, 0x40, 0xffff, 0);
            gGameWork.mGaugeHitFrameIndex = 0;
            gGameWork.mGaugeHitTargetIndex = gGameWork.mGaugeTargetIndex;
            gGameWork.mGaugeDrainPending = TRUE;
            if (rec->mSpriteShown == TRUE && rec->mInfo.mStageSprite == gGameWork.mGaugeType) {
                amount = sGaugeMatchPercents[gGameWork.mGaugeType];
            } else {
                amount = sGaugePercents[gGameWork.mGaugeType];
            }
            AddPercent(rec, amount, 0, 1);
            gGameWork.mGaugePercentAdded += amount;
            gGameWork.mGaugeHitCount++;
            if (gGameWork.mGaugeHitCount >= sGaugeHitCounts[gGameWork.mGaugeType]) {
                gGameWork.mGaugeTargetIndex = NextRandom() % 7;
                gGameWork.mGaugeHitCount = 0;
                gGameWork.mGaugeWaitingForZero = TRUE;
            }
        }
        gGameWork.mGaugeMaxZone = 0;
        gGameWork.mGaugeZoneFrames = 0;
    }
    gGameWork.mGaugeTimer--;
    if (gGameWork.mGaugeTimer <= 0) {
        if (gGameWork.mGaugePercentAdded != 0) {
            StopGauge(1);
        } else {
            StopGauge(0);
        }
    }
}

void UpdatePanel(int stage) {
    StageRec *rec;
    int top;
    int bottom;
    int i;
    int x;
    int y;
    int id;
    int alpha;
    const Font *font;
    u8 kind;
    int value;
    Vec3 normal;
    u32 key;
    int gauge;
    StageMapView *fade = &gGameWork.mStageMapView;

    if (stage != -1) {
        rec = &gStages[stage];
    } else {
        rec = NULL;
    }
    if (!(stage >= -1 && stage < STAGE_MAX)) {
        OS_Terminate();
    }
    EaseLevel(&gGameWork.mPanelLevel, 4);
    alpha = MapRange(gGameWork.mPanelLevel, 0, 0x4000, 0x100, 0);
    switch (gGameWork.mPanelState) {
        case 0:
            if (gSystemState.mFlags & 0x800) {
                OS_Terminate();
            }
            EaseToward(&fade->mPanelButtonOffsetX, 0, 4);
            DrawButtonIfStateSet(fade->mPanelButtonOffsetX + 0xff, 0x5f, 0, 0, 0x8c, 0x5a, 0xc8, 0, 0, 0, 0, 0x167, 1,
                                 0, 0, 0, &gGameWork.mButton0bDrawState);
            DrawButtonIfStateSet(fade->mPanelButtonOffsetX + 0xff, 0x7d, 0, 0, 0x8c, 0xd, 0xc4, 0, 0, 0, 0, 0x167, 1, 0,
                                 0, 0, &gGameWork.mButton0dDrawState);
            top = -1;
            bottom = -1;
            break;
        case 1:
            EaseToward(&fade->mPanelButtonOffsetX, 0, 4);
            DrawButtonIfStateSet(fade->mPanelButtonOffsetX + 0xff, 0x23, 0, 0, 0x8c, 0xa, 0xbc, 0, 0, 0, 0, 0x167, 1, 0,
                                 0, 0, &gGameWork.mButton0aDrawState);
            DrawButtonIfStateSet(fade->mPanelButtonOffsetX + 0xff, 0x5f, 0, 0, 0x8c, 0xb, 0xc8, 0, 0, 0, 0, 0x167, 1, 0,
                                 0, 0, &gGameWork.mButton0bDrawState);
            DrawButtonIfStateSet(fade->mPanelButtonOffsetX + 0xff, 0x7d, 0, 0, 0x8c, 0xd, 0xc4, 0, 0, 0, 0, 0x167, 1, 0,
                                 0, 0, &gGameWork.mButton0dDrawState);
            if (stage == -1 || rec == NULL) {
                OS_Terminate();
            }
            if (rec->mInfo.mPercent == STAGE_PERCENT_MAX) {
                DrawButtonIfStateSet(fade->mPanelButtonOffsetX + 0xff, 0x41, 0, 0, 0x8c, 0xc, 0xcc, 0, 0, 0, 0, 0x167,
                                     1, 0, 0, 0, &gGameWork.mButton0cDrawState);
            } else {
                DrawButtonIfStateSet(fade->mPanelButtonOffsetX + 0xff, 0x41, 0, 0, 0x8c, 0xc, 0xcc, 0, 0, 0, 0, 0x167,
                                     0, 0, 0, 0, &gGameWork.mButton0cDrawState);
            }
            top = -1;
            bottom = 0xe;
            break;
        case 2:
            DrawButtonEx(0x39 - alpha, 0x12, 0, 0, 0x8c, 0, 0xd9, GetText(0x17), gFont02f6, 0, 0, 0, 0, 0, 0, 0);
            DrawButtonEx(alpha + 0xff, 0x23, 0, 0, 0x8c, 0xf, 0xc0, 0, 0, 0, 0, 0x167, 1, 0, 0, 0);
            DrawButtonEx(alpha + 0xff, 0x41, 0, 0, 0x8c, 0x10, 0xc2, 0, 0, 0, 0, 0x167, 1, 0, 0, 0);
            top = -1;
            bottom = 0x11;
            break;
        case 3:
            x = 0x39 - alpha;
            DrawSprite(0xda, x, 0x12, 0x8c, 1);
            DrawText(x, 0x12, gFont02f6, GetText(0x10), 0, 0xf0, 0x10, 1);
            gMapState.mCamera.mView.mPolygonId = 1;
            DrawSprite(0x800017, 0, 0, 0x64, 1);
            for (i = 0, y = 0x54; i < 3; i++, y += 0x16) {
                id = gGameWork.mChoiceOrder[i];
                AddTouchButtonWithSounds(i + 0x19, 0x10, y, -1, -1, 0x41, 0, 0x167);
                if (i == gGameWork.mPanelRow) {
                    font = gFont0672;
                } else {
                    font = gFont0593;
                }
                DrawText(0x16, y, font, GetText(gGameWork.mChoiceTextIndices[id] + 0x229), 0, 0xf0, 0x10, 1);
            }
            DrawSprite(0x800041, 0x10, gGameWork.mPanelRow * 0x16 + 0x54, 0x5f, 1);
            if (TestButtonRange(TOUCH_PRESSED, 0x19, 0x1b) == TRUE) {
                id = (u16) gTouchInput.mTrail.mTouchState.mButtonState - 0x19;
                if (gGameWork.mPanelRow != id) {
                    gGameWork.mPanelRow = id;
                }
            }
            top = 0x17;
            bottom = 0x18;
            break;
        case 4:
            DrawSprite(0xda, 0x39, 0x12, 0x8c, 1);
            DrawText(0x39, 0x12, gFont02f6, GetText(0x10), 0, 0xf0, 0x10, 1);
            DrawSprite(0x18, 0, 0, 0x8c, 1);
            DrawText(0x12, 0x96, gFont0593, GetText(gGameWork.mChoiceTextIndices[0] + 0x229), 0, 0xdc, 0x10, 1);
            top = -1;
            bottom = 0x12;
            break;
        case 5:
            x = 0x39 - alpha;
            DrawSprite(0xde, x, 0x12, 0x8c, 1);
            DrawText(x, 0x12, gFont02f6, GetText(0x11), 0, 0xf0, 0x10, 1);
            rec->mMoveAngle += AngleDelta(rec->mMoveAngle, 0) / 8;
            if (gGameWork.mGaugeStopped == FALSE) {
                for (i = 0; i < 3; i++) {
                    DrawButtonEx(i * 0x32 + 0x3a, 0x60, 0, 0, 0x8c, i + 0x1e, i * 2 + 0xdf, 0, 0, 0, 0, 0x167, 1, 0, 0,
                                 0);
                }
            }
            top = -1;
            bottom = 0x12;
            break;
        case 6:
            x = 0x39 - alpha;
            DrawSprite(0xdb, x, 0x12, 0x8c, 1);
            DrawText(x, 0x12, gFont02f6, GetText(0x15), 0, 0xf0, 0x10, 1);
            DrawGauge(gGameWork.mMicGaugeValue, 0, 3000, gGameWork.mGaugeTargetIndex, gGameWork.mGaugeWidthIndex,
                      0x2c - alpha, 0x96, 1, &kind, &value);
            if (gSystemState.mVolumeRampTimer) {
                DrawText(0x80, 0x60, gFont02f6, GetText(0xd3), 2, 0xc0, 0x10, 1);
            }
            if (!(gSystemState.mFlags & 0x800)) {
                OS_Terminate();
            }
            if (UpdateMicBandsAndGetLevel(((int) (7 - gLanguageMicAndSaveSlot.mMicLevel) + 1) * 25)) {
                if (gGameWork.mMicNonzeroLevelCount < 3) {
                    gGameWork.mMicNonzeroLevelCount++;
                }
            } else {
                if (gGameWork.mMicNonzeroLevelCount > 0) {
                    gGameWork.mMicNonzeroLevelCount--;
                }
            }
            if (gLanguageMicAndSaveSlot.mMicLevel > 7) {
                OS_Terminate();
            }
            id = MapRange(gGameWork.mMicGaugeValue, 0, 3000, sMicGaugeMinPerFrame[gLanguageMicAndSaveSlot.mMicLevel],
                          sMicGaugeMaxPerFrame[gLanguageMicAndSaveSlot.mMicLevel]);
            if (gGameWork.mMicNonzeroLevelCount == 0) {
                id = 0;
            }
            if (gGameWork.mGaugeDrainPending == TRUE) {
                if (gGameWork.mMicGaugeValue <= 0x100) {
                    gGameWork.mGaugeDrainPending = FALSE;
                }
            } else {
                gGameWork.mMicGaugeValue += id;
            }
            rec->mSecondAngle += AngleDelta(rec->mSecondAngle, 0) / 8;
            rec->mRollAngle += AngleDelta(rec->mRollAngle, 0) / 8;
            if (rec->mMoveAngle > gGameWork.mPrevMoveAngle) {
                gGameWork.mStageTurnValue += 0x100;
            }
            gGameWork.mPrevMoveAngle = rec->mMoveAngle;
            if (gGameWork.mStageTurnValue > 4) {
                gGameWork.mStageTurnValue -= 4;
            }
            UpdateGauge(kind, value);
            top = -1;
            bottom = 0x21;
            break;
        case 7: {
            int speed;
            int ground;

            x = 0x39 - alpha;
            DrawSprite(0xdc, x, 0x12, 0x8c, 1);
            DrawText(x, 0x12, gFont02f6, GetText(0x16), 0, 0xf0, 0x10, 1);
            DrawGauge(rec->mPos.y - 0x32000, 0, 0x12c000, gGameWork.mGaugeTargetIndex, gGameWork.mGaugeWidthIndex,
                      0x2c - alpha, 0x96, 1, &kind, &value);
            if (gSystemState.mTouchPressed) {
                speed = rec->mPos.y / 0xc800;
                if (speed < 0) {
                    speed = -speed;
                }
                if ((speed < 40 ? speed : 40) < 0) {
                    speed = 0;
                } else if (speed >= 40) {
                    speed = 40;
                }
                rec->mPosYPerFrame = -MapRange(speed, 0, 40, 10, 20) << 12;
            }
            rec->mPos.y = rec->mPos.y + rec->mPosYPerFrame;
            rec->mPosYPerFrame = rec->mPosYPerFrame - 2000.0f;
            ground = GetFloorHeightEx(rec->mPos.x, rec->mPos.z, rec->mPos.y + 0xc800, 0, 0, NULL, &normal) + 0x32000;
            if (rec->mPos.y < ground) {
                speed = rec->mPosYPerFrame >= 0.0f ? rec->mPosYPerFrame : 0.0f - rec->mPosYPerFrame;
                if ((speed < 30000 ? speed : 30000) < 0) {
                    speed = 0;
                } else if (speed >= 30000) {
                    speed = 30000;
                }
                speed = MapRange(speed, 0, 30000, 0, 0x30);
                rec->mPosYPerFrame = (0.0f - rec->mPosYPerFrame) * speed / 64.0f;
                rec->mPos.y = ground;
                if (rec->mPosYPerFrame >= 5000.0f) {
                    PlayWaveKeepAlive(0x27, 100, 0, 0x40, 0xffff, 0);
                }
            }
            UpdateGauge(kind, value);
            top = -1;
            bottom = 0x21;
            break;
        }
        case 8:
            x = 0x39 - alpha;
            DrawSprite(0xdd, x, 0x12, 0x8c, 1);
            DrawText(x, 0x12, gFont02f6, GetText(0x19), 0, 0xf0, 0x10, 1);
            DrawGauge(gGameWork.mTouchGaugeValue, 0, 1000, gGameWork.mGaugeTargetIndex, gGameWork.mGaugeWidthIndex,
                      0x2c - alpha, 0x96, 1, &kind, &value);
            if (gSystemState.mTouchPressed) {
                gGameWork.mStageMapView.mPrevTouchX = gSystemState.mTouchX;
                gGameWork.mStageMapView.mPrevTouchY = gSystemState.mTouchY;
            } else if (gSystemState.mTouchDown) {
                gGameWork.mTouchGaugeValue += (gGameWork.mStageMapView.mPrevTouchX - gSystemState.mTouchX >= 0
                                                   ? gGameWork.mStageMapView.mPrevTouchX - gSystemState.mTouchX
                                                   : -(gGameWork.mStageMapView.mPrevTouchX - gSystemState.mTouchX)) +
                                              (gGameWork.mStageMapView.mPrevTouchY - gSystemState.mTouchY >= 0
                                                   ? gGameWork.mStageMapView.mPrevTouchY - gSystemState.mTouchY
                                                   : -(gGameWork.mStageMapView.mPrevTouchY - gSystemState.mTouchY));
                gauge = gGameWork.mTouchGaugeValue;
                if ((gauge < 1000 ? gauge : 1000) < 0) {
                    gauge = 0;
                } else if (gauge >= 1000) {
                    gauge = 1000;
                }
                gGameWork.mTouchGaugeValue = gauge;
                gGameWork.mStageMapView.mPrevTouchX = gSystemState.mTouchX;
                gGameWork.mStageMapView.mPrevTouchY = gSystemState.mTouchY;
            }
            if (gGameWork.mTouchGaugeValue > 0) {
                gGameWork.mTouchGaugeValue -= 8;
            }
            UpdateGauge(kind, value);
            top = -1;
            bottom = 0x21;
            break;
    }
    if (top >= 0) {
        DrawButtonEx(alpha + 0xff, 0xa1, 0, 0, 0x8c, top, 0x15, 0, 0, 0, 0, 0x17d, 1, 0, 0, 0);
    }
    if (bottom >= 0) {
        DrawButtonEx(0, 0xa1, 0, 0, 0x8c, bottom, 0xe, 0, 0, 0, 0, 0x5a, 1, 0, 0, 0);
    }
    key = (u16) gTouchInput.mTrail.mTouchState.mButtonState;
    if ((gTouchInput.mTrail.mTouchState.mButtonState & TOUCH_RELEASED) && key != 0xffff &&
        gGameWork.mButtonsEnabled == TRUE) {
        switch (key) {
            case 0xa:
                gGameWork.mPanelState = 2;
                gGameWork.mAmountAnimId = 0;
                gGameWork.mGaugeStopped = FALSE;
                gGameWork.mPanelLevel = 0;
                fade->mPanelButtonOffsetX = 0x28;
                SetTextAndImage(-2, 0, 0);
                break;
            case 0xb:
                PushState(GAME_STATE_SLOT_SCREEN);
                PopState();
                break;
            case 0xc:
                PushState(GAME_STATE_MODE_SELECT);
                PopState();
                break;
            case 0xd:
                gGameWork.mSelectedStageIndex = -1;
                PushState(GAME_STATE_MAP_MENU);
                PopState();
                break;
            case 0xe:
                gGameWork.mSelectedStageIndex = -1;
                gGameWork.mStageMapView.mLookAt.x = gMapState.mCamera.mLookAtGoal.x;
                gGameWork.mStageMapView.mLookAt.y = gMapState.mCamera.mLookAtGoal.y;
                gGameWork.mStageMapView.mLookAt.z = gMapState.mCamera.mLookAtGoal.z;
                fade->mPanelButtonOffsetX = 0x28;
                break;
            case 0xf: {
                int permutationIndex;
                int base;
                int first;
                int ok;
                int groupIndex;
                int idx;

                gGameWork.mPanelState = 3;
                gGameWork.mPanelRow = 0;
                gGameWork.mGaugeType = 3;
                gGameWork.mGaugeTimer = 0;
                gGameWork.mPanelLevel = 0;
                SetTextAndImage(-2, 0, 0);
                permutationIndex = NextRandom() % 6;
                if (!(permutationIndex * 3 + 2 < 18)) {
                    OS_Terminate();
                }
                gGameWork.mChoiceOrder[0] = sPermutationsOf3[permutationIndex][0];
                gGameWork.mChoiceOrder[1] = sPermutationsOf3[permutationIndex][1];
                gGameWork.mChoiceOrder[2] = sPermutationsOf3[permutationIndex][2];
                base = rec->mInfo.mKind * 0x68;
                first = base + 0x1a;
                ok = FALSE;
                if (rec->mInfo.mGrade != 0 && rec->mInfo.mGrade - 1 < 12) {
                    ok = TRUE;
                }
                if (!ok) {
                    OS_Terminate();
                }
                idx = rec->mInfo.mGrade - 1;
                groupIndex = NextRandom() % sGradeTextCounts[idx];
                groupIndex += sGradeTextStarts[idx];
                gGameWork.mChoiceGroupTextIndex = base + groupIndex;
                for (i = 0; i < 3; i++) {
                    gGameWork.mChoiceTextIndices[i] = first + (groupIndex * 3 + i);
                }
                break;
            }
            case 0x10:
                gGameWork.mPanelState = 5;
                gGameWork.mGaugeStopped = FALSE;
                gGameWork.mPanelLevel = 0;
                break;
            case 0x11:
                gGameWork.mPanelState = 1;
                break;
            case 0x12:
                ClearObjSlots();
                gGameWork.mPanelState = 2;
                gGameWork.mGaugeStopped = FALSE;
                gGameWork.mPanelLevel = 0;
                gGameWork.mAmountAnimId = 0;
                rec->mSignals |= 2;
                rec->mPos.y =
                    GetFloorHeightEx(rec->mPos.x, rec->mPos.z, rec->mPos.y + 0xc800, 0, 0, NULL, NULL) + 0x32000;
                break;
            case 0x17: {
                int got;

                gGameWork.mPanelState = 4;
                if (gGameWork.mChoiceOrder[gGameWork.mPanelRow] == 0) {
                    if (gGameWork.mGaugeType >= 4) {
                        OS_Terminate();
                    }
                    if (rec->mSpriteShown == TRUE && rec->mInfo.mStageSprite == gGameWork.mGaugeType) {
                        id = sGaugeMatchPercents[gGameWork.mGaugeType];
                    } else {
                        id = sGaugePercents[gGameWork.mGaugeType];
                    }
                    gGameWork.mPercentGained = 1;
                    gGameWork.mGaugePercentAdded = id;
                    AddPercent(rec, id, 1, 1);
                } else {
                    gGameWork.mPercentGained = 0;
                    gGameWork.mGaugePercentAdded = 0;
                }
                got = gGameWork.mGaugePercentAdded == 0 ? 0 : 2;
                StartAmountAnimAndWave(rec, gGameWork.mGaugePercentAdded == 0 ? 0 : 2, 1);
                AddAmountObjSlots(got + 0x1b, 0x80, 0x60, gGameWork.mGaugePercentAdded);
                if (gGameWork.mGaugeType >= 4) {
                    OS_Terminate();
                }
                if (got == 2 && rec->mSpriteShown == TRUE && rec->mInfo.mStageSprite == gGameWork.mGaugeType) {
                    rec->mSpriteShown = FALSE;
                    SetOtherStageSprite(&rec->mInfo);
                }
                break;
            }
            case 0x18:
                gGameWork.mPanelState = 2;
                gGameWork.mGaugeStopped = FALSE;
                gGameWork.mPanelLevel = 0;
                break;
            case 0x1e:
                gGameWork.mPanelState = 6;
                StartGauge(0);
                gGameWork.mStageTurnValue = 0;
                gGameWork.mUnk_0004 = 8;
                gGameWork.mPrevMoveAngle = 0;
                gGameWork.mPanelLevel = 0;
                SetTextAndImage(-2, 0, 0);
                break;
            case 0x1f:
                gGameWork.mPanelState = 7;
                StartGauge(1);
                rec->mPosYPerFrame = -60000.0f;
                rec->mMoveAngle = 0xe000;
                rec->mSecondAngle = 0;
                rec->mRollAngle = 0;
                gGameWork.mPanelLevel = 0;
                SetTextAndImage(-2, 0, 0);
                break;
            case 0x20:
                gGameWork.mPanelState = 8;
                StartGauge(2);
                rec->mMoveAngle = 0xe000;
                rec->mSecondAngle = 0;
                rec->mRollAngle = 0;
                gGameWork.mPanelLevel = 0;
                SetTextAndImage(-2, 0, 0);
                break;
            case 0x21:
                StopGauge(0);
                break;
            case 0x29:
                // No action; the original's jump table runs up to this key.
                break;
            case 0x5a:
                gGameWork.mUnslottedVisible = FALSE;
                PushState(GAME_STATE_SLOT_SCREEN);
                PopState();
                break;
        }
    }
}

void SetupSlotScreen(void) {
    int stage;
    int id;

    SetFaded(3);
    UpdateSystemAndWait();
    ResetKeys();
    ResetVramBanks();
    ReleaseTextureLayers();
    SetLcdSwap(1);
    SetupTextureLayer(0x10cb, 0x10ca, 0x10cc, 0x82, 1);
    SetupTextureLayer(0x10cb, 0x10ca, 0x10cc, 0x82, 2);
    SetupGxDisplay();
    gSlotAndViewerState.mSlotChanged = 0;
    gSlotAndViewerState.mUnslottedStageIndex = gGameWork.mSelectedStageIndex;
    memcpy(gSavedSlotStages, gGameWork.mSlotStages, 0xc);
    gSlotAndViewerState.mEntryCursor = -1;
    gGameWork.mSelectedSlotIndex = 1;
    if (gGameWork.mStageCount <= 3) {
        gGameWork.mUnslottedVisible = FALSE;
    } else {
        gGameWork.mUnslottedVisible = TRUE;
        if (gGameWork.mSelectedStageIndex != -1) {
            int slot = FindStageSlot(gGameWork.mSelectedStageIndex);
            if (slot != -1) {
                gSlotAndViewerState.mUnslottedStageIndex = FindFirstUnslottedStage();
                gGameWork.mSelectedSlotIndex = slot;
            }
        } else {
            gSlotAndViewerState.mUnslottedStageIndex = FindFirstUnslottedStage();
        }
    }
    stage = gGameWork.mSelectedStageIndex;
    if (stage == -1) {
        id = 0x237;
    } else {
        id = gStages[stage].mInfo.mStageId + 0xdb3;
    }
    LoadImage(id, 1);
    LoadImage(gGameWork.mUnslottedVisible == TRUE ? 0x10ce : 0x10cd, 2);
}

void UpdateSlotScreen(void) {
    StageRec *sel;
    int ox;
    int oy;
    int i;
    int stageIndex;
    int x;
    int y;
    int sub;

    if (gSlotAndViewerState.mUnslottedStageIndex != -1) {
        sel = &gStages[gSlotAndViewerState.mUnslottedStageIndex];
    } else {
        sel = NULL;
    }
    UpdateSlotScreenInput();
    if (gGameWork.mPrevSelectedStageIndex != gGameWork.mSelectedStageIndex) {
        LoadStageOrTextImage(gGameWork.mSelectedStageIndex, 1);
        gGameWork.mPrevSelectedStageIndex = gGameWork.mSelectedStageIndex;
    } else if (gGameWork.mSelectedStageIndex == -1 && gGameWork.mTextImageChanged == TRUE) {
        LoadStageOrTextImage(gGameWork.mSelectedStageIndex, 1);
    }
    DrawTableEntryRowAndHandleButtons(gGameWork.mSelectedStageIndex, &gSlotAndViewerState.mEntryCursor, 0x80, 0xa1, 2,
                                      0);
    if (gSlotAndViewerState.mEntryCursor == -1) {
        DrawStageInfo(gGameWork.mSelectedStageIndex, 1);
    }
    if (gGameWork.mUnslottedVisible == TRUE) {
        ox = 0;
        oy = 0;
    } else {
        ox = -0x2e;
        oy = 0x14;
    }
    DrawText(0x3a, 0x11, gFont02f6, GetText(0x27), 0, 0xf0, 0x10, 2);
    DrawText(ox + 0xad, oy + 0x26, gFont02f6, GetText(0x28), 2, 0xf0, 0x10, 2);
    i = 0;
    y = oy + 0x4e;
    x = ox + 0x80;
    for (; i < 3; i++) {
        stageIndex = gGameWork.mSlotStages[i];
        if (stageIndex != -1) {
            if (stageIndex >= STAGE_MAX) {
                OS_Terminate();
            }
            DrawSprite(gStages[stageIndex].mInfo.mStageId + 0x1089, x, y, 0x64, 2);
            DrawSprite(0x1088, x, y, 0x66, 2);
            if (stageIndex == gGameWork.mSelectedStageIndex) {
                sub = (gSystemState.mElapsedFrames >> 1) & 7;
            } else {
                sub = 0;
            }
            if (stageIndex == gGameWork.mSelectedStageIndex ||
                (gGameWork.mUnslottedVisible == TRUE && i == gGameWork.mSelectedSlotIndex)) {
                DrawSprite(0x11c6 + sub, x, y, 0x65, 2);
            }
        } else {
            DrawSprite(0x1088, x, y, 0x66, 2);
        }
        if (gSystemState.mTouchDown == 1 && Length2d(gSystemState.mTouchX - x, gSystemState.mTouchY - y + 0xc) < 0x10 &&
            gGameWork.mSelectedStageIndex != stageIndex) {
            if (stageIndex != -1) {
                gGameWork.mSelectedStageIndex = stageIndex;
            }
            gGameWork.mSelectedSlotIndex = i;
            gSlotAndViewerState.mEntryCursor = -1;
            PlayWaveKeepAlive(0x167, 0x64, 0, 0x40, 0xffff, 0);
        }
        x += 0x2d;
    }
    if (gGameWork.mUnslottedVisible == TRUE) {
        stageIndex = gSlotAndViewerState.mUnslottedStageIndex;
        DrawSprite(sel->mInfo.mStageId + 0x1089, 0x32, 0x4e, 0x64, 2);
        DrawSprite(0x1088, 0x32, 0x4e, 0x66, 2);
        if (gSlotAndViewerState.mUnslottedStageIndex == gGameWork.mSelectedStageIndex) {
            sub = (gSystemState.mElapsedFrames >> 1) & 7;
        } else {
            sub = 0;
        }
        DrawSprite(0x11be + sub, 0x32, 0x4e, 0x65, 2);
        if (gSystemState.mTouchDown == 1 && Length2d(gSystemState.mTouchX - 0x32, gSystemState.mTouchY - 0x42) < 0x10 &&
            gGameWork.mSelectedStageIndex != stageIndex) {
            if (stageIndex != -1) {
                gGameWork.mSelectedStageIndex = stageIndex;
            }
            gSlotAndViewerState.mEntryCursor = -1;
            PlayWaveKeepAlive(0x167, 0x64, 0, 0x40, 0xffff, 0);
        }
        DrawButtonEx(0x38, 0x77, 0, 0, 0xc8, 0x200, 0x11d2, GetText(0x29), gFont02f6, 2, 0, 0x17d, 1, 0, 0, 0);
        ox += 0x80;
        oy += 0x4e;
        DrawSprite(0x11d1, ox + gGameWork.mSelectedSlotIndex * 0x2d, oy, 0xc9, 2);
    }
    if (gGameWork.mUnslottedVisible == TRUE && gGameWork.mStageCount >= 5) {
        DrawButton(0x1b, 0x29, 0x110, 0x12, 0, 0x20, 0, 1);
        DrawButton(0x4e, 0x29, 0x109, 0x10, 0, 0x10, 0, 1);
    }
    DrawButton(0, 0xa1, 0x102, 0xe, 0, 0, 0x5a, 1);
    if (gGameWork.mUnslottedVisible == TRUE && gSlotAndViewerState.mSlotChanged == 1) {
        DrawButton(0xff, 0xa1, 0x101, 0x15, 0, 0, 0x17d, 1);
    }
}

void LeaveSlotScreen(void) {
    ResetScreenObjAndAnimSlots();
}

void UpdateSlotScreenInput(void) {
    int i;

    if (TestButton(TOUCH_RELEASED, 0x109) && gGameWork.mUnslottedVisible == TRUE) {
        gSlotAndViewerState.mUnslottedStageIndex = gGameWork.mSelectedStageIndex =
            FindNextUnslottedStage(gSlotAndViewerState.mUnslottedStageIndex);
        PlayWaveKeepAlive(0x167, 0x64, 0, 0x40, 0xffff, 0);
    }
    if (TestButton(TOUCH_RELEASED, 0x110) && gGameWork.mUnslottedVisible == TRUE) {
        gSlotAndViewerState.mUnslottedStageIndex = gGameWork.mSelectedStageIndex =
            FindPrevUnslottedStage(gSlotAndViewerState.mUnslottedStageIndex);
        PlayWaveKeepAlive(0x167, 0x64, 0, 0x40, 0xffff, 0);
    }
    if (TestButton(TOUCH_RELEASED, 0x200)) {
        gSlotAndViewerState.mUnslottedStageIndex =
            SetSlotStage(gGameWork.mSelectedSlotIndex, gSlotAndViewerState.mUnslottedStageIndex);
        gSlotAndViewerState.mSlotChanged = 1;
    }
    if (TestButton(TOUCH_RELEASED, 0x101)) {
        gGameWork.mKeepCameraOnSetup = TRUE;
        PushState(GAME_STATE_STAGE_MAP);
        PopState();
    }
    if (TestButton(TOUCH_RELEASED, 0x102)) {
        for (i = 0; i < 3; i++) {
            SetSlotStage(i, gSavedSlotStages[i]);
        }
        gGameWork.mKeepCameraOnSetup = TRUE;
        PushState(GAME_STATE_STAGE_MAP);
        PopState();
    }
}

void GetTableEntrySpriteIds(StageInfo *info, int tableEntryId, int *iconId, int *amountSpriteId) {
    int index;
    int base;
    int amount;
    int requiredKind;

    index = FindTableEntryIndexUnbounded(tableEntryId);
    base = index * 0x14;
    amount = GetFileValue(0x1d9, base + 4);
    requiredKind = GetFileValue(0x1d9, base + 5);
    if (tableEntryId < 100) {
        *iconId = index + 0x10b4;
        *amountSpriteId = -1;
    } else if (tableEntryId < 200) {
        *iconId = 0x10c1;
        *amountSpriteId = amount / 10 + 0x113f;
    } else if (tableEntryId < 300) {
        *iconId = info->mKind + 0x10c2;
        *amountSpriteId = amount / 10 + 0x113f;
    } else if (tableEntryId < 400) {
        *iconId = requiredKind + 0x10c8;
        *amountSpriteId = amount / 10 + 0x113f;
    } else if (tableEntryId < 500) {
        *iconId = 0x10ce;
        *amountSpriteId = amount / 10 + 0x113f;
    }
}

void GetTableEntryInfoIds(StageInfo *info, int tableEntryId, int *textIndex, int *frameId, int *iconId,
                          int *amountSpriteId, int *kind, int *kindId) {
    int index;
    int amount;
    int requiredKind;
    int base;

    index = FindTableEntryIndexUnbounded(tableEntryId);
    base = index * 0x14;
    amount = GetFileValue(0x1d9, base + 4);
    requiredKind = GetFileValue(0x1d9, base + 5);
    if (kind != NULL) {
        *kind = GetFileValue(0x1d9, base + 3);
    }
    if (kindId != NULL) {
        *kindId = requiredKind;
    }
    if (tableEntryId < 100) {
        *textIndex = index;
        *frameId = 0x10ea;
        *iconId = index + 0x10cf;
        *amountSpriteId = -1;
        return;
    }
    *textIndex = tableEntryId / 100 + 0xc;
    if (tableEntryId < 200) {
        *frameId = 0x10eb;
        *iconId = 0x10dc;
        *amountSpriteId = amount / 10 + 0x10ee;
    } else if (tableEntryId < 300) {
        *frameId = 0x10ec;
        *iconId = info->mKind + 0x10dd;
        *amountSpriteId = amount / 10 + 0x10ee;
    } else if (tableEntryId < 400) {
        *frameId = 0x10ed;
        *iconId = requiredKind + 0x10dd;
        *amountSpriteId = amount / 10 + 0x10ee;
    } else if (tableEntryId < 500) {
        *frameId = 0x10ee;
        *iconId = 0x10e9;
        *amountSpriteId = amount / 10 + 0x10ee;
    }
}

void DrawTableEntryButton(StageInfo *info, s16 tableEntryId, u8 isSelected, int buttonId, int buttonX, int buttonY,
                          int layer, int flags) {
    int icon;
    int name;

    GetTableEntrySpriteIds(info, tableEntryId, &icon, &name);
    if (isSelected == 1) {
        DrawSprite(UpdateSprite(&gGameWork.mSelectionSprite), buttonX, buttonY, 0x93, layer);
    }
    if (!(flags & 4)) {
        AddTouchButtonWithSounds(buttonId, buttonX, buttonY, 0, 0, 0x10b4, 0, 0x167);
    }
    DrawSprite(icon, buttonX, buttonY, 0x94, layer);
    DrawSprite(name, buttonX + 8, buttonY - 4, 0x92, layer);
}

// Draws the table entry's three sprites on layer a (and sprite 0x80113f when b bit 0 is set), and its two texts. The
// texts depend on its kind (below 14, 14, 15 or 16; other kinds draw none) and always go to layer 1.
void DrawTableEntryInfo(StageInfo *info, s16 tableEntryId, int layer, int flags) {
    int frame;
    int icon;
    int level;
    int index;
    int kind;
    int kindId;

    GetTableEntryInfoIds(info, tableEntryId, &index, &frame, &icon, &level, &kind, &kindId);
    DrawSprite(frame, 0x35, 0x85, 0x96, layer);
    DrawSprite(icon, 0x35, 0x85, 0x8c, layer);
    DrawSprite(level, 0x4e, 0x7b, 0x82, layer);
    if (flags & 1) {
        DrawSprite(0x80113f, 5, 0xbf, 0xfa, layer);
    }
    if (kind < 0xe) {
        DrawText(0x5f, 0x93, gFont02f6, GetText(index + 0x8a), 0, 0xf0, 0x10, 1);
        DrawText(0x12, 0xa4, gFont0217, GetText(index + 0x9b), 0, 0xe8, 0xa, 1);
    } else if (kind == 0xe) {
        DrawText(0x5f, 0x93, gFont02f6, GetText(info->mKind + 0xb8), 0, 0xf0, 0x10, 1);
        DrawText(0x12, 0xa4, gFont0217, GetText(info->mKind + 0xac), 0, 0xe8, 0xa, 1);
    } else if (kind == 0xf) {
        DrawText(0x5f, 0x93, gFont02f6, GetText(kindId + 0xbe), 0, 0xf0, 0x10, 1);
        DrawText(0x12, 0xa4, gFont0217, GetText(kindId + 0xb2), 0, 0xe8, 0xa, 1);
    } else if (kind == 0x10) {
        DrawText(0x5f, 0x93, gFont02f6, GetText(index + 0x8a), 0, 0xf0, 0x10, 1);
        DrawText(0x12, 0xa4, gFont0217, GetText(index + 0x9b), 0, 0xe8, 0xa, 1);
    }
}

void DrawTableEntryRowAndHandleButtons(int stage, int *cursor, int x, int y, int layer, int flags) {
    StageRec *rec;
    int otherLayer;
    int i;
    u8 sel;
    int xx;
    StageInfo *info;

    if (stage != -1) {
        rec = &gStages[stage];
    } else {
        rec = NULL;
    }
    if (layer == 1) {
        otherLayer = 2;
    } else {
        otherLayer = 1;
    }
    if (!(stage >= -1 && stage < STAGE_MAX)) {
        OS_Terminate();
    }
    if (stage != -1) {
        DrawSprite(0xfeb, x + 2, y + 0xb, 0x96, layer);
        for (i = 0; i < 5; i++) {
            info = &rec->mInfo;
            sel = (*cursor == i);
            xx = x - 0x34;
            if (info->mTableEntryIds[i] >= 0) {
                DrawTableEntryButton(info, info->mTableEntryIds[i], sel, 0x500 + i, xx, y, layer, flags);
                if (sel) {
                    DrawTableEntryInfo(info, info->mTableEntryIds[i], otherLayer, flags);
                }
            } else if (flags & 2) {
                if (!(flags & 4)) {
                    AddTouchButtonWithSounds(0x500 + i, xx, y, 0, 0, 0x10b4, 0, 0x167);
                }
                if (sel) {
                    DrawSprite(UpdateSprite(&gGameWork.mSelectionSprite), xx, y, 0x93, layer);
                }
            }
            if (TestButton(TOUCH_PRESSED, 0x500 + i)) {
                *cursor = i;
            }
            x += 0x1a;
        }
    }
}

void SetupSharedModelViewer(void) {
    ResetVramBanks();
    ReleaseTextureLayers();
    ReleaseGxPool();
    SetupTextureLayer(0x10cb, 0x10ca, 0x10cc, 0, 1);
    InitGxPool(0x1c7, 0x1c6, 0x100, 0x10);
    SetLcdSwap(1);
    SetupGxDisplay();
    gSlotAndViewerState.mSharedModelIndex = 0;
    SetupSharedModel(0, 1);
}

void UpdateSharedModelViewer(void) {
    u32 sel;

    DrawSharedModel();
    if (gSystemState.mKeysPressed & 0x100) {
        sel = gSlotAndViewerState.mSharedModelIndex + 1;
        if (sel >= CountSharedModels() - 1) {
            sel = CountSharedModels() - 1;
        }
        gSlotAndViewerState.mSharedModelIndex = sel;
        SetupSharedModel(gSlotAndViewerState.mSharedModelIndex, 1);
    } else if (gSystemState.mKeysPressed & 0x200) {
        int prev = gSlotAndViewerState.mSharedModelIndex - 1;
        if (prev < 0) {
            prev = 0;
        }
        gSlotAndViewerState.mSharedModelIndex = prev;
        SetupSharedModel(gSlotAndViewerState.mSharedModelIndex, 1);
    }
}

void LeaveSharedModelViewer(void) {
    ResetScreenObjAndAnimSlots();
}

void BattleModelViewerCameraActionNop(void) {}

void SetupBattleModelViewer(void) {
    ResetVramBanks();
    ReleaseTextureLayers();
    ReleaseGxPool();
    SetupTextureLayer(0x10cb, 0x10ca, 0x10cc, 0, 1);
    InitGxPool(0x1c7, 0x1c6, 0x100, 0x10);
    SetLcdSwap(1);
    CopyFileChunkToFixedAddress(0x10d0);
    SetupMap(0xf87, 0, 0xf88, 0, 0, 0);
    gMapState.mCamera.mActionCallback = BattleModelViewerCameraActionNop;
    gMapState.mCamera.mView.mDrawLimit = 0x640;
    gMapState.mCamera.mView.mViewDistance = 0x128e000;
    memset(&gGameWork.mModelPos, 0, 0x44);
    GetMapEntryPosById(0, &gGameWork.mModelPos);
    gGameWork.mModelDrawMode &= ~7;
    InitModel(&gGameWork.mModel[0], 0, 0, 0, gModelAndSpriteScripts[0]);
    gSlotAndViewerState.mStageId = 0;
    gSlotAndViewerState.mSignalBit = 0;
}

void UpdateBattleModelViewer(void) {
    u8 order[5] = {0, 1, 2, 3, 4};
    u16 keys;

    SetCameraFromModel();
    DrawMap(gMapState.mCamera.mPosGoal.x, gMapState.mCamera.mPosGoal.z);
    DrawBattleModels();
    DrawFormattedTextOnLayer1(10, 10, "t:%i a:%i", gSlotAndViewerState.mSignalBit, gSlotAndViewerState.mStageId);
    keys = gSystemState.mKeysPressed;
    if (keys & 0x10) {
        if (gSlotAndViewerState.mSignalBit < 4) {
            gSlotAndViewerState.mSignalBit++;
            gGameWork.mModel[0].mEventKey = 0;
            gGameWork.mModel[0].mSignals |= 1 << order[gSlotAndViewerState.mSignalBit];
        }
    } else if (keys & 0x20) {
        if (gSlotAndViewerState.mSignalBit != 0) {
            gSlotAndViewerState.mSignalBit--;
            gGameWork.mModel[0].mEventKey = 0;
            gGameWork.mModel[0].mSignals |= 1 << order[gSlotAndViewerState.mSignalBit];
        }
    }
    if (keys & 0x40) {
        if (gSlotAndViewerState.mStageId < 0x26) {
            gSlotAndViewerState.mStageId++;
            SetupStageModels(gSlotAndViewerState.mStageId);
            gGameWork.mModel[0].mEventKey = 0;
            gGameWork.mModel[0].mSignals |= 1 << order[gSlotAndViewerState.mSignalBit];
        }
    } else if (keys & 0x80) {
        if (gSlotAndViewerState.mStageId != 0) {
            gSlotAndViewerState.mStageId--;
            SetupStageModels(gSlotAndViewerState.mStageId);
            gGameWork.mModel[0].mEventKey = 0;
            gGameWork.mModel[0].mSignals |= 1 << order[gSlotAndViewerState.mSignalBit];
        }
    }
}

void LeaveBattleModelViewer(void) {}

void ResetProgress(int readingSave) {
    int i;

    gGameWork.mReachedNodeIndex = 0;
    gGameWork.mLastNodeDone = FALSE;
    gGameWork.mNodeState = 0;
    gGameWork.mNodeStageCount = 0;
    gGameWork.mSelectedStageIndex = -1;
    gGameWork.mKeepCameraOnSetup = FALSE;
    gGameWork.mSelectionSignalPending = TRUE;
    gGameWork.mSaveRequested = FALSE;
    gGameWork.mProgressState = 1;
    gGameWork.mUnk_a568 = 0;
    gGameWork.mButton0aDrawState = 0;
    gGameWork.mButton0cDrawState = 0;
    gGameWork.mButton0dDrawState = 0;
    gGameWork.mButton0bDrawState = 0;
    gGameWork.mPercentObjectRemoved = FALSE;
    gGameWork.mButtonsEnabled = TRUE;
    SetTextAndImage(-1, 0, 0);
    gModeInfo.mTableRow = 0;
    for (i = 0; i < 5; i++) {
        gModeInfo.mBestScores[i] = 0;
    }
}

void ResetAllProgress(void) {
    ResetProgress(0);
    ResetStages(0);
    ResetSlots(0);
}

void ResetAndReadSaveSlot(void) {
    ResetProgress(1);
    ResetStages(1);
    ResetSlots(1);
    ReadSaveSlot(gLanguageMicAndSaveSlot.mSaveSlot);
}

// Only when OpenPromptScreen returns 1 (else nothing is saved): runs a 0x78-frame loop with the volume faded down.
// Once IsFadeState(3, FADE_STATE_CLEAR), it stores the stage offsets and writes the save: mode 0 the slot mSaveSlot
// (WriteSaveSlot), mode 1 every slot through WriteLanguageAndMic. Then closes the prompt screen.
void RunSaveScreen(int mode) {
    int local;
    int timer;
    int fired;
    int running = 1;

    if (OpenPromptScreen(&local, NULL) == TRUE) {
        timer = 0x78;
        fired = FALSE;
        StopAllWaves();
        // running is 1 here: VOLUME_FADE_DOWN.
        StartVolumeFade(running);
        do {
            timer--;
            if (timer == 0) {
                running = 0;
            }
            if (IsFadeState(3, FADE_STATE_CLEAR) != 0 && fired == FALSE) {
                fired = TRUE;
                StoreStageOffsets();
                switch (mode) {
                    case 0:
                        WriteSaveSlot(gLanguageMicAndSaveSlot.mSaveSlot);
                        break;
                    case 1:
                        WriteLanguageAndMic();
                        break;
                }
            }
            DrawSaveScreen();
            UpdateSoundCtl();
            UpdateSystemAndWait();
        } while (running == 1);
        StartVolumeFade(VOLUME_FADE_UP);
        ClosePromptScreen();
    }
}

// Row of table 0x1d9 whose column 2 holds id; -1 for id -1. Stops the program when no row holds id.
int FindTableEntryIndex(int id) {
    int i;

    if (id != -1) {
        for (i = 0; i < TABLE_ENTRY_COUNT; i++) {
            if (id == GetFileValue(0x1d9, i * 20 + 2)) {
                return i;
            }
        }
        if (i >= TABLE_ENTRY_COUNT) {
            OS_Terminate();
        }
    }
    return -1;
}

int GetTableEntryValue(int row, int column) {
    if ((u32) row >= TABLE_ENTRY_COUNT) {
        OS_Terminate();
    }
    if ((u32) (GetFileValueType(0x1d9, column + row * 20) - 2) <= 1) {
        return GetFileValue(0x1d9, column + row * 20);
    }
    return -1;
}

int GetTableEntryValueById(int id, int column) {
    int index = FindTableEntryIndex(id);

    if (index == -1) {
        OS_Terminate();
    }
    return GetTableEntryValue(index, column);
}

int GetNodeValue(int node, int column) {
    int index;

    if ((u32) node >= MAP_NODE_COUNT) {
        OS_Terminate();
    }
    index = column + node * 17;
    if ((u32) (GetFileValueType(0xda2, index) - 2) <= 1) {
        return GetFileValue(0xda2, index);
    }
    return -1;
}

int GetSelectedNodeStageId(int index) {
    int result;
    int other;

    if ((u32) index >= 3) {
        OS_Terminate();
    }
    if (gGameWork.mSelectedNodeIndex == -1) {
        OS_Terminate();
    }
    result = GetNodeValue(gGameWork.mSelectedNodeIndex, index + 8);
    if (IsReachedNodeSelected() == FALSE) {
        other = GetNodeValue(gGameWork.mSelectedNodeIndex, index + 11);
        if (other != -1) {
            result = other;
        }
    }
    return result;
}
