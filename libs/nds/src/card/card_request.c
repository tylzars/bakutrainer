#include <nitro/card.h>
#include <nitro/os.h>
#include <nitro/pxi.h>

// Tag 11 callback: when a reply arrives with err not 0, clears the request bit of CARDiCommon.mFlag and wakes
// CARDiCommon.mCurTh.
void CARDi_OnFifoRecv(int tag, u32 data, BOOL err) {
    CARDiCommon *common;
    if (tag != CARD_PXI_TAG) {
        return;
    }
    if (err == 0) {
        return;
    }
    common = (CARDiCommon *) data_020cc880;
    common->flags &= ~ACCESS_FLAG_REQUEST_PENDING;
    OS_WakeupThreadDirect(common->curThread);
}

// Worker thread: sleeps until CARDiCommon.mFlag has the task bit, then runs CARDiCommon.mTaskFunc.
void CARDi_TaskThread(void *arg) {
    CARDiCommon *common = (CARDiCommon *) data_020cc880;
    for (;;) {
        u32 e = OS_DisableInterrupts();
        while (!(common->flags & ACCESS_FLAG_TASK_PENDING)) {
            OS_SleepThread(NULL);
        }
        OS_RestoreInterrupts(e);
        common->task(common);
    }
}

// Sends a request on tag 11 and waits for the reply, trying again while the result is 4 and retryCount allows (at most
// retryCount sends in all). The first call sends the init request with the address of CARDiCommon.mCmd. Returns 1 when
// CARDiCommandArg.mResult is 0.
int CARDi_Request(CARDiCommon *common, u32 reqType, int tries) {
    u32 enabled;
    if (!(common->flags & ACCESS_FLAG_REQUEST_SETUP_STARTED)) {
        common->flags |= ACCESS_FLAG_REQUEST_SETUP_STARTED;
        if (!PXI_IsCallbackReady(CARD_PXI_TAG, 1)) {
            do {
                OS_SpinWait(100);
            } while (!PXI_IsCallbackReady(CARD_PXI_TAG, 1));
        }
        CARDi_Request(common, 0, 1);
    }
    DC_FlushRange(common->arg, 0x60);
    DC_WaitWriteBufferEmpty();
    for (;;) {
        common->command = reqType;
        common->flags |= ACCESS_FLAG_REQUEST_PENDING;
        while (PXI_SendWordByFifo(CARD_PXI_TAG, reqType, 1) < 0) {
        }
        if (reqType == 0) {
            CARDiCommandArg *a = common->arg;
            while (PXI_SendWordByFifo(CARD_PXI_TAG, (u32) a, 1) < 0) {
            }
        }
        enabled = OS_DisableInterrupts();
        while (common->flags & ACCESS_FLAG_REQUEST_PENDING) {
            OS_SleepThread(NULL);
        }
        OS_RestoreInterrupts(enabled);
        DC_InvalidateRange(common->arg, 0x60);
        if (common->arg->result != 4) {
            break;
        }
        if (--tries <= 0) {
            break;
        }
    }
    return common->arg->result == 0;
}
