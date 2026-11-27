#include <nitro/os.h>
#include <nitro/fs.h>
#include <nitro/mi.h>
#include <nitro/wm.h>
#include <Main/clib.h>
#include <Main/Link/comm_link.h>
#include <Main/Link/arm_system.h>
#include <Main/System/bg_image.h>
#include <Main/System/screen_fade.h>
#include <Main/Save/save_blocks.h>
#include <Main/Graphics/texture_blocks.h>
#include <Main/Sound/tracker_player.h>
#include <Main/Sound/wave_player.h>
#include <Main/System/engine_asm.h>
#include <Main/System/system_init.h>
#include <Main/System/file_loader.h>
#include <Main/Link/wireless_helper.h>
#include <Main/Link/link_indicator.h>
#include <Main/Graphics/gx_pool.h>

CommLinkState gCommLinkState;

// The file link over the wireless helper. It does not run in this build. Its per-frame steps (UpdateCommChild here,
// UpdateCommParent in arm_system.c) are called only while gSystemState.mFlags has 0x200 or 0x400 set, and nothing
// sets either flag. The error state that HaltOnCommError waits for is entered only under 0x200 as well.

// The link keeps COMM_SLOTS received records of COMM_RECORD_SIZE bytes, indexed by slot.
#define COMM_SLOTS 16
#define COMM_RECORD_SIZE 254

// First halfword of a record: the kind of message waiting in it.
#define COMM_REQUEST 0x50
#define COMM_RANGE 0x51
// First byte of a message: the reply tag, and the state byte of a queued transfer that is waiting to be sent.
#define COMM_REPLY 0x52
#define COMM_PENDING 0x53
// Connect attempts UpdateCommChild makes from the idle state before it falls through to the error case.
#define COMM_CONNECT_ATTEMPTS 5
// Bytes of file data in one packet.
#define COMM_CHUNK 0x1f7
// Bit 9 of gLinkBufferFlags: a packet is out.
#define COMM_BUSY 0x200
// Bit 23 of gSystemState.mTraceFlags. Where the code tests it, the test survives but whatever it guarded does not, so
// it is written as a conditional expression whose value is unused.
#define COMM_TRACE 0x800000

// A received record: the kind of message, then the message. A request carries a file number at 4; a range message
// carries its start at 6 and its length at 2, both unaligned.
typedef struct CommRecord {
    u16 mKind;
    u16 mUnk_2;
    u16 mFileIndex;
    u8 mUnk_6[COMM_RECORD_SIZE - 6];
} CommRecord;

#pragma thumb off

// With the link in WH_SYSSTATE_DATASHARING and this frame's exchange gone through, reads each of the 16 slots. A slot
// that holds data has its record stored in gCommRecords and its flags set (gCommRecordReceived, and its bit in
// gSystemState.mLinkSlotMask). Then CountUnchangedSlotMask follows the mask.
void ExchangeCommRecords(void) {
    u16 i;

    if (WhGetSysState() != WH_SYSSTATE_DATASHARING) {
        return;
    }
    if (WhUpdateDataSharing(gCommSendData) == FALSE) {
        return;
    }
    *gCommWork->mUnk_4 = 0;
    gSystemState.mLinkSlotMask = 0;
    for (i = 0; i < COMM_SLOTS; i++) {
        void *src = WhGetSharedData(i);
        if (src != NULL) {
            MI_CpuCopy8(src, gCommRecords + i * COMM_RECORD_SIZE, COMM_RECORD_SIZE);
            gCommRecordReceived[i] = TRUE;
            gSystemState.mLinkSlotMask |= 1 << i;
        } else {
            gCommRecordReceived[i] = FALSE;
        }
    }
    CountUnchangedSlotMask();
}

// Counts (up to 0x800) the calls for which the slot mask has not changed.
void CountUnchangedSlotMask(void) {
    if (gSystemState.mLinkSlotMask != gSystemState.mPrevLinkSlotMask) {
        gSystemState.mPrevLinkSlotMask = gSystemState.mLinkSlotMask;
        gSystemState.mUnchangedLinkSlotMaskCount = 0;
    } else if (gSystemState.mUnchangedLinkSlotMaskCount < 0x800) {
        (gSystemState.mUnchangedLinkSlotMaskCount)++;
    }
}

void ClearCommSendData(void) {
    memset(gCommSendData, 0, 0xfe);
}

