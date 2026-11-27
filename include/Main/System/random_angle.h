// Side header of system_init.c: random numbers, bit reads, angle helpers and the save store's block sizes.
#pragma once

#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

u32 NextRandom(void);
u32 RandomRange(u32 lo, u32 hi);
void MixRandomSeed(void);
u32 ReadBits(const void *data, u32 lo, u32 hi);
u32 AngleDistance(u32 first, u32 second);
int AngleDelta(u32 start, u32 target);
BOOL IsAngleIncreasing(u16 to, u16 from);
u32 AngleHalfway(u16 target, u16 start);
u32 AngleOfVector(s32 vectorX, s32 vectorY);
int Cross2d(int ax, int ay, int bx, int by, int cx, int cy);
void WaitForSaveCallbackScreen(int flags);
int GetSaveBlockSize(u32 id);
int GetSaveFieldCount(void);
void *AllocSaveRecord(void);
void FreeSaveRecord(void *recordHolder);

#ifdef __cplusplus
}
#endif
