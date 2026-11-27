#include <nitro/card.h>
#include <nitro/mi.h>
#include <nitro/os.h>
#include <nitro/init.h>

#define CARD_ROMCNT_BUSY 0x80000000
#define CARD_ROMCNT_DATA_READY 0x800000
#define CARD_ROMDATA_ADDR 0x4100010

// 32 bytes whose first word is the offset added to every ROM read address; the request follows them.
u8 data_020ccea0[0x20];
// Bytes of the ROM read request, 32-byte aligned (the ROM read code keeps its address in a register across calls).
u8 data_020ccec0[sizeof(CARDRomStat)] __attribute__((aligned(32)));
CardHeader *data_020644c8 = (CardHeader *) 0x27ffe00;

// Copies from CARDRomStat.mCacheBuf to the destination when the buffered page is the one at CARDiCommon.mSrc. Returns 1
// while CARDiCommon.mLen is not 0.
int CARDi_ReadFromCache(CARDRomStat *romStat) {
    CARDiCommon *common = (CARDiCommon *) data_020cc880;
    u32 page = *(vu32 *) &common->src & ~0x1ff;
    if (page == romStat->page) {
        u32 off = common->src - page;
        u32 n = 0x200 - off;
        if (n > common->len) {
            n = common->len;
        }
        MI_CpuCopy8(romStat->cache + off, (void *) common->dst, n);
        common->src += n;
        common->dst += n;
        common->len -= n;
    }
    return common->len != 0;
}

// Waits for the card to be idle, then writes the 8 command bytes of a ROM operation, high byte first.
void CARDi_SetRomOp(u32 cmd1, u32 cmd2) {
    volatile u8 *p;
    while (*(vu32 *) 0x40001a4 & CARD_ROMCNT_BUSY) {
    }
    p = (volatile u8 *) 0x40001a1;
    p[0] = 0xc0;
    p[7] = cmd1 >> 24;
    p[8] = cmd1 >> 16;
    p[9] = cmd1 >> 8;
    p[10] = cmd1;
    p[11] = cmd2 >> 24;
    p[12] = cmd2 >> 16;
    p[13] = cmd2 >> 8;
    p[14] = cmd2;
}

// Starts a DMA of one ROM page into CARDiCommon.mDst and the read command for CARDiCommon.mSrc.
void CARDi_SetCardDma(void) {
    CARDiCommon *common = (CARDiCommon *) data_020cc880;
    CARDRomStat *r = (CARDRomStat *) data_020ccec0;
    MIi_CardDmaCopy32(common->dma, (const void *) CARD_ROMDATA_ADDR, (void *) common->dst, 0x200);
    CARDi_SetRomOp((common->src >> 8) | 0xb7000000, common->src << 24);
    *(vu32 *) 0x40001a4 = r->ctrl;
}

// Card DMA interrupt handler: advances one page, then starts the next page or finishes the transfer.
void CARDi_OnReadCard(void) {
    CARDiCommon *common;
    CARDiCommon *p;
    u32 more;
    MI_StopDma(((CARDiCommon *) data_020cc880)->dma);
    p = (CARDiCommon *) data_020cc880;
    p->src += 0x200;
    p->dst += 0x200;
    p->len -= 0x200;
    more = p->len != 0;
    if (!more) {
        void (*fn)(void *);
        void *callbackArg;
        u32 e;
        OS_DisableIrqMask(CARD_IRQ_MASK);
        OS_ResetRequestIrqMask(CARD_IRQ_MASK);
        common = (CARDiCommon *) data_020cc880;
        CARDi_CheckPulledOutCore(CARDi_ReadRomIDCore());
        common->arg->result = 0;
        fn = common->callback;
        callbackArg = common->cbArg;
        e = OS_DisableInterrupts();
        common->flags &= ~(ACCESS_FLAG_BUSY | ACCESS_FLAG_TASK_PENDING | ACCESS_FLAG_STOP_REQUESTED);
        OS_WakeupThread(&common->queue);
        if (common->flags & ACCESS_FLAG_WAKE_WORKER) {
            OS_WakeupThreadDirect(&common->thread);
        }
        OS_RestoreInterrupts(e);
        if (fn) {
            fn(callbackArg);
        }
    } else {
        CARDi_SetCardDma();
    }
}

