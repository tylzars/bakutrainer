#include <nitro/os.h>
#include <nitro/mi.h>
#include <nitro/wm.h>
#include <nitro/fx.h>
#include <Main/clib.h>
#include <Main/Graphics/texture_blocks.h>
#include <Main/System/screen_fade.h>
#include <Main/Link/comm_link.h>
#include <Main/Link/arm_system.h>
#include <Main/Graphics/text_draw.h>
#include <Main/System/system_init.h>
#include <Main/Link/link_indicator.h>

// Only GetIndicatorLayer does any work in this build. The link conditions the rest needs (gSystemState.mFlags 0x200 or
// 0x400, mLinkActive, mCommActive, a link state above 1) never hold, so UpdateIndicator returns at once and the other
// functions are never called.

// Most bytes the outgoing message holds; ReserveLinkMessage refuses a record that would pass it.
#define LINK_MESSAGE_SIZE 0x54
void LinkCallbackErrorNop(u16 code) {}

// Link indicator and shutdown. The work area of the code below: the bit set of finished steps and the buffers of the
// link status exchange.
// Matching: its zero initialiser makes it take part in the compiler's size ordering of this file's data where it is
// defined, which puts the local initialisers of the functions below in the game's order.
LinkBuffers gLinkBuffers __attribute__((aligned(32))) = {0};

// No relocation and no word of the ROM points into it; the link keeps it (force_active.txt).
u8 data_020c9e20[0x40];

WMDataSharing gLinkDataSharing;

// Plane bits of the display control registers (the four backgrounds, then the objects).
#define DISPCNT_BGS 0xf00
#define DISPCNT_OBJ 0x1000

// Steps whose end the link waits for in WaitForLinkStep (bits of LinkBuffers.mFlags). LINK_STEP_FIRST_SHUT_DOWN and
// LINK_STEP_SECOND_SHUT_DOWN are set by the callbacks of ShutDownLink's first and second step, which both run
// whatever the link's role. Nothing sets LINK_STEP_STATUS.
#define LINK_STEP_STATUS 0x10
#define LINK_STEP_FIRST_SHUT_DOWN 0x20
#define LINK_STEP_SECOND_SHUT_DOWN 0x40
#define LINK_PACKET_OUT 0x200

// One entry of object attribute memory (attributes 0-2, then one of the four affine parameters of the entry's group).
typedef struct {
    vu16 mAttr0;
    vu16 mAttr1;
    vu16 mAttr2;
    vu16 mAffineParam;
} OamEntry;

// Sets up one object of layer `layer`. Calls DrawSprite for the picture `id`, then writes object attribute entry
// `index`: attr0, attribute 1 from `attr1`, and attribute 2 from a tile offset and the palette. When `rotate` is set
// it also writes the rotation entry of the layer's group, from the sine/cosine table at the frame counter's phase.
void WriteIndicatorOam(int id, u32 shift, u32 index, u32 attr1, u32 attr0, int rotate, int layer) {
    OamEntry *oam = layer == 1 ? (OamEntry *) 0x07000000 : (OamEntry *) 0x07000400;
    s16 tile;

    DrawSprite(id + 0x200000, 0x80, 0x60, 0, layer);
    tile = GetSpriteTile();
    if (tile < 0) {
        return;
    }
    tile += (shift * 4 >> GetUnitShift(layer));
    if (rotate == FALSE) {
        oam[index].mAttr0 = attr0;
        oam[index].mAttr1 = attr1 + 0x4000;
    } else {
        int angle = (gSystemState.mElapsedFrames & 0xff) << 8;
        u32 group = GetMatCount(layer);
        int tableIndex = (angle >> 4) * 2;

        (oam + group * 4)[0].mAffineParam = FX_SinCosTable_[tableIndex + 1] >> 4;
        (oam + group * 4)[3].mAffineParam = (oam + group * 4)[0].mAffineParam;
        (oam + group * 4)[1].mAffineParam = FX_SinCosTable_[tableIndex] >> 4;
        (oam + group * 4)[2].mAffineParam = -(oam + group * 4)[1].mAffineParam;
        oam[index].mAttr0 = 0x300 | attr0;
        oam[index].mAttr1 = attr1 + 0x8000 + group * 512;
    }
    oam[index].mAttr2 = tile + (GetSpritePalette() << 12);
}

