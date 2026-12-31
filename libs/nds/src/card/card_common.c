#include <nitro/card.h>
#include <nitro/mi.h>
#include <nitro/os.h>
#include <nitro/pxi.h>
#include <nitro/init.h>

u32 gCardEnabled __attribute__((aligned(32)));
CARDiCommandArg gRequestBlock __attribute__((aligned(32)));
// Bytes of the CARDiCommon state.
u8 gAccessState[sizeof(CARDiCommon)];
// Stack of the card thread.
static u8 gCardThreadStack[0x400];

// Makes the worker thread run the task: sets its priority, CARDiCommon.mCurTh and CARDiCommon.mTaskFunc, sets the task
// bit of CARDiCommon.mFlag and wakes the thread.
void CARDi_SetTask(void (*task)(CARDiCommon *)) {
    CARDiCommon *common = (CARDiCommon *) gAccessState;
    OS_SetThreadPriority(&common->thread, common->priority);
    common->curThread = &common->thread;
    common->task = task;
    common->flags |= ACCESS_FLAG_TASK_PENDING;
    OS_WakeupThreadDirect(&common->thread);
}

#pragma optimize_for_size on
#pragma dont_inline on
// Takes the lock for the owner and target and adds one to CARDiCommon.mLockRef, waiting while another owner holds it.
// The same owner takes it again without waiting; a different target for that owner ends in OS_Terminate.
void CARDi_LockResource(u32 id, u32 target) {
    CARDiCommon *common = (CARDiCommon *) gAccessState;
    u32 e = OS_DisableInterrupts();
    if (common->owner == id) {
        if (common->lockTarget != target) {
            OS_Terminate();
        }
    } else {
        while (common->owner != CARD_OWNER_NONE) {
            OS_SleepThread(&common->lockQueue);
        }
        common->owner = id;
        common->lockTarget = target;
    }
    common->lockCount++;
    common->arg->result = 0;
    OS_RestoreInterrupts(e);
}
#pragma dont_inline reset
#pragma optimize_for_size reset

// Gives the lock back: subtracts one from CARDiCommon.mLockRef and, when it reaches 0, sets mLockOwner to -3 and wakes
// the waiting threads. A different owner, a count already 0 or a different target ends in OS_Terminate.
void CARDi_UnlockResource(u32 id, u32 target) {
    CARDiCommon *common = (CARDiCommon *) gAccessState;
    u32 e = OS_DisableInterrupts();
    u32 n;
    if (common->owner != id || common->lockCount == 0) {
        OS_Terminate();
    } else {
        if (common->lockTarget != target) {
            OS_Terminate();
        }
        n = common->lockCount - 1;
        common->lockCount = n;
        if (n == 0) {
            common->owner = CARD_OWNER_NONE;
            common->lockTarget = 0;
            OS_WakeupThread(&common->lockQueue);
        }
    }
    common->arg->result = 0;
    OS_RestoreInterrupts(e);
}

static inline BOOL IsBootType2(void) {
    return *(vu16 *) 0x27ffc40 == 2;
}

void CARDi_InitCommon(void) {
    CARDiCommon *common = (CARDiCommon *) gAccessState;
    common->owner = CARD_OWNER_NONE;
    common->lockCount = 0;
    common->lockTarget = 0;
    common->arg = &gRequestBlock;
    MI_CpuClearFast(&gRequestBlock, sizeof(gRequestBlock));
    DC_FlushRange(&gRequestBlock, 0x60);
    common->flush_threshold_ic = -1;
    common->flush_threshold_dc = -1;
    if (!IsBootType2()) {
        MI_CpuCopy8((void *) 0x27ffe00, (void *) 0x27ffa80, 0x160);
    }
    common->priority = 4;
    common->lockQueue.tail = 0;
    common->lockQueue.head = 0;
    common->queue.tail = 0;
    common->queue.head = 0;
    OS_CreateThread(&common->thread, CARDi_TaskThread, 0, &gCardThreadStack[0x400], 0x400, common->priority);
    OS_WakeupThreadDirect(&common->thread);
    PXI_SetFifoRecvCallback(CARD_PXI_TAG, CARDi_OnFifoRecv);
    if (IsBootType2()) {
        return;
    }
    CARD_Enable(1);
}

u32 CARD_IsEnabled(void) {
    return gCardEnabled;
}

// Ends in OS_Terminate unless card access is enabled.
void CARD_CheckEnabled(void) {
    if (CARD_IsEnabled() == 0) {
        OS_Terminate();
    }
}

