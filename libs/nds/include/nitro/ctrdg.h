#pragma once

#include "types.h"
#include <nitro/os.h>

#ifdef __cplusplus
extern "C" {
#endif

// ROM access timing fields saved from and restored to the memory control register.
typedef struct CTRDGRomCycle {
    /* 00 */ s32 rom1st;
    /* 04 */ s32 rom2nd;
} CTRDGRomCycle;

// Cartridge slot lock: whether the slot was already owned, and the interrupt state to restore.
typedef struct CTRDGLockByProc {
    /* 00 */ s32 locked;
    /* 04 */ u32 irq;
} CTRDGLockByProc;

// A request handed to the cartridge thread.
typedef struct CTRDGTask {
    /* 00 */ void *func;
    /* 04 */ void (*cb)(struct CTRDGTask *);
    /* 08 */ u32 result;
    /* 0c */ u32 mUnk_0c[6];
} CTRDGTask; /* 24 */

typedef struct CTRDGWork {
    /* 00 */ u32 mModuleInfoRead;
    /* 04 */ u32 mUnk_04;
    /* 08 */ u32 init;
    /* 0c */ u32 mPulledOut;
    /* 10 */ u32 mUnk_10;
    /* 14 */ u32 mUnk_14;
    /* 18 */ u32 (*cb)(void);
} CTRDGWork;

typedef struct CTRDGState {
    /* 00 */ u16 flag;
    /* 02 */ u16 id;
} CTRDGState;

// ctrdg_init.c
extern CTRDGState gCartridgeWork;

// Cartridge information block in main memory, filled from the cartridge header.
typedef struct {
    /* 00 */ u16 moduleID;
    /* 02 */ u8 exLsiID[3];
    /* 05 */ struct {
        u8 f0 : 1;
        u8 f1 : 1;
    } b;
    /* 06 */ u16 makerCode;
    /* 08 */ u32 gameCode;
} CTRDGModuleInfo;

typedef struct CTRDGGlobal {
    /* 00 */ void *work;
    /* 04 */ u8 mTask[0x22];
    /* 26 */ u8 mUnk_26;
} CTRDGGlobal;

void CTRDGi_InitCommon(void);
int CTRDG_IsOptionCartridge(void);
int CTRDGi_IsAgbCartridgeAtInit(void);
int CTRDG_IsExisting(void);
void CTRDGi_ChangeLatestAccessCycle(CTRDGRomCycle *timing);
void CTRDGi_RestoreAccessCycle(CTRDGRomCycle *timing);
void CTRDGi_LockByProcessor(u16 lockID, CTRDGLockByProc *lock);
void CTRDGi_UnlockByProcessor(u16 lockID, CTRDGLockByProc *lock);
void CTRDGi_SendtoPxi(u32 data);
void CTRDG_Enable(u32 value);
void CTRDG_Init(void);
void CTRDGi_InitModuleInfo(void);
void CTRDGi_CallbackForInitModuleInfo(int tag, u32 data, BOOL err);
void CTRDGi_PulledOutCallback(int tag, u32 data, BOOL err);
void CTRDG_TerminateForPulledOut(void);
void CTRDGi_CallbackForSetPhi(int tag, u32 data, BOOL err);
void CTRDGi_InitTaskThread(u32 *work);
void CTRDGi_InitTaskInfo(void *p);
void CTRDGi_TaskThread(u32 *work);

// The pause register, linked as an object at its address (config lcf_edits alias): reached through a pool word.
extern vu16 reg_OS_PAUSE;
#ifdef __cplusplus
}
#endif
