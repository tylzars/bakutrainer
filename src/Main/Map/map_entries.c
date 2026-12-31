#include <nitro/os.h>
#include <nitro/gx.h>
#include <nitro/mi.h>
#include <Main/Map/map_entries.h>
#include <Main/System/random_angle.h>
#include <Main/System/engine_asm.h>
#include <Main/System/game_math.h>
#include <Main/System/system_init.h>
#include <Main/System/game_util.h>
#include <Main/Graphics/model.h>
#include <Main/Graphics/vram_cache.h>
#include <Main/System/align_util.h>
#include <Main/System/file_loader.h>
#include <Main/clib.h>
#include <registers.h>

#define MAP_AREA_CELL_LINKS 0xf000
#define MAP_CELL_AREA 0x8000
// Cells of an area of chunk 0x5530: the low ten bits name the object the cell shows (0 = none), the top four bits tell
// which neighbours are connected.
#define MAP_AREA_CELL_OBJECT 0x3ff
// Entries of the cell table of chunk 0x5510: the low 15 bits number the cell block record (0 = none); bit 15 is set for
// a cell in an area of chunk 0x5530.
#define MAP_CELL_BLOCK_MASK 0x7fff
// The stage data file starts with MAP_FILE_MAGIC and MAP_FILE_VERSION. The first chunk follows a 16-byte header.
// A chunk is 16 * n bytes: its first halfword is the chunk key (high byte MAP_CHUNK_TAG), its second halfword n.
#define MAP_FILE_MAGIC 0x4d4d
#define MAP_FILE_VERSION 0x3730
#define MAP_CHUNK_TAG 0x55

// ClassifyMapRectLodCode: the top two bits of the flags select how many limits apply. The result is the low ten bits
// plus the class of the farthest limit the rectangle lies beyond.
#define MAP_LOD_MASK 0xc000
#define MAP_LOD_SHIFT 14
#define MAP_LOD_KEEP 0x3ff
#define MAP_LOD_UNIT 10000
#define MAP_LOD_1 0x8001
#define MAP_LOD_2 0x8002
#define MAP_LOD_3 0x8003

#define MAP_VIEWPORT_FULL 0xbfff0000

// ReadMapRings: the count bits and the top-height flag of a ring's format byte, and the most rings and points it
// unpacks.
#define MAP_RING_POINTS 0x1f
#define MAP_RING_TOP 0x20
#define MAP_RING_MAX 0x80
#define MAP_RING_MAX_POINTS 0x100

static inline void PutTrans(fx32 x, fx32 y, fx32 z) {
    reg_G3X_MTX_TRANS = x;
    reg_G3X_MTX_TRANS = y;
    reg_G3X_MTX_TRANS = z;
}

static inline void PutScale(fx32 x, fx32 y, fx32 z) {
    reg_G3X_MTX_SCALE = x;
    reg_G3X_MTX_SCALE = y;
    reg_G3X_MTX_SCALE = z;
}

// Chunk 0x5513: the number of entries and the entries, sorted by group.
typedef struct MapEntryChunk {
    u8 mGridInfo[8];
    u16 mCount;
    MapEntry mEntries[1];
} MapEntryChunk;

typedef struct MapPoint {
    int x;
    int z;
} MapPoint;

// One polygon of chunk 0x5516. mFirstVertIndex is where its run starts in the vertex index list of chunk 0x5517,
// whose values are MapEntry indices.
typedef struct MapPoly {
    u16 mFirstVertIndex;
    u8 mGroup;
    u8 mKey;
} MapPoly;

// A leaf of the quadtree of chunk 0x5540; the rings follow it. mNoRings set means the cell has no rings. An inner node
// holds the offsets of its four children instead, and its first halfword is never 0.
typedef struct MapRingLeaf {
    u16 mLeafMarker;
    u8 mNoRings;
    u8 mRingCount;
    u8 mPointShift;
    u8 mUnk_05;
    s16 mBaseY;
} MapRingLeaf;

// One area of chunk 0x5530. mCells holds mCellCountX * mCellCountZ halfwords, one per cell: the low ten bits name an
// object, the top four bits tell which neighbours are connected.
typedef struct MapArea {
    u8 mCellCountX;
    u8 mCellCountZ;
    u16 mCellX;
    u16 mCellZ;
    u16 mCells[1];
} MapArea;

static BOOL IsInViewDistance(int x, int z);
static void GetMapEntryPosByGroupKey(u16 group, u16 key, Vec3 *out);
static MapEntry *FindMapEntry(u8 group, u8 key, u8 *count);
static MapEntry *GetMapEntries(void);

#pragma thumb off

// Finds the quadtree leaf of chunk 0x5540 under pos and unpacks its rings. For each ring: its address goes to rings,
// its key to keys, its point count to counts (followed by a 0), and its points to out, scaled down by shift.
// A ring is:
//   - a halfword key;
//   - a byte with the point count (MAP_RING_POINTS) and the point format;
//   - a byte;
//   - the offset of the next ring of the same group (see GetFirstLinkedRing);
//   - the points: x and z offsets from the leaf's corner (bytes, or with format bit 7 halfwords at the next even
//     address); with format bit 6 a bottom height above the leaf's base height; with MAP_RING_TOP a top height above
//     the bottom.
static void ReadMapRings(Vec3 *pos, MapRingPoint *out, u8 *counts, u16 *keys, u16 **rings, int shift) {
    int total;
    int ringCount;
    int npts;
    int nodeDepth;
    u16 *base;
    int nodeWidth;
    int i;
    MapRingLeaf *leaf;
    u16 *node;
    int cornerZ;
    int cornerX;
    u8 *data;

    base = GetMapChunk(MAP_CHUNK_RINGS);
    cornerX = 0;
    nodeWidth = gMapState.mCamera.mCellCountX * gMapState.mCamera.mCellSize;
    nodeDepth = gMapState.mCamera.mCellCountZ * gMapState.mCamera.mCellSize;
    node = base;
    cornerZ = 0;
    total = 0;
    ringCount = 0;

    if (base == NULL) {
        OS_Terminate();
    }
    while (node[0] != 0) {
        int idx = 0;
        nodeWidth >>= 1;
        nodeDepth >>= 1;
        if (pos->z > cornerZ + nodeDepth) {
            cornerZ += nodeDepth;
            idx = 2;
        }
        if (pos->x > cornerX + nodeWidth) {
            cornerX += nodeWidth;
            idx++;
        }
        node = base + node[idx];
    }
    leaf = (MapRingLeaf *) node;
    if (leaf->mNoRings != 0) {
        return;
    }
    data = (u8 *) (leaf + 1);
    i = leaf->mRingCount;
    while (i-- != 0) {
        npts = data[2] & MAP_RING_POINTS;
        if (++ringCount >= MAP_RING_MAX) {
            OS_Terminate();
        }
        *rings++ = (u16 *) data;
        *keys++ = *(u16 *) data;
        counts[0] = npts;
        *++counts = 0;
        total += npts;
        if (total > MAP_RING_MAX_POINTS) {
            OS_Terminate();
        }
        switch ((data[2] >> 6) + ((data[2] & MAP_RING_TOP) >> 3)) {
            case 0:
                data += 6;
                while (npts-- != 0) {
                    out->x = (cornerX + (((s8 *) data)[0] << leaf->mPointShift)) >> shift;
                    out->z = (cornerZ + (((s8 *) data)[1] << leaf->mPointShift)) >> shift;
                    out->mBottomY = leaf->mBaseY >> shift;
                    out->mTopY = 0;
                    data += 2;
                    out++;
                }
                break;
            case 1:
                data += 6;
                while (npts-- != 0) {
                    out->x = (cornerX + (((s8 *) data)[0] << leaf->mPointShift)) >> shift;
                    out->z = (cornerZ + (((s8 *) data)[1] << leaf->mPointShift)) >> shift;
                    out->mBottomY = ((leaf->mBaseY + data[2]) << leaf->mPointShift) >> shift;
                    out->mTopY = 0;
                    data += 3;
                    out++;
                }
                break;
            case 2:
                data = AlignPtrUp2(data + 6);
                while (npts-- != 0) {
                    out->x = (cornerX + (((s16 *) data)[0] << leaf->mPointShift)) >> shift;
                    out->z = (cornerZ + (((s16 *) data)[1] << leaf->mPointShift)) >> shift;
                    out->mBottomY = leaf->mBaseY >> shift;
                    out->mTopY = 0;
                    data += 4;
                    out++;
                }
                break;
            case 3:
                data = AlignPtrUp2(data + 6);
                while (npts-- != 0) {
                    out->x = (cornerX + (((s16 *) data)[0] << leaf->mPointShift)) >> shift;
                    out->z = (cornerZ + (((s16 *) data)[1] << leaf->mPointShift)) >> shift;
                    out->mBottomY = ((leaf->mBaseY + ((u16 *) data)[2]) << leaf->mPointShift) >> shift;
                    out->mTopY = 0;
                    data += 6;
                    out++;
                }
                break;
            case 4:
                data += 6;
                while (npts-- != 0) {
                    out->x = (cornerX + (((s8 *) data)[0] << leaf->mPointShift)) >> shift;
                    out->z = (cornerZ + (((s8 *) data)[1] << leaf->mPointShift)) >> shift;
                    out->mBottomY = leaf->mBaseY >> shift;
                    out->mTopY = out->mBottomY + ((((s8 *) data)[2] << leaf->mPointShift) >> shift);
                    data += 3;
                    out++;
                }
                break;
            case 5:
                data += 6;
                while (npts-- != 0) {
                    out->x = (cornerX + (((s8 *) data)[0] << leaf->mPointShift)) >> shift;
                    out->z = (cornerZ + (((s8 *) data)[1] << leaf->mPointShift)) >> shift;
                    out->mBottomY = ((leaf->mBaseY + data[2]) << leaf->mPointShift) >> shift;
                    out->mTopY = out->mBottomY + ((data[3] << leaf->mPointShift) >> shift);
                    data += 4;
                    out++;
                }
                break;
            case 6:
                data = AlignPtrUp2(data + 6);
                while (npts-- != 0) {
                    out->x = (cornerX + (((s16 *) data)[0] << leaf->mPointShift)) >> shift;
                    out->z = (cornerZ + (((s16 *) data)[1] << leaf->mPointShift)) >> shift;
                    out->mBottomY = leaf->mBaseY >> shift;
                    out->mTopY = out->mBottomY + ((((s16 *) data)[2] << leaf->mPointShift) >> shift);
                    data += 6;
                    out++;
                }
                break;
            case 7:
                data = AlignPtrUp2(data + 6);
                while (npts-- != 0) {
                    out->x = (cornerX + (((s16 *) data)[0] << leaf->mPointShift)) >> shift;
                    out->z = (cornerZ + (((s16 *) data)[1] << leaf->mPointShift)) >> shift;
                    out->mBottomY = ((leaf->mBaseY + ((u16 *) data)[2]) << leaf->mPointShift) >> shift;
                    out->mTopY = out->mBottomY + ((((u16 *) data)[3] << leaf->mPointShift) >> shift);
                    data += 8;
                    out++;
                }
                break;
        }
    }
}