// Holds a countdown at 20 while IsCommReading reports 1, and counts it down otherwise. When the screens are flagged,
// saves the plane bits of each engine's display control (hiding all but the objects on the engine that is not the
// indicator's), or puts them back. Then draws the two objects.
void UpdateCommIndicator(u32 attr1, u32 attr0, int screen) {
    int layer;
    int other;
    int i;
    u32 mask;

    if (IsCommReading() == TRUE) {
        gSystemState.mCommFileWork.mIndicatorTimer[0]++;
        if (gSystemState.mCommFileWork.mIndicatorTimer[0] != 0) {
            gSystemState.mCommFileWork.mIndicatorTimer[0] = 20;
        }
    } else if (gSystemState.mCommFileWork.mIndicatorTimer[0] != 0) {
        gSystemState.mCommFileWork.mIndicatorTimer[0]--;
    }
    if (!(gSystemState.mFlags & 3)) {
        return;
    }
    {
        u16 *reg;
        u16 *regs[2] = {(u16 *) 0x04000000, (u16 *) 0x04001000};

        if (screen == 1) {
            layer = 1;
            if (!(gSystemState.mFlags & 1)) {
                layer = 2;
            }
        } else {
            layer = 2;
            if (!(gSystemState.mFlags & 2)) {
                layer = 1;
            }
        }
        other = layer == 1 ? 0 : 1;
        for (i = 0; i < 2; i++) {
            if (gSystemState.mSavedPlaneBits[2] == 1) {
                mask = DISPCNT_BGS;
                if (i == other) {
                    SetFadeClear(1 << i);
                } else {
                    mask |= DISPCNT_OBJ;
                }
                reg = regs[i];
                gSystemState.mSavedPlaneBits[i] |= (*reg >> 8) & 0x1f;
                *reg &= ~mask;
            } else if (gSystemState.mSavedPlaneBits[i] != 0) {
                *regs[i] |= gSystemState.mSavedPlaneBits[i] << 8;
                gSystemState.mSavedPlaneBits[i] = 0;
            }
        }
        if ((gSystemState.mFlags & 0xc0000) && gSystemState.mCommFileWork.mIndicatorTimer[0] != 0) {
            WriteIndicatorOam(gSystemState.mIndicatorSpriteBase + 9, 0, 0x7e, 0x61, 0x41, TRUE, layer);
        }
        WriteIndicatorOam(gSystemState.mIndicatorSpriteBase + 10, 3 - WM_GetLinkLevel(), 0x7f, attr1, attr0, FALSE,
                          layer);
    }
}

// The screen (layer 1 or 2) that carries the indicator, by bit 2 of its place and the screen flags.
u32 GetIndicatorLayer(void) {
    if (gSystemState.mIndicatorPlaceAndLinkState[0] & 4) {
        return (gSystemState.mFlags & 2) ? 2 : 1;
    }
    return (gSystemState.mFlags & 1) ? 1 : 2;
}

// While the link is flagged, draws an object (through UpdateCommIndicator when the 0x200 flag is set) and calls the
// hook. Otherwise copies a 16 by 8 halfword picture, chosen by the link level, into the background memory.
void UpdateIndicator(void) {
    u32 indicatorX;
    u32 indicatorY;
    u32 layer;
    u32 level;
    u16 *src;
    u16 *dst;
    int col;
    int row;

    if (!gSystemState.mLinkActive && !gSystemState.mCommActive) {
        return;
    }
    if (WMi_CheckInitialized() != 0) {
        return;
    }
    {
        u8 positions[8] = {0, 0, 0xf0, 0, 0xf0, 0xb0, 0, 0xb0};

        indicatorX = positions[(gSystemState.mIndicatorPlaceAndLinkState[0] & 3) * 2];
        indicatorY = positions[(gSystemState.mIndicatorPlaceAndLinkState[0] & 3) * 2 + 1];
    }
    layer = GetIndicatorLayer();
    level = 3 - WM_GetLinkLevel();
    if (gSystemState.mFlags & 3) {
        if (gSystemState.mFlags & 0x200) {
            UpdateCommIndicator(indicatorX, indicatorY, layer);
        } else {
            DrawSprite(gSystemState.mIndicatorSpriteBase + level, indicatorX, indicatorY, 0, layer);
        }
        if (gSystemState.mIndicatorFunc != NULL) {
            gSystemState.mIndicatorFunc();
        }
        Free(&gSystemState.mIndicatorPicture);
    } else {
        src = gSystemState.mIndicatorPicture;
        if (src == NULL) {
            return;
        }
        dst = (u16 *) 0x06000000;
        src = (u16 *) ((u8 *) src + ((level << 8) & ~1));
        for (row = 0; row < 16; row++) {
            for (col = 0; col < 8; col++) {
                *dst++ = *src++;
            }
            dst += 0x78;
        }
    }
}

// Restarts the countdown. When the status call succeeds with state 3, waits for the status step; its bit is never
// set, so the wait runs to its 0x78-frame timeout.
// Matching: the spinner characters are unused. They only reproduce the 4-byte rodata object that sits before the
// other rodata of the file.
void WaitForLinkStatus(void) {
    char spin[4] = {'-', '\\', '|', '/'};
    u16 buf[1000];

    gSystemState.mLinkWaitTimer = 60;
    if (WM_ReadStatus(buf) == 0 && buf[0] == 3) {
        WaitForLinkStep(LINK_STEP_STATUS, 0x78);
    }
}

