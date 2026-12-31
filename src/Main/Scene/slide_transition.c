#include <Main/Save/save_blocks.h>
#include <Main/System/save_data.h>
#include <Main/Input/mic_input.h>
#include <Main/System/random_angle.h>
#include <Main/System/screen_fade.h>
#include <Main/System/game_math.h>
#include <Main/System/bg_image.h>
#include <Main/Scene/stage_info_panel.h>
#include <Main/Scene/stage_map_menu.h>
#include <Main/System/state_flow.h>
#include <Main/System/prompt_screen.h>
#include <Main/System/sound_control.h>
#include <Main/Graphics/sprite_slots.h>
#include <Main/Scene/slide_transition.h>
#include <Main/System/game_util.h>
#include <Main/Graphics/text_draw.h>
#include <Main/Graphics/model.h>
#include <Main/Graphics/texture_blocks.h>
#include <Main/Sound/wave_player.h>
#include <Main/Graphics/script_data.h>
#include <Main/Input/touch_buttons.h>
#include <Main/System/system_init.h>
#include <Main/Graphics/gx_pool.h>
#include <nitro/os.h>
#include <stdio.h>

// The record buffer AllocSaveRecord returns; only its first 0x1c bytes (as in SaveRecord) are declared here.
typedef struct SaveRecordHead {
    u8 mUnk_00[0x10];
    s32 mWritten;
    s32 mReachedNodeIndex;
    s32 mLastNodeDone;
} SaveRecordHead;

// Steps and offsets of the title screen's sliding buttons, in 1/256 pixel per frame or pixel.
// Frames of the title intro timer.
#define TITLE_INTRO_FRAMES 0x4b0
// Touch buttons of the title screen's first slot button and of the mic edit's gain and level steps.
#define TITLE_BUTTON_SLOT_FIRST 0x704
#define TITLE_BUTTON_GAIN_DOWN 0x709
#define TITLE_BUTTON_GAIN_UP 0x70a
#define TITLE_BUTTON_LEVEL_DOWN 0x70b
#define TITLE_BUTTON_LEVEL_UP 0x70c
#define SLIDE_STEP 0x1e00
#define SLIDE_STEP_SMALL 0x780
#define SLIDE_FAR 0x18000
#define SLIDE_MID 0x8000
#define SLIDE_NEAR 0x4000

