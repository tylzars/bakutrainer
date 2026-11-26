#include <nitro/card.h>
#include <nitro/mi.h>
#include <nitro/os.h>
#include <nitro/pxi.h>
#include <nitro/init.h>

u32 data_020cc800 __attribute__((aligned(32)));
CARDiCommandArg data_020cc820 __attribute__((aligned(32)));
// Bytes of the CARDiCommon state.
u8 data_020cc880[sizeof(CARDiCommon)];
// Stack of the card thread.
static u8 data_020ccaa0[0x400];

void CARDi_SetTask(void (*task)(CARDiCommon *)) {
    CARDiCommon *c = (CARDiCommon *) data_020cc880;
    OS_SetThreadPriority(&c->thread, c->priority);
    c->curThread = &c->thread;
    c->task = task;
    c->flags |= CF_TASK;
    OS_WakeupThreadDirect(&c->thread);
}

#pragma optimize_for_size on
#pragma dont_inline on
void CARDi_LockResource(u32 id, u32 type) {
    CARDiCommon *c = (CARDiCommon *) data_020cc880;
    u32 e = OS_DisableInterrupts();
    if (c->owner == id) {
        if (c->lockTarget != type) {
            OS_Terminate();
        }
    } else {
        while (c->owner != CARD_OWNER_NONE) {
            OS_SleepThread(&c->lockQueue);
        }
        c->owner = id;
        c->lockTarget = type;
    }
    c->lockCount++;
    c->arg->result = 0;
    OS_RestoreInterrupts(e);
}
#pragma dont_inline reset
#pragma optimize_for_size reset

void CARDi_UnlockResource(u32 id, u32 type) {
    CARDiCommon *c = (CARDiCommon *) data_020cc880;
    u32 e = OS_DisableInterrupts();
    u32 n;
    if (c->owner != id || c->lockCount == 0) {
        OS_Terminate();
    } else {
        if (c->lockTarget != type) {
            OS_Terminate();
        }
        n = c->lockCount - 1;
        c->lockCount = n;
        if (n == 0) {
            c->owner = CARD_OWNER_NONE;
            c->lockTarget = 0;
            OS_WakeupThread(&c->lockQueue);
        }
    }
    c->arg->result = 0;
    OS_RestoreInterrupts(e);
}

static inline BOOL IsBootType2(void) {
    return *(vu16 *) 0x27ffc40 == 2;
}

void CARDi_InitCommon(void) {
    CARDiCommon *c = (CARDiCommon *) data_020cc880;
    c->owner = CARD_OWNER_NONE;
    c->lockCount = 0;
    c->lockTarget = 0;
    c->arg = &data_020cc820;
    MI_CpuClearFast(&data_020cc820, 0x60);
    DC_FlushRange(&data_020cc820, 0x60);
    c->flush_threshold_ic = -1;
    c->flush_threshold_dc = -1;
    if (!IsBootType2()) {
        MI_CpuCopy8((void *) 0x27ffe00, (void *) 0x27ffa80, 0x160);
    }
    c->priority = 4;
    c->lockQueue.tail = 0;
    c->lockQueue.head = 0;
    c->queue.tail = 0;
    c->queue.head = 0;
    OS_CreateThread(&c->thread, CARDi_TaskThread, 0, &data_020ccaa0[0x400], 0x400, c->priority);
    OS_WakeupThreadDirect(&c->thread);
    PXI_SetFifoRecvCallback(CARD_PXI_TAG, CARDi_OnFifoRecv);
    if (IsBootType2()) {
        return;
    }
    CARD_Enable(1);
}

u32 CARD_IsEnabled(void) {
    return data_020cc800;
}

void CARD_CheckEnabled(void) {
    if (CARD_IsEnabled() == 0) {
        OS_Terminate();
    }
}

void CARD_Enable(u32 v) {
    data_020cc800 = v;
}

#pragma optimize_for_size on
#pragma dont_inline on
int CARDi_WaitAsync(void) {
    CARDiCommon *c = (CARDiCommon *) data_020cc880;
    u32 e = OS_DisableInterrupts();
    while (c->flags & CF_BUSY) {
        OS_SleepThread(&c->queue);
    }
    OS_RestoreInterrupts(e);
    return c->arg->result == 0;
}
#pragma dont_inline reset
#pragma optimize_for_size reset

int CARDi_TryWaitAsync(void) {
    return (((CARDiCommon *) data_020cc880)->flags & CF_BUSY) == 0;
}

void CARD_LockRom(u16 id) {
    CARDi_LockResource(id, 1);
    OS_LockCard(id);
}

void CARD_UnlockRom(u16 id) {
    OS_UnlockCard(id);
    CARDi_UnlockResource(id, 1);
}

void CARD_LockBackup(u32 id) {
    CARDi_LockResource(id, 2);
}