// Link error handler: the callback in gSystemState.mCommErrorFunc, run only by HaltOnCommError. With 0 it tears down
// the display, the track and the waves. Otherwise it opens the text screen and prints a message that the wireless
// communication failed, in the owner's language (2 French, 3 German, 4 Italian, 5 Spanish, English otherwise).
void ShowCommError(int showMessage) {
    OSOwnerInfo info;

    if (showMessage == 0) {
        SetFaded(3);
        ReleaseTextureLayers();
        ReleaseGxPool();
        SetLcdSwap(0);
        FreeVramBanks(VRAM_USE_IMAGE_LAYER1);
        FreeVramBanks(VRAM_USE_IMAGE_LAYER2);
        gSystemState.mFlags &= ~0x20000;
        SetFadeClear(2);
        SetLcdSwap(1);
        ReleaseTrack(0);
        StopAllWaves();
        return;
    }
    OS_GetOwnerInfo(&info);
    OpenTextScreen("");
    switch (info.language) {
        case 2:
            PrintTextScreenRow("    ERREUR DE COMMUNICATION", 10);
            PrintTextScreenRow(" VEUILLEZ ETEINDRE LA CONSOLE", 12);
            break;
        case 3:
            PrintTextScreenRow("        FEHLER BEI DER", 10);
            PrintTextScreenRow("       DATENUBERTRAGUNG", 12);
            PrintTextScreenRow(" BITTE SCHALTE DAS SYSTEM AUS", 14);
            break;
        case 4:
            PrintTextScreenRow("   ERRORE NELLA COMUNICAZIONE", 10);
            PrintTextScreenRow("       SPEGNI LA CONSOLE", 12);
            break;
        case 5:
            PrintTextScreenRow("    ERROR EN LA COMUNICACION", 10);
            PrintTextScreenRow("        APAGA LA CONSOLA", 12);
            break;
        default:
            PrintTextScreenRow(" WIRELESS COMMUNICATIONS ERROR", 10);
            PrintTextScreenRow("  PLEASE TURN THE POWER OFF", 12);
            break;
    }
}

// When the error state (-2) is set: runs the handler with 0, then runs it with 1 and the frame update forever.
void HaltOnCommError(void) {
    if (gSystemState.mUnk_2a4[1] != -2) {
        return;
    }
    gSystemState.mCommErrorFunc(0);
    while (1) {
        gSystemState.mCommErrorFunc(1);
        UpdateSystem(0);
    }
}

void UpdateCommChild(void) {
    switch (WhGetSysState()) {
        case WH_SYSSTATE_STOP:
        case WH_SYSSTATE_SCANNING:
        case WH_SYSSTATE_BUSY:
        case WH_SYSSTATE_MEASURECHANNEL:
            break;
        case WH_SYSSTATE_CONNECT_FAIL:
            WhShutDownOrFail();
            break;
        case WH_SYSSTATE_IDLE:
            if (gSystemState.mConnectAttemptCount < COMM_CONNECT_ATTEMPTS) {
                ConnectCommAsChild();
                gSystemState.mConnectAttemptCount++;
                break;
            }
        case WH_SYSSTATE_ERROR:
            UpdateCommChildErrorNop();
            break;
        case WH_SYSSTATE_CONNECTED:
        case WH_SYSSTATE_DATASHARING:
        case WH_SYSSTATE_KEYSHARING:
            gSystemState.mConnectAttemptCount = 0;
            ExchangeCommRecords();
            break;
    }
}

void ConnectCommAsChild(void) {
    WhConnectAsChild(WH_CONNECT_MODE_CHILD_DATASHARING, gCommConnectData);
}

void UpdateCommChildErrorNop(void) {}

void WriteU32AsHalfwords(u32 value, void *dst) {
    ((u16 *) dst)[0] = value;
    ((u16 *) dst)[1] = value >> 16;
}

u32 ReadU32FromHalfwords(void *src) {
    return ((u16 *) src)[0] + (((u16 *) src)[1] << 16);
}

// Stores a 32-bit value as four bytes, low byte first.
void WriteU32Bytes(u32 value, u8 *dst) {
    u32 i;
    for (i = 0; i < 4; i++) {
        dst[i] = value;
        value >>= 8;
    }
}

