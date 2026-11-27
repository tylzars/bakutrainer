#include <Main/Minigame/stage_minigame.h>
#include <Main/Scene/battle_screen.h>
#include <Main/System/random_angle.h>
#include <Main/System/screen_fade.h>
#include <Main/System/game_math.h>
#include <Main/Scene/stage_progress.h>
#include <Main/System/game_util.h>
#include <Main/Scene/language_menu.h>
#include <Main/Scene/mode_select.h>
#include <Main/Scene/move_object.h>
#include <Main/System/prompt_screen.h>
#include <Main/System/sound_control.h>
#include <Main/Graphics/sprite_slots.h>
#include <Main/Scene/stage_info_panel.h>
#include <Main/System/state_flow.h>
#include <Main/Graphics/text_draw.h>
#include <Main/Graphics/model.h>
#include <Main/Graphics/texture_blocks.h>
#include <Main/Sound/wave_player.h>
#include <Main/Graphics/sprite_script.h>
#include <Main/Graphics/script_data.h>
#include <Main/System/system_init.h>
#include <Main/clib.h>
#include <nitro/fx.h>
#include <nitro/os.h>
#include <stdio.h>

// Largest x and y position (8 fractional bits) of the steered object; a particle counts as entered once it is inside
// them, and bounces at the same x and at 0xc000 in y.
#define PLAY_AREA_MAX_X 0xff00
#define PLAY_AREA_MAX_Y 0xbf00
// Speed limit of the steered object on each axis, and what a held key adds and an idle axis loses per frame.
#define STEER_SPEED_LIMIT 51200
#define STEER_ACCEL 0x1000
#define STEER_DECEL 0x300
// Frames a particle split off by a facing hit ignores facing hits.
#define PARTICLE_FACING_HIT_FRAMES 16
// Squared distance from the steered object within which a particle gets a facing hit, and a near hit.
#define PARTICLE_FACING_HIT_DIST_SQ 576
#define PARTICLE_NEAR_HIT_DIST_SQ 196
// Widest angle between the object's facing and the way the particle came for a facing hit.
#define PARTICLE_FACING_HIT_ANGLE 16000
SlotNodeStages gSlotNodeStages;
ParticleGame gParticleGame;

void SetupSlotNodeStages(void) {
    SlotNodeStagesState *sel = &gSlotNodeStages.mIn;
    ResetAndSetupGraphics(1, 0, 0x1c8, 0x100, 16, 0, 130);
    SetupGxDisplay();
    StartSlotNodeStagesState(SLOT_NODE_STATE_SPRITES);
    gSlotNodeStages.mIn.mStageIndex = 0;
    gSlotNodeStages.mIn.mStageInfosOutClear = IsStageInfosOutClear();
    gSlotNodeStages.mIn.mUnk_20 = -1;
    gSlotNodeStages.mIn.mUnk_24 = 0;
    SetupSharedModel(gSlotNodeStages.mIn.mStageInfosOutClear ? 11 : 0, 0);
    RequestTrack(sel->mStageInfosOutClear ? 8 : 7, 102);
}

void LeaveSlotNodeStages(void) {
    ResetScreenObjAndAnimSlots();
}

void UpdateSlotNodeStages(void) {
    SlotNodeStagesState *sel = &gSlotNodeStages.mIn;
    int done = FALSE;
    int id;
    DrawSharedModel();
    if (gSlotNodeStages.mIn.mButton101Visible == TRUE) {
        DrawButton(255, 161, 0x101, 21, 0, 0, 0x17d, 1);
    }
    if (sel->mButton102Visible == TRUE) {
        DrawButton(0, 161, 0x102, 14, 0, 0, 90, 1);
    }
    switch (sel->mState) {
        case SLOT_NODE_STATE_SPRITES:
            id = sel->mStateFrames + 0xfa8;
            DrawSprite(id, 127, 88, 255, 2);
            UpdateSlotNodeStagesState();
            if (id == 0xfb3) {
                StartSlotNodeStagesState(SLOT_NODE_STATE_SLOTS);
                sel->mStageIndex = 0;
            }
            break;
        case SLOT_NODE_STATE_SLOTS:
            DrawSprite(0xfb3, 127, 88, 255, 2);
            UpdateSlotNodeStagesState();
            if (TestButton(0x20000000, 0x101)) {
                if (gGameWork.mNodeStageCount) {
                    StartSlotNodeStagesState(SLOT_NODE_STATE_NODES);
                    sel->mStageIndex = 0;
                } else {
                    done = TRUE;
                }
            }
            break;
        case SLOT_NODE_STATE_NODES:
            DrawSprite(0xfb3, 127, 88, 255, 2);
            UpdateSlotNodeStagesState();
            if (TestButton(0x20000000, 0x101)) {
                sel->mStageIndex++;
                if (sel->mStageIndex < gGameWork.mNodeStageCount) {
                    StartSlotNodeStagesState(SLOT_NODE_STATE_NODES);
                } else {
                    done = TRUE;
                }
            }
            break;
        case 3:
        case 4:
            break;
    }
    if (done == FALSE) {
        if (IsFadeState(3, FADE_STATE_CLEAR) == 1) {
            u32 i;
            sel->mStateFrames++;
            for (i = 0; i < 3; i++) {
                if (sel->mLevels[i] != STAGE_LEVEL_FULL) {
                    AddLevel(&sel->mLevels[i], 0x400);
                    break;
                }
            }
        }
    } else {
        if (IsStageInfosOutClear() == 0) {
            if (IsReachedNodeSelected() == 1) {
                int prompt = GetNodeValue(gGameWork.mSelectedNodeIndex, 4);
                if (gGameWork.mReachedNodeIndex == 24) {
                    gGameWork.mLastNodeDone = TRUE;
                    gGameWork.mViewerReturnsToMap = TRUE;
                    StartPrompt(prompt, 24);
                } else {
                    gGameWork.mReachedNodeIndex++;
                    StartPrompt(prompt, 10);
                }
            } else {
                PushState(GAME_STATE_STAGE_MAP);
                PopState();
            }
        } else {
            PushState(GAME_STATE_STAGE_MAP);
            PopState();
        }
        gGameWork.mSaveRequested = TRUE;
    }
}