// Collects the ring segments of the quadtree leaf under pos whose key has a bit of any and none of none. Keeps those
// whose nearest point to pos lies within half of radius (squared distances, in units of 512) and, if the segment has
// a top height, whose height range overlaps pos.y + bottom .. pos.y + top. The camera records the nearest one.
// Returns 0 when nothing was found, else the MAP_RING_* result.
// Matching: atEnd and the block-local end are u8, and atEnd is set after best. An int end adds a mask when it is
// or-ed into atEnd; an int atEnd or an earlier init reorders the stack stores.
u32 FindNearestRingSegment(Vec3 *pos, int radius, int top, int bottom, u16 any, u16 none) {
    MapRingPoint pts[MAP_RING_MAX_POINTS];
    u8 counts[MAP_RING_MAX];
    u16 keys[MAP_RING_MAX];
    u16 *rings[MAP_RING_MAX];
    MapRingPoint nearest;
    int limit;
    s32 pz;
    s32 px;
    int i;
    int base;
    u8 hits;
    u8 tie;
    u32 result;
    u8 atEnd;
    u32 best;
    s16 y;
    int k;

    hits = 0;
    limit = radius * radius / 4;
    tie = FALSE;
    result = 0;
    best = -1;
    atEnd = FALSE;
    counts[0] = 0;
    ReadMapRings(pos, pts, counts, keys, rings, 9);
    i = 0;
    px = pos->x;
    pz = pos->z;
    y = pos->y >> 9;
    base = 0;
    while (counts[i] != 0) {
        if ((keys[i] & any) != 0 && (keys[i] & none) == 0) {
            for (k = 0; k < counts[i] - 1; k++) {
                int along;
                int shift;
                s32 dx;
                s32 dz;
                MapRingPoint *next;
                MapRingPoint *cur;
                int len2;
                u8 end;
                s32 ax;
                s32 az;
                s16 dh;
                s16 dh2;
                u32 dist;
                int frac;
                int j;

                j = base + k;
                end = FALSE;
                cur = &pts[j];
                next = &pts[j + 1];
                dx = next->x - cur->x;
                ax = (px >> 9) - cur->x;
                dh = next->mBottomY - cur->mBottomY;
                az = (pz >> 9) - cur->z;
                dz = next->z - cur->z;
                dh2 = next->mTopY - cur->mTopY;
                along = ax * dx + az * dz;

                if (along <= 0) {
                    nearest.x = cur->x;
                    nearest.z = cur->z;
                    nearest.mBottomY = cur->mBottomY;
                    nearest.mTopY = cur->mTopY;
                    end = TRUE;
                } else {
                    len2 = dx * dx + dz * dz;
                    if (len2 <= along) {
                        nearest.x = next->x;
                        nearest.mBottomY = next->mBottomY;
                        nearest.z = next->z;
                        nearest.mTopY = next->mTopY;
                        end = TRUE;
                    } else {
                        shift = LeadingZeroCount(along) - 1;
                        if (shift < 9) {
                            frac = (along << shift) / (len2 >> (9 - shift));
                            shift = 9;
                        } else {
                            frac = (along << shift) / len2;
                        }
                        nearest.x = cur->x + ((frac * dx) >> shift);
                        nearest.mBottomY = cur->mBottomY + ((frac * dh) >> shift);
                        nearest.z = cur->z + ((frac * dz) >> shift);
                        nearest.mTopY = cur->mTopY + ((frac * dh2) >> shift);
                    }
                }
                dist = LengthSquared2d(nearest.x - (px >> 9), nearest.z - (pz >> 9));
                if (dist < limit) {
                    if (nearest.mTopY == 0 || (bottom + y < nearest.mTopY && top + y > nearest.mBottomY)) {
                        atEnd |= end;
                        hits++;
                        if (dist < best) {
                            best = dist;
                            gMapState.mCamera.mNearestRing = rings[i];
                            result = (i << 8) + k + MAP_RING_HIT;
                            gMapState.mCamera.mNearestDistSq = dist;
                            gMapState.mCamera.mNearestRingKey = keys[i];
                            gMapState.mCamera.mNearestSegmentStart = *cur;
                            gMapState.mCamera.mNearestSegmentEnd = *next;
                            gMapState.mCamera.mNearestPoint = nearest;
                        } else if (dist == best) {
                            tie = TRUE;
                        }
                    }
                }
            }
        }
        base += counts[i++];
    }
    if (atEnd != 0) {
        result |= MAP_RING_AT_END;
    }
    if (hits > 1) {
        result |= MAP_RING_SEVERAL;
    }
    if (tie != 0) {
        result |= MAP_RING_TIE;
    }
    return result;
}

#pragma thumb on

// Returns the lowest address among the nodes of the ring of chunk 0x5540 that ringNode belongs to (each node's
// halfword at 4 is the offset of the next node).
void *GetFirstLinkedRing(void *ringNode) {
    u16 *cur = ringNode;
    u16 *base = GetMapChunk(MAP_CHUNK_RINGS);
    u16 *start = cur;
    u16 *min = cur;

    do {
        if (min > cur) {
            min = cur;
        }
        cur = base + cur[2];
    } while (cur != start);
    return min;
}

// Walks the same ring from entry, replacing each node's first halfword with (value & mask) | bits; returns the
// number of nodes.
int SetLinkedRingKeys(u16 *entry, u16 mask, u16 bits) {
    u16 *base = GetMapChunk(MAP_CHUNK_RINGS);
    u16 *start = entry;
    int count = 0;

    do {
        count++;
        entry[0] = (entry[0] & mask) | bits;
        entry = base + entry[2];
    } while (entry != start);
    return count;
}

// 1 when (x, z) is within the view radius of the camera position.
static BOOL IsInViewDistance(int x, int z) {
    int dx = (gMapState.mCamera.mPos.x - x) / 0x1000;
    int dz = (gMapState.mCamera.mPos.z - z) / 0x1000;
    u32 radius = (u32) gMapState.mCamera.mView.mViewDistance >> 12;

    if ((u32) (dx * dx + dz * dz) <= radius * radius) {
        return TRUE;
    }
    return FALSE;
}

// Tests a box around pos, scaled by scaleX, scaleY and scaleZ, against the view volume; 1 when any part is visible.
BOOL IsBoxInView(Vec3 *pos, int scaleX, int scaleY, int scaleZ) {
    u32 result;
    s16 box[6];

    if (IsInViewDistance(pos->x, pos->z) == 0) {
        return FALSE;
    }
    if (gMapState.mCamera.mView.mViewKind != VIEW_KIND_CAMERA) {
        SetupCameraViewEx(FALSE);
    }
    reg_G3X_MTX_MODE = 2;
    G3_LoadMtx43(&gMapState.mViewMtx);
    box[0] = -256;
    box[1] = 0;
    box[2] = -256;
    box[3] = 0x200;
    box[4] = 0x200;
    box[5] = 0x200;
    PutTrans(pos->x, pos->y, pos->z);
    PutScale(scaleX << 2, scaleY << 2, scaleZ << 2);
    reg_G3X_BEGIN_VTXS = 0;
    reg_G3X_END_VTXS = 0;
    reg_G3X_BOX_TEST = *(u32 *) &box[0];
    reg_G3X_BOX_TEST = *(u32 *) &box[2];
    reg_G3X_BOX_TEST = *(u32 *) &box[4];
    while (G3X_GetBoxTestResult(&result) != 0) {
    }
    if (result != 0) {
        return TRUE;
    }
    return FALSE;
}

// 1 when the map cell under (x, z) is marked in the first bit set, or lies in a rectangle of chunk 0x5530 whose
// bit in the second set is marked.
BOOL IsMapCellMarkedInViewDistance(s32 x, s32 z) {
    u32 cellSize = gMapState.mCamera.mCellSize;
    s32 cx = x / cellSize;
    s32 cz = z / cellSize;
    u16 *cells;
    u16 blockNumber;
    u8 *areaChunk;
    u8 *area;
    int remaining;
    int count;

    if (IsInViewDistance(x, z) == 0) {
        return FALSE;
    }
    cells = GetMapCellChunk();
    blockNumber = cells[cx + cz * gMapState.mCamera.mCellCountX] & MAP_CELL_BLOCK_MASK;
    if (blockNumber != 0) {
        if (gMapState.mBlockMarks[blockNumber >> 5] & (1 << (blockNumber & 0x1f))) {
            return TRUE;
        }
    }
    areaChunk = GetMapChunk(MAP_CHUNK_AREAS);
    if (areaChunk == NULL) {
        return FALSE;
    }
    count = areaChunk[0];
    area = areaChunk + 2;
    remaining = count - 1;
    if (count != 0) {
        do {
            int countX = area[0];
            int countZ = area[1];
            int areaCellX = *(u16 *) (area + 2);
            int areaCellZ = *(u16 *) (area + 4);

            if (cx >= areaCellX && cx < areaCellX + countX && cz >= areaCellZ && cz < areaCellZ + countZ) {
                u32 idx;
                u32 shift;

                cz -= areaCellZ;
                cx -= areaCellX;
                shift = 32 - LeadingZeroCount(countX);
                idx = cx + (cz << shift);
                if (gMapState.mAreaMarks[idx >> 5] & (1 << (idx & 0x1f))) {
                    return TRUE;
                }
                return FALSE;
            }
            area += countX * countZ * 2 + 6;
        } while (remaining-- != 0);
    }
    return FALSE;
}

// Returns the data of the chunk with key id, or NULL when the file has none. Loads it when mMapData is NULL or does
// not start with MAP_FILE_MAGIC, and then also refreshes the cell record offsets in mView.mCellRecOffsets. Clears the
// 20 records when the data pointer differs from the one seen last (mSeenMapData).
#pragma thumb off
void *GetMapChunk(u32 id) {
    u16 *cursor = gMapState.mCamera.mMapData;
    int chunkKey;

    if (cursor == NULL || cursor[0] != MAP_FILE_MAGIC) {
        cursor = FindOrLoadCachedFile(gMapState.mCamera.mMapFile);
        gMapState.mCamera.mMapData = cursor;
        gMapState.mCamera.mView.mCellRecOffsets = GetMapChunk(MAP_CHUNK_CELL_REC_OFFSETS);
    }
    if (gMapState.mCamera.mSeenMapData != gMapState.mCamera.mMapData) {
        gMapState.mCamera.mSeenMapData = gMapState.mCamera.mMapData;
        ClearMapRecords(FALSE);
    }
    if (cursor[0] != MAP_FILE_MAGIC) {
        OS_Terminate();
    }
    if (cursor[1] != MAP_FILE_VERSION) {
        OS_Terminate();
    }
    cursor += 8;
    chunkKey = *cursor;
    while (chunkKey != id) {
        if ((chunkKey >> 8) != MAP_CHUNK_TAG) {
            return NULL;
        }
        cursor += cursor[1] * 8;
        chunkKey = *cursor;
    }
    return cursor + 2;
}
#pragma thumb on

s32 GetMapEntryX(MapEntry *entry) {
    return entry->mX[0] + (entry->mX[1] << 16);
}

s32 GetMapEntryY(MapEntry *entry) {
    return entry->mY[0] + (entry->mY[1] << 16);
}

s32 GetMapEntryZ(MapEntry *entry) {
    return entry->mZ[0] + (entry->mZ[1] << 16);
}

u16 GetMapEntryAngle(MapEntry *entry) {
    return entry->mAngleHigh << 8;
}

// Position of the entry with id (group in the high byte, key in the low byte) in chunk 0x5513.
void GetMapEntryPosById(u32 id, Vec3 *out) {
    if (id & 0xffff0000) {
        OS_Terminate();
    }
    GetMapEntryPosByGroupKey(id >> 8, id & 0xff, out);
}

static void GetMapEntryPosByGroupKey(u16 group, u16 key, Vec3 *out) {
    MapEntry *entry = FindMapEntry(group, key, NULL);

    out->x = GetMapEntryX(entry);
    out->y = GetMapEntryY(entry);
    out->z = GetMapEntryZ(entry);
}

// Position (and flags, when asked for) of the index'th entry of chunk 0x5513.
void GetMapEntryPosByIndex(u32 index, Vec3 *pos, u8 *flags) {
    MapEntry *entry = GetMapEntries() + index;

    pos->x = GetMapEntryX(entry);
    pos->y = GetMapEntryY(entry);
    pos->z = GetMapEntryZ(entry);
    if (flags != NULL) {
        *flags = entry->mAngleHigh;
    }
}

// The entry of chunk 0x5513 with id (group in the high byte, key in the low byte); *count receives the number of
// entries when given.
MapEntry *GetMapEntry(u32 entryId, u8 *count) {
    if (entryId & 0xffff0000) {
        OS_Terminate();
    }
    return FindMapEntry(entryId >> 8, entryId, count);
}

static MapEntry *FindMapEntry(u8 group, u8 key, u8 *count) {
    MapEntryChunk *chunk = GetMapChunk(MAP_CHUNK_ENTRIES);
    MapEntry *entry;
    int i;
    int entryCount;

    if (chunk == NULL) {
        OS_Terminate();
    }
    entry = chunk->mEntries;
    if (count != NULL) {
        *count = chunk->mCount;
    }
    entryCount = chunk->mCount;
    for (i = 0; i < entryCount; i++) {
        if (entry->mGroup > group) {
            break;
        }
        if (entry->mGroup == group && entry->mKey == key) {
            return entry;
        }
        entry++;
    }
    return NULL;
}

