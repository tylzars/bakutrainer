#include <Main/clib.h>
#include <nitro/os.h>
#include <Main/System/screen_fade.h>
#include <Main/System/game_math.h>
#include <Main/System/system_init.h>
#include <Main/Graphics/sprite_slots.h>
#include <Main/Scene/slide_transition.h>
#include <Main/Graphics/text_draw.h>
#include <Main/Graphics/model.h>
#include <Main/System/engine_asm.h>
#include <Main/Graphics/texture_blocks.h>
#include <Main/Video/stream_audio.h>
#include <Main/Graphics/sprite_script.h>
#include <Main/Graphics/script_data.h>

SlotCounters gSlotCounters;
AnimSlot gAnimSlots[ANIM_SLOT_COUNT];
ObjSlot gObjSlots[OBJ_SLOT_COUNT];

void ClearObjSlots(void) {
    u32 i;
    gSlotCounters.mLastId = 0;
    for (i = 0; i < OBJ_SLOT_COUNT; i++) {
        gObjSlots[i].mKind = OBJ_KIND_FREE;
    }
}

// Takes the first free slot (NULL when all 16 are in use). A negative drawOrder stops the system once a free slot is
// found.
ObjSlot *AddObjSlot(int kind, int idOffset, int x, int y, int vx, int vy, int drawOrder, int layer) {
    u32 i;
    ObjSlot *slot = gObjSlots;
    for (i = 0; i < OBJ_SLOT_COUNT; i++, slot++) {
        if (slot->mKind == OBJ_KIND_FREE) {
            if (drawOrder < 0) {
                OS_Terminate();
            }
            slot->mKind = kind;
            slot->mSpriteIdOffset = idOffset;
            gSlotCounters.mLastId++;
            slot->mId = gSlotCounters.mLastId;
            slot->mX = x << 8;
            slot->mY = y << 8;
            slot->mVx = vx;
            slot->mVy = vy;
            slot->mDrawOrder = drawOrder;
            slot->mLayer = layer;
            slot->mUsePos = FALSE;
            return slot;
        }
    }
    return NULL;
}

int AddAnimObjSlot(int script, int x, int y, int drawOrder, int layer) {
    return AddAnimObjSlotEx(script, 0, x, y, 0, 0, drawOrder, layer);
}

int AddAnimObjSlotEx(int script, int idOffset, int x, int y, int vx, int vy, int drawOrder, int layer) {
    ObjSlot *slot = AddObjSlot(OBJ_KIND_ANIM, idOffset, x, y, vx, vy, drawOrder, layer);
    if (slot != NULL) {
        slot->mScriptOrSpriteId = script;
        StartSprite(&slot->mSpriteOrFont, gSpriteScripts[script]);
        return slot->mId;
    }
    return 0;
}

int AddSpriteObjSlot(int spriteId, int idOffset, int duration, int x, int y, int vx, int vy, int drawOrder, int layer,
                     int unused) {
    ObjSlot *slot;
    if (duration == 0) {
        OS_Terminate();
    }
    if (duration <= 0 && vy > 0) {
        OS_Terminate();
    }
    slot = AddObjSlot(OBJ_KIND_SPRITE, idOffset, x, y, vx, vy, drawOrder, layer);
    if (slot != NULL) {
        slot->mSpriteIdOrAlign = spriteId;
        slot->mScriptOrSpriteId = spriteId;
        if (duration > 0) {
            slot->mTimer = duration;
        } else {
            slot->mTimer = 0;
            slot->mVyPerFrame = -duration;
        }
        return slot->mId;
    }
    return 0;
}

int AddTextObjSlot(const char *text, int align, const Font *font, int duration, int x, int y, int vx, int vy,
                   int drawOrder, int layer, int unused) {
    ObjSlot *slot;
    if (duration < 0) {
        OS_Terminate();
    }
    slot = AddObjSlot(OBJ_KIND_TEXT, 0, x, y, vx, vy, drawOrder, layer);
    if (slot != NULL) {
        strcpy(slot->mText, text);
        slot->mSpriteIdOrAlign = align;
        slot->mSpriteOrFont = font;
        slot->mTimer = duration;
        return slot->mId;
    }
    return 0;
}