void StartSlotNodeStagesState(int state) {
    u32 i;
    SlotNodeStagesState *sel;
    gSlotNodeStages.mIn.mState = state;
    gSlotNodeStages.mIn.mButton101Visible = FALSE;
    gSlotNodeStages.mIn.mButton102Visible = FALSE;
    gSlotNodeStages.mIn.mStateFrames = 0;
    sel = &gSlotNodeStages.mIn;
    for (i = 0; i < 3; i++) {
        sel->mLevels[i] = 0;
    }
}

// Does the current state's step: draws its stages and moves on to the next one.
void UpdateSlotNodeStagesState(void) {
    SlotNodeStagesState *sel = &gSlotNodeStages.mIn;
    u32 slot;
    int id;
    switch (gSlotNodeStages.mIn.mState) {
        case SLOT_NODE_STATE_SPRITES:
            sel->mButton101Visible = FALSE;
            return;
        case SLOT_NODE_STATE_SLOTS: {
            DrawText(127, 37, gFont0751, GetText(51), 2, 256, 16, 2);
            for (slot = 0; slot <= sel->mStageIndex && slot < 3; slot++) {
                u32 levels[3];
                u32 k;
                int x, y, flagSpriteX, flagSpriteY;
                StageRec *rec;
                // x holds the stage id until its record is found, then the x position
                x = gGameWork.mSlotStages[slot];
                if (slot < sel->mStageIndex) {
                    for (k = 0; k < 3; k++) {
                        levels[k] = STAGE_LEVEL_FULL;
                    }
                } else {
                    for (k = 0; k < 3; k++) {
                        levels[k] = sel->mLevels[k];
                    }
                    if (x == -1 ||
                        (!(gGameWork.mBattleSlotFlags[slot] & BATTLE_SLOT_GRADE_UP) &&
                         sel->mLevels[1] == STAGE_LEVEL_FULL) ||
                        ((gGameWork.mBattleSlotFlags[slot] & BATTLE_SLOT_GRADE_UP) &&
                         sel->mLevels[2] == STAGE_LEVEL_FULL)) {
                        sel->mStageIndex = sel->mStageIndex + 1;
                        StartSlotNodeStagesState(SLOT_NODE_STATE_SLOTS);
                    }
                }
                if (x == -1) {
                    continue;
                }
                if (x == -1 || x >= 39) {
                    OS_Terminate();
                }
                rec = &gStages[x];
                x = 127;
                if (slot == 0) {
                    x -= 76;
                } else if (slot == 2) {
                    x += 76;
                }
                y = MapRangeFromZero(levels[0], STAGE_LEVEL_FULL, -32, 106);
                DrawSprite(rec->mInfo.mStageId + 0x1089, x, y, gSystemState.mTextDrawOrder - 4, 2);
                DrawSprite(0x1088, x, 106, gSystemState.mTextDrawOrder - 2, 2);
                if (slot == 0) {
                    flagSpriteX = MapRangeFromZero(levels[1], STAGE_LEVEL_FULL, -128, x);
                    flagSpriteY = 121;
                } else if (slot == 1) {
                    flagSpriteX = x;
                    flagSpriteY = MapRangeFromZero(levels[1], STAGE_LEVEL_FULL, 208, 121);
                } else {
                    flagSpriteX = MapRangeFromZero(levels[1], STAGE_LEVEL_FULL, 384, x);
                    flagSpriteY = 121;
                }
                if (!(gGameWork.mBattleSlotFlags[slot] & BATTLE_SLOT_NOT_PICKED)) {
                    if (gGameWork.mBattleSlotFlags[slot] & BATTLE_SLOT_KEPT) {
                        id = gLanguageMicAndSaveSlot.mLanguage + 0xfd9;
                    } else {
                        id = gLanguageMicAndSaveSlot.mLanguage + 0xfd0;
                    }
                } else {
                    id = 0xfd6;
                }
                DrawSprite(id, flagSpriteX, flagSpriteY, gSystemState.mTextDrawOrder - 4, 2);
                if (gGameWork.mBattleSlotFlags[slot] & BATTLE_SLOT_GRADE_UP) {
                    gGameWork.mUnk_c6c[slot] = -1;
                    if (slot == 0) {
                        x = MapRangeFromZero(levels[2], STAGE_LEVEL_FULL, -128, x);
                        y = 48;
                    } else if (slot == 1) {
                        y = MapRangeFromZero(levels[2], STAGE_LEVEL_FULL, -128, 48);
                    } else {
                        x = MapRangeFromZero(levels[2], STAGE_LEVEL_FULL, 384, x);
                        y = 48;
                    }
                    DrawSprite(0xfca, x, y, gSystemState.mTextDrawOrder - 8, 2);
                    DrawSprite(gSystemState.mElapsedFrames / 4 % 9 + 0x11ad, x + 14, y + 24,
                               gSystemState.mTextDrawOrder - 6, 2);
                }
            }
            if (sel->mStageIndex == 3) {
                sel->mButton101Visible = TRUE;
            }
            return;
        }
        case SLOT_NODE_STATE_NODES: {
            StageRec *rec;
            id = gGameWork.mNodeStages[sel->mStageIndex];
            if (id == -1 || id >= 39) {
                OS_Terminate();
            }
            rec = &gStages[id];
            DrawText(127, 37, gFont0751, GetText(50), 2, 256, 16, 2);
            DrawSprite(rec->mInfo.mStageId + 0x1089, 127, MapRangeFromZero(sel->mLevels[0], STAGE_LEVEL_FULL, -32, 106),
                       gSystemState.mTextDrawOrder - 4, 2);
            DrawSprite(0x1088, 127, 106, gSystemState.mTextDrawOrder - 2, 2);
            DrawText(127, MapRangeFromZero(sel->mLevels[0], STAGE_LEVEL_FULL, 208, 135), gFont02f6,
                     GetText(rec->mInfo.mStageId + 98), 2, 256, 16, 2);
            if (sel->mLevels[0] == STAGE_LEVEL_FULL) {
                sel->mButton101Visible = TRUE;
            }
            return;
        }
        case 3:
        case 4:
            break;
    }
}

