#include <nitro/os.h>
#include <nitro/pxi.h>
#include <nitro/svc.h>
#include <nitro/ctrdg.h>

// Defined here: this file's code reaches them through its .bss base, the other cartridge code through their symbols.
CTRDGState data_020cdbe8;
u32 data_020cdbe4;

// No code in the ROM uses it; the link keeps it (force_active.txt).
u8 data_020cdbec[0x14];

void CTRDGi_InitCommon(void) {
    u32 zero = 0;
    CpuSet(&zero, &data_020cdbe8, 0x5000001);
    data_020cdbe8.id = OS_GetLockID();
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
    int ok = 1;
    u8 tag;
    if (info->moduleID == 0xffff) {
        return 0;
    }
    if (info->b.f1 == 1) {
        return 0;
    }
    CTRDGi_LockByProcessor(data_020cdbe8.id, &lock);
    CTRDGi_ChangeLatestAccessCycle(&timing);
    tag = rom[0xb2];
    if ((tag == 0x96 && info->moduleID != *(u16 *) (rom + 0xbe)) ||
        (tag != 0x96 && info->moduleID != *(u16 *) 0x801fffe) ||
        (info->gameCode != *(u32 *) (rom + 0xac) && info->b.f0)) {
        ok = 0;
        info->b.f1 = 1;
    }
    CTRDGi_RestoreAccessCycle(&timing);
    CTRDGi_UnlockByProcessor(data_020cdbe8.id, &lock);
    return ok;
}

void CTRDGi_ChangeLatestAccessCycle(CTRDGRomCycle *t) {
    t->rom1st = (REG_EXMEMCNT & 0xc) >> 2;
    t->rom2nd = (REG_EXMEMCNT & 0x10) >> 4;
    REG_EXMEMCNT = (REG_EXMEMCNT & ~0xc) | 0xc;
    REG_EXMEMCNT = REG_EXMEMCNT & ~0x10;
}

void CTRDGi_RestoreAccessCycle(CTRDGRomCycle *t) {
    REG_EXMEMCNT = (t->rom1st << 2) | (REG_EXMEMCNT & ~0xc);
    REG_EXMEMCNT = (t->rom2nd << 4) | (REG_EXMEMCNT & ~0x10);
}

void CTRDGi_LockByProcessor(u16 id, CTRDGLockByProc *l) {
    for (;;) {
        l->irq = OS_DisableInterrupts();
        l->locked = OS_ReadOwnerOfLockWord((void *) 0x027fffe8) & 0x40;
        if (l->locked) {
            return;
        }
        if (OS_TryLockCartridge(id) == 0) {
            return;
        }
        OS_RestoreInterrupts(l->irq);
        WaitByLoop(1);
    }
}

void CTRDGi_UnlockByProcessor(u16 id, CTRDGLockByProc *l) {
    if (l->locked == 0) {
        OS_UnLockCartridge(id);
    }
    OS_RestoreInterrupts(l->irq);
}

void CTRDGi_SendtoPxi(u32 data) {
    while (PXI_SendWordByFifo(0xd, data, 0) != 0) {
        WaitByLoop(1);
    }
}

void CTRDG_Enable(u32 v) {
    u32 e = OS_DisableInterrupts();
    data_020cdbe4 = v;
    if (CTRDG_IsOptionCartridge() == 0) {
        OS_SetDPermissionsForProtectionRegion(0xf000, v ? 0x1000 : 0x5000);
    }
    OS_RestoreInterrupts(e);
}