BOOL UpdateTitleSlide(void) {
    s32 nextOffset;
    int i;
    s32 sum;
    switch (gTitleScreen.mSlideState) {
        case TITLE_SLIDE_STATE_IN:
            switch (gTitleScreen.mState) {
                case 1:
                    if (gTitleScreen.mSlideDirection > 0) {
                        nextOffset = gTitleScreen.mSlideOffsets[0] + SLIDE_STEP;
                        if (nextOffset >= 0) {
                            nextOffset = 0;
                        }
                        gTitleScreen.mSlideOffsets[0] = nextOffset;
                        nextOffset = gTitleScreen.mSlideOffsets[1] + SLIDE_STEP;
                        if (nextOffset >= 0) {
                            nextOffset = 0;
                        }
                        gTitleScreen.mSlideOffsets[1] = nextOffset;
                        nextOffset = gTitleScreen.mSlideOffsets[2] + SLIDE_STEP;
                        if (nextOffset >= 0) {
                            nextOffset = 0;
                        }
                        gTitleScreen.mSlideOffsets[2] = nextOffset;
                    } else {
                        nextOffset = gTitleScreen.mSlideOffsets[0] - SLIDE_STEP;
                        if (nextOffset < 0) {
                            nextOffset = 0;
                        }
                        gTitleScreen.mSlideOffsets[0] = nextOffset;
                        nextOffset = gTitleScreen.mSlideOffsets[1] - SLIDE_STEP;
                        if (nextOffset < 0) {
                            nextOffset = 0;
                        }
                        gTitleScreen.mSlideOffsets[1] = nextOffset;
                        nextOffset = gTitleScreen.mSlideOffsets[2] - SLIDE_STEP;
                        if (nextOffset < 0) {
                            nextOffset = 0;
                        }
                        gTitleScreen.mSlideOffsets[2] = nextOffset;
                    }
                    if (gTitleScreen.mSlideOffsets[0] == 0 && gTitleScreen.mSlideOffsets[1] == 0 &&
                        gTitleScreen.mSlideOffsets[2] == 0) {
                        gTitleScreen.mSlideState = TITLE_SLIDE_STATE_IN_PLACE;
                    }
                    break;
                case 2:
                case 5:
                    if (gTitleScreen.mSlideDirection > 0) {
                        nextOffset = gTitleScreen.mSlideOffsets[0] + SLIDE_STEP;
                        if (nextOffset >= 0) {
                            nextOffset = 0;
                        }
                        gTitleScreen.mSlideOffsets[0] = nextOffset;
                        nextOffset = gTitleScreen.mSlideOffsets[1] + SLIDE_STEP;
                        if (nextOffset >= 0) {
                            nextOffset = 0;
                        }
                        gTitleScreen.mSlideOffsets[1] = nextOffset;
                        nextOffset = gTitleScreen.mSlideOffsets[2] + SLIDE_STEP;
                        if (nextOffset >= 0) {
                            nextOffset = 0;
                        }
                        gTitleScreen.mSlideOffsets[2] = nextOffset;
                    } else {
                        nextOffset = gTitleScreen.mSlideOffsets[0] - SLIDE_STEP;
                        if (nextOffset < 0) {
                            nextOffset = 0;
                        }
                        gTitleScreen.mSlideOffsets[0] = nextOffset;
                        nextOffset = gTitleScreen.mSlideOffsets[1] - SLIDE_STEP;
                        if (nextOffset < 0) {
                            nextOffset = 0;
                        }
                        gTitleScreen.mSlideOffsets[1] = nextOffset;
                        nextOffset = gTitleScreen.mSlideOffsets[2] - SLIDE_STEP;
                        if (nextOffset < 0) {
                            nextOffset = 0;
                        }
                        gTitleScreen.mSlideOffsets[2] = nextOffset;
                    }
                    nextOffset = gTitleScreen.mSlideOffsets[3] + SLIDE_STEP_SMALL;
                    if (nextOffset >= 0) {
                        nextOffset = 0;
                    }
                    gTitleScreen.mSlideOffsets[3] = nextOffset;
                    nextOffset = gTitleScreen.mSlideOffsets[4] - SLIDE_STEP_SMALL;
                    if (nextOffset < 0) {
                        nextOffset = 0;
                    }
                    gTitleScreen.mSlideOffsets[4] = nextOffset;
                    if (gTitleScreen.mSlideOffsets[0] == 0 && gTitleScreen.mSlideOffsets[1] == 0 &&
                        gTitleScreen.mSlideOffsets[2] == 0 && gTitleScreen.mSlideOffsets[3] == 0 && nextOffset == 0) {
                        gTitleScreen.mSlideState = TITLE_SLIDE_STATE_IN_PLACE;
                    }
                    break;
                case 4:
                    nextOffset = gTitleScreen.mSlideOffsets[0] + SLIDE_STEP_SMALL;
                    if (nextOffset >= 0) {
                        nextOffset = 0;
                    }
                    gTitleScreen.mSlideOffsets[0] = nextOffset;
                    nextOffset = gTitleScreen.mSlideOffsets[1] - SLIDE_STEP_SMALL;
                    if (nextOffset < 0) {
                        nextOffset = 0;
                    }
                    gTitleScreen.mSlideOffsets[1] = nextOffset;
                    for (i = 0; i < 1; i++) {
                        nextOffset = gTitleScreen.mSlideOffsets[i + 2] - SLIDE_STEP;
                        if (nextOffset < 0) {
                            nextOffset = 0;
                        }
                        gTitleScreen.mSlideOffsets[i + 2] = nextOffset;
                    }
                    sum = 0;
                    for (i = 0; i < 8; i++) {
                        sum += gTitleScreen.mSlideOffsets[i];
                    }
                    if (sum == 0) {
                        gTitleScreen.mSlideState = TITLE_SLIDE_STATE_IN_PLACE;
                    }
                    break;
                case 3:
                    nextOffset = gTitleScreen.mSlideOffsets[0] - SLIDE_STEP;
                    if (nextOffset < 0) {
                        nextOffset = 0;
                    }
                    gTitleScreen.mSlideOffsets[0] = nextOffset;
                    nextOffset = gTitleScreen.mSlideOffsets[4] - SLIDE_STEP_SMALL;
                    if (nextOffset < 0) {
                        nextOffset = 0;
                    }
                    gTitleScreen.mSlideOffsets[4] = nextOffset;
                    if (gTitleScreen.mSlideOffsets[0] == 0 && nextOffset == 0) {
                        gTitleScreen.mSlideState = TITLE_SLIDE_STATE_IN_PLACE;
                    }
                    break;
                case 6:
                    nextOffset = gTitleScreen.mSlideOffsets[0] - SLIDE_STEP;
                    if (nextOffset < 0) {
                        nextOffset = 0;
                    }
                    gTitleScreen.mSlideOffsets[0] = nextOffset;
                    nextOffset = gTitleScreen.mSlideOffsets[1] - SLIDE_STEP;
                    if (nextOffset < 0) {
                        nextOffset = 0;
                    }
                    gTitleScreen.mSlideOffsets[1] = nextOffset;
                    nextOffset = gTitleScreen.mSlideOffsets[3] + SLIDE_STEP_SMALL;
                    if (nextOffset >= 0) {
                        nextOffset = 0;
                    }
                    gTitleScreen.mSlideOffsets[3] = nextOffset;
                    nextOffset = gTitleScreen.mSlideOffsets[4] - SLIDE_STEP_SMALL;
                    if (nextOffset < 0) {
                        nextOffset = 0;
                    }
                    gTitleScreen.mSlideOffsets[4] = nextOffset;
                    if (gTitleScreen.mSlideOffsets[0] == 0 && gTitleScreen.mSlideOffsets[1] == 0 &&
                        gTitleScreen.mSlideOffsets[3] == 0 && nextOffset == 0) {
                        gTitleScreen.mSlideState = TITLE_SLIDE_STATE_IN_PLACE;
                    }
                    break;
            }
            break;
        case TITLE_SLIDE_STATE_OUT:
            switch (gTitleScreen.mState) {
                case 1:
                    nextOffset = gTitleScreen.mSlideOffsets[0] - SLIDE_STEP;
                    if (nextOffset < -SLIDE_FAR) {
                        nextOffset = -SLIDE_FAR;
                    }
                    gTitleScreen.mSlideOffsets[0] = nextOffset;
                    if (nextOffset <= -SLIDE_MID) {
                        nextOffset = gTitleScreen.mSlideOffsets[1] - SLIDE_STEP;
                        if (nextOffset < -SLIDE_FAR) {
                            nextOffset = -SLIDE_FAR;
                        }
                        gTitleScreen.mSlideOffsets[1] = nextOffset;
                    }
                    if (gTitleScreen.mSlideOffsets[1] <= -2 * SLIDE_MID) {
                        nextOffset = gTitleScreen.mSlideOffsets[2] - SLIDE_STEP;
                        if (nextOffset < -SLIDE_FAR) {
                            nextOffset = -SLIDE_FAR;
                        }
                        gTitleScreen.mSlideOffsets[2] = nextOffset;
                    }
                    if (gTitleScreen.mSlideOffsets[0] == -SLIDE_FAR && gTitleScreen.mSlideOffsets[1] == -SLIDE_FAR &&
                        gTitleScreen.mSlideOffsets[2] == -SLIDE_FAR) {
                        return TRUE;
                    }
                    break;
                case 2:
                case 5:
                    if (gTitleScreen.mSlideDirection > 0) {
                        nextOffset = gTitleScreen.mSlideOffsets[0] + SLIDE_STEP;
                        if (nextOffset >= SLIDE_FAR) {
                            nextOffset = SLIDE_FAR;
                        }
                        gTitleScreen.mSlideOffsets[0] = nextOffset;
                        if (nextOffset >= 2 * SLIDE_NEAR) {
                            nextOffset = gTitleScreen.mSlideOffsets[1] + SLIDE_STEP;
                            if (nextOffset >= SLIDE_FAR) {
                                nextOffset = SLIDE_FAR;
                            }
                            gTitleScreen.mSlideOffsets[1] = nextOffset;
                        }
                        if (gTitleScreen.mSlideOffsets[1] >= 4 * SLIDE_NEAR) {
                            nextOffset = gTitleScreen.mSlideOffsets[2] + SLIDE_STEP;
                            if (nextOffset >= SLIDE_FAR) {
                                nextOffset = SLIDE_FAR;
                            }
                            gTitleScreen.mSlideOffsets[2] = nextOffset;
                        }
                    } else {
                        nextOffset = gTitleScreen.mSlideOffsets[0] - SLIDE_STEP;
                        if (nextOffset < -SLIDE_FAR) {
                            nextOffset = -SLIDE_FAR;
                        }
                        gTitleScreen.mSlideOffsets[0] = nextOffset;
                        if (nextOffset <= -2 * SLIDE_NEAR) {
                            nextOffset = gTitleScreen.mSlideOffsets[1] - SLIDE_STEP;
                            if (nextOffset < -SLIDE_FAR) {
                                nextOffset = -SLIDE_FAR;
                            }
                            gTitleScreen.mSlideOffsets[1] = nextOffset;
                        }
                        if (gTitleScreen.mSlideOffsets[1] <= -4 * SLIDE_NEAR) {
                            nextOffset = gTitleScreen.mSlideOffsets[2] - SLIDE_STEP;
                            if (nextOffset < -SLIDE_FAR) {
                                nextOffset = -SLIDE_FAR;
                            }
                            gTitleScreen.mSlideOffsets[2] = nextOffset;
                        }
                    }
                    nextOffset = gTitleScreen.mSlideOffsets[3] - SLIDE_STEP_SMALL;
                    if (nextOffset < -SLIDE_NEAR) {
                        nextOffset = -SLIDE_NEAR;
                    }
                    gTitleScreen.mSlideOffsets[3] = nextOffset;
                    nextOffset = gTitleScreen.mSlideOffsets[4] + SLIDE_STEP_SMALL;
                    if (nextOffset >= SLIDE_NEAR) {
                        nextOffset = SLIDE_NEAR;
                    }
                    gTitleScreen.mSlideOffsets[4] = nextOffset;
                    sum = gTitleScreen.mSlideDirection * SLIDE_FAR;
                    if (gTitleScreen.mSlideOffsets[0] == sum && gTitleScreen.mSlideOffsets[1] == sum &&
                        gTitleScreen.mSlideOffsets[2] == sum && gTitleScreen.mSlideOffsets[3] == -SLIDE_NEAR &&
                        nextOffset == SLIDE_NEAR) {
                        return TRUE;
                    }
                    break;
                case 4:
                    nextOffset = gTitleScreen.mSlideOffsets[0] - SLIDE_STEP_SMALL;
                    if (nextOffset < -SLIDE_NEAR) {
                        nextOffset = -SLIDE_NEAR;
                    }
                    gTitleScreen.mSlideOffsets[0] = nextOffset;
                    nextOffset = gTitleScreen.mSlideOffsets[1] + SLIDE_STEP_SMALL;
                    if (nextOffset >= SLIDE_NEAR) {
                        nextOffset = SLIDE_NEAR;
                    }
                    gTitleScreen.mSlideOffsets[1] = nextOffset;
                    for (i = 0; i < 1; i++) {
                        nextOffset = gTitleScreen.mSlideOffsets[i + 2] + SLIDE_STEP;
                        if (nextOffset >= SLIDE_FAR) {
                            nextOffset = SLIDE_FAR;
                        }
                        gTitleScreen.mSlideOffsets[i + 2] = nextOffset;
                    }
                    if (gTitleScreen.mSlideOffsets[0] == -SLIDE_NEAR && gTitleScreen.mSlideOffsets[1] == SLIDE_NEAR) {
                        for (i = 0; i < 1; i++) {
                            if (gTitleScreen.mSlideOffsets[i + 2] < SLIDE_FAR) {
                                return FALSE;
                            }
                        }
                        return TRUE;
                    }
                    break;
                case 3:
                    nextOffset = gTitleScreen.mSlideOffsets[0] + SLIDE_STEP;
                    if (nextOffset >= SLIDE_FAR) {
                        nextOffset = SLIDE_FAR;
                    }
                    gTitleScreen.mSlideOffsets[0] = nextOffset;
                    nextOffset = gTitleScreen.mSlideOffsets[4] + SLIDE_STEP_SMALL;
                    if (nextOffset >= SLIDE_NEAR) {
                        nextOffset = SLIDE_NEAR;
                    }
                    gTitleScreen.mSlideOffsets[4] = nextOffset;
                    if (gTitleScreen.mSlideOffsets[0] == SLIDE_FAR && nextOffset == SLIDE_NEAR) {
                        return TRUE;
                    }
                    break;
                case 6:
                    nextOffset = gTitleScreen.mSlideOffsets[0] + SLIDE_STEP;
                    if (nextOffset >= SLIDE_FAR) {
                        nextOffset = SLIDE_FAR;
                    }
                    gTitleScreen.mSlideOffsets[0] = nextOffset;
                    if (nextOffset >= 4 * SLIDE_NEAR) {
                        nextOffset = gTitleScreen.mSlideOffsets[1] + SLIDE_STEP;
                        if (nextOffset >= SLIDE_FAR) {
                            nextOffset = SLIDE_FAR;
                        }
                        gTitleScreen.mSlideOffsets[1] = nextOffset;
                    }
                    nextOffset = gTitleScreen.mSlideOffsets[3] - SLIDE_STEP_SMALL;
                    if (nextOffset < -SLIDE_NEAR) {
                        nextOffset = -SLIDE_NEAR;
                    }
                    gTitleScreen.mSlideOffsets[3] = nextOffset;
                    nextOffset = gTitleScreen.mSlideOffsets[4] + SLIDE_STEP_SMALL;
                    if (nextOffset >= SLIDE_NEAR) {
                        nextOffset = SLIDE_NEAR;
                    }
                    gTitleScreen.mSlideOffsets[4] = nextOffset;
                    if (gTitleScreen.mSlideOffsets[0] == SLIDE_FAR && gTitleScreen.mSlideOffsets[1] == SLIDE_FAR &&
                        gTitleScreen.mSlideOffsets[3] == -SLIDE_NEAR && nextOffset == SLIDE_NEAR) {
                        return TRUE;
                    }
                    break;
            }
            break;
    }
    return FALSE;
}

