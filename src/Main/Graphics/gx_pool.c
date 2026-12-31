#include <Main/System/bg_image.h>
#include <Main/System/system_init.h>
#include <Main/System/file_stream.h>
#include <Main/Map/map_entries.h>
#include <Main/System/file_loader.h>
#include <Main/Graphics/gx_pool.h>
#include <Main/Graphics/model.h>
#include <nitro/gx.h>
#include <nitro/mi.h>
#include <nitro/os.h>
#include <registers.h>

#define TEX_MAGIC 0x32584554

typedef struct GxFileHeader {
    u32 mMagic;
    u32 mKeysOffset;
} GxFileHeader;

void InitGxPool(int texFile, int plttFile, int texVramSizeKb, int plttVramSizeKb) {
    int cacheResult;
    GxFileHeader hdr;
    if (gSystemState.mFlags & POOL_FLAG) {
        return;
    }
    reg_GX_POWCNT |= 0xc;
    G3X_Init();
    G3X_InitMtxStack();
    ReallocVramBanks(VRAM_USE_TEX_GROUP, texVramSizeKb, -1);
    ReallocVramBanks(VRAM_USE_PLTT_GROUP, plttVramSizeKb, -1);
    gGxState.mTexBlockCount = (gSystemState.mTexVramGroup.mSize16Kb << 14) / 512;
    gGxState.mPlttBlockCount = (gSystemState.mPlttVramGroup.mSize16Kb << 14) / 32;
    *(vu32 *) 0x04000060 |= 9;
    gGxState.mTexFile = texFile;
    gGxState.mPlttFile = plttFile;
    cacheResult = FindCachedFile(texFile);
    if (cacheResult < 0) {
        SeekBank(-cacheResult);
        ReadBank(&hdr, 8);
    } else {
        hdr.mMagic = ((GxFileHeader *) cacheResult)->mMagic;
        hdr.mKeysOffset = ((GxFileHeader *) cacheResult)->mKeysOffset;
    }
    if (hdr.mMagic != TEX_MAGIC) {
        OS_Terminate();
    }
    gGxState.mTexFileKeyCount = (GetStoredFileSize(texFile) - hdr.mKeysOffset) >> 2;
    cacheResult = FindCachedFile(plttFile);
    if (cacheResult < 0) {
        SeekBank(4 - cacheResult);
        ReadBank(&cacheResult, 4);
    } else {
// cacheResult is reused here: the palette file's keys offset.
        cacheResult = ((GxFileHeader *) cacheResult)->mKeysOffset;
    }
    gGxState.mPlttFileKeyCount = (GetStoredFileSize(plttFile) - cacheResult) >> 2;
    gGxState.mStopNodeIndex = POSE_NODE_NONE;
    ResetTexCache();
    ResetPlttCache();
    gSystemState.mFlags |= POOL_FLAG;
}

// Loads a file and copies the 0x40 bytes of its chunk tagged 0x4400 to 0x04000380; stops at a chunk not tagged 0x44xx.
void CopyFileChunkToFixedAddress(int fileId) {
    u16 *cursor = FindOrLoadCachedFile(fileId);
    if (cursor[0] != 0x5645) {
        OS_Terminate();
    }
    if (cursor[1] != 0x3030) {
        OS_Terminate();
    }
    cursor += 8;
    if (*cursor != 0x4400) {
        do {
            if ((*cursor >> 8) != 0x44) {
                return;
            }
            cursor = (u16 *) ((u8 *) cursor + cursor[1] * 16);
        } while (*cursor != 0x4400);
    }
    MIi_CpuCopy16(cursor + 2, (void *) 0x04000380, 0x40);
}

