#include <Main/clib.h>
#include <Main/System/system_init.h>
#include <Main/System/bg_image.h>
#include <Main/Graphics/vram_cache.h>
#include <Main/Graphics/model.h>
#include <nitro/fx.h>
#include <nitro/gx.h>
#include <nitro/mi.h>
#include <nitro/os.h>
#include <Main/System/engine_asm.h>
#include <Main/System/screen_fade.h>
#include <Main/Graphics/texture_blocks.h>
#include <Main/System/file_loader.h>
#include <Main/Link/wireless_helper.h>
#include <Main/Link/link_indicator.h>
#include <registers.h>

// Block counts by texture size code, used by GetSizeCodeBytes.
const u16 gSizeCodeBlockCounts[16] = {
    1, 4, 0x10, 0x40, 2, 4, 8, 0x20, 2, 4, 8, 0x20, 0x40, 0x80, 0x80, 0x100,
};

const u8 gSizeCodeDimensions[16][2] = {
    {8, 8},  {16, 16}, {32, 32}, {64, 64}, {16, 8},   {32, 8},   {32, 16},  {64, 32},
    {8, 16}, {8, 32},  {16, 32}, {32, 64}, {128, 32}, {64, 128}, {128, 64}, {128, 128},
};

#pragma thumb off

void UpdateSystemBeforeGoSleepModeNop(void) {}

void UpdateSystemAfterGoSleepModeNop(void) {}

void UpdateSystemAfterTrackerNop(void) {}

// Always returns 0 in this build, so InitSystemEx never takes its == 1 branches.
int InitSystemExReturnZero(void) {
    return 0;
}

void InitSystemExNop(int unused) {}

void UpdateSystemBeforeTransfersNop(void) {}

// Called after the sleep only when gSystemState.mUnk_470 & 4 was set; nothing sets that member in this build.
void UpdateSystemAfterGoSleepModeFlagNop(void) {}

void UpdateSystemBeforeCloseStreamNop(void) {}

u16 GetPaletteFile(void) {
    return gTextureBlocks.mPaletteFile;
}

u16 GetBlockFile(void) {
    return gTextureBlocks.mBlockFile;
}

// The unit shift (mUnitShift) of layer 1's tables; any other layer selects mLayers[1].
u8 GetUnitShift(int layer) {
    return gTextureBlocks.mLayers[layer != 1].mUnitShift;
}

// The tile kept by the last DrawSprite call with id bit 21 (0x200000) set. -1 after any other call that gets past
// the id check; a call that returns there leaves it as it was.
int GetSpriteTile(void) {
    return gTextureBlocks.mSpriteTile;
}

// The palette kept by the same call as GetSpriteTile's tile; -1 otherwise.
s8 GetSpritePalette(void) {
    return gTextureBlocks.mSpritePalette;
}

// Header of block `index` in the packed file's block table: the table holds each block's offset from its start.
u32 *GetBlockHeader(u32 index) {
    u8 *table = (u8 *) gTextureBlocks.mBlockTable;
    return (u32 *) (table + *(u32 *) (table + ((u16) index << 2) + 0x10));
}

u16 GetBlockCount(void) {
    return gTextureBlocks.mBlockCount;
}

// Number of OAM entries to fill with 0x200 for a layer: 128, or fewer on the screen GetIndicatorLayer reports when the
// flag byte or bit 9 of the system flags is set.
u32 GetOamFillCount(int layer) {
    if (layer == GetIndicatorLayer()) {
        if (gSystemState.mCommFileWork.mIndicatorTimer[0] != 0) {
            return 0x7e;
        }
        if (gSystemState.mFlags & 0x200) {
            return 0x7f;
        }
    }
    return 0x80;
}

// Hides every sprite of a layer (OAM filled with 0x200) and empties the layer's queue of OAM entries (mOamCount).
void ResetOam(int layer) {
    int sub = layer & 1;
    u32 oam = sub ? 0x7000000 : 0x7000400;

    MIi_CpuClear32(0x200, (void *) oam, GetOamFillCount(layer) * 8);
    gTextureBlocks.mLayers[sub == 0].mOamCount = 0;
}

// Fills `out` from texture `sub` of block `index`; an empty block gives a zeroed record with mFormat = -1.
// The block header word holds four offsets/counts; the records follow the header's tables.
void GetTexInfo(u32 index, TexInfo *out, u32 sub) {
    u32 *hdr = GetBlockHeader(index);
    u32 word = hdr[0];
    u32 pointCount = word & 0xff;
    u32 rectCount = (word >> 8) & 0xff;
    int paletteListCount = (word >> 16) & 0xff;
    u32 count = (word >> 24) & 0xff;
    TexRec *records;

    if (count == 0) {
        memset(out, 0, sizeof(TexInfo));
        out->mFormat = -1;
        return;
    }
    if (!(sub < count)) {
        OS_Terminate();
    }
    records = (TexRec *) (hdr + (pointCount + 1 + rectCount * 2 + paletteListCount / 2));
    out->mUnk_04 = (u32 *) &records[sub] - paletteListCount / 2;
    out->mRecordCount = count;
    out->mX = records[sub].mX;
    out->mY = records[sub].mY;
    out->mFormat = records[sub].mFormat;
    out->mSizeCode = records[sub].mSizeCode;
    out->mDataOffsetBytes = records[sub].mDataOffsetBytes;
    out->mDataOffset = records[sub].mSecondWord & 0xffffff;
    out->mPaletteListIndex = (records[sub].mSecondWord << 4) >> 28;
    out->mPaletteCount = (records[sub].mSecondWord >> 28) + 1;
    out->mWidth = gSizeCodeDimensions[out->mSizeCode][0];
    out->mHeight = gSizeCodeDimensions[out->mSizeCode][1];
}

// Frees the run of VRAM units that starts at unit `index` of a layer's block heap. Merges it with a free neighbour on
// each side and links it into the free list, which is ordered by size. Returns the merged run's length in units.
u16 FreeLayerBlock(u32 index, int layer) {
    TextureLayer *textureLayer = &gTextureBlocks.mLayers[layer == 2];
    BlockHeapEntry *blocks = textureLayer->mBlocks;
    u32 next;
    u32 prev;
    u32 size;

    blocks[index].mRunLength &= ~POOL_BLOCK_USED;
    next = index + blocks[index].mRunLength;
    if (next < textureLayer->mUnitCount && (blocks[next].mRunLength & POOL_BLOCK_USED) == 0) {
        blocks[index].mRunLength += blocks[next].mRunLength;
        blocks[index + blocks[index].mRunLength].mPrevRunIndex = index;
        blocks[blocks[next].mNext].mPrev = blocks[next].mPrev;
        blocks[blocks[next].mPrev].mNext = blocks[next].mNext;
    }
    prev = blocks[index].mPrevRunIndex;
    if (prev < textureLayer->mUnitCount && (blocks[prev].mRunLength & POOL_BLOCK_USED) == 0) {
        blocks[prev].mRunLength += blocks[index].mRunLength;
        index = prev;
        blocks[index + blocks[index].mRunLength].mPrevRunIndex = index;
        blocks[blocks[prev].mNext].mPrev = blocks[prev].mPrev;
        blocks[blocks[prev].mPrev].mNext = blocks[prev].mNext;
    }
    size = blocks[index].mRunLength;
    if (size < 4) {
        prev = textureLayer->mUnitCount + 1;
        next = blocks[prev].mPrev;
        while (size > blocks[next].mRunLength) {
            prev = next;
            next = blocks[next].mPrev;
        }
        blocks[index].mPrev = next;
        blocks[index].mNext = prev;
        blocks[prev].mPrev = index;
        blocks[next].mNext = index;
    } else {
        u32 neighbor = textureLayer->mUnitCount;
        u32 candidate = blocks[neighbor].mNext;
        while (size < blocks[candidate].mRunLength) {
            neighbor = candidate;
            candidate = blocks[candidate].mNext;
        }
        blocks[index].mNext = candidate;
        blocks[index].mPrev = neighbor;
        blocks[neighbor].mNext = index;
        blocks[candidate].mPrev = index;
    }
    return blocks[index].mRunLength;
}