// 1 when pos lies on the inner side of every edge of one polygon that FindMapPolys selects for (group, key). Only
// consecutive vertices form edges: the last vertex is not joined back to the first.
BOOL IsPosInMapPoly(int group, int key, Vec3 *pos) {
    MapEntry *entries;
    u16 *verts;
    u32 j;
    u16 keys[48];
    u32 nverts;
    MapPoint vertex;
    MapPoint prevVertex;
    u32 count;
    u32 i;
    int px;
    int pz;

    entries = GetMapEntries();
    count = FindMapPolys(group, key, keys, 0x30);
    px = pos->x >> 12;
    pz = pos->z >> 12;
    for (i = 0; i < count; i++) {
        verts = FindMapPolyVerts(keys[i] >> 8, keys[i] & 0xff, &nverts);
        if (nverts < 3) {
            continue;
        }
        vertex.x = GetMapEntryX(entries + verts[0]) >> 12;
        vertex.z = GetMapEntryZ(entries + verts[0]) >> 12;
        verts++;
        for (j = 1; j < nverts; verts++, j++) {
            prevVertex = vertex;
            vertex.x = GetMapEntryX(entries + verts[0]) >> 12;
            vertex.z = GetMapEntryZ(entries + verts[0]) >> 12;
            if (Cross2d(prevVertex.x, prevVertex.z, vertex.x, vertex.z, px, pz) > 0) {
                break;
            }
        }
        if (j == nverts) {
            return TRUE;
        }
    }
    return FALSE;
}

static MapEntry *GetMapEntries(void) {
    MapEntryChunk *chunk = GetMapChunk(MAP_CHUNK_ENTRIES);

    return chunk->mEntries;
}

// The polygon with this group and key (-1 matches any). A missing chunk also gives NULL. A match also stores its group
// and key in mCamera.mLastPolyGroup and mLastPolyKey, which nothing reads.
u16 *FindMapPolyVerts(int group, int key, u32 *count) {
    MapPoly *poly = GetMapChunk(MAP_CHUNK_POLYS);
    u16 remaining;

    if (poly != NULL) {
        for (remaining = (((u16 *) poly)[-1] * 16 - 4) >> 2; remaining != 0; remaining--, poly++) {
            if (group != -1 && poly->mGroup > group) {
                if (count != NULL) {
                    *count = 0;
                }
                return NULL;
            }
            if ((group == -1 || poly->mGroup == group) && (key == -1 || poly->mKey == key)) {
                gMapState.mCamera.mLastPolyGroup = poly->mGroup;
                gMapState.mCamera.mLastPolyKey = poly->mKey;
                if (count != NULL) {
                    *count = poly[1].mFirstVertIndex - poly->mFirstVertIndex;
                }
                return (u16 *) GetMapChunk(MAP_CHUNK_POLY_VERTS) + poly->mFirstVertIndex;
            }
        }
    }
    return NULL;
}

// Stores the group and key of up to max polygons matching (group, key) (-1 matches any) in out; returns how many.
u32 FindMapPolys(int group, int key, u16 *out, u32 max) {
    MapPoly *poly = GetMapChunk(MAP_CHUNK_POLYS);
    u32 remaining;
    u32 found = 0;

    if (poly != NULL) {
        for (remaining = (u32) (((u16 *) poly)[-1] * 16 - 4) >> 2;
             remaining != 0 && (group == -1 || poly->mGroup <= group); poly++, remaining--) {
            if ((group == -1 || poly->mGroup == group) && (key == -1 || poly->mKey == key)) {
                *out = (poly->mGroup << 8) | poly->mKey;
                found++;
                out++;
                if (found >= max) {
                    break;
                }
            }
        }
    }
    return found;
}

// Replaces the pair table with an empty one of count entries (when count is not 0) and marks it sorted, so
// FindMapPairValueOrKey skips the sort.
void AllocMapPairs(u16 count) {
    if (count != 0) {
        if (gMapState.mPairs != NULL) {
            Free(&gMapState.mPairs);
        }
        gMapState.mPairs = Alloc(count * 4);
        gMapState.mPairCount = 0;
        gMapState.mPairAllocCount = count;
        gMapState.mPairsSorted = TRUE;
        gMapState.mPairsOff = FALSE;
    }
}

// The squared distance from the camera's map position to the rectangle at (x, z) of cellCountX by cellCountZ cells,
// in units of 512 (only cellCountX and cellCountZ are in cells); 0 when the position lies inside.
u32 GetCameraRectDistSq(int x, int z, int cellCountX, int cellCountZ) {
    u32 cellSize = gMapState.mCamera.mCellSize;
    int cw = cellSize * cellCountX;
    int ch = cellSize * cellCountZ;
    int cx = gMapState.mCamera.mPos.x;

    if (cx < x) {
        int cz = gMapState.mCamera.mPos.z;
        if (cz >= z) {
            z += ch;
            if (cz < z) {
                z = cz;
            }
        }
    } else if (cx < x + cw) {
        int cz = gMapState.mCamera.mPos.z;
        if (cz < z) {
            x = cx;
        } else {
            z += ch;
            if (cz < z) {
                return 0;
            }
            x = cx;
        }
    } else {
        int cz = gMapState.mCamera.mPos.z;
        x += cw;
        if (cz >= z) {
            z += ch;
            if (cz < z) {
                z = cz;
            }
        }
    }
    return LengthSquared2d((x - cx) / 512, (z - gMapState.mCamera.mPos.z) / 512);
}

// Classifies the rectangle's distance from the camera against the squared limits, which are rebuilt when the camera's
// mViewDistance changed. Returns the low ten bits of flags plus a class, or just the low bits when the rectangle is
// inside.
u32 ClassifyMapRectLodCode(u32 flags, int x, int z, int cellCountX, int cellCountZ) {
    if (flags & MAP_LOD_MASK) {
        u32 distSq;
        u32 code;
        int i;
        int base;
        int progress;
        int limitIndex;
        MapState *mapState = &gMapState;

        if (gMapState.mLimitViewDistance != gMapState.mCamera.mView.mViewDistance) {
            base = (gMapState.mLodScale * 5 * 256) / 256 - 256;
            limitIndex = 0;
            progress = 0;
            for (i = 0; i < 3; i++) {
                int limit;
                int viewScale;
                progress += 256;
                limit = InterpolateQuadratic(0, 0x400, base, progress);
                viewScale = ((u32) gMapState.mCamera.mView.mViewDistance >> 6) * 41 >> 15;
                limit = limit * viewScale / 1024;
                mapState->mLodLimitsSq[limitIndex++] = limit * limit;
            }
            gMapState.mLimitViewDistance = gMapState.mCamera.mView.mViewDistance;
        }
        distSq = GetCameraRectDistSq(x, z, cellCountX, cellCountZ);
        if (distSq == 0) {
            return flags & MAP_LOD_KEEP;
        }
        code = 0;
        switch (flags >> MAP_LOD_SHIFT) {
            case 1:
                if (distSq > MAP_LOD_UNIT * gMapState.mLodLimitsSq[0]) {
                    code = MAP_LOD_1;
                }
                break;
            case 2:
                if (distSq > MAP_LOD_UNIT * gMapState.mLodLimitsSq[1]) {
                    code = MAP_LOD_2;
                } else if (distSq > MAP_LOD_UNIT * gMapState.mLodLimitsSq[0]) {
                    code = MAP_LOD_1;
                }
                break;
            case 3:
                if (distSq > MAP_LOD_UNIT * gMapState.mLodLimitsSq[2]) {
                    code = MAP_LOD_3;
                } else if (distSq > MAP_LOD_UNIT * gMapState.mLodLimitsSq[1]) {
                    code = MAP_LOD_2;
                } else if (distSq > MAP_LOD_UNIT * gMapState.mLodLimitsSq[0]) {
                    code = MAP_LOD_1;
                }
                break;
        }
        return (flags & MAP_LOD_KEEP) + code;
    }
    return flags;
}

u32 FindMapPairValueOrKey(u32 key) {
    if (gMapState.mPairsOff == FALSE && gMapState.mPairCount != 0) {
        if (gMapState.mPairsSorted == FALSE) {
            MapPair *pairs;
            int gap;

            pairs = gMapState.mPairs;
            gap = 1 << (31 - LeadingZeroCount(gMapState.mPairCount));
            do {
                int i;
                for (i = 0; i < gMapState.mPairCount - gap; i++) {
                    int j;
                    for (j = i; j >= 0 && pairs[j].mKey > pairs[j + gap].mKey; j -= gap) {
                        MapPair tmp = pairs[j];
                        pairs[j] = pairs[j + gap];
                        pairs[j + gap] = tmp;
                    }
                }
                gap >>= 1;
            } while (gap > 0);
            while (gMapState.mPairCount != 0 && pairs[gMapState.mPairCount - 1].mKey == 0xffff) {
                gMapState.mPairCount--;
            }
            gMapState.mPairStep = 1 << (31 - LeadingZeroCount(gMapState.mPairCount));
            gMapState.mPairsSorted = TRUE;
        }
        {
            int count;
            MapPair *pairs;
            int step;
            int pos;

            step = gMapState.mPairStep;
            count = gMapState.mPairCount;
            pairs = gMapState.mPairs;
            pos = 0;
            do {
                while (pos + step < count && pairs[pos + step].mKey <= key) {
                    pos += step;
                }
                step >>= 1;
            } while (step != 0);
            if (key == pairs[pos].mKey) {
                return pairs[pos].mValue;
            }
        }
    }
    return key;
}

// Starts the map: initialises with mapFile, cameraModelFile, markerFileBase and pairAllocCount and stores the camera's
// two halfwords mModelFileBase and mAnimIdBase.
void SetupMap(u16 mapFile, u16 cameraModelFile, u16 markerFileBase, u16 pairAllocCount, u16 modelFileBase,
              u16 animIdBase) {
    ResetMap(mapFile, cameraModelFile, markerFileBase, pairAllocCount);
    gMapState.mCamera.mModelFileBase = modelFileBase;
    gMapState.mCamera.mAnimIdBase = animIdBase;
}

