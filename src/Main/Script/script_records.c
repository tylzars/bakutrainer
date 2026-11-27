#include <Main/Map/map_entries.h>
#include <Main/Graphics/model.h>
#include <Main/System/random_angle.h>
#include <Main/System/screen_fade.h>
#include <Main/System/system_init.h>
#include <Main/Graphics/text_draw.h>
#include <Main/Graphics/texture_blocks.h>
#include <nitro/mi.h>
#include <nitro/os.h>
#include <Main/System/bg_image.h>
#include <Main/System/game_math.h>
#include <Main/clib.h>
#include <Main/Script/script_records.h>
#include <Main/Sound/wave_player.h>
#include <Main/Sound/tracker_player.h>
#include <Main/Input/touch_buttons.h>
#include <Main/Scene/language_menu.h>

ScriptWork gScriptWork;

// Script commands: the index of the command's name in sCommandNames, which UpdateScript switches on.
#define SCRIPT_CMD_LET 0
#define SCRIPT_CMD_SPR 1
#define SCRIPT_CMD_SPRX 2
#define SCRIPT_CMD_SPRSCR 3
#define SCRIPT_CMD_SHPSCR 4
#define SCRIPT_CMD_SHAPE 5
#define SCRIPT_CMD_TXT 6
#define SCRIPT_CMD_EOF 7
#define SCRIPT_CMD_TXTSPD 8
#define SCRIPT_CMD_ESC 9
#define SCRIPT_CMD_SYNC 10
#define SCRIPT_CMD_GOTO 11
#define SCRIPT_CMD_SCREEN 12
#define SCRIPT_CMD_IF 13
#define SCRIPT_CMD_EQ 14
#define SCRIPT_CMD_NE 15
#define SCRIPT_CMD_GT 16
#define SCRIPT_CMD_LT 17
#define SCRIPT_CMD_MUSIC 18
#define SCRIPT_CMD_SOUND 19
#define SCRIPT_CMD_BRA 20
#define SCRIPT_CMD_FADE 21
#define SCRIPT_CMD_SETEYE 22
#define SCRIPT_CMD_SETLS 23
#define SCRIPT_CMD_SETLSC 24
#define SCRIPT_CMD_COUNT 25

// Entries of the eye table, the Ls table and the sprite table.
#define SCRIPT_SLOT_COUNT 0x20
// Bytes of the record buffer, and of the text built for one draw.
#define SCRIPT_RECORDS_SIZE 0x800
#define SCRIPT_TEXT_SIZE 0x200
// Volume of MUSIC and SOUND when the command gives none.
#define SCRIPT_DEFAULT_VOLUME 100
// A moving sprite's position is kept in hundredths of a pixel.
#define SCRIPT_MOVE_SCALE 100
// What SETEYE uses for the delay bounds and the alternate frames when it gives none.
#define SCRIPT_EYE_DELAY_MIN 0x3c
#define SCRIPT_EYE_DELAY_LIMIT 0x78
#define SCRIPT_EYE_ALT_FRAMES 0x1e
// What ReadNumber returns when the text holds no further number.
#define SCRIPT_NO_NUMBER 0x55aa

// Flags of a script sprite: the fifth value of SPR, SPRX and SHAPE, read by AddScriptSprite.
// The slide's start point is in x at the sprite's y, otherwise in y at its x. Flag 0x2 (left as a literal, since its
// side differs between x and y) puts it before x 0 or past y 0xc0; without it the point is past x 0x100 or before y 0.
#define SCRIPT_SPRITE_SLIDE_X 1
// The sprite slides to its position from a start point before x 0 or past x 0x100, or before y 0 or past y 0xc0.
// For a sprite the point is offset from that edge by its rect. For a shape it is at 0x100 or 0xc0 itself, or a
// power-of-two size from its table entry before 0. A moving sprite gets that point too but does not slide (see
// mStartX).
#define SCRIPT_SPRITE_SLIDE 4
// A sprite is drawn on layer 1, otherwise 2. A shape is always on layer 1.
#define SCRIPT_SPRITE_LAYER_1 8
// The animation starts again after its last frame instead of stopping on it.
#define SCRIPT_SPRITE_ANIM_LOOP 0x10
// A moving sprite turns round at each end.
#define SCRIPT_SPRITE_MOVE_BOUNCE 0x20
// A moving sprite is drawn mirrored in x while its mMovePerFrame is negative (heading for mStartX and mStartY).
// Sprites only: a shape is drawn without the flip.
#define SCRIPT_SPRITE_FLIP_ON_RETURN 0x40

// Finds the entry of the line-name file (from entry 2 on) whose first word, upper-cased, equals name's and starts the
// script at it. The search has no end: it does not stop when no entry matches.
void StartScriptAtName(const char *name) {
    char first[0x20];
    char second[0x20];
    int i = 2;
    CopyUpperWord(first, name);
    for (;; i++) {
        if (GetFileValueType(gScriptWork.mLineNameFileId, i) == 4) {
            const u8 *fileString = GetFileString(gScriptWork.mLineNameFileId, i);
            if (fileString[0] != 0) {
                CopyUpperWord(second, fileString);
                if (StringsEqual(first, second) == TRUE) {
                    StartScript(i);
                    return;
                }
            }
        }
    }
}

// Starts the script at line index. Empties the event queue and clears the sprite and text counts, the Ls selection,
// the state (to SCRIPT_STATE_READ), the EOF flags, the pending images and the wait timer. Sets every eye's timer to -1.
void StartScript(int index) {
    u32 i;
    ClearScriptEvents();
    gScriptWork.mLineId = index;
    gScriptWork.mSpriteCount = 0;
    gScriptWork.mUnk_280.mLsSpriteIndex = -1;
    gScriptWork.mUnk_280.mLsIndex = -1;
    gScriptWork.mUnk_280.mLsTimer = 0;
    gScriptWork.mTextCount = 0;
    gScriptWork.mTextOffsetY = 0;
    gScriptWork.mState = SCRIPT_STATE_READ;
    gScriptWork.mEofFlags = 0;
    gScriptWork.mTextIncomplete = FALSE;
    gScriptWork.mSkipToEnd = FALSE;
    gScriptWork.mUnk_280.mPendingImageLayers[0] = gScriptWork.mUnk_280.mPendingImageLayers[1] = 0;
    gScriptWork.mUnk_280.mScrDrawId = 0;
    gScriptWork.mWaitTimer = 0;
    for (i = 0; i < SCRIPT_SLOT_COUNT; i++) {
        gScriptWork.mEyes[i].mTimer = -1;
    }
}

// Sets up the script engine. Stores the callbacks and releases the old buffers when the file ids change. On first use
// it stores the ids and allocates the buffers. Then starts the script at line index `line` and runs its first frame
// (UpdateScript).
void SetupScript(int scriptFileId, int textFileId, int textNameFileId, int lineNameFileId, int line, int charSoundId,
                 void (*spriteDrawFunc)(u32 id, int x, int y, int drawOrder, int mode), u8 (*textEscapeFunc)(void),
                 u32 (*soundIdFunc)(u32)) {
    gScriptWork.mUnk_280.mTextEscapeFunc = textEscapeFunc;
    gScriptWork.mSoundIdFunc = soundIdFunc;
    if ((scriptFileId != gScriptWork.mScriptFileId && scriptFileId != 0) ||
        (textFileId != gScriptWork.mTextFileId && textFileId != 0)) {
        ReleaseScript();
    }
    if (gScriptWork.mScriptFileId == 0) {
        if (scriptFileId == 0) {
            OS_Terminate();
        }
        if (textFileId == 0) {
            OS_Terminate();
        }
        gScriptWork.mScriptFileId = scriptFileId;
        gScriptWork.mTextFileId = textFileId;
        gScriptWork.mTextNameFileId = textNameFileId;
        gScriptWork.mLineNameFileId = lineNameFileId;
        gScriptWork.mTrackFileId = 0;
        gScriptWork.mRecords = Alloc(SCRIPT_RECORDS_SIZE);
        gScriptWork.mLsList = Alloc(0x200);
        gScriptWork.mEyes = Alloc(0x2c0);
        gScriptWork.mSprites = Alloc(0x480);
        gScriptWork.mTexts = Alloc(0x120);
        gScriptWork.mSecondTexts = Alloc(0x48);
        gScriptWork.mUnusedBuffer = Alloc(0x48);
        gScriptWork.mCharSoundId = charSoundId;
    }
    gScriptWork.mUnk_280.mLayer1ImageId = gScriptWork.mUnk_280.mLayer2ImageId = gScriptWork.mUnk_280.mLastScrDrawId = 0;
    gScriptWork.mDefaultWindowLineCount = 2;
    gScriptWork.mSecondTextCount = 0;
    gScriptWork.mUnk_26 = 0;
    gScriptWork.mSpriteDrawFunc = spriteDrawFunc;
    StartScript(line);
    UpdateScript(NULL);
}

