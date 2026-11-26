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

int CARDi_ReadFromCache(CARDRomStat *r) {
    CARDiCommon *c = (CARDiCommon *) data_020cc880;
    u32 page = *(vu32 *) &c->src & ~0x1ff;
    if (page == r->page) {
        u32 off = c->src - page;
        u32 n = 0x200 - off;
        if (n > c->len) {
            n = c->len;
        }
        MI_CpuCopy8(r->cache + off, (void *) c->dst, n);
        c->src += n;
        c->dst += n;
        c->len -= n;
    }
    return c->len != 0;
}

void CARDi_SetRomOp(u32 a, u32 b) {
    volatile u8 *p;
    while (*(vu32 *) 0x40001a4 & CARD_ROMCNT_BUSY) {
    }
    p = (volatile u8 *) 0x40001a1;
    p[0] = 0xc0;
    p[7] = a >> 24;
    p[8] = a >> 16;
    p[9] = a >> 8;
    p[10] = a;
    p[11] = b >> 24;
    p[12] = b >> 16;
    p[13] = b >> 8;
    p[14] = b;
}

void CARDi_SetCardDma(void) {
    CARDiCommon *c = (CARDiCommon *) data_020cc880;
    CARDRomStat *r = (CARDRomStat *) data_020ccec0;
    MIi_CardDmaCopy32(c->dma, (const void *) CARD_ROMDATA_ADDR, (void *) c->dst, 0x200);
    CARDi_SetRomOp((c->src >> 8) | 0xb7000000, c->src << 24);
    *(vu32 *) 0x40001a4 = r->ctrl;
}

void CARDi_OnReadCard(void) {
    CARDiCommon *c;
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
        void *arg;
        u32 e;
        OS_DisableIrqMask(CARD_IRQ_MASK);
        OS_ResetRequestIrqMask(CARD_IRQ_MASK);
        c = (CARDiCommon *) data_020cc880;
        CARDi_CheckPulledOutCore(CARDi_ReadRomIDCore());
        c->arg->result = 0;
        fn = c->callback;
        arg = c->cbArg;
        e = OS_DisableInterrupts();
        c->flags &= ~(CF_BUSY | CF_TASK | CF_CANCEL);
        OS_WakeupThread(&c->queue);
        if (c->flags & CF_TASKWAIT) {
            OS_WakeupThreadDirect(&c->thread);
        }
        OS_RestoreInterrupts(e);
        if (fn) {
            fn(arg);
        }
    } else {
        CARDi_SetCardDma();
    }
}

int CARDi_TryReadCardDma(CARDRomStat *r) {
    CARDiCommon *c = (CARDiCommon *) data_020cc880;
    u32 len = c->len;
    int ok = 0;
    int pageAligned = 0;
    int noTcm = 0;
    u32 dst = c->dst;
    u32 mis = dst & 0x1f;
    u32 dmaOk = 0;
    if (mis == 0) {
        dmaOk = c->dma <= 3;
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
        if (((c->src | len) & 0x1ff) == 0) {
            pageAligned = 1;
        }
    }
    if (pageAligned && len != 0) {
        ok = 1;
    }
    r->ctrl = (data_020644c8->romctrl & ~0x7000000) | 0xa1000000;
    if (ok) {
        u32 e;
        e = OS_DisableInterrupts();
        if (len < c->flush_threshold_ic) {
            IC_InvalidateRange((void *) dst, len);
        } else {
            IC_InvalidateAll();
        }
        if (len < c->flush_threshold_dc) {
            if (mis != 0) {
                dst -= mis;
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

void CARDi_ReadCard(CARDRomStat *r) {
    CARDiCommon *c = (CARDiCommon *) data_020cc880;
    u32 t;
    for (;;) {
        u32 page = c->src & ~0x1ff;
        u32 *dst;
        u32 st;
        u32 i;
        u32 n;
        if (page != c->src || ((u32) (dst = (u32 *) c->dst) & 3) || c->len < 0x200) {
            r->page = page;
            dst = (u32 *) r->cache;
        }
        CARDi_SetRomOp((page >> 8) | 0xb7000000, page << 24);
        i = 0;
        *(vu32 *) 0x40001a4 = r->ctrl;
        n = 0;
        do {
            st = *(vu32 *) 0x40001a4;
            if (st & CARD_ROMCNT_DATA_READY) {
                u32 w = *(vu32 *) CARD_ROMDATA_ADDR;
                if (n < 0x200) {
                    dst[i] = w;
                    n += 4;
                    i++;
                }
            }
        } while (st & CARD_ROMCNT_BUSY);
        if ((u32) dst == c->dst) {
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
            if (!CARDi_ReadFromCache(r)) {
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

void CARDi_ReadRomSyncCore(CARDiCommon *unused) {
    CARDiCommon *c;
    CARDRomStat *r = (CARDRomStat *) data_020ccec0;
    void (*fn)(void *);
    void *arg;
    u32 e;
    if (CARDi_ReadFromCache(r)) {
        r->func(r);
    }
    c = (CARDiCommon *) data_020cc880;
    CARDi_CheckPulledOutCore(CARDi_ReadRomIDCore());
    c->arg->result = 0;
    fn = c->callback;
    arg = c->cbArg;
    e = OS_DisableInterrupts();
    c->flags &= ~(CF_BUSY | CF_TASK | CF_CANCEL);
    OS_WakeupThread(&c->queue);
    if (c->flags & CF_TASKWAIT) {
        OS_WakeupThreadDirect(&c->thread);
    }
    OS_RestoreInterrupts(e);
    if (fn) {
        fn(arg);
    }
}

#pragma optimize_for_size on
void CARDi_ReadRom(u32 dma, u32 src, void *dst, u32 len, void (*cb)(void *), void *cbarg, int async) {
    CARDRomStat *r = (CARDRomStat *) data_020ccec0;
    CARDiCommon *c = (CARDiCommon *) data_020cc880;
    u32 e;
    CARD_CheckEnabled();
    e = OS_DisableInterrupts();
    while (c->flags & CF_BUSY) {
        OS_SleepThread(&c->queue);
    }
    c->flags |= CF_BUSY;
    c->callback = cb;
    c->cbArg = cbarg;
    OS_RestoreInterrupts(e);
    c->dma = dma;
    c->dst = (u32) dst;
    c->src = src + *(u32 *) data_020ccea0;
    c->len = len;
    if (dma <= 3) {
        MI_StopDma(dma);
    }
    if (CARDi_TryReadCardDma(r)) {
        if (async) {
            return;
        }
        CARD_WaitRomAsync();
        return;
    }
    if (async) {
        CARDi_SetTask(CARDi_ReadRomSyncCore);
        return;
    }
    c->curThread = data_020ca730.current;
    CARDi_ReadRomSyncCore(c);
}

#pragma optimize_for_size reset

void CARD_Init(void) {
    CARDiCommon *c = (CARDiCommon *) data_020cc880;
    if (c->flags != 0) {
        return;
    }
    c->flags = CF_READY;
    c->len = 0;
    c->dst = 0;
    c->src = 0;
    c->dma = -1;
    c->callback = NULL;
    c->cbArg = NULL;
    *(u32 *) data_020ccea0 = 0;
    CARDi_InitCommon();
    ((CARDRomStat *) (data_020ccea0 + sizeof data_020ccea0))->func = CARDi_GetRomAccessor();
    CARD_InitPulledOutCallback();
}

int CARD_WaitRomAsync(void) {
    return CARDi_WaitAsync();
}

void (*CARDi_GetRomAccessor(void))(CARDRomStat *) {
    return CARDi_ReadCard;
}