// Sends file data to the peer. For each queued transfer whose state byte is COMM_PENDING, while no packet is out, it
// reads up to COMM_CHUNK bytes at the transfer's position and sends them behind a COMM_PENDING tag and the position.
// When the send is accepted the position advances; the transfer ends when nothing is left.
// For each received record it answers a request (COMM_REQUEST) with a reply carrying two values of the file table and
// the table's size, and queues a range message (COMM_RANGE) unless it overlaps another queued transfer.
void ServeCommFiles(void) {
    u8 order[4];
    u32 i;
    u32 slot;
    u32 sendSlot;
    u32 receiveSlot;
    u8 *packet;
    CommFileWork *fileWork;
    CommRecord *rec;
    u32 rangeStart;
    u32 rangeLength;
    u32 otherSlot;
    u32 state;
    u32 len;
    u8 *reply;

    (void) gSystemState.mElapsedFrames;
    slot = 0;
    for (i = 0; i < 1; i++) {
        slot++;
        order[i] = slot;
        if (slot >= 1) {
            slot = 0;
        }
    }
    fileWork = &gSystemState.mCommFileWork;
    for (i = 0; i < 1; i++) {
        sendSlot = order[i];
        if (gSystemState.mCommFileWork.mSlotState[sendSlot] == COMM_PENDING && (gLinkBufferFlags & COMM_BUSY) == 0) {
            packet = gCommWork->mPacket;
            len = fileWork->mSlotRangeLength[sendSlot];

            if (len >= COMM_CHUNK) {
                len = COMM_CHUNK;
            }
            packet[0] = COMM_PENDING;
            WriteU32Bytes(fileWork->mSlotRangeStart[sendSlot], packet + 1);
            FS_SeekFile(&gBankFile, fileWork->mSlotRangeStart[sendSlot], 0);
            FS_ReadFile(&gBankFile, packet + 5, len);
            gLinkBufferFlags |= COMM_BUSY;
            packet = gCommWork->mPacket;
            if (WM_SetMPDataToPortEx(PacketSentCallback, 0, packet, len + 5, 3, 10, 0) == 2) {
                fileWork->mSlotRangeStart[sendSlot] += len;
                fileWork->mSlotRangeLength[sendSlot] -= len;
                if (fileWork->mSlotRangeLength[sendSlot] == 0) {
                    gSystemState.mCommFileWork.mSlotState[sendSlot] = 0;
                    (void) ((gSystemState.mTraceFlags & COMM_TRACE) ? 0 : 0);
                }
            }
        }
    }
    for (i = 0; i < 1; i++) {
        receiveSlot = order[i];
        rec = (CommRecord *) (gCommRecords + receiveSlot * COMM_RECORD_SIZE);
        if (gCommRecordReceived[receiveSlot] == FALSE) {
            continue;
        }
        switch (rec->mKind) {
            case COMM_REQUEST: {
                gSystemState.mLinkMessageSize = 0;
                reply = ReserveLinkMessage(0x12);
                rec->mKind = 0;
                reply[0] = COMM_REPLY;
                reply[2] = receiveSlot;
                *(u16 *) (reply + 4) = rec->mFileIndex;
                WriteU32AsHalfwords(((FileEntry *) gSystemState.mFileTable)[rec->mFileIndex].mOffset, reply + 6);
                WriteU32AsHalfwords(((FileEntry *) gSystemState.mFileTable)[rec->mFileIndex].mStoredSize, reply + 10);
                WriteU32AsHalfwords(gSystemState.mFileTableSize, reply + 14);
                (void) ((gSystemState.mTraceFlags & COMM_TRACE) ? 0 : 0);
                break;
            }
            case COMM_RANGE:
                rangeStart = ReadU32FromHalfwords((u8 *) rec + 6);
                rangeLength = ReadU32FromHalfwords((u8 *) rec + 2);
                rec->mKind = 0;
                state = COMM_PENDING;
                for (otherSlot = 1; otherSlot < 2; otherSlot++) {
                    if (receiveSlot == otherSlot) {
                        continue;
                    }
                    if (gSystemState.mCommFileWork.mSlotState[otherSlot] != COMM_PENDING) {
                        continue;
                    }
                    if ((rangeStart <= gSystemState.mCommFileWork.mSlotRangeStart[otherSlot] &&
                         rangeStart + rangeLength > gSystemState.mCommFileWork.mSlotRangeStart[otherSlot]) ||
                        (gSystemState.mCommFileWork.mSlotRangeStart[otherSlot] <= rangeStart &&
                         gSystemState.mCommFileWork.mSlotRangeStart[otherSlot] +
                                 gSystemState.mCommFileWork.mSlotRangeLength[otherSlot] >
                             rangeStart)) {
                        state = 0;
                    }
                }
                if (state != 0) {
                    gSystemState.mCommFileWork.mSlotState[receiveSlot] = state;
                    gSystemState.mCommFileWork.mSlotRangeStart[receiveSlot] = rangeStart;
                    gSystemState.mCommFileWork.mSlotRangeLength[receiveSlot] = rangeLength;
                } else {
                    (void) ((gSystemState.mTraceFlags & COMM_TRACE) ? 0 : 0);
                }
                break;
        }
    }
}

// 1 when the file access goes through the link: bit 9 of the system flags is set, and either data is still to be
// received or the send buffer's high nibble is 5. In this build the flag is never set, so it returns 0.
BOOL IsCommReading(void) {
    if (gSystemState.mFlags & 0x200) {
        if (gSystemState.mCommFileWork.mRemainingSize != 0 || (gCommSendData[0] >> 4) == 5) {
            return TRUE;
        }
    }
    return FALSE;
}

// Sets the comm link state to 6, then reacts to the wireless status when its first halfword is 7, 9 or 26.
void StartCommShutDownStep(void) {
    u8 buf[2000];

    SetCommLinkState(6);
    if (WM_ReadStatus(buf) != 0) {
        return;
    }
    if (*(u16 *) buf == 7 || *(u16 *) buf == 9 || *(u16 *) buf == 26) {
        func_02047d00();
    }
}

void SetCommLinkState(u16 value) {
    gCommLinkState.mStatus = value;
}

int GetCommLinkState(void) {
    return gCommLinkState.mStatus;
}

#pragma thumb on