// Also starts the slide-out in direction -1 or 1; UpdateTitleScreen moves to nextState once it is done.
void RequestTitleState(int nextState, int direction) {
    gTitleScreen.mNextState = nextState;
    gTitleScreen.mSlideState = TITLE_SLIDE_STATE_OUT;
    gTitleScreen.mSlideDirection = direction;
}

// Copies of gLanguageMicAndSaveSlot.mMicGain and mMicLevel that state 6's buttons change (0x709 / 0x70a and 0x70b /
// 0x70c). CloseMicEdit(1) writes them back when they differ.
typedef struct MicEdit {
    u32 mGain;
    u32 mLevel;
    // Falling peak of state 6's mic value: raised to each larger value, then lowered by one per frame. Drawn as sprite
    // 0xe01 + mPeak while not 0. 0 while gSystemState.mVolumeRampTimer is set.
    u32 mPeak;
} MicEdit;

static MicEdit sMicEdit;
WaveStream gTitleStream;
TitleScreen gTitleScreen;

// Also stops the title stream; CloseMicEdit starts it again.
void OpenMicEdit(void) {
    CloseWaveStream(&gTitleStream);
    sMicEdit.mGain = gLanguageMicAndSaveSlot.mMicGain;
    sMicEdit.mLevel = gLanguageMicAndSaveSlot.mMicLevel;
    SetupMic(0x400, gLanguageMicAndSaveSlot.mMicGain);
    StartMicSampling(0x82e, 0);
}

