#pragma once

#include "types.h"
#include <Main/System/system_init.h>

#ifdef __cplusplus
extern "C" {
#endif

// Header of one texture block (GetTexInfo fills it).
typedef struct TexInfo {
    // The offset of the block's data in the block file: 128-byte units plus mDataOffsetBytes when mBlockFileKind is 2,
    // else in 32-byte units.
    u32 mDataOffset;
    u32 *mUnk_04;
    s16 mX;
    s16 mY;
    s16 mWidth;
    s16 mHeight;
    // The block's record count; nothing reads it in this build.
    u8 mRecordCount;
    u8 mSizeCode;
    s8 mFormat;
    u8 mDataOffsetBytes;
    u8 mPaletteListIndex;
    u8 mPaletteCount;
    u8 mUnk_16[2];
} TexInfo;

// Bits above the low 16 (the block number) of a sprite id given to DrawSprite and DrawSpriteEx.
#define SPRITE_ID_FLIP_X 0x10000
#define SPRITE_ID_FLIP_Y 0x20000
#define SPRITE_ID_FLIP_MASK 0x30000
#define SPRITE_ID_SEMI_TRANSPARENT 0x40000
#define SPRITE_ID_DOUBLE_SIZE 0x80000
#define SPRITE_ID_TO_BG 0x100000
#define SPRITE_ID_KEEP_TILE 0x200000
#define SPRITE_ID_ATTR2_BIT11 0x400000
#define SPRITE_ID_POLYGONS 0x800000
// Width and height in pixels of each texture size code (index = size code, [0] = width, [1] = height).
extern const u16 gSizeCodeBlockCounts[16];
extern const u8 gSizeCodeDimensions[16][2];

// One texture record of a block: a packed word (two signed 9-bit values, a 3-bit and a 4-bit code, a 7-bit value)
// and a second word whose low 24 bits are an offset and whose high byte holds two 4-bit values.
typedef struct TexRec {
    s32 mX : 9;
    s32 mY : 9;
    u32 mFormat : 3;
    u32 mSizeCode : 4;
    u32 mDataOffsetBytes : 7;
    u32 mSecondWord;
} TexRec;

void UpdateSystemBeforeGoSleepModeNop(void);
void UpdateSystemAfterGoSleepModeNop(void);
void UpdateSystemAfterTrackerNop(void);
int InitSystemExReturnZero(void);
void InitSystemExNop(int unused);
void UpdateSystemBeforeTransfersNop(void);
void UpdateSystemAfterGoSleepModeFlagNop(void);
void UpdateSystemBeforeCloseStreamNop(void);
u16 GetPaletteFile(void);
u16 GetBlockFile(void);
u8 GetUnitShift(int layer);
int GetSpriteTile(void);
s8 GetSpritePalette(void);
u32 *GetBlockHeader(u32 index);
u16 GetBlockCount(void);
u32 GetOamFillCount(int layer);
void ResetOam(int layer);
void GetTexInfo(u32 index, TexInfo *out, u32 sub);
u16 FreeLayerBlock(u32 index, int layer);
void RemoveLayerKey(int layer, u32 key);
u16 RemoveLeastRecentLayerCacheEntry(u32 index, int layer);
u32 GetSizeCodeBytes(u32 index, int mode);
u16 FindOrLoadLayerBlock(u32 code, u32 key, u32 sub, u32 mode, u32 count, int layer);
void ResetTextureLayer(int layer);
void SetupTextureLayer(int tableFile, int blockFile, int paletteFile, u32 mode, int layer);
void ReleaseTextureLayers(void);
void ReleaseTextureLayersEx(int freeBlockTable);
void ArrangeTilesInRows(void *dst, const void *src, u32 tilesWide, u32 tilesHigh, BOOL mode);
void ExpandRowsToColors(Transfer *entry, const void *src, u32 tilesWide);
void MoveChainEntryToListEnd(u32 index, TextureLayer *textureLayer);
u32 FindChainEntry(u32 key, u32 slot, TextureLayer *textureLayer);
u32 LoadChainEntry(u32 index, u32 key, u32 slot, TextureLayer *textureLayer);
s32 FindOrLoadChainPalettes(u16 *keys, int unused, u32 keyCount, int layer);
s32 FindOrLoadLayerPalettes(u16 *ids, int format, u32 count, int layer);
void GetSpriteRecordInfo(u32 obj, u32 rec, s8 *out);
u8 GetMatCount(int layer);
u32 FindOrAddMat(int angle, int sx, int sy, u32 flags);
void DrawSprite(int id, int x, int y, int drawOrder, int layer);
void DrawSpriteEx(u32 id, int x, int y, int drawOrder, int angle, int sx, int sy, int layer);
BOOL GetSpritePoint(u16 spriteId, int index, s32 *out);
BOOL GetSpriteRect(int obj, int type, s32 *rect);
void WriteOam(int layer);

#ifdef __cplusplus
}
#endif
