#include <nitro/os.h>
#include <nitro/mi.h>
#include <nitro/pxi.h>
#include <nitro/svc.h>
#include <nitro/ctrdg.h>

extern vu16 data_04000300;

// The cartridge header as read into the buffer.
typedef struct {
    /* 00 */ u32 mUnk_00;
    /* 04 */ u8 mUnk_04[0x9c];
    /* a0 */ u8 mUnk_a0[0xc];
    /* ac */ u32 mUnk_ac;
    /* b0 */ u16 mUnk_b0;
    /* b2 */ u8 mUnk_b2[3];
    /* b5 */ u8 mUnk_b5[3];
    /* b8 */ u8 mUnk_b8[6];
    /* be */ u16 mUnk_be;
} CartHeader;

CTRDGWork data_020cdc00;
// The cartridge header as read from the slot (cache-line aligned for the DMA read).
CartHeader data_020cdc20 __attribute__((aligned(32)));
// Work of the cartridge thread: the thread, the pending request and the request buffer.
u32 data_020cdce0[0x3a];

void CTRDG_Init(void) {
    if (data_020cdc00.init != 0) {
        return;
    }
    data_020cdc00.init = 1;
    CTRDGi_InitCommon();
    data_020cdc00.mUnk_0c = 0;
    PXI_Init();
    while (!PXI_IsCallbackReady(0xd, 1)) {
    }
    PXI_SetFifoRecvCallback(0xd, CTRDGi_CallbackForInitModuleInfo);
    CTRDGi_InitModuleInfo();
    PXI_SetFifoRecvCallback(0xd, 0);
    PXI_SetFifoRecvCallback(0xd, CTRDGi_PulledOutCallback);
    data_020cdc00.cb = 0;
    CTRDGi_InitTaskThread(data_020cdce0);
    PXI_SetFifoRecvCallback(0x11, CTRDGi_CallbackForSetPhi);
    CTRDG_Enable(0);
}

void CTRDGi_InitModuleInfo(void) {
    CTRDGLockByProc procLock;
    CTRDGRomCycle timing;
    u32 savedIrqMask;
    u16 ime;
    s32 savedBit15;
    vu16 *reg;
    u16 imeold;
    if (data_020cdc00.mUnk_00 != 0) {
        return;
    }
    reg = &data_04000300;
    data_020cdc00.mUnk_00 = 1;
    if (!(*reg & 1)) {
        return;
    }
    savedIrqMask = OS_SetIrqMask(0x40000);
    ime = *(vu16 *) 0x04000208;
    *(vu16 *) 0x04000208 = 1;
    CTRDGi_LockByProcessor(gCartridgeWork.id, &procLock);
    savedBit15 = (REG_EXMEMCNT & 0x8000) >> 15;
    CTRDGi_ChangeLatestAccessCycle(&timing);
    REG_EXMEMCNT &= ~0x8000;
    DC_InvalidateRange((u8 *) &data_020cdc20 + 0x80, 0x40);
    MI_DmaCopy16(1, (void *) 0x8000080, (u8 *) &data_020cdc20 + 0x80, 0x40);
    REG_EXMEMCNT = (REG_EXMEMCNT & ~0x8000) | (savedBit15 << 15);
    CTRDGi_RestoreAccessCycle(&timing);
    CTRDGi_UnlockByProcessor(gCartridgeWork.id, &procLock);
    if (*(u8 *) 0x027fff9b == 0 && *(u8 *) 0x027fff9a != 0) {
    } else {
        int i;
        CartHeader *hdr = &data_020cdc20;
        CTRDGModuleInfo *idInfo = (CTRDGModuleInfo *) 0x027ffc30;
        idInfo->moduleID = hdr->mUnk_be;
        i = 0;
        while (i < 3) {
            idInfo->exLsiID[i] = hdr->mUnk_b5[i];
            i++;
        }
        idInfo->makerCode = hdr->mUnk_b0;
        idInfo->gameCode = hdr->mUnk_ac;
        *(u8 *) 0x027fff9b = CTRDG_IsExisting() != 0;
        *(u8 *) 0x027fff9a = 1;
    }
    MIi_CpuCopy32((void *) 0xffff0020, data_020cdc20.mUnk_04, 0x9c);
    DC_FlushAll();
    CTRDGi_SendtoPxi((((u32) &data_020cdc20 - 0x02000000) >> 5 << 6) | 1);
    while (gCartridgeWork.flag != 1) {
        WaitByLoop(1);
    }
    imeold = *(vu16 *) 0x04000208;
    *(vu16 *) 0x04000208 = ime;
    OS_SetIrqMask(savedIrqMask);
}

void CTRDGi_CallbackForInitModuleInfo(int tag, u32 data, BOOL err) {
    if ((data & 0x3f) == 1) {
        gCartridgeWork.flag = 1;
        return;
    }
    OS_Terminate();
}

void CTRDGi_PulledOutCallback(int tag, u32 data, BOOL err) {
    if ((data & 0x3f) == 0x11) {
        u32 r;
        if (data_020cdc00.mUnk_0c != 0) {
            return;
        }
        r = 0;
        if (data_020cdc00.cb) {
            r = data_020cdc00.cb();
        }
        if (r) {
            CTRDG_TerminateForPulledOut();
        }
        data_020cdc00.mUnk_0c = 1;
        return;
    }
    OS_Terminate();
}

void CTRDG_TerminateForPulledOut(void) {
    CTRDGi_SendtoPxi(2);
    OS_Terminate();
}

void CTRDGi_CallbackForSetPhi(int tag, u32 data, BOOL err) {
    data_020cdc00.mUnk_04 = 0;
}
