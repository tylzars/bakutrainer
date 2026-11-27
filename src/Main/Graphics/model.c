#include "types.h"
#include <nitro/fx.h>
#include <nitro/gx.h>
#include <nitro/mi.h>
#include <nitro/os.h>
#include <Main/clib.h>
#include <Main/Graphics/angle_blend.h>
#include <Main/System/game_math.h>
#include <Main/System/game_util.h>
#include <Main/Graphics/model.h>
#include <Main/Scene/move_object.h>
#include <Main/System/random_angle.h>
#include <Main/System/system_init.h>
#include <Main/Graphics/vram_cache.h>
#include <Main/System/engine_asm.h>
#include <Main/Graphics/texture_blocks.h>
#include <Main/System/file_loader.h>
#include <Main/Map/map_entries.h>
#include <Main/System/align_util.h>

// Script registers 0x16 to 0x1f of a model are not plain storage: each reads or writes a member of the model (0x16 one
// of gSystemState; 0x1f reads a random number).
#define MODEL_REG_RANDOM 0x1f
#define MODEL_REG_EVENT_KEY 0x1e
#define MODEL_REG_MODEL_ID 0x1d
#define MODEL_REG_EVENT_MASK 0x1c
#define MODEL_REG_NODE_INDEX 0x1b
#define MODEL_REG_BLOCKED_SIGNALS 0x1a
#define MODEL_REG_SIGNALS 0x19
#define MODEL_REG_FLAGS 0x18
#define MODEL_REG_ANIM_ID 0x17
#define MODEL_REG_SYSTEM_STATE 0x16
// Bits of a model script's mFlags set by MC_COMPARE and the bit tests: the values were equal, or the register was less.
#define MODEL_COMPARE_EQUAL 1
#define MODEL_COMPARE_LESS 2
#define MODEL_COMPARE_MASK 3

// This file's .bss, in ascending size order as one file's.
// Matching: objects without an initialiser join the compiler's size order of this file's data after the others, in
// reverse definition order. This order, with sTexSizeCodes defined below before its users, puts the vector
// initialisers of SetupOrthoModelView and SetupOrthoSpriteView in the game's .rodata order.
MtxFx43 gCurrentMtx;
GxState gGxState;
MapState gMapState;
MtxFx43 gPoseNodeMatrices[64];

typedef struct PoseChannel {
    u16 mUnk_0;
    u16 mByteOffset;
} PoseChannel;

// The channels of one node in a pose animation (ReadAnimTrackNode): three for the scale, three angles and three
// position values. Each is a mode (above 1: one value per frame) and a byte offset into the file.
typedef struct PoseNodeChannels {
    PoseChannel mScaleChannels[3];
    PoseChannel mRotChannels[3];
    PoseChannel mPosChannels[3];
} PoseNodeChannels;

typedef struct PoseAnim {
    s16 mFlags;
    u8 mUnk_2[6];
    PoseNodeChannels mNodeChannels[1];
} PoseAnim;

static inline void PutTrans(fx32 x, fx32 y, fx32 z) {
    reg_G3X_MTX_TRANS = x;
    reg_G3X_MTX_TRANS = y;
    reg_G3X_MTX_TRANS = z;
}

static inline void PutScale(fx32 x, fx32 y, fx32 z) {
    reg_G3X_MTX_SCALE = x;
    reg_G3X_MTX_SCALE = y;
    reg_G3X_MTX_SCALE = z;
}

static inline void PutPolygonAttr(int light, int mode, int cull, int id, int alpha, int misc) {
    reg_G3X_POLYGON_ATTR = light | (mode << 4) | (cull << 6) | misc | (id << 24) | (alpha << 16);
}

static inline void PutMaterial(u32 difAmb, u32 speEmi) {
    reg_G3X_DIF_AMB = difAmb;
    reg_G3X_SPE_EMI = speEmi;
}

static inline void PutTexCoord(s16 texX, s16 texY) {
    reg_G3X_TEXCOORD = (u16) texX | ((u16) texY << 16);
}

static inline void PutVtx16(s16 x, s16 y, s16 z) {
    reg_G3X_VTX_16 = (u16) x | ((u16) y << 16);
    reg_G3X_VTX_16 = (u16) z;
}

static inline void PutVtxXY(s16 x, s16 y) {
    reg_G3X_VTX_XY = (u16) x | ((u16) y << 16);
}

// Value of a material key: the constant, or the halfword it indexes for this frame.
static inline int MatKeyValue(const MatKey *key, const ModelKeyTrack *track, int frame) {
    if (key->mIndexed == 0) {
        return key->mValue;
    }
    return ((const s16 *) track->mData)[frame + key->mIndex];
}

// Value of a byte material key: the constant, or the byte it indexes for this frame.
static inline int MatKeyByte(const MatKey *key, const ModelKeyTrack *track, int frame) {
    if (key->mIndexed == 0) {
        return key->mValue;
    }
    return (&track->mData[key->mValue])[frame];
}

#pragma thumb off

void ReadAnimTrackNode(u16 *rot, s32 *pos, s32 *scale, u32 node, u32 track) {
    u8 weight;
    u32 nextFrameIndex;
    u32 frameIndex;
    PoseNodeChannels *channels;
    PoseAnim *hdr;
    u16 tmpRot[3];
    s32 tmpPos[3];
    s32 tmpScale[3];

    hdr = gGxState.mAnimTracks[track].mData;
    channels = &hdr->mNodeChannels[node];
    weight = gGxState.mAnimTracks[track].mNextWeight;
    nextFrameIndex = gGxState.mAnimTracks[track].mNextFrameIndex;
    frameIndex = gGxState.mAnimTracks[track].mFrameIndex;

    if (!(hdr->mFlags & 1)) {
        OS_Terminate();
    }
    if (!(hdr->mFlags & 4)) {
        OS_Terminate();
    }
    if (rot != NULL) {
        rot[0] = ((s16 *) hdr)[(channels->mRotChannels[0].mUnk_0 > 1 ? frameIndex : 0) +
                               (channels->mRotChannels[0].mByteOffset >> 1)];
        rot[1] = ((s16 *) hdr)[(channels->mRotChannels[1].mUnk_0 > 1 ? frameIndex : 0) +
                               (channels->mRotChannels[1].mByteOffset >> 1)];
        rot[2] = ((s16 *) hdr)[(channels->mRotChannels[2].mUnk_0 > 1 ? frameIndex : 0) +
                               (channels->mRotChannels[2].mByteOffset >> 1)];
    }
    if (pos != NULL) {
        if (!(hdr->mFlags & 2)) {
            pos[0] = ((s16 *) hdr)[(channels->mPosChannels[0].mUnk_0 > 1 ? frameIndex : 0) +
                                   (channels->mPosChannels[0].mByteOffset >> 1)]
                     << 5;
            pos[1] = ((s16 *) hdr)[(channels->mPosChannels[1].mUnk_0 > 1 ? frameIndex : 0) +
                                   (channels->mPosChannels[1].mByteOffset >> 1)]
                     << 5;
            pos[2] = ((s16 *) hdr)[(channels->mPosChannels[2].mUnk_0 > 1 ? frameIndex : 0) +
                                   (channels->mPosChannels[2].mByteOffset >> 1)]
                     << 5;
        } else {
            pos[0] = ((s32 *) hdr)[(channels->mPosChannels[0].mUnk_0 > 1 ? frameIndex : 0) +
                                   (channels->mPosChannels[0].mByteOffset >> 2)];
            pos[1] = ((s32 *) hdr)[(channels->mPosChannels[1].mUnk_0 > 1 ? frameIndex : 0) +
                                   (channels->mPosChannels[1].mByteOffset >> 2)];
            pos[2] = ((s32 *) hdr)[(channels->mPosChannels[2].mUnk_0 > 1 ? frameIndex : 0) +
                                   (channels->mPosChannels[2].mByteOffset >> 2)];
        }
    }
    if (scale != NULL) {
        scale[0] = ((s16 *) hdr)[(channels->mScaleChannels[0].mUnk_0 > 1 ? frameIndex : 0) +
                                 (channels->mScaleChannels[0].mByteOffset >> 1)];
        scale[1] = ((s16 *) hdr)[(channels->mScaleChannels[1].mUnk_0 > 1 ? frameIndex : 0) +
                                 (channels->mScaleChannels[1].mByteOffset >> 1)];
        scale[2] = ((s16 *) hdr)[(channels->mScaleChannels[2].mUnk_0 > 1 ? frameIndex : 0) +
                                 (channels->mScaleChannels[2].mByteOffset >> 1)];
    }
    if (weight == 0 || frameIndex == nextFrameIndex) {
        return;
    }
    if (rot != NULL) {
        tmpRot[0] = ((s16 *) hdr)[(channels->mRotChannels[0].mUnk_0 > 1 ? nextFrameIndex : 0) +
                                  (channels->mRotChannels[0].mByteOffset >> 1)];
        tmpRot[1] = ((s16 *) hdr)[(channels->mRotChannels[1].mUnk_0 > 1 ? nextFrameIndex : 0) +
                                  (channels->mRotChannels[1].mByteOffset >> 1)];
        tmpRot[2] = ((s16 *) hdr)[(channels->mRotChannels[2].mUnk_0 > 1 ? nextFrameIndex : 0) +
                                  (channels->mRotChannels[2].mByteOffset >> 1)];
        BlendAngles(weight, 8, rot, tmpRot);
    }
    if (pos != NULL) {
        if (!(hdr->mFlags & 2)) {
            tmpPos[0] = ((s16 *) hdr)[(channels->mPosChannels[0].mUnk_0 > 1 ? nextFrameIndex : 0) +
                                      (channels->mPosChannels[0].mByteOffset >> 1)]
                        << 5;
            tmpPos[1] = ((s16 *) hdr)[(channels->mPosChannels[1].mUnk_0 > 1 ? nextFrameIndex : 0) +
                                      (channels->mPosChannels[1].mByteOffset >> 1)]
                        << 5;
            tmpPos[2] = ((s16 *) hdr)[(channels->mPosChannels[2].mUnk_0 > 1 ? nextFrameIndex : 0) +
                                      (channels->mPosChannels[2].mByteOffset >> 1)]
                        << 5;
        } else {
            tmpPos[0] = ((s32 *) hdr)[(channels->mPosChannels[0].mUnk_0 > 1 ? nextFrameIndex : 0) +
                                      (channels->mPosChannels[0].mByteOffset >> 2)];
            tmpPos[1] = ((s32 *) hdr)[(channels->mPosChannels[1].mUnk_0 > 1 ? nextFrameIndex : 0) +
                                      (channels->mPosChannels[1].mByteOffset >> 2)];
            tmpPos[2] = ((s32 *) hdr)[(channels->mPosChannels[2].mUnk_0 > 1 ? nextFrameIndex : 0) +
                                      (channels->mPosChannels[2].mByteOffset >> 2)];
        }
        BlendVec3(weight, 8, pos, tmpPos);
    }
    if (scale != NULL) {
        tmpScale[0] = ((s16 *) hdr)[(channels->mScaleChannels[0].mUnk_0 > 1 ? nextFrameIndex : 0) +
                                    (channels->mScaleChannels[0].mByteOffset >> 1)];
        tmpScale[1] = ((s16 *) hdr)[(channels->mScaleChannels[1].mUnk_0 > 1 ? nextFrameIndex : 0) +
                                    (channels->mScaleChannels[1].mByteOffset >> 1)];
        tmpScale[2] = ((s16 *) hdr)[(channels->mScaleChannels[2].mUnk_0 > 1 ? nextFrameIndex : 0) +
                                    (channels->mScaleChannels[2].mByteOffset >> 1)];
        BlendVec3(weight, 8, scale, tmpScale);
    }
}