int GetParticleKindValue(int row, int column) {
    return GetFileValue(0xd5f, column + row * 10);
}

int GetParticleGameValue(int tableRow, int column) {
    return GetFileValue(0xd60, column + tableRow * 20);
}

// SetDrawParams with the angle stored as mSecondAngle and the first angle (mUnk_38) cleared.
void SetDrawParamsSecondAngle(DrawParams *drawParams, u32 posX, u32 posY, u32 posZ, s32 scale, u16 secondAngle,
                              u8 drawMode, u8 frame, s32 flags) {
    drawParams->mPolyIdOffset = 0;
    drawParams->mScale = scale;
    drawParams->mNegateScaleZ = FALSE;
    drawParams->mNegateScaleX = drawParams->mNegateScaleZ;
    drawParams->mUnk_38 = 0;
    drawParams->mSecondAngle = secondAngle;
    drawParams->mThirdAngle = 0;
    drawParams->mDrawMode = drawMode;
    drawParams->mPos.x = posX;
    drawParams->mPos.z = posZ;
    drawParams->mPos.y = posY;
    if (flags & 0x100) {
        drawParams->mTexAnimMask = -1;
        drawParams->mMatAnimMask = -1;
        drawParams->mSrtAnimMask = -1;
    } else {
        drawParams->mTexAnimMask = 0;
        drawParams->mMatAnimMask = 0;
        drawParams->mSrtAnimMask = 0;
    }
    drawParams->mDrawFrame = frame;
}

void UpdateAndDrawModelOrthoSecondAngle(Model *obj, u32 posX, u32 posY, s32 scale, u16 secondAngle, s32 flags) {
    DrawParams params;
    SetDrawParamsSecondAngle(&params, posX, posY, 0, scale, secondAngle, 4, 255, flags);
    UpdateModelScript(obj);
    DrawModelFileEx(obj->mId, &params, obj, flags);
}

