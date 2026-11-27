#include <Main/Input/touch_buttons.h>
#include <Main/System/game_math.h>
#include <Main/System/bg_image.h>
#include <Main/System/game_util.h>
#include <Main/System/state_flow.h>
#include <Main/System/prompt_screen.h>
#include <Main/System/sound_control.h>
#include <Main/Scene/language_menu.h>
#include <Main/Graphics/text_draw.h>
#include <Main/Script/script_records.h>
#include <Main/Graphics/model.h>
#include <Main/Graphics/texture_blocks.h>
#include <Main/Sound/wave_player.h>
#include <Main/Graphics/script_data.h>
#include <Main/System/system_init.h>
#include <Main/clib.h>
#include <nitro/os.h>
#include <stdio.h>

// The prompts (this file's copy; the code reads from the second word of each entry).
static const Prompt sPrompts[0x49] = {
    {0x6c, -1, 0, -1},      {0x71, -1, 0, -1},  {0x96, -1, 0, 0x2f},    {0xb1, -1, 0, -1},      {0xc2, -1, 0, -1},
    {0xef, -1, 0, -1},      {0x10b, -1, 0, -1}, {0x148, -1, 0, -1},     {0x16f, -1, 0, -1},     {0x174, -1, 0, -1},
    {0x17d, -1, 0, -1},     {0x186, -1, 0, -1}, {0x1b3, -1, 0, -1},     {0x1f0, -1, 0, -1},     {0x22d, -1, 0, -1},
    {0x264, -1, 0, -1},     {0x27a, -1, 0, -1}, {0x283, -1, 0, -1},     {0x28c, -1, 0, -1},     {0x2a1, -1, 0, -1},
    {0x2de, -1, 0, -1},     {0x2fa, -1, 0, -1}, {0x311, -1, 0, -1},     {0x31d, -1, 0, -1},     {0x326, -1, 0, -1},
    {0x32f, -1, 0, -1},     {0x34a, -1, 0, -1}, {0x375, -1, 0, -1},     {0x392, -1, 0, -1},     {0x3b6, -1, 0, -1},
    {0x6c, -1, 0, -1},      {0x3d4, -1, 0, -1}, {0x422, -1, 0, -1},     {0x456, -1, 0, -1},     {0x48f, -1, 0, -1},
    {0x4d2, -1, 0, -1},     {0x4e3, -1, 0, -1}, {0x4ea, -1, 0, -1},     {0x509, -1, 0, -1},     {0x517, -1, 0, -1},
    {0x535, -1, 0, -1},     {0x541, -1, 0, -1}, {0x551, -1, 0, -1},     {0x55d, -1, 0, -1},     {0x569, -1, 0, -1},
    {0x573, -1, 0, -1},     {0x57f, -1, 0, -1}, {0x587, 0x1e, 0, 0x3e}, {0x58d, 0x1f, 0, 0x31}, {0x593, 0x1c, 1, 0x32},
    {0x599, 0x1d, 1, 0x33}, {0x59f, -1, 0, -1}, {0x5c2, -1, 0, -1},     {0x5ca, -1, 0, -1},     {0x5d2, -1, 0, -1},
    {0x5da, -1, 0, -1},     {0x5e2, -1, 0, -1}, {0x5ea, -1, 0, -1},     {0x5f2, -1, 0, -1},     {0x5fa, -1, 0, -1},
    {0x602, -1, 0, -1},     {0x60a, -1, 0, -1}, {0x612, 0x1b, 0, 0x30}, {0x618, -1, 0, -1},     {0x620, -1, 0, -1},
    {0x628, -1, 0, -1},     {0x630, -1, 0, -1}, {0x638, -1, 0, -1},     {0x640, -1, 0, -1},     {0x648, -1, 0, -1},
    {0x650, -1, 0, -1},     {0x658, -1, 0, -1}, {0x660, -1, 0, -1},
};