// Frees the script engine's seven buffers and clears the script file id.
void ReleaseScript(void) {
    gScriptWork.mScriptFileId = 0;
    Free(&gScriptWork.mRecords);
    Free(&gScriptWork.mEyes);
    Free(&gScriptWork.mLsList);
    Free(&gScriptWork.mSprites);
    Free(&gScriptWork.mTexts);
    Free(&gScriptWork.mSecondTexts);
    Free(&gScriptWork.mUnusedBuffer);
}

u8 ToUpper(u8 character) {
    if (character >= 'a' && character <= 'z') {
        character &= 0x5f;
    }
    return character;
}

BOOL IsLetterOrUnderscore(u8 character) {
    character = ToUpper(character);
    if ((character >= 'A' && character <= 'Z') || character == '_') {
        return TRUE;
    }
    return FALSE;
}

BOOL IsDigitOrSign(u8 character) {
    if ((character >= '0' && character <= '9') || character == '-' || character == '+') {
        return TRUE;
    }
    return FALSE;
}

BOOL IsSign(u8 character) {
    if (character == '-' || character == '+') {
        return TRUE;
    }
    return FALSE;
}

BOOL IsNotSignOrSpace(u8 character) {
    if (IsSign(character) == FALSE && character != ' ') {
        return TRUE;
    }
    return FALSE;
}

BOOL StringsEqual(const char *first, const char *second) {
    const u8 *firstCursor = (const u8 *) first;
    const u8 *secondCursor = (const u8 *) second;
    while (*firstCursor == *secondCursor) {
        if (*firstCursor == 0) {
            return TRUE;
        }
        firstCursor++;
        secondCursor++;
    }
    return FALSE;
}

// Copies the next identifier of *src, upper-cased, to *dst and advances both.
void CopyUpperName(const u8 **src, u8 **dst) {
    const u8 *readCursor = *src;
    u8 *writeCursor = *dst;
    while (IsLetterOrUnderscore(*readCursor) == FALSE) {
        readCursor++;
    }
    while (IsLetterOrUnderscore(*readCursor) == TRUE) {
        *writeCursor++ = ToUpper(*readCursor++);
    }
    *writeCursor = 0;
    *dst = writeCursor;
    *src = readCursor;
}

// Stores a 16-bit value little-endian at *out and advances *out.
void WriteS16(s16 value, u8 **out) {
    u8 *cursor = *out;
    cursor[0] = value;
    cursor[1] = value >> 8;
    *out = cursor + 2;
}

// Reads the next signed decimal number of *text; SCRIPT_NO_NUMBER when there is none.
s16 ReadNumber(const u8 **text) {
    const u8 *cursor = *text;
    s16 sign = 1;
    s16 value = 0;
    int found = FALSE;
    while (IsDigitOrSign(*cursor) == FALSE) {
        if (*cursor == 0) {
            return SCRIPT_NO_NUMBER;
        }
        cursor++;
    }
    while (IsDigitOrSign(*cursor) == TRUE) {
        int character = *cursor;
        if (character == '+') {
        } else if (character == '-') {
            sign = -sign;
        } else {
            found = TRUE;
            value = character - '0' + value * 10;
        }
        cursor++;
    }
    *text = cursor;
    if (found == TRUE) {
        return sign * value;
    }
    return SCRIPT_NO_NUMBER;
}

u8 *FindScriptRecord(const u8 *name) {
    u8 *rec = gScriptWork.mRecords;
    const u8 *recordCursor;
    const u8 *nameCursor;
    while (*rec != 0) {
        for (recordCursor = rec + 1, nameCursor = name;
             *nameCursor == *recordCursor && IsLetterOrUnderscore(*nameCursor) != FALSE &&
             IsLetterOrUnderscore(*nameCursor) == TRUE && IsLetterOrUnderscore(*recordCursor) == TRUE;
             recordCursor++, nameCursor++) {
        }
        if (IsLetterOrUnderscore(*nameCursor) == FALSE && IsLetterOrUnderscore(*recordCursor) == FALSE) {
            return rec;
        }
        rec += *rec;
    }
    return NULL;
}

// Reads the values of a record: a count byte, then that many little-endian 16-bit values.
void ReadScriptRecordValues(const u8 *recordCursor, u16 *values, u32 *count) {
    u8 valuesToRead;
    recordCursor++;
    while (IsLetterOrUnderscore(*recordCursor) == TRUE) {
        recordCursor++;
    }
    valuesToRead = *recordCursor++;
    *count = valuesToRead;
    if (valuesToRead != 0) {
        do {
            *values++ = recordCursor[0] + (recordCursor[1] << 8);
            recordCursor += 2;
            valuesToRead--;
        } while (valuesToRead != 0);
    }
}

// Names of the script commands, in command order, padded to 6 characters.
static const u8 sCommandNames[SCRIPT_CMD_COUNT][6] = {
    "LET   ", "SPR   ", "SPRX  ", "SPRSCR", "SHPSCR", "SHAPE ", "TXT   ", "EOF   ", "TXTSPD",
    "ESC   ", "SYNC  ", "GOTO  ", "SCREEN", "IF    ", "EQ\t  ", "NE    ", "GT\t  ", "LT\t  ",
    "MUSIC ", "SOUND ", "BRA   ", "FADE  ", "SETEYE", "SETLS ", "SETLSC",
};

// DrawTextEx alignment for each value of a text's fifth value: 0 and 3 start the line at x, 1 centres it on x, 2 ends
// it at x.
static const u8 sTextAligns[4] = {0, 2, 1, 0};

// Adds (or, for '-', subtracts) count 16-bit values of src to dst.
void AddOrSubtractValues(const s16 *src, s16 *dst, int count, int op) {
    while (count-- != 0) {
        switch (op) {
            case '+':
                *dst++ += *src++;
                break;
            case '-':
                *dst++ -= *src++;
                break;
        }
    }
}

// Finds the command whose name starts the text, advances the text past it and returns its index.
int ReadScriptCommand(const u8 **text) {
    u32 charIndex;
    const u8 *start = *text;
    const u8 *name = sCommandNames[0];
    u32 commandIndex = 0;
    do {
        u8 firstChar;
        charIndex = 0;
        firstChar = ToUpper(start[0]);
        if (firstChar == name[0]) {
            for (;;) {
                u8 nextChar;
                const u8 *cursor;
                charIndex++;
                cursor = start + (int) charIndex;
                nextChar = ToUpper(*cursor);
                if (nextChar == 0 || nextChar == ' ') {
                    *text = cursor;
                    return commandIndex;
                }
                if (nextChar != name[charIndex]) {
                    break;
                }
            }
        }
        name += 6;
        commandIndex++;
    } while (commandIndex < SCRIPT_CMD_COUNT);
    if (commandIndex >= SCRIPT_CMD_COUNT) {
        OS_Terminate();
    }
    return SCRIPT_CMD_COUNT;
}

// Stores the record for the text: its name, the count of values and the values themselves.
void SetScriptRecordFromText(const u8 *text) {
    u8 name[0x28];
    const u8 *first;
    const u8 *rest;
    u8 *dst;
    u8 *values;
    u8 *rec;
    u32 oldLen;
    u32 count = 0;
    rest = text;
    first = text;
    dst = name;
    CopyUpperName(&first, &dst);
    rec = FindScriptRecord(name);
    if (rec == NULL) {
        oldLen = 0;
        rec = gScriptWork.mRecords;
        while (*rec != 0) {
            rec += *rec;
        }
    } else {
        oldLen = *rec;
    }
    dst = rec + 1;
    CopyUpperName(&rest, &dst);
    values = dst + 1;
    for (;;) {
        s16 number = ReadNumber(&rest);
        if (number == SCRIPT_NO_NUMBER) {
            break;
        }
        WriteS16(number, &values);
        count++;
    }
    if ((u32) (values - gScriptWork.mRecords) >= SCRIPT_RECORDS_SIZE) {
        OS_Terminate();
    }
    *rec = values - rec;
    *dst = count;
    if (oldLen != 0 && *rec != oldLen) {
        OS_Terminate();
    }
}