void DrawModelFileOrthoSecondAngle(u16 id, u32 posX, u32 posY, u32 posZ, s32 scale, u16 secondAngle, u8 frame,
                                   s32 flags) {
    DrawParams params;
    SetDrawParamsSecondAngle(&params, posX, posY, posZ, scale, secondAngle, 4, frame, flags);
    DrawModelFileEx(id, &params, NULL, flags);
}

// Picks a kind by a roll of 1..100 against the kind weights; -1 when no weight covers the roll.
int PickParticleKind(void) {
    u8 kind;
    u8 sum = 0;
    u8 roll = RandomRange(1, 100);
    for (kind = 0; kind < PARTICLE_KIND_COUNT; kind++) {
        u32 weight = gParticleGame.mWeights[0][kind];
        sum += weight;
        if (weight != 0 && roll <= sum) {
            return kind;
        }
    }
    return -1;
}

BOOL AddParticle(Particle *src, int kind) {
    int i;
    for (i = 0; i < PARTICLE_COUNT; i++) {
        Particle *particle = &gParticleGame.mParts[i];
        if (particle->mPresent == FALSE) {
            if (src != NULL) {
                *particle = *src;
                gParticleGame.mCount++;
                return TRUE;
            }
            particle->mPresent = TRUE;
            particle->mEntered = FALSE;
            particle->mFacingHitTimer = 0;
            if (kind < 0) {
                particle->mKind = PickParticleKind();
            } else {
                if (kind >= PARTICLE_KIND_COUNT) {
                    OS_Terminate();
                }
                particle->mKind = kind;
            }
            if (particle->mKind >= 3) {
                u32 j;
                u32 near = 0;
                u8 mask = 0;
                u8 list[4];
                u8 listCount;
                u8 pick;
                for (j = 0; j < PARTICLE_COUNT; j++) {
                    if (gParticleGame.mParts[j].mPresent != FALSE && gParticleGame.mParts[j].mKind == 3) {
                        near++;
                    }
                }
                if (near <= 3) {
                    u32 k;
                    if (gParticleGame.mX >> 8 > 128) {
                        mask |= 1;
                    }
                    if (gParticleGame.mY >> 8 > 96) {
                        mask |= 2;
                    }
                    listCount = 0;
                    for (k = 0; k < 4; k++) {
                        if (k != mask) {
                            list[listCount] = k;
                            listCount++;
                        }
                    }
                    pick = list[RandomRange(0, 2)];
                    particle->mPos.x = RandomRange(0, 64) + 32;
                    particle->mPos.y = RandomRange(0, 32) + 32;
                    if (pick & 1) {
                        particle->mPos.x += 128;
                    }
                    if (pick & 2) {
                        particle->mPos.y += 96;
                    }
                    particle->mPos.x <<= 8;
                    particle->mPos.y <<= 8;
                    particle->mVel.x = 0;
                    particle->mVel.y = 0;
                } else {
                    particle->mKind = 0;
                }
            }
            if (particle->mKind < 3) {
                int dx;
                int dy;
                int dist;
                particle->mPos.x = RandomRange(0, 0x13f) - 32;
                particle->mPos.y = RandomRange(0, 255) - 32;
                if (!(NextRandom() & 1)) {
                    particle->mPos.y = (NextRandom() & 1) == 0 ? -32 : 223;
                } else {
                    particle->mPos.x = (NextRandom() & 1) == 0 ? -32 : 287;
                }
                particle->mPos.x <<= 8;
                particle->mPos.y <<= 8;
                dx = (gParticleGame.mX - particle->mPos.x) >> 8;
                dy = (gParticleGame.mY - particle->mPos.y) >> 8;
                dist = SqrtU32(dx * dx + dy * dy);
                particle->mVel.x = ((int) RandomRange(gParticleGame.mWeights[1][particle->mKind],
                                                      gParticleGame.mWeights[2][particle->mKind]) *
                                    dx / (dist + 1))
                                   << 8;
                particle->mVel.y = ((int) RandomRange(gParticleGame.mWeights[1][particle->mKind],
                                                      gParticleGame.mWeights[2][particle->mKind]) *
                                    dy / (dist + 1))
                                   << 8;
            }
            StartSprite(&particle->mSprite, gSpriteScripts[particle->mKind + 6]);
            gParticleGame.mCount++;
            return TRUE;
        }
    }
    return FALSE;
}