ObjSlot *FindObjSlot(int id) {
    u32 i;
    ObjSlot *slot = gObjSlots;
    for (i = 0; i < OBJ_SLOT_COUNT; i++, slot++) {
        if (slot->mKind != OBJ_KIND_FREE && slot->mId == id) {
            return slot;
        }
    }
    return NULL;
}

void UpdateObjSlots(void) {
    u32 i;
    s32 pixelX, pixelY;
    ObjSlot *objSlot;
    s32 spriteId;
    s32 done;
    for (i = 0, objSlot = gObjSlots; i < OBJ_SLOT_COUNT; objSlot++, i++) {
        s32 rect[4];
        s32 projected[2];
        char buf[0x20];
        if (objSlot->mKind == OBJ_KIND_FREE) {
            continue;
        }
        objSlot->mX += objSlot->mVx;
        objSlot->mY += objSlot->mVy;
        pixelX = objSlot->mX >> 8;
        pixelY = objSlot->mY >> 8;
        if (objSlot->mKind != OBJ_KIND_TEXT_PLUS && objSlot->mKind != OBJ_KIND_TEXT) {
            done = FALSE;
            if (objSlot->mKind == OBJ_KIND_ANIM) {
                spriteId = UpdateSprite(&objSlot->mSpriteOrFont);
                if (objSlot->mSpriteEnded == 1) {
                    done = TRUE;
                }
            } else if (objSlot->mTimer == 0) {
                spriteId = objSlot->mSpriteIdOrAlign;
                GetSpriteRect(spriteId, 0, rect);
                if (pixelX + rect[0] > 0x100 || pixelX + rect[2] < 0 || pixelY + rect[1] > 0xc0 ||
                    pixelY + rect[3] < 0) {
                    done = TRUE;
                } else {
                    objSlot->mVy += objSlot->mVyPerFrame;
                }
            } else {
                objSlot->mTimer--;
                if (objSlot->mTimer != 0) {
                    spriteId = objSlot->mSpriteIdOrAlign;
                } else {
                    done = TRUE;
                }
            }
            if (done == FALSE) {
                if (objSlot->mUsePos != FALSE) {
                    ProjectToScreen(&objSlot->mPos, projected);
                    DrawSprite(spriteId + objSlot->mSpriteIdOffset, projected[0] + pixelX, projected[1] + pixelY,
                               objSlot->mDrawOrder, objSlot->mLayer);
                } else {
                    DrawSprite(spriteId + objSlot->mSpriteIdOffset, pixelX, pixelY, objSlot->mDrawOrder,
                               objSlot->mLayer);
                }
            } else {
                objSlot->mKind = OBJ_KIND_FREE;
            }
        } else {
            objSlot->mTimer--;
            if (objSlot->mTimer != 0) {
                u16 saved;
                s32 align = objSlot->mSpriteIdOrAlign;
                // No slot is created with OBJ_KIND_TEXT_PLUS in this build (AddObjSlot's callers pass OBJ_KIND_ANIM,
                // OBJ_KIND_SPRITE or OBJ_KIND_TEXT), so this branch does not run.
                if (objSlot->mKind == OBJ_KIND_TEXT_PLUS) {
                    char *end;
                    buf[0] = '+';
                    end = FormatDecimal(objSlot->mPlusNumber, &buf[1]);
                    *end = 0;
                } else {
                    strcpy(buf, objSlot->mText);
                }
                saved = gSystemState.mTextDrawOrder;
                gSystemState.mTextDrawOrder = objSlot->mDrawOrder;
                if (objSlot->mUsePos != FALSE) {
                    ProjectToScreen(&objSlot->mPos, projected);
                    DrawText(projected[0] + pixelX, projected[1] + pixelY, objSlot->mSpriteOrFont, buf, align, 0x100,
                             0x18, objSlot->mLayer);
                } else {
                    DrawText(pixelX, pixelY, objSlot->mSpriteOrFont, buf, align, 0x100, 0x18, objSlot->mLayer);
                }
                gSystemState.mTextDrawOrder = saved;
            } else {
                objSlot->mKind = OBJ_KIND_FREE;
            }
        }
    }
}

