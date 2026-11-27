#include <nitro/os.h>
#include <nitro/mi.h>
#include <nitro/pxi.h>
#include <nitro/math.h>
#include <nitro/wm.h>

u16 WM_GetAID(void) {
    u32 e = OS_DisableInterrupts();
    WMArm9Buf *w = data_020cd100.work;
    u16 r;
    if (w != 0) {
        r = w->mUnk_150;
    } else {
        r = 0;
    }
    OS_RestoreInterrupts(e);
    return r;
}

u16 WM_GetConnectedAIDs(void) {
    u32 e = OS_DisableInterrupts();
    WMArm9Buf *w = data_020cd100.work;
    u32 r;
    if (w != 0) {
        r = w->bitmap;
    } else {
        r = 0;
    }
    OS_RestoreInterrupts(e);
    return (u16) r;
}

// Sets the callback and argument for data received on port (stored in WMArm9Buf.mPortCallbacks and
// WMArm9Buf.mPortCallbackArgs).
int WM_SetPortCallback(u32 port, WMCallback callback, void *arg) {
    WMInd enabled;
    u32 e;
    int r;
    WMArm9Buf *w;
    if (callback != 0) {
        MI_CpuFill8(&enabled, 0, sizeof(enabled));
        enabled.id = 0x82;
        enabled.mUnk_02 = 0;
        enabled.mUnk_04 = 0x19;
        enabled.mUnk_06 = port;
        enabled.mUnk_08 = 0;
        enabled.mUnk_0c = 0;
        enabled.mUnk_10 = 0;
        enabled.mUnk_1a = 0xffff;
        enabled.mUnk_1c = arg;
        enabled.mUnk_12 = 0;
        OS_GetMacAddress(enabled.mac);
    }
    e = OS_DisableInterrupts();
    r = WMi_CheckInitialized();
    if (r != 0) {
        OS_RestoreInterrupts(e);
        return r;
    }
    w = WMi_GetSystemWork();
    w->indCb[port] = callback;
    w->indArg[port] = arg;
    if (callback != 0) {
        enabled.mUnk_22 = WM_GetConnectedAIDs();
        enabled.mUnk_20 = WM_GetAID();
        callback(&enabled);
    }
    OS_RestoreInterrupts(e);
    return 0;
}

// Copies the status area into statusBuf.
int WM_ReadStatus(void *statusBuf) {
    WMArm9Buf *work = WMi_GetSystemWork();
    int r = WMi_CheckInitialized();
    if (r != 0) {
        return r;
    }
    if (statusBuf == 0) {
        return 6;
    }
    DC_InvalidateRange(work->st, 2000);
    MIi_CpuCopyFast(work->st, statusBuf, 2000);
    return 0;
}

int WM_GetMPSendBufferSize(void) {
    WMArm9Buf *work = WMi_GetSystemWork();
    if (WMi_CheckStateEx(2, 7, 8) != 0) {
        return 0;
    }
    DC_InvalidateRange(&work->st->mUnk_00c, 4);
    if (work->st->mUnk_00c == 1) {
        return 0;
    }
    DC_InvalidateRange(&work->st->mUnk_03c, 4);
    return (work->st->mUnk_03c + 0x1f) & ~0x1f;
}

int WM_GetMPReceiveBufferSize(void) {
    WMArm9Buf *work = WMi_GetSystemWork();
    u32 r, t;
    if (WMi_CheckStateEx(2, 7, 8) != 0) {
        return 0;
    }
    DC_InvalidateRange(&work->st->mUnk_00c, 4);
    if (work->st->mUnk_00c == 1) {
        return 0;
    }
    DC_InvalidateRange(&work->st->mUnk_188, 2);
    r = work->st->mUnk_188 == 0 ? 1 : 0;
    DC_InvalidateRange(&work->st->mUnk_03e, 2);
    t = work->st->mUnk_03e;
    if (r == 1) {
        DC_InvalidateRange(&work->st->mUnk_0f8, 2);
        return (((t + 12) * work->st->mUnk_0f8 + 0x29) & ~0x1f) << 1;
    }
    return ((t + 0x51) & ~0x1f) << 1;
}