// Copies the first word of src, upper-cased, to dst; returns the end of the copy.
char *CopyUpperWord(char *dst, const char *src) {
    u8 character;
    do {
        character = *src++;
        if (character == 0) {
            OS_Terminate();
        }
    } while (character == ' ');
    while (character != ' ' && character != 0) {
        *dst++ = ToUpper(character);
        character = *src++;
    }
    *dst = 0;
    return dst;
}

// Clears the output and parses the text into it; returns the number of values.
int ClearAndEvaluate(s16 *out, const u8 *text, u32 size) {
    MIi_CpuClear16(0, out, size);
    return Evaluate(out, text);
}

// Evaluates the text: names of records and numbers, joined by signs, added into out (subtracted after '-'). out is not
// cleared first (ClearAndEvaluate does that). Returns the number of values.
int Evaluate(s16 *out, const u8 *text) {
    s16 buf[0x10];
    u8 name[0x10];
    u32 count;
    u8 *dst;
    const u8 *rec;
    int valueCount = 0;
    int have = FALSE;
    int off;
    u8 op = '+';
    MIi_CpuClear16(0, buf, 0x20);
    while (*text != 0) {
        if (IsNotSignOrSpace(*text) == TRUE) {
            have = FALSE;
            op = '+';
        }
        if (IsLetterOrUnderscore(*text) == TRUE) {
            dst = name;
            CopyUpperName(&text, &dst);
            rec = FindScriptRecord(name);
            // rec is compared with 0 twice (two compares in the code).
            if (rec == NULL && rec == NULL) {
                OS_Terminate();
            }
            off = valueCount;
            ReadScriptRecordValues(rec, buf + off, &count);
            AddOrSubtractValues(buf + off, out + off, count, op);
            have = TRUE;
            valueCount += count;
        } else if (IsSign(*text) == TRUE && have == TRUE) {
            op = *text++;
            valueCount -= count;
        } else if (IsDigitOrSign(*text) == TRUE) {
            off = valueCount;
            buf[off] = ReadNumber(&text);
            AddOrSubtractValues(buf + off, out + off, 1, op);
            count = 1;
            valueCount++;
            have = TRUE;
        } else {
            text++;
        }
    }
    return valueCount;
}

// Reads a sprite (mode 0) or a shape (mode 1) from the text into the next entry of mSprites.
void AddScriptSprite(const u8 *text, int mode) {
    s16 buf[12];
    TexInfo info;
    s32 rect[4];
    ScriptSprite *sprite;
    u32 index;
    int valueCount = ClearAndEvaluate(buf, text, 0x18);
    u32 tableValue;
    u32 shiftX;
    u32 shiftY;
    if (valueCount < 4) {
        OS_Terminate();
    }
    if (valueCount > 12) {
        OS_Terminate();
    }
    if (gScriptWork.mSpriteCount >= SCRIPT_SLOT_COUNT) {
        OS_Terminate();
    }
    SelectLsForSprite(gScriptWork.mSpriteCount, buf[0]);
    index = gScriptWork.mSpriteCount++;
    sprite = gScriptWork.mSprites + index;
    sprite->mId = buf[0];
    if (mode == 0) {
        sprite->mDrawId = gScriptSpriteIds[buf[0]];
        if (buf[4] & SCRIPT_SPRITE_LAYER_1) {
            sprite->mLayer = 1;
        } else {
            sprite->mLayer = 2;
        }
        GetTexInfo(sprite->mDrawId, &info, 0);
        // Both arms clear bit 4 of mUnk_21, one through the bit-field and one as a byte operation. With one form in
        // both arms the compiler merges the arms and drops the test; the original keeps the test and two stores.
        if (info.mFormat > 1) {
            sprite->mTransferTimer = 0;
        } else {
            sprite->mUnk_21 &= ~0x10;
        }
    } else {
        tableValue = gScriptShapes[buf[0]];
        sprite->mDrawId = SCRIPT_DRAW_SHAPE | (u16) tableValue;
        shiftX = 1 << (tableValue >> 24);
        shiftY = 1 << (u8) (tableValue >> 16);
        if (sprite->mDrawOrder >= 0x100) {
            OS_Terminate();
        }
        sprite->mTransferTimer = 0;
        sprite->mLayer = 1;
    }
    sprite->mX = buf[1];
    sprite->mY = buf[2];
    sprite->mDrawOrder = buf[3];
    sprite->mDelayTimer = buf[5];
    sprite->mShowTimer = buf[6];
    sprite->mAnimFramesRemaining = buf[7];
    sprite->mAnimFrameCount = sprite->mAnimFramesRemaining;
    sprite->mFramesPerAnimFrame = buf[8];
    sprite->mAnimFrameFrames = 0;
    sprite->mMoveEndX = buf[9] * SCRIPT_MOVE_SCALE;
    sprite->mMoveEndY = buf[10] * SCRIPT_MOVE_SCALE;
    sprite->mMovePerFrame = buf[11];
    if (buf[4] & SCRIPT_SPRITE_ANIM_LOOP) {
        sprite->mAnimLoop = TRUE;
    } else {
        sprite->mAnimLoop = FALSE;
    }
    if (sprite->mMovePerFrame != 0) {
        sprite->mX = sprite->mX * SCRIPT_MOVE_SCALE;
        sprite->mY = sprite->mY * SCRIPT_MOVE_SCALE;
        sprite->mStartX = sprite->mX;
        sprite->mStartY = sprite->mY;
        sprite->mNoReverse = TRUE;
    }
    if (buf[4] & SCRIPT_SPRITE_MOVE_BOUNCE) {
        sprite->mMoveBounce = TRUE;
    } else {
        sprite->mMoveBounce = FALSE;
    }
    if (buf[4] & SCRIPT_SPRITE_FLIP_ON_RETURN) {
        sprite->mFlipOnReturn = TRUE;
    } else {
        sprite->mFlipOnReturn = FALSE;
    }
    if (!(buf[4] & SCRIPT_SPRITE_SLIDE) && sprite->mMovePerFrame == 0) {
        sprite->mSlideProgress = SCRIPT_SLIDE_END;
        sprite->mStartX = sprite->mX;
        sprite->mStartY = sprite->mY;
        sprite->mNoReverse = FALSE;
        return;
    }
    if (mode == 0) {
        GetSpriteRect(sprite->mDrawId, 0, rect);
        if (buf[4] & SCRIPT_SPRITE_SLIDE_X) {
            sprite->mStartY = sprite->mY;
            if (buf[4] & 2) {
                s32 leftGap;
                if (sprite->mDrawId & SCRIPT_DRAW_FLIP_X) {
                    leftGap = -rect[0];
                } else {
                    leftGap = rect[2];
                }
                sprite->mStartX = -leftGap;
            } else {
                s32 rightGap;
                if (sprite->mDrawId & SCRIPT_DRAW_FLIP_X) {
                    rightGap = rect[2];
                } else {
                    rightGap = -rect[0];
                }
                sprite->mStartX = rightGap + 0x100;
            }
        } else {
            sprite->mStartX = sprite->mX;
            if (buf[4] & 2) {
                sprite->mStartY = 0xc0 - rect[1];
            } else {
                sprite->mStartY = -rect[3];
            }
        }
    } else {
        if (buf[4] & SCRIPT_SPRITE_SLIDE_X) {
            sprite->mStartY = sprite->mY;
            if (buf[4] & 2) {
                sprite->mStartX = -shiftX;
            } else {
                sprite->mStartX = 0x100;
            }
        } else {
            sprite->mStartX = sprite->mX;
            if (buf[4] & 2) {
                sprite->mStartY = 0xc0;
            } else {
                sprite->mStartY = -shiftY;
            }
        }
    }
    sprite->mSlideProgress = 0;
}

