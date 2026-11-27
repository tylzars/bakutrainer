#include <nitro/mi.h>
#include <Main/Minigame/falling_blocks.h>
#include <Main/Graphics/texture_blocks.h>
#include <Main/Graphics/sprite_script.h>
#include <Main/System/system_init.h>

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

int UpdateSprite(void *obj) {
    Sprite *sprite = obj;
    u32 duration;
    u32 requestedStates;
    u32 mask;
    int best;
    int i;
    u32 bestKey;
    u32 cur;
    u32 key;
    const u16 *command;
    u32 scriptWord;

    duration = sprite->mUnk_da;
    requestedStates = sprite->mUnk_14;
    for (;;) {
        mask = sprite->mUnk_14 & sprite->mUnk_10;
        if (mask != 0) {
            best = -1;
            i = 0;
            if (mask != 0) {
                cur = sprite->mUnk_d8;
                for (; mask != 0; i++, mask >>= 1) {
                    key = sprite->mUnk_98[i];
                    if ((mask & 1) && key != cur && (key >> 8) >= (cur >> 8)) {
                        if (best == -1 || (key >> 8) >= (bestKey >> 8)) {
                            bestKey = key;
                            best = i;
                        }
                    }
                }
            }
            if (best != -1) {
                sprite->mUnk_00 = sprite->mUnk_18[best];
                sprite->mUnk_d8 = sprite->mUnk_98[best];
                sprite->mUnk_dc = 1;
                sprite->mUnk_da = 1;
                sprite->mUnk_0c = 0;
            }
        }
        if (sprite->mUnk_0c != (sprite->mUnk_14 & sprite->mUnk_0c)) {
            sprite->mUnk_0c = 0;
            sprite->mUnk_00 = sprite->mUnk_08;
            sprite->mUnk_dc = sprite->mUnk_da;
        } else if (sprite->mUnk_da <= 31) {
            sprite->mUnk_dc += 1;
        } else {
            int step = 167;
            if (gSystemState.mFlags & 0x40) {
                s8 extraSteps = gSystemState.mExtraSteps;
                if (extraSteps > 0) {
                    step += extraSteps * step;
                }
            }
            sprite->mUnk_dc += step;
        }
        sprite->mUnk_14 = 0;
        while (sprite->mUnk_dc >= sprite->mUnk_da) {
            command = sprite->mUnk_00;
            scriptWord = *command;
            if (scriptWord > 0xfff0) {
                switch (scriptWord) {
                    case SPRITE_CMD_SET_SPEED:
                        sprite->mUnk_00++;
                        duration = *sprite->mUnk_00++;
                        sprite->mUnk_dc = 1;
                        sprite->mUnk_da = 1;
                        break;
                    case SPRITE_CMD_SET_STATE:
                        sprite->mUnk_00++;
                        scriptWord = *sprite->mUnk_00++;
                        if (scriptWord != 0xffff) {
                            sprite->mUnk_d8 = scriptWord;
                        }
                        sprite->mUnk_0c = 0;
                        sprite->mUnk_df = 0;
                        break;
                    case SPRITE_CMD_END:
                        sprite->mUnk_de = 1;
                        return sprite->mUnk_04;
                    case SPRITE_CMD_RESET:
                        sprite->mUnk_00 = command + 1;
                        sprite->mUnk_10 = 0;
                        sprite->mUnk_0c = 0;
                        sprite->mUnk_df = 0;
                        sprite->mUnk_e0 = 0;
                        break;
                    case SPRITE_CMD_ADD_STATE:
                        sprite->mUnk_10 |= 1 << command[1];
                        sprite->mUnk_18[sprite->mUnk_00[1]] =
                            (const u16 *) ((u8 *) sprite->mUnk_00 + (s16) sprite->mUnk_00[2] + 4);
                        sprite->mUnk_98[sprite->mUnk_00[1]] = sprite->mUnk_00[3];
                        sprite->mUnk_00 += 4;
                        break;
                    case SPRITE_CMD_JUMP:
                        sprite->mUnk_00 = (const u16 *) ((u8 *) command + (s16) command[1] + 2);
                        break;
                    case SPRITE_CMD_SET_REG:
                        sprite->mUnk_e2[command[1]] = command[2];
                        sprite->mUnk_00 += 3;
                        break;
                    case SPRITE_CMD_COPY_REG:
                        sprite->mUnk_e2[command[1] >> 8] = sprite->mUnk_e2[command[1] & 0x7f];
                        sprite->mUnk_00 += 2;
                        break;
                    case SPRITE_CMD_REQUEST_STATE:
                        sprite->mUnk_00++;
                        scriptWord = *sprite->mUnk_00++;
                        if (scriptWord != 0xffff) {
                            requestedStates |= 1 << scriptWord;
                        }
                        sprite->mUnk_14 = requestedStates;
                        sprite->mUnk_d8 = 0;
                        goto next;
                    case SPRITE_CMD_SET_RETURN:
                        sprite->mUnk_0c |= 1 << command[1];
                        sprite->mUnk_08 = (const u16 *) ((u8 *) sprite->mUnk_00 + (s16) sprite->mUnk_00[2] + 4);
                        sprite->mUnk_00 += 3;
                        break;
                    case SPRITE_CMD_SET_FRAME_HIGH:
                        sprite->mUnk_df = command[1];
                        sprite->mUnk_00 += 2;
                        break;
                    case SPRITE_CMD_COMPARE_REG:
                        sprite->mUnk_e0 &= ~1;
                        if (sprite->mUnk_00[2] == sprite->mUnk_e2[sprite->mUnk_00[1]]) {
                            sprite->mUnk_e0 |= 1;
                        }
                        sprite->mUnk_00 += 3;
                        break;
                    case SPRITE_CMD_JUMP_IF_EQUAL:
                        if (sprite->mUnk_e0 & 1) {
                            sprite->mUnk_00 = (const u16 *) ((u8 *) command + (s16) command[1] + 2);
                        } else {
                            sprite->mUnk_00 = command + 2;
                        }
                        break;
                    case SPRITE_CMD_JUMP_IF_NOT_EQUAL:
                        if (!(sprite->mUnk_e0 & 1)) {
                            sprite->mUnk_00 = (const u16 *) ((u8 *) command + (s16) command[1] + 2);
                        } else {
                            sprite->mUnk_00 = command + 2;
                        }
                        break;
                }
            } else {
                sprite->mUnk_dc -= sprite->mUnk_da;
                sprite->mUnk_04 = *sprite->mUnk_00++ | (sprite->mUnk_df << 16);
            }
        }
        sprite->mUnk_da = duration;
        return sprite->mUnk_04;
    next:;
    }
}

void StartSprite(void *obj, void *script) {
    Sprite *sprite = obj;

    MI_CpuFill8(sprite, 0, sizeof(Sprite));
    sprite->mUnk_00 = script;
    sprite->mUnk_da = 1;
    sprite->mUnk_dc = 1;
}

// Queues the frame `spriteId` of a sprite at (x, y) with priority `prio`; `unused` is not used.
int DrawSpriteReturnOne(int spriteId, int x, int y, int prio, int unused, int layer) {
    DrawSprite(spriteId, x, y, prio, layer);
    return 1;
}