// Starts a ROM read by DMA when the channel, alignment, destination and length allow it and returns 1; returns 0
// otherwise. Always sets CARDRomStat.mCtrl.
int CARDi_TryReadCardDma(CARDRomStat *romStat) {
    CARDiCommon *common = (CARDiCommon *) data_020cc880;
    u32 len = common->len;
    int ok = 0;
    int dmaAligned = 0;
    int noTcm = 0;
    u32 dst = common->dst;
    u32 misalign = dst & 0x1f;
    u32 dmaOk = 0;
    if (misalign == 0) {
        dmaOk = common->dma <= 3;
    }
    if (dmaOk) {
        u32 dtcm = OS_GetDTCMAddress();
        u32 tcm = 1;
        u32 inItcm = (dst + len > 0x1ff8000 && dst < 0x2000000);
        u32 end = dst + len;
        if (inItcm == 0) {
            if (dtcm >= end || dtcm + 0x4000 <= dst) {
                tcm = 0;
            }
        }
        if (tcm == 0) {
            noTcm = 1;
        }
    }
    if (noTcm) {
        if (((common->src | len) & 0x1ff) == 0) {
            dmaAligned = 1;
        }
    }
    if (dmaAligned && len != 0) {
        ok = 1;
    }
    romStat->ctrl = (data_020644c8->romctrl & ~0x7000000) | 0xa1000000;
    if (ok) {
        u32 e;
        e = OS_DisableInterrupts();
        if (len < common->flush_threshold_ic) {
            IC_InvalidateRange((void *) dst, len);
        } else {
            IC_InvalidateAll();
        }
        if (len < common->flush_threshold_dc) {
            if (misalign != 0) {
                dst -= misalign;
                DC_StoreRange((void *) dst, 0x20);
                DC_StoreRange((void *) (dst + len), 0x20);
                len += 0x20;
            }
            DC_InvalidateRange((void *) dst, len);
            DC_WaitWriteBufferEmpty();
        } else {
            DC_FlushAll();
        }
        OS_SetIrqFunction(CARD_IRQ_MASK, CARDi_OnReadCard);
        OS_ResetRequestIrqMask(CARD_IRQ_MASK);
        OS_EnableIrqMask(CARD_IRQ_MASK);
        OS_RestoreInterrupts(e);
        CARDi_SetCardDma();
    }
    return ok;
}

// Reads 0x200-byte ROM pages with the CPU, straight into the destination when it is aligned and big enough, otherwise
// through CARDRomStat.mCacheBuf.
void CARDi_ReadCard(CARDRomStat *romStat) {
    CARDiCommon *common = (CARDiCommon *) data_020cc880;
    u32 t;
    for (;;) {
        u32 page = common->src & ~0x1ff;
        u32 *dst;
        u32 st;
        u32 i;
        u32 n;
        if (page != common->src || ((u32) (dst = (u32 *) common->dst) & 3) || common->len < 0x200) {
            romStat->page = page;
            dst = (u32 *) romStat->cache;
        }
        CARDi_SetRomOp((page >> 8) | 0xb7000000, page << 24);
        i = 0;
        *(vu32 *) 0x40001a4 = romStat->ctrl;
        n = 0;
        do {
            st = *(vu32 *) 0x40001a4;
            if (st & CARD_ROMCNT_DATA_READY) {
                u32 data = *(vu32 *) CARD_ROMDATA_ADDR;
                if (n < 0x200) {
                    dst[i] = data;
                    n += 4;
                    i++;
                }
            }
        } while (st & CARD_ROMCNT_BUSY);
        if ((u32) dst == common->dst) {
            t = ((CARDiCommon *) data_020cc880)->src + 0x200;
            ((CARDiCommon *) data_020cc880)->src = t;
            t = ((CARDiCommon *) data_020cc880)->dst + 0x200;
            ((CARDiCommon *) data_020cc880)->dst = t;
            t = ((CARDiCommon *) data_020cc880)->len - 0x200;
            ((CARDiCommon *) data_020cc880)->len = t;
            if (t == 0) {
                break;
            }
        } else {
            if (!CARDi_ReadFromCache(romStat)) {
                return;
            }
        }
    }
}