// Points the velocity along angle and keeps its length.
void SetParticleDirection(Particle *particle, int angle) {
    int len = SqrtU32(particle->mVel.x * particle->mVel.x + particle->mVel.y * particle->mVel.y);
    int len2;
    particle->mVel.x = -FX_SinCosTable_[(angle >> 4) * 2];
    particle->mVel.y = -FX_SinCosTable_[(angle >> 4) * 2 + 1];
    len2 = SqrtU32(particle->mVel.x * particle->mVel.x + particle->mVel.y * particle->mVel.y);
    particle->mVel.x = particle->mVel.x * (len + 1) / (len2 + 1);
    particle->mVel.y = particle->mVel.y * (len + 1) / (len2 + 1);
}

// Removes the particle; with flag set it also adds an animation slot at its position (12 for kind 2, else 11).
void RemoveParticle(Particle *particle, int flag) {
    particle->mPresent = FALSE;
    if (flag) {
        if (particle->mKind == 2) {
            AddAnimObjSlotEx(12, 1 << 23, particle->mPos.x >> 8, particle->mPos.y >> 8, 0, 0, 30, 1);
        } else {
            AddAnimObjSlotEx(11, 1 << 23, particle->mPos.x >> 8, particle->mPos.y >> 8, 0, 0, 30, 1);
        }
    }
    gParticleGame.mCount--;
}

void ApplyParticleNearHit(Particle *particle) {
    char buf[32];
    switch (particle->mKind) {
        case 0:
        case 1:
        case 2: {
            u32 loss = 60000 * gParticleGame.mKindSeconds[particle->mKind] / 1000;
            if (loss >= gParticleGame.mEndTimer) {
                gParticleGame.mEndTimer = 1;
            } else {
                gParticleGame.mEndTimer -= loss;
            }
            sprintf(buf, "-%d'", gParticleGame.mKindSeconds[particle->mKind]);
            AddTextObjSlot(buf, 2, gFont02f6, 30, particle->mPos.x >> 8, particle->mPos.y >> 8, 0, -128, 100, 1, 0);
            PlayWaveKeepAlive(47, 100, 0, 64, 0xffff, 0);
            RemoveParticle(particle, TRUE);
            break;
        }
        case 3:
            AddCappedAt999Shifted(&gParticleGame.mScore, gParticleGame.mKindScores[particle->mKind], 0);
            RemoveParticle(particle, FALSE);
            PlayWaveKeepAlive(224, 100, 0, 64, 0xffff, 0);
            break;
        case 4:
            AddCappedAt5999(&gParticleGame.mEndTimer, 60000 * gParticleGame.mKindSeconds[particle->mKind] / 1000);
            sprintf(buf, "+%d'", gParticleGame.mKindSeconds[particle->mKind]);
            AddTextObjSlot(buf, 2, gFont02f6, 30, particle->mPos.x >> 8, particle->mPos.y >> 8, 0, -128, 100, 1, 0);
            RemoveParticle(particle, FALSE);
            PlayWaveKeepAlive(224, 100, 0, 64, 0xffff, 0);
            break;
    }
}

void ApplyParticleFacingHit(Particle *particle, int angle) {
    Particle child;
    u16 base;
    switch (particle->mKind) {
        case 3:
        case 4:
            ApplyParticleNearHit(particle);
            return;
        case 1:
            base = AngleHalfway(angle, gParticleGame.mAngle);
            child = *particle;
            child.mKind = 0;
            child.mFacingHitTimer = PARTICLE_FACING_HIT_FRAMES;
            SetParticleDirection(&child, base);
            StartSprite(&child.mSprite, gSpriteScripts[child.mKind + 6]);
            AddParticle(&child, -1);
            child = *particle;
            child.mKind = 0;
            child.mFacingHitTimer = PARTICLE_FACING_HIT_FRAMES;
            SetParticleDirection(&child, (u16) (base - 0x2000));
            StartSprite(&child.mSprite, gSpriteScripts[child.mKind + 6]);
            AddParticle(&child, -1);
            child = *particle;
            child.mKind = 0;
            child.mFacingHitTimer = PARTICLE_FACING_HIT_FRAMES;
            SetParticleDirection(&child, (u16) (base + 0x2000));
            StartSprite(&child.mSprite, gSpriteScripts[child.mKind + 6]);
            AddParticle(&child, -1);
            AddCappedAt999Shifted(&gParticleGame.mScore, gParticleGame.mKindScores[particle->mKind], 0);
            RemoveParticle(particle, TRUE);
            PlayWaveKeepAlive(217, 100, 0, 64, 0xffff, 0);
            return;
        case 0:
        case 2:
            AddCappedAt999Shifted(&gParticleGame.mScore, gParticleGame.mKindScores[particle->mKind], 0);
            RemoveParticle(particle, TRUE);
            PlayWaveKeepAlive(217, 100, 0, 64, 0xffff, 0);
            return;
    }
}

