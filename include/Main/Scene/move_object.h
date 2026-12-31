#pragma once

#include "types.h"
#include <Main/Minigame/falling_blocks.h>

#ifdef __cplusplus
extern "C" {
#endif

#define TRAIL_LEN 10

// Animation state of a model (two copies at 0x14c and 0x152).
typedef struct ModelAnim {
    u16 mId;
    // Counted up by each step of animation 0 (FillAnimTrack), which can run twice in one frame; the frame shown is
    // mPlayFrames / mFramesPerAnimFrame.
    u16 mPlayFrames;
    u8 mFramesPerAnimFrame;
    u8 mFlags;
} ModelAnim;

// An event set by MC_EVENT. Of the events whose bits are set in both mEventMask and mSignals, UpdateModelScript starts
// the one whose mKey differs from mEventKey and has the highest high byte not below mEventKey's. On a tie it takes the
// later entry.
typedef struct ModelEvent {
    s16 *mCommand;
    u16 mKey;
    u8 mUnk_06[2];
} ModelEvent;

// Model.mFlagBits: animation 0 has ended (Model.mAnimEnded).
#define MODEL_FLAG_ANIM_ENDED 0x400
// Model.mFlagBits: no part of the model is drawn (Model.mHideParts).
#define MODEL_FLAG_HIDE_PARTS 0x10
// Model.mFlagBits: the track 1 blend is cleared for the draw (Model.mClearBlend).
#define MODEL_FLAG_CLEAR_BLEND 0x20
// A model object: 0x178 bytes.
typedef struct Model {
    // Read only by MC_CALL, which no model script uses in this build.
    s16 *mReturnCommand;
    union {
        s16 mRegs[16];
        struct {
            u16 mCameraAnimId;
            u8 mUnk_006[6];
            s16 mCompareStep;
            u8 mUnk_00e[2];
            s16 mSecondModelId;
            u8 mUnk_012[0x22 - 0x12];
            s16 mViewModelVariant;
        };
    };
    u8 mFlags;
    u8 mUnk_025[3];
    // Entry 32 is the one an event index of -1 selects.
    ModelEvent mEvents[33];
    u32 mEventMask;
    // Bits the script sees for one update. UpdateModelScript starts an event whose bit is set, then clears them all;
    // MC_WAIT stops while its bit is set. Only game code sets them in this build (no script uses MC_SIGNAL or writes
    // register 0x19).
    u32 mSignals;
    // Bits of mSignals that UpdateModelScript and MC_WAIT ignore. Only register 0x1a sets it, and no script writes
    // that register, so it is always 0 in this build.
    u32 mBlockedSignals;
    // The command ExecModelScript runs next; NULL for a model without a script, which only steps its animation.
    s16 *mCommand;
    // When a script sets mEventKey (register 0x1e), the old key is copied here unless the new key equals this one.
    // Nothing reads it in this build.
    u16 mPrevEventKey;
    // Key of the part of the script that runs, set by the scripts through register 0x1e. An event whose mKey equals it
    // is not started.
    u16 mEventKey;
    // The operands of MC_TRACK; mPrevTrackArg is mTrackArg from before the event key was last set. Apart from that
    // copy, nothing reads them in this build.
    s16 mTrackFirstWord;
    s16 mTrackSecondWord;
    u8 mTrackArg;
    u8 mPrevTrackArg;
    u8 mUnk_14a[2];
    union {
        struct {
            // The current animation (mAnim[0]).
            ModelAnim mFirstAnim;
            // The animation that ran before the last start (mAnim[1]); the animation id kept for the blend.
            ModelAnim mPrevAnim;
        };
        ModelAnim mAnim[2];
    };
    // Position of node mNodeIndex, stored by UpdateAndDrawModel after the draw while mNodeIndex is not 0xff. Nothing
    // that reads it runs in this build: the model code reads it only after MC_SET_3C or MC_SET_3E, and the camera
    // only in look-at mode 6, which is never set.
    Vec3 mNodePos;
    // Added to the draw position by DrawModelFileEx once StartModelAnim has set it, which it does only after
    // MC_SET_3E. So it is never set in this build.
    Vec3 mPosPerFrame;
    u16 mId;
    union {
        // The bits below as one halfword (the MODEL_FLAG_ masks).
        u16 mFlagBits;
        struct {
            // MC_SET_3C / MC_SET_3E set it; the next draw moves the model to the map entry or node position, then
            // clears it.
            u16 mPlacePending : 1;
            // MC_SET_3E sets it; StartModelAnim then works out mPosPerFrame toward the map entry and clears it.
            u16 mMovePending : 1;
            // mPosPerFrame is added to the draw position while set.
            u16 mUsePosPerFrame : 1;
            // The draw stores pose node 0's position in mNodePos while set. Nothing sets it.
            u16 mStoreNodePos : 1;
            // No part is drawn while set (script register 0x18 bit 4).
            u16 mHideParts : 1;
            // The draw clears the track 1 blend while set (script register 0x18 bit 0).
            u16 mClearBlend : 1;
            // Set by StartModelEx when the id differs or is 0, and by register 0x1d when it changes the id; the draw
            // clears the track 1 blend while set.
            u16 mIdChanged : 1;
            // While set, the track 1 blend leaves node positions out. Set by MC_STEP, a map record's step, the placing
            // draw, register 0x18 bit 1 and the battle screen (as 0x80); cleared once the blend is over.
            u16 mSkipPosBlend : 1;
            // StartModelEx sets it and nothing clears it; the draw then skips childless pose nodes without a matrix
            // slot.
            u16 mSkipUnstoredLeaves : 1;
            // Set by MC_STEP, cleared at the start of each script run.
            u16 mReachedStep : 1;
            // Set when animation 0 reaches its end (the battle screen also sets it through mFlagBits, as 0x400). It
            // stays set, even while the animation loops, until the next StartModelAnim or a clear of the whole model.
            u16 mAnimEnded : 1;
            // Set by MC_MODEL: the frame count keeps advancing for the texture animation while the animation id is 0.
            u16 mStepTexAnim : 1;
            // Stops the frame count, the texture animation and MC_WAIT's step past. Nothing sets it.
            u16 mStopAnim : 1;
            // At the end of animation 0, hold instead of wrapping to the start. The count stops at the full length
            // less 2: the last frame when mFramesPerAnimFrame is 2 or more, the one before it when it is 1.
            // A scripted run of ExecModelScript clears it first and MC_WAIT_OR_IDLE sets it, so a scripted model holds
            // only while its script sits on MC_WAIT_OR_IDLE. SetupSharedModel sets it for loop 0.
            u16 mHoldAtEnd : 1;
            // Makes MC_STEP and MC_WAIT step past; they clear it. Nothing sets it.
            u16 mSkipWait : 1;
            u16 mUnk_172_15 : 1;
        };
    };
    // Frames left to blend animation 1 with animation 0, set by StartModelAnim when it replaces a running animation.
    u8 mBlendRemaining;
    // Pose node whose position UpdateAndDrawModel stores in mNodePos; 0xff (set by StartModelEx) for none.
    u8 mNodeIndex;
    u8 mUnk_176[2];
} Model;

// A sprite and/or model that moves toward a target and leaves a trail of earlier positions.
typedef struct MoveObj {
    Sprite mSprite;
    Model mModel;
    u8 mFlags;
    u8 mUnk_27d[3];
    s32 mPresent;
    s32 mRepeat;
    s32 mX;
    s32 mY;
    s32 mLayer;
    u32 mDrawOrder;
    s32 mScale;
    s32 mSpeed;
    s32 mTargetX;
    s32 mTargetY;
    s32 mStartX;
    s32 mStartY;
    s32 mProgress;
    s32 mStayAtTarget;
    s32 mArrived;
    Vec2i mTrail[TRAIL_LEN];
    u16 mTrailStart;
    u16 mTrailEnd;
    void *mStageRec;
} MoveObj;

void SetupMoveObj(MoveObj *moveObj, int sprite, int model, const Vec2i *pos, int drawOrder, int layer, int repeat);
void StartMoveObj(MoveObj *moveObj, int speed, const Vec2i *target, int limit);
void SetMoveObjTrail(MoveObj *moveObj, u16 trailStart, u16 trailEnd);
void StopMoveObj(MoveObj *moveObj);
BOOL UpdateMoveObj(MoveObj *moveObj, const Vec2i *pos);
void GetMoveObjDrawPos(MoveObj *moveObj, int *outX, int *outY, int *layer);
void DrawMoveObj(MoveObj *moveObj);
void ResetAndSetupGraphics(int lcdSwap, int layer1Image, int layer2Image, int texVramSizeKb, int plttVramSizeKb,
                           int layer1Mode, int layer2Mode);

#ifdef __cplusplus
}
#endif