// Sets the enable flag.
void CARD_Enable(u32 enable) {
    gCardEnabled = enable;
}

#pragma optimize_for_size on
#pragma dont_inline on
// Waits while a transfer is running. Returns 1 when CARDiCommandArg.mResult is 0.
int CARDi_WaitAsync(void) {
    CARDiCommon *common = (CARDiCommon *) gAccessState;
    u32 e = OS_DisableInterrupts();
    while (common->flags & ACCESS_FLAG_BUSY) {
        OS_SleepThread(&common->queue);
    }
    OS_RestoreInterrupts(e);
    return common->arg->result == 0;
}
#pragma dont_inline reset
#pragma optimize_for_size reset

// Returns 1 when no transfer is running.
int CARDi_TryWaitAsync(void) {
    return (((CARDiCommon *) gAccessState)->flags & ACCESS_FLAG_BUSY) == 0;
}

void CARD_LockRom(u16 lockId) {
    CARDi_LockResource(lockId, 1);
    OS_LockCard(lockId);
}

// Calls OS_UnlockCard, then gives the ROM target back.
void CARD_UnlockRom(u16 lockId) {
    OS_UnlockCard(lockId);
    CARDi_UnlockResource(lockId, 1);
}

// Takes the backup target for the lock id.
void CARD_LockBackup(u32 lockId) {
    CARDi_LockResource(lockId, 2);
}

// Gives the backup target back.
void CARD_UnlockBackup(u32 lockId) {
// Returns 1 when no transfer is running.
    if (!CARD_TryWaitBackupAsync()) {
        CARD_WaitBackupAsync();
    }
    CARDi_UnlockResource(lockId, 2);
}

void CARDi_IdentifyBackupCore(s32 id) {
    CARDiCommandArg *commandArg = ((CARDiCommon *) gAccessState)->arg;
    u32 size;
    u32 type;
    u32 variant;
    MI_CpuFill8(&commandArg->mTotalSize, 0, 0x48);
    commandArg->id = id;
    commandArg->mSupportedRequests = 0x203f;
    if (id == 0) {
        return;
    }
    size = 1 << ((id >> 8) & 0xff);
    type = id & 0xff;
    variant = (id >> 16) & 0xff;
    commandArg->mTotalSize = size;
    commandArg->mInitialStatus = 0xff;
    if (type == 1) {
        switch (size) {
            case 0x200:
                commandArg->mPageSize = 0x10;
                commandArg->mAddressBytes = 1;
                commandArg->mPageProgramTime = 5;
                commandArg->mInitialStatus = 0xf0;
                break;
            case 0x2000:
                commandArg->mPageSize = 0x20;
                commandArg->mAddressBytes = 2;
                commandArg->mPageProgramTime = 5;
                commandArg->mInitialStatus = 0;
                break;
            case 0x10000:
                commandArg->mPageSize = 0x80;
                commandArg->mAddressBytes = 2;
                commandArg->mPageProgramTime = 10;
                commandArg->mInitialStatus = 0;
                break;
            case 0x20000:
                commandArg->mPageSize = 0x100;
                commandArg->mAddressBytes = 3;
                commandArg->mPageProgramTime = 5;
                commandArg->mInitialStatus = 0;
                break;
            default:
                goto fail;
        }
        commandArg->mSectSize = commandArg->mPageSize;
        commandArg->mSupportedRequests |= 0x40;
        commandArg->mSupportedRequests |= 0x4300;
        return;
    } else if (type == 2) {
        switch (size) {
            case 0x40000:
            case 0x80000:
            case 0x100000:
                commandArg->mPageWriteTime = 0x19;
                commandArg->mPageWriteTimeMax = 0x12c;
                commandArg->mUnk_50 = 0x12c;
                commandArg->mSectorEraseTime = 0x1388;
                commandArg->mSupportedRequests |= 0x480;
                break;
            case 0x200000:
                commandArg->mPageWriteTime = 0x17;
                commandArg->mPageWriteTimeMax = 0x12c;
                commandArg->mSectorEraseTime = 0x1f4;
                commandArg->mSectorEraseTimeMax = 0x1388;
                commandArg->mChipEraseTime = 10000;
                commandArg->mChipEraseTimeMax = 0xea60;
                commandArg->mInitialStatus = 0;
                commandArg->mSupportedRequests |= 0x80;
                commandArg->mSupportedRequests |= 0x5400;
                break;
            case 0x400000:
                commandArg->mSectorEraseTime = 0x258;
                commandArg->mSectorEraseTimeMax = 0xbb8;
                commandArg->mSubSectorEraseTime = 0x46;
                commandArg->mSubSectorEraseTimeMax = 0x96;
                commandArg->mChipEraseTime = 0x59d8;
                commandArg->mChipEraseTimeMax = 0xc3500;
                commandArg->mInitialStatus = 0;
                commandArg->mSubSectorSize = 0x1000;
                commandArg->mSupportedRequests |= 0x1000;
                commandArg->mSupportedRequests |= 0xc000;
                break;
            case 0x800000:
                if (variant == 0) {
                    commandArg->mSectorEraseTime = 0x3e8;
                    commandArg->mSectorEraseTimeMax = 0xbb8;
                    commandArg->mChipEraseTime = 0x109a0;
                    commandArg->mChipEraseTimeMax = 0x27100;
                    commandArg->mInitialStatus = 0;
                    commandArg->mSupportedRequests |= 0x1000;
                    commandArg->mSupportedRequests |= 0x4000;
                } else if (variant == 1) {
                    commandArg->mSectorEraseTime = 0x3e8;
                    commandArg->mSectorEraseTimeMax = 0xbb8;
                    commandArg->mChipEraseTime = 0x109a0;
                    commandArg->mChipEraseTimeMax = 0x27100;
                    commandArg->mInitialStatus = 0x84;
                    commandArg->mSupportedRequests |= 0x1000;
                    commandArg->mSupportedRequests |= 0x4000;
                }
                break;
            default:
                goto fail;
        }
        commandArg->mSectSize = 0x10000;
        commandArg->mPageSize = 0x100;
        commandArg->mAddressBytes = 3;
        commandArg->mPageProgramTime = 5;
        commandArg->mSupportedRequests |= 0xb40;
        return;
    } else if (type == 3) {
        if (size == 0x2000 || size == 0x8000) {
            commandArg->mPageSize = size;
            commandArg->mSectSize = size;
            commandArg->mAddressBytes = 2;
            commandArg->mInitialStatus = 0;
            commandArg->mSupportedRequests |= 0x40;
            commandArg->mSupportedRequests |= 0x4300;
            return;
        }
    }
fail:
    commandArg->mTotalSize = commandArg->id = 0;
    ((CARDiCommon *) gAccessState)->arg->result = 3;
}