// Reallocates the texture cache's slots, nodes and block heap (freeing the old ones once the pool is set up) and
// empties them: slots unused, nodes on the free chain, one free run over the 512-byte VRAM blocks, lookup counters
// zeroed. Also zeroes gSystemState's mSecondTexQueuedSize and mTexQueuedSize (FindOrLoadTex adds the bytes it queues).
void ResetTexCache(void) {
    int i;
    if (gSystemState.mFlags & POOL_FLAG) {
        Free(&gGxState.mTexSlots);
        Free(&gGxState.mTexNodes);
        Free(&gGxState.mTexBlocks);
    }
    gGxState.mTexSlots = Alloc(0x2000);
    gGxState.mTexNodes = Alloc(0x2be0);
    gGxState.mTexNodes[0].mPrev = 1;
    gGxState.mTexNodes[1].mNext = 0;
    gGxState.mTexNodes[1].mPrev = 2;
    gGxState.mTexEntryCount = 0;
    gSystemState.mSecondTexQueuedSize = 0;
    gSystemState.mTexQueuedSize = 0;
    for (i = gGxState.mTexNodes[1].mPrev; i < 0x2bd; i++) {
        gGxState.mTexNodes[i].mPrev = i + 1;
    }
    gGxState.mTexNodes[i].mPrev = gGxState.mTexNodes[1].mPrev;
    for (i = 0; i < 0x400; i++) {
        gGxState.mTexSlots[i].mKey = HASH_KEY_UNUSED;
    }
    gGxState.mTexBlocks = Alloc((gGxState.mTexBlockCount + 2) * 8);
    gGxState.mTexBlocks[0].mRunLength = (gSystemState.mTexVramGroup.mSize16Kb << 14) / 512;
    gGxState.mTexBlocks[0].mPrevRunIndex = 0xffff;
    gGxState.mTexBlocks[0].mPrev = gGxState.mTexBlocks[0].mRunLength;
    gGxState.mTexBlocks[0].mNext = gGxState.mTexBlocks[0].mRunLength + 1;
    gGxState.mTexBlocks[gGxState.mTexBlocks[0].mRunLength].mRunLength = 0xffff;
    gGxState.mTexBlocks[gGxState.mTexBlocks[0].mRunLength].mNext = 0;
    gGxState.mTexBlocks[gGxState.mTexBlocks[0].mRunLength].mPrev = 0xffff;
    gGxState.mTexBlocks[gGxState.mTexBlocks[0].mRunLength + 1].mRunLength = 0;
    gGxState.mTexBlocks[gGxState.mTexBlocks[0].mRunLength + 1].mNext = 0xffff;
    gGxState.mTexBlocks[gGxState.mTexBlocks[0].mRunLength + 1].mPrev = 0;
    gGxState.mTexLookupCount = 0;
    gGxState.mTexProbeCount = 0;
}

// The same for the palette cache (32-byte VRAM blocks, no lookup counters); zeroes both mPlttQueuedSize sums.
void ResetPlttCache(void) {
    int i;
    if (gSystemState.mFlags & POOL_FLAG) {
        Free(&gGxState.mPlttSlots);
        Free(&gGxState.mPlttNodes);
        Free(&gGxState.mPlttBlocks);
    }
    gGxState.mPlttSlots = Alloc(0x800);
    gGxState.mPlttNodes = Alloc(0xca0);
    gGxState.mPlttNodes[0].mPrev = 1;
    gGxState.mPlttNodes[1].mNext = 0;
    gGxState.mPlttNodes[1].mPrev = 2;
    gGxState.mPlttEntryCount = 0;
    gSystemState.mSecondPlttQueuedSize = 0;
    gSystemState.mPlttQueuedSize = 0;
    for (i = gGxState.mPlttNodes[1].mPrev; i < 0xc9; i++) {
        gGxState.mPlttNodes[i].mPrev = i + 1;
    }
    gGxState.mPlttNodes[i].mPrev = gGxState.mPlttNodes[1].mPrev;
    for (i = 0; i < 0x100; i++) {
        gGxState.mPlttSlots[i].mKey = HASH_KEY_UNUSED;
    }
    gGxState.mPlttBlocks = Alloc((gGxState.mPlttBlockCount + 2) * 8);
    gGxState.mPlttBlocks[0].mRunLength = (gSystemState.mPlttVramGroup.mSize16Kb << 14) / 32;
    gGxState.mPlttBlocks[0].mPrevRunIndex = 0xffff;
    gGxState.mPlttBlocks[0].mPrev = gGxState.mPlttBlocks[0].mRunLength;
    gGxState.mPlttBlocks[0].mNext = gGxState.mPlttBlocks[0].mRunLength + 1;
    gGxState.mPlttBlocks[gGxState.mPlttBlocks[0].mRunLength].mRunLength = 0xffff;
    gGxState.mPlttBlocks[gGxState.mPlttBlocks[0].mRunLength].mNext = 0;
    gGxState.mPlttBlocks[gGxState.mPlttBlocks[0].mRunLength].mPrev = 0xffff;
    gGxState.mPlttBlocks[gGxState.mPlttBlocks[0].mRunLength + 1].mRunLength = 0;
    gGxState.mPlttBlocks[gGxState.mPlttBlocks[0].mRunLength + 1].mNext = 0xffff;
    gGxState.mPlttBlocks[gGxState.mPlttBlocks[0].mRunLength + 1].mPrev = 0;
}

// Undoes InitGxPool, if it ran: clears POOL_FLAG, frees both caches and the VRAM banks of uses 10 and 11, sets the
// camera's mViewKind to VIEW_KIND_NONE and clears the bits InitGxPool set at 0x04000304 (not those at 0x04000060).
void ReleaseGxPool(void) {
    if (gSystemState.mFlags & POOL_FLAG) {
        gSystemState.mFlags &= ~POOL_FLAG;
        Free(&gGxState.mTexSlots);
        Free(&gGxState.mTexNodes);
        Free(&gGxState.mTexBlocks);
        Free(&gGxState.mPlttBlocks);
        Free(&gGxState.mPlttSlots);
        Free(&gGxState.mPlttNodes);
        FreeVramBanks(VRAM_USE_TEX_GROUP);
        FreeVramBanks(VRAM_USE_PLTT_GROUP);
        gMapState.mCamera.mView.mViewKind = VIEW_KIND_NONE;
        reg_GX_POWCNT &= ~0xc;
    }
}
