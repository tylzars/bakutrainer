#include <nitro/os.h>
#include <nitro/mi.h>
#include <nitro/pxi.h>
#include <nitro/math.h>
#include <nitro/wm.h>

typedef struct {
    /* 000 */ u8 mUnk_000[0x508];
    /* 508 */ WMCallback mWirelessCallback;
    /* 50c */ u8 mUnk_50c[1];
    /* 50d */ u8 mMbIsStarted;
    /* 50e */ u8 mUnk_50e[0xe];
    /* 51c */ void (*mCallback)(u32 code, void *arg);
    /* 520 */ u8 mUnk_520[6];
    /* 526 */ u16 mEndStarted;
    /* 528 */ u8 mUnk_528[0xbc];
    /* 5e4 */ u32 mRepeatScan;
} WMWorkerState;

typedef struct {
    /* 0000 */ u8 mUnk_0000[0x1316];
    /* 1316 */ u16 mIsMbInitialized;
    /* 1318 */ u8 mUnk_1318[8];
    /* 1320 */ u32 mIsStartedEx;
} WMWorkerShared;

typedef struct {
    /* 00 */ u32 mUnk_00;
    /* 04 */ u32 mUnk_04;
    /* 08 */ WMWorkerState *state;
    /* 0c */ WMWorkerShared *shared;
    /* 10 */ u8 mUnk_10[0x30];
} WMWorkerLink;

WMWorkerLink gWorkerLink;

void ReportMbEnded(void *arg) {
    gWorkerLink.state->mMbIsStarted = 0;
    gWorkerLink.shared->mIsMbInitialized = 0;
    if (gWorkerLink.state->mCallback != 0) {
        gWorkerLink.state->mCallback(0x11, arg);
    }
}

int MBi_CallReset(void) {
    int r = WM_Reset(gWorkerLink.state->mWirelessCallback);
    MBi_CheckWmErrcode(1, r);
    if (r == 2) {
        r = 0;
    }
    return r;
}

int MBi_OnReset(void) {
    return MBi_CallReset();
}

int MBi_CommEnd(void) {
    int r = 1;
    u32 e = OS_DisableInterrupts();
    if (gWorkerLink.state->mMbIsStarted == 0) {
        ReportMbEnded(0);
    } else if (gWorkerLink.state->mEndStarted == 0) {
        gWorkerLink.state->mRepeatScan = 0;
        gWorkerLink.state->mEndStarted = r;
        if (MBi_IsTaskAvailable()) {
            MBi_EndTaskThread(MBi_OnReset);
            r = 0;
        } else {
            r = MBi_CallReset();
        }
    }
    OS_RestoreInterrupts(e);
    return r;
}

void MB_EndToIdle(void) {
    u32 e = OS_DisableInterrupts();
    if (gWorkerLink.shared->mIsStartedEx == 0) {
        OS_Terminate();
    }
    MBi_CommEnd();
    OS_RestoreInterrupts(e);
}

void MBi_CheckWmErrcode(u32 code, u32 status) {
    struct {
        u16 code;
        u16 status;
    } report;
    if (status == 2 || status == 0) {
        return;
    }
    report.code = code;
    report.status = status;
    gWorkerLink.state->mCallback(0xff, &report);
}
