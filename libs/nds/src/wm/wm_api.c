#include <nitro/os.h>
#include <nitro/mi.h>
#include <nitro/pxi.h>
#include <nitro/math.h>
#include <nitro/wm.h>

u16 WM_GetAID(void) {
    u32 e = OS_DisableInterrupts();
    WMArm9Buf *w = gWmState.work;
    u16 r;
    if (w != 0) {
        r = w->mMyAid;
    } else {
        r = 0;
    }
    OS_RestoreInterrupts(e);
    return r;
}

u16 WM_GetConnectedAIDs(void) {
    u32 e = OS_DisableInterrupts();
    WMArm9Buf *w = gWmState.work;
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
        enabled.mResultCode = 0;
        enabled.mState = 0x19;
        enabled.mPort = port;
        enabled.mRecvBuf = 0;
        enabled.mData = 0;
        enabled.mLength = 0;
        enabled.mSeqNo = 0xffff;
        enabled.mArg = arg;
        enabled.mAid = 0;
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
        enabled.mConnectedBitmap = WM_GetConnectedAIDs();
        enabled.mOwnIndex = WM_GetAID();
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
    DC_InvalidateRange(&work->st->mMpFlag, 4);
    if (work->st->mMpFlag == 1) {
        return 0;
    }
    DC_InvalidateRange(&work->st->mMpMaxSendSize, 4);
    return (work->st->mMpMaxSendSize + 0x1f) & ~0x1f;
}

int WM_GetMPReceiveBufferSize(void) {
    WMArm9Buf *work = WMi_GetSystemWork();
    u32 r, t;
    if (WMi_CheckStateEx(2, 7, 8) != 0) {
        return 0;
    }
    DC_InvalidateRange(&work->st->mMpFlag, 4);
    if (work->st->mMpFlag == 1) {
        return 0;
    }
    DC_InvalidateRange(&work->st->mOwnMemberIndex, 2);
    r = work->st->mOwnMemberIndex == 0 ? 1 : 0;
    DC_InvalidateRange(&work->st->mMpRecvBufSize, 2);
    t = work->st->mMpRecvBufSize;
    if (r == 1) {
        DC_InvalidateRange(&work->st->mMaxEntry, 2);
        return (((t + 12) * work->st->mMaxEntry + 0x29) & ~0x1f) << 1;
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
    switch (work->st->mState) {
        case 9:
            DC_InvalidateRange(&work->st->mConnectedChildren, 2);
            if (work->st->mConnectedChildren == 0) {
                return 0;
            }
        case 10:
        case 11:
            DC_InvalidateRange(&work->st->mLinkLevel, 2);
            return work->st->mLinkLevel;
        default:
            return 0;
    }
}

// Returns a beacon period from 200 that depends on the MAC address and the frame counter in shared memory.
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
    if (pparaBuf->mUserGameInfoLength != 0) {
        if (pparaBuf->mUserGameInfo == 0) {
            return 6;
        }
    }
    if (pparaBuf->mParentMaxSize + (pparaBuf->mKsFlag != 0 ? 0x2a : 0) > 0x200 ||
        pparaBuf->mChildMaxSize + (pparaBuf->mKsFlag != 0 ? 6 : 0) > 0x200) {
        return 6;
    }
    WmCheckParentParameter(pparaBuf);
    WMi_SetCallbackTable(7, callback);
    DC_StoreRange(pparaBuf, 0x40);
    if (pparaBuf->mUserGameInfoLength != 0) {
        DC_StoreRange(pparaBuf->mUserGameInfo, pparaBuf->mUserGameInfoLength);
    }
    result = WMi_SendCommand(7, 1, pparaBuf);
    if (result == 0) {
        result = 2;
    }
    return result;
}