void CARD_UnlockBackup(u32 id) {
    if (!CARD_TryWaitBackupAsync()) {
        CARD_WaitBackupAsync();
    }
    CARDi_UnlockResource(id, 2);
}

void CARDi_IdentifyBackupCore(s32 id) {
    CARDiCommandArg *a = ((CARDiCommon *) data_020cc880)->arg;
    u32 size;
    u32 type;
    u32 variant;
    MI_CpuFill8(&a->mUnk_18, 0, 0x48);
    a->id = id;
    a->mUnk_58 = 0x203f;
    if (id == 0) {
        return;
    }
    size = 1 << ((id >> 8) & 0xff);
    type = id & 0xff;
    variant = (id >> 16) & 0xff;
    a->mUnk_18 = size;
    a->mUnk_54 = 0xff;
    if (type == 1) {
        switch (size) {
            case 0x200:
                a->mUnk_24 = 0x10;
                a->mUnk_28 = 1;
                a->mUnk_2c = 5;
                a->mUnk_54 = 0xf0;
                break;
            case 0x2000:
                a->mUnk_24 = 0x20;
                a->mUnk_28 = 2;
                a->mUnk_2c = 5;
                a->mUnk_54 = 0;
                break;
            case 0x10000:
                a->mUnk_24 = 0x80;
                a->mUnk_28 = 2;
                a->mUnk_2c = 10;
                a->mUnk_54 = 0;
                break;
            case 0x20000:
                a->mUnk_24 = 0x100;
                a->mUnk_28 = 3;
                a->mUnk_2c = 5;
                a->mUnk_54 = 0;
                break;
            default:
                goto fail;
        }
        a->mUnk_1c = a->mUnk_24;
        a->mUnk_58 |= 0x40;
        a->mUnk_58 |= 0x4300;
        return;
    } else if (type == 2) {
        switch (size) {
            case 0x40000:
            case 0x80000:
            case 0x100000:
                a->mUnk_30 = 0x19;
                a->mUnk_34 = 0x12c;
                a->mUnk_50 = 0x12c;
                a->mUnk_40 = 0x1388;
                a->mUnk_58 |= 0x480;
                break;
            case 0x200000:
                a->mUnk_30 = 0x17;
                a->mUnk_34 = 0x12c;
                a->mUnk_40 = 0x1f4;
                a->mUnk_44 = 0x1388;
                a->mUnk_38 = 10000;
                a->mUnk_3c = 0xea60;
                a->mUnk_54 = 0;
                a->mUnk_58 |= 0x80;
                a->mUnk_58 |= 0x5400;
                break;
            case 0x400000:
                a->mUnk_40 = 0x258;
                a->mUnk_44 = 0xbb8;
                a->mUnk_48 = 0x46;
                a->mUnk_4c = 0x96;
                a->mUnk_38 = 0x59d8;
                a->mUnk_3c = 0xc3500;
                a->mUnk_54 = 0;
                a->mUnk_20 = 0x1000;
                a->mUnk_58 |= 0x1000;
                a->mUnk_58 |= 0xc000;
                break;
            case 0x800000:
                if (variant == 0) {
                    a->mUnk_40 = 0x3e8;
                    a->mUnk_44 = 0xbb8;
                    a->mUnk_38 = 0x109a0;
                    a->mUnk_3c = 0x27100;
                    a->mUnk_54 = 0;
                    a->mUnk_58 |= 0x1000;
                    a->mUnk_58 |= 0x4000;
                } else if (variant == 1) {
                    a->mUnk_40 = 0x3e8;
                    a->mUnk_44 = 0xbb8;
                    a->mUnk_38 = 0x109a0;
                    a->mUnk_3c = 0x27100;
                    a->mUnk_54 = 0x84;
                    a->mUnk_58 |= 0x1000;
                    a->mUnk_58 |= 0x4000;
                }
                break;
            default:
                goto fail;
        }
        a->mUnk_1c = 0x10000;
        a->mUnk_24 = 0x100;
        a->mUnk_28 = 3;
        a->mUnk_2c = 5;
        a->mUnk_58 |= 0xb40;
        return;
    } else if (type == 3) {
        if (size == 0x2000 || size == 0x8000) {
            a->mUnk_24 = size;
            a->mUnk_1c = size;
            a->mUnk_28 = 2;
            a->mUnk_54 = 0;
            a->mUnk_58 |= 0x40;
            a->mUnk_58 |= 0x4300;
            return;
        }
    }
fail:
    a->mUnk_18 = a->id = 0;
    ((CARDiCommon *) data_020cc880)->arg->result = 3;
}