// Removes `key` from a layer's hash table of cached blocks. The search starts at the key's low 10 bits and steps by
// gHashSteps[next 7 bits]. Each entry passed loses one path; a removed entry (-2) left with no path becomes free
// (-1). The key's own entry becomes free if no path goes through it, removed otherwise.
void RemoveLayerKey(int layer, u32 key) {
    TextureLayer *textureLayer = &gTextureBlocks.mLayers[layer == 2];
    unsigned long idx = key & 0x3ff; // unsigned long, not u32: needed for the register choice
    u32 step = gHashSteps[(key >> 10) & 0x7f];
    TextureSlot *slot;

    for (;;) {
        slot = &textureLayer->mSlots[idx];
        if (key == slot->mKey) {
            if (slot->mPathCount == 0) {
                slot->mKey = HASH_KEY_UNUSED;
            } else {
                slot->mKey = HASH_KEY_REMOVED;
            }
            break;
        }
        if (slot->mPathCount == 0) {
            OS_Terminate();
        }
        textureLayer->mSlots[idx].mPathCount--;
        slot = &textureLayer->mSlots[idx];
        if (slot->mPathCount == 0 && slot->mKey == HASH_KEY_REMOVED) {
            slot->mKey = HASH_KEY_UNUSED;
        }
        idx = (idx + step) & 0x3ff;
    }
}

// Releases the least recently used entry of a layer's cache list, entry `index`, which must be entry 1's mNext (both
// callers pass that). Drops its hash entry, frees its run of units and moves the entry to the head of the free chain,
// after the list's sentinel (entry 1). Returns the length FreeLayerBlock reports.
u16 RemoveLeastRecentLayerCacheEntry(u32 index, int layer) {
    TextureLayer *textureLayer = &gTextureBlocks.mLayers[layer == 2];
    s32 key = textureLayer->mSlots[textureLayer->mNodes[index].mRunLength].mKey;
    u16 size;

    if (key < 0) {
        OS_Terminate();
    }
    textureLayer->mEntryCount--;
    RemoveLayerKey(layer, key);
    size = FreeLayerBlock(textureLayer->mNodes[index].mPrevRunIndex, layer);
    textureLayer->mNodes[1].mNext = textureLayer->mNodes[index].mNext;
    textureLayer->mNodes[textureLayer->mNodes[index].mNext].mPrev = 1;
    textureLayer->mNodes[index].mPrev = textureLayer->mNodes[1].mPrev;
    textureLayer->mNodes[1].mPrev = index;
    return size;
}

// Size in bytes for size code `index`: gSizeCodeBlockCounts entry times 32, doubled for mode 0 and modes 5 to 7.
u32 GetSizeCodeBytes(u32 index, int mode) {
    u32 bytes = gSizeCodeBlockCounts[index] << 5;

    if (mode == 0 || (u32) (mode - 5) <= 2) {
        bytes <<= 1;
    }
    return bytes;
}

// Finds or adds the cache entry of block `key` (with `sub` in mode-2 packed files) in a layer's hash table and returns
// the first VRAM unit of its block.
// A hit moves its hash entry up into the first removed entry the search passed, and its list entry to the most
// recently used end of the list. Its data is reloaded from the preloaded file block when that block is the one asked
// for. In mode 0 its sixteen 4-bit palette slots are compared with the current ones, and its tiles are remapped when
// they differ.
// A miss takes the first never-used entry on the search path (or the first removed one once the search comes round to
// it), a list entry, and a run of VRAM units from the block heap; it drops the oldest list entries until a large
// enough run is free. Then it queues the block's transfer from the packed file.
u16 FindOrLoadLayerBlock(u32 code, u32 key, u32 sub, u32 mode, u32 count, int layer) {
    unsigned long entry; // unsigned long, not u32: needed for the stack slot order
    s32 stored;
    u32 nibble;
    TextureLayer *textureLayer = &gTextureBlocks.mLayers[layer == 2];
    u32 step;
    u32 blockUnitCount;
    int home;
    BlockHeapEntry *heap;
    u32 blk;
    u32 pos;
    TextureSlot *hashSlot;
    BlockHeapEntry *node;
    u32 i;
    u8 *positions;
    u32 split;
    u32 steps = 0;
    u32 before;
    u32 next;
    u32 *packed;
    int loaded = FALSE;
    s32 freePos = -1;
    u32 k;

    if (gTextureBlocks.mPreloadValid != 0 && gTextureBlocks.mPreloadUnused == TRUE) {
        if (gTextureBlocks.mPreloadOffset == ((key << 2) | (sub << 25))) {
            gTextureBlocks.mPreloadUnused = FALSE;
            loaded = TRUE;
        }
    }
    if (gTextureBlocks.mBlockFileKind == BLOCK_FILE_EZ10) {
        key = sub | (key << 7);
    } else {
        key <<= 5;
    }
    step = gHashSteps[(key >> 10) & 0x7f];
    home = key & 0x3ff;
    pos = home;
    for (;;) {
        stored = textureLayer->mSlots[pos].mKey;
        steps++;
        if (stored == key) {
            if (freePos != -1) {
// blockUnitCount is reused here: a hash slot index walked back along the search path.
                blockUnitCount = pos;
                while (blockUnitCount != freePos) {
                    blockUnitCount = (blockUnitCount - step) & 0x3ff;
                    textureLayer->mSlots[blockUnitCount].mPathCount--;
                    hashSlot = &textureLayer->mSlots[blockUnitCount];
                    if (hashSlot->mPathCount == 0 && hashSlot->mKey == HASH_KEY_REMOVED) {
                        hashSlot->mKey = HASH_KEY_UNUSED;
                    }
                }
                textureLayer->mSlots[freePos].mPalettePositions[0] = textureLayer->mSlots[pos].mPalettePositions[0];
                textureLayer->mSlots[freePos].mPalettePositions[1] = textureLayer->mSlots[pos].mPalettePositions[1];
                textureLayer->mSlots[freePos].mKey = textureLayer->mSlots[pos].mKey;
                textureLayer->mSlots[freePos].mNodeIndex = textureLayer->mSlots[pos].mNodeIndex;
                hashSlot = &textureLayer->mSlots[pos];
                hashSlot->mKey = hashSlot->mPathCount == 0 ? HASH_KEY_UNUSED : HASH_KEY_REMOVED;
                pos = freePos;
            }
            entry = textureLayer->mSlots[pos].mNodeIndex;
            textureLayer->mNodes[entry].mRunLength = pos;
            MoveIndexNodeToEnd((IndexNode *) textureLayer->mNodes, entry);
            if (loaded == TRUE) {
                u32 addr = (layer == 1 ? 0x6400000 : 0x6600000) +
                           ((textureLayer->mNodes[entry].mPrevRunIndex * (1 << textureLayer->mUnitShift)) << 5);

                MIi_CpuCopy32(gTextureBlocks.mPreloadData, (void *) addr, GetSizeCodeBytes(code, mode));
                textureLayer->mSlots[pos].mPalettePositions[0] = 0x76543210;
                textureLayer->mSlots[pos].mPalettePositions[1] = 0xfedcba98;
            }
            if (mode > 1) {
                OS_Terminate();
            }
            if (mode == 0) {
                u8 *cur;
                u32 *words;

                cur = &textureLayer->mPalettePositions[textureLayer->mPalettePositionCount - count];
                words = textureLayer->mSlots[pos].mPalettePositions;
                for (i = 0; i < count; i++) {
                    nibble = (words[(i * 4) >> 5] >> ((i * 4) & 0x1f)) & 0xf;
                    if (nibble != *cur++) {
                        u8 buf[16];
                        u32 addr = (layer == 1 ? 0x6400000 : 0x6600000) +
                                   ((textureLayer->mNodes[entry].mPrevRunIndex * (1 << textureLayer->mUnitShift)) << 5);
                        int size = GetSizeCodeBytes(code, mode);

                        cur = &textureLayer->mPalettePositions[textureLayer->mPalettePositionCount - count];
                        for (i = 0; i < count; i++) {
                            u32 wordIndex = (i * 4) >> 5;
                            u32 bitShift = (i * 4) & 0x1f;

                            buf[(words[wordIndex] >> bitShift) & 0xf] = *cur;
                            words[wordIndex] = (words[wordIndex] & ~(0xf << bitShift)) | (*cur++ << bitShift);
                        }
                        RemapPaletteRows((u16 *) addr, buf, size / 2);
                        break;
                    }
                }
            }
            return textureLayer->mNodes[entry].mPrevRunIndex;
        }
        if (stored == HASH_KEY_REMOVED && freePos == -1) {
            freePos = pos;
        } else if (stored == HASH_KEY_UNUSED || freePos == pos) {
            textureLayer->mEntryCount++;
            entry = textureLayer->mNodes[1].mPrev;
            textureLayer->mNodes[1].mPrev = textureLayer->mNodes[entry].mPrev;
            textureLayer->mNodes[entry].mPrev = textureLayer->mNodes[0].mPrev;
            textureLayer->mNodes[entry].mNext = 0;
            textureLayer->mNodes[0].mPrev = entry;
            textureLayer->mNodes[textureLayer->mNodes[entry].mPrev].mNext = entry;
            textureLayer->mSlots[pos].mKey = key;
            textureLayer->mSlots[pos].mNodeIndex = entry;
            textureLayer->mNodes[entry].mRunLength = pos;
// blockUnitCount is reused here: a hash slot index walked back along the search path.
            blockUnitCount = pos;
            while (blockUnitCount != home) {
                blockUnitCount = (blockUnitCount - step) & 0x3ff;
                textureLayer->mSlots[blockUnitCount].mPathCount++;
            }
            if (steps > 20) {
                textureLayer->mLongSearch = TRUE;
            }
            if (mode > 1) {
                OS_Terminate();
            }
            if (mode == 0) {
                positions = &textureLayer->mPalettePositions[textureLayer->mPalettePositionCount - count];
                packed = textureLayer->mSlots[pos].mPalettePositions;
                for (k = 0; k < count; k++) {
                    u32 mapIndex = (k * 4) >> 5;
                    u32 mapShift = (k * 4) & 0x1f;

                    packed[mapIndex] = (packed[mapIndex] & ~(0xf << mapShift)) | (*positions++ << mapShift);
                }
            }
            break;
        }
        pos = (pos + step) & 0x3ff;
    }

    blockUnitCount = gSizeCodeBlockCounts[code] << (mode == 0);
    blockUnitCount = ((blockUnitCount - 1) >> textureLayer->mUnitShift) + 1;
    heap = textureLayer->mBlocks;
    for (;;) {
        blk = -1;
        next = heap[textureLayer->mUnitCount].mNext;
        while (blockUnitCount <= heap[next].mRunLength) {
            blk = next;
            next = heap[next].mNext;
        }
        if (textureLayer->mEntryCount > 0x2fe) {
            RemoveLeastRecentLayerCacheEntry(textureLayer->mNodes[1].mNext, layer);
        }
        if (blk != -1) {
            break;
        }
        i = 1;
        do {
            i = textureLayer->mNodes[i].mNext;
        } while (RemoveLeastRecentLayerCacheEntry(i, layer) < blockUnitCount);
    }
    {
        u32 rest = heap[blk].mRunLength;

        heap[blk].mRunLength = blockUnitCount + POOL_BLOCK_USED;
        rest -= blockUnitCount;
        if (mode == 0) {
            textureLayer->mTransferRunStarts[textureLayer->mTransferRunCount] =
                textureLayer->mPalettePositionCount - count;
            QueueTransferEx(gTextureBlocks.mBlockFile, key,
                            (layer == 1 ? 0x6400000 : 0x6600000) + ((blk * (1 << textureLayer->mUnitShift)) << 5),
                            (blockUnitCount * (1 << textureLayer->mUnitShift)) << 5, 0, 0,
                            (textureLayer->mTransferRunCount++ << 1) | (layer == 2));
        } else {
            QueueTransfer(gTextureBlocks.mBlockFile, key,
                          (layer == 1 ? 0x6400000 : 0x6600000) + ((blk * (1 << textureLayer->mUnitShift)) << 5),
                          (blockUnitCount * (1 << textureLayer->mUnitShift)) << 5);
        }
        textureLayer->mNodes[entry].mPrevRunIndex = blk;
        node = &heap[blk];
        before = node->mPrev;
        heap[node->mNext].mPrev = before;
        heap[node->mPrev].mNext = node->mNext;
        if (rest != 0) {
            split = blk + blockUnitCount;
            heap[split].mRunLength = rest;
            heap[split].mPrevRunIndex = blk;
            heap[split + rest].mPrevRunIndex = split;
            while (rest < heap[next].mRunLength) {
                before = next;
                next = heap[next].mNext;
            }
            heap[split].mNext = next;
            heap[split].mPrev = before;
            heap[before].mNext = split;
            heap[next].mPrev = split;
        }
        return blk;
    }
}