// Defined in reverse address order (see gSharedModel below). Each table has one entry, 0. The script's track command
// uses gScriptTrackFileIds only when that entry is not 0, so never in this build. The image and sound commands index
// the other two with the script's value, which reads past the entry for any value above 0.
const u16 gScriptTrackFileIds[1] = {0};
const u16 gScriptImageIds[1] = {0};
const u16 gScriptSoundIds[1] = {0};
// The table the SHAPE and SHPSCR script commands index.
const u32 gScriptShapes[1] = {0};
const PromptSpriteDef gPromptSpriteDefs[3] = {
    {0, 0xc0, 0x49, 0x131},
    {0xff, 0xc0, 0x49, 0x130},
    {0, 0xc0, 0x49, 0x132},
};
const PromptWave gPromptWaves[32] = {
    {0xdf, 0},  {0xde, 0}, {0x84, 1},  {0xa7, 1},  {0x6b, 1},  {0x19a, 1}, {0x193, 1}, {0x17e, 1},
    {0x18c, 1}, {0x99, 1}, {0xa0, 1},  {0xb5, 1},  {0x4f, 1},  {0x41, 1},  {0x3a, 1},  {0x33, 1},
    {0x48, 1},  {0xd1, 1}, {0x1b6, 1}, {0x1a8, 1}, {0x174, 1}, {0x1af, 1}, {0x1a1, 1}, {0xc3, 1},
    {0x7d, 1},  {0x32, 0}, {0x1e, 1},  {0x10, 1},  {9, 1},     {0x17, 1},  {0x16d, 1}, {0x59, 0},
};
const u16 gScriptSpriteIds[86] = {
    0xee0, 0xee7, 0xeef, 0xf11, 0xf15, 0xb,   0xf0a, 0xf0c, 0xf1e, 0xf21, 0xf26, 0xf29, 0xef7, 0xef9, 0xef7,
    0xef8, 0xefc, 0xefe, 0xefc, 0xefd, 0xf01, 0xf03, 0xf01, 0xf02, 0xf06, 0xf08, 0xf06, 0xf07, 0xf2f, 0xf31,
    0xf2f, 0xf30, 3,     4,     5,     0,     6,     2,     1,     7,     0xf1c, 0xa,   0xf0d, 0xef4, 0xf57,
    0xf2b, 0xee3, 0xeeb, 0xee4, 0xeec, 0xee5, 0xeed, 0xee8, 0xef0, 0xf14, 0xf18, 0xf13, 0xf17, 0xf12, 0xf16,
    0xf1e, 0xf20, 0xf1e, 0xf22, 0xf1e, 0xf23, 0xf1f, 0xf24, 0xf25, 0xf28, 0xf27, 0xf2a, 0xee9, 0xef1, 0xee6,
    0xeee, 0xef2, 0xef3, 9,     0xf10, 0xf2c, 0xc,   0xf19, 0xf1a, 0xeea, 8,
};

// The one model that the prompt, battle and result screens and others play (SetupSharedModel), and SetupSharedModel's
// loop. With loop 0 the model holds its last frame (mHoldAtEnd), and IsSharedModelDone reports mAnimEnded. With any
// other value the model wraps to its start, and IsSharedModelDone always returns 0. A start with the model's current
// index does not clear the model: after a start with loop 0, a start of the same index with a non-zero loop keeps
// mHoldAtEnd and still holds.
typedef struct SharedModel {
    s32 mLoop;
    Model mModel;
} SharedModel;

const FontRange *gScriptFonts[8] = {
    &gFont0138->mRange, &gFont0138->mRange, &gFont0138->mRange, &gFont0138->mRange,
    &gFont0138->mRange, &gFont0138->mRange, &gFont0138->mRange, &gFont0138->mRange,
};

// Matching: defined before gPromptSprite. With the font list above and the 2-byte tables defined in reverse, the
// compiler's size sort then keeps those tables in address order.
SharedModel gSharedModel;
PromptSprite gPromptSprite;
LangMenu gLangMenu;

void SetupPrompt(void) {
    s32 *spriteIndexPtr = &gPromptSprite.mSpriteIndex;
    u32 idx = GetFlowValue(FLOW_VALUE_PROMPT);
    u32 nextState;
    ResetAndSetupLayers(0x180, 1, 1);
    if (sPrompts[idx].mSharedModelIndex >= 0) {
        SetupSharedModel(sPrompts[idx].mSharedModelIndex, sPrompts[idx].mSharedModelLoop);
        gScriptWork.mUnk_280.mHasSharedModel = TRUE;
    } else {
        gScriptWork.mUnk_280.mHasSharedModel = FALSE;
    }
    LoadImage(0x237, 2);
    SetupGxDisplay();
    RequestTrack(5, 0x66);
    *spriteIndexPtr = -1;
    SetupScript(0xfbc, LookupLanguageFileId(gLanguageMicAndSaveSlot.mLanguage), 0x244, 0x246, 2, 0, NULL, NULL, NULL);
    gScriptWork.mCharFrameCount = 0;
    SetScriptRecord("LANGUAGE", gLanguageMicAndSaveSlot.mLanguage);
// nextState first holds the language's file id for the SetupScript call below.
    nextState = LookupLanguageFileId(gLanguageMicAndSaveSlot.mLanguage);
    SetupScript(0xfbc, nextState, 0x244, 0x246, GetFlowValue(FLOW_VALUE_LINE_ID), 0, NULL, GetEmptyTextEscapeByte,
                NULL);
    nextState = GetFlowValue(FLOW_VALUE_NEXT_STATE);
    if (nextState != 0) {
        PushState(nextState);
        SetFlowValue(FLOW_VALUE_NEXT_STATE, 0);
    }
}

