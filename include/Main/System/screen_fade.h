#pragma once

#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

// Fade state of a screen (SystemState mFadeState, one per screen; IsFadeState compares it). The level register is at
// its top value (0x8011), stepping down to 0, stepping up to the top, or at 0.
#define FADE_STATE_FADED 0
#define FADE_STATE_TO_CLEAR 1
#define FADE_STATE_TO_FADED 2
#define FADE_STATE_CLEAR 3

// Entry of a circular doubly linked list of 16-bit indices; entry 0 is the list head.
typedef struct IndexNode16 {
    u8 mUnk_00[0xa];
    u16 mPrev;
    u16 mNext;
    u8 mUnk_0e[2];
} IndexNode16;

void SetupImageLayer(int layers, int colorMode, u32 width, u32 height);
u8 *UploadPalette(u8 *palette, u32 count, int firstIndex, int layers);
void UpdateFade(void);
void RunImageWithSprite(int paletteFile, int tableFile, int blockFile, u16 image, u16 sprite);
BOOL IsFadeState(int layers, int state);
BOOL TestBits(int value, int mask);
void StartFade(int layers);
void StartFadeClear(int layers);
void FadeClearAndWait(int layers);
void FadeAndWait(int layers);
void SetFaded(int layers);
void SetFadeClear(int layers);
BOOL UpdateWaitForReleaseOrTimeout(u32 *frames, int *touched, u32 minFrames, u32 maxFrames, int layers);
void RunImage(int imageId, int minFrames, int maxFrames, int fadeMode, int layers);
void MoveIndexNode16ToEnd(IndexNode16 *list, u32 index);

typedef struct IndexNode {
    u16 mUnk_00;
    u16 mPrev;
    u16 mNext;
    u16 mUnk_06;
} IndexNode;
void MoveIndexNodeToEnd(IndexNode *list, u32 index);
#ifdef __cplusplus
}
#endif