// Reads a text from the script line and appends it to mTexts, or to mSecondTexts when its seventh value is non-zero.
void AddScriptText(const u8 *text) {
    s16 buf[8];
    ScriptText *entry;
    u32 valueCount = ClearAndEvaluate(buf, text, 0x10);
    if (valueCount - 6 > 2) {
        OS_Terminate();
    }
    if (buf[6] == 0) {
        entry = gScriptWork.mTexts + gScriptWork.mTextCount++;
        if (gScriptWork.mTextCount >= 0x10) {
            gScriptWork.mTextCount = 0xf;
        }
    } else {
        entry = gScriptWork.mSecondTexts + gScriptWork.mSecondTextCount++;
        if (gScriptWork.mSecondTextCount >= 4) {
            gScriptWork.mSecondTextCount = 3;
        }
    }
    entry->mTextId = gScriptWork.mNextTextId++;
    entry->mX = buf[0];
    entry->mY = buf[1];
    entry->mLineWidth = buf[2];
    entry->mLineHeight = buf[3];
    entry->mAlign = sTextAligns[buf[4]];
    entry->mFontIndex = buf[5];
    if (buf[7] == 0) {
        entry->mLayer = 2;
    } else {
        entry->mLayer = 1;
    }
    entry->mCharCount = CountFileStringChars(gScriptWork.mTextFileId, entry->mTextId,
                                             (gScriptWork.mUnk_280.mTextEscapeFunc != NULL ? 2 : 0) + 1);
    entry->mCharFrameCount = gScriptWork.mCharFrameCount;
}

// Sets mCharFrameCount to 3 plus the value read from the text (Evaluate adds into the 3), or to 3 without a value.
void ScriptCmdTxtSpd(const u8 *text) {
    s16 value[1] = {3};
    if (Evaluate(value, text) > 1) {
        OS_Terminate();
    }
    gScriptWork.mCharFrameCount = value[0];
}

// Sets the state to SCRIPT_STATE_END and plays the queued MUSIC track. Then each queued sound id (mapped through
// mSoundIdFunc when set) is stopped in mode 2, else played unless mSkipToEnd is set. Empties the sound list.
void PlayScriptTrackAndSounds(void) {
    u32 i;
    gScriptWork.mState = SCRIPT_STATE_END;
    if (gScriptWork.mTrackFileId > 0) {
        PlayTrack(gScriptWork.mTrackFileId, 0, gScriptWork.mTrackVolume, 0, 1, 0);
        gScriptWork.mPlayedTrackVolume = gScriptWork.mTrackVolume;
        gScriptWork.mTrackFileId = 0;
    }
    for (i = 0; i < gScriptWork.mSoundCount; i++) {
        u32 id;
        if (gScriptWork.mSoundIdFunc == NULL) {
            id = gScriptWork.mSoundIds[i];
        } else {
            id = gScriptWork.mSoundIdFunc(gScriptWork.mSoundIds[i]);
        }
        if (gScriptWork.mSoundModes[i] == SCRIPT_SOUND_MODE_STOP) {
            StopWave(id);
        } else if (!gScriptWork.mSkipToEnd) {
            PlayWave(id, gScriptWork.mSoundVolumes[i], gScriptWork.mSoundModes[i], 0x40, 0xffff, 0);
        }
    }
    gScriptWork.mSoundCount = 0;
}

// Reads the EOF command's own flags (mEofFlags, read by the wait and finish states) and the values that go with them.
// Flag 8 plays the queued track and sounds and sets the wait timer; flag 0x10 sets the number of lines shown at a time.
void ScriptCmdEof(const u8 *text) {
    s16 buf[3];
    if (ClearAndEvaluate(buf, text, 6) > 3) {
        OS_Terminate();
    }
    gScriptWork.mEofFlags = buf[0];
    if (gScriptWork.mEofFlags & SCRIPT_EOF_PLAY) {
        PlayScriptTrackAndSounds();
        gScriptWork.mWaitTimer = buf[1];
    }
    gSystemState.mTextWindowLineIndex = 0;
    if (gScriptWork.mEofFlags & SCRIPT_EOF_LINE_COUNT) {
        gSystemState.mTextWindowLineCount = buf[2];
    } else {
        gSystemState.mTextWindowLineCount = gScriptWork.mDefaultWindowLineCount;
    }
}

// Reads up to 16 values from the text into the next entry of the event queue. There is no full check, so a write can
// overwrite an entry that was not read yet.
void QueueScriptEvent(const u8 *text) {
    int len = ClearAndEvaluate(&gScriptWork.mEvents[gScriptWork.mUnk_280.mEventWriteIndex].mKind, text, 0x20);
    if (len > 0x10) {
        OS_Terminate();
    }
    gScriptWork.mEvents[gScriptWork.mUnk_280.mEventWriteIndex].mValueCount = len;
    gScriptWork.mUnk_280.mEventWriteIndex = (gScriptWork.mUnk_280.mEventWriteIndex + 1) & 0xf;
}

// Finds the entry of the text-name file (mTextNameFileId) whose first word, upper-cased, equals name's and stores its
// index in mNextTextId.
void ScriptCmdSync(const u8 *name) {
    char first[0x20];
    char second[0x20];
    int i;
    CopyUpperWord(first, name);
    for (i = 2;; i++) {
        if (GetFileValueType(gScriptWork.mTextNameFileId, i) == 4) {
            const u8 *fileString = GetFileString(gScriptWork.mTextNameFileId, i);
            if (fileString[0] != 0) {
                CopyUpperWord(second, fileString);
                if (StringsEqual(first, second) == TRUE) {
                    gScriptWork.mNextTextId = i;
                    return;
                }
            }
        }
    }
}

// Moves mLineId and mNextTextId by the two values read from the text (relative).
void ScriptCmdGoto(const u8 *text) {
    s16 offsets[0x10];
    if (ClearAndEvaluate(offsets, text, 0x20) > 2) {
        OS_Terminate();
    }
    gScriptWork.mLineId += offsets[0];
    gScriptWork.mNextTextId += offsets[1];
}

// The SPRSCR (flag 1) and SHPSCR (flag 0) commands: reads an index and up to two more values. mScrDrawId becomes the
// sprite or shape table entry, with the marker bits described at mScrDrawId, and the two values become mScrX and
// mScrY. While mUnk_280.mHasSharedModel is set (SetupPrompt sets it for a prompt with a shared model) nothing is
// stored.
void SetScriptScrSprite(const u8 *text, int flag) {
    s16 values[3];
    int valueCount;
    s32 drawId;
    s32 sel;
    values[1] = 0;
    values[2] = 0;
    valueCount = ClearAndEvaluate(values, text, 6);
    if (valueCount != 1 && valueCount != 3) {
        OS_Terminate();
    }
    {
        ScriptWorkTail *workTail = &gScriptWork.mUnk_280;
        if (workTail->mHasSharedModel == 0) {
            if (flag == 0) {
                drawId = gScriptShapes[values[0]] & 0x7fff;
                sel = 2;
            } else {
                drawId = gScriptSpriteIds[values[0]];
                sel = 1;
            }
            workTail->mScrDrawId = drawId - (sel << 30);
            gScriptWork.mUnk_280.mScrX = values[1];
            gScriptWork.mUnk_280.mScrY = values[2];
        }
    }
}

// Reads a value and a mode. Odd modes store the value in mPendingImageIndices[0] and the mode in
// mPendingImageLayers[0]. Even modes store it in mPendingImageIndices[1] and set mPendingImageLayers[1] to 2.
void ScriptCmdScreen(const u8 *text) {
    s16 values[4];
    if (ClearAndEvaluate(values, text, 8) > 2) {
        OS_Terminate();
    }
    if (values[1] & 1) {
        gScriptWork.mUnk_280.mPendingImageIndices[0] = values[0];
        gScriptWork.mUnk_280.mPendingImageLayers[0] = values[1];
    } else {
        gScriptWork.mUnk_280.mPendingImageIndices[1] = values[0];
        gScriptWork.mUnk_280.mPendingImageLayers[1] = SCRIPT_IMAGE_LAYER_2;
    }
}

// Reads the two values compared by the conditional commands.
void ScriptCmdIf(const u8 *text) {
    s16 values[2];
    if (ClearAndEvaluate(values, text, 4) != 2) {
        OS_Terminate();
    }
    gScriptWork.mUnk_280.mIfValueA = values[0];
    gScriptWork.mUnk_280.mIfValueB = values[1];
}

// Adds the value to mLineId when the two compared values are equal.
void ScriptCmdEq(const u8 *text) {
    s16 lineOffsets[0x10];
    if (gScriptWork.mUnk_280.mIfValueA == gScriptWork.mUnk_280.mIfValueB) {
        if (ClearAndEvaluate(lineOffsets, text, 0x20) != 1) {
            OS_Terminate();
        }
        gScriptWork.mLineId += lineOffsets[0];
    }
}