// Resets the map object and the camera for a new stage, sets up the 3D display and loads the buffers and the two
// camera positions from the stage data.
void ResetMap(u16 mapFile, u16 cameraModelFile, u16 markerFileBase, u16 count) {
    u16 *hdr;
    u16 *offsets;
    MapEntry *entry;

    ReleaseMap();
    gMapState.mCamera.mMapData = NULL;
    gMapState.mCamera.mSeenMapData = NULL;
    gMapState.mCamera.mMapFile = mapFile;
    gMapState.mCamera.mCameraModelFile = cameraModelFile;
    gMapState.mCamera.mMarkerFileBase = markerFileBase;
    *(vu32 *) 0x04000060 &= ~0x20;
    reg_GX_DISP3DCNT &= ~0x3002;
    reg_G2_BLDCNT = 0;
    reg_GX_DISP3DCNT = (reg_GX_DISP3DCNT & ~0x3000) | 0x10;
    reg_G3_SWAP_BUFFERS = 0;
    G3X_SetClearColor(0, 0x1f, 0x7fff, 0, 0);
    reg_G3X_VIEWPORT = MAP_VIEWPORT_FULL;
    GX_SetGraphicsMode(1, 4, 1);
    reg_GX_DISPCNT = (reg_GX_DISPCNT & ~0x1f00) | 0x1100;
    reg_G2_BG0CNT = (reg_G2_BG0CNT & ~3) | 1;
    hdr = GetMapChunk(MAP_CHUNK_ENTRIES);
    if (hdr == NULL) {
        OS_Terminate();
    }
    gMapState.mCamera.mCellCountX = hdr[0];
    gMapState.mCamera.mCellCountZ = hdr[1];
    gMapState.mCamera.mCellSize = (hdr[3] << 16) + hdr[2];
    offsets = GetMapChunk(MAP_CHUNK_CELL_REC_OFFSETS);
    gMapState.mCamera.mView.mCellRecOffsets = offsets;
    gMapState.mBlockMarksSize = (((offsets[-1] * 8) / 8 + 16) & ~3);
    gMapState.mBlockMarks = Alloc(gMapState.mBlockMarksSize);
    gMapState.mAreaMarks = Alloc(0x400);
    gMapState.mMarkers = Alloc(0x1200);
    gMapState.mCells = Alloc(0x9c40);
    gMapState.mCamera.mView.mHeading = 0;
    entry = GetMapEntry(0, NULL);
    if (entry != NULL) {
        gMapState.mCamera.mMotion.mPosBlendPoint.x = GetMapEntryX(entry);
        gMapState.mCamera.mMotion.mPosBlendPoint.y = GetMapEntryY(entry);
        gMapState.mCamera.mMotion.mPosBlendPoint.z = GetMapEntryZ(entry);
    } else {
        gMapState.mCamera.mMotion.mPosBlendPoint.x = 0x32000;
        gMapState.mCamera.mMotion.mPosBlendPoint.y = 0x32000 >> 2;
        gMapState.mCamera.mMotion.mPosBlendPoint.z = 0x32000;
    }
    gMapState.mCamera.mView.mPosMode = 1;
    gMapState.mCamera.mMotion.mPosBlendStart = gMapState.mCamera.mMotion.mPosBlendPoint;
    entry = GetMapEntry(1, NULL);
    if (entry != NULL) {
        gMapState.mCamera.mMotion.mLookAtBlendPoint.x = GetMapEntryX(entry);
        gMapState.mCamera.mMotion.mLookAtBlendPoint.y = GetMapEntryY(entry);
        gMapState.mCamera.mMotion.mLookAtBlendPoint.z = GetMapEntryZ(entry);
    } else {
        gMapState.mCamera.mMotion.mLookAtBlendPoint.x = 0x4b000;
        gMapState.mCamera.mMotion.mLookAtBlendPoint.y = 0x19000;
        gMapState.mCamera.mMotion.mLookAtBlendPoint.z = 0x4b000;
    }
    gMapState.mCamera.mView.mLookAtMode = 8;
    gMapState.mCamera.mView.mLookAtBlendEnd = gMapState.mCamera.mMotion.mLookAtBlendPoint;
    gMapState.mMarkerFilter = 0;
    gMapState.mCamera.mView.mDrawLimit = 0x190;
    gMapState.mCamera.mView.mLookAtRestartDist = 0x3c00;
    gMapState.mCamera.mView.mPosFrameCount = 1;
    gMapState.mCamera.mView.mFieldOfViewFrameCount[0] = 4;
    gMapState.mCamera.mView.mPosFrames = 0;
    gMapState.mCamera.mView.mFieldOfViewFrames = 0;
    gMapState.mCamera.mView.mFieldOfViewFrameCount[1] = 0;
    gMapState.mCamera.mView.mFieldOfViewAngle = 0xe38;
    gMapState.mCamera.mView.mFieldOfViewStart = gMapState.mCamera.mView.mFieldOfViewAngle;
    gMapState.mCamera.mView.mFieldOfViewGoal = gMapState.mCamera.mView.mFieldOfViewAngle;
    gMapState.mCamera.mUp.x = 1;
    gMapState.mCamera.mUp.y = 0x1000;
    gMapState.mCamera.mUp.z = 0;
    gMapState.mCamera.mPos.x = gMapState.mCamera.mMotion.mPosBlendPoint.x;
    gMapState.mCamera.mPos.y = gMapState.mCamera.mMotion.mPosBlendPoint.y;
    gMapState.mCamera.mPos.z = gMapState.mCamera.mMotion.mPosBlendPoint.z;
    gMapState.mCamera.mLookAt.x = gMapState.mCamera.mMotion.mLookAtBlendPoint.x;
    gMapState.mCamera.mLookAt.y = gMapState.mCamera.mMotion.mLookAtBlendPoint.y;
    gMapState.mCamera.mLookAt.z = gMapState.mCamera.mMotion.mLookAtBlendPoint.z;
    gMapState.mCamera.mView.mFogColor = 0;
    gMapState.mCamera.mView.mFogUnscaled[0] = 0;
    gMapState.mCamera.mView.mViewDistance = 0x1f4000;
    gMapState.mCamera.mView.mFogTable = NULL;
    gMapState.mLimitViewDistance = -1;
    gMapState.mLodScale = 0x80;
    gMapState.mCamera.mActionCallback = NULL;
    AllocMapPairs(count);
    gMapState.mCamera.mView.mMarkerAnimOff = FALSE;
    gMapState.mCamera.mView.mSkipObjects = FALSE;
    gMapState.mCamera.mUnk_5b_1 = 0;
    gSystemState.mFlags &= ~0x10000;
}

void ReleaseMap(void) {
    gMapState.mPairCount = 0;
    ClearMapRecords(TRUE);
    Free(&gMapState.mPairs);
    Free(&gMapState.mBlockMarks);
    Free(&gMapState.mAreaMarks);
    Free(&gMapState.mMarkers);
    Free(&gMapState.mCells);
}

u16 *GetMapCellChunk(void) {
    u16 *cells = GetMapChunk(MAP_CHUNK_CELLS);

    if (cells == NULL) {
        OS_Terminate();
    }
    return cells;
}

// Runs the actions of the object's definition. Each halfword (kind in the top bit, a 6-bit action and a 6-bit
// animation) may call the camera's callback and picks the animation to show; the animation starts when it changed.
// DrawMap zeroes the camera's mActionMask before it runs the lists, so in this build only halfwords with
// action 0x3f pick an animation.
void RunMapRecordActions(MapRecord *rec) {
    u16 anim = 0x3f;
    int kind = 0;
    int i = 0;

    for (; i < rec->mDef->mActionCount; i++) {
        int actionWord = rec->mDef->mActions[i];
        int action = actionWord & 0x3f;
        u16 animNum = (actionWord >> 6) & 0x3f;

        if (actionWord >> 15) {
            if (gMapState.mCamera.mActionCallback == NULL) {
                OS_Terminate();
            }
            gMapState.mCamera.mActionCallback(action, rec, (u16) (animNum + gMapState.mCamera.mAnimIdBase));
        }
        if (action == 0x3f || (gMapState.mCamera.mActionMask & (1 << action))) {
            anim = animNum;
            kind = (rec->mDef->mActions[i] >> 12) & 7;
        }
    }
    if (anim != 0x3f) {
        anim += gMapState.mCamera.mAnimIdBase;
    } else {
        anim = 0;
    }
    if (rec->mAnimId != anim) {
        if (rec->mAnimEnded == TRUE || rec->mAnimId == 0) {
            StartModel(rec->mModel, rec->mModelFile, anim, 2, 0);
        }
    }
    if (rec->mAnimEnded == TRUE) {
        switch (kind) {
            case 1:
                rec->mAnimPlayFrames--;
                rec->mReachedStep = TRUE;
                rec->mSkipPosBlend = TRUE;
                break;
            case 2:
                rec->mHidden = TRUE;
                break;
            case 3:
                break;
        }
    }
}

// Handles the object definition list at objs: for each definition, finds the object already placed for it or places
// a new one from its map entry, and runs the definition's actions.
void PlaceAndDrawMapObjList(u8 *objs) {
    int remaining = *objs++;
    MapRecord *rec;
    MapRecord *fresh = NULL;
    int i;

    while (remaining-- != 0) {
        MapObjDef *def = (MapObjDef *) objs;

        for (i = 0; i < MAP_RECORDS; i++) {
            rec = &gMapState.mRecords[i];
            if (rec->mDef == def) {
                break;
            }
        }
        if (i == MAP_RECORDS) {
            MapEntryChunk *chunk = GetMapChunk(MAP_CHUNK_ENTRIES);
            MapEntry *entries = chunk->mEntries;
            MapRecord *slot;
            int entryIndex;

            slot = gMapState.mRecords;
            for (i = 0; i < MAP_RECORDS; i++, slot++) {
                if (slot->mDef == NULL) {
                    fresh = slot;
                    break;
                }
            }
            if (i == MAP_RECORDS) {
                return;
            }
            fresh->mDef = def;
            fresh->mModelFile = def->mModelFile + gMapState.mCamera.mModelFileBase;
            fresh->mAnimEnded = FALSE;
            fresh->mHideParts = FALSE;
            fresh->mReachedStep = FALSE;
            fresh->mStopAnim = FALSE;
            rec = fresh;
            entryIndex = fresh->mDef->mEntryIndex;
            fresh->mPos.x = GetMapEntryX(entries + entryIndex);
            fresh->mPos.y = GetMapEntryY(entries + entryIndex);
            fresh->mPos.z = GetMapEntryZ(entries + entryIndex);
            fresh->mAngle = GetMapEntryAngle(entries + entryIndex);
            fresh->mHidden = FALSE;
            fresh->mAlpha = 0;
            fresh->mSkipped = FALSE;
            fresh->mAnimId = 0;
        }
        if (rec->mHidden == FALSE && rec->mSkipped == FALSE) {
            DrawParams dp;
            int flags = 0;

            dp.mNegateScaleZ = FALSE;
            dp.mNegateScaleX = dp.mNegateScaleZ;
            dp.mAngle = rec->mAngle;
            dp.mThirdAngle = 0;
            dp.mSecondAngle = dp.mThirdAngle;
            dp.mDrawMode = 0;
            dp.mPos = rec->mPos;
            dp.mSrtAnimMask = -1;
            dp.mMatAnimMask = -1;
            dp.mTexAnimMask = -1;
            if (rec->mAlpha != 0) {
                flags = (rec->mAlpha << 27) | 2;
            }
            RunMapRecordActions(rec);
            if (rec->mHidden == FALSE) {
                gMapState.mCamera.mView.mObjectsDrawn++;
                UpdateAndDrawModel(rec->mModel, &dp, flags);
            }
        }
        objs += def->mActionCount * 2 + 4;
    }
}

void ClearMapRecords(int resetBases) {
    int i;

    for (i = 0; i < MAP_RECORDS; i++) {
        gMapState.mRecords[i].mDef = NULL;
    }
    if (resetBases == TRUE) {
        gMapState.mCamera.mModelFileBase = 0;
        gMapState.mCamera.mAnimIdBase = 0;
    }
}

// Marks the cell next to (fromX, fromZ) on the way to (targetX, targetZ) in the grid of row length stride; 1 when it
// did, 0 when no cell on the way is marked.
BOOL TrySetMapCellReach(int fromX, int fromZ, int stride, int targetX, int targetZ) {
    int dx = targetX - fromX;
    int dz = targetZ - fromZ;
    int stepx;
    int stepz;
    int px;
    int nx;
    int nz;
    int pz;
    int reach;
    int fx;
    int fz;
    u8 kind;
    MapCell *neighbor;
    MapCell *fromCell;

    if (abs(dx) > abs(dz)) {
        stepx = dx;
        stepz = 0;
    } else if (abs(dx) < abs(dz)) {
        stepx = 0;
        stepz = dz;
    } else {
        stepz = 0;
        stepx = 0;
    }
    // The results of the next abs calls are not used; the calls stay because abs is an ordinary function.
    if (abs(dx) < abs(dz)) {
        abs(dx * 2);
        abs(dz);
    } else if (abs(dx) > abs(dz)) {
        abs(dx);
        abs(dz * 2);
    }
    reach = 1;
    px = fromX + (dx != 0 ? dx >> 31 | 1 : 0);
    pz = fromZ + (dz != 0 ? dz >> 31 | 1 : 0);
    neighbor = gMapState.mCells + (px + pz * stride);
    kind = neighbor->mReachKind;
    if (kind == 0) {
        reach = 2;
        fx = px;
        fz = pz;
        nx = fromX + (stepx != 0 ? stepx >> 31 | 1 : 0);
        nz = fromZ + (stepz != 0 ? stepz >> 31 | 1 : 0);
        neighbor = gMapState.mCells + (nx + nz * stride);
        kind = neighbor->mReachKind;
        if (kind == 0) {
            return FALSE;
        }
    }
    fromCell = gMapState.mCells + (fromX + fromZ * stride);
    if (kind > 1) {
        int sign =
            neighbor->mFromTargetX * (fromZ - targetZ) - neighbor->mFromTargetZ * (fromX - targetX) != 0
                ? (neighbor->mFromTargetX * (fromZ - targetZ) - neighbor->mFromTargetZ * (fromX - targetX)) >> 31 | 1
                : 0;

        reach = 2;
        if (sign != neighbor->mSide) {
            return FALSE;
        }
        fromCell->mFromTargetX = neighbor->mFromTargetX;
        fromCell->mFromTargetZ = neighbor->mFromTargetZ;
        fromCell->mSide = neighbor->mSide;
    } else if (reach == 2) {
        fromCell->mFromTargetX = fx - targetX;
        fromCell->mFromTargetZ = fz - targetZ;
        fromCell->mSide =
            (fromZ - targetZ) * fromCell->mFromTargetX - (fromX - targetX) * fromCell->mFromTargetZ != 0
                ? ((fromZ - targetZ) * fromCell->mFromTargetX - (fromX - targetX) * fromCell->mFromTargetZ) >> 31 | 1
                : 0;
    }
    fromCell->mReachKind = reach;
    return TRUE;
}

