#pragma once

#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

// Flags of DrawTextEx and DrawText.
#define TEXT_ALIGN_MASK 0x3
#define TEXT_ALIGN_CENTER 2
// Alignment values (flags & TEXT_ALIGN_MASK): the line ends at x (RIGHT) or is centred on x (CENTER); 0 starts it at x.
#define TEXT_ALIGN_RIGHT 1
#define TEXT_HILITE 0x8
#define TEXT_NO_DRAW 0x10
#define TEXT_RETURN_HEIGHT 0x20
#define TEXT_NO_WIDTH 0x40
#define TEXT_SINGLE_LINE 0x80
#define TEXT_ROTATE 0x100
#define TEXT_ALT_DRAW 0x200
// Measures and draws only the characters before gSystemState.mTextCharLimit (spaces not counted); the character at that
// position is not drawn.
#define TEXT_LIMIT 0x400
#define TEXT_BOUNDS 0x800
#define TEXT_LINE_WINDOW 0x1000
#define TEXT_VERTICAL 0x2000
#define TEXT_ESCAPES 0x4000
#define TEXT_NO_BREAK_PUNCT 0x8000
#define TEXT_VERTICAL_FLIP 0x10000

// A font maps character codes to glyph ids through a list of ranges that ends with a range whose last code is 0.
// Types of a value of an indexed file (GetFileValueType): strings counted in encoded characters or in bytes, 16 and
// 32-bit numbers.
#define FILE_VALUE_ENCODED_STRING 1
#define FILE_VALUE_NUMBER16 2
#define FILE_VALUE_NUMBER32 3
#define FILE_VALUE_BYTE_STRING 4
// Character codes ReadTextChar returns that DrawTextEx treats as blanks.
#define TEXT_CHAR_SPACE 0x20
#define TEXT_CHAR_NO_BREAK_SPACE 0xa0
// Flags of CopyFileString and CountFileStringChars: decode the $ escapes; do not count spaces; copy through
// CopyFileString first.
#define TEXT_FILE_ESCAPES 1
#define TEXT_COUNT_NO_SPACES 1
#define TEXT_COUNT_ESCAPES 2
typedef struct FontRange {
    u16 mFirst;
    u16 mLast;
    u16 mGlyph;
} FontRange;

// A font record read by the text routines: one range of character codes and the list terminator, a range whose first
// and last code are 0.
typedef struct Font {
    FontRange mRange;
    u16 mEndFirst;
    u16 mEndLast;
} Font; /* a */

u16 ReadTextChar(const u8 **text);
void WriteTextChar(u8 **out, u32 code);
u32 NormalizeSpace(u32 code);
void DrawText(int x, int y, const Font *font, const char *text, int align, int width, int height, int layer);
int DrawTextEx(int x, int y, const FontRange *const *fonts, u8 fontIndex, const u8 *text, u16 angle, u32 flags,
               u32 width, int height, int layer);
const u8 *GetFileValueEntry(u16 id, int index);
const u8 *GetFileValueData(u32 id, const u8 *entry);
int GetFileValueType(u16 id, int index);
const u8 *GetFileString(u16 id, int index);
int GetFileValue(u16 id, int index);
void CopyFileString(int id, int index, u8 *dst, int flags, ...);
int CountFileStringChars(u16 id, int index, int flags);
void ShutDownLinkFormatNop(const char *fmt, ...);

#ifdef __cplusplus
}
#endif