// Returns the signal strength of the link, 0 when there is no link.
u32 WM_GetLinkLevel(void) {
    WMArm9Buf *work = WMi_GetSystemWork();
    if (WMi_CheckInitialized() != 0) {
        return 0;
    }
    DC_InvalidateRange(work->st, 2);
    switch (work->st->mUnk_000) {
        case 9:
            DC_InvalidateRange(&work->st->mUnk_182, 2);
            if (work->st->mUnk_182 == 0) {
                return 0;
            }
        case 10:
        case 11:
            DC_InvalidateRange(&work->st->mUnk_0bc, 2);
            return work->st->mUnk_0bc;
        default:
            return 0;
    }
}

// Returns a beacon period from 200 that depends on the MAC address and the system work value at 0x027ffc3c.
u16 WM_GetDispersionBeaconPeriod(void) {
    u8 address[8];
    u16 sum;
    u16 t;
    int i;
    OS_GetMacAddress(address);
    i = 0;
    sum = 0;
    for (; i < 6; i++) {
        sum = sum + address[i];
    }
    t = sum + *(u32 *) 0x27ffc3c;
    t = t * 7;
    return 200 + t % 20;
}

// Resets the wireless state back to idle (command 1). Needs state 2 or later.
int WM_Reset(WMCallback callback) {
    int result = WMi_CheckIdle();
    if (result != 0) {
        return result;
    }
    WMi_SetCallbackTable(1, callback);
    result = WMi_SendCommand(1, 0);
    if (result == 0) {
        result = 2;
    }
    return result;
}

// Shuts the wireless hardware down (command 2). Needs state 2.
int WM_End(WMCallback callback) {
    int result = WMi_CheckStateEx(1, 2);
    if (result != 0) {
        return result;
    }
    WMi_SetCallbackTable(2, callback);
    result = WMi_SendCommand(2, 0);
    if (result == 0) {
        result = 2;
    }
    return result;
}

// Sets the parent parameters (command 7). Needs state 2; game info and beacon data sizes are limited to 0x200 bytes.
int WM_SetParentParameter(WMCallback callback, WMParentParam *pparaBuf) {
    int result = WMi_CheckStateEx(1, 2);
    if (result != 0) {
        return result;
    }
    if (pparaBuf == 0) {
        return 6;
    }
    if (pparaBuf->mUnk_04 != 0) {
        if (pparaBuf->mUnk_00 == 0) {
            return 6;
        }
    }
    if (pparaBuf->mUnk_34 + (pparaBuf->mUnk_14 != 0 ? 0x2a : 0) > 0x200 ||
        pparaBuf->mUnk_36 + (pparaBuf->mUnk_14 != 0 ? 6 : 0) > 0x200) {
        return 6;
    }
    WmCheckParentParameter(pparaBuf);
    WMi_SetCallbackTable(7, callback);
    DC_StoreRange(pparaBuf, 0x40);
    if (pparaBuf->mUnk_04 != 0) {
        DC_StoreRange(pparaBuf->mUnk_00, pparaBuf->mUnk_04);
    }
    result = WMi_SendCommand(7, 1, pparaBuf);
    if (result == 0) {
        result = 2;
    }
    return result;
}

// Returns 1 when the game info length, beacon period and channel of param are in range, otherwise 0.
int WmCheckParentParameter(WMParentParam *param) {
    if (param->mUnk_04 > 0x70) {
        return 0;
    }
    if (param->mUnk_18 < 10 || param->mUnk_18 > 0x3e8) {
        return 0;
    }
    if (param->mUnk_32 < 1 || param->mUnk_32 > 14) {
        return 0;
    }
    return 1;
}

// Starts the parent (command 8). Needs state 2.
int WMi_StartParentEx(WMCallback callback, BOOL powerSave) {
    int result = WMi_CheckStateEx(1, 2);
    WMArm9Buf *w;
    if (result != 0) {
        return result;
    }
    w = WMi_GetSystemWork();
    w->mUnk_150 = 0;
    w->bitmap = 0;
    WMi_SetCallbackTable(8, callback);
    result = WMi_SendCommand(8, 1, powerSave);
    if (result == 0) {
        result = 2;
    }
    return result;
}