// Row and column steps to the four neighbours: direction j steps by (sMapDirs[j], sMapDirs[j + 1]).
static const s8 sMapDirs[5] = {-1, 0, 1, 0, -1};

// Walks the cells of the area of chunk 0x5530 that holds the grid cell of (posX, posZ), outward from it. Each cell
// the box test finds inside the view is listed with its position. The grid of TrySetMapCellReach records how it was
// reached.
void WalkMapArea(u32 posX, u32 posZ) {
    u8 *area;
    int areaCellX;
    int areaCellZ;
    int cellCountX;
    u32 saved = gMapState.mMarkerCount;
    u32 direction;
    int tail;
    int head;
    int shift;
    int cx;
    int cz;
    int neighborRow;
    u32 colMask;
    u32 boxSecondWord;
    u32 boxThirdWord;
    int col;
    int row;
    u32 idx;
    int areasLeft;
    int cellCountZ;
    u32 startIndex;
    u32 result;
    s16 box[6];
    u16 queue[256];
    u32 queueEntry;
    u32 cellWord;
    u32 cellX;
    u32 cellZ;
    int areaCount;

    if (!gMapState.mCamera.mAreaWalk) {
        return;
    }
    area = GetMapChunk(MAP_CHUNK_AREAS);
    if (area == NULL) {
        OS_Terminate();
    }
    cx = posX / gMapState.mCamera.mCellSize;
    cz = posZ / gMapState.mCamera.mCellSize;
    areaCount = *area;
    area += 2;
    areasLeft = areaCount - 1;
    if (areaCount != 0) {
        do {
            cellCountX = ((MapArea *) area)->mCellCountX;
            cellCountZ = ((MapArea *) area)->mCellCountZ;
            areaCellX = ((MapArea *) area)->mCellX;
            areaCellZ = ((MapArea *) area)->mCellZ;
            if (cx >= areaCellX && cx < areaCellX + cellCountX && cz >= areaCellZ && cz < areaCellZ + cellCountZ) {
                cx -= areaCellX;
                cz -= areaCellZ;
                break;
            }
            area += cellCountX * cellCountZ * 2 + 6;
        } while (areasLeft-- != 0);
    }
    if (areasLeft < 0) {
        return;
    }
    tail = 0;
    head = 0;
    shift = 32 - LeadingZeroCount(cellCountX);
    if (cellCountZ * cellCountX >= 10000) {
        OS_Terminate();
    }
    reg_G3X_POLYGON_ATTR = 0x10c0;
    reg_G3X_MTX_MODE = 2;
    G3_LoadMtx43(&gMapState.mViewMtx);
    reg_G3X_MTX_STORE = 0x1e;
    box[0] = 0;
    box[1] = -0x1000;
    box[2] = 0;
    box[3] = 0x1000;
    box[4] = 0x2000;
    box[5] = 0x1000;
    MIi_CpuClearFast(0, gMapState.mAreaMarks, 0x400);
    MIi_CpuClearFast(0, gMapState.mCells, 0x9c40);
    gMapState.mCells[cx + cz * cellCountX].mReachKind = 1;
    startIndex = cx + (cz << shift);
    gMapState.mAreaMarks[startIndex >> 5] |= 1 << (startIndex & 0x1f);
    queue[tail++] = startIndex;
    if (tail != head) {
        colMask = (1 << shift) - 1;
        boxSecondWord = *(u32 *) &box[2];
        boxThirdWord = *(u32 *) &box[4];
        do {
            queueEntry = queue[head];
            head = (u8) (head + 1);
            row = queueEntry >> shift;
            col = queueEntry & colMask;
            cellWord = ((MapArea *) area)->mCells[col + row * cellCountX];
            cellX = gMapState.mCamera.mCellSize * (col + areaCellX);
            cellZ = gMapState.mCamera.mCellSize * (row + areaCellZ);
            if ((cellWord & MAP_AREA_CELL_OBJECT) == 0) {
                gMapState.mCamera.mEmptyCellFound = TRUE;
                gMapState.mEmptyCellX = cellX;
                gMapState.mEmptyCellZ = cellZ;
            } else {
                gMapState.mMarkers[gMapState.mMarkerCount].mX = cellX;
                gMapState.mMarkers[gMapState.mMarkerCount].mZ = cellZ;
                gMapState.mMarkers[gMapState.mMarkerCount].mModelFile =
                    gMapState.mCamera.mMarkerFileBase - 1 + FindMapPairValueOrKey(cellWord & MAP_AREA_CELL_OBJECT);
                gMapState.mMarkerCount++;
                if (gMapState.mMarkerCount >= 0x180) {
                    OS_Terminate();
                }
            }
            direction = 0;
            cellWord &= MAP_AREA_CELL_LINKS;
            while (cellWord != 0) {
                if (cellWord & 0x8000) {
                    int neighborCol;
                    u32 bit;
                    u32 word;

                    neighborCol = col + sMapDirs[direction + 1];
                    neighborRow = row + sMapDirs[direction];
                    idx = neighborCol + (neighborRow << shift);
                    bit = 1 << (idx & 0x1f);
                    word = gMapState.mAreaMarks[idx >> 5];

                    if (!(bit & word)) {
                        gMapState.mAreaMarks[idx >> 5] = word | bit;
                        reg_G3_MTX_RESTORE = 0x1e;
                        PutTrans(gMapState.mCamera.mCellSize * (neighborCol + areaCellX), 0,
                                 gMapState.mCamera.mCellSize * (neighborRow + areaCellZ));
                        PutScale(gMapState.mCamera.mCellSize, gMapState.mCamera.mCellSize << 4,
                                 gMapState.mCamera.mCellSize);
                        reg_G3X_BEGIN_VTXS = 0;
                        reg_G3X_END_VTXS = 0;
                        reg_G3X_BOX_TEST = *(u32 *) &box[0];
                        reg_G3X_BOX_TEST = boxSecondWord;
                        reg_G3X_BOX_TEST = boxThirdWord;
                        while (G3X_GetBoxTestResult(&result) != 0) {
                        }
                        if (result != 0 && TrySetMapCellReach(neighborCol, neighborRow, cellCountX, cx, cz) != FALSE) {
                            gMapState.mCells[neighborCol + neighborRow * cellCountX].mReachKind = 1;
                            queue[tail] = idx;
                            tail = (u8) (tail + 1);
                        }
                    }
                }
                cellWord = (cellWord << 1) & MAP_AREA_CELL_LINKS;
                direction++;
            }
        } while (tail != head);
    }
    if (!gMapState.mCamera.mEmptyCellFound) {
        if (gMapState.mCamera.mStartCellKind == 1) {
            gMapState.mCamera.mAreaWalk = FALSE;
            gMapState.mMarkerCount = saved;
        } else {
            gMapState.mCamera.mHasBlock = FALSE;
            gMapState.mCamera.mObjListCount = 0;
            MIi_CpuClearFast(0, gMapState.mBlockMarks, gMapState.mBlockMarksSize);
            for (direction = saved; direction < gMapState.mMarkerCount; direction++) {
                gMapState.mMarkers[direction - saved] = gMapState.mMarkers[direction];
            }
            gMapState.mMarkerCount -= saved;
        }
    }
}

// One record of chunk 0x5512; the table at CameraView.mCellRecOffsets holds the records' offsets. The 0x14-byte
// header holds the key, the size of the cell block in cells, its position (three 32-bit values split into halfwords)
// and the number of cells it lists. The list of cell numbers follows at halfword 0x14.
typedef struct MapCellRec {
    u16 mKeyAndLod;
    u8 mCellCountX;
    u8 mCellCountZ;
    u8 mCellCountY;
    u8 mUnk_05;
    u16 mX[2];
    u16 mZ[2];
    u16 mY[2];
    u8 mObjBlockSize;
    u8 mObjCount;
} MapCellRec;

// Collects the cell blocks of chunk 0x5512 that the camera sees, starting from the cell under (x, z). Each block
// within the view distance is box-tested. A visible block goes into the table at MapState.mMarkers (with its class),
// and its listed cells that are not marked yet are marked in the first bit set and queued for the same test.
void CollectMapCellBlocks(int x, int z) {
    u32 mask = 0x7fff;
    int tail;
    u16 *chunk;
    int head;
    u16 list[256];
    u32 result;
    u16 box[6];
    int cx;
    int cz;
    u16 *cells;
    u16 startCellValue;
    u16 cols;
    u16 rows;

    reg_G3X_POLYGON_ATTR = 0x10c0;
    tail = 0;
    head = 0;
    reg_G3X_MTX_MODE = 2;
    G3_LoadMtx43(&gMapState.mViewMtx);
    reg_G3X_MTX_STORE = 0x1e;
    box[0] = 0;
    box[1] = 0;
    box[2] = 0;
    box[3] = 0x1000;
    box[4] = 0x1000;
    box[5] = 0x1000;
    cx = (u32) x / gMapState.mCamera.mCellSize;
    cz = (u32) z / gMapState.mCamera.mCellSize;
    cols = gMapState.mCamera.mCellCountX;
    rows = gMapState.mCamera.mCellCountZ;
    if (!(cz < rows && cx < cols)) {
        return;
    }
    cells = GetMapCellChunk();
    chunk = GetMapChunk(MAP_CHUNK_CELL_RECS);
    if (chunk == NULL) {
        OS_Terminate();
    }
    startCellValue = cells[cx + cz * gMapState.mCamera.mCellCountX];
    if (startCellValue & MAP_CELL_AREA) {
        startCellValue &= MAP_CELL_BLOCK_MASK;
        gMapState.mCamera.mAreaWalk = TRUE;
    }
    if (startCellValue != 0) {
        gMapState.mBlockMarks[startCellValue >> 5] |= 1 << (startCellValue & 0x1f);
        list[0] = startCellValue;
        tail++;
        gMapState.mCamera.mHasBlock = TRUE;
    }
    if (tail != 0) {
        cx = *(u32 *) &box[2];
        cz = *(u32 *) &box[4];
        do {
            u16 idx = list[head] & MAP_CELL_BLOCK_MASK;
            u16 *offs;
            MapCellRec *rec;
            u16 *neighbors;
            u32 listlen;
            u32 i;
            int px, pz, py;
            u32 radius;

            head = (u8) (head + 1);
            offs = gMapState.mCamera.mView.mCellRecOffsets;
            rec = (MapCellRec *) (chunk + offs[idx]);
            listlen = (u32) ((offs[idx + 1] - offs[idx]) * 2 - ((u8 *) (rec + 1) - (u8 *) rec) -
                             (rec->mObjBlockSize - 1) * 2) >>
                      1;
            if (chunk[offs[idx]] == 0) {
                OS_Terminate();
            }
            if (rec->mCellCountX == 0) {
                OS_Terminate();
            }
            if (rec->mCellCountZ == 0) {
                OS_Terminate();
            }
            if (rec->mCellCountY == 0) {
                OS_Terminate();
            }
            px = rec->mX[0] + (rec->mX[1] << 16);
            pz = rec->mZ[0] + (rec->mZ[1] << 16);
            py = rec->mY[0] + (rec->mY[1] << 16);
            radius = (u32) gMapState.mCamera.mView.mViewDistance >> 9;
            if (GetCameraRectDistSq(px, pz, rec->mCellCountX, rec->mCellCountZ) > radius * radius) {
                continue;
            }
            reg_G3_MTX_RESTORE = 0x1e;
            PutTrans(px, py, pz);
            PutScale(gMapState.mCamera.mCellSize * rec->mCellCountX, gMapState.mCamera.mCellSize * rec->mCellCountY,
                     gMapState.mCamera.mCellSize * rec->mCellCountZ);
            reg_G3X_BEGIN_VTXS = 0;
            reg_G3X_END_VTXS = 0;
            reg_G3X_BOX_TEST = *(u32 *) &box[0];
            reg_G3X_BOX_TEST = cx;
            reg_G3X_BOX_TEST = cz;
            while (G3X_GetBoxTestResult(&result) != 0) {
            }
            if (result != 0 && rec->mObjBlockSize > 1) {
                gMapState.mCamera.mObjLists[gMapState.mCamera.mObjListCount++] = &rec->mObjCount;
            }
            if (result == 0 && gMapState.mMarkerCount != 0) {
                continue;
            }
            if (result != 0) {
                u32 lodCode = ClassifyMapRectLodCode(rec->mKeyAndLod, px, pz, rec->mCellCountX, rec->mCellCountZ);

                gMapState.mMarkers[gMapState.mMarkerCount].mX = px;
                gMapState.mMarkers[gMapState.mMarkerCount].mZ = pz;
                gMapState.mMarkers[gMapState.mMarkerCount].mModelFile =
                    gMapState.mCamera.mMarkerFileBase - 1 + FindMapPairValueOrKey(lodCode);
                gMapState.mMarkerCount++;
                if (gMapState.mMarkerCount >= 0x180) {
                    OS_Terminate();
                }
            }
            neighbors = (u16 *) rec + (rec->mObjBlockSize - 1);
            for (i = 0; i < listlen; neighbors++, i++) {
                u16 neighborBlock = neighbors[10] & mask;
                u32 bit;

                if (neighborBlock & 0x8000) {
                    continue;
                }
                if (neighborBlock == 0) {
                    OS_Terminate();
                }
                if (neighborBlock > 0x3ff) {
                    OS_Terminate();
                }
                bit = 1 << (neighborBlock & 0x1f);
                if (gMapState.mBlockMarks[neighborBlock >> 5] & bit) {
                    continue;
                }
                gMapState.mBlockMarks[neighborBlock >> 5] |= bit;
                list[tail] = neighborBlock;
                tail = (u8) (tail + 1);
                if (tail == head) {
                    OS_Terminate();
                }
            }
            mask = 0xffff;
        } while (tail != head);
    }
}