// Runs a backup transfer in pieces of at most 0x100 bytes through CARDiCommon.mBackupCachePageBuf, as the worker task
// or directly on the calling thread. Stops early when a request fails or the stop bit is set, then ends the transfer
// and calls the callback.
void CARDi_RequestStreamCommandCore(CARDiCommon *common) {
    u32 mode;
    u32 chunk;
    u32 buf;
    u32 cmd;
    u32 len;
    u32 retry;
    u32 e;
    void *cbarg;
    void (*fn)(void *);
    cmd = common->cmd;
    mode = common->mode;
    retry = common->retry;
    chunk = 0x100;
    OSi_ReferSymbol(BuildInfo.mBackupTag);
    if (cmd == 0xb) {
        chunk = CARD_GetBackupSectorSize();
    } else if (cmd == 0xf) {
        chunk = ((CARDiCommon *) gAccessState)->arg->mSubSectorSize;
    }
    buf = (u32) common->buf;
    do {
        len = common->len;
        if (chunk < len) {
            len = chunk;
        }
        common->arg->len = len;
        if (common->flags & ACCESS_FLAG_STOP_REQUESTED) {
            common->flags &= ~ACCESS_FLAG_STOP_REQUESTED;
            common->arg->result = 7;
            break;
        }
        switch (mode) {
            case 0:
                DC_InvalidateRange((void *) buf, len);
                common->arg->src = common->src;
                common->arg->dst = buf;
                break;
            case 1:
            case 2:
                MI_CpuCopy8((void *) common->src, (void *) buf, len);
                DC_FlushRange((void *) buf, len);
                DC_WaitWriteBufferEmpty();
                common->arg->src = buf;
                common->arg->dst = common->dst;
                break;
            case 3:
                common->arg->src = common->src;
                common->arg->dst = common->dst;
                break;
        }
        if (!CARDi_Request(common, cmd, retry)) {
            break;
        }
        if (mode == 2) {
            if (!CARDi_Request(common, 9, 1)) {
                break;
            }
        } else if (mode == 0) {
            MI_CpuCopy8((void *) buf, (void *) common->dst, len);
        }
        common->src += len;
        common->dst += len;
        common->len -= len;
    } while (common->len != 0);
    fn = common->callback;
    cbarg = common->cbArg;
    e = OS_DisableInterrupts();
    common->flags &= ~(ACCESS_FLAG_BUSY | ACCESS_FLAG_TASK_PENDING | ACCESS_FLAG_STOP_REQUESTED);
    OS_WakeupThread(&common->queue);
    if (common->flags & ACCESS_FLAG_WAKE_WORKER) {
        OS_WakeupThreadDirect(&common->thread);
    }
    OS_RestoreInterrupts(e);
    if (fn) {
        fn(cbarg);
    }
}

