#include <nitro/os.h>
#include <nitro/mi.h>
#include <nitro/pxi.h>
#include <nitro/math.h>
#include <nitro/wm.h>

WMState data_020cd100;
OSMessageQueue bufMsgQ;

// No code in the ROM uses it; the link keeps it (force_active.txt).
u8 data_020cd128[0xa78];

// Stores callback as the handler of the command id.
void WMi_SetCallbackTable(u32 id, WMCallback callback) {
    data_020cd100.work->cbTable[id] = callback;
}

void *WmGetCommandBuffer4Arm7(void) {
    u16 *msg;
    if (!OS_ReceiveMessage(&bufMsgQ, (void **) &msg, 0)) {
        return NULL;
    }
    DC_InvalidateRange(msg, 2);
    if (*msg & 0x8000) {
        return msg;
    }
    OS_JamMessage(&bufMsgQ, msg, 1);
    return NULL;
}

// Sends command id with paramNum words to the other processor through a free message of the ring; with no words the
// request area is copied into the message. Returns 8 when no message is free or the send fails, otherwise 2.
int WMi_SendCommand(u32 id, u16 paramNum, ...) {
    char *ap;
    int i;
    int r;
    u32 *msg = (u32 *) WmGetCommandBuffer4Arm7();
    if (msg == NULL) {
        return 8;
    }
    *(u16 *) msg = id;
    ap = (char *) (((u32) &paramNum & ~3) + 4);
    for (i = 0; i < paramNum; i++) {
        msg[1 + i] = *(u32 *) ((ap += 4) - 4);
    }
    DC_StoreRange(msg, 0x100);
    r = PXI_SendWordByFifo(0xa, (u32) msg, 0);
    OS_SendMessage(&bufMsgQ, msg, 1);
    return r < 0 ? 8 : 2;
}

int WMi_SendCommandDirect(void *src, u32 len) {
    int r;
    void *msg = WmGetCommandBuffer4Arm7();
    if (msg == NULL) {
        return 8;
    }
    MI_CpuCopy8(src, msg, len);
    DC_StoreRange(msg, len);
    r = PXI_SendWordByFifo(0xa, (u32) msg, 0);
    OS_SendMessage(&bufMsgQ, msg, 1);
    return r < 0 ? 8 : 2;
}

// Returns the system buffer.
WMArm9Buf *WMi_GetSystemWork(void) {
    return data_020cd100.work;
}

// Returns 0 once the library is set up, otherwise 3.
int WMi_CheckInitialized(void) {
    if (data_020cd100.init != 0) {
        return 0;
    }
    return 3;
}

// Returns 3 when the library is not set up or the state is 0 or 1, otherwise 0.
int WMi_CheckIdle(void) {
    int result = WMi_CheckInitialized();
    if (result != 0) {
        return result;
    }
    DC_InvalidateRange(data_020cd100.work->st, 2);
    if (*(u16 *) data_020cd100.work->st <= 1) {
        return 3;
    }
    return 0;
}

// Returns 0 when WMStatus.mState equals one of the paramNum state numbers that follow, otherwise 3.
int WMi_CheckStateEx(int paramNum, ...) {
    int result = WMi_CheckInitialized();
    char *args;
    u32 st;
    if (result != 0) {
        return result;
    }
    DC_InvalidateRange(data_020cd100.work->st, 2);
    st = *(u16 *) data_020cd100.work->st;
    args = (char *) (((u32) &paramNum & ~3) + 4);
    result = 3;
    if (paramNum == 0) {
        return 3;
    }
    do {
        if (*(u32 *) ((args += 4) - 4) == st) {
            result = 0;
        }
    } while (--paramNum != 0);
    return result;
}
