#pragma once

#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

// Runs the script of the sprite object `obj` (a Sprite) for one frame: switches to a requested state, executes the
// script's commands and returns the frame to show.
int UpdateSprite(void *obj);

// Clears the sprite object `obj` and starts it on the script `script`.
void StartSprite(void *obj, void *script);

// Queues the frame `spriteId` of a sprite at (x, y) with priority `prio`; `unused` is not used.
int DrawSpriteReturnOne(int spriteId, int x, int y, int prio, int unused, int layer);

#ifdef __cplusplus
}
#endif
