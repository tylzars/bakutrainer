#pragma once

#include "types.h"
#include <nitro/fx.h>
#include <Main/System/game_util.h>
#include <Main/Scene/move_object.h>
#include <Main/System/system_init.h>
#include <Main/Map/map_entries.h>

// Model script commands (bits 10-15 of a command word) and operand modes (bits 8-9), as written in the scripts of
// script_data.c.
#define MC_JUMP 0
#define MC_JUMP_IF_EQUAL 1
#define MC_JUMP_IF_NOT_EQUAL 2
#define MC_JUMP_IF_NOT_LESS 3
#define MC_JUMP_IF_LESS 4
// Jumps when the less flag is clear or the equal flag is set, so it also jumps on equal.
#define MC_JUMP_IF_NOT_LESS_OR_EQUAL 5
#define MC_JUMP_IF_EITHER 6
#define MC_SET 7
#define MC_ADD 8
#define MC_SUB 9
#define MC_MOD 10
#define MC_CALL 11
#define MC_COMPARE 12
#define MC_ANIM 14
#define MC_EVENT 15
#define MC_TRACK 16
#define MC_FLAG 17
#define MC_STEP 18
#define MC_SIGNAL 19
#define MC_SET_3C 20
#define MC_SET_3E 21
#define MC_WAIT 22
#define MC_WAIT_OR_IDLE 23
#define MC_LOOK_AT 24
#define MC_TEST_BIT 25
#define MC_TEST_SET_BIT 26
#define MC_TEST_CLEAR_BIT 27
#define MC_MUL 29
#define MC_AND 30
#define MC_MODEL 32
#define MC_READ 63
#define MM_BITS 0
#define MM_REG 1
#define MM_VALUE 2

// A command word of a model script: the command, the operand mode and a signed 8-bit argument.
#define MODEL_OP(cmd, mode, arg) (((cmd) << 10) | ((mode) << 8) | ((arg) & 0xff))