void CARDi_RequestStreamCommandCore(CARDiCommon *c) {
    u32 mode;
    u32 chunk;
    u32 buf;
    u32 cmd;
    u32 len;
    u32 retry;
    u32 e;
    void *cbarg;
    void (*fn)(void *);
    cmd = c->cmd;
    mode = c->mode;
    retry = c->retry;
    chunk = 0x100;
    OSi_ReferSymbol(BuildInfo.mBackupTag);
    if (cmd == 0xb) {
        chunk = CARD_GetBackupSectorSize();
    } else if (cmd == 0xf) {
        chunk = ((CARDiCommon *) data_020cc880)->arg->mUnk_20;
    }
    buf = (u32) c->buf;
    do {
        len = c->len;
        if (chunk < len) {
            len = chunk;
        }
        c->arg->len = len;
        if (c->flags & CF_CANCEL) {
            c->flags &= ~CF_CANCEL;
            c->arg->result = 7;
            break;
        }
        switch (mode) {
            case 0:
                DC_InvalidateRange((void *) buf, len);
                c->arg->src = c->src;
                c->arg->dst = buf;
                break;
            case 1:
            case 2:
                MI_CpuCopy8((void *) c->src, (void *) buf, len);
                DC_FlushRange((void *) buf, len);
                DC_WaitWriteBufferEmpty();
                c->arg->src = buf;
                c->arg->dst = c->dst;
                break;
            case 3:
                c->arg->src = c->src;
                c->arg->dst = c->dst;
                break;
        }
        if (!CARDi_Request(c, cmd, retry)) {
            break;
        }
        if (mode == 2) {
            if (!CARDi_Request(c, 9, 1)) {
                break;
            }
        } else if (mode == 0) {
            MI_CpuCopy8((void *) buf, (void *) c->dst, len);
        }
        c->src += len;
        c->dst += len;
        c->len -= len;
    } while (c->len != 0);
    fn = c->callback;
    cbarg = c->cbArg;
    e = OS_DisableInterrupts();
    c->flags &= ~(CF_BUSY | CF_TASK | CF_CANCEL);
    OS_WakeupThread(&c->queue);
    if (c->flags & CF_TASKWAIT) {
        OS_WakeupThreadDirect(&c->thread);
    }
    OS_RestoreInterrupts(e);
    if (fn) {
        fn(cbarg);
    }
}

int CARDi_RequestStreamCommand(u32 src, void *dst, u32 len, void (*cb)(void *), void *cbarg, int async, u32 cmd,
                               u32 retry, u32 mode) {
    CARDiCommon *c = (CARDiCommon *) data_020cc880;
    u32 e;
    OSi_ReferSymbol(BuildInfo.mBackupTag);
    e = OS_DisableInterrupts();
    while (c->flags & CF_BUSY) {
        OS_SleepThread(&c->queue);
    }
    c->flags |= CF_BUSY;
    c->callback = cb;
    c->cbArg = cbarg;
    OS_RestoreInterrupts(e);
    c->src = src;
    c->dst = (u32) dst;
    c->len = len;
    c->cmd = cmd;
    c->retry = retry;
    c->mode = mode;
    if (async) {
        CARDi_SetTask(CARDi_RequestStreamCommandCore);
        return 1;
    }
    ((CARDiCommon *) data_020cc880)->curThread = data_020ca730.current;
    CARDi_RequestStreamCommandCore(c);
    return c->arg->result == 0;
}

u32 CARD_GetBackupSectorSize(void) {
    return ((CARDiCommon *) data_020cc880)->arg->mUnk_1c;
}

int CARD_IdentifyBackup(u32 id) {
    CARDiCommon *c = (CARDiCommon *) data_020cc880;
    u32 e;
    u32 e2;
    void *arg;
    void (*fn)(void *);
    OSi_ReferSymbol(BuildInfo.mBackupTag);
    if (id == 0) {
        OS_Terminate();
    }
    CARD_CheckEnabled();
    e = OS_DisableInterrupts();
    while (c->flags & CF_BUSY) {
        OS_SleepThread(&c->queue);
    }
    c->flags |= CF_BUSY;
    c->callback = NULL;
    c->cbArg = NULL;
    OS_RestoreInterrupts(e);
    CARDi_IdentifyBackupCore(id);
    ((CARDiCommon *) data_020cc880)->curThread = data_020ca730.current;
    CARDi_Request(c, 2, 1);
    c->arg->src = 0;
    c->arg->dst = (u32) c->buf;
    c->arg->len = 1;
    CARDi_Request(c, 6, 1);
    fn = c->callback;
    arg = c->cbArg;
    e2 = OS_DisableInterrupts();
    c->flags &= ~(CF_BUSY | CF_TASK | CF_CANCEL);
    OS_WakeupThread(&c->queue);
    if (c->flags & CF_TASKWAIT) {
        OS_WakeupThreadDirect(&c->thread);
    }
    OS_RestoreInterrupts(e2);
    if (fn) {
        fn(arg);
    }
    return c->arg->result == 0;
}

int CARD_WaitBackupAsync(void) {
    return CARDi_WaitAsync();
}

int CARD_TryWaitBackupAsync(void) {
    return CARDi_TryWaitAsync();
}
