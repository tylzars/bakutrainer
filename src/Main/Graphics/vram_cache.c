#include <Main/System/system_init.h>
#include <Main/System/screen_fade.h>
#include <nitro/math.h>
#include <nitro/os.h>
#include <Main/System/random_angle.h>
#include <Main/Graphics/vram_cache.h>
#include <Main/Graphics/model.h>
#include <Main/Graphics/texture_blocks.h>
#include <Main/System/file_loader.h>

#pragma thumb off

// Frees the run of 512-byte VRAM blocks that starts at block `index` of the texture cache's heap. Merges it with free
// neighbours, links it into the free list ordered by size, and returns the merged run's length in blocks.
u32 FreeTexBlock(u32 index) {
    BlockHeapEntry *blocks = gGxState.mTexBlocks;
    u32 candidate;
    u32 neighbor;
    u32 previous;
    u32 size;

    blocks[index].mRunLength &= ~POOL_BLOCK_USED;
    neighbor = index + blocks[index].mRunLength;
    if (neighbor < gGxState.mTexBlockCount && !(blocks[neighbor].mRunLength & POOL_BLOCK_USED)) {
        blocks[index].mRunLength += blocks[neighbor].mRunLength;
        blocks[index + blocks[index].mRunLength].mPrevRunIndex = index;
        blocks[blocks[neighbor].mNext].mPrev = blocks[neighbor].mPrev;
        blocks[blocks[neighbor].mPrev].mNext = blocks[neighbor].mNext;
    }
    previous = blocks[index].mPrevRunIndex;
    if (previous < gGxState.mTexBlockCount && !(blocks[previous].mRunLength & POOL_BLOCK_USED)) {
        blocks[previous].mRunLength += blocks[index].mRunLength;
        blocks[previous + blocks[previous].mRunLength].mPrevRunIndex = previous;
        blocks[blocks[previous].mNext].mPrev = blocks[previous].mPrev;
        blocks[blocks[previous].mPrev].mNext = blocks[previous].mNext;
        index = previous;
    }
    size = blocks[index].mRunLength;
    if (size < 4) {
        neighbor = gGxState.mTexBlockCount + 1;
        candidate = blocks[neighbor].mPrev;
        while (size > blocks[candidate].mRunLength) {
            neighbor = candidate;
            candidate = blocks[candidate].mPrev;
        }
        blocks[index].mPrev = candidate;
        blocks[index].mNext = neighbor;
        blocks[neighbor].mPrev = index;
        blocks[candidate].mNext = index;
    } else {
        neighbor = gGxState.mTexBlockCount;
        candidate = blocks[neighbor].mNext;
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

// Removes the least recently used entry of the texture cache, `node`. It must be node 1's mNext, as at both callers
// (any nodes between them would be unlinked too). Marks its hash slot removed (-2), frees its blocks and puts the node
// on the free chain headed by node 1's mPrev. Returns the length of the merged free run in 512-byte blocks.
u32 RemoveLeastRecentTexCacheEntry(u32 node) {
    u32 result;

    gGxState.mTexEntryCount--;
    gGxState.mTexSlots[gGxState.mTexNodes[node].mSlotIndex].mKey = HASH_KEY_REMOVED;
    result = FreeTexBlock(gGxState.mTexNodes[node].mOffset >> 9);
    gGxState.mTexNodes[1].mNext = gGxState.mTexNodes[node].mNext;
    gGxState.mTexNodes[gGxState.mTexNodes[node].mNext].mPrev = 1;
    gGxState.mTexNodes[node].mPrev = gGxState.mTexNodes[1].mPrev;
    gGxState.mTexNodes[1].mPrev = node;
    return result;
}

// Allocates a run of 512-byte VRAM blocks for `size` bytes from the texture cache's heap. Takes the smallest free run
// that fits, removing least recently used entries until one does. Marks it used, stores its byte offset in node
// `node`, gives the rest of the run back to the free list, and returns the offset.
u32 AllocTexBlock(BlockHeapEntry *blocks, u32 size, u32 node) {
    unsigned long candidate;
    int found;
    u32 before;
    u32 spare;
    u32 next;
    u32 addr;
    u32 victim;

    size = (size >> 9) + ((size & 0x1ff) != 0);
    for (;;) {
        candidate = blocks[(gSystemState.mTexVramGroup.mSize16Kb << 14) / 512].mNext;
        found = -1;
        while (size <= blocks[candidate].mRunLength) {
            found = candidate;
            candidate = blocks[candidate].mNext;
        }
        if (found != -1) {
            break;
        }
        victim = 1;
        do {
            victim = gGxState.mTexNodes[victim].mNext;
        } while (RemoveLeastRecentTexCacheEntry(victim) < size);
    }
    spare = blocks[found].mRunLength;
    blocks[found].mRunLength = size + POOL_BLOCK_USED;
    addr = found << 9;
    gGxState.mTexNodes[node].mOffset = addr;
    before = blocks[found].mPrev;
    blocks[blocks[found].mNext].mPrev = before;
    blocks[blocks[found].mPrev].mNext = blocks[found].mNext;
    if (spare - size == 0) {
        return addr;
    }
    next = found + size;
    blocks[next].mRunLength = spare - size;
    blocks[next].mPrevRunIndex = found;
    blocks[next + (spare - size)].mPrevRunIndex = next;
    while (spare - size < blocks[candidate].mRunLength) {
        before = candidate;
        candidate = blocks[candidate].mNext;
    }
    blocks[next].mNext = candidate;
    blocks[next].mPrev = before;
    blocks[before].mNext = next;
    blocks[candidate].mPrev = next;
    return addr;
}

// Returns the VRAM byte offset of texture `key`, looked up in the texture cache's hash table. A hit makes the entry the
// most recently used. A miss takes a free node (removing the least recently used entry once there are more than
// 0x2bc), allocates blocks for `size` bytes and queues the transfer, so the offset is returned before the data
// arrives. `kind` picks the source: 1 a texture of the block file, 2 gSystemState.mPackedTexFile, any other value
// the data's offset in mTexFile. For kinds other than 1, `srcSize` is the stored size (0 means `size`). Counts calls
// and search steps in mTexLookupCount and mTexProbeCount.
u32 FindOrLoadTex(u32 kind, u32 key, u32 size, u32 srcSize) {
    u32 idx;
    int first = -1;
    u32 node;
    u32 step;
    u32 off;
    TexInfo info;

    step = gHashSteps[(key >> 10) & 0x7f];
    idx = key & 0x3ff;
    gGxState.mTexLookupCount++;
    for (;;) {
        gGxState.mTexProbeCount++;
        if (key == gGxState.mTexSlots[idx].mKey) {
            node = gGxState.mTexSlots[idx].mNodeIndex;
            MoveIndexNode16ToEnd((IndexNode16 *) gGxState.mTexNodes, node);
            return gGxState.mTexNodes[node].mOffset;
        }
        if (gGxState.mTexSlots[idx].mKey == HASH_KEY_REMOVED && first == -1) {
            first = idx;
        } else if (gGxState.mTexSlots[idx].mKey == HASH_KEY_UNUSED ||
                   (gGxState.mTexSlots[idx].mKey == HASH_KEY_REMOVED && idx == first)) {
            u16 count = gGxState.mTexEntryCount + 1;

            gGxState.mTexEntryCount = count;
            if (count > 0x2bc) {
                RemoveLeastRecentTexCacheEntry(gGxState.mTexNodes[1].mNext);
            }
            if (srcSize == 0) {
                srcSize = size;
            }
            node = gGxState.mTexNodes[1].mPrev;
            gGxState.mTexNodes[1].mPrev = gGxState.mTexNodes[node].mPrev;
            gGxState.mTexNodes[node].mPrev = gGxState.mTexNodes[0].mPrev;
            gGxState.mTexNodes[node].mNext = 0;
            gGxState.mTexNodes[0].mPrev = node;
            gGxState.mTexNodes[gGxState.mTexNodes[node].mPrev].mNext = node;
            if (first != -1) {
                idx = first;
            }
            gGxState.mTexSlots[idx].mKey = key;
            gGxState.mTexSlots[idx].mNodeIndex = node;
            gGxState.mTexNodes[node].mSlotIndex = idx;
            gGxState.mTexNodes[node].mOffset = AllocTexBlock(gGxState.mTexBlocks, size, node);
            if (kind == 1) {
                u32 shift;
                u8 flag;
                s16 bits;

                off = key - GetTexFileKeyCount();
                GetTexInfo(off >> 6, &info, off & 0x3f);
                flag = (info.mFormat != 1 && info.mFormat != 4) ? 0xff : 0;
                if (gTextureBlocks.mBlockFileKind == BLOCK_FILE_EZ10) {
                    kind = (info.mDataOffset << 7) + info.mDataOffsetBytes;
                } else {
                    kind = info.mDataOffset << 5;
                }
                bits = info.mWidth;
                shift = 32 - CountLeadingZeros(~bits & (bits - 1));
                QueueTransferEx(GetBlockFile(), kind, gGxState.mTexNodes[node].mOffset | 0xa0000000, size, 0, shift,
                                flag);
            } else if (kind == 2) {
                off = key - GetBlockKeyEnd();
                QueueTransferEx(gSystemState.mPackedTexFile, off, gGxState.mTexNodes[node].mOffset | 0xa0000000,
                                srcSize, size, 0, 0);
            } else {
                QueueTransferEx(gGxState.mTexFile, kind, gGxState.mTexNodes[node].mOffset | 0xa0000000, srcSize, size,
                                0, 0);
            }
            gSystemState.mSecondTexQueuedSize += size;
            gSystemState.mTexQueuedSize += size;
            return gGxState.mTexNodes[node].mOffset;
        }
        idx = (idx + step) & 0x3ff;
    }
}

u32 FreePlttBlock(u32 index) {
    BlockHeapEntry *blocks = gGxState.mPlttBlocks;
    u32 candidate;
    u32 neighbor;
    u32 previous;
    u32 size;

    blocks[index].mRunLength &= ~POOL_BLOCK_USED;
    neighbor = index + blocks[index].mRunLength;
    if (neighbor < gGxState.mPlttBlockCount && !(blocks[neighbor].mRunLength & POOL_BLOCK_USED)) {
        blocks[index].mRunLength += blocks[neighbor].mRunLength;
        blocks[index + blocks[index].mRunLength].mPrevRunIndex = index;
        blocks[blocks[neighbor].mNext].mPrev = blocks[neighbor].mPrev;
        blocks[blocks[neighbor].mPrev].mNext = blocks[neighbor].mNext;
    }
    previous = blocks[index].mPrevRunIndex;
    if (previous < gGxState.mPlttBlockCount && !(blocks[previous].mRunLength & POOL_BLOCK_USED)) {
        blocks[previous].mRunLength += blocks[index].mRunLength;
        blocks[previous + blocks[previous].mRunLength].mPrevRunIndex = previous;
        blocks[blocks[previous].mNext].mPrev = blocks[previous].mPrev;
        blocks[blocks[previous].mPrev].mNext = blocks[previous].mNext;
        index = previous;
    }
    size = blocks[index].mRunLength;
    if (size < 4) {
        neighbor = gGxState.mPlttBlockCount + 1;
        candidate = blocks[neighbor].mPrev;
        while (size > blocks[candidate].mRunLength) {
            neighbor = candidate;
            candidate = blocks[candidate].mPrev;
        }
        blocks[index].mPrev = candidate;
        blocks[index].mNext = neighbor;
        blocks[neighbor].mPrev = index;
        blocks[candidate].mNext = index;
    } else {
        neighbor = gGxState.mPlttBlockCount;
        candidate = blocks[neighbor].mNext;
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

u32 RemoveLeastRecentPlttCacheEntry(u32 node) {
    u32 result;

    gGxState.mPlttEntryCount--;
    gGxState.mPlttSlots[gGxState.mPlttNodes[node].mSlotIndex].mKey = HASH_KEY_REMOVED;
    result = FreePlttBlock(gGxState.mPlttNodes[node].mOffset >> 5);
    gGxState.mPlttNodes[1].mNext = gGxState.mPlttNodes[node].mNext;
    gGxState.mPlttNodes[gGxState.mPlttNodes[node].mNext].mPrev = 1;
    gGxState.mPlttNodes[node].mPrev = gGxState.mPlttNodes[1].mPrev;
    gGxState.mPlttNodes[1].mPrev = node;
    return result;
}

// Counted in 32-byte VRAM blocks.
u32 AllocPlttBlock(BlockHeapEntry *blocks, u32 size, u32 node) {
    unsigned long candidate;
    int found;
    u32 before;
    u32 spare;
    u32 next;
    u32 addr;
    u32 victim;

    size = (size >> 5) + ((size & 0x1f) != 0);
    for (;;) {
        candidate = blocks[(gSystemState.mPlttVramGroup.mSize16Kb << 14) / 32].mNext;
        found = -1;
        while (size <= blocks[candidate].mRunLength) {
            found = candidate;
            candidate = blocks[candidate].mNext;
        }
        if (found != -1) {
            break;
        }
        victim = 1;
        do {
            victim = gGxState.mPlttNodes[victim].mNext;
        } while (RemoveLeastRecentPlttCacheEntry(victim) < size);
    }
    spare = blocks[found].mRunLength;
    blocks[found].mRunLength = size + POOL_BLOCK_USED;
    addr = found << 5;
    gGxState.mPlttNodes[node].mOffset = addr;
    before = blocks[found].mPrev;
    blocks[blocks[found].mNext].mPrev = before;
    blocks[blocks[found].mPrev].mNext = blocks[found].mNext;
    if (spare - size == 0) {
        return addr;
    }
    next = found + size;
    blocks[next].mRunLength = spare - size;
    blocks[next].mPrevRunIndex = found;
    blocks[next + (spare - size)].mPrevRunIndex = next;
    while (spare - size < blocks[candidate].mRunLength) {
        before = candidate;
        candidate = blocks[candidate].mNext;
    }
    blocks[next].mNext = candidate;
    blocks[next].mPrev = before;
    blocks[before].mNext = next;
    blocks[candidate].mPrev = next;
    return addr;
}

// Returns the VRAM byte offset of palette `key`, cached like FindOrLoadTex's textures, with these differences:
//   - the hash starts at the key's low 8 bits and wraps its probe with 0x3ff, although the table has 0x100 slots;
//   - a miss stops only at a never-used slot;
//   - more than 200 entries remove the least recently used one;
//   - nothing is counted, and the node records `size`;
//   - the key range picks the source: below GetPlttFileKeyCount(), offset `kind` of mPlttFile; below
//     GetPaletteFileKeyEnd(), palette `kind` of the palette file; else entry key - GetPaletteFileKeyEnd() of
//     gSystemState.mPaletteAddresses.
u32 FindOrLoadPltt(u32 kind, u32 key, u32 size) {
    u32 idx = key & 0xff;
    int first = -1;
    u32 step = gHashSteps[(key >> 8) & 0x7f];
    u32 node;

    for (;;) {
        if (key == gGxState.mPlttSlots[idx].mKey) {
            node = gGxState.mPlttSlots[idx].mNodeIndex;
            MoveIndexNode16ToEnd((IndexNode16 *) gGxState.mPlttNodes, node);
            return gGxState.mPlttNodes[node].mOffset;
        }
        if (gGxState.mPlttSlots[idx].mKey == HASH_KEY_REMOVED && first == -1) {
            first = idx;
        } else if (gGxState.mPlttSlots[idx].mKey == HASH_KEY_UNUSED) {
            gGxState.mPlttEntryCount++;
            if (gGxState.mPlttEntryCount > 200) {
                RemoveLeastRecentPlttCacheEntry(gGxState.mPlttNodes[1].mNext);
            }
            node = gGxState.mPlttNodes[1].mPrev;
            gGxState.mPlttNodes[1].mPrev = gGxState.mPlttNodes[node].mPrev;
            gGxState.mPlttNodes[node].mPrev = gGxState.mPlttNodes[0].mPrev;
            gGxState.mPlttNodes[node].mNext = 0;
            gGxState.mPlttNodes[0].mPrev = node;
            gGxState.mPlttNodes[gGxState.mPlttNodes[node].mPrev].mNext = node;
            if (first != -1) {
                idx = first;
            }
            gGxState.mPlttSlots[idx].mKey = key;
            gGxState.mPlttSlots[idx].mNodeIndex = node;
            gGxState.mPlttNodes[node].mSlotIndex = idx;
            gGxState.mPlttNodes[node].mOffset = AllocPlttBlock(gGxState.mPlttBlocks, size, node);
            gGxState.mPlttNodes[node].mSize = size;
            if (key < GetPlttFileKeyCount()) {
                QueueTransfer(gGxState.mPlttFile, kind, gGxState.mPlttNodes[node].mOffset | 0xb0000000, size);
            } else if (key < GetPaletteFileKeyEnd()) {
                QueueTransfer(GetPaletteFile(), kind << 5, gGxState.mPlttNodes[node].mOffset | 0xb0000000, size);
            } else {
                QueueTransfer(0, gSystemState.mPaletteAddresses[key - GetPaletteFileKeyEnd()] + 4,
                              gGxState.mPlttNodes[node].mOffset | 0xb0000000, size);
            }
            gSystemState.mSecondPlttQueuedSize += size;
            gSystemState.mPlttQueuedSize += size;
            return gGxState.mPlttNodes[node].mOffset;
        }
        idx = (idx + step) & 0x3ff;
    }
}

// Reads node `nodeIndex` of track `track` into out/pos/scale and sets *done. Nothing is written when the track has no
// data. With *done already set it would instead combine the angles with out by the track's flags, and drop the read
// position and scale. Flag 1 adds the difference from the node's own angles; flag 2 takes the read angles when one
// is more than 0x100 from the node's; any other value stops the program. Both callers clear *done first, so that
// path does not run in this build.
void ApplyAnimTrack(u32 track, u16 *out, Vec3 *pos, Vec3 *scale, u32 nodeIndex, int *done, const PoseNode *node) {
    u16 readRot[3];
    Vec3 readPos;
    Vec3 readScale;
    u32 kind;

    if (gGxState.mAnimTracks[track].mData == NULL) {
        return;
    }
    if (*done == FALSE) {
        ReadAnimTrackNode(out, pos, scale, nodeIndex, track);
        *done = TRUE;
        return;
    }
    ReadAnimTrackNode(readRot, &readPos, &readScale, nodeIndex, track);
    kind = gGxState.mAnimTracks[track].mFlags & 3;
    if (kind == 1) {
        out[0] += AngleDelta((u16) (node->mAngleX << 8), readRot[0]);
        out[1] += AngleDelta((u16) (node->mAngleY << 8), readRot[1]);
        out[2] += AngleDelta((u16) (node->mAngleZ << 8), readRot[2]);
    } else if (kind == 2) {
        if (AngleDistance((u16) (node->mAngleX << 8), readRot[0]) > 0x100 ||
            AngleDistance((u16) (node->mAngleY << 8), readRot[1]) > 0x100 ||
            AngleDistance((u16) (node->mAngleZ << 8), readRot[2]) > 0x100) {
            out[0] = readRot[0];
            out[1] = readRot[1];
            out[2] = readRot[2];
        }
    } else {
        OS_Terminate();
    }
}

// Loads file `file` into track 0 (it stays there), sets the track's frames and weight, reads node `node` into
// rot/pos/scale and shifts pos right by 3.
void ReadAnimFileNode(u16 file, u16 *rot, Vec3 *pos, Vec3 *scale, int frame, int nextFrame, int weight, int node) {
    gGxState.mAnimTracks[0].mNextWeight = weight;
    gGxState.mAnimTracks[0].mNextFrameIndex = nextFrame;
    gGxState.mAnimTracks[0].mFrameIndex = frame;
    gGxState.mAnimTracks[0].mData = FindOrLoadCachedFile(file);
    ReadAnimTrackNode(rot, pos, scale, node, 0);
    if (pos != NULL) {
        pos->x >>= 3;
        pos->y >>= 3;
        pos->z >>= 3;
    }
}

#pragma thumb on