#ifdef __cplusplus
extern "C" {
#endif

// Key of an animation track: a byte offset into the track data and how the frame indexes it.
typedef struct AnimKey {
    u16 mOffset : 14;
    u16 mMode : 2;
} AnimKey;

// The same key read by halfword tracks: the offset counts halfwords, so its low bit is unused.
typedef struct AnimKey16 {
    u16 mPad : 1;
    u16 mIndex : 13;
    u16 mMode : 2;
} AnimKey16;

// Key of a material track: a 15-bit constant, or (bit 15 set) an offset into the track data.
typedef union MatKey {
    struct {
        u16 mValue : 15;
        u16 mIndexed : 1;
    };
    struct {
        u16 mPad : 1;
        u16 mIndex : 14;
        u16 mPad2 : 1;
    };
} MatKey;

// One frame of a texture animation: texture and palette sources.
typedef struct ModelFrame {
    u16 mTexKey;
    u16 mTexStoredSize;
    u16 mTexSrcLow;
    u16 mTexSrcHigh;
    u16 mPlttKey;
    u16 mPlttSrcLow;
    u16 mPlttSrcHigh;
} ModelFrame;

// A texture animation: its frame count and frames.
typedef struct ModelFrameAnim {
    u16 mCount;
    ModelFrame mFrames[1];
} ModelFrameAnim;

// Texture animations of a model: per animation, its offset (in halfwords from mEntries) and its speed.
typedef struct ModelTexAnims {
    u8 mCount;
    u8 mUnk_01;
    struct {
        u16 mOffset;
        u16 mDiv;
    } mEntries[1];
} ModelTexAnims;

// A key-frame track: frame count, byte offset of its keys in mData, then the data.
typedef struct ModelKeyTrack {
    u16 mCount;
    u16 mKeyOffset;
    u8 mData[1];
} ModelKeyTrack;

// Texture-matrix or material animations of a model: per animation, its offset in halfwords from mOffsets.
typedef struct ModelTracks {
    u8 mCount;
    u8 mUnk_01;
    u16 mOffsets[1];
} ModelTracks;

// One part of a model: material and texture; a display list of mCommandSize bytes follows it.
typedef struct ModelPart {
    u32 mAttrBits;
    u32 mTexAnimMask;
    u32 mSrtAnimMask;
    u32 mMatAnimMask;
    // FindOrLoadTex's `kind`: the data's offset in mTexFile. (1 and 2 would select the block file and the file
    // gSystemState.mPackedTexFile.)
    u32 mTexSrc;
    // 0 = no palette; otherwise FindOrLoadPltt's `kind`.
    u32 mPlttSrc;
    u32 mTexStoredSize;
    u16 mTexKey;
    u16 mPlttKey;
    u16 mPlttSize;
    // The low and high halves of the DIF_AMB and SPE_EMI words (draw flag 0x10 forces the DIF_AMB high half to
    // 0x7fff).
    u16 mDifAmbLow;
    u16 mDifAmbHigh;
    u16 mSpeEmiLow;
    u16 mSpeEmiHigh;
    u8 mTexLog2Sizes;
    // 0 = untextured; otherwise the low 3 bits are the texture format.
    u8 mTexFormat;
    u8 mTexScaleX;
    u8 mTexScaleY;
    u8 mUnk_2e[2];
    s16 mTexTransX;
    s16 mTexTransY;
    u16 mCommandSize;
    u8 mUnk_36[2];
} ModelPart;

// This file's .bss. gCurrentMtx is the matrix DrawModelFileEx and ComputePoseMatrices build each node's matrix in: a
// copy in RAM, not the geometry engine's current matrix.
extern MtxFx43 gCurrentMtx;
extern GxState gGxState;
extern MapState gMapState;
extern MtxFx43 gPoseNodeMatrices[64];

void ReadAnimTrackNode(u16 *rot, Vec3 *pos, Vec3 *scale, u32 node, u32 track);
void ComputePoseMatrices(int from, int node);
void GetPoseNodePos(Vec3 *out, int node);
void SetDrawParams(DrawParams *drawParams, int x, int y, int z, int scale, u16 angle, u8 drawMode, u8 frame, int flags);
void SetupOrthoModelView(void);
void SetupOrthoSpriteView(void);
void SetupGxDisplay(void);
void SetOrthoDrawParams(void *out, int x, int y, int z, int scale, u16 angle, int frame, int flags);
void DrawModelFileOrtho(u16 id, int x, int y, int z, int scale, u16 angle, u8 frame, int flags);
void UpdateAndDrawModelAlways(void *obj, void *params, int flags);
void UpdateAndDrawModelOrtho(Model *obj, int x, int y, int scale, u16 angle, int flags);
void DrawSpritePolygons(int id, fx32 x, fx32 y, fx32 z, u16 angle, fx32 sx, fx32 sy, u32 alpha);
void DrawModelFile(u32 id, void *params, int flags);
void ClearTrackCount(void);
ModelPart *GetFirstModelPart(int id, int unused);
u16 GetAnimKeyAngle(const AnimKey *key, const u8 *table, int frame);
int GetAnimKeyValue(const AnimKey16 *key, const u8 *table, int frame);
u32 GetDrawFrame(const DrawParams *drawParams);
s32 GetRelativeScale(const u32 *data, const DrawParams *drawParams);
void DrawModelFileEx(u32 id, void *params, void *obj, u32 flags);
void ProjectToScreen(void *pos, s32 *out);
void ProjectToScreenEx(const Vec3 *pos, s32 *out, int steps);
int GetTexByteSize(int log2w, int log2h, int format);
int GetAnimFrameCount(u16 id);
int GetTrackFrameCount(Model *model, int track);
void SetModelFrameIndex(Model *model, int frameIndex);
int GetModelFrameIndex(Model *model);
void SplitAnimFrameAndAdvance(u16 id, u16 *frame, u32 count, int step, s32 *whole, s32 *next, s32 *rest, int loop);
BOOL WrapOrHoldModelTexAnim(Model *model);
BOOL FillAnimTrack(Model *model, u32 track);
BOOL FillAnimTrackWithExtraStep(Model *model, u32 track);
void UpdateModelScript(Model *model);
void CopyAnimToTrack1AndClearAnimIndex(Model *model, s32 *slot);
void StartModelAnim(Model *model, s32 *slot, int id, int framesPerAnimFrame, int flags, int mode);
int GetModelScriptReg(Model *model, u16 id);
void SetModelScriptReg(Model *model, u16 id, u32 value);
void StepModelAnims(Model *model, s32 *slot);
BOOL ExecModelScript(Model *scriptModel);
void ClearAnimTracks(void);
void ClearFirstAnimId(Model *model);
void InitModel(void *obj, int id, int anim, int framesPerAnimFrame, s16 *script);
void InitModelEx(Model *model, int id, int anim, int framesPerAnimFrame, int mode, s16 *script);
void StartModel(void *obj, int id, int anim, int framesPerAnimFrame, s16 *script);
void StartModelEx(Model *model, int id, int anim, int framesPerAnimFrame, int mode, s16 *script);
void UpdateAndDrawModel(void *obj, void *params, int flags);

#ifdef __cplusplus
}
#endif