// Returns 1 when the game info length, beacon period and channel of param are in range, otherwise 0.
int WmCheckParentParameter(WMParentParam *param) {
    if (param->mUserGameInfoLength > 0x70) {
        return 0;
    }
    if (param->mBeaconPeriod < 10 || param->mBeaconPeriod > 0x3e8) {
        return 0;
    }
    if (param->mChannel < 1 || param->mChannel > 14) {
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
    w->mMyAid = 0;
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
    /* 00 */ u16 mApiid;
    /* 02 */ u8 mUnk_02[2];
    /* 04 */ void *mPInfo;
    /* 08 */ u8 mSsid[0x18];
    /* 20 */ u32 mPowerSave;
    /* 24 */ u16 mUnk_24;
    /* 26 */ u16 mAuthMode;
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
    w->mMyAid = 0;
    w->bitmap = 0;
    WMi_SetCallbackTable(12, callback);
    m.mApiid = 12;
    m.mPInfo = pInfo;
    if (ssid != 0) {
        MI_CpuCopy8(ssid, m.mSsid, sizeof(m.mSsid));
    } else {
        MI_CpuFill8(m.mSsid, 0, sizeof(m.mSsid));
    }
    m.mPowerSave = powerSave;
    m.mAuthMode = authMode;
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
    if (work->st->mState == 7 || work->st->mState == 9) {
        if (aid < 1 || aid > 15) {
            return 6;
        }
        DC_InvalidateRange(&work->st->mConnectedChildren, 2);
        if (!(work->st->mConnectedChildren & (1 << aid))) {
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

int WMi_StartMP(WMCallback cb, u32 recvBuf, int recvBufSize, u32 sendBuf, u16 sendBufSize, void *param) {
    WMArm9Buf *w = WMi_GetSystemWork();
    WMStatus *st = w->st;
    u32 buf[16];
    int r = WMi_CheckStateEx(2, 7, 8);
    if (r != 0) {
        return r;
    }
    DC_InvalidateRange(&st->mOwnMemberIndex, 2);
    DC_InvalidateRange(&st->mPwrMgtMode, 2);
    if (st->mOwnMemberIndex != 0 && st->mPwrMgtMode != 1) {
        return 3;
    }
    DC_InvalidateRange(&st->mMpFlag, 4);
    if (st->mMpFlag == 1) {
        return 3;
    }
    if (recvBufSize & 0x3f) {
        return 6;
    }
    if (sendBufSize & 0x1f) {
        return 6;
    }
    DC_InvalidateRange(&st->mSkipSizeCheck, 2);
    if (st->mSkipSizeCheck == 0) {
        if (recvBufSize < WM_GetMPReceiveBufferSize()) {
            return 6;
        }
        if (sendBufSize < WM_GetMPSendBufferSize()) {
            return 6;
        }
    }
    WMi_SetCallbackTable(0xe, cb);
    MIi_CpuClear32(0, buf, 0x40);
    ((u16 *) buf)[0] = 0xe;
    buf[1] = recvBuf;
    buf[2] = (u32) recvBufSize >> 1;
    buf[3] = sendBuf;
    buf[4] = sendBufSize;
    MIi_CpuClear32(0, &buf[5], 0x1c);
    MIi_CpuCopy32(param, &buf[12], 0x10);
    r = WMi_SendCommandDirect(buf, 0x40);
    if (r == 0) {
        r = 2;
    }
    return r;
}

int WM_StartMP(WMCallback cb, u32 recvBuf, u32 recvBufSize, u32 sendBuf, u16 sendBufSize, u16 mpFrequency) {
    u32 param[4];
    MIi_CpuClear32(0, param, 0x10);
    param[0] = 3;
    ((u16 *) param)[2] = mpFrequency;
    ((u16 *) param)[3] = mpFrequency;
    return WMi_StartMP(cb, recvBuf, recvBufSize, sendBuf, sendBufSize, param);
}

// Queues sendDataSize bytes of sendData for the stations in destBitmap on port with priority prio (command 15).
// Needs state 9 or 10; returns 7 when a parent has no child connected. callback is called with arg when it is sent.
int WM_SetMPDataToPortEx(WMCallback callback, void *arg, void *sendData, u16 size, u16 destBitmap, u16 port, u16 prio) {
    u16 peerBitmap = 1;
    WMStatus *st = WMi_GetSystemWork()->st;
    int r = WMi_CheckStateEx(2, 9, 10);
    if (r != 0) {
        return r;
    }
    DC_InvalidateRange(&st->mOwnMemberIndex, 2);
    if (st->mOwnMemberIndex == 0) {
        DC_InvalidateRange(&st->mConnectedChildren, 2);
        peerBitmap = st->mConnectedChildren;
        DC_InvalidateRange(&st->mMpReadyBitmap, 2);
    }
    if (sendData == 0) {
        return 6;
    }
    if (peerBitmap == 0) {
        return 7;
    }
    DC_InvalidateRange(&st->mMpSendData, 2);
    if ((u32) sendData == st->mMpSendData) {
        return 6;
    }
    if (size > 0x200) {
        return 6;
    }
    if (size == 0) {
        return 6;
    }
    DC_StoreRange(sendData, size);
    r = WMi_SendCommand(0xf, 7, sendData, size, destBitmap, port, prio, callback, arg);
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
    DC_InvalidateRange(&work->st->mMpFlag, 4);
    if (work->st->mMpFlag == 0) {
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
    dsInfo->mWriteIndex = 0;
    dsInfo->mSendIndex = 0;
    dsInfo->mReadIndex = 0;
    dsInfo->mMemberDataSize = dataLength;
    dsInfo->mPort = port;
    dsInfo->mMemberMask = 0;
    dsInfo->mDoubleMode = doubleMode != 0 ? 1 : 0;
    {
        u16 t = aidBitmap | (1 << aid);
        dsInfo->mMemberMask = t;
        cnt = MATH_CountPopulation(t);
    }
    dsInfo->mStationNumber = cnt;
    dsInfo->mDataSetLength = dataLength * cnt;
    if (dsInfo->mDataSetLength > 0x1fc) {
        dsInfo->mMemberMask = 0;
        return 6;
    }
    dsInfo->mDataSetLength = dsInfo->mDataSetLength + 4;
    dsInfo->mStatus = 1;
    if (aid == 0) {
        aid = bm | 1;
        for (i = 0; i < 4; i++) {
            dsInfo->mDs[i].mAidBitmap = dsInfo->mMemberMask & aid;
        }
        WM_SetPortCallback(port, WmDataSharingReceiveCallback_Parent, dsInfo);
        cur = (u8 *) dsInfo;
        for (k = 0; k < (dsInfo->mDoubleMode == 1 ? 2 : 1); k++) {
            dsInfo->mWriteIndex = (dsInfo->mWriteIndex + 1) & 3;
            r = WM_SetMPDataToPortEx(WmDataSharingSetDataCallback, dsInfo, cur, dsInfo->mDataSetLength,
                                     dsInfo->mMemberMask & bm, dsInfo->mPort, 1);
            if (r == 7) {
                dsInfo->mSeqNum[k] = 0xffff;
                dsInfo->mSendIndex = (dsInfo->mSendIndex + 1) & 3;
            } else if (r != 0 && r != 2) {
                dsInfo->mStatus = 5;
                return 1;
            }
            cur += 0x200;
        }
    } else {
        dsInfo->mSendIndex = 3;
        WM_SetPortCallback(port, WmDataSharingReceiveCallback_Child, dsInfo);
    }
    return 0;
}

// Ends data sharing and removes the port callback; returns 3 when dsInfo is not running data sharing.
int WM_EndDataSharing(WMDataSharing *dsInfo) {
    if (dsInfo == 0) {
        return 6;
    }
    if (dsInfo->mMemberMask == 0) {
        return 3;
    }
    WM_SetPortCallback(dsInfo->mPort, 0, 0);
    dsInfo->mMemberMask = 0;
    dsInfo->mStatus = 0;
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
    if (dsInfo->mStatus == 5) {
        return 1;
    }
    if (dsInfo->mStatus != 1 && dsInfo->mStatus != 4) {
        return 3;
    }
    res = 5;
    if (aid == 0) {
        got = 0;
        late = 0;
        if (dsInfo->mStatus == 4) {
            dsInfo->mStatus = 1;
            idx = (dsInfo->mWriteIndex + 3) & 3;
            r = WM_SetMPDataToPortEx(WmDataSharingSetDataCallback, dsInfo, (u8 *) dsInfo + (idx << 9),
                                     dsInfo->mDataSetLength, dsInfo->mMemberMask & bm, dsInfo->mPort, 1);
            if (r == 7) {
                dsInfo->mSeqNum[idx] = 0xffff;
                dsInfo->mSendIndex = (dsInfo->mSendIndex + 1) & 3;
            } else if (r != 0 && r != 2) {
                dsInfo->mStatus = 5;
                return 1;
            }
        }
        if (dsInfo->mReadIndex != dsInfo->mSendIndex) {
            off = dsInfo->mReadIndex << 9;
            *(u16 *) ((u8 *) dsInfo + off) |= 1;
            MIi_CpuCopy16((u8 *) dsInfo + (dsInfo->mReadIndex << 9), receiveData, 0x200);
            got = 1;
            res = 0;
            dsInfo->mCurrentSeqNum = dsInfo->mSeqNum[dsInfo->mReadIndex];
            dsInfo->mReadIndex = (dsInfo->mReadIndex + 1) & 3;
            if (dsInfo->mDoubleMode == 0 && bm != 0 && *(u16 *) ((u8 *) dsInfo + (dsInfo->mWriteIndex << 9)) == 1) {
                late = got;
            } else {
                late = 0;
            }
        }
        WmDataSharingSendDataSet(dsInfo, 0);
        if (got != 0) {
            WmDataSharingReceiveData(dsInfo, 0, sendData);
            if (dsInfo->mDoubleMode == 0) {
                WmDataSharingSendDataSet(dsInfo, late);
            }
        }
    } else {
        got = 0;
        if (dsInfo->mStatus == 4) {
            got = 1;
            dsInfo->mStatus = 1;
        } else if (dsInfo->mReadIndex != dsInfo->mWriteIndex) {
            off = dsInfo->mReadIndex << 9;
            if ((*(u16 *) ((u8 *) dsInfo + off) & 1) == 0) {
                *(u16 *) ((u8 *) dsInfo + off) |= 1;
            } else {
                MIi_CpuCopy16((u8 *) dsInfo + off, receiveData, 0x200);
                dsInfo->mCurrentSeqNum = dsInfo->mSeqNum[dsInfo->mReadIndex];
                got = 1;
                res = 0;
                dsInfo->mReadIndex = (dsInfo->mReadIndex + 1) & 3;
            }
        }
        if (got != 0) {
            u8 *p = (u8 *) dsInfo + (dsInfo->mSendIndex << 9);
            MIi_CpuCopy16(sendData, p + 0x20, dsInfo->mMemberDataSize);
            r = WM_SetMPDataToPortEx(WmDataSharingSetDataCallback, dsInfo, p + 0x20, dsInfo->mMemberDataSize,
                                     dsInfo->mMemberMask, dsInfo->mPort, 1);
            dsInfo->mSendIndex = (dsInfo->mSendIndex + 1) & 3;
            if (r != 2 && r != 0) {
                dsInfo->mStatus = 5;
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
        share->mSeqNum[share->mSendIndex] = callback[0xd] >> 1;
        share->mSendIndex = (share->mSendIndex + 1) & 3;
        return;
    }
    if (callback[1] == 10) {
        if (aid != 0) {
            share->mSendIndex = (share->mSendIndex + 3) & 3;
        }
        share->mStatus = 4;
        return;
    }
    share->mStatus = 5;
}

// Port callback of a parent: sends the next data set when a link comes up (7), a child's data arrived (0x15) or a
// link is lost (9).
void WmDataSharingReceiveCallback_Parent(WMInd *m) {
    WMDataSharing *buf = (WMDataSharing *) m->mArg;
    u32 bit;
    u32 e;
    u16 j;
    u16 idx;
    u32 mask;
    if (buf == 0) {
        return;
    }
    if (m->mResultCode == 0) {
        switch (m->mState) {
            case 0x15:
                WmDataSharingReceiveData(buf, m->mAid, (void *) m->mData);
                WmDataSharingSendDataSet(buf, 0);
                return;
            case 7:
                WmDataSharingSendDataSet(buf, 0);
                return;
            case 9:
            case 0x1a:
                bit = 1 << m->mAid;
                e = OS_DisableInterrupts();
                idx = buf->mWriteIndex;
                mask = ~bit;
                buf->mDs[idx].mAidBitmap &= mask;
                if (buf->mDoubleMode == 1) {
                    j = (idx + 1) & 3;
                    buf->mDs[j].mAidBitmap &= mask;
                }
                OS_RestoreInterrupts(e);
                WmDataSharingSendDataSet(buf, 0);
                if (buf->mDoubleMode == 1) {
                    WmDataSharingSendDataSet(buf, 0);
                }
                return;
            case 0x19:
                return;
            default:
                return;
        }
    } else {
        buf->mStatus = 5;
    }
}

// Port callback of a child: stores the data set the parent sent (0x15) as the next one to read.
void WmDataSharingReceiveCallback_Child(WMInd *m) {
    WMDataSharing *buf = (WMDataSharing *) m->mArg;
    u32 size;
    u16 bits;
    u16 *data;
    u16 aid;
    if (buf == 0) {
        return;
    }
    if (m->mResultCode == 0) {
        switch (m->mState) {
            case 0x15:
                data = (u16 *) m->mData;
                size = m->mLength;
                bits = data[0];
                aid = WM_GetAID();
                if (size != buf->mDataSetLength) {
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
                MIi_CpuCopy16(data, (u8 *) buf + (buf->mWriteIndex << 9), size);
                buf->mSeqNum[buf->mWriteIndex] = m->mSeqNo >> 1;
                buf->mWriteIndex = (buf->mWriteIndex + 1) & 3;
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
        buf->mStatus = 5;
    }
}

// Stores the data of station aid (zero when data is NULL) in the current data set and marks the station as arrived.
void WmDataSharingReceiveData(WMDataSharing *dsInfo, u32 aid, const void *data) {
    u16 mask = 1 << aid;
    u32 cur;
    u8 *p;
    u32 enabled;
    u32 off;
    if (!(dsInfo->mMemberMask & mask)) {
        return;
    }
    cur = dsInfo->mWriteIndex;
    if (!(((u16 *) dsInfo)[cur << 8] & mask)) {
        if (dsInfo->mDoubleMode != 1) {
            return;
        }
        cur = (cur + 1) & 3;
        if (!(((u16 *) dsInfo)[cur << 8] & mask)) {
            return;
        }
    }
    p = WmGetSharedDataAddress(dsInfo, dsInfo->mMemberMask, (u8 *) dsInfo + cur * 0x200 + 4, aid);
    if (data != 0) {
        MIi_CpuCopy16(data, p, dsInfo->mMemberDataSize);
    } else {
        MIi_CpuClear16(0, p, dsInfo->mMemberDataSize);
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
    if (*(u16 *) ((u8 *) dsInfo + (dsInfo->mWriteIndex << 9)) == 0) {
        ready = WM_GetConnectedAIDs();
        cur = dsInfo->mWriteIndex;
        next = (cur + 1) & 3;
        if (dsInfo->mDoubleMode == 1) {
            clr = (next + 1) & 3;
        } else {
            clr = next;
        }
        MIi_CpuClear16(0, (u8 *) dsInfo + (clr << 9), 0x200);
        *(u16 *) ((u8 *) dsInfo + (clr * 0x200)) = dsInfo->mMemberMask & (ready | 1);
        dsInfo->mWriteIndex = next;
        *(u16 *) ((u8 *) dsInfo + (cur << 9)) = dsInfo->mMemberMask;
        if (delayed == 1) {
            *(u16 *) ((u8 *) dsInfo + (cur << 9)) &= ~1;
        }
        OS_RestoreInterrupts(enabled);
        result = WM_SetMPDataToPortEx(WmDataSharingSetDataCallback, dsInfo, (u8 *) dsInfo + (cur * 0x200),
                                      dsInfo->mDataSetLength, dsInfo->mMemberMask & ready, dsInfo->mPort, 1);
        if (result == 7) {
            dsInfo->mSeqNum[cur] = 0xffff;
            dsInfo->mSendIndex = (dsInfo->mSendIndex + 1) & 3;
            return;
        }
        if (result != 0 && result != 2) {
            dsInfo->mStatus = 5;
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
    return receiveBuf + dsInfo->mMemberDataSize * cnt;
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
