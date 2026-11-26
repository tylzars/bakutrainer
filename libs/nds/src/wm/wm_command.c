#include <nitro/os.h>
#include <nitro/mi.h>
#include <nitro/pxi.h>
#include <nitro/math.h>
#include <nitro/wm.h>

WMState data_020cd100;
OSMessageQueue data_020cd108;

// No code in the ROM uses it; the link keeps it (force_active.txt).
u8 data_020cd128[0xa78];

void WMi_SetCallbackTable(u32 idx, WMCallback callback) {
    data_020cd100.work->cbTable[idx] = callback;
}

void *WmGetCommandBuffer4Arm7(void) {
    u16 *msg;
    if (!OS_ReceiveMessage(&data_020cd108, (void **) &msg, 0)) {
        return NULL;
    }
    DC_InvalidateRange(msg, 2);
    if (*msg & 0x8000) {
        return msg;
    }
    OS_JamMessage(&data_020cd108, msg, 1);
    return NULL;
}

int WMi_SendCommand(u32 cmd, u16 argc, ...) {
    char *ap;
    int i;
    int r;
    u32 *msg = (u32 *) WmGetCommandBuffer4Arm7();
    if (msg == NULL) {
        return 8;
    }
    *(u16 *) msg = cmd;
    ap = (char *) (((u32) &argc & ~3) + 4);
    for (i = 0; i < argc; i++) {
        msg[1 + i] = *(u32 *) ((ap += 4) - 4);
    }
    DC_StoreRange(msg, 0x100);
    r = PXI_SendWordByFifo(0xa, (u32) msg, 0);
    OS_SendMessage(&data_020cd108, msg, 1);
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
    OS_SendMessage(&data_020cd108, msg, 1);
    return r < 0 ? 8 : 2;
}

WMWork *WMi_GetSystemWork(void) {
    return data_020cd100.work;
}

int WMi_CheckInitialized(void) {
    if (data_020cd100.init != 0) {
        return 0;
    }
    return 3;
}

int WMi_CheckIdle(void) {
    int r = WMi_CheckInitialized();
    if (r != 0) {
        return r;
    }
    DC_InvalidateRange(data_020cd100.work->st, 2);
    if (*(u16 *) data_020cd100.work->st <= 1) {
        return 3;
    }
    return 0;
}

int WMi_CheckStateEx(int n, ...) {
    int r = WMi_CheckInitialized();
    char *ap;
    u32 st;
    if (r != 0) {
        return r;
    }
    DC_InvalidateRange(data_020cd100.work->st, 2);
    st = *(u16 *) data_020cd100.work->st;
    ap = (char *) (((u32) &n & ~3) + 4);
    r = 3;
    if (n == 0) {
        return 3;
    }
    do {
        if (*(u32 *) ((ap += 4) - 4) == st) {
            r = 0;
        }
    } while (--n != 0);
    return r;
}