// Resets a layer's tables. Hides its sprites, then resets the cache list (entries 0 and 1 are the ends, the rest are
// chained as free), the hash table (all keys unused), the block heap (reallocated: one free run of mUnitCount units
// between two sentinels), the palette slot and position lists, and the chain table's links if the layer has one
// (mHasChainTable == 1). Also clears the long-search flag and gSystemState.mCommFileWork.mIndicatorTimer[0].
void ResetTextureLayer(int layer) {
    TextureLayer *textureLayer = &gTextureBlocks.mLayers[layer == 2];
    int i;
    BlockHeapEntry *blocks;
    u32 unitCount;

    ResetOam(layer);
    textureLayer->mNodes[0].mRunLength = 0x55aa;
    textureLayer->mNodes[0].mPrevRunIndex = 0x55aa;
    textureLayer->mNodes[1].mRunLength = 0x55aa;
    textureLayer->mNodes[1].mPrevRunIndex = 0x55aa;
    textureLayer->mNodes[0].mPrev = 1;
    textureLayer->mNodes[1].mNext = 0;
    textureLayer->mNodes[1].mPrev = 2;
    textureLayer->mEntryCount = 0;
    for (i = textureLayer->mNodes[1].mPrev; i < 0x302; i++) {
        textureLayer->mNodes[i].mPrev = i + 1;
        textureLayer->mNodes[i].mRunLength = 0xffff;
    }
    for (i = 0; i < 0x400; i++) {
        textureLayer->mSlots[i].mKey = HASH_KEY_UNUSED;
        textureLayer->mSlots[i].mPathCount = 0;
    }
    if (gSystemState.mFlags & layer) {
        Free(&textureLayer->mBlocks);
    }
    textureLayer->mBlocks = Alloc((textureLayer->mUnitCount + 2) << 3);
    unitCount = textureLayer->mUnitCount;
    blocks = textureLayer->mBlocks;
    blocks[0].mRunLength = unitCount;
    textureLayer->mBlocks[0].mPrevRunIndex = 0xffff;
    textureLayer->mBlocks[0].mPrev = textureLayer->mUnitCount;
    textureLayer->mBlocks[0].mNext = textureLayer->mUnitCount + 1;
    textureLayer->mBlocks[textureLayer->mUnitCount].mRunLength = 0xffff;
    textureLayer->mBlocks[textureLayer->mUnitCount].mNext = 0;
    textureLayer->mBlocks[textureLayer->mUnitCount].mPrev = 0xffff;
    textureLayer->mBlocks[textureLayer->mUnitCount + 1].mRunLength = 0;
    textureLayer->mBlocks[textureLayer->mUnitCount + 1].mNext = 0xffff;
    textureLayer->mBlocks[textureLayer->mUnitCount + 1].mPrev = 0;
    for (i = 0; i < 0x10; i++) {
        textureLayer->mPaletteSlots[i].mKey = PALETTE_LIST_UNUSED;
        textureLayer->mPaletteSlots[i].mPaletteIndex = i;
    }
    textureLayer->mTransferRunCount = 1;
    textureLayer->mPalettePositionCount = 1;
    gSystemState.mCommFileWork.mIndicatorTimer[0] = 0;
    textureLayer->mLongSearch = FALSE;
    if (textureLayer->mHasChainTable == TRUE) {
        for (i = 0; i < 0x100; i++) {
            textureLayer->mChainTable[i].mKey = CHAIN_KEY_FREE;
            textureLayer->mChainTable[i].mPalettePosition = i;
            textureLayer->mChainTable[i].mChainPrev = CHAIN_NONE;
            textureLayer->mChainTable[i].mChainNext = CHAIN_NONE;
            textureLayer->mChainTable[i].mPrev = i - 1;
            textureLayer->mChainTable[i].mNext = i + 1;
        }
        for (i = 0; i < 0x10; i++) {
            textureLayer->mChainFreeCounts[i] = 0x10;
        }
        textureLayer->mChainFreeCounts[15] = 0xf;
    }
}