// Starts the parent with power save on.
int WM_StartParent(WMCallback callback) {
    return WMi_StartParentEx(callback, 1);
}

// Ends the parent (command 9). Needs state 7.
int WM_EndParent(WMCallback callback) {
    int result = WMi_CheckStateEx(1, 7);
    if (result != 0) {
        return result;
    }
    WMi_SetCallbackTable(9, callback);
    result = WMi_SendCommand(9, 0);
    if (result == 0) {
        result = 2;
    }
    return result;
}

typedef struct {
    /* 00 */ u16 mUnk_00;
    /* 02 */ u8 mUnk_02[2];
    /* 04 */ void *mUnk_04;
    /* 08 */ u8 mUnk_08[0x18];
    /* 20 */ u32 mUnk_20;
    /* 24 */ u16 mUnk_24;
    /* 26 */ u16 mUnk_26;
} WMConnectMsg;

// Connects to the parent described by pInfo (command 12). Needs state 2.
int WM_StartConnectEx(WMCallback callback, u16 *pInfo, void *ssid, BOOL powerSave, u16 authMode) {
    WMConnectMsg m;
    int r = WMi_CheckStateEx(1, 2);
    WMArm9Buf *w;
    if (r != 0) {
        return r;
    }
    if (pInfo == 0) {
        return 6;
    }
    DC_StoreRange(pInfo, pInfo[0] * 2);
    w = WMi_GetSystemWork();
    w->mUnk_150 = 0;
    w->bitmap = 0;
    WMi_SetCallbackTable(12, callback);
    m.mUnk_00 = 12;
    m.mUnk_04 = pInfo;
    if (ssid != 0) {
        MI_CpuCopy8(ssid, m.mUnk_08, sizeof(m.mUnk_08));
    } else {
        MI_CpuFill8(m.mUnk_08, 0, sizeof(m.mUnk_08));
    }
    m.mUnk_20 = powerSave;
    m.mUnk_26 = authMode;
    r = WMi_SendCommandDirect(&m, 0x28);
    if (r == 0) {
        r = 2;
    }
    return r;
}

// Disconnects the station aid (command 13): a child from a parent, or the parent itself when aid is 0 on a child.
int WM_Disconnect(WMCallback callback, u32 aid) {
    WMArm9Buf *work = WMi_GetSystemWork();
    int r = WMi_CheckStateEx(5, 7, 9, 8, 10, 11);
    if (r != 0) {
        return r;
    }
    if (work->st->mUnk_000 == 7 || work->st->mUnk_000 == 9) {
        if (aid < 1 || aid > 15) {
            return 6;
        }
        DC_InvalidateRange(&work->st->mUnk_182, 2);
        if (!(work->st->mUnk_182 & (1 << aid))) {
            return 7;
        }
    } else if (aid != 0) {
        return 6;
    }
    WMi_SetCallbackTable(13, callback);
    r = WMi_SendCommand(13, 1, 1 << aid);
    if (r == 0) {
        r = 2;
    }
    return r;
}

int WMi_StartMP(WMCallback cb, u32 a, int b, u32 c, u16 e, void *f) {
    WMArm9Buf *w = WMi_GetSystemWork();
    WMStatus *st = w->st;
    u32 buf[16];
    int r = WMi_CheckStateEx(2, 7, 8);
    if (r != 0) {
        return r;
    }
    DC_InvalidateRange(&st->mUnk_188, 2);
    DC_InvalidateRange(&st->mUnk_0c6, 2);
    if (st->mUnk_188 != 0 && st->mUnk_0c6 != 1) {
        return 3;
    }
    DC_InvalidateRange(&st->mUnk_00c, 4);
    if (st->mUnk_00c == 1) {
        return 3;
    }
    if (b & 0x3f) {
        return 6;
    }
    if (e & 0x1f) {
        return 6;
    }
    DC_InvalidateRange(&st->mUnk_09c, 2);
    if (st->mUnk_09c == 0) {
        if (b < WM_GetMPReceiveBufferSize()) {
            return 6;
        }
        if (e < WM_GetMPSendBufferSize()) {
            return 6;
        }
    }
    WMi_SetCallbackTable(0xe, cb);
    MIi_CpuClear32(0, buf, 0x40);
    ((u16 *) buf)[0] = 0xe;
    buf[1] = a;
    buf[2] = (u32) b >> 1;
    buf[3] = c;
    buf[4] = e;
    MIi_CpuClear32(0, &buf[5], 0x1c);
    MIi_CpuCopy32(f, &buf[12], 0x10);
    r = WMi_SendCommandDirect(buf, 0x40);
    if (r == 0) {
        r = 2;
    }
    return r;
}