// Moves the camera's look-at point and position a step (1 / 2^mEaseShift of the way) towards mLookAtGoal and
// mPosGoal, takes one step of the view angle blend and sets up the projection.
void EaseCameraToGoals(void) {
    u8 shift = gMapState.mCamera.mEaseShift;

    gMapState.mCamera.mLookAt.x += (gMapState.mCamera.mLookAtGoal.x - gMapState.mCamera.mLookAt.x) >> shift;
    gMapState.mCamera.mLookAt.y += (gMapState.mCamera.mLookAtGoal.y - gMapState.mCamera.mLookAt.y) >> shift;
    gMapState.mCamera.mLookAt.z += (gMapState.mCamera.mLookAtGoal.z - gMapState.mCamera.mLookAt.z) >> shift;
    gMapState.mCamera.mPos.x += (gMapState.mCamera.mPosGoal.x - gMapState.mCamera.mPos.x) >> shift;
    gMapState.mCamera.mPos.y += (gMapState.mCamera.mPosGoal.y - gMapState.mCamera.mPos.y) >> shift;
    gMapState.mCamera.mPos.z += (gMapState.mCamera.mPosGoal.z - gMapState.mCamera.mPos.z) >> shift;
    UpdateCameraFieldOfView();
    SetupCameraView();
}

u16 GetCameraFieldOfViewAngle(void) {
    return gMapState.mCamera.mView.mFieldOfViewAngle;
}

// Sets the projection with the far distance scaled by 8 when scaleViewDistance is 1, then restores it.
void SetupCameraViewEx(int scaleViewDistance) {
    s32 saved = gMapState.mCamera.mView.mViewDistance;
    int distanceShift;

    if (scaleViewDistance == TRUE) {
        distanceShift = 3;
    } else {
        distanceShift = 0;
    }
    gMapState.mCamera.mView.mViewDistance <<= distanceShift;
    SetupCameraView();
    gMapState.mCamera.mView.mViewDistance = saved;
}

// Once a map is loaded: sets up the projection (from the field of view angle and the far distance) and the view
// matrix from the camera position and target. Keeps the view matrix's rotation and the negated translation derived
// from it. It first resets the geometry engine and, when the position equals the look-at point, raises mPos.y by
// 0xc800.
void SetupCameraView(void) {
    int fieldOfView = GetCameraFieldOfViewAngle();

    if (gMapState.mCamera.mMapFile != 0) {
        int i;

        G3X_Reset();
        if (gMapState.mCamera.mPos.x == gMapState.mCamera.mLookAt.x &&
            gMapState.mCamera.mPos.y == gMapState.mCamera.mLookAt.y &&
            gMapState.mCamera.mPos.z == gMapState.mCamera.mLookAt.z) {
            gMapState.mCamera.mPos.y += 0xc800;
        }
        i = (fieldOfView >> 4) * 2;
        G3i_PerspectiveW_(FX_SinCosTable_[i], FX_SinCosTable_[i + 1], 0x1555, 0x400,
                          gMapState.mCamera.mView.mViewDistance, 0x1000, 1, &gMapState.mProjectionMtx);
        reg_G3_LIGHT_VECTOR = 0x20000000;
        G3i_LookAt_(&gMapState.mCamera.mPos, &gMapState.mCamera.mUp, &gMapState.mCamera.mLookAt, 1,
                    &gMapState.mViewMtx);
        MTX_Transpose33_((MtxFx33 *) &gMapState.mViewMtx, (MtxFx33 *) &gMapState.mViewDerivedMtx);
        MTX_MultVec33((Vec3 *) &gMapState.mViewMtx._[9], (MtxFx33 *) &gMapState.mViewDerivedMtx,
                      (Vec3 *) &gMapState.mViewDerivedMtx._[9]);
        gMapState.mViewDerivedMtx._[9] = -gMapState.mViewDerivedMtx._[9];
        gMapState.mViewDerivedMtx._[10] = -gMapState.mViewDerivedMtx._[10];
        gMapState.mViewDerivedMtx._[11] = -gMapState.mViewDerivedMtx._[11];
        reg_G3X_MTX_MODE = 2;
        gMapState.mCamera.mView.mViewKind = VIEW_KIND_CAMERA;
    }
}

// Bit 15 of mMarkerFilter: DrawMap then draws only the markers whose model file is the low bits plus mMarkerFileBase.
// Nothing in this build sets it (mMarkerFilter is only zeroed).
#define MAP_MARKER_FILTER_ON 0x8000
// Rebuilds the visible cells and objects for a camera at (x, z), then draws the markers of the stage (filtered by
// mMarkerFilter when its bit 15 is set) and the camera's own model.
#pragma thumb off
void DrawMap(s32 x, s32 z) {
    u32 i;
    s32 fogDepth;
    s32 fogSpan;
    DrawParams marker;
    DrawParams camera;

    gMapState.mCamera.mObjLists = Alloc(0x80);
    gMapState.mCamera.mObjListCount = 0;
    if (gMapState.mCamera.mView.mFogUnscaled[0] != 0) {
        fogDepth = gMapState.mCamera.mView.mFogDepth;
        fogSpan = gMapState.mCamera.mView.mFogSpan;
    } else {
        fogDepth = gMapState.mCamera.mView.mFogDepth * 0xc800;
        fogSpan = gMapState.mCamera.mView.mFogSpan * 0xc800;
    }
    SetFog(fogDepth, fogSpan, gMapState.mCamera.mView.mFogColor);
    ClearLightMask();
    gMapState.mCamera.mActionMask = 0;
    gMapState.mCamera.mHasBlock = FALSE;
    gMapState.mCamera.mAreaWalk = FALSE;
    gMapState.mCamera.mEmptyCellFound = FALSE;
    gMapState.mMarkerCount = 0;
    MIi_CpuClearFast(0, gMapState.mBlockMarks, gMapState.mBlockMarksSize);
    CollectMapCellBlocks(x, z);
    WalkMapArea(x, z);
    if (gMapState.mCamera.mEmptyCellFound == TRUE && gMapState.mCamera.mHasBlock == FALSE) {
        CollectMapCellBlocks(gMapState.mEmptyCellX, gMapState.mEmptyCellZ);
    }
    gMapState.mCamera.mStartCellKind = (gMapState.mCamera.mAreaWalk << 1) + gMapState.mCamera.mHasBlock;
    gMapState.mCamera.mView.mObjectsDrawn = 0;
    if (gMapState.mCamera.mView.mSkipObjects == FALSE) {
        for (i = 0; i < gMapState.mCamera.mObjListCount; i++) {
            PlaceAndDrawMapObjList(gMapState.mCamera.mObjLists[i]);
        }
    }
    Free(&gMapState.mCamera.mObjLists);
    marker.mNegateScaleZ = FALSE;
    marker.mNegateScaleX = marker.mNegateScaleZ;
    marker.mDrawMode = 0;
    marker.mPos.y = 0;
    marker.mAngle = 0;
    marker.mSecondAngle = 0;
    marker.mThirdAngle = 0;
    marker.mDrawFrame = 0xff;
    {
        s32 animOnMask = -(gMapState.mCamera.mView.mMarkerAnimOff == FALSE);
        marker.mTexAnimMask = animOnMask;
        marker.mSrtAnimMask = animOnMask;
        marker.mMatAnimMask = animOnMask;
    }
    for (i = 0; i < gMapState.mMarkerCount; i++) {
        if ((gMapState.mMarkerFilter & MAP_MARKER_FILTER_ON) == 0 ||
            (gMapState.mMarkerFilter & ~MAP_MARKER_FILTER_ON) + gMapState.mCamera.mMarkerFileBase ==
                gMapState.mMarkers[i].mModelFile) {
            MapMarker *mapMarker = &gMapState.mMarkers[i];
            marker.mPos.x = mapMarker->mX;
            marker.mPos.z = mapMarker->mZ;
            DrawModelFile(mapMarker->mModelFile & 0x7fff, &marker, gMapState.mCamera.mMarkersBright == TRUE ? 0x10 : 0);
            if (*(vu16 *) 0x04000604 > gMapState.mCamera.mView.mDrawLimit) {
                break;
            }
        }
    }
    if (gMapState.mCamera.mCameraModelFile == 0) {
        return;
    }
    GetCameraFieldOfViewAngle();
    SetupCameraViewEx(TRUE);
    camera.mPos.x = gMapState.mCamera.mPos.x;
    camera.mPos.y = gMapState.mCamera.mPos.y;
    camera.mPos.z = gMapState.mCamera.mPos.z;
    camera.mNegateScaleX = FALSE;
    camera.mNegateScaleZ = FALSE;
    camera.mAngle = 0;
    camera.mThirdAngle = 0;
    camera.mSecondAngle = 0;
    camera.mScale = 0x1000;
    camera.mDrawMode = 0;
    DrawModelFile(gMapState.mCamera.mCameraModelFile, &camera, gMapState.mCamera.mUnk_5b_1 == 0);
    SetupCameraViewEx(FALSE);
}

