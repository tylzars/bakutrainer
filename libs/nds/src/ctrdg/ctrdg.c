#include <nitro/os.h>
#include <nitro/mi.h>
#include <nitro/pxi.h>
#include <nitro/svc.h>
#include <nitro/ctrdg.h>

// The cartridge header as read into the buffer.
typedef struct {
    /* 00 */ u32 mUnk_00;
    /* 04 */ u8 mBiosBytes[0x9c];
    /* a0 */ u8 mUnk_a0[0xc];
    /* ac */ u32 mGameCode;
    /* b0 */ u16 mMakerCode;
    /* b2 */ u8 mUnk_b2[3];
    /* b5 */ u8 mExLsiId[3];
    /* b8 */ u8 mUnk_b8[6];
    /* be */ u16 mModuleId;
} CartHeader;

CTRDGWork sCtrdgWork;
// The cartridge header as read from the slot (cache-line aligned for the DMA read).
CartHeader gCartridgeHeaderCopy __attribute__((aligned(32)));
// Work of the cartridge thread: the thread, the pending request and the request buffer.
u32 gCtrdgTaskWork[0x3a];

void CTRDG_Init(void) {
    if (sCtrdgWork.init != 0) {
        return;
    }
    sCtrdgWork.init = 1;
    CTRDGi_InitCommon();
    sCtrdgWork.mPulledOut = 0;
    PXI_Init();
    while (!PXI_IsCallbackReady(0xd, 1)) {
    }
    PXI_SetFifoRecvCallback(0xd, CTRDGi_CallbackForInitModuleInfo);
    CTRDGi_InitModuleInfo();
    PXI_SetFifoRecvCallback(0xd, 0);
    PXI_SetFifoRecvCallback(0xd, CTRDGi_PulledOutCallback);
    sCtrdgWork.cb = 0;
    CTRDGi_InitTaskThread(gCtrdgTaskWork);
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
    if (sCtrdgWork.mModuleInfoRead != 0) {
        return;
    }
    reg = &reg_OS_PAUSE;
    sCtrdgWork.mModuleInfoRead = 1;
    if (!(*reg & 1)) {
        return;
    }
    savedIrqMask = OS_SetIrqMask(0x40000);
    ime = reg_OS_IME;
    reg_OS_IME = 1;
    CTRDGi_LockByProcessor(gCartridgeWork.id, &procLock);
    savedBit15 = (REG_EXMEMCNT & 0x8000) >> 15;
    CTRDGi_ChangeLatestAccessCycle(&timing);
    REG_EXMEMCNT &= ~0x8000;
    DC_InvalidateRange((u8 *) &gCartridgeHeaderCopy + 0x80, 0x40);
    MI_DmaCopy16(1, (void *) 0x8000080, (u8 *) &gCartridgeHeaderCopy + 0x80, 0x40);
    REG_EXMEMCNT = (REG_EXMEMCNT & ~0x8000) | (savedBit15 << 15);
    CTRDGi_RestoreAccessCycle(&timing);
    CTRDGi_UnlockByProcessor(gCartridgeWork.id, &procLock);
    if (*(u8 *) 0x027fff9b == 0 && *(u8 *) 0x027fff9a != 0) {
    } else {
        int i;
        CartHeader *hdr = &gCartridgeHeaderCopy;
        CTRDGModuleInfo *idInfo = (CTRDGModuleInfo *) 0x027ffc30;
        idInfo->moduleID = hdr->mModuleId;
        i = 0;
        while (i < 3) {
            idInfo->exLsiID[i] = hdr->mExLsiId[i];
            i++;
        }
        idInfo->makerCode = hdr->mMakerCode;
        idInfo->gameCode = hdr->mGameCode;
        *(u8 *) 0x027fff9b = CTRDG_IsExisting() != 0;
        *(u8 *) 0x027fff9a = 1;
    }
    MIi_CpuCopy32((void *) 0xffff0020, gCartridgeHeaderCopy.mBiosBytes, 0x9c);
    DC_FlushAll();
    CTRDGi_SendtoPxi((((u32) &gCartridgeHeaderCopy - 0x02000000) >> 5 << 6) | 1);
    while (gCartridgeWork.flag != 1) {
        WaitByLoop(1);
    }
    imeold = reg_OS_IME;
    reg_OS_IME = ime;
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
        if (sCtrdgWork.mPulledOut != 0) {
            return;
        }
        r = 0;
        if (sCtrdgWork.cb) {
            r = sCtrdgWork.cb();
        }
        if (r) {
            CTRDG_TerminateForPulledOut();
        }
        sCtrdgWork.mPulledOut = 1;
        return;
    }
    OS_Terminate();
}

void CTRDG_TerminateForPulledOut(void) {
    CTRDGi_SendtoPxi(2);
    OS_Terminate();
}

void CTRDGi_CallbackForSetPhi(int tag, u32 data, BOOL err) {
    sCtrdgWork.mUnk_04 = 0;
}