int WM_StartMP(WMCallback cb, u32 a, u32 b, u32 c, u16 e, u16 f) {
    u32 t[4];
    MIi_CpuClear32(0, t, 0x10);
    t[0] = 3;
    ((u16 *) t)[2] = f;
    ((u16 *) t)[3] = f;
    return WMi_StartMP(cb, a, b, c, e, t);
}

// Queues sendDataSize bytes of sendData for the stations in destBitmap on port with priority prio (command 15).
// Needs state 9 or 10; returns 7 when a parent has no child connected. callback is called with arg when it is sent.
int WM_SetMPDataToPortEx(WMCallback callback, void *arg, void *sendData, u16 size, u16 x, u16 port, u16 prio) {
    u16 ok = 1;
    WMStatus *st = WMi_GetSystemWork()->st;
    int r = WMi_CheckStateEx(2, 9, 10);
    if (r != 0) {
        return r;
    }
    DC_InvalidateRange(&st->mUnk_188, 2);
    if (st->mUnk_188 == 0) {
        DC_InvalidateRange(&st->mUnk_182, 2);
        ok = st->mUnk_182;
        DC_InvalidateRange(&st->mUnk_086, 2);
    }
    if (sendData == 0) {
        return 6;
    }
    if (ok == 0) {
        return 7;
    }
    DC_InvalidateRange(&st->mUnk_07c, 2);
    if ((u32) sendData == st->mUnk_07c) {
        return 6;
    }
    if (size > 0x200) {
        return 6;
    }
    if (size == 0) {
        return 6;
    }
    DC_StoreRange(sendData, size);
    r = WMi_SendCommand(0xf, 7, sendData, size, x, port, prio, callback, arg);
    if (r == 0) {
        r = 2;
    }
    return r;
}

// Ends the MP protocol (command 16). Needs state 9 or 10 and MP running.
int WM_EndMP(WMCallback callback) {
    WMArm9Buf *work = WMi_GetSystemWork();
    int r = WMi_CheckStateEx(2, 9, 10);
    if (r != 0) {
        return r;
    }
    DC_InvalidateRange(&work->st->mUnk_00c, 4);
    if (work->st->mUnk_00c == 0) {
        return 3;
    }
    WMi_SetCallbackTable(16, callback);
    r = WMi_SendCommand(16, 0);
    if (r == 0) {
        r = 2;
    }
    return r;
}

