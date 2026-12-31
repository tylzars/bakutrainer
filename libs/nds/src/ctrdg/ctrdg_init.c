#include <nitro/os.h>
#include <nitro/pxi.h>
#include <nitro/svc.h>
#include <nitro/ctrdg.h>

// Defined here: this file's code reaches them through its .bss base, the other cartridge code through their symbols.
CTRDGState gCartridgeWork;
u32 gCtrdgEnabled;

// No code in the ROM uses it; the link keeps it (force_active.txt).
u8 data_020cdbec[0x14];

void CTRDGi_InitCommon(void) {
    u32 zero = 0;
    CpuSet(&zero, &gCartridgeWork, 0x5000001);
    gCartridgeWork.id = OS_GetLockID();
}

int CTRDG_IsOptionCartridge(void) {
    if (CTRDG_IsExisting() != 0) {
        if (CTRDGi_IsAgbCartridgeAtInit() == 0) {
            return 1;
        }
    }
    return 0;
}

int CTRDGi_IsAgbCartridgeAtInit(void) {
    CTRDGModuleInfo *info = (CTRDGModuleInfo *) 0x27ffc30;
    return info->b.f0;
}

int CTRDG_IsExisting(void) {
    CTRDGModuleInfo *info = (CTRDGModuleInfo *) 0x27ffc30;
    CTRDGLockByProc lock;
    CTRDGRomCycle timing;
    u8 *rom = (u8 *) 0x8000000;
    int exists = 1;
    u8 tag;
    if (info->moduleID == 0xffff) {
        return 0;
    }
    if (info->b.f1 == 1) {
        return 0;
    }
    CTRDGi_LockByProcessor(gCartridgeWork.id, &lock);
    CTRDGi_ChangeLatestAccessCycle(&timing);
    tag = rom[0xb2];
    if ((tag == 0x96 && info->moduleID != *(u16 *) (rom + 0xbe)) ||
        (tag != 0x96 && info->moduleID != *(u16 *) 0x801fffe) ||
        (info->gameCode != *(u32 *) (rom + 0xac) && info->b.f0)) {
        exists = 0;
        info->b.f1 = 1;
    }
    CTRDGi_RestoreAccessCycle(&timing);
    CTRDGi_UnlockByProcessor(gCartridgeWork.id, &lock);
    return exists;
}

void CTRDGi_ChangeLatestAccessCycle(CTRDGRomCycle *timing) {
    timing->rom1st = (REG_EXMEMCNT & 0xc) >> 2;
    timing->rom2nd = (REG_EXMEMCNT & 0x10) >> 4;
    REG_EXMEMCNT = (REG_EXMEMCNT & ~0xc) | 0xc;
    REG_EXMEMCNT = REG_EXMEMCNT & ~0x10;
}

void CTRDGi_RestoreAccessCycle(CTRDGRomCycle *timing) {
    REG_EXMEMCNT = (timing->rom1st << 2) | (REG_EXMEMCNT & ~0xc);
    REG_EXMEMCNT = (timing->rom2nd << 4) | (REG_EXMEMCNT & ~0x10);
}

void CTRDGi_LockByProcessor(u16 lockID, CTRDGLockByProc *info) {
    for (;;) {
        info->irq = OS_DisableInterrupts();
        info->locked = OS_ReadOwnerOfLockWord((void *) 0x027fffe8) & 0x40;
        if (info->locked) {
            return;
        }
        if (OS_TryLockCartridge(lockID) == 0) {
            return;
        }
        OS_RestoreInterrupts(info->irq);
        WaitByLoop(1);
    }
}

void CTRDGi_UnlockByProcessor(u16 lockID, CTRDGLockByProc *info) {
    if (info->locked == 0) {
        OS_UnLockCartridge(lockID);
    }
    OS_RestoreInterrupts(info->irq);
}

// Sends data on FIFO tag 13, waiting and trying again until the send is accepted.
void CTRDGi_SendtoPxi(u32 data) {
    while (PXI_SendWordByFifo(0xd, data, 0) != 0) {
        WaitByLoop(1);
    }
}

void CTRDG_Enable(u32 enable) {
    u32 e = OS_DisableInterrupts();
    gCtrdgEnabled = enable;
    if (CTRDG_IsOptionCartridge() == 0) {
        OS_SetDPermissionsForProtectionRegion(0xf000, enable ? 0x1000 : 0x5000);
    }
    OS_RestoreInterrupts(e);
}
