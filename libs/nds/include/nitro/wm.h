#pragma once

#include "types.h"
#include <nitro/os.h>

#ifdef __cplusplus
extern "C" {
#endif

// Callback of a command or an indication; called with a pointer to the message block.
typedef void (*WMCallback)();

typedef struct {
    /* 000 */ u16 mState;
    /* 002 */ u8 mUnk_002[0xa];
    /* 00c */ u32 mMpFlag;
    /* 010 */ u8 mUnk_010[0x2c];
    /* 03c */ u16 mMpMaxSendSize;
    /* 03e */ u16 mMpRecvBufSize;
    /* 040 */ u8 mUnk_040[0x32];
    /* 072 */ u16 mUnk_072;
    /* 074 */ u8 mUnk_074[8];
    /* 07c */ u32 mMpSendData;
    /* 080 */ u8 mUnk_080[6];
    /* 086 */ u16 mMpReadyBitmap;
    /* 088 */ u8 mUnk_088[0x14];
    /* 09c */ u16 mSkipSizeCheck;
    /* 09e */ u8 mUnk_09e[0x1e];
    /* 0bc */ u16 mLinkLevel;
    /* 0be */ u8 mUnk_0be[8];
    /* 0c6 */ u16 mPwrMgtMode;
    /* 0c8 */ u8 mUnk_0c8[0x30];
    /* 0f8 */ u16 mMaxEntry;
    /* 0fa */ u8 mUnk_0fa[0x88];
    /* 182 */ u16 mConnectedChildren;
    /* 184 */ u8 mUnk_184[4];
    /* 188 */ u16 mOwnMemberIndex;
} WMStatus;

typedef struct {
    /* 000 */ u32 mUnk_000;
    /* 004 */ WMStatus *st;
    /* 008 */ u8 mUnk_008[8];
    /* 010 */ void *mUnk_010;
    /* 014 */ u16 mUnk_014;
    /* 016 */ u16 mUnk_016;
    /* 018 */ WMCallback cbTable[0x2c];
    /* 0c8 */ WMCallback mUnk_0c8;
    /* 0cc */ WMCallback indCb[16];
    /* 10c */ u32 indArg[16];
    /* 14c */ u32 bitmap;
    /* 150 */ u16 mMyAid;
} WMArm9Buf;

typedef struct {
    /* 00 */ u16 init;
    /* 04 */ WMArm9Buf *work;
} WMState;

// Buffer of 0x820 bytes handed to the data-sharing calls: four 0x200-byte sets, then the session state.
typedef struct {
    /* 00 */ u16 mAidBitmap;
    /* 02 */ u16 mUnk_02;
    /* 04 */ u8 mUnk_04[0x1fc];
} WMDataSet;

typedef struct {
    /* 000 */ WMDataSet mDs[4];
    /* 800 */ u16 mSeqNum[4];
    /* 808 */ u16 mWriteIndex;
    /* 80a */ u16 mSendIndex;
    /* 80c */ u16 mReadIndex;
    /* 80e */ u16 mMemberMask;
    /* 810 */ u16 mMemberDataSize;
    /* 812 */ u16 mStationNumber;
    /* 814 */ u16 mDataSetLength;
    /* 816 */ u16 mPort;
    /* 818 */ u16 mDoubleMode;
    /* 81a */ u16 mCurrentSeqNum;
    /* 81c */ u16 mStatus;
    /* 81e */ u16 mUnk_81e;
} WMDataSharing;

// Indication block (0x44 bytes) handed to the indication callbacks.
typedef struct {
    /* 00 */ u16 id;
    /* 02 */ u16 mResultCode;
    /* 04 */ u16 mState;
    /* 06 */ u16 mPort;
    /* 08 */ u32 mRecvBuf;
    /* 0c */ u32 mData;
    /* 10 */ u16 mLength;
    /* 12 */ u16 mAid;
    /* 14 */ u8 mac[6];
    /* 1a */ u16 mSeqNo;
    /* 1c */ u32 mArg;
    /* 20 */ u16 mOwnIndex;
    /* 22 */ u16 mConnectedBitmap;
    /* 24 */ u8 mUnk_24[0x20];
} WMInd;

// Parameter block of command 7 (0x40 bytes, written back to memory before the command is sent).
typedef struct {
    /* 00 */ void *mUserGameInfo;
    /* 04 */ u16 mUserGameInfoLength;
    /* 06 */ u8 mUnk_06[6];
    /* 0c */ u16 mUnk_0c;
    /* 0e */ u16 mUnk_0e;
    /* 10 */ u16 mUnk_10;
    /* 12 */ u16 mUnk_12;
    /* 14 */ u16 mKsFlag;
    /* 16 */ u16 mUnk_16;
    /* 18 */ u16 mBeaconPeriod;
    /* 1a */ u8 mUnk_1a[0x18];
    /* 32 */ u16 mChannel;
    /* 34 */ u16 mParentMaxSize;
    /* 36 */ u16 mChildMaxSize;
} WMParentParam;

// Job queued for the worker thread; the queue is sorted by priority (lowest value first).
typedef struct WMTask WMTask;
struct WMTask {
    /* 00 */ WMTask *next;
    /* 04 */ u32 busy : 1;
    /* 04 */ u32 prio : 31;
    /* 08 */ u32 mRun;
    /* 0c */ void *mDone;
};

// The worker thread followed by its job queue and the job that ends it.
typedef struct {
    /* 00 */ OSThread thread;
    /* c0 */ WMTask *volatile queue;
    /* c4 */ WMTask exitTask;
} WMTaskThread;

// Command state: initialisation flag and work area, the queue of free message slots.
extern WMState gWmState;
extern OSMessageQueue bufMsgQ;

// Command transport (wm_command.c); the first stores the callback of command idx in the work area.
void WMi_SetCallbackTable(u32 id, WMCallback callback);
void *WmGetCommandBuffer4Arm7(void);
int WMi_SendCommand(u32 id, u16 paramNum, ...);
int WMi_SendCommandDirect(void *src, u32 len);
WMArm9Buf *WMi_GetSystemWork(void);
int WMi_CheckInitialized(void);
int WMi_CheckIdle(void);
int WMi_CheckStateEx(int paramNum, ...);

// Calls (wm_api.c)
u16 WM_GetAID(void);
u16 WM_GetConnectedAIDs(void);
int WM_SetPortCallback(u32 port, WMCallback callback, void *arg);
int WM_ReadStatus(void *statusBuf);
int WM_GetMPSendBufferSize(void);
int WM_GetMPReceiveBufferSize(void);
u32 WM_GetLinkLevel(void);
u16 WM_GetDispersionBeaconPeriod(void);
int WM_Reset(WMCallback callback);
int WM_End(WMCallback callback);
int WM_SetParentParameter(WMCallback callback, WMParentParam *pparaBuf);
int WmCheckParentParameter(WMParentParam *param);
int WMi_StartParentEx(WMCallback callback, BOOL powerSave);
int WM_StartParent(WMCallback callback);
int WM_EndParent(WMCallback callback);
int WM_StartConnectEx(WMCallback callback, u16 *pInfo, void *ssid, BOOL powerSave, u16 authMode);
int WM_Disconnect(WMCallback callback, u32 aid);
int WMi_StartMP(WMCallback cb, u32 recvBuf, int recvBufSize, u32 sendBuf, u16 sendBufSize, void *param);
int WM_StartMP(WMCallback cb, u32 recvBuf, u32 recvBufSize, u32 sendBuf, u16 sendBufSize, u16 mpFrequency);
int WM_SetMPDataToPortEx(WMCallback callback, void *arg, void *sendData, u16 size, u16 destBitmap, u16 port, u16 prio);
int WM_EndMP(WMCallback callback);
int WM_StartDataSharing(WMDataSharing *dsInfo, u16 port, u16 aidBitmap, u16 dataLength, BOOL doubleMode);
void WmDataSharingSetDataCallback(u16 *msg);
void WmDataSharingReceiveCallback_Parent(WMInd *ind);
void WmDataSharingReceiveCallback_Child(WMInd *ind);
int WM_EndDataSharing(WMDataSharing *dsInfo);
int WM_StepDataSharing(WMDataSharing *dsInfo, void *sendData, void *receiveData);
void WmDataSharingReceiveData(WMDataSharing *dsInfo, u32 aid, const void *data);
void WmDataSharingSendDataSet(WMDataSharing *dsInfo, int delayed);
u8 *WM_GetSharedDataAddress(WMDataSharing *dsInfo, u16 *receiveData, u32 aid);
u8 *WmGetSharedDataAddress(WMDataSharing *dsInfo, u32 aidBitmap, u8 *receiveBuf, u32 aid);
int WM_StartKeySharing(WMDataSharing *buf, u16 port);
int WM_EndKeySharing(WMDataSharing *buf);
int WM_SetWEPKey(WMCallback callback, u32 wepmode, void *wepkey);

// Worker thread (wm_worker.c)
void ReportMbEnded(void *arg);
int MBi_CallReset(void);
int MBi_OnReset(void);
int MBi_CommEnd(void);
void MB_EndToIdle(void);
void MBi_CheckWmErrcode(u32 code, u32 status);

// Worker task queue (wm_task.c)
BOOL MBi_IsTaskAvailable(void);
void MBi_SetTask(WMTask *task, u32 run, void *done, u32 prio);
void MBi_EndTaskThread(void *callback);

#ifdef __cplusplus
}
#endif