u32 CARDi_ReadRomIDCore(void) {
    u32 ctrl;
    CARDi_SetRomOp(0xb8000000, 0);
    ctrl = (data_020644c8->romctrl & ~0x7000000) | 0xa7000000;
    *(vu32 *) 0x40001a4 = ctrl & ~0x1fff;
    while (!(*(vu32 *) 0x40001a4 & CARD_ROMCNT_DATA_READY)) {
    }
    return *(vu32 *) CARD_ROMDATA_ADDR;
}

// Finishes a ROM read the DMA path did not take: copies from the cached page, reads the rest through
// CARDRomStat.mReadFunc, then ends the transfer and calls the callback. Runs as the worker task or directly on the
// calling thread.
void CARDi_ReadRomSyncCore(CARDiCommon *taskCommon) {
    CARDiCommon *common;
    CARDRomStat *r = (CARDRomStat *) data_020ccec0;
    void (*fn)(void *);
    void *arg;
    u32 e;
    if (CARDi_ReadFromCache(r)) {
        r->func(r);
    }
    common = (CARDiCommon *) data_020cc880;
    CARDi_CheckPulledOutCore(CARDi_ReadRomIDCore());
    common->arg->result = 0;
    fn = common->callback;
    arg = common->cbArg;
    e = OS_DisableInterrupts();
    common->flags &= ~(ACCESS_FLAG_BUSY | ACCESS_FLAG_TASK_PENDING | ACCESS_FLAG_STOP_REQUESTED);
    OS_WakeupThread(&common->queue);
    if (common->flags & ACCESS_FLAG_WAKE_WORKER) {
        OS_WakeupThreadDirect(&common->thread);
    }
    OS_RestoreInterrupts(e);
    if (fn) {
        fn(arg);
    }
}

#pragma optimize_for_size on
// Starts a ROM read of the given channel, offset, destination and length. Waits for the previous transfer first and
// adds gRomBaseOffset to the offset. Reads by DMA when possible, otherwise on the worker thread or the calling thread.
void CARDi_ReadRom(u32 dma, u32 src, void *dst, u32 len, void (*cb)(void *), void *callbackArg, int isAsync) {
    CARDRomStat *r = (CARDRomStat *) data_020ccec0;
    CARDiCommon *common = (CARDiCommon *) data_020cc880;
    u32 savedInterrupts;
    CARD_CheckEnabled();
    savedInterrupts = OS_DisableInterrupts();
    while (common->flags & ACCESS_FLAG_BUSY) {
        OS_SleepThread(&common->queue);
    }
    common->flags |= ACCESS_FLAG_BUSY;
    common->callback = cb;
    common->cbArg = callbackArg;
    OS_RestoreInterrupts(savedInterrupts);
    common->dma = dma;
    common->dst = (u32) dst;
    common->src = src + *(u32 *) data_020ccea0;
    common->len = len;
    if (dma <= 3) {
        MI_StopDma(dma);
    }
    if (CARDi_TryReadCardDma(r)) {
        if (isAsync) {
            return;
        }
        CARD_WaitRomAsync();
        return;
    }
    if (isAsync) {
        CARDi_SetTask(CARDi_ReadRomSyncCore);
        return;
    }
    common->curThread = data_020ca730.current;
    CARDi_ReadRomSyncCore(common);
}

#pragma optimize_for_size reset

// Does nothing when CARDiCommon.mFlag is already set. Otherwise sets the initialized bit, resets mSrc, mDst, mLen,
// mDma, the callback and gRomBaseOffset, calls CARDi_InitCommon, stores the page reader in gRomReadState.mReadFunc and
// installs the pull-out callback.
void CARD_Init(void) {
    CARDiCommon *common = (CARDiCommon *) data_020cc880;
    if (common->flags != 0) {
        return;
    }
    common->flags = ACCESS_FLAG_INITIALIZED;
    common->len = 0;
    common->dst = 0;
    common->src = 0;
    common->dma = -1;
    common->callback = NULL;
    common->cbArg = NULL;
    *(u32 *) data_020ccea0 = 0;
    CARDi_InitCommon();
    ((CARDRomStat *) (data_020ccea0 + sizeof data_020ccea0))->func = CARDi_GetRomAccessor();
    CARD_InitPulledOutCallback();
}

// Waits for the running transfer to end. Returns 1 when CARDiCommandArg.mResult is 0.
int CARD_WaitRomAsync(void) {
    return CARDi_WaitAsync();
}

void (*CARDi_GetRomAccessor(void))(CARDRomStat *) {
    return CARDi_ReadCard;
}