// Draw callback of the prompt's script text. While a sprite is chosen: eases its slide level, sets the text's y offset
// (gScriptWork.mTextOffsetY) to the sprite's slide offset, draws the sprite and returns 0x7e. Otherwise returns 0.
int DrawPromptSprite(void) {
    PromptSprite *state = &gPromptSprite;
    if (gPromptSprite.mSpriteIndex != -1) {
        int spriteIndex = state->mSpriteIndex;
        const PromptSpriteDef *spriteDef = &gPromptSpriteDefs[spriteIndex];
        EaseLevel(&state->mSlideLevel, 8);
        gScriptWork.mTextOffsetY = MapRangeFromZero(state->mSlideLevel, 0x4000, spriteDef->mSlideY, 0);
        SetupSpriteViewNextPolygonId();
        DrawSprite(spriteDef->mSpriteId + 0x800000, gPromptSpriteDefs[spriteIndex].mX,
                   spriteDef->mY + gScriptWork.mTextOffsetY, 0x80, 1);
        return 0x7e;
    }
    return 0;
}

void UpdatePrompt(void) {
    int id;
    u32 idx;
    if (gTouchInput.mTrail.mTouchState.mButtonState == (TOUCH_DOWN | 0x400)) {
        id = 0xf8f;
    } else {
        id = 0xf8e;
    }
    idx = GetFlowValue(FLOW_VALUE_PROMPT);
    if (sPrompts[idx].mSharedModelIndex >= 0) {
        DrawSharedModel();
    }
    UpdateScript(DrawPromptSprite);
    HandlePromptEvents();
    if (gScriptWork.mEofFlags & 4) {
        if (sPrompts[idx].mNextPromptIndex >= 0) {
            StartPrompt(sPrompts[idx].mNextPromptIndex, 0);
            ReenterState();
        } else {
            PopState();
        }
    }
    if (GetScriptState() != SCRIPT_STATE_END) {
        AddTouchButtonWithSounds(0x400, 0x80, 0x60, 0, 0, id, 0, 0x168);
        DrawSprite(id, 0x80, 0x60, 0, 2);
    }
}

void LeavePrompt(void) {
    ResetScreenObjAndAnimSlots();
}

// The prompt script's text escape function: gives no replacement bytes.
u8 GetEmptyTextEscapeByte(void) {
    u8 buf[0x20];
    u8 byteIndex;
    buf[0] = 0;
    byteIndex = gSystemState.mTextEscapeByteIndex++;
    return buf[byteIndex];
}

void SetScriptRecord(const char *key, u32 value) {
    char buf[0x20];
    sprintf(buf, "%s=%i", key, value);
    SetScriptRecordFromText(buf);
}

void HandlePromptEvents(void) {
    ScriptEvent *rec;
    PromptSprite *state = &gPromptSprite;
    int ok;
    while ((rec = NextScriptEvent()) != NULL) {
        switch (rec->mKind) {
            case 6:
                ok = rec->mParam >= 0 && rec->mParam <= 3;
                if (!ok) {
                    OS_Terminate();
                }
                state->mSpriteIndex = rec->mParam - 1;
                state->mSlideLevel = 0;
                break;
            case 7:
                if (!gScriptWork.mSkipToEnd) {
                    const PromptWave *wave = &gPromptWaves[rec->mParam];
                    u32 base = wave->mAddLanguage == 1 ? gLanguageMicAndSaveSlot.mLanguage : 0;
                    PlayWaveKeepAlive(base + wave->mWaveId, 100, 0, 0x40, 0xffff, 0);
                }
                break;
        }
    }
}

void SetupLangMenu(void) {
    LangMenu *menu = &gLangMenu;
    int lineId;
    char buf[0x20];
    ResetAndSetupLayers(0x100, 1, 0);
    LoadImage(0xdaa, 3);
    SetupGxDisplay();
    RequestTrack(0, 0x80);
    lineId = 2;
    gLangMenu.mCount = 0;
    for (;; lineId++) {
        if (GetFileValueType(0x246, lineId) == 4) {
            const u8 *fileString = GetFileString(0x246, lineId);
            if (fileString[0] != 0) {
                CopyUpperWord(buf, fileString);
                if (StringsEqual("LAST", buf) == TRUE) {
                    break;
                }
                if (menu->mCount >= LANG_MENU_MAX) {
                    OS_Terminate();
                }
                menu->mEntries[menu->mCount].mLineId = lineId;
                menu->mEntries[menu->mCount].mIndex = menu->mCount - 1;
                strcpy(menu->mEntries[menu->mCount].mText, buf);
                menu->mCount++;
            }
        }
    }
    menu->mSelected = GetFlowValue(FLOW_VALUE_LANG_MENU_SELECTED);
    if (menu->mCount <= 1) {
        OS_Terminate();
    }
    if (menu->mSelected >= menu->mCount) {
        OS_Terminate();
    }
}