// Starts sharing dataLength bytes per station on port between the stations in aidBitmap, using dsInfo as the work area.
// The parent sends the first data sets itself; a child waits for them.
int WM_StartDataSharing(WMDataSharing *dsInfo, u16 port, u16 aidBitmap, u16 dataLength, BOOL doubleMode) {
    int i;
    u32 cnt;
    u8 *cur;
    u32 bm = 1;
    u32 aid;
    int k;
    int r = WMi_CheckStateEx(2, 9, 10);
    if (r != 0) {
        return r;
    }
    if (dsInfo == 0) {
        return 6;
    }
    if (port >= 0x10) {
        return 6;
    }
    if (aidBitmap == 0) {
        return 6;
    }
    aid = WM_GetAID();
    if (aid == 0) {
        bm = WM_GetConnectedAIDs();
    }
    MIi_CpuClearFast(0, dsInfo, 0x820);
    dsInfo->mUnk_808 = 0;
    dsInfo->mUnk_80a = 0;
    dsInfo->mUnk_80c = 0;
    dsInfo->mUnk_810 = dataLength;
    dsInfo->mUnk_816 = port;
    dsInfo->mUnk_80e = 0;
    dsInfo->mUnk_818 = doubleMode != 0 ? 1 : 0;
    {
        u16 t = aidBitmap | (1 << aid);
        dsInfo->mUnk_80e = t;
        cnt = MATH_CountPopulation(t);
    }
    dsInfo->mUnk_812 = cnt;
    dsInfo->mUnk_814 = dataLength * cnt;
    if (dsInfo->mUnk_814 > 0x1fc) {
        dsInfo->mUnk_80e = 0;
        return 6;
    }
    dsInfo->mUnk_814 = dsInfo->mUnk_814 + 4;
    dsInfo->mUnk_81c = 1;
    if (aid == 0) {
        aid = bm | 1;
        for (i = 0; i < 4; i++) {
            dsInfo->mUnk_000[i].mUnk_00 = dsInfo->mUnk_80e & aid;
        }
        WM_SetPortCallback(port, WmDataSharingReceiveCallback_Parent, dsInfo);
        cur = (u8 *) dsInfo;
        for (k = 0; k < (dsInfo->mUnk_818 == 1 ? 2 : 1); k++) {
            dsInfo->mUnk_808 = (dsInfo->mUnk_808 + 1) & 3;
            r = WM_SetMPDataToPortEx(WmDataSharingSetDataCallback, dsInfo, cur, dsInfo->mUnk_814, dsInfo->mUnk_80e & bm,
                                     dsInfo->mUnk_816, 1);
            if (r == 7) {
                dsInfo->mUnk_800[k] = 0xffff;
                dsInfo->mUnk_80a = (dsInfo->mUnk_80a + 1) & 3;
            } else if (r != 0 && r != 2) {
                dsInfo->mUnk_81c = 5;
                return 1;
            }
            cur += 0x200;
        }
    } else {
        dsInfo->mUnk_80a = 3;
        WM_SetPortCallback(port, WmDataSharingReceiveCallback_Child, dsInfo);
    }
    return 0;
}

// Ends data sharing and removes the port callback; returns 3 when dsInfo is not running data sharing.
int WM_EndDataSharing(WMDataSharing *dsInfo) {
    if (dsInfo == 0) {
        return 6;
    }
    if (dsInfo->mUnk_80e == 0) {
        return 3;
    }
    WM_SetPortCallback(dsInfo->mUnk_816, 0, 0);
    dsInfo->mUnk_80e = 0;
    dsInfo->mUnk_81c = 0;
    return 0;
}