// Walks the pose tree from `node` through each node's first child and next sibling, starting from the matrix of
// `from`. Each node's matrix is stored in gPoseNodeMatrices[node]; nodes with a slot in mMtxStoreIndex are also loaded
// into the geometry engine's matrix stack. Without track data a node's scale is applied squared
// (mScaleX * (mScaleX << 4)). The walk stops at mStopNodeIndex, and mHighestNodeIndex keeps the highest node number
// reached. Bits 0-1 of mUnk_f reduce rows of the matrix to their length on the diagonal: all three rows, or with bit 1
// rows 0 and 2.
void ComputePoseMatrices(int from, int node) {
    PoseNode *poseNode;
    MtxFx43 nodeMtx;
    s32 pos[3];
    s32 scale[3];
    s32 tmpPos[3];
    s32 tmpScale[3];
    u16 rot[3];
    int done;
    u16 tmpRot[3];
    s32 sinX, cosX, sinY, cosY, sinZ, cosZ;
    s32 sinXSinY, cosXSinY;
    s32 r00, r01, r02, r10, r11, r12, r20, r21, r22;
    u32 i;
    int ix, iy, iz;
    u16 angleX, angleY, angleZ;
    u32 step;
    Vec3 *row;

    poseNode = &gGxState.mPoseNodes[node];
    if (from != -1) {
        MI_Copy48B(&gPoseNodeMatrices[from], &gCurrentMtx);
    }
    if (poseNode->mNextSibling != POSE_NODE_NONE) {
        MI_Copy48B(&gCurrentMtx, &gPoseNodeMatrices[poseNode->mNextSibling]);
    }
    if (poseNode->mFirstChild == POSE_NODE_NONE && poseNode->mMtxStoreIndex == -1 && gGxState.mUnk_47 != 0) {
        goto sibling;
    }
    if (gGxState.mTrackFillCount == 0) {
        rot[0] = poseNode->mAngleX << 8;
        rot[1] = poseNode->mAngleY << 8;
        rot[2] = poseNode->mAngleZ << 8;
        pos[0] = poseNode->mPosX << 5;
        pos[1] = poseNode->mPosY << 5;
        pos[2] = poseNode->mPosZ << 5;
        scale[0] = poseNode->mScaleX << 4;
        scale[1] = poseNode->mScaleY << 4;
        scale[2] = poseNode->mScaleZ << 4;
    } else {
        done = FALSE;
        ApplyAnimTrack(0, rot, pos, scale, node, &done, poseNode);
        if (gGxState.mTrack1Blend != 0) {
            done = FALSE;
            ApplyAnimTrack(1, tmpRot, tmpPos, tmpScale, node, &done, poseNode);
            BlendAngles(gGxState.mTrack1Blend, 4, rot, tmpRot);
            BlendVec3(gGxState.mTrack1Blend, 4, scale, tmpScale);
            if (gGxState.mUnk_45 == 0 || node > gGxState.mStopNodeIndex) {
                BlendVec3(gGxState.mTrack1Blend, 4, pos, tmpPos);
            }
        }
        pos[0] = pos[0] >> gGxState.mModelShift;
        pos[1] = pos[1] >> gGxState.mModelShift;
        pos[2] = pos[2] >> gGxState.mModelShift;
    }
    angleX = -rot[0];
    angleZ = -rot[2];
    angleY = rot[1];
    ix = (angleX >> 4) * 2;
    cosX = FX_SinCosTable_[ix + 1];
    sinX = FX_SinCosTable_[ix];
    iy = (angleY >> 4) * 2;
    cosY = FX_SinCosTable_[iy + 1];
    sinY = FX_SinCosTable_[iy];
    iz = (angleZ >> 4) * 2;
    cosZ = FX_SinCosTable_[iz + 1];
    sinZ = FX_SinCosTable_[iz];
    cosXSinY = (cosX * sinY) >> 12;
    sinXSinY = (sinX * sinY) >> 12;
    r00 = (cosY * cosZ) >> 12;
    r01 = (-cosY * sinZ) >> 12;
    r02 = -sinY;
    r10 = ((-sinXSinY) * cosZ + cosX * sinZ) >> 12;
    r11 = (sinXSinY * sinZ + cosX * cosZ) >> 12;
    r12 = (-sinX * cosY) >> 12;
    r20 = (cosXSinY * cosZ + sinX * sinZ) >> 12;
    r21 = ((-cosXSinY) * sinZ + sinX * cosZ) >> 12;
    r22 = (cosX * cosY) >> 12;
    ix = poseNode->mScaleX * scale[0];
    iy = poseNode->mScaleY * scale[1];
    iz = poseNode->mScaleZ * scale[2];
    nodeMtx._[0] = (ix * r00) / 4096;
    nodeMtx._[1] = (iy * r01) / 4096;
    nodeMtx._[2] = (r02 * iz) / 4096;
    nodeMtx._[3] = (ix * r10) / 4096;
    nodeMtx._[4] = (iy * r11) / 4096;
    nodeMtx._[5] = (iz * r12) / 4096;
    nodeMtx._[6] = (ix * r20) / 4096;
    nodeMtx._[7] = (iy * r21) / 4096;
    nodeMtx._[8] = (iz * r22) / 4096;
    if (node == gGxState.mInverseScaleNodeIndex) {
        pos[0] = pos[0] * gGxState.mInverseScale / 256;
        pos[1] = pos[1] * gGxState.mInverseScale / 256;
        pos[2] = pos[2] * gGxState.mInverseScale / 256;
    }
    nodeMtx._[9] = pos[0];
    nodeMtx._[10] = pos[1];
    nodeMtx._[11] = pos[2];
    MTX_Concat43(&nodeMtx, &gCurrentMtx, &gCurrentMtx);
    if (poseNode->mFlags & 3) {
        step = (poseNode->mFlags & 2) ? 2 : 1;
        row = (Vec3 *) &gCurrentMtx;
        for (i = 0; i < 3; i += step) {
            s32 x = row->x, y = row->y, z = row->z;
            u32 len = SqrtU64((s64) x * x + (s64) y * y + (s64) z * z);
            row->z = 0;
            row->y = 0;
            row->x = 0;
            ((s32 *) row)[i] = len;
            row += step;
        }
    }
    MI_Copy48B(&gCurrentMtx, &gPoseNodeMatrices[node]);
    if (gGxState.mHighestNodeIndex < node) {
        gGxState.mHighestNodeIndex = node;
    }
    if (node == gGxState.mStopNodeIndex) {
        gGxState.mStopNodeIndex = POSE_NODE_NONE;
        return;
    }
    if (poseNode->mMtxStoreIndex != -1) {
        if (poseNode->mMtxStoreIndex >= 0x1f) {
            OS_Terminate();
        }
        G3_LoadMtx43(&gCurrentMtx);
        reg_G3X_MTX_STORE = poseNode->mMtxStoreIndex;
    }
    if (poseNode->mFirstChild != POSE_NODE_NONE) {
        ComputePoseMatrices(-1, poseNode->mFirstChild);
    }
sibling:
    if (poseNode->mNextSibling != POSE_NODE_NONE) {
        ComputePoseMatrices(poseNode->mNextSibling, poseNode->mNextSibling);
    }
}

// The translation of node `node`'s matrix combined with gMapState.mViewDerivedMtx (MTX_Concat43).
void GetPoseNodePos(Vec3 *out, int node) {
    MtxFx43 combinedMtx;

    MTX_Concat43(&gPoseNodeMatrices[node], &gMapState.mViewDerivedMtx, &combinedMtx);
    out->x = combinedMtx._[9];
    out->y = combinedMtx._[10];
    out->z = combinedMtx._[11];
}