// With writeBack (button 0x101) writes the copies back and saves if they changed; else (0x102) drops them. Then starts
// the title stream again.
void CloseMicEdit(int writeBack) {
    ReleaseMic();
    if (writeBack != 0) {
        if (sMicEdit.mLevel != gLanguageMicAndSaveSlot.mMicLevel ||
            sMicEdit.mGain != gLanguageMicAndSaveSlot.mMicGain) {
            gLanguageMicAndSaveSlot.mMicGain = sMicEdit.mGain;
            gLanguageMicAndSaveSlot.mMicLevel = sMicEdit.mLevel;
            RunSaveScreen(1);
        }
    }
    OpenWaveStream(&gTitleStream, "BAK_strm_Title.raw", 0x5654);
}

void ResetTitleReturnState(void) {
    gTitleScreen.mReturnState = -1;
}

void SetupTitleImageAndModel(void) {
    ResetAndSetupGraphics(0, 0, 0x25e, 0x100, 0x10, 1, 2);
    SetupGxDisplay();
    StartModel(&gTitleScreen.mModel, 0x25d, 0x25c, 2, 0);
}

void SetupTitleScreen(void) {
    TitleScreen *titleScreen = &gTitleScreen;
    int i;
    SetupTitleImageAndModel();
    titleScreen->mState = gTitleScreen.mReturnState < 0 ? 1 : titleScreen->mReturnState;
    titleScreen->mNextState = -1;
    titleScreen->mReadSelected = FALSE;
    titleScreen->mAnySaveWritten = FALSE;
    titleScreen->mIntroTimer =
        (gGameWork.mFirstTitleSetup != FALSE && titleScreen->mReturnState < 0) ? 1 : TITLE_INTRO_FRAMES;
    titleScreen->mSlideDirection = -1;
    StartTitleSlideIn();
    if (titleScreen->mReturnState < 0) {
        titleScreen->mSpritePairDone = FALSE;
        titleScreen->mSpritePairOffset = 0x10000;
    } else {
        titleScreen->mSpritePairDone = TRUE;
        titleScreen->mSpritePairOffset = 0;
    }
    titleScreen->mReturnState = -1;
    gGameWork.mFirstTitleSetup = FALSE;
    gGameWork.mViewerReturnsToMap = FALSE;
    RequestTrack(0, 0x80);
    OpenWaveStream(&gTitleStream, "BAK_strm_Title.raw", 0x5654);
    for (i = 0; i < SAVE_SLOT_COUNT; i++) {
        SaveRecordHead *buf = AllocSaveRecord();
        ReadSaveBlock(i, buf, SAVE_BLOCK_ID);
        titleScreen->mSaveSlots[i].mWritten = buf->mWritten;
        if (titleScreen->mSaveSlots[i].mWritten == TRUE) {
            titleScreen->mAnySaveWritten = TRUE;
            titleScreen->mSaveSlots[i].mReachedNodeIndex = buf->mReachedNodeIndex;
            titleScreen->mSaveSlots[i].mLastNodeDone = buf->mLastNodeDone;
        }
        FreeSaveRecord(&buf);
    }
}