// Adds the value to mLineId when the two compared values differ.
void ScriptCmdNe(const u8 *text) {
    s16 lineOffsets[0x10];
    if (gScriptWork.mUnk_280.mIfValueA != gScriptWork.mUnk_280.mIfValueB) {
        if (ClearAndEvaluate(lineOffsets, text, 0x20) != 1) {
            OS_Terminate();
        }
        gScriptWork.mLineId += lineOffsets[0];
    }
}

// Adds the value to mLineId when the first compared value is greater.
void ScriptCmdGt(const u8 *text) {
    s16 lineOffsets[8];
    if (gScriptWork.mUnk_280.mIfValueA > gScriptWork.mUnk_280.mIfValueB) {
        if (ClearAndEvaluate(lineOffsets, text, 0x10) != 1) {
            OS_Terminate();
        }
        gScriptWork.mLineId += lineOffsets[0];
    }
}

// Adds the value to mLineId when the first compared value is smaller.
void ScriptCmdLt(const u8 *text) {
    s16 lineOffsets[8];
    if (gScriptWork.mUnk_280.mIfValueA < gScriptWork.mUnk_280.mIfValueB) {
        if (ClearAndEvaluate(lineOffsets, text, 0x10) != 1) {
            OS_Terminate();
        }
        gScriptWork.mLineId += lineOffsets[0];
    }
}

// Reads a track index and an optional volume (default 100) into mTrackFileId and mTrackVolume. The index goes through
// the remap table when that is enabled, which it is not in this build (its first entry is 0).
void ScriptCmdMusic(const u8 *text) {
    s16 values[4] = {0, 0, 0, 0};
    int valueCount = Evaluate(values, text);
    if (valueCount != 1 && valueCount != 2) {
        OS_Terminate();
    }
    if (valueCount == 1) {
        values[1] = SCRIPT_DEFAULT_VOLUME;
    }
    if (gScriptTrackFileIds[0] != 0) {
        gScriptWork.mTrackFileId = gScriptTrackFileIds[values[0]];
    } else {
        gScriptWork.mTrackFileId = values[0];
    }
    gScriptWork.mTrackVolume = values[1];
}

// Appends one sound at mSoundCount: the id from the sound table, the volume (default 100) and the mode in 0..2.
void ScriptCmdSound(const u8 *text) {
    s16 values[4] = {0, 0, 0, 0};
    u8 idx = gScriptWork.mSoundCount++;
    int valueCount = Evaluate(values, text);
    int ok;
    if (valueCount < 1 || valueCount > 3) {
        OS_Terminate();
    }
    if (valueCount == 1) {
        values[1] = SCRIPT_DEFAULT_VOLUME;
    }
    ok = FALSE;
    if (values[2] >= 0 && values[2] <= 2) {
        ok = TRUE;
    }
    if (ok == FALSE) {
        OS_Terminate();
    }
    gScriptWork.mSoundIds[idx] = gScriptSoundIds[values[0]];
    gScriptWork.mSoundVolumes[idx] = values[1];
    gScriptWork.mSoundModes[idx] = values[2];
}

// Starts the script at the line named by the text, then steps mLineId back by one (the reader's increment follows).
void ScriptCmdBra(const u8 *name) {
    StartScriptAtName(name);
    gScriptWork.mLineId--;
}

// Reads flags; bit 0 and bit 1 each trigger SetFaded with that bit.
void ScriptCmdFade(const u8 *text) {
    s16 flags[1] = {0};
    if (Evaluate(flags, text) != 1) {
        OS_Terminate();
    }
    if (flags[0] & 1) {
        SetFaded(1);
    }
    if (flags[0] & 2) {
        SetFaded(2);
    }
}

// Parses a text command (slot number, two ids, a value and up to five timing values) and fills that slot,
// or marks it unused when only the slot number is given.
void ScriptCmdSetEye(const u8 *text) {
    s16 values[9] = {0};
    ScriptEye *slot;
    int valueCount = Evaluate(values, text);
    BOOL ok;
    if (valueCount != 1 && (valueCount < 4 || valueCount >= 10)) {
        OS_Terminate();
    }
    ok = FALSE;
    if (values[0] >= 0 && values[0] < SCRIPT_SLOT_COUNT) {
        ok = TRUE;
    }
    if (ok == FALSE) {
        OS_Terminate();
    }
    slot = &gScriptWork.mEyes[values[0]];
    if (valueCount > 1) {
        slot->mUsed = TRUE;
        slot->mId = values[1];
        slot->mAltId = values[2];
        if (slot->mId < 0 && slot->mAltId < 0) {
            OS_Terminate();
        }
        if (slot->mId < -1 || slot->mAltId < -1) {
            OS_Terminate();
        }
        slot->mSpriteId = values[3];
        if (slot->mSpriteId < 0) {
            OS_Terminate();
        }
        slot->mDelayMin = SCRIPT_EYE_DELAY_MIN;
        slot->mDelayLimit = SCRIPT_EYE_DELAY_LIMIT;
        slot->mAltFrameCount = SCRIPT_EYE_ALT_FRAMES;
        slot->mOffsetX = 0;
        slot->mOffsetY = 0;
        if (valueCount > 4) {
            slot->mDelayMin = values[4];
            if (valueCount > 5) {
                slot->mDelayLimit = values[5];
                if (valueCount > 6) {
                    slot->mAltFrameCount = values[6];
                    if (valueCount > 7) {
                        slot->mOffsetX = values[7];
                        if (valueCount > 8) {
                            slot->mOffsetY = values[8];
                        }
                    }
                }
            }
        }
    } else {
        slot->mUsed = FALSE;
    }
}

// Looks up the eye in use whose sprite id equals spriteId and steps its countdown. Returns in id the id it shows (mId,
// or mAltId while the alternate shows; -1 when no eye matches) and in dx, dy its offsets. When the countdown is -1 it
// draws a new delay from mDelayMin up to mDelayLimit - 1.
void UpdateScriptEye(int spriteId, int *id, int *dx, int *dy) {
    ScriptEye *slot;
    u32 i;
    *id = -1;
    for (i = 0, slot = gScriptWork.mEyes; i < SCRIPT_SLOT_COUNT; i++, slot++) {
        if (slot->mUsed == TRUE && slot->mSpriteId == spriteId) {
            *dx = slot->mOffsetX;
            *dy = slot->mOffsetY;
            *id = slot->mId;
            if (slot->mTimer == -1) {
                u16 lo;
                slot->mShowingAlt = FALSE;
                lo = slot->mDelayMin;
                slot->mTimer = lo + NextRandom() % (slot->mDelayLimit - lo);
                return;
            }
            if (slot->mShowingAlt == TRUE) {
                *id = slot->mAltId;
            }
            slot->mTimer--;
            if (slot->mTimer == 0) {
                if (slot->mShowingAlt == FALSE) {
                    slot->mTimer = slot->mAltFrameCount;
                    slot->mShowingAlt = TRUE;
                    return;
                }
                slot->mTimer = -1;
                return;
            }
            return;
        }
    }
}

// Parses a text command (slot number, a value and up to five more) and fills that Ls entry,
// or marks it unused when only the slot number is given.
void ScriptCmdSetLs(const u8 *text) {
    s16 values[8] = {0};
    ScriptLs *rec;
    int valueCount = Evaluate(values, text);
    BOOL ok;
    if (valueCount != 1 && (valueCount < 3 || valueCount >= 9)) {
        OS_Terminate();
    }
    ok = FALSE;
    if (values[0] >= 0 && values[0] < SCRIPT_SLOT_COUNT) {
        ok = TRUE;
    }
    if (ok == FALSE) {
        OS_Terminate();
    }
    rec = &gScriptWork.mLsList[values[0]];
    if (valueCount > 1) {
        rec->mUsed = TRUE;
        rec->mStillId = values[1];
        if (rec->mStillId < -1) {
            OS_Terminate();
        }
        rec->mAnimId = values[2];
        rec->mAnimFrameCount = 2;
        rec->mFramesPerAnimFrame = 2;
        rec->mOffsetX = 0;
        rec->mOffsetY = 0;
        rec->mSpriteId = -1;
        if (valueCount > 3) {
            rec->mAnimFrameCount = values[3];
            if (valueCount > 4) {
                rec->mFramesPerAnimFrame = values[4];
                if (valueCount > 5) {
                    rec->mOffsetX = values[5];
                    if (valueCount > 6) {
                        rec->mOffsetY = values[6];
                        if (valueCount > 7) {
                            rec->mSpriteId = values[7];
                        }
                    }
                }
            }
        }
    } else {
        rec->mUsed = FALSE;
    }
}

