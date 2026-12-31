#pragma once

#include "types.h"
#include <Main/Graphics/text_draw.h>
#include <Main/Scene/move_object.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OBJ_SLOT_COUNT 16
#define ANIM_SLOT_COUNT 8

// Kinds of an ObjSlot (0 = free).
#define OBJ_KIND_FREE 0
#define OBJ_KIND_TEXT_PLUS 1
#define OBJ_KIND_SPRITE 2
#define OBJ_KIND_ANIM 3
#define OBJ_KIND_TEXT 4

// A short-lived object moving across the screen: a sprite, an animation or a text.
typedef struct ObjSlot {
    s32 mKind;
    s32 mId;
    // Nothing reads it in this build.
    s32 mScriptOrSpriteId;
    s32 mSpriteIdOffset;
    char mText[0x20];
    const void *mSpriteOrFont;
    u8 mUnk_34[0xc];
    s32 mPlusNumber;
    // The sprite id (OBJ_KIND_SPRITE) or DrawText's align (OBJ_KIND_TEXT).
    s32 mSpriteIdOrAlign;
    u8 mUnk_48[0x10a - 0x48];
    // Frames left for a text or a timed sprite; the slot is freed when it counts down to 0. A text added with 0 wraps
    // to 0xffff on its first update. A sprite added with a negative duration gets 0 here instead and falls (mVy grows
    // by mVyPerFrame) until it leaves the 0x100 x 0xc0 screen area. For OBJ_KIND_ANIM this halfword lies inside the
    // sprite script state in mSpriteOrFont and is not a timer.
    u16 mTimer;
    u8 mUnk_10c[2];
    u8 mSpriteEnded;
    u8 mUnk_10f[0x134 - 0x10f];
    // While mUsePos is set, the slot is drawn at mPos projected to the screen (ProjectToScreen) plus (mX, mY) >> 8.
    Vec3 mPos;
    u8 mUsePos;
    u8 mUnk_141[3];
    // The position in 1/256 pixels, moved by mVx and mVy each update. Drawn at (mX, mY) >> 8, or that far from the
    // projected mPos while mUsePos is set.
    s32 mX;
    s32 mY;
    s32 mVx;
    s32 mVy;
    s32 mVyPerFrame;
    // DrawSprite's drawOrder; a text slot's glyphs get it through gSystemState.mTextDrawOrder. The low byte is the sort
    // key and drawOrder >> 8 would be the priority, but every caller passes a value below 0x100.
    s32 mDrawOrder;
    s32 mLayer;
} ObjSlot;
// Kinds of an AnimSlot (0 = free); kinds 1 and 2 draw the slot's model with UpdateAndDrawModel and
// UpdateAndDrawModelAlways.
#define ANIM_KIND_FREE 0

// A running animation object.
typedef struct AnimSlot {
    s32 mKind;
    u8 mUnk_04[8];
    // The slot's Model starts at mModel: mAnimId, mAnimFlags and mFlagBits are its mFirstAnim.mId, mFirstAnim.mFlags
    // and mFlagBits.
    u8 mModel[0x158 - 0xc];
    u16 mAnimId;
    u8 mUnk_15a[2];
    u8 mUnk_15c;
    u8 mAnimFlags;
    u8 mUnk_15e[0x17e - 0x15e];
    u16 mFlagBits;
    u8 mUnk_180[0x188 - 0x180];
    s32 mTimer;
    u8 mDraw[0x1d0 - 0x18c];
} AnimSlot;

typedef struct SlotCounters {
    s32 mLastId;
    s32 mAnimSlotsStopped;
    s32 mUnk_08;
} SlotCounters;

extern SlotCounters gSlotCounters;
extern AnimSlot gAnimSlots[ANIM_SLOT_COUNT];
extern ObjSlot gObjSlots[OBJ_SLOT_COUNT];

void ClearObjSlots(void);
ObjSlot *AddObjSlot(int kind, int idOffset, int x, int y, int vx, int vy, int drawOrder, int layer);
int AddAnimObjSlot(int script, int x, int y, int drawOrder, int layer);
int AddAnimObjSlotEx(int script, int idOffset, int x, int y, int vx, int vy, int drawOrder, int layer);
int AddSpriteObjSlot(int spriteId, int idOffset, int duration, int x, int y, int vx, int vy, int drawOrder, int layer,
                     int unused);
int AddTextObjSlot(const char *text, int align, const Font *font, int duration, int x, int y, int vx, int vy,
                   int drawOrder, int layer, int unused);
ObjSlot *FindObjSlot(int id);
void UpdateObjSlots(void);
void ClearAnimSlots(void);
void ClearAnimSlotCounter(void);
void UpdateAnimSlots(void);
void RunImageSequence(void);
void GetSetupMapArgs(int id, u16 *outMapFile, u16 *outMarkerFileBase, u16 *outCameraModelFile, u16 *outModelFileBase,
                     u16 *outAnimIdBase, u16 *outUnused);
void RunVideo(const char *path, int layer);
void StartTitleSlideIn(void);

#ifdef __cplusplus
}
#endif