// Title state 4's language buttons; one in this build. That state is never reached (see mSelectedLanguage).
// Per button, the index into mSlideOffsets less 2.
static const s16 sLanguageSlideIndices[1] = {0};
// The language sprite; only the first entry is read.
static const u32 sLanguageSpriteIds[1] = {0xdd1};
// Per button, the button sprite.
static const u32 sLanguageButtonSpriteIds[1] = {0xdce};
// The button's x and y, the language sprite's x offset from it, and a value nothing reads.
static const s16 sLanguageButtonPos[4] = {140, 70, -22, 0};

typedef struct MicRange {
    u32 mMin;
    u32 mMax;
} MicRange;

// Only [1] is read (the range of sMicEdit.mLevel).
static const MicRange sMicRanges[2] = {{0, 3}, {0, 7}};

void UpdateTitleScreen(void) {
    static s32 sShakeTimer;
    static s32 sShakeX;
    static s32 sShakeY;
    TitleScreen *titleScreen = &gTitleScreen;
    DrawParams params;
    char text[0x40];
    char num[8];
    int flag;
    int i;
    u8 pct;
    s16 idx;
    const s16 *pos;
    const u32 *id;
    u32 micLevel;
    u32 *level;
    const MicRange *range;

    if (titleScreen->mIntroTimer == 0) {
        SetFaded(3);
        ReleaseGxPool();
        ReleaseTextureLayers();
        LoadImage(0xdaa, 1);
        PauseWaveStream(&gTitleStream);
        RunVideo("BAK_Intro.mods", 2);
        titleScreen->mIntroTimer = TITLE_INTRO_FRAMES;
        SetupImageLayer(1, 0, 0x100, 0x100);
        SetupTitleImageAndModel();
        ResumeWaveStream(&gTitleStream);
        return;
    }
    if (titleScreen->mState != 6 && titleScreen->mNextState != 6) {
        UpdateWaveStream(&gTitleStream);
    }
    if (titleScreen->mState == 1 && titleScreen->mNextState < 0) {
        if (gSystemState.mKeysDown != 0 || gSystemState.mTouchDown) {
            titleScreen->mIntroTimer = TITLE_INTRO_FRAMES;
        } else {
            titleScreen->mIntroTimer--;
        }
    }
    SetOrthoDrawParams(&params, 0xff, 0, 0, 0x1000, 0x8000, -1, 0x100);
    params.mNegateScaleX = TRUE;
    UpdateModelScript(&titleScreen->mModel);
    DrawModelFileEx(titleScreen->mModel.mId, &params, &titleScreen->mModel, 0);
    if (titleScreen->mSpritePairDone == FALSE) {
        if (titleScreen->mSpritePairOffset >= 0) {
            s32 nextPairOffset = titleScreen->mSpritePairOffset - 0x1900;
            if (nextPairOffset < 0) {
                nextPairOffset = 0;
            }
            titleScreen->mSpritePairOffset = nextPairOffset;
            DrawSprite(0xdfa, 0x59 - (titleScreen->mSpritePairOffset >> 8), 0x35, 0x96, 2);
            DrawSprite(0xdfb, (titleScreen->mSpritePairOffset >> 8) + 0x59, 0x35, 0x8c, 2);
            if (titleScreen->mSpritePairOffset == 0) {
                PlayWaveKeepAlive(0xe7, 100, 0, 0x40, 0xffff, 0);
                titleScreen->mSpritePairOffset = -1;
                sShakeTimer = 12;
                return;
            }
        } else {
            int sign;
            s32 shakeOffset;
            sign = (NextRandom() & 1) ? -1 : 1;
            shakeOffset = RandomRange(0, 2);
            shakeOffset *= sign;
            sShakeX = shakeOffset;
            sign = (NextRandom() & 1) ? -1 : 1;
            shakeOffset = RandomRange(0, 2);
            shakeOffset *= sign;
            sShakeY = shakeOffset;
            DrawSprite(0xdfa, sShakeX + 0x59, shakeOffset + 0x35, 0x96, 2);
            DrawSprite(0xdfb, sShakeX + 0x59, sShakeY + 0x35, 0x8c, 2);
            if (--sShakeTimer == 0) {
                titleScreen->mSpritePairDone = TRUE;
                return;
            }
        }
        return;
    }
    DrawSprite(0xdfa, 0x59, 0x35, 0x96, 2);
    DrawSprite(0xdfb, 0x59, 0x35, 0x8c, 2);
    if (UpdateTitleSlide() != 0 && titleScreen->mNextState >= 0) {
        titleScreen->mState = titleScreen->mNextState;
        titleScreen->mNextState = -1;
        StartTitleSlideIn();
    }
    flag = gTitleScreen.mSlideState == TITLE_SLIDE_STATE_IN_PLACE ? TRUE : FALSE;
    switch (titleScreen->mState) {
        case 1:
            DrawButtonEx((gTitleScreen.mSlideOffsets[0] >> 8) + 0x80, 0x3e, 0, 0, 0x8c, 0x701, 0xdda, GetText(0xc4),
                         gFont02f6, 2, 0, 0x167, flag, 0, 0, 0);
            if (titleScreen->mAnySaveWritten != 0) {
                DrawButtonEx((gTitleScreen.mSlideOffsets[1] >> 8) + 0x80, 0x66, 0, 0, 0x8c, 0x700, 0xdda, GetText(0xc5),
                             gFont02f6, 2, 0, 0x167, flag, 0, 0, 0);
            } else {
                DrawButtonEx((gTitleScreen.mSlideOffsets[1] >> 8) + 0x80, 0x66, 0, 0, 0x8c, 0x700, 0xddc, GetText(0xc5),
                             gFont03d5, 2, 0, 0x167, 0, 0, 0, 0);
            }
            DrawButtonEx((gTitleScreen.mSlideOffsets[2] >> 8) + 0x80, 0x8e, 0, 0, 0x8c, 0x706, 0xdda, GetText(0xc6),
                         gFont02f6, 2, 0, 0x167, flag, 0, 0, 0);
            if (TestButton(TOUCH_RELEASED, 0x700)) {
                RequestTitleState(2, -1);
                titleScreen->mReadSelected = TRUE;
            }
            if (TestButton(TOUCH_RELEASED, 0x701)) {
                RequestTitleState(2, -1);
                titleScreen->mReadSelected = FALSE;
            }
            if (TestButton(TOUCH_RELEASED, 0x706)) {
                RequestTitleState(5, -1);
                return;
            }
            break;
        case 2:
            DrawSprite(0xe22, 0x2f, (gTitleScreen.mSlideOffsets[3] >> 8) + 0x11, 0x8c, 1);
            if (titleScreen->mReadSelected == FALSE) {
                DrawText(0x2f, (gTitleScreen.mSlideOffsets[3] >> 8) + 0x11, gFont02f6, GetText(0xc4), 0, 200, 16, 1);
            } else {
                DrawText(0x2f, (gTitleScreen.mSlideOffsets[3] >> 8) + 0x11, gFont02f6, GetText(0xc5), 0, 200, 16, 1);
            }
            for (i = 0; i < SAVE_SLOT_COUNT; i++) {
                if (titleScreen->mSaveSlots[i].mWritten == TRUE) {
                    pct = titleScreen->mSaveSlots[i].mLastNodeDone != 0
                              ? 100
                              : titleScreen->mSaveSlots[i].mReachedNodeIndex * 100 / MAP_NODE_COUNT;
                    DrawButtonEx((gTitleScreen.mSlideOffsets[i] >> 8) + 0x39, i * 0x2c + 0x36, 0, 0, 0x8c,
                                 TITLE_BUTTON_SLOT_FIRST + i, 0xdf6, 0, 0, 2, 0, 0x167, flag, 0, 0, 0);
                    sprintf(text, "%s %d", GetText(0xcd), i + 1);
                    DrawText((gTitleScreen.mSlideOffsets[i] >> 8) + 0x39, i * 0x2c + 0x36, gFont02f6, text, 0, 0xf0,
                             0x10, 1);
                    if (pct != 0) {
                        u8 progressSpriteOffset = MapRange(pct, 0, 100, 0, 0x18);
                        DrawSprite(0xddd + progressSpriteOffset, (gTitleScreen.mSlideOffsets[i] >> 8) + 0xa0,
                                   i * 0x2c + 0x36, 0x82, 1);
                    }
                    sprintf(text, "%d%", pct);
                    DrawText((gTitleScreen.mSlideOffsets[i] >> 8) + 0xa0, i * 0x2c + 0x36, gFont090f, text, 2, 0xf0,
                             0x10, 1);
                } else if (titleScreen->mReadSelected == FALSE) {
                    DrawButtonEx((gTitleScreen.mSlideOffsets[i] >> 8) + 0x39, i * 0x2c + 0x36, 0, 0, 0x8c,
                                 TITLE_BUTTON_SLOT_FIRST + i, 0xdf8, 0, 0, 2, 0, 0, flag, 0, 0, 0);
                    DrawText((gTitleScreen.mSlideOffsets[i] >> 8) + 0x39, i * 0x2c + 0x36, gFont02f6, GetText(0xcc), 0,
                             0xf0, 0x10, 1);
                }
            }
            DrawButton(0, (gTitleScreen.mSlideOffsets[4] >> 8) + 0xa1, 0x102, 0xe, 0, 0, 0x5a, flag);
            if (TestButtonRange(TOUCH_RELEASED, TITLE_BUTTON_SLOT_FIRST, 0x706)) {
                gLanguageMicAndSaveSlot.mSaveSlot =
                    (u16) gTouchInput.mTrail.mTouchState.mButtonState - TITLE_BUTTON_SLOT_FIRST;
                if (titleScreen->mReadSelected == FALSE) {
                    if (titleScreen->mSaveSlots[gLanguageMicAndSaveSlot.mSaveSlot].mWritten == TRUE) {
                        RequestTitleState(3, -1);
                    } else {
                        ResetAllProgress();
                        PushState(GAME_STATE_STAGE_MAP);
                        PopState();
                    }
                } else {
                    ResetAndReadSaveSlot();
                    PushState(GAME_STATE_STAGE_MAP);
                    PopState();
                }
            }
            if (TestButton(TOUCH_RELEASED, 0x102)) {
                RequestTitleState(1, 1);
                return;
            }
            break;
        case 3:
            DrawSprite(0xe21, (gTitleScreen.mSlideOffsets[0] >> 8) + 0x7f, 0x50, 0x8c, 1);
            DrawText((gTitleScreen.mSlideOffsets[0] >> 8) + 0x7f, 0x50, gFont02f6, GetText(0xcf), 2, 0xc0, 0xc, 1);
            DrawButton(0xff, (gTitleScreen.mSlideOffsets[4] >> 8) + 0xa1, 0x101, 0x15, 0, 0, 0x17d, flag);
            DrawButton(0, (gTitleScreen.mSlideOffsets[4] >> 8) + 0xa1, 0x102, 0xe, 0, 0, 0x5a, flag);
            if (TestButton(TOUCH_RELEASED, 0x101)) {
                ResetAllProgress();
                RunSaveScreen(0);
                PushState(GAME_STATE_STAGE_MAP);
                PopState();
            }
            if (TestButton(TOUCH_RELEASED, 0x102)) {
                RequestTitleState(2, 1);
                titleScreen->mReadSelected = FALSE;
                return;
            }
            break;
        case 5:
            DrawSprite(0xe22, 0x2f, (gTitleScreen.mSlideOffsets[3] >> 8) + 0x11, 0x8c, 1);
            DrawText(0x2f, (gTitleScreen.mSlideOffsets[3] >> 8) + 0x11, gFont02f6, GetText(0xc6), 0, 200, 16, 1);
            DrawButtonEx((gTitleScreen.mSlideOffsets[1] >> 8) + 0x80, 0x48, 0, 0, 0x8c, 0x703, 0xdda, GetText(0xc8),
                         gFont02f6, 2, 0, 0x167, flag, 0, 0, 0);
            DrawButtonEx((gTitleScreen.mSlideOffsets[2] >> 8) + 0x80, 0x70, 0, 0, 0x8c, 0x708, 0xdda, GetText(0xc9),
                         gFont02f6, 2, 0, 0x167, flag, 0, 0, 0);
            DrawButton(0, (gTitleScreen.mSlideOffsets[4] >> 8) + 0xa1, 0x102, 0xe, 0, 0, 0x5a, flag);
            // Never true in this build (see mSelectedLanguage).
            if (TestButton(TOUCH_RELEASED, 0x702)) {
                gTitleScreen.mSelectedLanguage = gLanguageMicAndSaveSlot.mLanguage;
                RequestTitleState(4, -1);
            }
            if (TestButton(TOUCH_RELEASED, 0x703)) {
                titleScreen->mReturnState = titleScreen->mState;
                PushState(GAME_STATE_PAGE_VIEWER);
                PopState();
            }
            if (TestButton(TOUCH_RELEASED, 0x708)) {
                RequestTitleState(6, -1);
                OpenMicEdit();
            }
            if (TestButton(TOUCH_RELEASED, 0x102)) {
                RequestTitleState(1, 1);
                return;
            }
            break;
        case 4:
            DrawSprite(0xe22, 0x2f, (gTitleScreen.mSlideOffsets[0] >> 8) + 0x11, 0x8c, 1);
            DrawText(0x2f, (gTitleScreen.mSlideOffsets[0] >> 8) + 0x11, gFont02f6, GetText(0xc7), 0, 200, 16, 1);
            pos = sLanguageButtonPos;
            id = sLanguageSpriteIds;
            for (i = 0; i < 1; i++) {
                idx = sLanguageSlideIndices[i] + 2;
                DrawButton((gTitleScreen.mSlideOffsets[idx] >> 8) + sLanguageButtonPos[0], sLanguageButtonPos[1],
                           0x705 + i, sLanguageButtonSpriteIds[i], 0, 0, 0x167, 1);
                if (gTitleScreen.mSelectedLanguage == i) {
                    DrawSprite(0xdd0, pos[0] + (gTitleScreen.mSlideOffsets[idx] >> 8), pos[1], 0xfa, 1);
                }
                DrawSprite(*id, (gTitleScreen.mSlideOffsets[idx] >> 8) + (pos[0] + pos[2]), pos[1], 0xff, 1);
            }
            DrawButton(0xff, (gTitleScreen.mSlideOffsets[1] >> 8) + 0xa1, 0x101, 0x15, 0, 0, 0x17d, flag);
            DrawButton(0, (gTitleScreen.mSlideOffsets[1] >> 8) + 0xa1, 0x102, 0xe, 0, 0, 0x5a, flag);
            for (i = 0; i < 1; i++) {
                if (TestButton(TOUCH_PRESSED, 0x705 + i)) {
                    gTitleScreen.mSelectedLanguage = i;
                    break;
                }
            }
            if (TestButton(TOUCH_RELEASED, 0x102)) {
                RequestTitleState(5, 1);
            }
            if (TestButton(TOUCH_RELEASED, 0x101)) {
                if (gTitleScreen.mSelectedLanguage != gLanguageMicAndSaveSlot.mLanguage) {
                    gLanguageMicAndSaveSlot.mLanguage = gTitleScreen.mSelectedLanguage;
                    CloseWaveStream(&gTitleStream);
                    RunSaveScreen(1);
                    OpenWaveStream(&gTitleStream, "BAK_strm_Title.raw", 0x5654);
                }
                RequestTitleState(5, 1);
                return;
            }
            break;
        case 6:
            DrawSprite(0xe22, 0x2f, (gTitleScreen.mSlideOffsets[3] >> 8) + 0x11, 0x8c, 1);
            DrawText(0x2f, (gTitleScreen.mSlideOffsets[3] >> 8) + 0x11, gFont02f6, GetText(0xc9), 0, 200, 16, 1);
            DrawSprite(0xe21, (gTitleScreen.mSlideOffsets[0] >> 8) + 0x7f, 0x28, 0x8c, 1);
            DrawSprite(0xe00, (gTitleScreen.mSlideOffsets[1] >> 8) + 0x7f, 0x8f, 0x8c, 1);
            DrawText((gTitleScreen.mSlideOffsets[1] >> 8) + 0x7f, 0x9e, gFont02f6, GetText(0xd2), 2, 0xc0, 0xc, 1);
            level = &sMicEdit.mLevel;
            range = &sMicRanges[1];
            sprintf(num, "%d", *level + 1);
            DrawText((gTitleScreen.mSlideOffsets[1] >> 8) + 0x82, 0xb4, gNumberFont0a0c, num, 0, 0xf0, 1, 1);
            if (*level > range->mMin) {
                DrawButton((gTitleScreen.mSlideOffsets[1] >> 8) + 0x50, 0x85, TITLE_BUTTON_LEVEL_DOWN, 0xdfc, 0, 0,
                           0x17d, gSystemState.mVolumeRampTimer == 0 ? TRUE : FALSE);
            }
            if (*level < range->mMax) {
                DrawButton((gTitleScreen.mSlideOffsets[1] >> 8) + 0xaf, 0x85, TITLE_BUTTON_LEVEL_UP, 0xdfe, 0, 0, 0x17d,
                           gSystemState.mVolumeRampTimer == 0 ? TRUE : FALSE);
            }
            if (gSystemState.mVolumeRampTimer == 0) {
                DrawText((gTitleScreen.mSlideOffsets[0] >> 8) + 0x7f, 0x28, gFont02f6, GetText(0xd1), 2, 0xc0, 0xc, 1);
                if (titleScreen->mNextState < 0) {
                    if (!(gSystemState.mFlags & MIC_FLAG_ACTIVE)) {
                        OS_Terminate();
                    }
                    micLevel = MapRangeFromZero(
                        UpdateMicBandsAndGetLevel((sMicRanges[1].mMax - sMicEdit.mLevel + 1) * 25), 7, 0, 0x1f);
                } else {
                    micLevel = 0;
                }
            } else {
                DrawText((gTitleScreen.mSlideOffsets[0] >> 8) + 0x7f, 0x28, gFont02f6, GetText(0xd3), 2, 0xc0, 0xc, 1);
                sMicEdit.mPeak = 0;
                micLevel = 0;
            }
            if (micLevel > sMicEdit.mPeak) {
                sMicEdit.mPeak = micLevel;
            }
            if (sMicEdit.mPeak != 0) {
                DrawSprite(sMicEdit.mPeak + 0xe01, (gTitleScreen.mSlideOffsets[1] >> 8) + 0x7f, 0x8f, 0x8c, 1);
                sMicEdit.mPeak--;
            }
            DrawButton(0xff, (gTitleScreen.mSlideOffsets[4] >> 8) + 0xa1, 0x101, 0x15, 0, 0, 0x17d, flag);
            DrawButton(0, (gTitleScreen.mSlideOffsets[4] >> 8) + 0xa1, 0x102, 0xe, 0, 0, 0x5a, flag);
            if (TestButton(TOUCH_RELEASED, TITLE_BUTTON_GAIN_DOWN)) {
                SetMicGain(--sMicEdit.mGain);
            } else if (TestButton(TOUCH_RELEASED, TITLE_BUTTON_GAIN_UP)) {
                SetMicGain(++sMicEdit.mGain);
            } else if (TestButton(TOUCH_RELEASED, TITLE_BUTTON_LEVEL_DOWN)) {
                sMicEdit.mLevel--;
            } else if (TestButton(TOUCH_RELEASED, TITLE_BUTTON_LEVEL_UP)) {
                sMicEdit.mLevel++;
            }
            if (TestButton(TOUCH_RELEASED, 0x102)) {
                RequestTitleState(5, 1);
                CloseMicEdit(0);
            }
            if (TestButton(TOUCH_RELEASED, 0x101)) {
                RequestTitleState(5, 1);
                CloseMicEdit(1);
            }
            break;
    }
}

void LeaveTitleScreen(void) {
    CloseWaveStream(&gTitleStream);
    ResetScreenObjAndAnimSlots();
}