void ClearAnimSlots(void) {
    u32 i;
    for (i = 0; i < ANIM_SLOT_COUNT; i++) {
        gAnimSlots[i].mKind = ANIM_KIND_FREE;
    }
    ClearAnimSlotCounter();
}

void ClearAnimSlotCounter(void) {
    gSlotCounters.mAnimSlotsStopped = 0;
}

// Draws the animation slots of kind 1 (UpdateAndDrawModel) and 2 (UpdateAndDrawModelAlways) and counts their lifetimes
// down. Nothing in this build sets mKind to 1 or 2 (ClearAnimSlots and this function only write 0), so the loop body
// does not run.
void UpdateAnimSlots(void) {
    u32 i;
    AnimSlot *slot = gAnimSlots;
    for (i = 0; i < ANIM_SLOT_COUNT; i++, slot++) {
        if ((u32) (slot->mKind - 1) <= 1) {
            slot->mFlagBits = (slot->mFlagBits & ~0x1000) | (((u16) gSlotCounters.mAnimSlotsStopped & 1) << 12);
            if (slot->mKind == 1) {
                UpdateAndDrawModel(&slot->mModel, slot->mDraw, 1);
            } else {
                UpdateAndDrawModelAlways(&slot->mModel, slot->mDraw, 1);
            }
            if (gSlotCounters.mAnimSlotsStopped == 0 && !(slot->mAnimFlags & 0x20)) {
                if (slot->mTimer == 0) {
                    if (slot->mAnimId == 0) {
                        slot->mKind = ANIM_KIND_FREE;
                    }
                } else {
                    slot->mTimer--;
                    if (slot->mTimer == 0) {
                        slot->mKind = ANIM_KIND_FREE;
                    }
                }
            }
        }
    }
}

void RunImageSequence(void) {
    RunImage(0x24a, 0x78, 0x78, 0, 3);
    RunImage(0x247, 0x78, 0x78, 0, 3);
    RunImageWithSprite(0x10cc, 0x10cb, 0x10ca, 0x248, 0xda3);
    RunImage(0x249, 0x3c, 0x3c, 0, 3);
}

// The SetupMap arguments for map file `id`: *outMapFile = id, *outMarkerFileBase = id + 1, and 0 in *outModelFileBase,
// *outAnimIdBase and (when given) *outCameraModelFile and *outUnused. An unknown id opens a text screen ("Map
// inconnue") and leaves *outMarkerFileBase, *outModelFileBase and *outAnimIdBase unwritten.
void GetSetupMapArgs(int id, u16 *outMapFile, u16 *outMarkerFileBase, u16 *outCameraModelFile, u16 *outModelFileBase,
                     u16 *outAnimIdBase, u16 *outUnused) {
    u16 zero = 0;
    switch (id) {
        case 0xd10:
            *outMarkerFileBase = 0xd11;
            *outModelFileBase = zero;
            *outAnimIdBase = zero;
            break;
        case 0xd14:
            *outMarkerFileBase = 0xd15;
            *outModelFileBase = zero;
            *outAnimIdBase = zero;
            break;
        case 0xd18:
            *outMarkerFileBase = 0xd19;
            *outModelFileBase = zero;
            *outAnimIdBase = zero;
            break;
        case 0xd1c:
            *outMarkerFileBase = 0xd1d;
            *outModelFileBase = zero;
            *outAnimIdBase = zero;
            break;
        case 0xd20:
            *outMarkerFileBase = 0xd21;
            *outModelFileBase = zero;
            *outAnimIdBase = zero;
            break;
        case 0xd24:
            *outMarkerFileBase = 0xd25;
            *outModelFileBase = zero;
            *outAnimIdBase = zero;
            break;
        case 0xd67:
            *outMarkerFileBase = 0xd68;
            *outModelFileBase = zero;
            *outAnimIdBase = zero;
            break;
        case 0xd6f:
            *outMarkerFileBase = 0xd70;
            *outModelFileBase = zero;
            *outAnimIdBase = zero;
            break;
        case 0xd77:
            *outMarkerFileBase = 0xd78;
            *outModelFileBase = zero;
            *outAnimIdBase = zero;
            break;
        case 0xd7f:
            *outMarkerFileBase = 0xd80;
            *outModelFileBase = zero;
            *outAnimIdBase = zero;
            break;
        case 0xd87:
            *outMarkerFileBase = 0xd88;
            *outModelFileBase = zero;
            *outAnimIdBase = zero;
            break;
        case 0xd8f:
            *outMarkerFileBase = 0xd90;
            zero = 0;
            *outModelFileBase = zero;
            *outAnimIdBase = zero;
            break;
        default:
            OpenTextScreen("Map inconnue\002");
            break;
    }
    *outMapFile = id;
    if (outCameraModelFile) {
        *outCameraModelFile = zero;
    }
    if (outUnused) {
        *outUnused = zero;
    }
}