// Moves the look-at point. With mLookAtEaseDivisor set: 1 / mLookAtEaseDivisor of the way to mLookAtBlendPoint.
// Otherwise towards pos in mLookAtFrameCount steps, from where it was when pos last moved far away (squared distance
// beyond mLookAtRestartDist squared).
void UpdateCameraLookAt(Vec3 *pos) {
    Vec3 *blendStart;
    Vec3 *blendEnd;
    u32 distSq;
    int dx;
    int dy;
    int dz;

    if (gMapState.mCamera.mView.mLookAtEaseDivisor == 0) {
        if (gMapState.mCamera.mView.mLookAtFrameCount < 2) {
            gMapState.mCamera.mLookAt.x = pos->x;
            gMapState.mCamera.mLookAt.y = pos->y;
            gMapState.mCamera.mLookAt.z = pos->z;
            gMapState.mCamera.mView.mLookAtFrames = 0;
            return;
        }
        blendEnd = &gMapState.mCamera.mView.mLookAtBlendEnd;
        dy = (blendEnd->y - pos->y) >> 9;
        dx = (blendEnd->x - pos->x) >> 9;
        dz = (blendEnd->z - pos->z) >> 9;
        distSq = dx * dx + dy * dy + dz * dz;
        blendStart = &gMapState.mCamera.mMotion.mLookAtBlendStart;
        if (distSq > (gMapState.mCamera.mView.mLookAtRestartDist * gMapState.mCamera.mView.mLookAtRestartDist >> 18)) {
            blendEnd->x = pos->x;
            blendEnd->y = pos->y;
            blendEnd->z = pos->z;
            blendStart->x = gMapState.mCamera.mLookAt.x;
            blendStart->y = gMapState.mCamera.mLookAt.y;
            blendStart->z = gMapState.mCamera.mLookAt.z;
            gMapState.mCamera.mView.mLookAtFrames = 1;
        }
        if (gMapState.mCamera.mView.mLookAtFrames == 0) {
            return;
        }
        gMapState.mCamera.mLookAt.x =
            MapRangeFromZero(gMapState.mCamera.mView.mLookAtFrames, gMapState.mCamera.mView.mLookAtFrameCount,
                             blendStart->x, blendEnd->x);
        gMapState.mCamera.mLookAt.y =
            MapRangeFromZero(gMapState.mCamera.mView.mLookAtFrames, gMapState.mCamera.mView.mLookAtFrameCount,
                             blendStart->y, blendEnd->y);
        gMapState.mCamera.mLookAt.z =
            MapRangeFromZero(gMapState.mCamera.mView.mLookAtFrames, gMapState.mCamera.mView.mLookAtFrameCount,
                             blendStart->z, blendEnd->z);
        gMapState.mCamera.mView.mLookAtFrames++;
        if (gMapState.mCamera.mView.mLookAtFrames >= gMapState.mCamera.mView.mLookAtFrameCount) {
            gMapState.mCamera.mView.mLookAtFrames = 0;
        }
    } else {
        gMapState.mCamera.mLookAt.x += (gMapState.mCamera.mMotion.mLookAtBlendPoint.x - gMapState.mCamera.mLookAt.x) /
                                       gMapState.mCamera.mView.mLookAtEaseDivisor;
        gMapState.mCamera.mLookAt.y += (gMapState.mCamera.mMotion.mLookAtBlendPoint.y - gMapState.mCamera.mLookAt.y) /
                                       gMapState.mCamera.mView.mLookAtEaseDivisor;
        gMapState.mCamera.mLookAt.z += (gMapState.mCamera.mMotion.mLookAtBlendPoint.z - gMapState.mCamera.mLookAt.z) /
                                       gMapState.mCamera.mView.mLookAtEaseDivisor;
    }
}

// Moves the view angle a quarter of the way towards the direction from the camera to the look-at point (skipped
// once when mSkipHeadingUpdate[0] is set).
void UpdateCameraHeading(void) {
    s32 dx;
    s32 dz;
    s32 diff;
    Vec3 *target;

    if (gMapState.mCamera.mView.mSkipHeadingUpdate[0] == 0) {
        target = &gMapState.mCamera.mLookAt;
        dx = gMapState.mCamera.mPos.x - target->x;
        dz = gMapState.mCamera.mPos.z - target->z;
        diff = AngleDelta(gMapState.mCamera.mView.mHeading, AngleOfVector(-dx >> 6, -dz >> 6));
        gMapState.mCamera.mView.mHeading += (u16) (diff / 4);
    } else {
        gMapState.mCamera.mView.mSkipHeadingUpdate[0] = 0;
    }
}

// One step of the view angle blend from mFieldOfViewStart to mFieldOfViewGoal over mFieldOfViewFrameCount[0] steps
// (mFieldOfViewFrames counts them); counters points at the blend counters from mLookAtFrames on.
void UpdateCameraFieldOfView(void) {
    u8 *counters = &gMapState.mCamera.mView.mLookAtFrames;
    if (counters[4] == 0) {
        return;
    }
    if (counters[5] - 1 > 1) {
        gMapState.mCamera.mView.mFieldOfViewAngle =
            MapRangeFromZero(counters[4], counters[5] - 1, gMapState.mCamera.mView.mFieldOfViewStart,
                             gMapState.mCamera.mView.mFieldOfViewGoal);
        counters[4]++;
        if (counters[4] == counters[5]) {
            counters[4] = 0;
        }
    } else {
        gMapState.mCamera.mView.mFieldOfViewAngle = gMapState.mCamera.mView.mFieldOfViewGoal;
        counters[4] = 0;
    }
}

// The same for the camera position, with a blend point (mMotion.mPosBlendPoint) and a start point of its own.
void UpdateCameraPosAndFieldOfView(Vec3 *pos) {
    u8 *counters;
    int frameSpan;

    if (gMapState.mCamera.mView.mPosEaseDivisor == 0) {
        counters = &gMapState.mCamera.mView.mLookAtFrames;
        UpdateCameraFieldOfView();
        if (counters[3] < 2) {
            gMapState.mCamera.mPos.x = pos->x;
            gMapState.mCamera.mPos.y = pos->y;
            gMapState.mCamera.mPos.z = pos->z;
            gMapState.mCamera.mView.mPosFrameCount = 0;
            return;
        }
        if (counters[2] != 0) {
            frameSpan = counters[3] - 1;
            if (frameSpan > 1) {
                gMapState.mCamera.mPos.x =
                    MapRangeFromZero(counters[2], frameSpan, gMapState.mCamera.mMotion.mPosBlendStart.x, pos->x);
                gMapState.mCamera.mPos.y =
                    MapRangeFromZero(counters[2], frameSpan, gMapState.mCamera.mMotion.mPosBlendStart.y, pos->y);
                gMapState.mCamera.mPos.z =
                    MapRangeFromZero(counters[2], frameSpan, gMapState.mCamera.mMotion.mPosBlendStart.z, pos->z);
                counters[2]++;
                if (counters[2] == counters[3]) {
                    counters[2] = 0;
                }
            } else {
                gMapState.mCamera.mPos.x = pos->x;
                gMapState.mCamera.mPos.y = pos->y;
                gMapState.mCamera.mPos.z = pos->z;
                counters[2] = 0;
            }
        } else if (gMapState.mCamera.mPos.x != pos->x || gMapState.mCamera.mPos.y != pos->y ||
                   gMapState.mCamera.mPos.z != pos->z) {
            gMapState.mCamera.mMotion.mPosBlendStart.x = gMapState.mCamera.mPos.x;
            gMapState.mCamera.mMotion.mPosBlendStart.y = gMapState.mCamera.mPos.y;
            gMapState.mCamera.mMotion.mPosBlendStart.z = gMapState.mCamera.mPos.z;
            gMapState.mCamera.mView.mPosFrames = 1;
        } else {
            gMapState.mCamera.mMotion.mPosBlendPoint.x = pos->x;
            gMapState.mCamera.mMotion.mPosBlendPoint.y = pos->y;
            gMapState.mCamera.mMotion.mPosBlendPoint.z = pos->z;
        }
    } else {
        gMapState.mCamera.mPos.x += (gMapState.mCamera.mMotion.mPosBlendPoint.x - gMapState.mCamera.mPos.x) /
                                    gMapState.mCamera.mView.mPosEaseDivisor;
        gMapState.mCamera.mPos.y += (gMapState.mCamera.mMotion.mPosBlendPoint.y - gMapState.mCamera.mPos.y) /
                                    gMapState.mCamera.mView.mPosEaseDivisor;
        gMapState.mCamera.mPos.z += (gMapState.mCamera.mMotion.mPosBlendPoint.z - gMapState.mCamera.mPos.z) /
                                    gMapState.mCamera.mView.mPosEaseDivisor;
    }
}

// Starts the view angle blend towards degrees (stored as a 16-bit angle).
void StartFieldOfViewBlend(int degrees) {
    gMapState.mCamera.mView.mFieldOfViewStart = gMapState.mCamera.mView.mFieldOfViewAngle;
    gMapState.mCamera.mView.mFieldOfViewGoal = ((u32) degrees << 16) / 360;
    gMapState.mCamera.mView.mFieldOfViewFrames = 1;
}

// Sets the blend point of the position blend (mode 1 or 2, mMotion.mPosBlendPoint) or the look-at blend (mode 7 or 8,
// mMotion.mLookAtBlendPoint) to entry entryId of chunk 0x5513 (-1: the current point) and clears its state;
// frameCount is stored as the step count.
void SetupCameraBlend(int mode, int entryId, int frameCount) {
    Vec3 *dst = NULL;
    Vec3 *src;
    MapEntry *entry;

    switch (mode) {
        case 1:
        case 2:
            dst = &gMapState.mCamera.mMotion.mPosBlendPoint;
            src = &gMapState.mCamera.mPos;
            gMapState.mCamera.mView.mPosEaseDivisor = 0;
            gMapState.mCamera.mView.mPosMode = mode;
            gMapState.mCamera.mView.mPosFrameCount = frameCount;
            gMapState.mCamera.mView.mPosFrames = 0;
            break;
        case 7:
        case 8:
            dst = &gMapState.mCamera.mMotion.mLookAtBlendPoint;
            src = &gMapState.mCamera.mLookAt;
            gMapState.mCamera.mView.mLookAtEaseDivisor = 0;
            gMapState.mCamera.mView.mLookAtMode = mode;
            gMapState.mCamera.mView.mLookAtFrameCount = frameCount;
            gMapState.mCamera.mView.mLookAtFrames = 0;
            break;
        default:
            OS_Terminate();
            break;
    }
    if (entryId != -1) {
        entry = GetMapEntry(entryId, NULL);
        if (entry == NULL) {
            OS_Terminate();
        }
        dst->x = GetMapEntryX(entry);
        dst->y = GetMapEntryY(entry);
        dst->z = GetMapEntryZ(entry);
    } else {
        dst->x = src->x;
        dst->y = src->y;
        dst->z = src->z;
    }
}

// Advances an animation track by the frames passed since its last update (1 when it has no timer).
void AdvanceCameraTrack(CameraTrack *track, s32 *whole, s32 *next, s32 *rest) {
    int step;

    if (track->mHeld == FALSE) {
        if (track->mUsesClock != TRUE) {
            step = 1;
        } else {
            step = gSystemState.mElapsedFrames - track->mLastFrame;
            track->mLastFrame = gSystemState.mElapsedFrames;
        }
    } else {
        step = 0;
        track->mLastFrame = gSystemState.mElapsedFrames;
    }
    SplitAnimFrameAndAdvance(track->mAnimId, &track->mPlayFrames, track->mFramesPerAnimFrame, step, whole, next, rest,
                             track->mLoops);
}
#pragma thumb on