// Sets up `layer` (1 = main engine, 2 = sub engine) in `mode` (low 6 bits; bit 7 selects the chain tables).
// Programs the engine's display control register and VRAM banks, and allocates the layer's tables unless the layer is
// already set up. Unless `blockFile`/`paletteFile` are already loaded, reads the header of `blockFile` and loads the
// block table from `tableFile`; "PACK" files keep their offsets in memory, "EZ10" files are read on demand. Then
// resets the layer.
void SetupTextureLayer(int tableFile, int blockFile, int paletteFile, u32 mode, int layer) {
    u32 sub = mode >> 7;
    TextureLayer *textureLayer = &gTextureBlocks.mLayers[layer == 2];
    u32 mask = layer == 1 ? 1 : 2;
    vu32 *reg = layer == 1 ? &reg_GX_DISPCNT : &reg_GXS_DB_DISPCNT;
    int size;
    u32 regValue;
    u32 hdr[2];

    mode &= 0x3f;
    if (!(layer == 1 || mode == 0 || mode == 2)) {
        OS_Terminate();
    }
    if (!(layer == 2 || mode <= 3)) {
        OS_Terminate();
    }
    if (!(layer == 1 || layer == 2)) {
        OS_Terminate();
    }
    gSystemState.mFlags &= ~0xc0000;
    textureLayer->mUnitCount = (layer == 2 && mode == 0) ? 0x200 : 0x400;
    if (layer & 1) {
        regValue = reg_GX_DISPCNT;
        regValue = (regValue & 0x7f1fefcf) | (0x1030 | (sub << 31));
        reg_GX_DISPCNT = regValue;
        textureLayer->mHasChainTable = sub;
    }
    if (layer & 2) {
        regValue = reg_GXS_DB_DISPCNT;
        regValue = (regValue & 0x7f3fefef) | (0x1010 | (sub << 31));
        reg_GXS_DB_DISPCNT = regValue;
        textureLayer->mHasChainTable = sub;
    }
    if (!(gSystemState.mFlags & mask)) {
        textureLayer->mUnitShift = mode;
        size = 0x20 << mode;
        regValue = *reg;
        regValue = (regValue & ~0x300000) | (mode << 20);
        *reg = regValue;
        if (sub == 1) {
            ReallocVramBanks(layer == 1 ? VRAM_USE_PLTT_LAYER1 : VRAM_USE_PLTT_LAYER2, 0x10, -1);
        }
        if (textureLayer->mUnitCount < 0x400) {
            size >>= 1;
        }
        ReallocVramBanks(layer == 1 ? VRAM_USE_BLOCKS_LAYER1 : VRAM_USE_BLOCKS_LAYER2, size, -1);
        Free(textureLayer);
        Free(&textureLayer->mSortKeys);
        Free(&textureLayer->mMats);
        Free(&textureLayer->mSlots);
        Free(&textureLayer->mNodes);
        textureLayer->mOam = Alloc(0x400);
        textureLayer->mSortKeys = Alloc(0x80);
        textureLayer->mOamCount = 0;
        textureLayer->mMats = Alloc(0x100);
        textureLayer->mMatCount = 0;
        textureLayer->mSlots = Alloc(0x4000);
        textureLayer->mNodes = Alloc(0x1810);
    }
    if (!(gTextureBlocks.mBlockFile == blockFile && gTextureBlocks.mPaletteFile == paletteFile &&
          gTextureBlocks.mBlockTable != NULL)) {
        if (!(gTextureBlocks.mBlockFile == blockFile && gTextureBlocks.mPaletteFile == paletteFile)) {
            gTextureBlocks.mPaletteCount = GetStoredFileSize(paletteFile) >> 5;
            if (gTextureBlocks.mPreloadValid != 0) {
                Free(&gTextureBlocks.mPreloadData);
                gTextureBlocks.mPreloadValid = FALSE;
            }
            gTextureBlocks.mUnk_016 = 0;
            gTextureBlocks.mPreloadPaletteKey = gTextureBlocks.mPaletteCount;
        }
        ReadFileBytes(blockFile, hdr, 8, 0);
        if (hdr[0] == 0x4b434150) {
            gTextureBlocks.mBlockFileKind = BLOCK_FILE_PACK;
            gTextureBlocks.mPackOffsets = Alloc(hdr[1] - 4);
            ReadFileBytes(blockFile, gTextureBlocks.mPackOffsets, hdr[1] - 4, 4);
        } else if (hdr[0] == 0x30315a45) {
            gTextureBlocks.mBlockFileKind = BLOCK_FILE_EZ10;
            gTextureBlocks.mPackOffsets = NULL;
        } else {
            gTextureBlocks.mBlockFileKind = BLOCK_FILE_OTHER;
            gTextureBlocks.mPackOffsets = NULL;
        }
        Free(&gTextureBlocks.mBlockTable);
        gTextureBlocks.mBlockTable = (u32 *) LoadFile(tableFile);
        gTextureBlocks.mPaletteFile = paletteFile;
        gTextureBlocks.mBlockFile = blockFile;
        gTextureBlocks.mBlockCount = (gTextureBlocks.mBlockTable[4] - 0x10) >> 2;
    }
    Free(&textureLayer->mChainHeads);
    Free(&textureLayer->mChainTable);
    if (sub == 1) {
        textureLayer->mChainTable = Alloc(0x800);
        textureLayer->mChainHeads = Alloc(gTextureBlocks.mPaletteCount + 0x200);
        memset(textureLayer->mChainHeads, CHAIN_NONE, gTextureBlocks.mPaletteCount + 0x200);
    }
    gSystemState.mFlags |= mask;
    ResetTextureLayer(layer);
}

// Frees the tables of all set-up layers, leaving the loaded file's table.
void ReleaseTextureLayers(void) {
    ReleaseTextureLayersEx(FALSE);
}

// Frees the tables of the layers in use, their VRAM banks and the PACK offsets (but not mChainHeads); with
// freeBlockTable == 1 also frees the loaded file's table.
void ReleaseTextureLayersEx(int freeBlockTable) {
    u32 i;

    if (!(gSystemState.mFlags & 3)) {
        return;
    }
    for (i = 0; i < 2; i++) {
        if (gSystemState.mFlags & (i == 0 ? 1 : 2)) {
            Free(&gTextureBlocks.mPackOffsets);
            Free(&gTextureBlocks.mLayers[i].mOam);
            Free(&gTextureBlocks.mLayers[i].mSortKeys);
            Free(&gTextureBlocks.mLayers[i].mSlots);
            Free(&gTextureBlocks.mLayers[i].mNodes);
            Free(&gTextureBlocks.mLayers[i].mBlocks);
            Free(&gTextureBlocks.mLayers[i].mMats);
            Free(&gTextureBlocks.mLayers[i].mChainTable);
            FreeVramBanks(i == 0 ? VRAM_USE_BLOCKS_LAYER1 : VRAM_USE_BLOCKS_LAYER2);
        }
    }
    if (freeBlockTable == TRUE) {
        Free(&gTextureBlocks.mBlockTable);
    }
    gSystemState.mFlags &= ~3;
}