// Parses a text command with no values or two (an Ls index and a sprite index) and selects them.
void ScriptCmdSetLsc(const u8 *text) {
    s16 values[2] = {0};
    int valueCount = Evaluate(values, text);
    if (valueCount != 0 && valueCount != 2) {
        OS_Terminate();
    }
    if (valueCount == 2) {
        SelectLs(values[0], values[1]);
    } else {
        SelectLs(-1, -1);
    }
}

// Stores the two selected indexes (each -1 or 0..0x1f) and, when both are set, checks that the Ls entry is in use.
void SelectLs(int lsIndex, int spriteIndex) {
    BOOL ok;
    gScriptWork.mUnk_280.mLsIndex = lsIndex;
    gScriptWork.mUnk_280.mLsSpriteIndex = spriteIndex;
    ok = FALSE;
    if (gScriptWork.mUnk_280.mLsIndex >= -1 && gScriptWork.mUnk_280.mLsIndex < SCRIPT_SLOT_COUNT) {
        ok = TRUE;
    }
    if (ok == FALSE) {
        OS_Terminate();
    }
    ok = FALSE;
    if (gScriptWork.mUnk_280.mLsSpriteIndex >= -1 && gScriptWork.mUnk_280.mLsSpriteIndex < SCRIPT_SLOT_COUNT) {
        ok = TRUE;
    }
    if (ok == FALSE) {
        OS_Terminate();
    }
    if (gScriptWork.mUnk_280.mLsIndex != -1 && gScriptWork.mUnk_280.mLsSpriteIndex != -1) {
        if (gScriptWork.mLsList[gScriptWork.mUnk_280.mLsIndex].mUsed != TRUE) {
            OS_Terminate();
        }
    }
}

// Selects the Ls entry in use whose sprite id equals id for the sprite at index; when none matches, the previous
// selection stays.
void SelectLsForSprite(int index, int id) {
    ScriptLs *rec;
    u32 i;
    for (i = 0, rec = gScriptWork.mLsList; i < SCRIPT_SLOT_COUNT; i++, rec++) {
        if (rec->mUsed == TRUE && rec->mSpriteId == id) {
            SelectLs(i, index);
            return;
        }
    }
}

// Swaps the sprite's position with its slide start and restarts the slide, so it slides back. Does nothing while
// mNoReverse is set.
void ReverseScriptSprite(ScriptSprite *rec) {
    if (!rec->mNoReverse) {
        s16 savedCoord = rec->mX;
        rec->mX = rec->mStartX;
        rec->mStartX = savedCoord;
        savedCoord = rec->mY;
        rec->mY = rec->mStartY;
        rec->mStartY = savedCoord;
        rec->mSlideProgress = 0;
    }
}

// Runs ReverseScriptSprite on every sprite.
void ReverseScriptSprites(void) {
    u32 i;
    for (i = 0; i < gScriptWork.mSpriteCount; i++) {
        ReverseScriptSprite(&gScriptWork.mSprites[i]);
    }
}

// Ends the wait after an EOF line: sets the state to SCRIPT_STATE_FINISH, clears the texts unless EOF flag 2 is set,
// and reverses the sprites unless EOF flag 1 is set.
void StartEofFinish(void) {
    gScriptWork.mState = SCRIPT_STATE_FINISH;
    if (!(gScriptWork.mEofFlags & SCRIPT_EOF_KEEP_TEXTS)) {
        gScriptWork.mTextCount = 0;
    }
    if (!(gScriptWork.mEofFlags & SCRIPT_EOF_KEEP_SPRITES)) {
        ReverseScriptSprites();
    }
}

u8 GetScriptState(void) {
    return gScriptWork.mState;
}

void ClearScriptEvents(void) {
    gScriptWork.mUnk_280.mEventReadIndex = 0;
    gScriptWork.mUnk_280.mEventWriteIndex = 0;
}

// Takes the next event off the queue; returns 0 when it is empty.
ScriptEvent *NextScriptEvent(void) {
    u8 read = gScriptWork.mUnk_280.mEventReadIndex;
    if (read != gScriptWork.mUnk_280.mEventWriteIndex) {
        gScriptWork.mUnk_280.mEventReadIndex = (read + 1) & 0xf;
        return &gScriptWork.mEvents[read];
    }
    return NULL;
}

// Resets one camera byte and steps another through 0..0x1f.
void SetupSpriteViewNextPolygonId(void) {
    SetupOrthoSpriteView();
    gMapState.mCamera.mView.mPolygonAlpha = 0;
    gMapState.mCamera.mView.mPolygonId++;
    gMapState.mCamera.mView.mPolygonId &= 0x1f;
}