void LeaveLangMenu(void) {
    ResetScreenObjAndAnimSlots();
}

void UpdateLangMenu(void) {
    LangMenu *menu = &gLangMenu;
    LangMenuFormatNop(0x10, "CS (U/D): %i", gLangMenu.mSelected - 1);
    LangMenuFormatNop(0x20, "Language (LB/RB): %s",
                      GetLanguageText(gLanguageMicAndSaveSlot.mLanguage + 2, gLanguageMicAndSaveSlot.mLanguage));
    if ((gSystemState.mKeysPressed & 0x80) && menu->mSelected > 1) {
        menu->mSelected--;
    } else if (gSystemState.mKeysPressed & 0x40) {
        if (menu->mSelected < menu->mCount - 1) {
            menu->mSelected++;
        }
    }
    if ((gSystemState.mKeysPressed & 0x200) && gLanguageMicAndSaveSlot.mLanguage != 0) {
        gLanguageMicAndSaveSlot.mLanguage--;
    }
    DrawText(0x80, 0x60, gFont0a91, menu->mEntries[menu->mSelected].mText, 2, 0xe0, 0x10, 1);
    if (gSystemState.mKeysPressed & 1) {
        SetFlowValue(FLOW_VALUE_PROMPT, menu->mEntries[menu->mSelected].mIndex);
        SetFlowValue(FLOW_VALUE_LANG_MENU_SELECTED, menu->mSelected);
        StartPromptAtLine(menu->mEntries[menu->mSelected].mLineId, 0xc);
    }
}

void SetupSharedModel(u32 index, int loop) {
    if (index >= CountSharedModels()) {
        OS_Terminate();
    }
    StartModel(&gSharedModel.mModel, index * 2 + 0x1f5, index * 2 + 0x1f4, 2, 0);
    gSharedModel.mLoop = loop;
    if (loop == 0) {
        gSharedModel.mModel.mHoldAtEnd = TRUE;
    }
}

void DrawSharedModel(void) {
    u8 params[0x44];
    int idx = (gSharedModel.mModel.mId - 0x1f5) / 2;
    int showAtPlayFrames, spriteX, spriteY, spriteIdIndex;
    SetOrthoDrawParams(params, 0xff, 0, 0, 0x1000, 0x8000, -1, 0x100);
    params[0x43] |= 8;
    UpdateModelScript(&gSharedModel.mModel);
    DrawModelFileEx(gSharedModel.mModel.mId, params, &gSharedModel.mModel, 0);
    showAtPlayFrames = GetFileValue(0x235, idx * 4 + 2);
    if (gSharedModel.mModel.mFirstAnim.mPlayFrames >= showAtPlayFrames) {
        spriteX = GetFileValue(0x235, idx * 4 + 4);
        spriteY = GetFileValue(0x235, idx * 4 + 5);
        spriteIdIndex = GetFileValue(0x235, idx * 4 + 3);
        if (gSharedModel.mModel.mFirstAnim.mPlayFrames < showAtPlayFrames + 4) {
            spriteX = MapRange(gSharedModel.mModel.mFirstAnim.mPlayFrames, showAtPlayFrames, showAtPlayFrames + 4,
                               spriteX - 0x78, spriteX);
        }
        DrawSprite(spriteIdIndex * 6 + 0xee, spriteX, spriteY, 0x64, 1);
    }
}

BOOL IsSharedModelDone(void) {
    if (gSharedModel.mLoop != 0) {
        return FALSE;
    }
    return gSharedModel.mModel.mAnimEnded;
}

// The shared model's mPlayFrames: two per animation frame, as SetupSharedModel starts it with 2.
u16 GetSharedModelPlayFrames(void) {
    return gSharedModel.mModel.mFirstAnim.mPlayFrames;
}

// Number of rows of table 0x235 (column 2 up to -1): the model indices SetupSharedModel accepts.
int CountSharedModels(void) {
    int count = 0;
    while (GetFileValue(0x235, 2 + count * 4) != -1) {
        count++;
    }
    return count;
}

// Always 0 in this build; the owner info it reads is not used.
int GetDefaultLanguage(void) {
    OSOwnerInfo info;
    OS_GetOwnerInfo(&info);
    return 0;
}