// Rearranges `tilesWide` x `tilesHigh` tiles from sequential order into rows of a bitmap `tilesWide` wide.
// For each tile, `mode` 1 copies eight words (4 bits per pixel), any other mode eight word pairs (8 bits per pixel).
// Stops the program when the source and destination are the same.
void ArrangeTilesInRows(void *dst, const void *src, u32 tilesWide, u32 tilesHigh, BOOL mode) {
    u32 *dstWords = dst;
    u32(*dstPairs)[2] = dst;
    const u32 *srcWords = src;
    u32 srcIndex = 0;
    u32 y;
    u32 x;
    u32 k;

    if (dst == src) {
        OS_Terminate();
    }
    for (y = 0; y < tilesHigh; y++) {
        for (x = 0; x < tilesWide; x++) {
            if (mode == 1) {
                u32 *rowPtr = dstWords + (y * tilesWide * 8 + x);
                for (k = 0; k < 8; k++) {
                    *rowPtr = srcWords[srcIndex++];
                    rowPtr += tilesWide;
                }
            } else {
                u32(*rowPtr)[2] = dstPairs + (y * tilesWide * 8 + x);
                for (k = 0; k < 8; k++) {
                    rowPtr[0][0] = srcWords[srcIndex];
                    rowPtr[0][1] = srcWords[srcIndex + 1];
                    srcIndex += 2;
                    rowPtr += tilesWide;
                }
            }
        }
    }
}

// Expands the tiles of `src` (`tilesWide` wide, 4 or 8 bits per pixel by the entry's mPaletteRemap) into colours at
// the entry's destination. Every non-zero pixel is looked up in the palette memory of the destination's layer and
// written with bit 15 set. The destination's rows are GetLayerWidth(layer) halfwords apart. Sets the entry's palette
// byte to 0xff. In the 8-bit branch the zero test uses the low four bits of the pixel, but the palette index is the
// whole byte.
void ExpandRowsToColors(Transfer *entry, const void *src, u32 tilesWide) {
    u32 dst = entry->mDst;
    u32 size = entry->mSize;
    int layer = (dst >> 20) == 0x60 ? 1 : 2;
    int stride = GetLayerWidth(layer);
    const u32 *srcWords = src;
    u32 j;
    int k;

    if (entry->mPaletteRemap == 0) {
        const u16 *pal =
            (const u16 *) ((layer == 1 ? 0x5000200 : 0x5000600) + (entry->mWidthShiftAndPalette >> 4) * 32);
        if (size != 0) {
            do {
                u32 row = dst;
                for (j = 0; j < tilesWide; j++) {
                    u32 word = *srcWords++;
                    for (k = 0; k < 8; k++) {
                        if ((word & 0xf) != 0) {
                            *(u16 *) dst = pal[word & 0xf] + 0x8000;
                        }
                        dst += 2;
                        word >>= 4;
                    }
                }
                dst = row + stride * 2;
                size -= tilesWide * 4;
            } while (size != 0);
        }
    } else {
        const u16 *pal = (const u16 *) (layer == 1 ? 0x5000200 : 0x5000600);
        if (size != 0) {
            do {
                u32 row = dst;
                for (j = 0; j < tilesWide * 2; j++) {
                    const u8 *srcBytes = (const u8 *) srcWords++;
                    for (k = 0; k < 4; k++) {
                        u32 pixel = *srcBytes++;
                        if ((pixel & 0xf) != 0) {
                            *(u16 *) dst = pal[pixel] + 0x8000;
                        }
                        dst += 2;
                    }
                }
                dst = row + stride * 2;
                size -= tilesWide * 8;
            } while (size != 0);
        }
    }
    entry->mWidthShiftAndPalette = 0xff;
}

// Moves entry `index` of a layer's chain table to the end of the list threaded through mPrev and mNext; entry 255 is
// the list's anchor.
void MoveChainEntryToListEnd(u32 index, TextureLayer *textureLayer) {
    textureLayer->mChainTable[textureLayer->mChainTable[index].mPrev].mNext = textureLayer->mChainTable[index].mNext;
    textureLayer->mChainTable[textureLayer->mChainTable[index].mNext].mPrev = textureLayer->mChainTable[index].mPrev;
    textureLayer->mChainTable[index].mPrev = textureLayer->mChainTable[CHAIN_ANCHOR].mPrev;
    textureLayer->mChainTable[index].mNext = CHAIN_ANCHOR;
    textureLayer->mChainTable[CHAIN_ANCHOR].mPrev = index;
    textureLayer->mChainTable[textureLayer->mChainTable[index].mPrev].mNext = index;
}

// Looks for the entry of block `key` whose slot (high nibble of byte 6) is `slot`: the chain starts at
// textureLayer->mChainHeads[key] and continues through each entry's mChainNext. Returns 0xff when there is none.
u32 FindChainEntry(u32 key, u32 slot, TextureLayer *textureLayer) {
    u32 entry = textureLayer->mChainHeads[key];

    if (entry == CHAIN_NONE) {
        return CHAIN_NONE;
    }
    do {
        if (slot == textureLayer->mChainTable[entry].mPalettePosition >> 4) {
            return entry;
        }
        entry = textureLayer->mChainTable[entry].mChainNext;
    } while (entry != CHAIN_NONE);
    return CHAIN_NONE;
}

// Takes the oldest entry of slot `slot` from the list and loads block `key` into the 32 bytes that entry names: from
// the file when `key` is below the file's block count, else from the preloaded block at
// gTextureBlocks.mPreloadPaletteData + index * 32. Chains the entry at the end of key `key`'s chain and returns its
// number.
u32 LoadChainEntry(u32 index, u32 key, u32 slot, TextureLayer *textureLayer) {
    u32 entry = textureLayer->mChainTable[CHAIN_ANCHOR].mNext;
    u32 sel;
    PaletteChainEntry *chainTable;
    u32 prev;
    u32 next;

    while (slot != textureLayer->mChainTable[entry].mPalettePosition >> 4) {
        entry = textureLayer->mChainTable[entry].mNext;
    }
    textureLayer->mChainFreeCounts[slot]--;
    MoveChainEntryToListEnd(entry, textureLayer);
    sel = (&gTextureBlocks.mLayers[1] == textureLayer) ? 9 : 5;
    if (key < gTextureBlocks.mPaletteCount) {
        QueueTransfer(gTextureBlocks.mPaletteFile, key << 5,
                      (textureLayer->mChainTable[entry].mPalettePosition << 5) + (sel << 28), 0x20);
    } else {
        QueueTransfer(0, (u32) (gTextureBlocks.mPreloadPaletteData + (index << 5)),
                      (textureLayer->mChainTable[entry].mPalettePosition << 5) + (sel << 28), 0x20);
    }
    prev = textureLayer->mChainHeads[key];
    if (prev == CHAIN_NONE) {
        textureLayer->mChainHeads[key] = entry;
        textureLayer->mChainTable[entry].mKey = key;
        textureLayer->mChainTable[entry].mChainPrev = CHAIN_NONE;
        textureLayer->mChainTable[entry].mChainNext = CHAIN_NONE;
    } else {
        chainTable = textureLayer->mChainTable;
        next = chainTable[prev].mChainNext;
        while (next != CHAIN_NONE) {
            prev = next;
            next = chainTable[next].mChainNext;
        }
        chainTable[prev].mChainNext = entry;
        textureLayer->mChainTable[entry].mChainPrev = prev;
        textureLayer->mChainTable[entry].mKey = CHAIN_KEY_NOT_HEAD;
    }
    return textureLayer->mChainTable[entry].mPalettePosition;
}