// Takes the next complete data set of all stations into receiveData and sends sendData for the next round. Returns 0
// when a data set was delivered, 5 when there is none yet and 1 after a send failure.
int WM_StepDataSharing(WMDataSharing *dsInfo, void *sendData, void *receiveData) {
    u32 bm;
    u32 aid;
    u32 got;
    u32 idx;
    u32 late;
    u32 res;
    u32 off;
    int r = WMi_CheckStateEx(2, 9, 10);
    if (r != 0) {
        return r;
    }
    if (dsInfo == 0) {
        return 6;
    }
    if (sendData == 0) {
        return 6;
    }
    if (receiveData == 0) {
        return 6;
    }
    aid = WM_GetAID();
    if (aid == 0) {
        bm = WM_GetConnectedAIDs();
    }
    if (dsInfo->mUnk_81c == 5) {
        return 1;
    }
    if (dsInfo->mUnk_81c != 1 && dsInfo->mUnk_81c != 4) {
        return 3;
    }
    res = 5;
    if (aid == 0) {
        got = 0;
        late = 0;
        if (dsInfo->mUnk_81c == 4) {
            dsInfo->mUnk_81c = 1;
            idx = (dsInfo->mUnk_808 + 3) & 3;
            r = WM_SetMPDataToPortEx(WmDataSharingSetDataCallback, dsInfo, (u8 *) dsInfo + (idx << 9), dsInfo->mUnk_814,
                                     dsInfo->mUnk_80e & bm, dsInfo->mUnk_816, 1);
            if (r == 7) {
                dsInfo->mUnk_800[idx] = 0xffff;
                dsInfo->mUnk_80a = (dsInfo->mUnk_80a + 1) & 3;
            } else if (r != 0 && r != 2) {
                dsInfo->mUnk_81c = 5;
                return 1;
            }
        }
        if (dsInfo->mUnk_80c != dsInfo->mUnk_80a) {
            off = dsInfo->mUnk_80c << 9;
            *(u16 *) ((u8 *) dsInfo + off) |= 1;
            MIi_CpuCopy16((u8 *) dsInfo + (dsInfo->mUnk_80c << 9), receiveData, 0x200);
            got = 1;
            res = 0;
            dsInfo->mUnk_81a = dsInfo->mUnk_800[dsInfo->mUnk_80c];
            dsInfo->mUnk_80c = (dsInfo->mUnk_80c + 1) & 3;
            if (dsInfo->mUnk_818 == 0 && bm != 0 && *(u16 *) ((u8 *) dsInfo + (dsInfo->mUnk_808 << 9)) == 1) {
                late = got;
            } else {
                late = 0;
            }
        }
        WmDataSharingSendDataSet(dsInfo, 0);
        if (got != 0) {
            WmDataSharingReceiveData(dsInfo, 0, sendData);
            if (dsInfo->mUnk_818 == 0) {
                WmDataSharingSendDataSet(dsInfo, late);
            }
        }
    } else {
        got = 0;
        if (dsInfo->mUnk_81c == 4) {
            got = 1;
            dsInfo->mUnk_81c = 1;
        } else if (dsInfo->mUnk_80c != dsInfo->mUnk_808) {
            off = dsInfo->mUnk_80c << 9;
            if ((*(u16 *) ((u8 *) dsInfo + off) & 1) == 0) {
                *(u16 *) ((u8 *) dsInfo + off) |= 1;
            } else {
                MIi_CpuCopy16((u8 *) dsInfo + off, receiveData, 0x200);
                dsInfo->mUnk_81a = dsInfo->mUnk_800[dsInfo->mUnk_80c];
                got = 1;
                res = 0;
                dsInfo->mUnk_80c = (dsInfo->mUnk_80c + 1) & 3;
            }
        }
        if (got != 0) {
            u8 *p = (u8 *) dsInfo + (dsInfo->mUnk_80a << 9);
            MIi_CpuCopy16(sendData, p + 0x20, dsInfo->mUnk_810);
            r = WM_SetMPDataToPortEx(WmDataSharingSetDataCallback, dsInfo, p + 0x20, dsInfo->mUnk_810, dsInfo->mUnk_80e,
                                     dsInfo->mUnk_816, 1);
            dsInfo->mUnk_80a = (dsInfo->mUnk_80a + 1) & 3;
            if (r != 2 && r != 0) {
                dsInfo->mUnk_81c = 5;
                res = 1;
            }
        }
    }
    return res;
}

// Send result callback of the data sharing sends: records the sequence number on success and the retry or error state
// otherwise.
void WmDataSharingSetDataCallback(u16 *callback) {
    WMArm9Buf *work = WMi_GetSystemWork();
    WMCallback cb = work->indCb[callback[5]];
    WMDataSharing *share = (WMDataSharing *) work->indArg[callback[5]];
    u16 aid;
    if (cb != WmDataSharingReceiveCallback_Parent && cb != WmDataSharingReceiveCallback_Child) {
        return;
    }
    if (share == 0) {
        return;
    }
    if ((u32) share != *(u32 *) (callback + 0x10)) {
        return;
    }
    aid = WM_GetAID();
    if (callback[1] == 0) {
        if (aid != 0) {
            return;
        }
        share->mUnk_800[share->mUnk_80a] = callback[0xd] >> 1;
        share->mUnk_80a = (share->mUnk_80a + 1) & 3;
        return;
    }
    if (callback[1] == 10) {
        if (aid != 0) {
            share->mUnk_80a = (share->mUnk_80a + 3) & 3;
        }
        share->mUnk_81c = 4;
        return;
    }
    share->mUnk_81c = 5;
}