void DrawParticles(void) {
    int i;
    for (i = 0; i < PARTICLE_COUNT; i++) {
        Particle *particle = &gParticleGame.mParts[i];
        if (particle->mPresent) {
            UpdateSprite(&particle->mSprite);
            DrawSprite(particle->mSprite.mSpriteId + (1 << 23), particle->mPos.x >> 8, particle->mPos.y >> 8, 100, 1);
        }
    }
}

void UpdateParticles(void) {
    int i;
    for (i = 0; i < PARTICLE_COUNT; i++) {
        Particle *particle = &gParticleGame.mParts[i];
        Vec2i old;
        if (particle->mPresent == FALSE) {
            continue;
        }
        old = particle->mPos;
        particle->mPos.x += particle->mVel.x / 60;
        particle->mPos.y += particle->mVel.y / 60;
        if (particle->mEntered == FALSE) {
            if (particle->mPos.x > 0 && particle->mPos.x <= PLAY_AREA_MAX_X && particle->mPos.y > 0 &&
                particle->mPos.y <= PLAY_AREA_MAX_Y) {
                particle->mEntered = TRUE;
            }
        } else {
            int bounced = FALSE;
            int dx;
            int dy;
            int dist2;
            int flag;
            if (particle->mPos.x < 0) {
                bounced = TRUE;
                particle->mPos.x = 0;
                particle->mVel.x = -particle->mVel.x;
            } else if (particle->mPos.x > PLAY_AREA_MAX_X) {
                bounced = TRUE;
                particle->mPos.x = PLAY_AREA_MAX_X;
                particle->mVel.x = -particle->mVel.x;
            }
            if (particle->mPos.y < 0) {
                bounced = TRUE;
                particle->mPos.y = 0;
                particle->mVel.y = -particle->mVel.y;
            } else if (particle->mPos.y > 0xc000) {
                bounced = TRUE;
                particle->mPos.y = 0xc000;
                particle->mVel.y = -particle->mVel.y;
            }
            if (bounced) {
                PlayWaveKeepAlive(88, 100, 0, 64, 0xffff, 0);
            }
            dx = (particle->mPos.x - gParticleGame.mX) >> 8;
            dy = (particle->mPos.y - gParticleGame.mY) >> 8;
            dist2 = dx * dx + dy * dy;
            flag = FALSE;
            if (particle->mFacingHitTimer == 0) {
                if (dist2 <= PARTICLE_FACING_HIT_DIST_SQ) {
                    u16 angle =
                        0xffff - AngleOfVector((old.x - gParticleGame.mX) >> 8, (old.y - gParticleGame.mY) >> 8);
                    if (AngleDistance(gParticleGame.mAngle, angle) <= PARTICLE_FACING_HIT_ANGLE) {
                        flag = TRUE;
                        ApplyParticleFacingHit(particle, angle);
                    }
                }
            } else {
                particle->mFacingHitTimer--;
            }
            if (!flag && dist2 <= PARTICLE_NEAR_HIT_DIST_SQ) {
                ApplyParticleNearHit(particle);
            }
        }
    }
}

void SpawnParticles(void) {
    if (gParticleGame.mCount < gParticleGame.mParticleLimit) {
        if (gParticleGame.mSpawnTimer == 0) {
            AddParticle(NULL, -1);
            gParticleGame.mSpawnTimer = RandomRange(gParticleGame.mSpawnDelayMin, gParticleGame.mSpawnDelayLimit);
        } else {
            gParticleGame.mSpawnTimer--;
        }
    }
}