// Makes the `keyCount` consecutive blocks starting at keys[0] (or the `keyCount` keys listed there, when keys[0] is
// below the file's block count) resident in one slot. Uses a slot that already holds all of them if there is one;
// otherwise the slot that needs the fewest loads and has room, evicting the oldest entries until one has. Each key
// is then looked up or loaded, and its entry's low nibble is appended to the layer's index list (mPalettePositions,
// count in mPalettePositionCount). Returns the slot. The second parameter is not read.
s32 FindOrLoadChainPalettes(u16 *keys, int unused, u32 keyCount, int layer) {
    TextureLayer *textureLayer = &gTextureBlocks.mLayers[layer == 2];
    u32 entry;
    u8 count[16];
    int min;
    u16 list[16];
    u32 mask = 0xffff;
    int j;
    u32 idx;
    s32 slot;
    u32 node;
    u32 i;
    u32 avail;
    u32 key;

    if (keys[0] < gTextureBlocks.mPaletteCount) {
        memcpy(list, keys, keyCount * 2);
    } else {
        for (j = 0; j < keyCount; j++) {
            list[j] = keys[0] + j;
        }
    }
    for (i = 0; i < keyCount; i++) {
        key = list[i];
        node = textureLayer->mChainHeads[key];
        avail = 0;
        while (node != CHAIN_NONE) {
            avail |= 1 << (textureLayer->mChainTable[node].mPalettePosition >> 4);
            node = textureLayer->mChainTable[node].mChainNext;
        }
        mask &= avail;
    }
    if (mask != 0) {
        slot = 31 - LeadingZeroCount(mask);
    } else {
        MI_CpuClear32(count, 16);
        for (i = 0; i < keyCount; i++) {
            node = textureLayer->mChainHeads[list[i]];
            while (node != CHAIN_NONE) {
                count[textureLayer->mChainTable[node].mPalettePosition >> 4]++;
                node = textureLayer->mChainTable[node].mChainNext;
            }
        }
        for (;;) {
            slot = -1;
            min = 32;
            for (j = 0; j < 16; j++) {
                int need = keyCount - count[j];
                if (need <= textureLayer->mChainFreeCounts[j]) {
                    if (need < min) {
                        min = need;
                        slot = j;
                    }
                }
            }
            if (slot != -1) {
                break;
            }
            node = textureLayer->mChainTable[CHAIN_ANCHOR].mNext;
            while (textureLayer->mChainTable[node].mKey == CHAIN_KEY_FREE) {
                node = textureLayer->mChainTable[node].mNext;
            }
            if (textureLayer->mChainTable[node].mKey != CHAIN_KEY_NOT_HEAD) {
                textureLayer->mChainHeads[textureLayer->mChainTable[node].mKey] =
                    textureLayer->mChainTable[node].mChainNext;
            }
            textureLayer->mChainTable[node].mChainPrev = CHAIN_NONE;
            textureLayer->mChainTable[node].mChainNext = CHAIN_NONE;
            textureLayer->mChainTable[node].mKey = CHAIN_KEY_FREE;
            textureLayer->mChainFreeCounts[textureLayer->mChainTable[node].mPalettePosition >> 4]++;
        }
    }
    for (i = 0; i < keyCount; i++) {
        entry = FindChainEntry(list[i], slot, textureLayer);
        if (entry == CHAIN_NONE) {
            entry = LoadChainEntry(i, list[i], slot, textureLayer);
        }
        if (textureLayer->mPalettePositionCount >= 0x400) {
            OS_Terminate();
        }
        idx = textureLayer->mPalettePositionCount;
        textureLayer->mPalettePositionCount++;
        textureLayer->mPalettePositions[idx] = textureLayer->mChainTable[entry].mPalettePosition & 0xf;
    }
    return slot;
}

#define VRAM_PLTT_BG 0x5000200

// Hardware OAM entry (8 bytes), and a rotation/scale matrix as stored in a layer's matrix list.
typedef struct Oam {
    u16 mAttr0;
    u16 mAttr1;
    u16 mAttr2;
    u16 mUnk_06;
} Oam;

typedef struct Mat4 {
    s16 mCosOverScaleX;
    s16 mSinOverScaleX;
    s16 mNegSinOverScaleY;
    s16 mCosOverScaleY;
} Mat4;

// The layer's slot list holds the keys of the palettes in VRAM, most recently used first. Finds or loads the palette
// of each of count keys and returns the last slot. A key below the preloaded block count comes from the list at ids,
// which advances; any other key is the first key plus its position and is read from the block data. With format 0 the
// slots are also appended to the layer's record, and a record that repeats the run before it is removed again.
s32 FindOrLoadLayerPalettes(u16 *ids, int format, u32 count, int layer) {
    TextureLayer *textureLayer = &gTextureBlocks.mLayers[layer == 2];
    int base = textureLayer->mPalettePositionCount;
    int slotIndex;
    u32 i;
    s32 ret;

    if (format == 0 && textureLayer->mHasChainTable == 1) {
        ret = FindOrLoadChainPalettes(ids, format, count, layer);
    } else {
        for (i = 0; i < count; i++) {
            u32 key;
            u32 miss;

            key = *ids;
            if (key < gTextureBlocks.mPaletteCount) {
                ids++;
            } else {
                key = (u16) (key + i);
            }
            miss = TRUE;
            for (slotIndex = 0; slotIndex < 16; slotIndex++) {
                u32 slotKey = textureLayer->mPaletteSlots[slotIndex].mKey;
                if (key == slotKey) {
                    miss = FALSE;
                    break;
                }
                if (slotKey == PALETTE_LIST_UNUSED) {
                    break;
                }
            }
            if (slotIndex >= count) {
                u32 keep;
                u32 *cursor;
                if (slotIndex >= 15) {
                    slotIndex = 15;
                }
                keep = textureLayer->mPaletteSlots[slotIndex].mPaletteIndex & 0xff;
                for (cursor = (u32 *) &textureLayer->mPaletteSlots[slotIndex]; slotIndex > 0; slotIndex--) {
                    *cursor = cursor[-1];
                    cursor--;
                }
                textureLayer->mPaletteSlots[0].mPaletteIndex = keep;
                slotIndex = 0;
            }
            textureLayer->mPaletteSlots[slotIndex].mKey = key;
            if (miss == TRUE) {
                u32 layerOffset = (layer == 2) ? 0x400 : 0;
                if (key < gTextureBlocks.mPaletteCount) {
                    QueueTransfer(
                        gTextureBlocks.mPaletteFile, key * 32,
                        VRAM_PLTT_BG + layerOffset + textureLayer->mPaletteSlots[slotIndex].mPaletteIndex * 32, 0x20);
                } else {
                    QueueTransfer(
                        0, (u32) gTextureBlocks.mPreloadPaletteData + i * 32,
                        VRAM_PLTT_BG + layerOffset + textureLayer->mPaletteSlots[slotIndex].mPaletteIndex * 32, 0x20);
                }
            }
            ret = textureLayer->mPaletteSlots[slotIndex].mPaletteIndex;
            if (format == 0) {
                if (textureLayer->mPalettePositionCount >= 0x400) {
                    OS_Terminate();
                }
                textureLayer->mPalettePositions[textureLayer->mPalettePositionCount++] = ret;
            }
        }
    }
    if (format == 0) {
        int added = textureLayer->mPalettePositionCount - base;
        if (base >= added) {
            if (memcmp(&textureLayer->mPalettePositions[base - added], &textureLayer->mPalettePositions[base], added) ==
                0) {
                textureLayer->mPalettePositionCount = base;
            }
        }
    }
    return ret;
}

// Fills out (8 bytes) for a sprite record: the point GetSpritePoint gives for type 3 (or 0, 0), the record's two
// 9-bit values, and the width and height of its rect and of its size code.
void GetSpriteRecordInfo(u32 obj, u32 rec, s8 *out) {
    s32 point[2];
    s32 rect[4];

    GetSpriteRect(obj, 0, rect);
    if (GetSpritePoint(obj, 3, point) == 1) {
        out[0] = point[0];
        out[1] = point[1];
    } else {
        out[1] = 0;
        out[0] = 0;
    }
    out[6] = rect[2] - rect[0] + 1;
    out[7] = rect[3] - rect[1] + 1;
    out[2] = rec & 0x1ff;
    out[3] = (rec << 14) >> 23;
    out[4] = gSizeCodeDimensions[(rec << 7) >> 28][0];
    out[5] = gSizeCodeDimensions[(rec << 7) >> 28][1];
}

// The matrix count (mMatCount) of a layer; layer 3 is invalid.
u8 GetMatCount(int layer) {
    if (layer == 3) {
        OS_Terminate();
    }
    return gTextureBlocks.mLayers[(layer & 1) == 0].mMatCount;
}

