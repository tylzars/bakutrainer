#pragma once

#include "types.h"
#include <nitro/os.h>

#ifdef __cplusplus
extern "C" {
#endif

// Command block shared with the other processor.
typedef struct {
    /* 00 */ u32 result;
    /* 04 */ u32 id;
    /* 08 */ u32 mUnk_08;
    /* 0c */ u32 src;
    /* 10 */ u32 dst;
    /* 14 */ u32 len;
    /* 18 */ u32 mTotalSize;
    /* 1c */ u32 mSectSize;
    /* 20 */ u32 mSubSectorSize;
    /* 24 */ u32 mPageSize;
    /* 28 */ u32 mAddressBytes;
    /* 2c */ u32 mPageProgramTime;
    /* 30 */ u32 mPageWriteTime;
    /* 34 */ u32 mPageWriteTimeMax;
    /* 38 */ u32 mChipEraseTime;
    /* 3c */ u32 mChipEraseTimeMax;
    /* 40 */ u32 mSectorEraseTime;
    /* 44 */ u32 mSectorEraseTimeMax;
    /* 48 */ u32 mSubSectorEraseTime;
    /* 4c */ u32 mSubSectorEraseTimeMax;
    /* 50 */ u32 mUnk_50;
    /* 54 */ u8 mInitialStatus;
    /* 55 */ u8 mUnk_55[3];
    /* 58 */ u32 mSupportedRequests;
    /* 5c */ u32 mUnk_5c;
} CARDiCommandArg; /* 60 */

// State flags of a request.
#define ACCESS_FLAG_INITIALIZED 0x1
#define ACCESS_FLAG_REQUEST_SETUP_STARTED 0x2
#define ACCESS_FLAG_BUSY 0x4
#define ACCESS_FLAG_TASK_PENDING 0x8
#define ACCESS_FLAG_WAKE_WORKER 0x10
#define ACCESS_FLAG_REQUEST_PENDING 0x20
#define ACCESS_FLAG_STOP_REQUESTED 0x40

// FIFO tag of the card commands, and of the card-removed message; the message is the low six bits of the word.
#define CARD_PXI_TAG 0xb
#define CARD_PULLOUT_PXI_TAG 0xe
#define CARD_PULLOUT_MESSAGE 0x11

// Interrupt mask of the card transfer.
#define CARD_IRQ_MASK 0x80000

// Lock owner value while nobody holds the card.
#define CARD_OWNER_NONE (-3)

typedef struct CARDiCommon {
    /* 000 */ CARDiCommandArg *arg;
    /* 004 */ u32 command;
    /* 008 */ vu32 owner;
    /* 00c */ vu32 lockCount;
    /* 010 */ OSThreadQueue lockQueue;
    /* 018 */ u32 lockTarget;
    /* 01c */ u32 src;
    /* 020 */ u32 dst;
    /* 024 */ u32 len;
    /* 028 */ u32 dma;
    /* 02c */ u32 cmd;
    /* 030 */ u32 retry;
    /* 034 */ u32 mode;
    /* 038 */ void (*callback)(void *);
    /* 03c */ void *cbArg;
    /* 040 */ void (*task)(struct CARDiCommon *);
    /* 044 */ OSThread thread;
    /* 104 */ OSThread *curThread;
    /* 108 */ u32 priority;
    /* 10c */ OSThreadQueue queue;
    /* 114 */ vu32 flags;
    /* 118 */ u32 flush_threshold_ic;
    /* 11c */ u32 flush_threshold_dc;
    /* 120 */ u8 buf[0x100];
} CARDiCommon; /* 220 */

// Request for the page-wise ROM read.
typedef struct CARDRomStat {
    /* 00 */ void (*func)(struct CARDRomStat *);
    /* 04 */ u32 ctrl;
    /* 08 */ u32 page;
    /* 0c */ u8 dummy[0x14];
    /* 20 */ u8 cache[0x200];
} CARDRomStat; /* 220 */

// Header copy in RAM; only the ROM control word is used.
typedef struct {
    /* 00 */ u8 mUnk_00[0x60];
    /* 60 */ u32 romctrl;
} CardHeader;

typedef struct {
    /* 0 */ BOOL pulledOut;
    /* 4 */ BOOL (*callback)(void);
} CardPullout;

// card_common.c
// Bytes of the CARDiCommon state (read and written as a CARDiCommon).
extern u8 gAccessState[];

void CARDi_SetTask(void (*task)(CARDiCommon *));
void CARDi_LockResource(u32 id, u32 target);
void CARDi_UnlockResource(u32 id, u32 target);
void CARDi_InitCommon(void);
u32 CARD_IsEnabled(void);
void CARD_CheckEnabled(void);
void CARD_Enable(u32 enable);
int CARDi_WaitAsync(void);
int CARDi_TryWaitAsync(void);
void CARD_LockRom(u16 lockId);
void CARD_UnlockRom(u16 lockId);
void CARD_LockBackup(u32 lockId);
void CARD_UnlockBackup(u32 lockId);
void CARDi_IdentifyBackupCore(s32 id);
void CARDi_RequestStreamCommandCore(CARDiCommon *common);
int CARDi_RequestStreamCommand(u32 src, void *dst, u32 len, void (*cb)(void *), void *cbarg, int async, u32 cmd,
                               u32 retry, u32 mode);
u32 CARD_GetBackupSectorSize(void);
int CARD_IdentifyBackup(u32 type);
int CARD_WaitBackupAsync(void);
int CARD_TryWaitBackupAsync(void);

// card_rom.c
int CARDi_ReadFromCache(CARDRomStat *romStat);
void CARDi_SetRomOp(u32 cmd1, u32 cmd2);
void CARDi_SetCardDma(void);
void CARDi_OnReadCard(void);
int CARDi_TryReadCardDma(CARDRomStat *romStat);
void CARDi_ReadCard(CARDRomStat *romStat);
u32 CARDi_ReadRomIDCore(void);
void CARDi_ReadRomSyncCore(CARDiCommon *common);
void CARDi_ReadRom(u32 dma, u32 src, void *dst, u32 len, void (*cb)(void *), void *callbackArg, int isAsync);
void CARD_Init(void);
int CARD_WaitRomAsync(void);
void (*CARDi_GetRomAccessor(void))(CARDRomStat *);

// card_request.c
void CARDi_OnFifoRecv(int tag, u32 data, BOOL err);
void CARDi_TaskThread(void *arg);
int CARDi_Request(CARDiCommon *common, u32 reqType, int tries);

// card_pullout.c
void CARD_InitPulledOutCallback(void);
void CARDi_PulledOutCallback(int tag, u32 data, BOOL err);
BOOL CARD_IsPulledOut(void);
void CARD_TerminateForPulledOut(void);
void CARDi_CheckPulledOutCore(u32 id);
void CARDi_SendtoPxi(u32 data, u32 wait);

#ifdef __cplusplus
}
#endif