// Port callback of a parent: sends the next data set when a link comes up (7), a child's data arrived (0x15) or a
// link is lost (9).
void WmDataSharingReceiveCallback_Parent(WMInd *m) {
    WMDataSharing *buf = (WMDataSharing *) m->mUnk_1c;
    u32 bit;
    u32 e;
    u16 j;
    u16 idx;
    u32 mask;
    if (buf == 0) {
        return;
    }
    if (m->mUnk_02 == 0) {
        switch (m->mUnk_04) {
            case 0x15:
                WmDataSharingReceiveData(buf, m->mUnk_12, (void *) m->mUnk_0c);
                WmDataSharingSendDataSet(buf, 0);
                return;
            case 7:
                WmDataSharingSendDataSet(buf, 0);
                return;
            case 9:
            case 0x1a:
                bit = 1 << m->mUnk_12;
                e = OS_DisableInterrupts();
                idx = buf->mUnk_808;
                mask = ~bit;
                buf->mUnk_000[idx].mUnk_00 &= mask;
                if (buf->mUnk_818 == 1) {
                    j = (idx + 1) & 3;
                    buf->mUnk_000[j].mUnk_00 &= mask;
                }
                OS_RestoreInterrupts(e);
                WmDataSharingSendDataSet(buf, 0);
                if (buf->mUnk_818 == 1) {
                    WmDataSharingSendDataSet(buf, 0);
                }
                return;
            case 0x19:
                return;
            default:
                return;
        }
    } else {
        buf->mUnk_81c = 5;
    }
}

// Port callback of a child: stores the data set the parent sent (0x15) as the next one to read.
void WmDataSharingReceiveCallback_Child(WMInd *m) {
    WMDataSharing *buf = (WMDataSharing *) m->mUnk_1c;
    u32 size;
    u16 bits;
    u16 *data;
    u16 aid;
    if (buf == 0) {
        return;
    }
    if (m->mUnk_02 == 0) {
        switch (m->mUnk_04) {
            case 0x15:
                data = (u16 *) m->mUnk_0c;
                size = m->mUnk_10;
                bits = data[0];
                aid = WM_GetAID();
                if (size != buf->mUnk_814) {
                    if (size > 0x200) {
                        size = 0x200;
                    }
                }
                if (size < 4) {
                    return;
                }
                if (!(bits & (1 << aid))) {
                    return;
                }
                MIi_CpuCopy16(data, (u8 *) buf + (buf->mUnk_808 << 9), size);
                buf->mUnk_800[buf->mUnk_808] = m->mUnk_1a >> 1;
                buf->mUnk_808 = (buf->mUnk_808 + 1) & 3;
                return;
            case 7:
            case 9:
            case 0x19:
            case 0x1a:
                return;
            default:
                return;
        }
    } else {
        buf->mUnk_81c = 5;
    }
}

// Stores the data of station aid (zero when data is NULL) in the current data set and marks the station as arrived.
void WmDataSharingReceiveData(WMDataSharing *dsInfo, u32 aid, const void *data) {
    u16 mask = 1 << aid;
    u32 cur;
    u8 *p;
    u32 enabled;
    u32 off;
    if (!(dsInfo->mUnk_80e & mask)) {
        return;
    }
    cur = dsInfo->mUnk_808;
    if (!(((u16 *) dsInfo)[cur << 8] & mask)) {
        if (dsInfo->mUnk_818 != 1) {
            return;
        }
        cur = (cur + 1) & 3;
        if (!(((u16 *) dsInfo)[cur << 8] & mask)) {
            return;
        }
    }
    p = WmGetSharedDataAddress(dsInfo, dsInfo->mUnk_80e, (u8 *) dsInfo + cur * 0x200 + 4, aid);
    if (data != 0) {
        MIi_CpuCopy16(data, p, dsInfo->mUnk_810);
    } else {
        MIi_CpuClear16(0, p, dsInfo->mUnk_810);
    }
    enabled = OS_DisableInterrupts();
    off = cur << 9;
    *(u16 *) ((u8 *) dsInfo + off) &= ~mask;
    *(u16 *) (((u8 *) dsInfo + 2) + off) |= mask;
    OS_RestoreInterrupts(enabled);
}

