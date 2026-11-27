#pragma once

#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

// State of the prompt screen (PromptScreen mState): the buttons and text slide in, stay in place, slide out. The
// buttons are touch buttons only in PROMPT_SCREEN_STATE_IN_PLACE.
#define PROMPT_SCREEN_STATE_SLIDE_IN 0
#define PROMPT_SCREEN_STATE_IN_PLACE 1
#define PROMPT_SCREEN_STATE_SLIDE_OUT 2
// Ids of the prompt screen's two buttons (drawn by DrawPromptScreen, tested with TestButton).
#define PROMPT_SCREEN_BUTTON_FIRST 0x400
#define PROMPT_SCREEN_BUTTON_SECOND 0x401

// State of the two-button prompt screen: the display setup it restores when it closes, and the positions of the
// buttons and text while they slide. mSavedSubReg1050 and mSavedSubReg1052 hold the sub screen's 0x04001050 and
// 0x04001052 registers, which are zeroed while it is open.
typedef struct PromptScreen {
    // DrawSaveScreen also reads entry 1.
    u16 mSavedImageIds[2];
    u8 mUnk_04[0x0c - 0x04];
    s32 mSavedWindowBits;
    s32 mSavedSubWindowBits;
    s32 mSavedBg3X;
    s32 mSavedBg3Y;
    s32 mSavedSubBg3X;
    s32 mSavedSubBg3Y;
    u16 mSavedSubColor0;
    u16 mSavedSubColor1;
    s32 mTouchSamplingWasOn;
    s32 mSavedTouchEnabled;
    s32 mSavedTouchDown;
    s32 mSavedTouchReleased;
    s32 mSavedTouchPressed;
    s32 mSavedTouchReleaseTimer;
    s32 mSavedUseTouchReleaseTimer;
    // The buttons' x offsets from 128 and the text's y offset from 17, in 1/256 pixel.
    s32 mFirstButtonX;
    s32 mSecondButtonX;
    s32 mTextY;
    u8 mUnk_50[0x64 - 0x50];
    s32 mState;
    s32 mReleasedButtonId;
    u16 mSavedSubReg1050;
    u16 mSavedSubReg1052;
} PromptScreen;
extern PromptScreen gPromptScreen;

// Number of prompts: sPrompts holds this many entries and StartPrompt rejects a prompt number from here up.
#define PROMPT_COUNT 0x49
// A prompt (0x49, indexed by the prompt number, flow value 0x14). mSharedModelLoop goes to SetupSharedModel with
// mSharedModelIndex when that is not negative. mNextPromptIndex -1 means none. language_menu.c and game_system.c each
// hold a copy of the table.
typedef struct Prompt {
    /* 00 */ s32 mLineId;
    /* 04 */ s32 mSharedModelIndex;
    /* 08 */ s32 mSharedModelLoop;
    /* 0c */ s32 mNextPromptIndex;
} Prompt;

BOOL OpenPromptScreen(int *outOtherLayer, int *outButtonLayer);
void ClosePromptScreen(void);
void DrawPromptScreen(void);
void RunPromptScreen(void);
void DrawSaveScreen(void);
void ResetAndSetupLayers(int texVramSizeKb, int layer1Mode, int lcdSwap);
void ResetScreenObjAndAnimSlots(void);
void StartPrompt(int prompt, int nextState);
void StartPromptAtLine(int lineId, int nextState);

#ifdef __cplusplus
}
#endif
