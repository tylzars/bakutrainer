#pragma once

#include "types.h"

// Commands of a sprite script: a 16-bit word above 0xfff0 is a command, any other word is a frame to show.
#define SPRITE_CMD_SET_SPEED 0xffff
#define SPRITE_CMD_SET_STATE 0xfffe
#define SPRITE_CMD_END 0xfffd
#define SPRITE_CMD_RESET 0xfffc
#define SPRITE_CMD_ADD_STATE 0xfffb
#define SPRITE_CMD_JUMP 0xfffa
#define SPRITE_CMD_SET_REG 0xfff9
#define SPRITE_CMD_COPY_REG 0xfff8
#define SPRITE_CMD_REQUEST_STATE 0xfff7
#define SPRITE_CMD_SET_RETURN 0xfff6
#define SPRITE_CMD_SET_FRAME_HIGH 0xfff5
#define SPRITE_CMD_COMPARE_REG 0xfff4
#define SPRITE_CMD_JUMP_IF_EQUAL 0xfff3
#define SPRITE_CMD_JUMP_IF_NOT_EQUAL 0xfff2

#ifdef __cplusplus
extern "C" {
#endif

// Runs the script of the sprite object `obj` (a Sprite) for one frame: switches to a requested state, executes the
// script's commands and returns the frame to show.
int UpdateSprite(void *obj);

// Clears the sprite object `obj` and starts it on the script `script`.
void StartSprite(void *obj, void *script);

// Queues the frame `spriteId` of a sprite at (x, y) with priority `prio`; `unused` is not used.
BOOL DrawSpriteReturnOne(int spriteId, int x, int y, int prio, int unused, int layer);

#ifdef __cplusplus
}
#endif
