#include <nitro/os.h>
#include <Main/Map/map_floor.h>
#include <Main/Map/map_entries.h>
#include <Main/Graphics/model.h>
#include <Main/System/random_angle.h>
#include <Main/System/game_math.h>

#pragma thumb off

int GetFloorHeightEx(fx32 x, fx32 z, fx32 y, int allowedBelow, u32 mask, u8 *out, Vec3 *vec) {
    int cz;
    int gz;
    int len;
    int sample;
    int idx;
    int k;
    int count;
    int cellOffsetX;
    int ha;
    int pointIndex;
    int off;
    int gx;
    u8 attr;
    u8 id;
    u32 bits;
    int h00;
    int h01;
    int h10;
    MapFloorRegion *region;
    int h11;
    int floorHeight;
    int cellOffsetZ;
    int ix;
    int cx;
    u8 *data;
    int nx;
    int inv;
    int depth;
    int ny;
    int i;
    MapFloorShape *rec;
    int last;
    int dx;
    int cw;
    int vx;
    int ch;
    int vz;
    u16 *entry;
    int hc;
    Vec3 *normp;
    Vec3 *best;
    int dz;
    u8 *attrp;
    int iz;
    int idx2;
    int miss;
    u8 *regions;
    u16 *head;
    int ux;
    int px;
    int hb;
    int uz;
    int nz;
    u16 *grid;
    int info;
    int res;
    s16 lo;
    u16 *lists;
    int diff;
    int pz;
    s16 hi;
    int width;
    Vec3 normals[12];
    s32 heights[12];
    u8 attrs[12];

    grid = GetMapChunk(MAP_FLOOR_CELLS);
    lists = GetMapChunk(MAP_FLOOR_LISTS);
    regions = GetMapChunk(MAP_FLOOR_REGIONS);
    count = 0;
    cx = x / 512;
    cz = z / 512;
    if (grid == NULL) {
        OS_Terminate();
    }
    if (lists == NULL) {
        OS_Terminate();
    }
    if (regions == NULL) {
        OS_Terminate();
    }

    gx = x / gMapState.mCamera.mCellSize;
    gz = z / gMapState.mCamera.mCellSize;
    if (gx >= gMapState.mCamera.mCellCountX || gz >= gMapState.mCamera.mCellCountZ) {
        if (out != NULL) {
            *out = 0;
        }
        if (vec != NULL) {
            vec->x = 0;
            vec->y = 0x1000;
            vec->z = 0;
        }
        return 0;
    }

    entry = lists + grid[gMapState.mCamera.mCellCountX * gz + gx];
    normp = normals;
    attrp = attrs;
    do {
        region = (MapFloorRegion *) (regions + (*entry & MAP_FLOOR_INDEX) * 16);
        if (y >= (region->mMinY << 9) - allowedBelow && (allowedBelow == 0 || y <= (region->mMaxY << 9)) &&
            region->mMinX <= cx && region->mMaxX >= cx && region->mMinZ <= cz && region->mMaxZ >= cz) {
            head = &region->mAttrOrOffset;
            rec = (MapFloorShape *) (head + 2);
            miss = FALSE;
            if (!(*head & MAP_FLOOR_SINGLE)) {
                off = *head & MAP_FLOOR_OFFSET;
                for (k = 0; k < region->mShapeCount; k++) {
                    miss = TRUE;
                    px = region->mMinX + rec->mPoints[0].mX;
                    pz = region->mMinZ + rec->mPoints[0].mZ;
                    id = rec->mAttr;
                    if (id == MAP_FLOOR_NONE || (mask & (1 << id))) {
                        rec = (MapFloorShape *) ((u8 *) rec + rec->mPointCount * 4 + 2);
                        continue;
                    }
                    for (pointIndex = 1; pointIndex < rec->mPointCount; pointIndex++) {
                        int ox = px;
                        int oz = pz;
                        px = region->mMinX + rec->mPoints[pointIndex].mX;
                        pz = region->mMinZ + rec->mPoints[pointIndex].mZ;
                        if (Cross2d(ox, oz, px, pz, cx, cz) > 0) {
                            break;
                        }
                    }
                    if (pointIndex != rec->mPointCount) {
                        rec = (MapFloorShape *) ((u8 *) rec + rec->mPointCount * 4 + 2);
                        continue;
                    }
                    miss = FALSE;
                    attr = id;
                    break;
                }
            } else {
                attr = *head & 0xff;
                off = 2;
            }
            if (!miss) {
                data = (u8 *) head + off;
                hi = region->mMaxY;
                lo = region->mMinY;
                if (lo == hi) {
                    if (vec != NULL) {
                        normp->x = 0;
                        normp->y = 0x1000;
                        normp->z = 0;
                    }
                } else {
                    info = *(u16 *) data;
                    res = info & 0xff;
                    dx = cx - region->mMinX;
                    width = region->mMaxX - region->mMinX;
                    dz = cz - region->mMinZ;
                    depth = region->mMaxZ - region->mMinZ;
                    ix = dx * (res - 1) / width;
                    iz = dz * (res - 1) / depth;
                    inv = 0x10000 / (res - 1);
                    cellOffsetX = ix * width * inv >> 16;
                    cw = ((ix + 1) * width * inv >> 16) - cellOffsetX;
                    dx -= cellOffsetX;
                    cellOffsetZ = iz * depth * inv >> 16;
                    ch = ((iz + 1) * depth * inv >> 16) - cellOffsetZ;
                    dz -= cellOffsetZ;
                    idx = iz * res + ix;
                    if (!(info & MAP_FLOOR_WIDE)) {
                        idx2 = idx + res;
                        h00 = data[idx + 2];
                        h01 = data[idx + 3];
                        h10 = data[idx2 + 2];
                        h11 = data[idx2 + 3];
                        bits = 8;
                    } else {
                        idx2 = idx + res;
                        h00 = ((u16 *) data)[idx + 1];
                        h01 = ((u16 *) data)[idx + 2];
                        h10 = ((u16 *) data)[idx2 + 1];
                        h11 = ((u16 *) data)[idx2 + 2];
                        bits = 16;
                    }

                    if (vec != NULL) {
                        diff = hi - lo;
                        if (dx > cw >> 1) {
                            if (dz > ch >> 1) {
                                ha = diff * h11 >> bits;
                                hb = diff * h10 >> bits;
                                hc = diff * h01 >> bits;
                                vx = -cw;
                                vz = 0;
                                ux = 0;
                                uz = -ch;
                            } else {
                                ha = diff * h01 >> bits;
                                hb = diff * h11 >> bits;
                                hc = diff * h00 >> bits;
                                vx = 0;
                                vz = ch;
                                ux = -cw;
                                uz = 0;
                            }
                        } else {
                            if (dz > ch >> 1) {
                                ha = diff * h10 >> bits;
                                hb = diff * h00 >> bits;
                                hc = diff * h11 >> bits;
                                vx = 0;
                                vz = -ch;
                                ux = cw;
                                uz = 0;
                            } else {
                                ha = diff * h00 >> bits;
                                hb = diff * h01 >> bits;
                                hc = diff * h10 >> bits;
                                vx = cw;
                                vz = 0;
                                ux = 0;
                                uz = ch;
                            }
                        }
                        hb -= ha;
                        hc -= ha;
                        nx = hc * vz - uz * hb;
                        ny = uz * vx - ux * vz;
                        nz = ux * hb - hc * vx;
                        while ((nx >= 0 ? nx : -nx) + (ny >= 0 ? ny : -ny) + (nz >= 0 ? nz : -nz) >= 0x8000) {
                            nx >>= 1;
                            ny >>= 1;
                            nz >>= 1;
                        }
                        len = SqrtU32(nx * nx + ny * ny + nz * nz);
                        if (len == 0) {
                            normp->x = 0;
                            normp->y = 0x1000;
                            normp->z = 0;
                        } else {
                            normp->x = (nx << 12) / len;
                            normp->y = (ny << 12) / len;
                            normp->z = (nz << 12) / len;
                        }
                    }

                    if (bits > 8) {
                        s64 sum = (s64) h00 * ((s64) (cw - dx) * (ch - dz));
                        sum += (s64) h01 * ((s64) dx * (ch - dz));
                        sum += (s64) h10 * ((s64) dz * (cw - dx));
                        sum += (s64) h11 * ((s64) dx * dz);
                        if (sum < cw * ch) {
                            miss = TRUE;
                        } else {
                            sample = sum / (cw * ch);
                        }
                    } else {
                        sample = h00 * ((cw - dx) * (ch - dz));
                        sample += h01 * (dx * (ch - dz));
                        sample += h10 * (dz * (cw - dx));
                        sample += h11 * (dx * dz);
                        if (sample < cw * ch) {
                            miss = TRUE;
                        } else {
                            sample /= cw * ch;
                        }
                    }
                }
                if (!miss) {
                    int slot;

                    floorHeight = (region->mMinY + ((region->mMaxY - region->mMinY) * sample >> bits)) << 9;
                    if (count >= 12) {
                        OS_Terminate();
                    }
                    slot = count;
                    *attrp = attr;
                    attrp++;
                    normp++;
                    count++;
                    heights[slot] = floorHeight;
                }
            }
        }
// floorHeight is reused here: the list entry word, tested for MAP_FLOOR_LAST.
        floorHeight = *entry;
        entry++;
    } while (!(floorHeight & MAP_FLOOR_LAST));

    last = count - 1;
    for (i = 0; i < last; i++) {
        if (heights[i] < heights[i + 1]) {
            s32 th = heights[i];
            u8 ta;
            heights[i] = heights[i + 1];
            heights[i + 1] = th;
            ta = attrs[i];
            attrs[i] = attrs[i + 1];
            attrs[i + 1] = ta;
            if (vec != NULL) {
                Vec3 tv = normals[i];
                normals[i] = normals[i + 1];
                normals[i + 1] = tv;
            }
            i = -1;
        }
    }

    best = NULL;
    attr = MAP_FLOOR_NONE;
    for (i = 0; i < count; i++) {
        floorHeight = heights[i];
        if (y > floorHeight - allowedBelow) {
            if (y <= floorHeight || allowedBelow == 0) {
                attr = attrs[i];
            }
            best = &normals[i];
            y = floorHeight;
            break;
        }
    }
    if (out != NULL) {
        *out = attr;
    }
    if (vec != NULL) {
        if (best != NULL) {
            *vec = *best;
        } else {
            vec->x = 0;
            vec->y = 0x1000;
            vec->z = 0;
        }
    }
    return y;
}

int GetFloorHeight(fx32 x, fx32 z, fx32 y, int allowedBelow, u32 mask, u8 *out) {
    return GetFloorHeightEx(x, z, y, allowedBelow, mask, out, NULL);
}

#pragma thumb on

u32 GetNearestSegmentAngle(void) {
    return AngleOfVector(gMapState.mCamera.mNearestSegmentStart.x - gMapState.mCamera.mNearestSegmentEnd.x,
                         gMapState.mCamera.mNearestSegmentStart.z - gMapState.mCamera.mNearestSegmentEnd.z);
}
