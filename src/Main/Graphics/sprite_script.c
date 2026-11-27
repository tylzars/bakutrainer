#include <nitro/mi.h>
#include <Main/Minigame/falling_blocks.h>
#include <Main/Graphics/texture_blocks.h>
#include <Main/Graphics/sprite_script.h>
#include <Main/System/system_init.h>
// Bit 0 of the sprite's compare flags: the last SPRITE_CMD_COMPARE_REG found its two values equal.
#define SPRITE_COMPARE_EQUAL 1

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

    duration = sprite->mDuration;
    requestedStates = sprite->mRequestedStates;
    for (;;) {
        mask = sprite->mRequestedStates & sprite->mStates;
        if (mask != 0) {
            best = -1;
            i = 0;
            if (mask != 0) {
                cur = sprite->mStateKey;
                for (; mask != 0; i++, mask >>= 1) {
                    key = sprite->mStateKeys[i];
                    if ((mask & 1) && key != cur && (key >> 8) >= (cur >> 8)) {
                        if (best == -1 || (key >> 8) >= (bestKey >> 8)) {
                            bestKey = key;
                            best = i;
                        }
                    }
                }
            }
            if (best != -1) {
                sprite->mCommand = sprite->mStateCommands[best];
                sprite->mStateKey = sprite->mStateKeys[best];
                sprite->mElapsed = 1;
                sprite->mDuration = 1;
                sprite->mReturnStates = 0;
            }
        }
        if (sprite->mReturnStates != (sprite->mRequestedStates & sprite->mReturnStates)) {
            sprite->mReturnStates = 0;
            sprite->mCommand = sprite->mReturnCommand;
            sprite->mElapsed = sprite->mDuration;
        } else if (sprite->mDuration <= 31) {
            sprite->mElapsed += 1;
        } else {
            int step = 167;
            if (gSystemState.mFlags & 0x40) {
                s8 extraSteps = gSystemState.mExtraSteps;
                if (extraSteps > 0) {
                    step += extraSteps * step;
                }
            }
            sprite->mElapsed += step;
        }
        sprite->mRequestedStates = 0;
        while (sprite->mElapsed >= sprite->mDuration) {
            command = sprite->mCommand;
            scriptWord = *command;
            if (scriptWord > 0xfff0) {
                switch (scriptWord) {
                    case SPRITE_CMD_SET_SPEED:
                        sprite->mCommand++;
                        duration = *sprite->mCommand++;
                        sprite->mElapsed = 1;
                        sprite->mDuration = 1;
                        break;
                    case SPRITE_CMD_SET_STATE:
                        sprite->mCommand++;
                        scriptWord = *sprite->mCommand++;
                        if (scriptWord != 0xffff) {
                            sprite->mStateKey = scriptWord;
                        }
                        sprite->mReturnStates = 0;
                        sprite->mSpriteIdHigh = 0;
                        break;
                    case SPRITE_CMD_END:
                        sprite->mEnded = TRUE;
                        return sprite->mSpriteId;
                    case SPRITE_CMD_RESET:
                        sprite->mCommand = command + 1;
                        sprite->mStates = 0;
                        sprite->mReturnStates = 0;
                        sprite->mSpriteIdHigh = 0;
                        sprite->mCompareFlags = 0;
                        break;
                    case SPRITE_CMD_ADD_STATE:
                        sprite->mStates |= 1 << command[1];
                        sprite->mStateCommands[sprite->mCommand[1]] =
                            (const u16 *) ((u8 *) sprite->mCommand + (s16) sprite->mCommand[2] + 4);
                        sprite->mStateKeys[sprite->mCommand[1]] = sprite->mCommand[3];
                        sprite->mCommand += 4;
                        break;
                    case SPRITE_CMD_JUMP:
                        sprite->mCommand = (const u16 *) ((u8 *) command + (s16) command[1] + 2);
                        break;
                    case SPRITE_CMD_SET_REG:
                        sprite->mRegs[command[1]] = command[2];
                        sprite->mCommand += 3;
                        break;
                    case SPRITE_CMD_COPY_REG:
                        sprite->mRegs[command[1] >> 8] = sprite->mRegs[command[1] & 0x7f];
                        sprite->mCommand += 2;
                        break;
                    case SPRITE_CMD_REQUEST_STATE:
                        sprite->mCommand++;
                        scriptWord = *sprite->mCommand++;
                        if (scriptWord != 0xffff) {
                            requestedStates |= 1 << scriptWord;
                        }
                        sprite->mRequestedStates = requestedStates;
                        sprite->mStateKey = 0;
                        goto next;
                    case SPRITE_CMD_SET_RETURN:
                        sprite->mReturnStates |= 1 << command[1];
                        sprite->mReturnCommand =
                            (const u16 *) ((u8 *) sprite->mCommand + (s16) sprite->mCommand[2] + 4);
                        sprite->mCommand += 3;
                        break;
                    case SPRITE_CMD_SET_FRAME_HIGH:
                        sprite->mSpriteIdHigh = command[1];
                        sprite->mCommand += 2;
                        break;
                    case SPRITE_CMD_COMPARE_REG:
                        sprite->mCompareFlags &= ~SPRITE_COMPARE_EQUAL;
                        if (sprite->mCommand[2] == sprite->mRegs[sprite->mCommand[1]]) {
                            sprite->mCompareFlags |= SPRITE_COMPARE_EQUAL;
                        }
                        sprite->mCommand += 3;
                        break;
                    case SPRITE_CMD_JUMP_IF_EQUAL:
                        if (sprite->mCompareFlags & SPRITE_COMPARE_EQUAL) {
                            sprite->mCommand = (const u16 *) ((u8 *) command + (s16) command[1] + 2);
                        } else {
                            sprite->mCommand = command + 2;
                        }
                        break;
                    case SPRITE_CMD_JUMP_IF_NOT_EQUAL:
                        if (!(sprite->mCompareFlags & SPRITE_COMPARE_EQUAL)) {
                            sprite->mCommand = (const u16 *) ((u8 *) command + (s16) command[SPRITE_COMPARE_EQUAL] + 2);
                        } else {
                            sprite->mCommand = command + 2;
                        }
                        break;
                }
            } else {
                sprite->mElapsed -= sprite->mDuration;
                sprite->mSpriteId = *sprite->mCommand++ | (sprite->mSpriteIdHigh << 16);
            }
        }
        sprite->mDuration = duration;
        return sprite->mSpriteId;
    next:;
    }
}

void StartSprite(void *obj, void *script) {
    Sprite *sprite = obj;

    MI_CpuFill8(sprite, 0, sizeof(Sprite));
    sprite->mCommand = script;
    sprite->mDuration = 1;
    sprite->mElapsed = 1;
}

// Queues the frame `spriteId` of a sprite at (x, y) with priority `prio`; `unused` is not used.
BOOL DrawSpriteReturnOne(int spriteId, int x, int y, int prio, int unused, int layer) {
    DrawSprite(spriteId, x, y, prio, layer);
    return TRUE;
}