void SetupParticleGame(void) {
    s32 level = gGameWork.mSelectedStageIndex;
    int i;
    if (level < 0) {
        level = 0;
    }
    gParticleGame.mInfo = gStages[level].mInfo;
    gModeInfo.mTableRow = gParticleGame.mInfo.mGrade - 1;
    {
        BOOL ok = FALSE;
        if (gModeInfo.mTableRow >= 0 && gModeInfo.mTableRow < 12) {
            ok = TRUE;
        }
        if (ok == FALSE) {
            OS_Terminate();
        }
    }
    ResetAndSetupGraphics(0, 0, gParticleGame.mInfo.mStageId + 0xdb3, 0x100, 16, 1, 130);
    SetupGxDisplay();
    RequestTrack(2, 0x4c);
    gParticleGame.mAngle = 0;
    gParticleGame.mX = 0x8000;
    gParticleGame.mY = 0x6000;
    gParticleGame.mVelX = 0;
    gParticleGame.mVelY = 0;
    InitModel(&gParticleGame.mModel, 0, 0, 0, gSceneModelScripts[8]);
    for (i = 0; i < PARTICLE_COUNT; i++) {
        gParticleGame.mParts[i].mPresent = FALSE;
    }
    gParticleGame.mCount = 0;
    gParticleGame.mKindScores[0] = GetParticleKindValue(0, 2);
    gParticleGame.mKindSeconds[0] = GetParticleKindValue(0, 3);
    gParticleGame.mKindScores[1] = GetParticleKindValue(0, 4);
    gParticleGame.mKindSeconds[1] = GetParticleKindValue(0, 5);
    gParticleGame.mKindScores[2] = GetParticleKindValue(0, 6);
    gParticleGame.mKindSeconds[2] = GetParticleKindValue(0, 7);
    gParticleGame.mKindScores[3] = GetParticleKindValue(0, 8);
    gParticleGame.mKindSeconds[3] = GetParticleKindValue(0, 9);
    gParticleGame.mKindScores[4] = GetParticleKindValue(0, 10);
    gParticleGame.mKindSeconds[4] = GetParticleKindValue(0, 11);
    gParticleGame.mParticleLimit = GetParticleGameValue(gModeInfo.mTableRow, 2);
    gParticleGame.mEndFrameCount = GetParticleGameValue(gModeInfo.mTableRow, 3) * 60000 / 1000;
    gParticleGame.mScoreThreshold = GetParticleGameValue(gModeInfo.mTableRow, 4);
    gParticleGame.mSpawnDelayMin = GetParticleGameValue(gModeInfo.mTableRow, 5) * 60 / 1000;
    gParticleGame.mSpawnDelayLimit = GetParticleGameValue(gModeInfo.mTableRow, 6) * 60 / 1000;
    gParticleGame.mWeights[0][0] = GetParticleGameValue(gModeInfo.mTableRow, 7);
    gParticleGame.mWeights[1][0] = GetParticleGameValue(gModeInfo.mTableRow, 8);
    gParticleGame.mWeights[2][0] = GetParticleGameValue(gModeInfo.mTableRow, 9);
    gParticleGame.mWeights[0][1] = GetParticleGameValue(gModeInfo.mTableRow, 10);
    gParticleGame.mWeights[1][1] = GetParticleGameValue(gModeInfo.mTableRow, 11);
    gParticleGame.mWeights[2][1] = GetParticleGameValue(gModeInfo.mTableRow, 12);
    gParticleGame.mWeights[0][2] = GetParticleGameValue(gModeInfo.mTableRow, 13);
    gParticleGame.mWeights[1][2] = GetParticleGameValue(gModeInfo.mTableRow, 14);
    gParticleGame.mWeights[2][2] = GetParticleGameValue(gModeInfo.mTableRow, 15);
    gParticleGame.mWeights[0][3] = GetParticleGameValue(gModeInfo.mTableRow, 16);
    gParticleGame.mWeights[1][3] = GetParticleGameValue(gModeInfo.mTableRow, 17);
    gParticleGame.mWeights[2][3] = GetParticleGameValue(gModeInfo.mTableRow, 18);
    gParticleGame.mWeights[0][4] = GetParticleGameValue(gModeInfo.mTableRow, 19);
    gParticleGame.mWeights[1][4] = GetParticleGameValue(gModeInfo.mTableRow, 20);
    gParticleGame.mWeights[2][4] = GetParticleGameValue(gModeInfo.mTableRow, 21);
    gParticleGame.mUnk_0000 = 0;
    gParticleGame.mEndTimer = gParticleGame.mEndFrameCount;
    gParticleGame.mScore = 0;
    gParticleGame.mSpawnTimer = 180;
    StartModeSlide(TRUE, FALSE);
}

void DrawParticleGame(void) {
    DrawModeScoreAndTime(gGameWork.mSelectedStageIndex, gParticleGame.mScore, gModeSelectState.mScoreThreshold,
                         gParticleGame.mEndTimer, 2);
    DrawModelFileOrthoSecondAngle(gParticleGame.mInfo.mKind + 0xd28, 256, 0, 0x1000, 0x1000, 0, 255, 256);
    DrawModelFileOrthoSecondAngle(gParticleGame.mInfo.mStageId + 0xd31, gParticleGame.mX >> 8, gParticleGame.mY >> 8, 0,
                                  0x6000, gParticleGame.mAngle, 255, 0);
    DrawModelFileOrthoSecondAngle(0xd2e, gParticleGame.mX >> 8, gParticleGame.mY >> 8, 0, 0x6000, 0, 255, 0);
    UpdateAndDrawModelOrthoSecondAngle(&gParticleGame.mModel, gParticleGame.mX >> 8, gParticleGame.mY >> 8, 0x6000,
                                       gParticleGame.mAngle, 256);
    DrawParticles();
}

