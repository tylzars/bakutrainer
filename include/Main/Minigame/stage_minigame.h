#pragma once

#include "types.h"
#include <Main/Minigame/falling_blocks.h>
#include <Main/System/game_util.h>
#include <Main/Scene/move_object.h>
#include <Main/Scene/stage_data.h>

#ifdef __cplusplus
extern "C" {
#endif

// The full value of an mLevels entry; a level goes from 0 to this.
#define STAGE_LEVEL_FULL 0x4000
// Value of mState: draws the sprites 0xfa8 + mStateFrames up to 0xfb3, then starts the next state.
#define SLOT_NODE_STATE_SPRITES 0
// Value of mState: draws the stages of mNodeStages one after the other.
#define SLOT_NODE_STATE_NODES 2
// Value of mState: draws the stages of mSlotStages one after the other.
#define SLOT_NODE_STATE_SLOTS 1
// State of the screen that shows the slot stages and then the node stages. The code reads it both through the outer
// object and through a pointer to the inner one.
typedef struct SlotNodeStagesState {
    s32 mStageInfosOutClear;
    // 0..2; the switches also have cases 3 and 4, which are never set in this build.
    s32 mState;
    s32 mButton101Visible;
// Only ever written 0, so the 0x102 button is never drawn in this build.
    s32 mButton102Visible;
    // Frames in the state, counted only while both screens' fades are clear; in state 0 also the offset of the
    // picture shown.
    s32 mStateFrames;
    u32 mStageIndex;
    u16 mLevels[3];
    u8 mUnk_1e[2];
    s32 mUnk_20;
    s32 mUnk_24;
    s32 mUnk_28;
    s32 mUnk_2c;
} SlotNodeStagesState;

typedef struct SlotNodeStages {
    u8 mUnk_00[4];
    SlotNodeStagesState mIn;
} SlotNodeStages;

// One of the 256 moving pieces; the sprite is drawn at the piece's position.
typedef struct Particle {
    u8 mKind;
    u8 mUnk_01[3];
    Vec2i mPos;
    Vec2i mVel;
    u8 mPresent;
    u8 mEntered;
    u8 mFacingHitTimer;
    u8 mUnk_17;
    Sprite mSprite;
} Particle;

// Number of particle kinds.
#define PARTICLE_KIND_COUNT 5
#define PARTICLE_COUNT 256

// State of the particle game: the particles, their spawn settings and a table of random weights.
typedef struct ParticleGame {
    u8 mUnk_0000;
    u8 mUnk_0001[3];
    u32 mEndTimer;
    u32 mScore;
    u8 mUnk_000c[0x184 - 0xc];
    StageInfo mInfo;
    u8 mUnk_01aa[2];
    // Position of the steered object (the model), 8 fractional bits.
    s32 mX;
    s32 mY;
    u8 mUnk_01b4[0x230 - 0x1b4];
    u16 mAngle;
    u8 mUnk_0232[0x23c - 0x232];
    s32 mVelX;
    s32 mVelY;
    Model mModel;
    Particle mParts[PARTICLE_COUNT];
    u32 mCount;
    s32 mSpawnTimer;
    u32 mKindScores[PARTICLE_KIND_COUNT];
    u32 mKindSeconds[PARTICLE_KIND_COUNT];
    // Bound of SpawnParticles only: it adds a particle while mCount is below it, so mCount reaches it; the particles
    // a hit splits off are not held to it.
    s32 mParticleLimit;
    s32 mEndFrameCount;
    s32 mScoreThreshold;
    // Bounds of the spawn delay draw (RandomRange); mSpawnDelayLimit itself can be drawn.
    s32 mSpawnDelayMin;
    s32 mSpawnDelayLimit;
    u32 mWeights[3][PARTICLE_KIND_COUNT];
} ParticleGame;

extern SlotNodeStages gSlotNodeStages;
extern ParticleGame gParticleGame;

void SetupSlotNodeStages(void);
void LeaveSlotNodeStages(void);
void UpdateSlotNodeStages(void);
void StartSlotNodeStagesState(int state);
void UpdateSlotNodeStagesState(void);
int GetParticleKindValue(int row, int column);
int GetParticleGameValue(int tableRow, int column);
void SetDrawParamsSecondAngle(DrawParams *drawParams, u32 posX, u32 posY, u32 posZ, s32 scale, u16 secondAngle,
                              u8 drawMode, u8 frame, s32 flags);
void UpdateAndDrawModelOrthoSecondAngle(Model *obj, u32 posX, u32 posY, s32 scale, u16 secondAngle, s32 flags);
void DrawModelFileOrthoSecondAngle(u16 id, u32 posX, u32 posY, u32 posZ, s32 scale, u16 secondAngle, u8 frame,
                                   s32 flags);
int PickParticleKind(void);
BOOL AddParticle(Particle *src, int kind);
void SetParticleDirection(Particle *particle, u16 angle);
void RemoveParticle(Particle *particle, int addAnim);
void ApplyParticleNearHit(Particle *particle);
void ApplyParticleFacingHit(Particle *particle, int angle);
void DrawParticles(void);
void UpdateParticles(void);
void SpawnParticles(void);
void SetupParticleGame(void);
void DrawParticleGame(void);
void UpdateParticleGame(void);
void LeaveParticleGame(void);
int GetParticleGameScoreThreshold(u8 tableRow);

#ifdef __cplusplus
}
#endif