void RunVideo(const char *path, int layer) {
    StartVideo(path, layer);
    while (UpdateVideo() == 1 && gSystemState.mKeysPressed == 0 && !gSystemState.mTouchPressed) {
        UpdateSystemAndWait();
    }
    StopVideo();
}

// Starts the title screen's slide-in: sets TITLE_SLIDE_STATE_IN and the starting offsets for the current state.
// UpdateTitleSlide moves them to 0, then sets TITLE_SLIDE_STATE_IN_PLACE. With mReturnState >= 0 the offsets stay 0.
void StartTitleSlideIn(void) {
    int i;
    gTitleScreen.mSlideState = TITLE_SLIDE_STATE_IN;
    for (i = 0; i < 8; i++) {
        gTitleScreen.mSlideOffsets[i] = 0;
    }
    if (gTitleScreen.mReturnState < 0) {
        s32 negatedDirection;
        switch (gTitleScreen.mState) {
            case 1:
                negatedDirection = -gTitleScreen.mSlideDirection;
                gTitleScreen.mSlideOffsets[0] = negatedDirection << 16;
                gTitleScreen.mSlideOffsets[1] = (negatedDirection * 0x180) << 8;
                gTitleScreen.mSlideOffsets[2] = negatedDirection << 17;
                break;
            case 2:
            case 5:
                negatedDirection = -gTitleScreen.mSlideDirection;
                gTitleScreen.mSlideOffsets[0] = negatedDirection << 16;
                gTitleScreen.mSlideOffsets[1] = (negatedDirection * 0x180) << 8;
                gTitleScreen.mSlideOffsets[2] = negatedDirection << 17;
                gTitleScreen.mSlideOffsets[3] = -0x4000;
                gTitleScreen.mSlideOffsets[4] = 0xa000;
                break;
            case 4:
                gTitleScreen.mSlideOffsets[0] = -0x4000;
                gTitleScreen.mSlideOffsets[1] = 0xa000;
                gTitleScreen.mSlideOffsets[2] = 0x10000;
                break;
            case 3:
                gTitleScreen.mSlideOffsets[0] = -gTitleScreen.mSlideDirection << 16;
                gTitleScreen.mSlideOffsets[4] = 0x8000;
                break;
            case 6:
                negatedDirection = -gTitleScreen.mSlideDirection;
                gTitleScreen.mSlideOffsets[0] = negatedDirection << 16;
                gTitleScreen.mSlideOffsets[1] = (negatedDirection * 0x180) << 8;
                gTitleScreen.mSlideOffsets[3] = -0x4000;
                gTitleScreen.mSlideOffsets[4] = 0xa000;
                break;
        }
    }
}