// When the current data set is complete, makes the next one current and sends the finished one to the other stations.
void WmDataSharingSendDataSet(WMDataSharing *dsInfo, int delayed) {
    u32 enabled = OS_DisableInterrupts();
    u32 next;
    u32 cur;
    u32 ready;
    u32 clr;
    int result;
    if (*(u16 *) ((u8 *) dsInfo + (dsInfo->mUnk_808 << 9)) == 0) {
        ready = WM_GetConnectedAIDs();
        cur = dsInfo->mUnk_808;
        next = (cur + 1) & 3;
        if (dsInfo->mUnk_818 == 1) {
            clr = (next + 1) & 3;
        } else {
            clr = next;
        }
        MIi_CpuClear16(0, (u8 *) dsInfo + (clr << 9), 0x200);
        *(u16 *) ((u8 *) dsInfo + (clr * 0x200)) = dsInfo->mUnk_80e & (ready | 1);
        dsInfo->mUnk_808 = next;
        *(u16 *) ((u8 *) dsInfo + (cur << 9)) = dsInfo->mUnk_80e;
        if (delayed == 1) {
            *(u16 *) ((u8 *) dsInfo + (cur << 9)) &= ~1;
        }
        OS_RestoreInterrupts(enabled);
        result = WM_SetMPDataToPortEx(WmDataSharingSetDataCallback, dsInfo, (u8 *) dsInfo + (cur * 0x200),
                                      dsInfo->mUnk_814, dsInfo->mUnk_80e & ready, dsInfo->mUnk_816, 1);
        if (result == 7) {
            dsInfo->mUnk_800[cur] = 0xffff;
            dsInfo->mUnk_80a = (dsInfo->mUnk_80a + 1) & 3;
            return;
        }
        if (result != 0 && result != 2) {
            dsInfo->mUnk_81c = 5;
        }
    } else {
        OS_RestoreInterrupts(enabled);
    }
}

// Returns the data of station aid in receiveData, or NULL when the station has no data in it.
u8 *WM_GetSharedDataAddress(WMDataSharing *dsInfo, u16 *receiveData, u32 aid) {
    u16 a = receiveData[0];
    u16 arrived = receiveData[1];
    u32 mask = 1 << aid;
    if (dsInfo == 0) {
        return 0;
    }
    if (receiveData == 0) {
        return 0;
    }
    if (!(a & mask)) {
        return 0;
    }
    if (!(arrived & mask)) {
        return 0;
    }
    return WmGetSharedDataAddress(dsInfo, a, (u8 *) (receiveData + 2), aid);
}

// Returns the data of station aid in receiveBuf: the data of the stations in aidBitmap that come before it are skipped.
u8 *WmGetSharedDataAddress(WMDataSharing *dsInfo, u32 aidBitmap, u8 *receiveBuf, u32 aid) {
    u32 cnt = MATH_CountPopulation(aidBitmap & ((1 << aid) - 1));
    return receiveBuf + dsInfo->mUnk_810 * cnt;
}

// Starts key sharing on port: data sharing of 2 bytes per station for all stations in double mode.
int WM_StartKeySharing(WMDataSharing *buf, u16 port) {
    return WM_StartDataSharing(buf, port, 0xffff, 2, 1);
}

// Ends key sharing.
int WM_EndKeySharing(WMDataSharing *buf) {
    return WM_EndDataSharing(buf);
}

// Sets the WEP mode (0 to 3) and key (command 20). Needs state 2 or later; the key is required for a mode above 0.
int WM_SetWEPKey(WMCallback callback, u32 wepmode, void *wepkey) {
    int result = WMi_CheckIdle();
    if (result != 0) {
        return result;
    }
    if (wepmode > 3) {
        return 6;
    }
    if (wepmode != 0) {
        if (wepkey == 0) {
            return 6;
        }
        DC_StoreRange(wepkey, 0x50);
    }
    WMi_SetCallbackTable(0x14, callback);
    result = WMi_SendCommand(0x14, 2, wepmode, wepkey);
    if (result == 0) {
        result = 2;
    }
    return result;
}