// Finds or appends the matrix for an angle and two scales (16.12 fixed point, as four halfwords) in a layer's matrix
// list (layer 2 when flags bit 1 is set) and returns its index.
u32 FindOrAddMat(int angle, int sx, int sy, u32 flags) {
    TextureLayer *textureLayer = &gTextureBlocks.mLayers[(flags & 2) != 0];
    int ix = 0x10000 / sx;
    int iy = ix;
    s32 idx;
    s16 matValues[4];
    u32 *cursor;
    u32 *wanted;
    u32 j;

    if (sx != sy) {
        iy = 0x10000 / sy;
    }
    idx = ((angle << 8) >> 4) << 1;
    matValues[0] = (ix * FX_SinCosTable_[idx + 1]) >> 12;
    matValues[1] = (ix * FX_SinCosTable_[idx]) >> 12;
    matValues[2] = (iy * -FX_SinCosTable_[idx]) >> 12;
    matValues[3] = (iy * FX_SinCosTable_[idx + 1]) >> 12;
    wanted = (u32 *) matValues;
    cursor = textureLayer->mMats;
    for (j = 0; j < textureLayer->mMatCount; j++) {
        if (cursor[0] == wanted[0] && cursor[1] == wanted[1]) {
            return j;
        }
        cursor += 2;
    }
    cursor[0] = wanted[0];
    cursor[1] = wanted[1];
    return ++textureLayer->mMatCount - 1;
}

// Draws sprite id at x, y on a layer, unrotated and at full scale (0x100); drawOrder gives the priority
// (drawOrder >> 8) and the sort key (its low byte), as in DrawSpriteEx.
void DrawSprite(int id, int x, int y, int drawOrder, int layer) {
    DrawSpriteEx(id, x, y, drawOrder, 0, 0x100, 0x100, layer);
}

// Draws sprite `id` of a layer (layer 1 or 2) at x, y. The low 16 bits of id select the block. The other id bits:
//   16, 17  flip it horizontally, vertically
//   18      semi-transparent mode
//   19      double size of a rotated sprite
//   20      copy the tiles straight into the layer's background VRAM instead
//   21      draw nothing; keep the tile and palette of the first record reached in mSpriteTile and mSpritePalette
//   22      set attribute 2 bit 11
//   23      hand the sprite to DrawSpritePolygons, with the alpha in bits 27-31 (0 = 31)
// drawOrder >> 8 is the priority and its low byte the sort key of each entry. angle and the scales sx, sy (0x100 = 1)
// give the sprite a rotation/scale matrix.
// Matching: the checks that stop the system are written as `(void) (cond || (OS_Terminate(), 0))`. The expression
// form computes each condition's value and loads the 0, which an `if` drops.
void DrawSpriteEx(u32 id, int x, int y, int drawOrder, int angle, int sx, int sy, int layer) {
    u32 layerBit;
    u32 flags;
    u32 matIndex;
    u32 headerWord;
    u16 *ids;
    u32 pointCount;
    u32 rectCount;
    int paletteListCount;
    u8 recordCount;
    u32 *cursor;
    TexRec *rec;
    u16 key;
    int dx;
    int dy;
    int doubleSize;
    u32 oamCount;
    int prio;
    s8 rect[8];
    TextureLayer *textureLayer;

    key = id;
    flags = id & 0xffff0000;
    layerBit = layer == 1 ? 1 : 2;
    textureLayer = &gTextureBlocks.mLayers[layer == 2];
    matIndex = -1;
    (void) ((gSystemState.mFlags & layerBit) || (id & SPRITE_ID_POLYGONS) || (OS_Terminate(), 0));
    if (id == -1 || key == 0xffff) {
        return;
    }
    gTextureBlocks.mSpriteTile = -1;
    gTextureBlocks.mSpritePalette = -1;
    if (id & SPRITE_ID_POLYGONS) {
        u32 alpha = id >> 27;

        (void) (layer == 1 || (OS_Terminate(), 0));
        if (alpha == 0) {
            alpha = 0x1f;
        }
        DrawSpritePolygons(id | flags, x, y, -drawOrder << 6, -angle << 8, sx << 4, sy << 4, alpha);
        return;
    }
    cursor = GetBlockHeader(key);
    headerWord = *cursor;
    pointCount = headerWord & 0xff;
    rectCount = (headerWord >> 8) & 0xff;
    paletteListCount = (headerWord >> 16) & 0xff;
    recordCount = (headerWord >> 24) & 0xff;
    (void) (rectCount != 0 || (OS_Terminate(), 0));
    cursor += pointCount + 1 + rectCount * 2 + paletteListCount / 2;
    ids = (u16 *) (cursor - paletteListCount / 2);
    if (gTextureBlocks.mPreloadValid == 1 && gTextureBlocks.mPreloadKey == key) {
        ids = &gTextureBlocks.mPreloadPaletteKey;
    }
    if (sx != 0x100 || sy != 0x100 || angle != 0) {
        int sxv;
        int syv;
        int centerOffsetX;
        int centerOffsetY;

        sxv = sx;
        syv = sy;
        (void) ((sx >= 0 && sy >= 0) || (OS_Terminate(), 0));
        if (flags & SPRITE_ID_FLIP_X) {
            angle = (u8) -angle;
            sxv = -sx;
            flags &= ~SPRITE_ID_FLIP_X;
        }
        if (flags & SPRITE_ID_FLIP_Y) {
            angle = (u8) -angle;
            syv = -sy;
            flags &= ~SPRITE_ID_FLIP_Y;
        }
        GetSpriteRecordInfo(key, *cursor, rect);
        doubleSize = ((flags & SPRITE_ID_DOUBLE_SIZE) && (angle != 0 || sx > 0x100 || sy > 0x100)) ? 1 : 0;
        matIndex = FindOrAddMat(angle, sxv, syv, layer);
        // Offset from the first record's centre to the object's point, scaled and turned by the matrix.
        centerOffsetX = (-(rect[2] + (rect[4] / 2 - rect[0])) * ((s16) sx * (s16) sx)) >> 8;
        centerOffsetY = (-(rect[3] + (rect[5] / 2 - rect[1])) * ((s16) sy * (s16) sy)) >> 8;
        centerOffsetX = sxv < 0 ? -centerOffsetX : centerOffsetX;
        centerOffsetY = syv < 0 ? -centerOffsetY : centerOffsetY;
        dx = (centerOffsetX * -((Mat4 *) textureLayer->mMats)[matIndex].mCosOverScaleX +
              centerOffsetY * ((Mat4 *) textureLayer->mMats)[matIndex].mSinOverScaleX) >>
             16;
        dy = (centerOffsetX * ((Mat4 *) textureLayer->mMats)[matIndex].mNegSinOverScaleY -
              centerOffsetY * ((Mat4 *) textureLayer->mMats)[matIndex].mCosOverScaleY) >>
             16;
        dx = sxv < 0 ? -dx : dx;
        dy = syv < 0 ? -dy : dy;
        dx = dx - (rect[4] >> (1 - doubleSize)) + rect[0] * sxv / 256 - rect[2];
        dy = dy - (rect[5] >> (1 - doubleSize)) + rect[1] * syv / 256 - rect[3];
    }
    (void) (drawOrder < 0x400 || (OS_Terminate(), 0));
    oamCount = textureLayer->mOamCount;
    prio = drawOrder >> 8;
    rec = (TexRec *) cursor;
    while (recordCount-- != 0 && oamCount < 0x80) {
        int px = rec->mX;
        int py = rec->mY;
        u32 shape = rec->mFormat;
        u32 size = rec->mSizeCode;
        u32 sub = rec->mDataOffsetBytes;
        u32 secondWord = rec->mSecondWord;
        u32 off = (secondWord << 8) >> 8;
        u32 paletteListIndex = (secondWord << 4) >> 28;
        int paletteCount = shape == 1 ? 1 : (secondWord >> 28) + 1;
        int pixelWidth;
        int pixelHeight;
        u32 pal;
        u16 tile;
        u16 attr0;
        u16 attr1;

        pixelWidth = gSizeCodeDimensions[size][0];
        pixelHeight = gSizeCodeDimensions[size][1];
        rec++;
        if (flags & SPRITE_ID_FLIP_X) {
            px = -px - pixelWidth;
        }
        px += x;
        if (flags & SPRITE_ID_FLIP_Y) {
            py = -py - pixelHeight;
        }
        py += y;
        if (matIndex == -1 && (px + pixelWidth < 0 || px >= 0x100 || py + pixelHeight < 0 || py >= 0xc0)) {
            continue;
        }
        pal = FindOrLoadLayerPalettes(&ids[paletteListIndex], shape, paletteCount, layer);
        if (flags & SPRITE_ID_TO_BG) {
            u32 base;
            u32 dst;
            u32 src;
            u32 shift;
            u32 byteSize;
            u32 transferFlags;
            u32 bits;

            (void) (GetLayerColorCount(layer) == 0x8000 || (OS_Terminate(), 0));
            (void) (shape == 1 || textureLayer->mHasChainTable == FALSE || (OS_Terminate(), 0));
            (void) ((flags & SPRITE_ID_FLIP_MASK) == 0 || (OS_Terminate(), 0));
            (void) (matIndex == -1 || (OS_Terminate(), 0));
            base = layer == 1 ? 0x6000000 : 0x6200000;
            dst = base + (py * GetLayerWidth(layer) + px) * 2;
            if (gTextureBlocks.mBlockFileKind == BLOCK_FILE_EZ10) {
                src = sub + (off << 7);
            } else {
                (void) (gTextureBlocks.mBlockFileKind == BLOCK_FILE_PACK || (OS_Terminate(), 0));
                src = off << 5;
            }
            // shift = log2 of the width: 32 minus the leading zeros of the bits below its lowest set bit. An asm
            // statement, since clz has no C form.
            bits = gSizeCodeDimensions[size][0];
            bits = ~bits & (bits - 1);
            asm { clz bits, bits }
            shift = 32 - bits;
            byteSize = GetSizeCodeBytes(size, shape);
            if (shape == 1) {
                transferFlags = 0;
            } else {
                transferFlags = ((textureLayer->mPalettePositionCount - paletteCount) << 1) | (layer == 2);
            }
            QueueTransferEx(gTextureBlocks.mBlockFile, src, dst, byteSize, 0, shift + (pal << 4), transferFlags);
            continue;
        }
        tile = FindOrLoadLayerBlock(size, off, sub, shape, paletteCount, layer);
        if (flags & SPRITE_ID_KEEP_TILE) {
            gTextureBlocks.mSpriteTile = tile;
            gTextureBlocks.mSpritePalette = pal;
            return;
        }
        if (matIndex == -1) {
            attr0 = (u8) py | ((size >> 2) << 14) | ((shape == 0) << 13) | ((flags & SPRITE_ID_SEMI_TRANSPARENT) >> 8);
            attr1 = (px & 0x1ff) | ((size & 3) << 14) | ((flags & SPRITE_ID_FLIP_MASK) >> 4);
        } else {
            attr0 = (u8) (py + dy) | ((size >> 2) << 14) | ((shape == 0) << 13) | 0x100 | (doubleSize << 9) |
                    ((flags & SPRITE_ID_SEMI_TRANSPARENT) >> 8);
            attr1 = ((px + dx) & 0x1ff) | ((size & 3) << 14) | (matIndex << 9);
        }
        ((Oam *) textureLayer->mOam)[oamCount].mAttr0 = attr0;
        ((Oam *) textureLayer->mOam)[oamCount].mAttr1 = attr1;
        ((Oam *) textureLayer->mOam)[oamCount].mAttr2 =
            tile | (pal << 12) | (prio << 10) | ((flags & SPRITE_ID_ATTR2_BIT11) >> 11);
        textureLayer->mSortKeys[oamCount] = drawOrder;
        oamCount++;
    }
    textureLayer->mOamCount = oamCount;
}