// Moves the camera by mPosMode and mLookAtMode, then sets up the view.
// Position modes:
//   0      orbits target mPosTarget at distance mPosTargetDistance and height mPosTargetOffsetY, turned by its angle
//   1, 2   blend towards mPosBlendPoint
//   3      plays track mPosTrack
//   4      follows the target
//   10     plays track mPosLookAtTrack, giving a position and a look-at point
//   11     plays the camera's own model, giving a position and a look-at point
// Look-at modes:
//   5      the position of target mLookAtTarget, raised by mLookAtOffsetY
//   6      its model point, raised by mLookAtOffsetY
//   7, 8   blend towards mLookAtBlendPoint
//   9      plays track mLookAtTrack
//   10, 11 the point position mode 10 or 11 gave: jumps there when the track's mJumpOnce or mJumpAlways is set, else
//   moves
//          an eighth of the way
// While the top bit of gSystemState.mFlags is set, only the tracks' timestamps follow the frame counter.
#pragma thumb off
void UpdateCamera(void) {
    Vec3 eye;
    Vec3 at;
    Vec3 pos;
    s32 whole;
    s32 next;
    s32 rest;
    CameraTarget *target;
    u32 count;
    s32 dx;
    s32 dz;
    int idx;
    s32 x;
    s32 y;
    s32 z;

    if (gSystemState.mFlags & 0x80000000) {
        gMapState.mCamera.mMotion.mPosLookAtTrack.mLastFrame = gSystemState.mElapsedFrames;
        gMapState.mCamera.mMotion.mLookAtTrack.mLastFrame = gSystemState.mElapsedFrames;
        gMapState.mCamera.mMotion.mPosTrack.mLastFrame = gSystemState.mElapsedFrames;
        SetupCameraView();
        return;
    }
    target = gMapState.mCamera.mView.mPosTarget;
    switch (gMapState.mCamera.mView.mPosMode) {
        case 0:
            idx = (u16) (target->mDraw.mAngle + 0x8000) >> 4 << 1;
            dx = gMapState.mCamera.mView.mPosTargetDistance * FX_SinCosTable_[idx];
            dz = gMapState.mCamera.mView.mPosTargetDistance * FX_SinCosTable_[idx + 1];
            y = target->mDraw.mPos.y + gMapState.mCamera.mView.mPosTargetOffsetY;
            x = target->mDraw.mPos.x + dx / 4096;
            z = target->mDraw.mPos.z - dz / 4096;
            gMapState.mCamera.mPos.y = y;
            gMapState.mCamera.mPos.x = x;
            gMapState.mCamera.mPos.z = z;
            break;
        case 3:
            AdvanceCameraTrack(&gMapState.mCamera.mMotion.mPosTrack, &whole, &next, &rest);
            ReadAnimFileNode(gMapState.mCamera.mMotion.mPosTrack.mAnimId, NULL, &eye, NULL, whole, next, rest, 0);
            gMapState.mCamera.mMotion.mPosTrack.mEnded = gMapState.mCamera.mMotion.mPosTrack.mPlayFrames == 0;
            if (gMapState.mCamera.mMotion.mPosTrack.mLoops == TRUE) {
                gMapState.mCamera.mMotion.mPosTrack.mEnded = gMapState.mCamera.mMotion.mPosTrack.mPlayFrames == 0;
            } else {
                gMapState.mCamera.mMotion.mPosTrack.mEnded =
                    gMapState.mCamera.mMotion.mPosTrack.mPlayFrames /
                        gMapState.mCamera.mMotion.mPosTrack.mFramesPerAnimFrame ==
                    GetAnimFrameCount(gMapState.mCamera.mMotion.mPosTrack.mAnimId) - 2;
            }
            gMapState.mCamera.mPos.x = gMapState.mCamera.mMotion.mPosTrack.mOrigin.x + eye.x;
            gMapState.mCamera.mPos.y = gMapState.mCamera.mMotion.mPosTrack.mOrigin.y + eye.y;
            gMapState.mCamera.mPos.z = gMapState.mCamera.mMotion.mPosTrack.mOrigin.z + eye.z;
            UpdateCameraFieldOfView();
            break;
        case 1:
        case 2:
            UpdateCameraPosAndFieldOfView(&gMapState.mCamera.mMotion.mPosBlendPoint);
            break;
        case 4:
            gMapState.mCamera.mMotion.mPosBlendPoint = target->mDraw.mPos;
            UpdateCameraPosAndFieldOfView(&gMapState.mCamera.mMotion.mPosBlendPoint);
            break;
        case 11:
            if (gMapState.mCamera.mMotion.mModel.mId != 0) {
                OS_Terminate();
            }
            UpdateAndDrawModel(&gMapState.mCamera.mMotion.mModel, &gMapState.mCamera.mMotion.mDraw, 0);
            count = gMapState.mCamera.mMotion.mModel.mFirstAnim.mFramesPerAnimFrame;
            whole = DivideWithRemainder(gMapState.mCamera.mMotion.mModel.mFirstAnim.mPlayFrames, count, (u32 *) &rest);
            next = (u32) (whole + 1) % GetAnimFrameCount(gMapState.mCamera.mMotion.mModel.mFirstAnim.mId);
            rest = (rest << 8) / count;
            ReadAnimFileNode(gMapState.mCamera.mMotion.mModel.mFirstAnim.mId, NULL, &eye, NULL, whole, next, rest, 1);
            ReadAnimFileNode(gMapState.mCamera.mMotion.mModel.mFirstAnim.mId, NULL, &at, NULL, whole, next, rest, 2);
            break;
        case 10:
            AdvanceCameraTrack(&gMapState.mCamera.mMotion.mPosLookAtTrack, &whole, &next, &rest);
            if (gMapState.mCamera.mMotion.mPosLookAtTrack.mLoops == TRUE) {
                gMapState.mCamera.mMotion.mPosLookAtTrack.mEnded =
                    gMapState.mCamera.mMotion.mPosLookAtTrack.mPlayFrames == 0;
            } else {
                gMapState.mCamera.mMotion.mPosLookAtTrack.mEnded =
                    (u32) (gMapState.mCamera.mMotion.mPosLookAtTrack.mPlayFrames /
                           gMapState.mCamera.mMotion.mPosLookAtTrack.mFramesPerAnimFrame) >=
                    GetAnimFrameCount(gMapState.mCamera.mMotion.mPosLookAtTrack.mAnimId) - 2;
            }
            ReadAnimFileNode(gMapState.mCamera.mMotion.mPosLookAtTrack.mAnimId, NULL, &eye, NULL, whole, next, rest, 1);
            ReadAnimFileNode(gMapState.mCamera.mMotion.mPosLookAtTrack.mAnimId, NULL, &at, NULL, whole, next, rest, 2);
            break;
        default:
            OS_Terminate();
            break;
    }
    target = gMapState.mCamera.mView.mLookAtTarget;
    switch (gMapState.mCamera.mView.mLookAtMode) {
        case 6:
            pos = target->mModel.mNodePos;
            pos.y += gMapState.mCamera.mView.mLookAtOffsetY;
            UpdateCameraLookAt(&pos);
            UpdateCameraHeading();
            break;
        case 5:
            pos = target->mDraw.mPos;
            pos.y += gMapState.mCamera.mView.mLookAtOffsetY;
            UpdateCameraLookAt(&pos);
            UpdateCameraHeading();
            break;
        case 7:
        case 8:
            UpdateCameraLookAt(&gMapState.mCamera.mMotion.mLookAtBlendPoint);
            UpdateCameraHeading();
            break;
        case 9:
            AdvanceCameraTrack(&gMapState.mCamera.mMotion.mLookAtTrack, &whole, &next, &rest);
            ReadAnimFileNode(gMapState.mCamera.mMotion.mLookAtTrack.mAnimId, NULL, &eye, NULL, whole, next, rest, 0);
            if (gMapState.mCamera.mMotion.mLookAtTrack.mLoops == TRUE) {
                gMapState.mCamera.mMotion.mLookAtTrack.mEnded = gMapState.mCamera.mMotion.mLookAtTrack.mPlayFrames == 0;
            } else {
                gMapState.mCamera.mMotion.mLookAtTrack.mEnded =
                    gMapState.mCamera.mMotion.mLookAtTrack.mPlayFrames /
                        gMapState.mCamera.mMotion.mLookAtTrack.mFramesPerAnimFrame ==
                    GetAnimFrameCount(gMapState.mCamera.mMotion.mLookAtTrack.mAnimId) - 2;
            }
            gMapState.mCamera.mLookAt.x = gMapState.mCamera.mMotion.mLookAtTrack.mOrigin.x + eye.x;
            gMapState.mCamera.mLookAt.y = gMapState.mCamera.mMotion.mLookAtTrack.mOrigin.y + eye.y;
            gMapState.mCamera.mLookAt.z = gMapState.mCamera.mMotion.mLookAtTrack.mOrigin.z + eye.z;
            break;
        case 10:
        case 11:
            if (gMapState.mCamera.mMotion.mPosLookAtTrack.mJumpOnce == TRUE ||
                gMapState.mCamera.mMotion.mPosLookAtTrack.mJumpAlways == TRUE) {
                gMapState.mCamera.mMotion.mPosLookAtTrack.mJumpOnce = FALSE;
                gMapState.mCamera.mPos.x = gMapState.mCamera.mMotion.mPosLookAtTrack.mOrigin.x + eye.x;
                gMapState.mCamera.mPos.y = gMapState.mCamera.mMotion.mPosLookAtTrack.mOrigin.y + eye.y;
                gMapState.mCamera.mPos.z = gMapState.mCamera.mMotion.mPosLookAtTrack.mOrigin.z + eye.z;
                gMapState.mCamera.mLookAt.x = gMapState.mCamera.mMotion.mPosLookAtTrack.mOrigin.x + at.x;
                gMapState.mCamera.mLookAt.y = gMapState.mCamera.mMotion.mPosLookAtTrack.mOrigin.y + at.y;
                gMapState.mCamera.mLookAt.z = gMapState.mCamera.mMotion.mPosLookAtTrack.mOrigin.z + at.z;
            } else {
                gMapState.mCamera.mPos.x +=
                    (gMapState.mCamera.mMotion.mPosLookAtTrack.mOrigin.x + eye.x - gMapState.mCamera.mPos.x) / 8;
                gMapState.mCamera.mPos.y +=
                    (gMapState.mCamera.mMotion.mPosLookAtTrack.mOrigin.y + eye.y - gMapState.mCamera.mPos.y) / 8;
                gMapState.mCamera.mPos.z +=
                    (gMapState.mCamera.mMotion.mPosLookAtTrack.mOrigin.z + eye.z - gMapState.mCamera.mPos.z) / 8;
                gMapState.mCamera.mLookAt.x +=
                    (gMapState.mCamera.mMotion.mPosLookAtTrack.mOrigin.x + at.x - gMapState.mCamera.mLookAt.x) / 8;
                gMapState.mCamera.mLookAt.y +=
                    (gMapState.mCamera.mMotion.mPosLookAtTrack.mOrigin.y + at.y - gMapState.mCamera.mLookAt.y) / 8;
                gMapState.mCamera.mLookAt.z +=
                    (gMapState.mCamera.mMotion.mPosLookAtTrack.mOrigin.z + at.z - gMapState.mCamera.mLookAt.z) / 8;
            }
            UpdateCameraFieldOfView();
            break;
        default:
            OS_Terminate();
            break;
    }
    SetupCameraView();
}

void SetFog(int fogDepth, int fogSpan, int fogColor) {
    SetFogEx(fogDepth, fogSpan, fogColor, NULL);
}

// Turns the fog off when fogDepth and fogSpan are both 0. Otherwise switches it on with a shift and offset worked out
// from them, sets the fog colour (opaque) and the clear colour to fogColor, and loads the density table: the given
// one, else the camera's pending one (which it then forgets), else a ramp.
void SetFogEx(int fogDepth, int fogSpan, int fogColor, const u16 *table) {
    u32 limit;
    u32 scaledSpan;
    u32 i;
    u32 tab[8];

    if (fogDepth == 0 && fogSpan == 0) {
        G3X_SetFog(0, 0, 0, 0);
        return;
    }
    scaledSpan = (u32) fogSpan >> 5;
    limit = 0x400;
    for (i = 0; i < 10; i++) {
        if (limit <= (scaledSpan >> 9)) {
            break;
        }
        limit >>= 1;
    }
    G3X_SetFog(1, 0, i, (u32) (fogDepth - scaledSpan) >> 9);
    reg_G3X_FOG_COLOR = (u16) fogColor | 0x1f0000;
    G3X_SetClearColor((u16) fogColor, 8, 0x7fff, 0, 0);
    if (table == NULL) {
        if (gMapState.mCamera.mView.mFogTable == NULL) {
            for (i = 0; i < 8; i++) {
                tab[i] = 15 * i | (15 * i + 4) << 8 | (15 * i + 8) << 16 | (15 * i + 12) << 24;
            }
            G3X_SetFogTable((u16 *) tab);
        } else {
            G3X_SetFogTable(gMapState.mCamera.mView.mFogTable);
            gMapState.mCamera.mView.mFogTable = NULL;
        }
    } else {
        G3X_SetFogTable(table);
    }
}

// Light 0: colour (red, green, blue, 5 bits each) and a direction with only a -z component (in 1/8 units, 10 bits),
// under the identity matrix. Marks light 0 as on in the camera object.
void SetLight0(int red, int green, int blue, int z) {
    u32 color = (u16) (red | green << 5 | blue << 10);
    s16 neg = -z;

    reg_G3X_MTX_IDENTITY = 0;
    reg_G3X_MTX_MODE = 2;
    reg_G3X_LIGHT_COLOR = color;
    reg_G3_LIGHT_VECTOR = (u32) ((neg >> 3) << 22) >> 2;
    gMapState.mCamera.mView.mLightMask = 1;
}

// Marks all lights as off.
void ClearLightMask(void) {
    gMapState.mCamera.mView.mLightMask = 0;
}
#pragma thumb on
