#pragma once

#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

// Command record shared with the sound processor (the pool holds 256).
typedef struct SNDCommand SNDCommand;
struct SNDCommand {
    /* 00 */ SNDCommand *next;
    /* 04 */ u32 id;
    /* 08 */ u32 arg[4];
}; /* 18 */

typedef struct {
    /* 00 */ s16 variable[16];
    /* 20 */ u32 tickCounter;
} SNDSharedPlayer; /* 24 */

// Work area the sound processor shares with this processor; 0x280 bytes.
typedef struct {
    /* 000 */ u32 finishCommandTag;
    /* 004 */ u32 playerStatus;
    /* 008 */ u16 channelStatus;
    /* 00a */ u16 captureStatus;
    /* 00c */ u8 mUnk_00c[0x14];
    /* 020 */ SNDSharedPlayer player[16];
    /* 260 */ s16 globalVariable[16];
} SNDSharedWork; /* 280 */

extern SNDSharedWork *SNDi_SharedWork;

// Command wrappers.
void SND_StartTimer(u32 chBitMask, u32 capBitMask, u32 alarmBitMask, u32 flags);
void SND_StopTimer(u32 chBitMask, u32 capBitMask, u32 alarmBitMask, u32 flags);
void SND_SetupAlarm(u32 alarmNo, u32 tick, u32 period, void (*callback)(void *), void *arg);
void SND_LockChannel(u32 chBitMask, u32 flags);
void SND_UnlockChannel(u32 chBitMask, u32 flags);
void SND_SetChannelTimer(u32 a, u32 b);
void SND_SetChannelVolume(u32 chBitMask, u32 volume, u32 shift);
void SND_SetChannelPan(u32 a, u32 b);
void SND_SetupChannelPcm(u32 chNo, u32 format, const void *dataaddr, u32 loop, u32 loopStart, u32 loopLen, u32 volume,
                         u32 shift, u32 timer, u32 pan);
void SND_SetMasterVolume(u32 volume);
void PushCommand_impl(u32 id, u32 firstArg, u32 secondArg, u32 thirdArg, u32 fourthArg);

// Initialisation and command queue.
void SND_Init(void);
void SND_CommandInit(void);
const SNDCommand *SND_RecvCommandReply(u32 flags);
SNDCommand *SND_AllocCommand(u32 flags);
void SND_PushCommand(SNDCommand *command);
BOOL SND_FlushCommand(u32 flags);
u32 SND_GetCurrentCommandTag(void);
BOOL SND_IsFinishedCommandTag(u32 result);
u32 SND_CountFreeCommand(void);
u32 SND_CountReservedCommand(void);
u32 SND_CountWaitingCommand(void);
void PxiFifoCallback(int tag, u32 data, BOOL err);
void InitPXI(void);
void RequestCommandProc(void);
SNDCommand *AllocCommand(void);
BOOL IsCommandAvailable(void);

// Alarm table.
void SND_AlarmInit(void);
void SNDi_IncAlarmId(int alarmNo);
u32 SNDi_SetAlarmHandler(int alarmNo, void (*callback)(void *), void *arg);
void SNDi_CallAlarmHandler(u32 alarmNo);

// Shared work area and volume conversion.
u16 SND_GetChannelStatus(void);
u32 SNDi_GetFinishedCommandTag(void);
void SNDi_InitSharedWork(SNDSharedWork *work);
u16 SND_CalcChannelVolume(int dB);

#ifdef __cplusplus
}
#endif