// Looks up the point of type index in the object's record and flips it by bits 16 and 17 of spriteId. Returns whether
// it exists. A u16 has neither bit, so the flips do not run.
BOOL GetSpritePoint(u16 spriteId, int index, s32 *out) {
    u32 *hdr = GetBlockHeader(spriteId);
    u32 i;
    u32 count = hdr[0] & 0xff;
    u32 *rec = hdr + 1;

    for (i = 0; i < count; i++) {
        s32 word = *rec++;
        if (index == (word >> 18)) {
            out[0] = (word << 23) >> 23;
            out[1] = (word << 14) >> 23;
            if (spriteId & SPRITE_ID_FLIP_X) {
                out[0] = -out[0];
            }
            if (spriteId & SPRITE_ID_FLIP_Y) {
                out[1] = -out[1];
            }
            return TRUE;
        }
    }
    return FALSE;
}

// Looks up the rect of `type` in the object's record, flipped for bits 16 and 17 of obj; returns whether it exists.
BOOL GetSpriteRect(int obj, int type, s32 *rect) {
    u32 *hdr = GetBlockHeader((u16) obj);
    u32 i = 0;
    u32 word = hdr[0];
    u32 pointCount = word & 0xff;
    u32 *rec = hdr + (pointCount + 1);
    u32 count = (word >> 8) & 0xff;

    for (; i < count; i++) {
        s32 lo = rec[0];
        s32 hi = rec[1];
        rec += 2;
        if (((lo >> 18) & 0x1f) == type) {
            s32 temp;
            rect[0] = (lo << 23) >> 23;
            rect[2] = (hi << 23) >> 23;
            if (obj & SPRITE_ID_FLIP_X) {
                temp = rect[0];
                rect[0] = -rect[2];
                rect[2] = -temp;
            }
            rect[1] = (lo << 14) >> 23;
            rect[3] = (hi << 14) >> 23;
            if (obj & SPRITE_ID_FLIP_Y) {
                temp = rect[1];
                rect[1] = -rect[3];
                rect[3] = -temp;
            }
            return TRUE;
        }
    }
    return FALSE;
}

// Writes a layer's queued sprites into OAM ordered by their sort key, hides the rest, copies the matrices to the
// OAM parameter slots and empties the queues.
void WriteOam(int layer) {
    int sub = (layer == 2);
    u32 layerBit = (layer == 1) ? 1 : 2;
    u32 other = (layer == 1) ? 0x40000 : 0x80000;
    TextureLayer *textureLayer = &gTextureBlocks.mLayers[sub];
    Oam *oam;
    u16 *affine;
    int oamCount;
    int i;
    u8 hist[256];

    if (layerBit != (gSystemState.mFlags & (layerBit | other))) {
        return;
    }
    oamCount = 0;
    oam = (layer == 1) ? (Oam *) 0x7000000 : (Oam *) 0x7000400;
    if (textureLayer->mOamCount != 0) {
        u16 *src = textureLayer->mOam;

        MI_CpuClearFast(hist, sizeof(hist));
        oamCount = textureLayer->mOamCount;
        for (i = 0; i < oamCount; i++) {
            hist[textureLayer->mSortKeys[i]]++;
        }
        oamCount = hist[0];
        for (i = 1; i < 256; i++) {
            oamCount += hist[i];
            hist[i] = oamCount;
        }
        for (i = 0; i < textureLayer->mOamCount; i++) {
            u8 key = textureLayer->mSortKeys[i];
            u8 position = --hist[key];

            ((u16 *) oam)[position * 4] = src[0];
            ((u16 *) oam)[position * 4 + 1] = src[1];
            ((u16 *) oam)[position * 4 + 2] = src[2];
            src += 4;
        }
    }
    i = GetOamFillCount(layer);
    for (; oamCount < i; oamCount++) {
        oam[oamCount].mAttr0 = 0x200;
    }
    affine = (layer == 1) ? (u16 *) 0x7000006 : (u16 *) 0x7000406;
    for (i = 0; i < textureLayer->mMatCount; i++) {
        affine[0] = ((Mat4 *) textureLayer->mMats)[i].mCosOverScaleX;
        affine[4] = ((Mat4 *) textureLayer->mMats)[i].mSinOverScaleX;
        affine[8] = ((Mat4 *) textureLayer->mMats)[i].mNegSinOverScaleY;
        affine[12] = ((Mat4 *) textureLayer->mMats)[i].mCosOverScaleY;
        affine += 16;
    }
    textureLayer->mOamCount = 0;
    textureLayer->mMatCount = 0;
    textureLayer->mTransferRunCount = 1;
    textureLayer->mPalettePositionCount = 1;
}

#pragma thumb on
