#pragma once

#include "types.h"
#include <nitro/fx.h>
#include <Main/System/system_init.h>

#ifdef __cplusplus
extern "C" {
#endif

u32 FreeTexBlock(u32 index);
u32 RemoveLeastRecentTexCacheEntry(u32 node);
u32 AllocTexBlock(BlockHeapEntry *blocks, u32 size, u32 node);
u32 FindOrLoadTex(u32 kind, u32 key, u32 size, u32 srcSize);
u32 FreePlttBlock(u32 index);
u32 RemoveLeastRecentPlttCacheEntry(u32 node);
u32 AllocPlttBlock(BlockHeapEntry *blocks, u32 size, u32 node);
u32 FindOrLoadPltt(u32 kind, u32 key, u32 size);
void ApplyAnimTrack(u32 track, u16 *out, Vec3 *pos, Vec3 *scale, u32 nodeIndex, int *done, const PoseNode *node);
void ReadAnimFileNode(u16 file, u16 *rot, Vec3 *pos, Vec3 *scale, int frame, int nextFrame, int weight, int node);

#ifdef __cplusplus
}
#endif