// Starts a backup transfer of the given source, destination and length. Waits for the previous transfer first. The
// game always passes isAsync 1, which queues CARDi_RequestStreamCommandCore on the worker thread.
int CARDi_RequestStreamCommand(u32 src, void *dst, u32 len, void (*cb)(void *), void *cbarg, int async, u32 cmd,
                               u32 retry, u32 mode) {
    CARDiCommon *common = (CARDiCommon *) gAccessState;
    u32 e;
    OSi_ReferSymbol(BuildInfo.mBackupTag);
    e = OS_DisableInterrupts();
    while (common->flags & ACCESS_FLAG_BUSY) {
        OS_SleepThread(&common->queue);
    }
    common->flags |= ACCESS_FLAG_BUSY;
    common->callback = cb;
    common->cbArg = cbarg;
    OS_RestoreInterrupts(e);
    common->src = src;
    common->dst = (u32) dst;
    common->len = len;
    common->cmd = cmd;
    common->retry = retry;
    common->mode = mode;
    if (async) {
        CARDi_SetTask(CARDi_RequestStreamCommandCore);
        return 1;
    }
    ((CARDiCommon *) gAccessState)->curThread = OSi_ThreadInfo.current;
    CARDi_RequestStreamCommandCore(common);
    return common->arg->result == 0;
}

u32 CARD_GetBackupSectorSize(void) {
    return ((CARDiCommon *) gAccessState)->arg->mSectSize;
}

// Sets the backup type, sends the identify request, then reads one byte of the backup. Returns 1 when
// CARDiCommandArg.mResult is 0. A type of 0 ends in OS_Terminate.
int CARD_IdentifyBackup(u32 type) {
    CARDiCommon *common = (CARDiCommon *) gAccessState;
    u32 enabled;
    u32 enabledAfter;
    void *arg;
    void (*fn)(void *);
    OSi_ReferSymbol(BuildInfo.mBackupTag);
    if (type == 0) {
        OS_Terminate();
    }
    CARD_CheckEnabled();
    enabled = OS_DisableInterrupts();
    while (common->flags & ACCESS_FLAG_BUSY) {
        OS_SleepThread(&common->queue);
    }
    common->flags |= ACCESS_FLAG_BUSY;
    common->callback = NULL;
    common->cbArg = NULL;
    OS_RestoreInterrupts(enabled);
    CARDi_IdentifyBackupCore(type);
    ((CARDiCommon *) gAccessState)->curThread = OSi_ThreadInfo.current;
    CARDi_Request(common, 2, 1);
    common->arg->src = 0;
    common->arg->dst = (u32) common->buf;
    common->arg->len = 1;
    CARDi_Request(common, 6, 1);
    fn = common->callback;
    arg = common->cbArg;
    enabledAfter = OS_DisableInterrupts();
    common->flags &= ~(ACCESS_FLAG_BUSY | ACCESS_FLAG_TASK_PENDING | ACCESS_FLAG_STOP_REQUESTED);
    OS_WakeupThread(&common->queue);
    if (common->flags & ACCESS_FLAG_WAKE_WORKER) {
        OS_WakeupThreadDirect(&common->thread);
    }
    OS_RestoreInterrupts(enabledAfter);
    if (fn) {
        fn(arg);
    }
    return common->arg->result == 0;
}

// Waits for the running transfer to end. Returns 1 when CARDiCommandArg.mResult is 0.
int CARD_WaitBackupAsync(void) {
    return CARDi_WaitAsync();
}

int CARD_TryWaitBackupAsync(void) {
    return CARDi_TryWaitAsync();
}