void UpdateParticleGame(void) {
    u8 slideState;
    ModeSelectScoreNop(gParticleGame.mScore);
    slideState = GetModeSlideState();
    if (slideState != MODE_SLIDE_STATE_NONE) {
        int busy;
        DrawParticleGame();
        busy = UpdateModeSlide(1);
        if (slideState == MODE_SLIDE_STATE_END && busy == FALSE) {
            StartResultScreen(GetScoreThresholdMet(), gParticleGame.mScore);
        }
        return;
    }
    {
        s32 lim = STEER_SPEED_LIMIT;
        s32 velX = gParticleGame.mVelX;
        if (velX < lim) {
            lim = velX;
        }
        if (lim < -STEER_SPEED_LIMIT) {
            velX = -STEER_SPEED_LIMIT;
        } else if (velX >= STEER_SPEED_LIMIT) {
            velX = STEER_SPEED_LIMIT;
        }
        gParticleGame.mVelX = velX;
    }
    {
        s32 lim = STEER_SPEED_LIMIT;
        s32 velY = gParticleGame.mVelY;
        if (velY < lim) {
            lim = velY;
        }
        if (lim < -STEER_SPEED_LIMIT) {
            velY = -STEER_SPEED_LIMIT;
        } else if (velY >= STEER_SPEED_LIMIT) {
            velY = STEER_SPEED_LIMIT;
        }
        gParticleGame.mVelY = velY;
    }
    gParticleGame.mX += gParticleGame.mVelX / 60;
    gParticleGame.mY += gParticleGame.mVelY / 60;
    {
        s32 lim = PLAY_AREA_MAX_X;
        s32 posX = gParticleGame.mX;
        if (posX < lim) {
            lim = posX;
        }
        if (lim < 0) {
            posX = 0;
        } else if (posX >= PLAY_AREA_MAX_X) {
            posX = PLAY_AREA_MAX_X;
        }
        gParticleGame.mX = posX;
    }
    {
        s32 posY = gParticleGame.mY;
        s32 lim = PLAY_AREA_MAX_Y;
        if (posY < lim) {
            lim = posY;
        }
        if (lim < 0) {
            posY = 0;
        } else if (posY >= PLAY_AREA_MAX_Y) {
            posY = PLAY_AREA_MAX_Y;
        }
        gParticleGame.mY = posY;
    }
    if (gSystemState.mKeysDown & 0x10) {
        gParticleGame.mVelX += STEER_ACCEL;
    } else if (gSystemState.mKeysDown & 0x20) {
        gParticleGame.mVelX -= STEER_ACCEL;
    } else {
        MoveTowardZero(&gParticleGame.mVelX, STEER_DECEL);
    }
    if (gSystemState.mKeysDown & 0x80) {
        gParticleGame.mVelY += STEER_ACCEL;
    } else if (gSystemState.mKeysDown & 0x40) {
        gParticleGame.mVelY -= STEER_ACCEL;
    } else {
        MoveTowardZero(&gParticleGame.mVelY, STEER_DECEL);
    }
    if (gSystemState.mTouchDown) {
        u16 target = 0xffff - AngleOfVector(gSystemState.mTouchX - (gParticleGame.mX >> 8),
                                            gSystemState.mTouchY - (gParticleGame.mY >> 8));
        s32 angle = gParticleGame.mAngle;
        EaseAngleToward(&angle, target, 2);
        gParticleGame.mAngle = angle;
    } else {
        u16 current = gParticleGame.mAngle;
        s32 target = current;
        s32 angle;
        u16 keys = gSystemState.mKeysDown;
        if ((keys & 1) && (keys & 2)) {
            target = 0xa000;
        } else if ((keys & 0x800) && (keys & 0x400)) {
            target = 0x2000;
        } else if ((keys & 1) && (keys & 0x400)) {
            target = 0xe000;
        } else if ((keys & 0x800) && (keys & 2)) {
            target = 0x6000;
        } else if (keys & 1) {
            target = 0xc000;
        } else if (keys & 2) {
            target = 0x8000;
        } else if (keys & 0x800) {
            target = 0x4000;
        } else if (keys & 0x400) {
            target = 0;
        }
        angle = current;
        EaseAngleToward(&angle, target, 2);
        gParticleGame.mAngle = angle;
    }
    UpdateParticles();
    if (--gParticleGame.mEndTimer == 0) {
        StartModeSlide(FALSE, gParticleGame.mScore >= gParticleGame.mScoreThreshold);
    }
    SpawnParticles();
    DrawParticleGame();
}

void LeaveParticleGame(void) {
    ResetScreenObjAndAnimSlots();
}

int GetParticleGameScoreThreshold(u8 tableRow) {
    return GetParticleGameValue(tableRow, 4);
}