// Shuts the link down: prints, waits for the two end steps when the link is up, then clears the indicator state and
// releases its buffers.
// Matching: the link level is compared with 1 once, before the flags, and the result dropped. The compiler does not
// optimise a function that uses the 32-byte aligned gLinkBuffers, so the test stays.
void ShutDownLink(void) {
    gSystemState.mLinkWaitTimer = 60;
    ShutDownLinkFormatNop("WIR Shut Down\n");
    (void) ((gSystemState.mIndicatorPlaceAndLinkState[1] >= 1) ? 0 : 0);
    if ((gSystemState.mFlags & 0x600) || gSystemState.mIndicatorPlaceAndLinkState[1] >= 1) {
        if (WM_Reset(FirstShutDownStepCallback) == 2) {
            WaitForLinkStep(LINK_STEP_FIRST_SHUT_DOWN, 0x2d0);
        }
        if (WM_End(SecondShutDownStepCallback) == 2) {
            WaitForLinkStep(LINK_STEP_SECOND_SHUT_DOWN, 0x3c);
        }
    }
    gSystemState.mIndicatorPlaceAndLinkState[1] = -1;
    gSystemState.mLinkActive = FALSE;
    gSystemState.mCommActive = FALSE;
    gSystemState.mCommFileWork.mRemainingSize = 0;
    Free(&gLinkBuffers.mUnusedBuffer);
    Free(&gLinkBuffers.mSecondUnusedBuffer);
    Free(&gLinkBuffers.mRecvBuffer);
    Free(&gLinkBuffers.mRecvCopy);
    Free(&gLinkBuffers.mSendBuffer);
    Free(&gLinkBuffers.mOutMessage);
    gLinkBuffers.mFlags = 0;
    gSystemState.mFlags &= ~0x400;
}

// Waits until a step in `mask` has finished (a bit set by the callbacks below), calling the system frame function
// whenever the frame counter changes. Gives up and returns FALSE after `timeout` frames. Clears the bits on success.
BOOL WaitForLinkStep(u32 mask, u32 timeout) {
    u32 start = gSystemState.mElapsedFrames;
    u32 last = gSystemState.mElapsedFrames;

    if (!(gLinkBuffers.mFlags & mask)) {
        do {
            if (gSystemState.mElapsedFrames != last) {
                UpdateSystem(3);
                last = gSystemState.mElapsedFrames;
            }
            if (gSystemState.mElapsedFrames - start > timeout) {
                return FALSE;
            }
        } while (!(gLinkBuffers.mFlags & mask));
    }
    gLinkBuffers.mFlags &= ~mask;
    return TRUE;
}

// Reserves `size` bytes of the outgoing message buffer and returns its start (byte 1 holds the size), or NULL when the
// link is not up or the buffer (0x54 bytes) is full.
u8 *ReserveLinkMessage(u32 size) {
    u32 pos;
    u8 *message;

    if (gSystemState.mIndicatorPlaceAndLinkState[1] > 1) {
        pos = gSystemState.mLinkMessageSize;
        if (pos + size <= LINK_MESSAGE_SIZE) {
            if (gSystemState.mFlags & 0x600) {
                message = gCommSendData;
            } else {
                message = gLinkBuffers.mOutMessage;
            }
            message += pos;
            message[1] = size;
            gSystemState.mLinkMessageSize += size;
            return message;
        }
    }
    return NULL;
}

// Ends the outgoing message with a terminator record and, unless the 0x600 flags are set, copies the buffer on.
void EndLinkMessage(void) {
    u8 *terminator;

    if (gSystemState.mIndicatorPlaceAndLinkState[1] > 1) {
        terminator = ReserveLinkMessage(2);
        if (terminator != NULL) {
            terminator[0] = 0xff;
            terminator[1] = 0;
        }
        gSystemState.mLinkMessageSize = 0;
        if (!(gSystemState.mFlags & 0x600)) {
            MIi_CpuCopyFast(gLinkBuffers.mOutMessage, gLinkBuffers.mSendBuffer, 0x200);
        }
    }
}

// Callback of a packet send (WM_SetMPDataToPortEx): on success clears the packet-out bit, otherwise passes the code on.
void PacketSentCallback(WirelessMsg *msg) {
    if (msg->mError != 0) {
        LinkCallbackErrorNop(msg->mUnk_00);
    } else {
        gLinkBuffers.mFlags &= ~LINK_PACKET_OUT;
    }
}

void FirstShutDownStepCallback(WirelessMsg *msg) {
    if (msg->mError != 0) {
        LinkCallbackErrorNop(msg->mUnk_00);
    } else {
        gLinkBuffers.mFlags |= LINK_STEP_FIRST_SHUT_DOWN;
    }
}

void SecondShutDownStepCallback(WirelessMsg *msg) {
    if (msg->mError != 0) {
        LinkCallbackErrorNop(msg->mUnk_00);
    } else {
        gLinkBuffers.mFlags |= LINK_STEP_SECOND_SHUT_DOWN;
    }
}