// Runs one frame of the script engine: applies queued screen changes, moves and draws the script sprites, builds and
// draws the message text, then reads script commands until one waits. Repeats while mSkipToEnd is set.
void UpdateScript(int (*callback)(void)) {
    u8 text[SCRIPT_TEXT_SIZE];
    u8 name[0x80];
    TexInfo info;
    int dx;
    int dy;
    int id;
    const u8 *line;
    BOOL flag;
    BOOL done;
    int i;
    u32 start;
    s32 flip;
    u8 saved;

    if (gScriptWork.mUnk_280.mTextEscapeFunc != NULL) {
        gSystemState.mTextEscapeFunc = (u32(*)(u32)) gScriptWork.mUnk_280.mTextEscapeFunc;
    }
    do {
        done = FALSE;
        flag = FALSE;
        if (gScriptWork.mScriptFileId == 0) {
            OS_Terminate();
        }
        gScriptWork.mSpritesBusy = FALSE;
        for (i = 0; i < 2; i++) {
            if (gScriptWork.mUnk_280.mPendingImageLayers[i] != 0) {
                u16 image = gScriptImageIds[gScriptWork.mUnk_280.mPendingImageIndices[i]];
                SetFaded(gScriptWork.mUnk_280.mPendingImageLayers[i]);
                LoadImage(image, gScriptWork.mUnk_280.mPendingImageLayers[i]);
                if (gScriptWork.mUnk_280.mPendingImageLayers[i] == SCRIPT_IMAGE_LAYER_1) {
                    gScriptWork.mUnk_280.mScrDrawId = 0;
                    gScriptWork.mUnk_280.mLayer1ImageId = image;
                    flag = TRUE;
                } else if (gScriptWork.mUnk_280.mPendingImageLayers[i] == SCRIPT_IMAGE_LAYER_2) {
                    gScriptWork.mUnk_280.mLayer2ImageId = image;
                } else if (gScriptWork.mUnk_280.mPendingImageLayers[i] == SCRIPT_IMAGE_LAYER_BOTH) {
                    flag = TRUE;
                    gScriptWork.mUnk_280.mLayer1ImageId = gScriptWork.mUnk_280.mLayer2ImageId = image;
                }
                gScriptWork.mUnk_280.mPendingImageLayers[i] = 0;
            }
            if (flag == 1 && (gSystemState.mFlags & 0x80)) {
                SetupGxDisplay();
            }
        }

        if (gScriptWork.mUnk_280.mScrDrawId != 0) {
            if (gScriptWork.mUnk_280.mScrDrawId & SCRIPT_SCR_NEW) {
                gScriptWork.mUnk_280.mScrDrawId &= 0x7fffffff;
                SetFaded(1);
                gScriptWork.mUnk_280.mLastScrDrawId = gScriptWork.mUnk_280.mScrDrawId;
            }
            if (!(gScriptWork.mUnk_280.mScrDrawId & SCRIPT_SCR_SPRITE)) {
                DrawModelFileOrtho(gScriptWork.mUnk_280.mScrDrawId, gScriptWork.mUnk_280.mScrX,
                                   gScriptWork.mUnk_280.mScrY, 0x4000, 0x1000, 0x8000, 0xff, 0);
            } else {
                u32 tex = gScriptWork.mUnk_280.mScrDrawId & 0x3fffffff;
                GetTexInfo(tex, &info, 0);
                if (info.mFormat <= 1) {
                    OS_Terminate();
                }
                SetupSpriteViewNextPolygonId();
                DrawSprite(tex + 0x800000, gScriptWork.mUnk_280.mScrX, gScriptWork.mUnk_280.mScrY, 0xff, 1);
            }
        }

        for (i = 0; i < gScriptWork.mSpriteCount; i++) {
            ScriptSprite *sprite = &gScriptWork.mSprites[i];
            int drawX;
            int drawY;
            flip = 0;
            if (sprite->mDelayTimer != 0) {
                gScriptWork.mSpritesBusy = TRUE;
                sprite->mDelayTimer--;
                continue;
            }
            if (sprite->mShowTimer != 0) {
                gScriptWork.mSpritesBusy = TRUE;
                sprite->mShowTimer--;
                if (sprite->mShowTimer == 0) {
                    if (sprite->mStartX == sprite->mX && sprite->mStartY == sprite->mY) {
                        sprite->mDrawId = -1;
                    } else {
                        ReverseScriptSprite(sprite);
                        sprite->mNoReverse = TRUE;
                    }
                }
            }
            if (sprite->mFramesPerAnimFrame != 0 && sprite->mDrawId != -1) {
                gScriptWork.mSpritesBusy = TRUE;
                sprite->mAnimFrameFrames++;
                if (sprite->mAnimFrameFrames == sprite->mFramesPerAnimFrame) {
                    sprite->mDrawId++;
                    sprite->mAnimFrameFrames = 0;
                    sprite->mAnimFramesRemaining--;
                    if (sprite->mAnimFramesRemaining == 0) {
                        if (sprite->mAnimLoop == FALSE) {
                            sprite->mDrawId--;
                            sprite->mFramesPerAnimFrame = 0;
                        } else {
                            gScriptWork.mSpritesBusy = FALSE;
                            sprite->mDrawId -= sprite->mAnimFrameCount;
                            sprite->mAnimFramesRemaining = sprite->mAnimFrameCount;
                        }
                    }
                }
            }
            if (sprite->mMovePerFrame != 0) {
                s16 to = sprite->mMovePerFrame > 0 ? sprite->mMoveEndX : sprite->mStartX;
                if (sprite->mX < to) {
                    sprite->mX += abs(sprite->mMovePerFrame);
                    if (sprite->mX >= to) {
                        sprite->mX = to;
                        if (sprite->mMoveBounce == TRUE) {
                            sprite->mMovePerFrame = -sprite->mMovePerFrame;
                        }
                    }
                } else if (sprite->mX > to) {
                    sprite->mX -= abs(sprite->mMovePerFrame);
                    if (sprite->mX <= to) {
                        sprite->mX = to;
                        if (sprite->mMoveBounce == TRUE) {
                            sprite->mMovePerFrame = -sprite->mMovePerFrame;
                        }
                    }
                }
                to = sprite->mMovePerFrame > 0 ? sprite->mMoveEndY : sprite->mStartY;
                if (sprite->mY < to) {
                    sprite->mY += abs(sprite->mMovePerFrame);
                    if (sprite->mY >= to) {
                        sprite->mY = to;
                        if (sprite->mMoveBounce == TRUE) {
                            sprite->mMovePerFrame = -sprite->mMovePerFrame;
                        }
                    }
                } else if (sprite->mY > to) {
                    sprite->mY -= abs(sprite->mMovePerFrame);
                    if (sprite->mY <= to) {
                        sprite->mY = to;
                        if (sprite->mMoveBounce == TRUE) {
                            sprite->mMovePerFrame = -sprite->mMovePerFrame;
                        }
                    }
                }
                if (sprite->mMovePerFrame < 0 && sprite->mFlipOnReturn == TRUE) {
                    flip = SCRIPT_DRAW_FLIP_X;
                }
                drawX = sprite->mX / SCRIPT_MOVE_SCALE;
                drawY = sprite->mY / SCRIPT_MOVE_SCALE;
            } else if (sprite->mSlideProgress < SCRIPT_SLIDE_END) {
                if (sprite->mTransferTimer == 0) {
                    sprite->mSlideProgress += 20;
                } else if (sprite->mTransferTimer > 1) {
                    sprite->mTransferTimer--;
                } else if (gSystemState.mTransferCount == 0) {
                    sprite->mTransferTimer = 0;
                }
                gScriptWork.mSpritesBusy = TRUE;
                drawX = MapRangeFromZero(sprite->mSlideProgress < SCRIPT_SLIDE_END ? sprite->mSlideProgress
                                                                                   : SCRIPT_SLIDE_END,
                                         SCRIPT_SLIDE_END, sprite->mStartX, sprite->mX);
                drawY = MapRangeFromZero(sprite->mSlideProgress < SCRIPT_SLIDE_END ? sprite->mSlideProgress
                                                                                   : SCRIPT_SLIDE_END,
                                         SCRIPT_SLIDE_END, sprite->mStartY, sprite->mY);
                if (drawX == sprite->mX && drawY == sprite->mY) {
                    sprite->mSlideProgress = SCRIPT_SLIDE_END;
                }
            } else {
                drawX = sprite->mX;
                drawY = sprite->mY;
            }

            if (gScriptWork.mSkipToEnd == FALSE) {
                if (!(sprite->mDrawId & SCRIPT_DRAW_SHAPE)) {
                    if (gScriptWork.mSpriteDrawFunc != NULL) {
                        gScriptWork.mSpriteDrawFunc(sprite->mDrawId ^ flip, drawX, drawY, sprite->mDrawOrder,
                                                    sprite->mLayer);
                    } else {
                        GetTexInfo(sprite->mDrawId, &info, 0);
                        if (info.mFormat > 1) {
                            SetupSpriteViewNextPolygonId();
                            DrawSprite(sprite->mDrawId ^ (flip + 0x800000), drawX, drawY, sprite->mDrawOrder,
                                       sprite->mLayer);
                        } else {
                            DrawSprite(flip ^ sprite->mDrawId, drawX, drawY, sprite->mDrawOrder, sprite->mLayer);
                        }
                    }
                } else {
                    DrawModelFileOrtho(sprite->mDrawId & 0x7fffffff, drawX, drawY, sprite->mDrawOrder << 6, 0x1000,
                                       0x8000, 0xff, 0);
                }
            }

            UpdateScriptEye(sprite->mId, &id, &dx, &dy);
            if (id != -1) {
                id = gScriptSpriteIds[id];
                GetTexInfo(id, &info, 0);
                if (info.mFormat > 1) {
                    SetupSpriteViewNextPolygonId();
                    DrawSprite(id + flip + 0x800000, drawX + dx, drawY + dy, sprite->mDrawOrder - 2, sprite->mLayer);
                } else {
                    DrawSprite(id + flip, drawX + dx, drawY + dy, sprite->mDrawOrder - 2, sprite->mLayer);
                }
            }

            if (gScriptWork.mUnk_280.mLsIndex != -1 && gScriptWork.mUnk_280.mLsSpriteIndex == i) {
                ScriptLs *rec = &gScriptWork.mLsList[gScriptWork.mUnk_280.mLsIndex];
                id = -1;
                if (gScriptWork.mUnk_280.mLsTimer != 0) {
                    gScriptWork.mUnk_280.mLsTimer--;
                    // Always true: mAnimId is 16-bit.
                    if (rec->mAnimId != -1) {
                        id = gScriptSpriteIds[rec->mAnimId] +
                             (gSystemState.mElapsedFrames / rec->mFramesPerAnimFrame) % rec->mAnimFrameCount;
                    }
                } else if (rec->mStillId != -1) {
                    id = gScriptSpriteIds[rec->mStillId];
                }
                if (id != -1) {
                    GetTexInfo(id, &info, 0);
                    if (info.mFormat > 1) {
                        SetupSpriteViewNextPolygonId();
                        DrawSprite(id + flip + 0x800000, drawX + rec->mOffsetX, drawY + rec->mOffsetY,
                                   sprite->mDrawOrder - 2, sprite->mLayer);
                    } else {
                        DrawSprite(id + flip, drawX + rec->mOffsetX, drawY + rec->mOffsetY, sprite->mDrawOrder - 2,
                                   sprite->mLayer);
                    }
                }
            }
        }

        {
            u32 len;
            start = 0;
            len = 0;
            i = 0;
            for (; i < gScriptWork.mTextCount; i++) {
                ScriptText *entry = &gScriptWork.mTexts[i];
                const u8 *fileString;
                u16 pos;
                if (gScriptWork.mUnk_280.mTextEscapeFunc != NULL) {
                    fileString = name;
                    CopyFileString(gScriptWork.mTextFileId, entry->mTextId, name, 1);
                } else {
                    fileString = GetFileString(gScriptWork.mTextFileId, entry->mTextId);
                }
                pos = gSystemState.mTextCharLimit;
                if (pos >= start && pos <= start + entry->mCharCount) {
                    gScriptWork.mCharFrames++;
                    if (gScriptWork.mCharFrames > entry->mCharFrameCount && gScriptWork.mTextIncomplete == TRUE) {
                        gScriptWork.mUnk_280.mLsTimer = entry->mCharFrameCount + 1;
                        gSystemState.mTextCharLimit = pos + 1;
                        if (gScriptWork.mCharSoundId != 0) {
                            PlayWave(gScriptWork.mCharSoundId, 100, 0, 0x40, 0xffff, 0);
                        }
                        gScriptWork.mCharFrames = 0;
                    }
                }
                start += entry->mCharCount;
                while (*fileString != 0) {
                    text[len++] = *fileString++;
                }
                if (len >= SCRIPT_TEXT_SIZE) {
                    OS_Terminate();
                }
            }
            text[len] = 0;

            if (gScriptWork.mSkipToEnd == FALSE && len != 0) {
                ScriptText *entry = gScriptWork.mTexts;
                u8 value = 0;
                u32 extra = 0;
                if (callback != NULL) {
                    value = callback();
                }
                GetTexInfo(gScriptFonts[entry->mFontIndex]->mGlyph, &info, 0);
                if (info.mFormat > 1) {
                    extra = TEXT_ROTATE;
                    saved = gSystemState.mUnk_30a[0];
                    gSystemState.mUnk_30a[0] = value;
                    SetupSpriteViewNextPolygonId();
                }
                DrawTextEx(entry->mX, entry->mY + gScriptWork.mTextOffsetY, gScriptFonts, entry->mFontIndex, text, 0,
                           extra + (entry->mAlign + (TEXT_LINE_WINDOW | TEXT_LIMIT | TEXT_HILITE) +
                                    (gScriptWork.mUnk_280.mTextEscapeFunc != NULL ? TEXT_ESCAPES : 0)),
                           entry->mLineWidth, entry->mLineHeight, entry->mLayer);
                if (extra & TEXT_ROTATE) {
                    gSystemState.mUnk_30a[0] = saved;
                }
                gScriptWork.mTextIncomplete = gSystemState.mTextIncomplete;
            }
        }

        if (gScriptWork.mState == SCRIPT_STATE_END) {
            return;
        }
        if (gScriptWork.mState == SCRIPT_STATE_WAIT) {
            if (gScriptWork.mSkipToEnd == TRUE ||
                (gScriptWork.mSpriteCount == 0 && gScriptWork.mTextCount == 0 && gScriptWork.mWaitTimer == 0)) {
                StartEofFinish();
            } else {
                if (gScriptWork.mFastText == TRUE && gScriptWork.mTextIncomplete == TRUE) {
                    gSystemState.mTextCharLimit += 2;
                }
                if (gScriptWork.mWaitTimer != 0 && --gScriptWork.mWaitTimer == 0) {
                    StartEofFinish();
                } else if (!(gScriptWork.mEofFlags & SCRIPT_EOF_PLAY) &&
                           ((gSystemState.mKeysDown & 1) ||
                            (gTouchInput.mTrail.mTouchState.mButtonState & 0x4000ffff) == 0x40000400)) {
                    if (gScriptWork.mTextIncomplete == TRUE) {
                        if ((gSystemState.mKeysPressed & 1) ||
                            (gTouchInput.mTrail.mTouchState.mButtonState & 0xc000ffff) == 0xc0000400) {
                            gScriptWork.mUnk_1c |= 2;
                        }
                    } else if ((gSystemState.mKeysPressed & 1) ||
                               (gTouchInput.mTrail.mTouchState.mButtonState & 0xc000ffff) == 0xc0000400) {
                        if (gSystemState.mTextWindowLineIndex + gSystemState.mTextWindowLineCount <
                            gSystemState.mTextLineCount) {
                            gSystemState.mTextWindowLineIndex += gSystemState.mTextWindowLineCount;
                        } else {
                            StartEofFinish();
                        }
                    }
                }
            }
        } else if (gScriptWork.mState == SCRIPT_STATE_FINISH) {
            if (gScriptWork.mSkipToEnd == TRUE || gScriptWork.mSpritesBusy == FALSE) {
                if (((gMapState.mCamera.mView.mLookAtFrames != 0 && gMapState.mCamera.mView.mLookAtMode == 8 &&
                      (gSystemState.mFlags & 0x80)) ||
                     (gMapState.mCamera.mView.mPosFrames != 0 && (gSystemState.mFlags & 0x80))) &&
                    !(gSystemState.mFlags & 0x08000000)) {
                    continue;
                }
                if (!(gScriptWork.mEofFlags & SCRIPT_EOF_KEEP_SPRITES)) {
                    gScriptWork.mSpriteCount = 0;
                    gScriptWork.mUnk_280.mLsIndex = gScriptWork.mUnk_280.mLsSpriteIndex = -1;
                }
                if (gScriptWork.mEofFlags & SCRIPT_EOF_END) {
                    gScriptWork.mState = SCRIPT_STATE_END;
                    PlayScriptTrackAndSounds();
                } else {
                    gScriptWork.mState = SCRIPT_STATE_READ;
                }
            }
        } else {
            gScriptWork.mFastText = FALSE;
            do {
                int kind = GetFileValueType(gScriptWork.mScriptFileId, gScriptWork.mLineId);
                // kind is compared with 0 before the test for 4 (both compares are in the code).
                if (kind != 0 && kind == 4) {
                    line = GetFileString(gScriptWork.mScriptFileId, gScriptWork.mLineId);
                    switch (ReadScriptCommand(&line)) {
                        case SCRIPT_CMD_LET:
                            SetScriptRecordFromText(line);
                            break;
                        case SCRIPT_CMD_SPR:
                            AddScriptSprite(line, 0);
                            break;
                        case SCRIPT_CMD_SPRX:
                            AddScriptSprite(line, 0);
                            gScriptWork.mSprites[gScriptWork.mSpriteCount - 1].mDrawId |= SCRIPT_DRAW_FLIP_X;
                            break;
                        case SCRIPT_CMD_SPRSCR:
                            SetScriptScrSprite(line, 1);
                            break;
                        case SCRIPT_CMD_SHPSCR:
                            SetScriptScrSprite(line, 0);
                            break;
                        case SCRIPT_CMD_SHAPE:
                            AddScriptSprite(line, 1);
                            break;
                        case SCRIPT_CMD_TXT:
                            AddScriptText(line);
                            gSystemState.mTextCharLimit = 0;
                            break;
                        case SCRIPT_CMD_TXTSPD:
                            ScriptCmdTxtSpd(line);
                            break;
                        case SCRIPT_CMD_EOF:
                            ScriptCmdEof(line);
                            gScriptWork.mState = SCRIPT_STATE_WAIT;
                            done = TRUE;
                            break;
                        case SCRIPT_CMD_ESC:
                            QueueScriptEvent(line);
                            break;
                        case SCRIPT_CMD_SYNC:
                            ScriptCmdSync(line);
                            break;
                        case SCRIPT_CMD_GOTO:
                            ScriptCmdGoto(line);
                            break;
                        case SCRIPT_CMD_SCREEN:
                            ScriptCmdScreen(line);
                            break;
                        case SCRIPT_CMD_IF:
                            ScriptCmdIf(line);
                            break;
                        case SCRIPT_CMD_EQ:
                            ScriptCmdEq(line);
                            break;
                        case SCRIPT_CMD_NE:
                            ScriptCmdNe(line);
                            break;
                        case SCRIPT_CMD_GT:
                            ScriptCmdGt(line);
                            break;
                        case SCRIPT_CMD_LT:
                            ScriptCmdLt(line);
                            break;
                        case SCRIPT_CMD_MUSIC:
                            ScriptCmdMusic(line);
                            break;
                        case SCRIPT_CMD_SOUND:
                            ScriptCmdSound(line);
                            break;
                        case SCRIPT_CMD_BRA:
                            ScriptCmdBra(line);
                            break;
                        case SCRIPT_CMD_FADE:
                            ScriptCmdFade(line);
                            break;
                        case SCRIPT_CMD_SETEYE:
                            ScriptCmdSetEye(line);
                            break;
                        case SCRIPT_CMD_SETLS:
                            ScriptCmdSetLs(line);
                            break;
                        case SCRIPT_CMD_SETLSC:
                            ScriptCmdSetLsc(line);
                            break;
                    }
                }
                gScriptWork.mLineId++;
            } while (done == FALSE);
        }
    } while (gScriptWork.mSkipToEnd);
}