// Stores the position, mScale, the angle in mUnk_38, mDrawMode and mDrawFrame, and clears mPolyIdOffset, mSecondAngle,
// mThirdAngle and the two negate bits. The three animation masks get all bits with flags bit 8, else none.
// The replace members, mTexAnimFrame, mMatAnimFrame, mInverseScaleNodeIndex and mUnk_43_5 keep their values.
void SetDrawParams(DrawParams *drawParams, int x, int y, int z, int scale, u16 angle, u8 drawMode, u8 frame,
                   int flags) {
    drawParams->mPolyIdOffset = 0;
    drawParams->mScale = scale;
    drawParams->mNegateScaleZ = FALSE;
    drawParams->mNegateScaleX = drawParams->mNegateScaleZ;
    drawParams->mUnk_38 = angle;
    drawParams->mSecondAngle = 0;
    drawParams->mThirdAngle = 0;
    drawParams->mDrawMode = drawMode;
    drawParams->mPos.x = x;
    drawParams->mPos.y = y;
    drawParams->mPos.z = z;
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

// Unless mViewKind is already VIEW_KIND_ORTHO_MODEL: loads a view matrix looking from (0, 0, 0x1000) at the origin
// (kept in gMapState.mViewMtx and mViewDerivedMtx), and the orthographic projection over 0x4000 x 0x3000 (kept in
// gMapState.mProjectionMtx): the 0x100 x 0xc0 sprite space << 6, as draw mode 4 places models at positions << 6.
void SetupOrthoModelView(void) {
    if (gMapState.mCamera.mView.mViewKind != VIEW_KIND_ORTHO_MODEL) {
        Vec3 pos = {0, 0, 0x1000};
        Vec3 target = {0, 0, 0};
        Vec3 up = {0, 0x1000, 0};

        G3i_LookAt_(&pos, &up, &target, TRUE, &gMapState.mViewMtx);
        MTX_Inverse43(&gMapState.mViewMtx, &gMapState.mViewDerivedMtx);
        G3i_OrthoW_(0, 0x3000, 0, 0x4000, 0x4000, -0x4000, 0x1000, TRUE, &gMapState.mProjectionMtx);
        reg_G3X_MTX_MODE = 3;
        reg_G3X_MTX_IDENTITY = 0;
        reg_G3X_MTX_MODE = 2;
        reg_G3X_MTX_PUSH = 0;
        gMapState.mCamera.mView.mViewKind = VIEW_KIND_ORTHO_MODEL;
    }
}

// Unless mViewKind is already VIEW_KIND_ORTHO_SPRITE: loads a view matrix looking from (0, 0, 0x1000) at the origin,
// and the orthographic projection over the 0x100 x 0xc0 sprite space that DrawSpritePolygons draws in (kept in
// gMapState.mProjectionMtx). Then writes the POLYGON_ATTR (alpha 0x1f and id 0, recorded in mPolygonAlpha and
// mPolygonId), TEXIMAGE_PARAM, DIF_AMB, SPE_EMI and LIGHT_COLOR registers.
void SetupOrthoSpriteView(void) {
    if (gMapState.mCamera.mView.mViewKind != VIEW_KIND_ORTHO_SPRITE) {
        Vec3 pos = {0, 0, 0x1000};
        Vec3 target = {0, 0, 0};
        Vec3 up = {0, 0x1000, 0};

        G3i_LookAt_(&pos, &up, &target, TRUE, NULL);
        G3i_OrthoW_(0, 0xc0, 0, 0x100, 0x400, 0xc8000, 0x1000, TRUE, &gMapState.mProjectionMtx);
        reg_G3X_MTX_MODE = 3;
        reg_G3X_MTX_IDENTITY = 0;
        reg_G3X_MTX_MODE = 2;
        reg_G3X_MTX_PUSH = 0;
        gMapState.mCamera.mView.mPolygonAlpha = 0x1f;
        gMapState.mCamera.mView.mPolygonId = 0;
        reg_G3X_POLYGON_ATTR = 0x1f00c1;
        reg_G3X_TEXIMAGE_PARAM = 0x20000000;
        reg_G3X_DIF_AMB = 0x7fff0000;
        reg_G3X_SPE_EMI = 0;
        reg_G3X_LIGHT_COLOR = 0x7fff;
        gMapState.mCamera.mView.mViewKind = VIEW_KIND_ORTHO_SPRITE;
    }
}

// Sets the 3D clear colour, viewport, display and BG control bits and light 0.
void SetupGxDisplay(void) {
    u32 planes;

    G3X_SetClearColor(0, 0, 0x7fff, 0, 0);
    reg_G3X_VIEWPORT = 0xbfff0000;
    reg_GX_DISPCNT |= 0x10008;
    planes = (reg_GX_DISPCNT & 0x1f00) >> 8;
    reg_GX_DISPCNT = (reg_GX_DISPCNT & ~0x1f00) | ((planes | 1) << 8);
    reg_G2_BG0CNT &= ~3;
    reg_G2_BG3CNT = (reg_G2_BG3CNT & ~3) | 3;
    SetLight0(0x1f, 0x1f, 0x1f, -0xffc);
}

// SetDrawParams for draw mode 4 (x and y in the pixel space of SetupOrthoModelView).
void SetOrthoDrawParams(void *out, int x, int y, int z, int scale, u16 angle, int frame, int flags) {
    SetDrawParams(out, x, y, z, scale, angle, 4, frame, flags);
}

void DrawModelFileOrtho(u16 id, int x, int y, int z, int scale, u16 angle, u8 frame, int flags) {
    DrawParams params;

    SetOrthoDrawParams(&params, x, y, z, scale, angle, frame, flags);
    DrawModelFileEx(id, &params, NULL, flags);
}

// UpdateAndDrawModel without its id and flag test and without storing the node position.
void UpdateAndDrawModelAlways(void *obj, void *params, int flags) {
    UpdateModelScript(obj);
    DrawModelFileEx(((Model *) obj)->mId, params, obj, flags);
}

// Runs obj's model script and draws it in mode 4 at (x, y) with frame 0xff (the elapsed frame count). Unlike
// UpdateAndDrawModel it also draws a model id of 0, and with flag 0x80.
void UpdateAndDrawModelOrtho(Model *obj, int x, int y, int scale, u16 angle, int flags) {
    DrawParams params;
    SetOrthoDrawParams(&params, x, y, 0, scale, angle, -1, flags);
    UpdateModelScript(obj);
    DrawModelFileEx(obj->mId, &params, obj, flags);
}

// Texture size code of a power-of-two size, indexed by log2(size) - 3.
static const u8 sTexSizeCodes[8] = {0, 1, 2, 3, 4, 5, 6, 7};

void DrawSpritePolygons(int id, fx32 x, fx32 y, fx32 z, u16 angle, fx32 sx, fx32 sy, u32 alpha) {
    MtxFx33 rot;
    s32 rect[4];
    TexInfo info;
    s32 clip[4];
    int base;
    u16 *pal;
    int i;
    u16 key;
    int idx;
    int size;
    int sizeS, sizeT;
    int fmt;
    int opaque;
    u32 tex;
    u32 pltt;
    u32 headerWord;
    u32 *hdr;
    int slot;
    int pointCount, rectCount, paletteListCount, recordCount;
    int col;

    if (!(gSystemState.mFlags & 0x80)) {
        OS_Terminate();
    }
    if (alpha > 31) {
        OS_Terminate();
    }
    if (id == -1) {
        return;
    }
    GetSpriteRect(id, 0, rect);
    if (rect[2] == rect[0] && rect[3] == rect[1]) {
        return;
    }
    SetupOrthoSpriteView();
    if (gMapState.mCamera.mView.mPolygonAlpha != alpha) {
        reg_G3X_POLYGON_ATTR = (gMapState.mCamera.mView.mPolygonId << 24) | 0xc1 | (alpha << 16);
        gMapState.mCamera.mView.mPolygonAlpha = alpha;
    }
    hdr = GetBlockHeader(id);
    headerWord = hdr[0];
    pointCount = headerWord & 0xff;
    rectCount = (headerWord >> 8) & 0xff;
    paletteListCount = (headerWord >> 16) & 0xff;
    recordCount = (headerWord >> 24) & 0xff;
    hdr += 1 + pointCount + rectCount * 2 + paletteListCount / 2;
    pal = (u16 *) (hdr - paletteListCount / 2);
    idx = (u16) -angle >> 4;
    MTX_RotZ33_(&rot, FX_SinCosTable_[idx * 2], FX_SinCosTable_[idx * 2 + 1]);
    if (id & SPRITE_ID_FLIP_X) {
        sx = -sx;
    }
    if (id & SPRITE_ID_FLIP_Y) {
        sy = -sy;
    }
    reg_G3X_MTX_MODE = 1;
    reg_G3X_MTX_PUSH = 0;
    PutTrans(x, y, z);
    G3_MultMtx33(&rot);
    PutScale(sx, sy, 0x1000);
    reg_G3X_BEGIN_VTXS = 1;
    for (i = 0; i < recordCount; i++) {
        GetTexInfo(id, &info, i);
        GetSpriteRect(id, 0, clip);
        base = GetTexFileKeyCount();
        slot = id << 6;
        slot += i;
        col = pal[info.mPaletteListIndex] & 0x7fff;
        key = GetPlttFileKeyCount() + (paletteListCount ^ (col << 2));
        opaque = pal[info.mPaletteListIndex] >> 15;
        size = info.mWidth * info.mHeight;
        switch (info.mFormat) {
            case 1:
            case 4:
                size >>= 1;
                fmt = 3;
                break;
            case 0:
            case 7:
                fmt = 4;
                if (info.mPaletteListIndex != 0) {
                    OS_Terminate();
                }
                break;
            case 6:
                fmt = 1;
                if (info.mPaletteCount > 2) {
                    OS_Terminate();
                }
                if (info.mPaletteListIndex != 0) {
                    OS_Terminate();
                }
                break;
            case 5:
                fmt = 6;
                if (info.mPaletteCount != 1) {
                    OS_Terminate();
                }
                break;
        }
        tex = FindOrLoadTex(1, slot + base, size, 0);
        pltt = FindOrLoadPltt(col, key, info.mPaletteCount << 5);
        sizeS = sTexSizeCodes[0x1c - LeadingZeroCount(info.mWidth)];
        sizeT = sTexSizeCodes[0x1c - LeadingZeroCount(info.mHeight)];
        reg_G3X_TEXIMAGE_PARAM =
            (tex >> 3) | (fmt << 26) | 0x40000000 | (sizeS << 20) | (sizeT << 23) | ((opaque == 0) << 29);
        reg_G3X_PLTT_BASE = pltt >> (4 - (fmt == 2));
        if (opaque != 0) {
            if (info.mX + info.mWidth > clip[2]) {
                info.mWidth = clip[2] - info.mX + 1;
            }
            if (info.mY + info.mHeight > clip[3]) {
                info.mHeight = clip[3] - info.mY + 1;
            }
        }
        reg_G3X_MTX_MODE = 1;
        reg_G3X_NORMAL = 0x1ff00000;
        PutTexCoord(0, 0);
        PutVtx16(info.mX, info.mY, 0);
        PutTexCoord(info.mWidth << 4, 0);
        PutVtxXY(info.mX + info.mWidth, info.mY);
        PutTexCoord(info.mWidth << 4, info.mHeight << 4);
        PutVtxXY(info.mX + info.mWidth, info.mY + info.mHeight);
        PutTexCoord(0, info.mHeight << 4);
        PutVtxXY(info.mX, info.mY + info.mHeight);
    }
    reg_G3X_END_VTXS = 0;
    reg_G3X_MTX_POP = 1;
}

void DrawModelFile(u32 id, void *params, int flags) {
    DrawModelFileEx(id, params, NULL, flags);
}

void ClearTrackCount(void) {
    gGxState.mTrackFillCount = 0;
}

ModelPart *GetFirstModelPart(int id, int unused) {
    u32 *data = FindOrLoadCachedFile(id);
    u8 *cursor = (u8 *) (data + ((u16) data[0] * 4 + 1));
    cursor += cursor[0] * 4 + 2;
    cursor += cursor[0] * 2 + 2;
    cursor += cursor[0] * 2 + 2;
    return AlignPtrUp4(cursor + 1);
}

u16 GetAnimKeyAngle(const AnimKey *key, const u8 *table, int frame) {
    u16 angle;
    int remainder;
    int off = key->mOffset;
    switch (key->mMode) {
        case 0:
            angle = (table + off)[4] << 8;
            break;
        case 1:
            angle = (table + (frame + off))[4] << 8;
            break;
        case 2:
            table += (frame >> 1) + off;
            angle = table[4] << 8;
            if ((remainder = frame & 1) != 0) {
                int delta = AngleDelta(angle, (u16) (table[5] << 8));
                angle += delta * remainder / 2;
            }
            break;
        case 3:
            table += (frame >> 2) + off;
            angle = table[4] << 8;
            if ((remainder = frame & 3) != 0) {
                int delta = AngleDelta(angle, (u16) (table[5] << 8));
                angle += delta * remainder / 4;
            }
            break;
    }
    return angle;
}

int GetAnimKeyValue(const AnimKey16 *key, const u8 *table, int frame) {
    const s16 *values;
    int value;
    int remainder;
    switch (key->mMode) {
        case 0:
            return ((const s16 *) (table + 4))[key->mIndex];
        case 1:
            return ((const s16 *) (table + 4))[frame + key->mIndex];
        case 2:
            values = (const s16 *) table + ((frame >> 1) + key->mIndex);
            value = values[2];
            if (frame & 1) {
                return (value + values[3]) >> 1;
            }
            return value;
        case 3:
            values = (const s16 *) table + ((frame >> 2) + key->mIndex);
            value = values[2];
            if ((remainder = frame & 3) != 0) {
                value = (value * (4 - remainder) + values[3] * remainder) >> 2;
            }
            return value;
    }
}

u32 GetDrawFrame(const DrawParams *drawParams) {
    if (drawParams->mDrawFrame == 0xff) {
        return gSystemState.mElapsedFrames;
    }
    return drawParams->mDrawFrame;
}

s32 GetRelativeScale(const u32 *data, const DrawParams *drawParams) {
    int shiftDifference = ((*data & 0xff0000) >> 16) - gGxState.mModelShift;
    if (shiftDifference >= 0) {
        return drawParams->mScale << shiftDifference;
    }
    return drawParams->mScale >> -shiftDifference;
}

// Draws model file `id` with the draw parameters `params`. In modes other than 3 and 5, with a model `obj`:
//   - mPlacePending set: moves params->mPos to map entry gGxState.mPlaceEntryId (GetMapEntryPosById), or, when that is
//     0xffff, so that node mNodeIndex lands on mNodePos. Then clears mPlacePending and sets mUnk_172_7.
//   - mUsePosPerFrame set: adds mPosPerFrame to params->mPos.
//   - mStoreNodePos set: stores node 0's position in mNodePos.
// None of these runs in this build: mPlacePending and mUsePosPerFrame follow only MC_SET_3C / MC_SET_3E, which no model
// script uses, and nothing sets mStoreNodePos.
//
// Matching:
//   - The table loads in the order cos2, sin2, cos0, sin0, cos1, sin1 give the index and load block.
//   - `y` holding height << 16 gives the texture scale block.
//   - `cur += 0x38` right before each DC_StoreRange keeps the argument copy into r0 behind the material and polygon
//     stores.
//   - The sh0 statement after the six table loads, with the scaleY/scaleZ copies before the if, gives the shift block.
//     The `16 << sh0` shift is then scheduled after the two products and the .bss address load, so the 16 lands in r8.
//   - The material colours dif and amb held in the dead locals y and x give the material block's registers.
//   - The texture key index held in the dead local sc, declared long, gives the stack slots (an int index takes the
//     other slot).
void DrawModelFileEx(u32 id, void *params, void *obj, u32 flags) {
    DrawParams *drawParams = params;
    Model *model = obj;
    MtxFx43 localMtx;
    Vec3 pos;
    Vec3 ofs;
    const u16 *keys[5];
    const u16 *mkeys[5];
    u32 *file;
    ModelTexAnims *texAnim;
    ModelTracks *srtAnim;
    ModelTracks *matAnim;
    int keyIndex;
    u8 *partCountPtr;
    int count;
    u32 lightOfs;
    int angOfs;
    ModelPart *mesh;
    long sc;
    ModelPart *src;
    int mode;
    u16 ang;
    s32 x, y;
    int sh0, outerShift;
    int part;
    s32 cos2, sin2, cos0, sin0, cos1, sin1;
    const ModelKeyTrack *track;
    int cull;
    s32 scaleX, scaleY, scaleZ;
    int angleIndex0, angleIndex1, angleIndex2;
    s32 texTransX, texTransY;
    s32 cos2Sin0, sin2Sin0;
    int e;
    u32 partWord;
    u32 polyFlags;
    int polyId;
    int alpha;
    u32 visMask;
    int sizeS, fmt, sizeT;
    int width, height;
    u32 tex, pltt;
    u32 texMask, srtMask;
    int k;
    int frame;
    s32 texScaleX, texScaleY;
    const u16 *keyCursor;
    const ModelFrameAnim *anim;
    const u16 *anim0;
    int pltt0;
    int texAngle;
    s32 halfWidth, halfHeight;
    long idx;
    u16 spe, emi;
    u32 se;
    u8 *cur;

    angOfs = 0;
    lightOfs = 0;
    if (!(gSystemState.mFlags & 0x80)) {
        OS_Terminate();
    }
    file = FindOrLoadCachedFile(id);
    gGxState.mPoseNodes = (PoseNode *) (file + 1);
    gGxState.mInverseScaleNodeIndex = 0xff;
    gGxState.mHighestNodeIndex = 0;
    if (drawParams->mDrawMode >= 4) {
        if (gMapState.mCamera.mView.mViewKind != VIEW_KIND_ORTHO_MODEL) {
            SetupOrthoModelView();
        }
        angOfs = 0x8000;
    } else if (gMapState.mCamera.mView.mViewKind != VIEW_KIND_CAMERA) {
        SetupCameraViewEx(FALSE);
    }
    mode = drawParams->mDrawMode;
    if (mode != 3 && mode != 5) {
        ang = ((*file & 0xff000000) >> 16) - drawParams->mUnk_38;
        if (mode != 1) {
            angleIndex0 = ang >> 4;
            angleIndex1 = (u16) (angOfs + drawParams->mSecondAngle) >> 4;
            angleIndex2 = drawParams->mThirdAngle >> 4;
            cos2 = FX_SinCosTable_[angleIndex2 * 2 + 1];
            sin2 = FX_SinCosTable_[angleIndex2 * 2];
            cos0 = FX_SinCosTable_[angleIndex0 * 2 + 1];
            sin0 = FX_SinCosTable_[angleIndex0 * 2];
            cos1 = FX_SinCosTable_[angleIndex1 * 2 + 1];
            sin1 = FX_SinCosTable_[angleIndex1 * 2];
            sh0 = (*file & 0xff0000) >> 16;
            cos2Sin0 = (cos2 * sin0) >> 12;
            sin2Sin0 = (sin2 * sin0) >> 12;
            gGxState.mModelShift = sh0;
            scaleX = 16 << sh0;
            scaleY = scaleX;
            scaleZ = scaleX;
            if (sh0 != 0) {
                sh0 = sh0 - 1;
                outerShift = 19 - sh0;
            } else {
                sh0 = 0;
                outerShift = 19;
            }
            if (drawParams->mNegateScaleX) {
                scaleX = -scaleX;
            }
            if (drawParams->mNegateScaleZ) {
                scaleZ = -scaleY;
            }
            localMtx._[2] = (scaleZ * -sin0) >> 7;
            localMtx._[0] = (scaleX * ((cos0 * cos1) >> sh0)) >> outerShift;
            localMtx._[1] = (scaleY * ((-cos0 * sin1) >> sh0)) >> outerShift;
            localMtx._[3] = (scaleX * ((-sin2Sin0 * cos1 + cos2 * sin1) >> sh0)) >> outerShift;
            localMtx._[4] = (scaleY * ((sin2Sin0 * sin1 + cos2 * cos1) >> sh0)) >> outerShift;
            localMtx._[8] = (scaleZ * ((cos2 * cos0) >> sh0)) >> outerShift;
            localMtx._[5] = (scaleZ * ((-sin2 * cos0) >> sh0)) >> outerShift;
            localMtx._[6] = (scaleX * ((cos2Sin0 * cos1 + sin2 * sin1) >> sh0)) >> outerShift;
            localMtx._[7] = (scaleY * ((-cos2Sin0 * sin1 + sin2 * cos1) >> sh0)) >> outerShift;
            switch (drawParams->mDrawMode) {
                case 0:
                    localMtx._[9] = drawParams->mPos.x;
                    localMtx._[10] = drawParams->mPos.y;
                    localMtx._[11] = drawParams->mPos.z;
                    MTX_Concat43(&localMtx, &gMapState.mViewMtx, &gCurrentMtx);
                    break;
                case 2:
                    localMtx._[9] = drawParams->mPos.x;
                    localMtx._[10] = drawParams->mPos.y;
                    localMtx._[11] = drawParams->mPos.z;
                    MTX_Concat43(&localMtx, &gMapState.mViewMtx, &gCurrentMtx);
                    MTX_ScaleApply43(&gCurrentMtx, &gCurrentMtx, drawParams->mScale, drawParams->mScale,
                                     drawParams->mScale);
                    if (drawParams->mInverseScaleNodeIndex != -1 && drawParams->mScale != 0x1000) {
                        gGxState.mInverseScaleNodeIndex = drawParams->mInverseScaleNodeIndex;
                        gGxState.mInverseScale = 0x100000 / drawParams->mScale;
                    }
                    lightOfs = drawParams->mPolyIdOffset;
                    break;
                case 4:
                    localMtx._[9] = drawParams->mPos.x << 6;
                    localMtx._[10] = drawParams->mPos.y << 6;
                    localMtx._[11] = drawParams->mPos.z;
                    sc = (drawParams->mScale << 2) / 32;
                    MTX_ScaleApply43(&localMtx, &gCurrentMtx, sc, sc, sc);
                    lightOfs = drawParams->mPolyIdOffset;
                    break;
            }
        } else {
            sc = GetRelativeScale(file, drawParams);
            MTX_ScaleApply43(&gPoseNodeMatrices[drawParams->mUnk_38], &gCurrentMtx, sc, sc, sc);
        }
        if (model != NULL) {
            gGxState.mUnk_45 = model->mPlacePending | model->mUnk_172_7;
            gGxState.mUnk_47 = model->mUnk_172_8;
            if (model->mPlacePending == TRUE) {
                if (gGxState.mPlaceEntryId == 0xffff) {
                    gGxState.mStopNodeIndex = model->mNodeIndex;
                    ComputePoseMatrices(-1, 0);
                    GetPoseNodePos(&pos, model->mNodeIndex);
                    drawParams->mPos.x -= pos.x - model->mNodePos.x;
                    drawParams->mPos.y -= pos.y - model->mNodePos.y;
                    drawParams->mPos.z -= pos.z - model->mNodePos.z;
                } else {
                    GetMapEntryPosById(gGxState.mPlaceEntryId, &drawParams->mPos);
                }
                localMtx._[9] = drawParams->mPos.x;
                localMtx._[10] = drawParams->mPos.y;
                localMtx._[11] = drawParams->mPos.z;
                MTX_Concat43(&localMtx, &gMapState.mViewMtx, &gCurrentMtx);
                if (gMapState.mCamera.mView.mViewKind == VIEW_KIND_ORTHO_MODEL) {
                    MTX_ScaleApply43(&gCurrentMtx, &gCurrentMtx, 0x80, 0x80, 0x80);
                }
                model->mPlacePending = FALSE;
                model->mUnk_172_7 = TRUE;
            }
            if (model->mUsePosPerFrame == TRUE) {
                drawParams->mPos.x += model->mPosPerFrame.x;
                drawParams->mPos.y += model->mPosPerFrame.y;
                drawParams->mPos.z += model->mPosPerFrame.z;
            }
        } else {
            gGxState.mUnk_45 = 0;
            gGxState.mUnk_47 = 0;
        }
        if (model != NULL && (model->mIdChanged | model->mClearBlend) == TRUE) {
            gGxState.mTrack1Blend = 0;
        }
        ComputePoseMatrices(-1, 0);
        if (model != NULL && model->mStoreNodePos == TRUE) {
            GetPoseNodePos(&ofs, 0);
            model->mNodePos.x = ofs.x;
            model->mNodePos.y = ofs.y;
            model->mNodePos.z = ofs.z;
        }
    } else {
        sc = GetRelativeScale(file, drawParams);
        G3_LoadMtx43(&gPoseNodeMatrices[drawParams->mUnk_38]);
        PutScale(sc, sc, sc);
        reg_G3X_MTX_STORE = 0;
    }
    texAnim = (ModelTexAnims *) (file + ((u16) file[0] * 4 + 1));
    srtAnim = (ModelTracks *) ((u8 *) texAnim + (texAnim->mCount * 4 + 2));
    matAnim = (ModelTracks *) ((u8 *) srtAnim + (srtAnim->mCount * 2 + 2));
    partCountPtr = (u8 *) matAnim + (matAnim->mCount * 2 + 2);
    count = partCountPtr[0];
    cur = AlignPtrUp4(partCountPtr + 1);
    if (model != NULL && model->mHideParts == TRUE) {
        count = 0;
    }
    part = 0;
    while (count-- != 0) {
        mesh = (ModelPart *) cur;
        if ((drawParams->mReplaceMask & (1 << part)) && (gSystemState.mFlags & 0x8000)) {
            src = GetFirstModelPart(drawParams->mReplaceModelIds[drawParams->mReplaceIndices[part]], 0);
        } else {
            src = mesh;
        }
        visMask = drawParams->mMatAnimMask & mesh->mMatAnimMask;
        polyFlags = 0;
        partWord = mesh->mUnk_00;
        pltt0 = (partWord & 0x10) ? 1 : 0;
        alpha = (partWord >> 23) & 0x1f;
        polyId = (lightOfs + (partWord >> 16)) & 0x3f;
        if (!(flags & 1)) {
            polyFlags = 0x8000;
        }
        if (flags & 2) {
            alpha = flags >> 27;
        }
        if (flags & 0x40) {
            polyId = flags >> 26;
        }
        if (flags & 0x1000) {
            polyFlags |= 0x800;
        }
        if (mesh->mTexFormat != 0) {
            fmt = mesh->mTexFormat & 7;
            sizeS = mesh->mTexLog2Sizes & 0xf;
            sizeT = mesh->mTexLog2Sizes >> 4;
            width = 8 << sizeS;
            height = 8 << sizeT;
            texMask = drawParams->mTexAnimMask & mesh->mTexAnimMask;
            srtMask = drawParams->mSrtAnimMask & mesh->mSrtAnimMask;
            if (texMask != 0 && (model == NULL || model->mStopAnim == FALSE)) {
                sc = 31 - LeadingZeroCount(texMask);
                anim = (const ModelFrameAnim *) ((u32) texAnim + 2 + texAnim->mEntries[sc].mOffset * 2);
                if (flags & 0x20) {
                    frame = flags >> 26;
                } else {
                    if ((flags & 0x200) && drawParams->mTexAnimFrame != 0xff) {
                        frame = drawParams->mTexAnimFrame;
                    } else if (model != NULL && (model->mFirstAnim.mId != 0 || model->mStepTexAnim == TRUE)) {
                        frame = model->mFirstAnim.mPlayFrames / model->mFirstAnim.mFramesPerAnimFrame;
                    } else {
                        frame = GetDrawFrame(drawParams);
                    }
                    frame = ((u32) (frame << 8) / texAnim->mEntries[sc].mDiv) % anim->mCount;
                }
                tex = FindOrLoadTex(anim->mFrames[frame].mTexSrcLow + (anim->mFrames[frame].mTexSrcHigh << 16),
                                    anim->mFrames[frame].mTexKey, GetTexByteSize(sizeS, sizeT, fmt),
                                    anim->mFrames[frame].mTexStoredSize);
                if (mesh->mPlttSrc != 0) {
                    pltt = FindOrLoadPltt(anim->mFrames[frame].mPlttSrcLow + (anim->mFrames[frame].mPlttSrcHigh << 16),
                                          anim->mFrames[frame].mPlttKey, mesh->mPlttSize);
                }
            } else {
                tex = FindOrLoadTex(src->mTexSrc, src->mTexKey, GetTexByteSize(sizeS, sizeT, fmt), src->mTexStoredSize);
                if (src->mPlttSrc != 0) {
                    pltt = FindOrLoadPltt(src->mPlttSrc, src->mPlttKey, src->mPlttSize);
                }
            }
            reg_G3X_TEXIMAGE_PARAM = (tex >> 3) | (fmt << 26) | 0x40000000 | (sizeS << 20) | (sizeT << 23) |
                                     (((mesh->mUnk_00 & 0xc00) >> 10) << 16) | (((mesh->mUnk_00 & 0x60) >> 5) << 18) |
                                     (pltt0 << 29);
            if (mesh->mPlttSrc != 0) {
                reg_G3X_PLTT_BASE = pltt >> (4 - (fmt == 2));
            }
            reg_G3X_MTX_MODE = 3;
            reg_G3X_MTX_IDENTITY = 0;
            if (srtMask != 0 && (model == NULL || model->mStopAnim == FALSE)) {
                k = 31 - LeadingZeroCount(srtMask);
                track = (const ModelKeyTrack *) ((u32) srtAnim + 2 + srtAnim->mOffsets[k] * 2);
                keyCursor = (const u16 *) ((const u8 *) track + track->mKeyOffset + 4);
                if (srtAnim->mCount <= k) {
                    OS_Terminate();
                }
                if ((flags & 0x200) && (frame = drawParams->mDrawFrame) != 0xff) {
                } else if (model != NULL) {
                    frame = model->mFirstAnim.mPlayFrames - 1;
                    if (frame < 0) {
                        frame += GetAnimFrameCount(model->mFirstAnim.mId) * model->mFirstAnim.mFramesPerAnimFrame;
                    }
                    frame = frame / model->mFirstAnim.mFramesPerAnimFrame;
                } else {
                    frame = GetDrawFrame(drawParams) % track->mCount;
                }
                for (keyIndex = 0; keyIndex < 5; keyIndex++) {
                    keys[keyIndex] = keyCursor;
                    keyCursor++;
                }
                texAngle = GetAnimKeyAngle((const AnimKey *) keys[2], (const u8 *) track, frame);
                if (texAngle != 0) {
                    halfWidth = (width << 16) / 2;
                    halfHeight = (height << 16) / 2;
                    idx = (texAngle >> 4) * 2;
                    PutTrans(halfWidth, halfHeight, 0);
                    G3_RotZ(FX_SinCosTable_[idx], FX_SinCosTable_[idx + 1]);
                    PutTrans(-halfWidth, -halfHeight, 0);
                }
                texScaleX = GetAnimKeyValue((const AnimKey16 *) keys[0], (const u8 *) track, frame);
                texScaleY = GetAnimKeyValue((const AnimKey16 *) keys[1], (const u8 *) track, frame);
                if (texScaleX != 0x1000 || texScaleY != 0x1000) {
                    y = height << 16;
                    PutTrans(0, y, 0);
                    PutScale(texScaleX, texScaleY, 0x1000);
                    PutTrans(0, -y, 0);
                }
                texTransX = GetAnimKeyValue((const AnimKey16 *) keys[3], (const u8 *) track, frame);
                texTransY = GetAnimKeyValue((const AnimKey16 *) keys[4], (const u8 *) track, frame);
                PutTrans((-texTransX * width) << 4, (texTransY * height) << 4, 0);
            } else {
                if ((mesh->mTexTransX | mesh->mTexTransY) != 0) {
                    x = !(mesh->mUnk_00 & 0x20) ? width * mesh->mTexTransX / 128
                                                : mesh->mTexScaleX * width / 16 * mesh->mTexTransX / 128;
                    y = !(mesh->mUnk_00 & 0x40) ? height * mesh->mTexTransY / 128
                                                : -mesh->mTexScaleY * height / 16 * mesh->mTexTransY / 128;
                    PutTrans(x << 16, y << 16, 0x10000);
                }
                if (mesh->mTexScaleX != 16 || mesh->mTexScaleY != 16) {
                    PutTrans((width * (mesh->mTexScaleX - 16)) << 16, (height * (mesh->mTexScaleY - 16) / 16) << 16, 0);
                    PutScale((mesh->mTexScaleX << 12) / 16, (mesh->mTexScaleY << 12) / 16, 0x1000);
                }
            }
            reg_G3X_MTX_MODE = 2;
        } else {
            reg_G3X_TEXIMAGE_PARAM = 0;
        }
        if (visMask != 0 && (model == NULL || model->mStopAnim == FALSE)) {
            k = 31 - LeadingZeroCount(visMask);
            track = (const ModelKeyTrack *) ((u32) matAnim + 2 + matAnim->mOffsets[k] * 2);
            keyCursor = (const u16 *) ((const u8 *) track + track->mKeyOffset + 4);
            if (matAnim->mCount <= k) {
                OS_Terminate();
            }
            if ((flags & 0x200) && drawParams->mMatAnimFrame != 0xff) {
                frame = drawParams->mMatAnimFrame;
            } else if (model != NULL) {
                frame = model->mFirstAnim.mPlayFrames / model->mFirstAnim.mFramesPerAnimFrame;
            } else {
                frame = GetDrawFrame(drawParams) % track->mCount;
            }
            for (keyIndex = 0; keyIndex < 5; keyIndex++) {
                mkeys[keyIndex] = keyCursor;
                keyCursor++;
            }
            if (!(flags & 2)) {
                alpha = MatKeyByte((const MatKey *) mkeys[4], track, frame);
                if (alpha == 0) {
                    cur = cur + 0x38 + (mesh->mCommandSize & ~3);
                    continue;
                }
            }
            y = (u16) MatKeyValue((const MatKey *) mkeys[0], track, frame);
            x = (u16) MatKeyValue((const MatKey *) mkeys[1], track, frame);
            spe = MatKeyValue((const MatKey *) mkeys[2], track, frame);
            emi = MatKeyValue((const MatKey *) mkeys[3], track, frame);
        } else {
            x = mesh->mDifAmbHigh;
            y = mesh->mDifAmbLow;
            spe = mesh->mSpeEmiLow;
            emi = mesh->mSpeEmiHigh;
        }
        if (flags & 4) {
            PutPolygonAttr(gMapState.mCamera.mView.mLightMask, 3, 1, 0, alpha, 0);
            PutMaterial(y | (((flags & 0x10) ? 0x7fff : x) << 16), spe | (emi << 16));
            cur += 0x38;
            DC_StoreRange(cur, mesh->mCommandSize);
            MI_SendGXCommand(3, cur, mesh->mCommandSize);
            PutPolygonAttr(gMapState.mCamera.mView.mLightMask, 3, 3, 8, alpha, 0);
            if (flags & 0x10) {
                x = 0x7fff;
            }
            PutMaterial(y | (x << 16) | 0x8000, spe | (emi << 16));
            MI_SendGXCommand(3, cur, mesh->mCommandSize);
        } else {
            if (!(drawParams->mNegateScaleX ^ drawParams->mNegateScaleZ)) {
                cull = (mesh->mUnk_00 >> 7) & 3;
            } else {
                cull = ((mesh->mUnk_00 & 0x80) >> 6) + ((mesh->mUnk_00 & 0x100) >> 8);
            }
            if (flags & 0x10) {
                x = 0x7fff;
            }
            PutMaterial(y | (x << 16) | 0x8000, spe | (emi << 16));
            PutPolygonAttr(gMapState.mCamera.mView.mLightMask, (flags & 8) ? 2 : 0, cull, polyId, alpha, polyFlags);
            cur += 0x38;
            DC_StoreRange(cur, mesh->mCommandSize);
            MI_SendGXCommand(3, cur, mesh->mCommandSize);
        }
        part++;
        cur += mesh->mCommandSize & ~3;
    }
    ClearAnimTracks();
}

void ProjectToScreen(void *pos, s32 *out) {
    ProjectToScreenEx(pos, out, 0);
}

// Projects `pos` through gMapState.mViewMtx to the screen, centred on (128, 96). With steps 0, out receives the point.
// Otherwise out (in 1/0x1000 pixels) moves 1/steps of the way to it, and jumps there when the distance is below
// `steps` or 0xc000 or more. That path does not run in this build: the only caller, ProjectToScreen, passes 0.
void ProjectToScreenEx(const Vec3 *pos, s32 *out, int steps) {
    Vec3 testPos;
    fx32 testW;
    s32 x, y, z;
    reg_G3X_MTX_MODE = 1;
    G3_LoadMtx43(&gMapState.mViewMtx);
    z = pos->z;
    y = pos->y;
    x = pos->x;
    reg_G3X_MTX_TRANS = x;
    reg_G3X_MTX_TRANS = y;
    reg_G3X_MTX_TRANS = z;
    reg_G3X_POS_TEST = 0;
    reg_G3X_POS_TEST = 0;
    while (G3X_GetPositionTestResult(&testPos, &testW) != 0) {
    }
    if (steps == 0) {
        s32 screenY = (-testPos.y * 192) / (testW << 1) + 96;
        s32 screenX = (testPos.x << 8) / (testW << 1) + 128;
        out[0] = screenX;
        out[1] = screenY;
    } else {
        s32 dx, targetX, divisor;
        s32 dy, targetY;
        divisor = (testW << 1) >> 12;
        targetX = (testPos.x << 8) / divisor + 0x80000;
        targetY = (-testPos.y * 192) / divisor + 0x60000;
        dx = targetX - out[0];
        dy = targetY - out[1];
        if (abs(dx) >= steps && abs(dx) < 0xc000) {
            out[0] += dx / steps;
        } else {
            out[0] = targetX;
        }
        if (abs(dy) >= steps && abs(dy) < 0xc000) {
            out[1] += dy / steps;
        } else {
            out[1] = targetY;
        }
    }
}

int GetTexByteSize(int log2w, int log2h, int format) {
    u8 bits[8] = {0, 8, 2, 4, 8, 0, 8, 16};
    return ((8 << log2w) * (8 << log2h) * bits[format]) / 8;
}

#pragma thumb on

int GetAnimFrameCount(u16 id) {
    u16 *file = FindOrLoadCachedFile(id);
    if (file[2] == 1) {
        return file[1];
    }
    if (file[2] == 2) {
        return file[1] >> 1;
    }
    return file[1] / file[2];
}

int GetTrackFrameCount(Model *model, int track) {
    return GetAnimFrameCount(model->mAnim[track].mId);
}

// Sets the frame of animation 0 (mFirstAnim is mAnim[0]) to frameIndex; GetModelFrameIndex reads it back.
void SetModelFrameIndex(Model *model, int frameIndex) {
    model->mFirstAnim.mPlayFrames = frameIndex * model->mFirstAnim.mFramesPerAnimFrame;
}

int GetModelFrameIndex(Model *model) {
    return model->mFirstAnim.mPlayFrames / model->mFirstAnim.mFramesPerAnimFrame;
}

void SplitAnimFrameAndAdvance(u16 id, u16 *frame, u32 count, int step, s32 *whole, s32 *next, s32 *rest, int loop) {
    u16 saved = *frame;
    *whole = DivideWithRemainder(*frame, count, (u32 *) rest);
    *next = *whole + 1;
    *rest = (*rest << 8) / count;
    if (step != 0) {
        *frame += step;
        if (*frame >= GetAnimFrameCount(id) * count) {
            if (loop == 1) {
                *frame = 0;
            } else {
                *frame = saved;
            }
        }
    }
}

// Wraps or holds the play frames at the end of the model file's first texture animation; returns 1 when it ended.
BOOL WrapOrHoldModelTexAnim(Model *model) {
    u16 *data = FindOrLoadCachedFile(model->mId);
    u16 *r;
    int scale, limit, count;
    data = (u16 *) ((u8 *) data + ((*(u32 *) data & 0xffff) * 4 + 1) * 4);
    r = data + data[1];
    limit = r[1];
    count = model->mFirstAnim.mFramesPerAnimFrame;
    scale = data[2];
    if ((u32) ((model->mFirstAnim.mPlayFrames << 8) / (scale * count)) >= limit) {
        s32 length = (limit * scale * count) / 256;
        if (model->mHoldAtEnd == FALSE) {
            model->mFirstAnim.mPlayFrames -= length;
        } else {
            model->mFirstAnim.mPlayFrames = length - 1;
        }
        return TRUE;
    }
    return FALSE;
}

// Fills track `track` from the model's animation and steps it; returns 1 when the animation ended.
BOOL FillAnimTrack(Model *model, u32 track) {
    ModelAnim *anim = &model->mAnim[track];
    AnimTrack *animTrack = &gGxState.mAnimTracks[track];
    u32 pos;
    u32 rest;
    if (anim->mId != 0) {
        animTrack->mData = FindOrLoadCachedFile(anim->mId);
        animTrack->mFlags = anim->mFlags;
        if (anim->mFramesPerAnimFrame == 2) {
            animTrack->mFrameIndex = (u32) anim->mPlayFrames >> 1;
            animTrack->mNextWeight = (anim->mPlayFrames & 1) << 7;
        } else {
            animTrack->mFrameIndex = DivideWithRemainder(anim->mPlayFrames, anim->mFramesPerAnimFrame, &rest);
            animTrack->mNextWeight = (rest << 8) / anim->mFramesPerAnimFrame;
        }
        gGxState.mTrackFillCount++;
        pos = animTrack->mFrameIndex;
        if (pos == GetTrackFrameCount(model, track) - 1) {
            animTrack->mNextWeight = 0;
            if (anim->mFlags & 0x10) {
                anim->mId = 0;
                return TRUE;
            }
            if (anim->mFlags & 8) {
                return TRUE;
            }
        } else {
            animTrack->mNextFrameIndex = pos + 1;
        }
        if (track < 1) {
            if (!(anim->mFlags & 0x20) && !(gSystemState.mFlags & 0x80000000) && !model->mStopAnim) {
                anim->mPlayFrames++;
            }
            if (model->mBlendRemaining == 0) {
                model->mIdChanged = FALSE;
                model->mUnk_172_7 = FALSE;
            }
            if (anim->mPlayFrames == GetTrackFrameCount(model, track) * anim->mFramesPerAnimFrame - 1) {
                if (model->mHoldAtEnd == TRUE) {
                    anim->mFlags |= 0x20;
                    anim->mPlayFrames--;
                }
                return TRUE;
            }
            if (anim->mPlayFrames == GetTrackFrameCount(model, track) * anim->mFramesPerAnimFrame) {
                anim->mPlayFrames = 0;
            }
        }
    } else {
        animTrack->mData = NULL;
        if (model->mStepTexAnim == TRUE) {
            if (model->mReachedStep == FALSE) {
                model->mFirstAnim.mPlayFrames++;
            }
            return WrapOrHoldModelTexAnim(model);
        }
    }
    return FALSE;
}

// FillAnimTrack, run once more when it did not end while gSystemState.mExtraSteps is above 0 and flag 0x40 is set.
BOOL FillAnimTrackWithExtraStep(Model *model, u32 track) {
    int ended = FillAnimTrack(model, track);
    if (ended == 0 && gSystemState.mExtraSteps > 0 && (gSystemState.mFlags & 0x40)) {
        ended |= FillAnimTrack(model, track);
    }
    return ended;
}

void UpdateModelScript(Model *model) {
    u32 mask = model->mSignals & model->mEventMask & ~model->mBlockedSignals;
    if (mask != 0) {
        int best = -1;
        int i = 0;
        u32 bestKey;
        if (mask != 0) {
            u32 cur = model->mEventKey;
            for (; mask != 0; mask >>= 1) {
                u32 key = model->mEvents[i].mKey;
                if ((mask & 1) && key != cur && (key >> 8) >= (cur >> 8)) {
                    if (best == -1 || (key >> 8) >= (bestKey >> 8)) {
                        bestKey = key;
                        best = i;
                    }
                }
                i++;
            }
        }
        if (best != -1) {
            if (model->mFlags & 4) {
                model->mReturnCommand = model->mEvents[best].mCommand;
                model->mCommand = model->mEvents[32].mCommand;
            } else {
                model->mCommand = model->mEvents[best].mCommand;
            }
        }
    }
    ExecModelScript(model);
    model->mSignals = 0;
}

// Copies animation 0 to animation 1 and sets the caller's slot counter to 0.
void CopyAnimToTrack1AndClearAnimIndex(Model *model, s32 *slot) {
    model->mAnim[1] = model->mAnim[0];
    *slot = 0;
}

void StartModelAnim(Model *model, s32 *slot, int id, int framesPerAnimFrame, int flags, int mode) {
    int frameIndex;
    if (*slot == 0) {
        frameIndex = GetModelFrameIndex(model);
        ClearAnimTracks();
        ClearFirstAnimId(model);
        if (model->mMovePending == TRUE) {
            u16 *hdr = FindOrLoadCachedFile(id);
            Vec3 target;
            GetMapEntryPosById(gGxState.mMoveEntryId, &target);
            model->mPosPerFrame.x = (target.x - model->mNodePos.x) / (hdr[1] * framesPerAnimFrame);
            model->mPosPerFrame.y = (target.y - model->mNodePos.y) / (hdr[1] * framesPerAnimFrame);
            model->mPosPerFrame.z = (target.z - model->mNodePos.z) / (hdr[1] * framesPerAnimFrame);
            model->mUsePosPerFrame = TRUE;
            model->mMovePending = FALSE;
        } else {
            model->mUsePosPerFrame = FALSE;
        }
        if (id != model->mPrevAnim.mId && model->mPrevAnim.mId != 0) {
            if (flags & 0x20) {
                model->mBlendRemaining = 1;
            } else {
                model->mBlendRemaining = 0x10;
            }
        }
    }
    if (framesPerAnimFrame == 0) {
        OS_Terminate();
    }
    model->mAnim[*slot].mId = id;
    model->mAnim[*slot].mFramesPerAnimFrame = framesPerAnimFrame;
    model->mAnim[*slot].mFlags = flags & ~0x20;
    model->mAnim[*slot].mPlayFrames = 0;
    model->mAnimEnded = FALSE;
    if (*slot == 0) {
        if (mode < 0) {
            SetModelFrameIndex(model, frameIndex);
        } else {
            SetModelFrameIndex(model, mode);
        }
    }
}

int GetModelScriptReg(Model *model, u16 id) {
    id &= 0x1f;
    if (id > 0xf) {
        if (id == 0x1f) {
            return NextRandom();
        }
        if (id == 0x1e) {
            return model->mEventKey;
        }
        if (id == 0x17) {
            return model->mFirstAnim.mId;
        }
        if (id == 0x1d) {
            return model->mId;
        }
        if (id == 0x1c) {
            return model->mEventMask;
        }
        if (id == 0x19) {
            return model->mSignals;
        }
        if (id == 0x1b) {
            return model->mNodeIndex;
        }
        if (id == 0x1a) {
            return model->mBlockedSignals;
        }
        if (id == 0x18) {
            return (model->mHideParts << 4) +
                   (((model->mFlags & MODEL_COMPARE_MASK) << 2) + (model->mClearBlend + (model->mUnk_172_7 << 1)));
        }
        if (id == 0x16) {
            return gSystemState.mModelScriptReg;
        }
        if (id > 0xf) {
            OS_Terminate();
        }
    }
    return model->mRegs[id];
}

void SetModelScriptReg(Model *model, u16 id, u32 value) {
    id &= 0x1f;
    if (id > 0xf) {
        if (id == 0x1e) {
            if (model->mPrevEventKey != value) {
                model->mPrevEventKey = model->mEventKey;
            }
            model->mEventKey = value;
            model->mUnk_149 = model->mUnk_148;
            model->mBlockedSignals = 0;
            model->mUnk_148 = 0;
            return;
        }
        if (id == 0x17) {
            model->mFirstAnim.mId = value;
            return;
        }
        if (id == 0x1d) {
            if (model->mId != value) {
                model->mIdChanged = TRUE;
                model->mId = value;
            }
            return;
        }
        if (id == 0x1c) {
            model->mEventMask = value;
            return;
        }
        if (id == 0x1b) {
            model->mNodeIndex = value;
            return;
        }
        if (id == 0x1a) {
            model->mBlockedSignals = value;
            return;
        }
        if (id == 0x19) {
            model->mSignals = value;
            return;
        }
        if (id == 0x18) {
            model->mClearBlend = value & 1;
            model->mUnk_172_7 = (value >> 1) & 1;
            model->mHideParts = (value >> 4) & 1;
            return;
        }
        if (id == 0x16) {
            gSystemState.mModelScriptReg = value;
            return;
        }
        if (id > 0xf) {
            OS_Terminate();
        }
    }
    model->mRegs[id] = value;
}

// Steps animation 0, then animation 1 while the blend count is not 0, else copies animation 0 to animation 1.
void StepModelAnims(Model *model, s32 *slot) {
    switch (model->mFirstAnim.mId) {
        default:
            model->mAnimEnded |= FillAnimTrackWithExtraStep(model, 0);
            break;
        case 0:
            model->mAnimEnded |= FillAnimTrackWithExtraStep(model, 0);
            break;
    }
    if (model->mBlendRemaining != 0) {
        u8 blend;
        FillAnimTrackWithExtraStep(model, 1);
        blend = model->mBlendRemaining;
        model->mBlendRemaining = blend - 1;
        gGxState.mTrack1Blend = blend;
    } else {
        CopyAnimToTrack1AndClearAnimIndex(model, slot);
    }
}

// Runs the model's command list at mCommand until a command stops it. A command is a 16-bit word: bits 10-15 the
// command, bits 8-9 the operand mode, bits 0-7 a signed argument. Most commands are followed by a 16-bit operand word.
// In the register commands the argument names the register (read with GetModelScriptReg, written with
// SetModelScriptReg). Mode 2 takes the operand word as a value, mode 1 as a register number; mode 0 takes the value
// from bits 5-7 of the argument and has no operand word. mFlags bit 0 is the equal flag, bit 1 the less flag.
// The model scripts of this build (script_data.c) use only MC_ADD, MC_ANIM, MC_EVENT, MC_FLAG, MC_JUMP, MC_SET,
// MC_STEP, MC_WAIT and MC_WAIT_OR_IDLE.
BOOL ExecModelScript(Model *scriptModel) {
    s32 slot;
    BOOL cont;
    if (scriptModel->mCommand == NULL) {
        scriptModel->mAnimEnded = FillAnimTrackWithExtraStep(scriptModel, 0) | scriptModel->mAnimEnded;
    } else {
        cont = TRUE;
        slot = 0;
        scriptModel->mReachedStep = FALSE;
        scriptModel->mHoldAtEnd = FALSE;
        scriptModel->mPlacePending = FALSE;
        do {
            u16 commandWord = scriptModel->mCommand[0];
            s8 arg = commandWord;
            u16 mode = (commandWord & 0x300) >> 8;
            s16 val = scriptModel->mCommand[1];
            s32 step = 2;
            s32 regValue;
            switch ((u16) (commandWord >> 10)) {
                // Jump by the offset.
                case MC_JUMP:
                    if (mode == MM_VALUE) {
                        val = arg;
                    }
                    scriptModel->mCommand += val;
                    break;
                // MM_BITS returns to the saved position; MM_VALUE saves the next position and jumps.
                case MC_CALL:
                    if (mode == MM_BITS) {
                        scriptModel->mCommand = scriptModel->mReturnCommand;
                    } else if (mode == MM_VALUE) {
                        scriptModel->mReturnCommand = scriptModel->mCommand + 2;
                        scriptModel->mCommand += val;
                    }
                    break;
                // Jump if the equal flag (bit 0) is set.
                case MC_JUMP_IF_EQUAL:
                    if (mode == MM_VALUE) {
                        step = 1;
                        val = arg;
                    }
                    if (scriptModel->mFlags & MODEL_COMPARE_EQUAL) {
                        scriptModel->mCommand += val;
                    } else {
                        scriptModel->mCommand += step;
                    }
                    break;
                // Jump if the less flag (bit 1) is clear.
                case MC_JUMP_IF_NOT_LESS:
                    if (mode == MM_VALUE) {
                        step = 1;
                        val = arg;
                    }
                    if (!(scriptModel->mFlags & MODEL_COMPARE_LESS)) {
                        scriptModel->mCommand += val;
                    } else {
                        scriptModel->mCommand += step;
                    }
                    break;
                // Jump if the less flag is clear or the equal flag is set.
                case MC_JUMP_IF_NOT_LESS_OR_EQUAL:
                    if (mode == MM_VALUE) {
                        step = 1;
                        val = arg;
                    }
                    if (!(scriptModel->mFlags & MODEL_COMPARE_LESS) || (scriptModel->mFlags & MODEL_COMPARE_EQUAL)) {
                        scriptModel->mCommand += val;
                    } else {
                        scriptModel->mCommand += step;
                    }
                    break;
                // Jump if the less flag is set.
                case MC_JUMP_IF_LESS:
                    if (mode == MM_VALUE) {
                        step = 1;
                        val = arg;
                    }
                    if (scriptModel->mFlags & MODEL_COMPARE_LESS) {
                        scriptModel->mCommand += val;
                    } else {
                        scriptModel->mCommand += step;
                    }
                    break;
                // Jump if either flag is set.
                case MC_JUMP_IF_EITHER:
                    if (mode == MM_VALUE) {
                        step = 1;
                        val = arg;
                    }
                    if (scriptModel->mFlags & MODEL_COMPARE_MASK) {
                        scriptModel->mCommand += val;
                    } else {
                        scriptModel->mCommand += step;
                    }
                    break;
                // Jump if the equal flag is clear.
                case MC_JUMP_IF_NOT_EQUAL:
                    if (mode == MM_VALUE) {
                        step = 1;
                        val = arg;
                    }
                    if (!(scriptModel->mFlags & MODEL_COMPARE_EQUAL)) {
                        scriptModel->mCommand += val;
                    } else {
                        scriptModel->mCommand += step;
                    }
                    break;
                // Test a bit of a register: the equal flag is set when the bit is set.
                case MC_TEST_BIT:
                    scriptModel->mFlags &= ~MODEL_COMPARE_MASK;
                    if (mode == MM_REG) {
                        val = GetModelScriptReg(scriptModel, val);
                    } else if (mode == MM_BITS) {
                        val = (u8) arg >> 5;
                        step = 1;
                    }
                    if (GetModelScriptReg(scriptModel, arg) & (1 << val)) {
                        scriptModel->mFlags |= MODEL_COMPARE_EQUAL;
                    }
                    scriptModel->mCommand += step;
                    break;
                // Test a bit of a register, then clear it.
                case MC_TEST_CLEAR_BIT: {
                    scriptModel->mFlags &= ~MODEL_COMPARE_MASK;
                    if (mode == MM_REG) {
                        val = GetModelScriptReg(scriptModel, val);
                    } else if (mode == MM_BITS) {
                        val = (u8) arg >> 5;
                        step = 1;
                    }
                    regValue = GetModelScriptReg(scriptModel, arg);
                    if (regValue & (1 << val)) {
                        scriptModel->mFlags |= MODEL_COMPARE_EQUAL;
                    }
                    regValue &= ~(1 << val);
                    SetModelScriptReg(scriptModel, arg, regValue);
                    scriptModel->mCommand += step;
                    break;
                }
                // Test a bit of a register, then set it.
                case MC_TEST_SET_BIT: {
                    scriptModel->mFlags &= ~MODEL_COMPARE_MASK;
                    if (mode == MM_REG) {
                        val = GetModelScriptReg(scriptModel, val);
                    } else if (mode == MM_BITS) {
                        val = (u8) arg >> 5;
                        step = 1;
                    }
                    regValue = GetModelScriptReg(scriptModel, arg);
                    if (regValue & (1 << val)) {
                        scriptModel->mFlags |= MODEL_COMPARE_EQUAL;
                    }
                    regValue |= 1 << val;
                    SetModelScriptReg(scriptModel, arg, regValue);
                    scriptModel->mCommand += step;
                    break;
                }
                // Read a register (MM_REG) and drop the value.
                case MC_READ:
                    if (mode == MM_REG) {
                        GetModelScriptReg(scriptModel, arg);
                        step = 1;
                    }
                    scriptModel->mCommand += step;
                    break;
                // Register = operand.
                case MC_SET:
                    if (mode == MM_REG) {
                        val = GetModelScriptReg(scriptModel, val);
                    } else if (mode == MM_BITS) {
                        val = arg >> 5;
                        step = 1;
                    }
                    SetModelScriptReg(scriptModel, arg, val);
                    scriptModel->mCommand += step;
                    break;
                // Register += operand.
                case MC_ADD:
                    if (mode == MM_VALUE) {
                        SetModelScriptReg(scriptModel, arg, val + GetModelScriptReg(scriptModel, arg));
                    } else if (mode == MM_REG) {
                        SetModelScriptReg(scriptModel, arg,
                                          GetModelScriptReg(scriptModel, arg) + GetModelScriptReg(scriptModel, val));
                    } else if (mode == MM_BITS) {
                        SetModelScriptReg(scriptModel, arg, (arg >> 5) + GetModelScriptReg(scriptModel, arg));
                        step = 1;
                    }
                    scriptModel->mCommand += step;
                    break;
                // Register -= operand.
                case MC_SUB:
                    if (mode == MM_VALUE) {
                        SetModelScriptReg(scriptModel, arg, GetModelScriptReg(scriptModel, arg) - val);
                    } else if (mode == MM_REG) {
                        SetModelScriptReg(scriptModel, arg,
                                          GetModelScriptReg(scriptModel, arg) - GetModelScriptReg(scriptModel, val));
                    } else if (mode == MM_BITS) {
                        SetModelScriptReg(scriptModel, arg, GetModelScriptReg(scriptModel, arg) - (arg >> 5));
                        step = 1;
                    }
                    scriptModel->mCommand += step;
                    break;
                // Register *= operand.
                case MC_MUL:
                    if (mode == MM_VALUE) {
                        SetModelScriptReg(scriptModel, arg, GetModelScriptReg(scriptModel, arg) * val);
                    } else if (mode == MM_REG) {
                        SetModelScriptReg(scriptModel, arg,
                                          GetModelScriptReg(scriptModel, arg) * GetModelScriptReg(scriptModel, val));
                    } else if (mode == MM_BITS) {
                        SetModelScriptReg(scriptModel, arg, GetModelScriptReg(scriptModel, arg) * (arg >> 5));
                        step = 1;
                    }
                    scriptModel->mCommand += step;
                    break;
                // Register &= operand.
                case MC_AND:
                    if (mode == MM_VALUE) {
                        SetModelScriptReg(scriptModel, arg, GetModelScriptReg(scriptModel, arg) & val);
                    } else if (mode == MM_REG) {
                        SetModelScriptReg(scriptModel, arg,
                                          GetModelScriptReg(scriptModel, arg) & GetModelScriptReg(scriptModel, val));
                    } else if (mode == MM_BITS) {
                        SetModelScriptReg(scriptModel, arg, GetModelScriptReg(scriptModel, arg) & (arg >> 5));
                        step = 1;
                    }
                    scriptModel->mCommand += step;
                    break;
                // Compare a register with the operand: less flag if smaller, equal flag if equal.
                case MC_COMPARE:
                    scriptModel->mFlags &= ~MODEL_COMPARE_MASK;
                    if (mode == MM_REG) {
                        val = GetModelScriptReg(scriptModel, val);
                    } else if (mode == MM_BITS) {
                        val = arg >> 5;
                        step = 1;
                    }
                    if (GetModelScriptReg(scriptModel, arg) < val) {
                        scriptModel->mFlags |= MODEL_COMPARE_LESS;
                    } else if (val == GetModelScriptReg(scriptModel, arg)) {
                        scriptModel->mFlags |= MODEL_COMPARE_EQUAL;
                    }
                    scriptModel->mCommand += step;
                    break;
                // Register %= operand (unsigned).
                case MC_MOD:
                    if (mode == MM_VALUE) {
                        SetModelScriptReg(scriptModel, arg, (u32) GetModelScriptReg(scriptModel, arg) % val);
                    } else if (mode == MM_REG) {
                        SetModelScriptReg(scriptModel, arg,
                                          (u32) GetModelScriptReg(scriptModel, arg) %
                                              GetModelScriptReg(scriptModel, val));
                    }
                    scriptModel->mCommand += 2;
                    break;
                // Set gGxState.mPlaceEntryId and mPlacePending: the next DrawModelFileEx moves the model to that map
                // entry.
                case MC_SET_3C:
                    if (mode == MM_VALUE) {
                        gGxState.mPlaceEntryId = val;
                        scriptModel->mCommand += 2;
                    } else if (mode == MM_REG) {
                        gGxState.mPlaceEntryId = GetModelScriptReg(scriptModel, arg);
                        scriptModel->mCommand += 1;
                    } else if (mode == MM_BITS) {
                        gGxState.mPlaceEntryId = ((arg & 0xf0) << 4) + (arg & 0xf);
                        scriptModel->mCommand += 1;
                    }
                    scriptModel->mPlacePending = TRUE;
                    break;
                // Set mPosLookAtTrack.mOrigin from entry `id` (GetMapEntry), or clear it for id -1.
                // UpdateCamera's modes 10 and 11 add this point to both the position and the look-at point.
                case MC_LOOK_AT: {
                    u16 id;
                    void *entry;
                    if (mode == MM_VALUE) {
                        id = val;
                        scriptModel->mCommand += 2;
                    } else if (mode == MM_REG) {
                        id = GetModelScriptReg(scriptModel, arg);
                        scriptModel->mCommand += 1;
                    } else if (mode == MM_BITS) {
                        id = ((arg & 0xf0) << 4) + (arg & 0xf);
                        scriptModel->mCommand += 1;
                    }
                    // The test against -1 is always true: id is 16-bit.
                    if (id != -1) {
                        entry = GetMapEntry(id, 0);
                        if (entry == NULL) {
                            OS_Terminate();
                        }
                        gMapState.mCamera.mMotion.mPosLookAtTrack.mOrigin.x = GetMapEntryX(entry);
                        gMapState.mCamera.mMotion.mPosLookAtTrack.mOrigin.y = GetMapEntryY(entry);
                        gMapState.mCamera.mMotion.mPosLookAtTrack.mOrigin.z = GetMapEntryZ(entry);
                    } else {
                        gMapState.mCamera.mMotion.mPosLookAtTrack.mOrigin.x = 0;
                        gMapState.mCamera.mMotion.mPosLookAtTrack.mOrigin.y = 0;
                        gMapState.mCamera.mMotion.mPosLookAtTrack.mOrigin.z = 0;
                    }
                    break;
                }
                // Set gGxState.mMoveEntryId (the map entry StartModelAnim moves the model towards), reset
                // mPlaceEntryId to 0xffff and set mPlacePending and mMovePending.
                case MC_SET_3E:
                    if (mode == MM_VALUE) {
                        gGxState.mMoveEntryId = val;
                        scriptModel->mCommand += 2;
                    } else if (mode == MM_REG) {
                        gGxState.mMoveEntryId = GetModelScriptReg(scriptModel, arg);
                        scriptModel->mCommand += 1;
                    } else if (mode == MM_BITS) {
                        gGxState.mMoveEntryId = ((arg & 0xf0) << 4) + (arg & 0xf);
                        scriptModel->mCommand += 1;
                    }
                    gGxState.mPlaceEntryId = 0xffff;
                    scriptModel->mPlacePending = TRUE;
                    scriptModel->mMovePending = TRUE;
                    break;
                // Set flag bit 2 from the argument.
                case MC_FLAG:
                    scriptModel->mFlags = (scriptModel->mFlags & ~4) | (arg << 2);
                    scriptModel->mCommand += 1;
                    break;
                // Set mUnk_148, mUnk_144 and mUnk_146. Nothing reads them in this build (mUnk_148 is only copied to
                // mUnk_149, which nothing reads).
                case MC_TRACK:
                    if (mode == MM_VALUE) {
                        scriptModel->mUnk_148 = arg;
                    } else {
                        scriptModel->mUnk_148 = GetModelScriptReg(scriptModel, arg);
                    }
                    scriptModel->mUnk_144 = val;
                    scriptModel->mUnk_146 = scriptModel->mCommand[2];
                    scriptModel->mCommand += 3;
                    break;
                // Set event `arg` (target and key) and its bit in mEventMask; index -1 uses entry 32 and sets flag
                // bit 2.
                case MC_EVENT:
                    if (arg == -1) {
                        scriptModel->mFlags |= 4;
                        arg = 32;
                    } else {
                        scriptModel->mEventMask |= 1 << arg;
                    }
                    scriptModel->mEvents[arg].mCommand = scriptModel->mCommand + val;
                    scriptModel->mEvents[arg].mKey = scriptModel->mCommand[2];
                    scriptModel->mCommand += 3;
                    break;
                // Set the model id and start animation 0 of it.
                case MC_MODEL:
                    if (mode == MM_REG) {
                        val = GetModelScriptReg(scriptModel, val);
                    }
                    scriptModel->mId = val;
                    StartModelAnim(scriptModel, &slot, 0, arg & 0x7f, 0, 0);
                    slot++;
                    scriptModel->mStepTexAnim = TRUE;
                    if (arg & 0x80) {
                        scriptModel->mFirstAnim.mPlayFrames =
                            (scriptModel->mPrevAnim.mPlayFrames * scriptModel->mFirstAnim.mFramesPerAnimFrame) /
                            scriptModel->mPrevAnim.mFramesPerAnimFrame;
                        WrapOrHoldModelTexAnim(scriptModel);
                    }
                    scriptModel->mCommand += 2;
                    scriptModel->mSkipWait = FALSE;
                    break;
                // Start an animation.
                case MC_ANIM:
                    if (mode == MM_REG) {
                        val = GetModelScriptReg(scriptModel, val);
                    }
                    StartModelAnim(scriptModel, &slot, val, arg & 0x7f, (arg >> 7) << 5, 0);
                    slot++;
                    scriptModel->mCommand += 2;
                    scriptModel->mSkipWait = FALSE;
                    break;
                // Clear mEventKey, set bit `arg` of mSignals and return 0.
                case MC_SIGNAL:
                    scriptModel->mEventKey = 0;
                    scriptModel->mSignals |= 1 << arg;
                    return FALSE;
                // Advance the animation and return 1: with mSkipWait set, clear it and step past, else set
                // mReachedStep and mUnk_172_7.
                case MC_STEP:
                    if (scriptModel->mSkipWait == TRUE) {
                        scriptModel->mSkipWait = FALSE;
                        scriptModel->mCommand += 1;
                    } else {
                        scriptModel->mReachedStep = TRUE;
                        scriptModel->mUnk_172_7 = TRUE;
                    }
                    StepModelAnims(scriptModel, &slot);
                    return TRUE;
                // Set mHoldAtEnd; with mAnimEnded set, step past and copy the animation state, else go on as MC_WAIT.
                case MC_WAIT_OR_IDLE:
                    scriptModel->mHoldAtEnd = TRUE;
                    if (scriptModel->mAnimEnded) {
                        scriptModel->mCommand += 1;
                        CopyAnimToTrack1AndClearAnimIndex(scriptModel, &slot);
                        break;
                    }
                    // fall through
                // Stop for this frame (advance the animation; the command runs again) while mStopAnim is set, or
                // while the mask bit is set in mSignals and clear in mBlockedSignals and mSkipWait is clear. Else
                // step past.
                case MC_WAIT: {
                    u32 mask;
                    if (mode == MM_VALUE) {
                        mask = 1 << arg;
                    } else {
                        mask = 1 << GetModelScriptReg(scriptModel, arg);
                    }
                    if ((mask != (scriptModel->mSignals & mask & ~scriptModel->mBlockedSignals) ||
                         scriptModel->mSkipWait == TRUE) &&
                        scriptModel->mStopAnim == FALSE) {
                        scriptModel->mSkipWait = FALSE;
                        scriptModel->mCommand += 1;
                        CopyAnimToTrack1AndClearAnimIndex(scriptModel, &slot);
                    } else {
                        StepModelAnims(scriptModel, &slot);
                        cont = FALSE;
                    }
                    break;
                }
                default:
                    OS_Terminate();
                    break;
            }
        } while (cont);
    }
    return TRUE;
}

// Track 1's data pointer is left as it is.
void ClearAnimTracks(void) {
    gGxState.mTrackFillCount = 0;
    gGxState.mTrack1Blend = 0;
    gGxState.mAnimTracks[0].mData = NULL;
}

// Sets the id of animation 0 to 0.
void ClearFirstAnimId(Model *model) {
    model->mFirstAnim.mId = 0;
}

void InitModel(void *obj, int id, int anim, int framesPerAnimFrame, u32 script) {
    InitModelEx(obj, id, anim, framesPerAnimFrame, 0, script);
}

void InitModelEx(Model *model, int id, int anim, int framesPerAnimFrame, int mode, u32 script) {
    MI_CpuFill8(model, 0, sizeof(Model));
    StartModelEx(model, id, anim, framesPerAnimFrame, mode, script);
}

void StartModel(void *obj, int id, int anim, int framesPerAnimFrame, u32 script) {
    StartModelEx(obj, id, anim, framesPerAnimFrame, 0, script);
}

// Starts model `id` on `script` (or, without one, animation `anim`). A different or zero id first clears the whole
// object, unless mode is -1.
void StartModelEx(Model *model, int id, int anim, int framesPerAnimFrame, int mode, u32 script) {
    if (model->mId != id || id == 0) {
        if (mode != -1) {
            memset(model, 0, sizeof(Model));
        }
        model->mId = id;
        model->mIdChanged = TRUE;
    } else {
        model->mIdChanged = FALSE;
    }
    model->mStopAnim = FALSE;
    model->mCommand = (s16 *) script;
    model->mSignals = 0;
    model->mBlockedSignals = 0;
    model->mUnk_148 = 0;
    model->mClearBlend = 0;
    model->mPlacePending = FALSE;
    model->mNodeIndex = 0xff;
    model->mUnk_172_8 = TRUE;
    model->mStepTexAnim = FALSE;
    // Clear the return position, the registers and the flags (everything before the events).
    MIi_CpuClear16(0, model, 0x28);
    if (script != 0) {
        if (ExecModelScript(model) == 0) {
            UpdateModelScript(model);
        }
    } else {
        s32 slot = 0;
        StartModelAnim(model, &slot, anim, framesPerAnimFrame, 0, mode);
    }
    model->mPrevAnim.mId = model->mFirstAnim.mId;
    model->mBlendRemaining = 0;
    ClearAnimTracks();
}

void UpdateAndDrawModel(void *obj, void *params, int flags) {
    Model *model = obj;
    Vec3 pos;
    UpdateModelScript(model);
    if (model->mId != 0 && !(flags & 0x80)) {
        DrawModelFileEx(model->mId, params, model, flags);
        if (model->mNodeIndex != 0xff) {
            GetPoseNodePos(&pos, model->mNodeIndex);
            model->mNodePos.x = pos.x;
            model->mNodePos.y = pos.y;
            model->mNodePos.z = pos.z;
        }
    } else {
        ClearAnimTracks();
    }
}
