#include <nitro/snd.h>
#include <nitro/os.h>
#include <nitro/pxi.h>

#define SND_FIFO_TAG 7
#define SND_PXI_PROC 1
#define SND_COMMAND_POOL_SIZE 256
#define SND_COMMAND_RING_SIZE 9
#define SND_COMMAND_MAX_IN_FLIGHT 8

// cmdRing holds the head of each command list sent to the sound processor, in send order.
static u32 cmdProcCount;
static u32 sCurrentTag;
static SNDCommand *sCommandFreeListEnd;
static SNDCommand *cmdPendingHead;
static SNDCommand *sCommandFreeList;
static SNDCommand *cmdPendingTail;
static int cmdRingRead;
static int sReserveListEnd;
static int sWaitingCommandListCount;

static SNDCommand *cmdRing[SND_COMMAND_RING_SIZE];
static SNDSharedWork sharedWork __attribute__((aligned(32)));
static SNDCommand cmdPool[SND_COMMAND_POOL_SIZE];

// Waits for the other processor's side of the command channel, links all records into the free list, clears the
// counters and queues the command that hands over the shared work area.
void SND_CommandInit(void) {
    SNDCommand *cmd;
    int i;
    SNDCommand *n;
    InitPXI();
    sCommandFreeList = cmdPool;
    i = 0;
    while (i < SND_COMMAND_POOL_SIZE - 1) {
        n = &cmdPool[i + 1];
        cmdPool[i].next = n;
        i++;
    }
    cmdPool[SND_COMMAND_POOL_SIZE - 1].next = NULL;
    sCommandFreeListEnd = &cmdPool[SND_COMMAND_POOL_SIZE - 1];
    cmdPendingHead = NULL;
    cmdPendingTail = NULL;
    sWaitingCommandListCount = 0;
    cmdRingRead = 0;
    sReserveListEnd = 0;
    sCurrentTag = 1;
    cmdProcCount = 0;
    SNDi_SharedWork = &sharedWork;
    SNDi_InitSharedWork(&sharedWork);
    cmd = SND_AllocCommand(1);
    if (cmd == NULL) {
        return;
    }
    cmd->id = 0x1d;
    cmd->arg[0] = (u32) SNDi_SharedWork;
    SND_PushCommand(cmd);
    SND_FlushCommand(1);
}

// Takes the oldest sent command list back into the free list and returns it. With flags bit 0 it waits for the reply,
// otherwise it returns 0 when none has come.
const SNDCommand *SND_RecvCommandReply(u32 flags) {
    OSIntrMode enabled = OS_DisableInterrupts();
    SNDCommand *node;
    SNDCommand *tail;
    if (flags & 1) {
        if (SNDi_GetFinishedCommandTag() == cmdProcCount) {
            do {
                OS_RestoreInterrupts(enabled);
                OS_SpinWait(100);
                enabled = OS_DisableInterrupts();
            } while (SNDi_GetFinishedCommandTag() == cmdProcCount);
        }
    } else {
        if (SNDi_GetFinishedCommandTag() == cmdProcCount) {
            OS_RestoreInterrupts(enabled);
            return NULL;
        }
    }
    node = cmdRing[cmdRingRead];
    cmdRingRead++;
    if (cmdRingRead > SND_COMMAND_RING_SIZE - 1) {
        cmdRingRead = 0;
    }
    tail = node;
    if (tail->next != NULL) {
        do {
            tail = tail->next;
        } while (tail->next != NULL);
    }
    if (sCommandFreeListEnd != NULL) {
        sCommandFreeListEnd->next = node;
    } else {
        sCommandFreeList = node;
    }
    sCommandFreeListEnd = tail;
    sWaitingCommandListCount--;
    cmdProcCount++;
    OS_RestoreInterrupts(enabled);
    return node;
}

// Returns a record from the free list. When there is none and flags bit 0 is set, it flushes or collects replies until
// one is free; without the bit it returns 0.
SNDCommand *SND_AllocCommand(u32 flags) {
    SNDCommand *allocated;
// Returns 1 unless the port at 0x04fff200 does not answer.
    if (!IsCommandAvailable()) {
        return NULL;
    }
    allocated = AllocCommand();
    if (allocated != NULL) {
        return allocated;
    }
    if (!(flags & 1)) {
        return NULL;
    }
// Counts the records that were sent and not yet taken back.
    if ((int) SND_CountWaitingCommand() > 0) {
        while (SND_RecvCommandReply(0) != NULL) {
        }
        allocated = AllocCommand();
        if (allocated != NULL) {
            return allocated;
        }
    } else {
        SND_FlushCommand(1);
    }
    RequestCommandProc();
    do {
        SND_RecvCommandReply(1);
        allocated = AllocCommand();
    } while (allocated == NULL);
    return allocated;
}

// Appends the record to the list of commands that wait to be sent.
void SND_PushCommand(SNDCommand *command) {
    OSIntrMode enabled = OS_DisableInterrupts();
    SNDCommand *t;
    t = cmdPendingTail;
    if (t == NULL) {
        cmdPendingHead = command;
        cmdPendingTail = command;
    } else {
        t->next = command;
        cmdPendingTail = command;
    }
    command->next = NULL;
    OS_RestoreInterrupts(enabled);
}

// Sends the list of waiting commands to the other processor; returns 1 when sent or when none wait. With flags bit 0 it
// waits until it can send, otherwise it returns 0. Flags bit 1 also requests command processing.
BOOL SND_FlushCommand(u32 flags) {
    OSIntrMode enabled = OS_DisableInterrupts();
    if (cmdPendingHead == NULL) {
        OS_RestoreInterrupts(enabled);
        return TRUE;
    }
    if (sWaitingCommandListCount >= SND_COMMAND_MAX_IN_FLIGHT) {
        if (!(flags & 1)) {
            OS_RestoreInterrupts(enabled);
            return FALSE;
        }
        do {
            SND_RecvCommandReply(1);
        } while (sWaitingCommandListCount >= SND_COMMAND_MAX_IN_FLIGHT);
        if (cmdPendingHead == NULL) {
            OS_RestoreInterrupts(enabled);
            return TRUE;
        }
    }
    DC_FlushRange(cmdPool, sizeof(cmdPool));
    if (PXI_SendWordByFifo(SND_FIFO_TAG, (u32) cmdPendingHead, FALSE) < 0) {
        if (!(flags & 1)) {
            OS_RestoreInterrupts(enabled);
            return FALSE;
        }
        while (sWaitingCommandListCount >= SND_COMMAND_MAX_IN_FLIGHT ||
               PXI_SendWordByFifo(SND_FIFO_TAG, (u32) cmdPendingHead, FALSE) < 0) {
            OS_RestoreInterrupts(enabled);
            SND_RecvCommandReply(0);
            enabled = OS_DisableInterrupts();
            DC_FlushRange(cmdPool, sizeof(cmdPool));
            if (cmdPendingHead == NULL) {
                OS_RestoreInterrupts(enabled);
                return TRUE;
            }
        }
    }
    {
        cmdRing[sReserveListEnd] = cmdPendingHead;
        sReserveListEnd++;
        if (sReserveListEnd > SND_COMMAND_RING_SIZE - 1) {
            sReserveListEnd = 0;
        }
    }
    cmdPendingHead = NULL;
    cmdPendingTail = NULL;
    sWaitingCommandListCount++;
    sCurrentTag++;
    OS_RestoreInterrupts(enabled);
    if (flags & 2) {
        RequestCommandProc();
    }
    return TRUE;
}

// Returns the tag that the next sent command list will get: the finished tag when no command waits, else the current
// one.
u32 SND_GetCurrentCommandTag(void) {
    OSIntrMode enabled = OS_DisableInterrupts();
    u32 tag;
    if (cmdPendingHead == NULL) {
        tag = cmdProcCount;
    } else {
        tag = sCurrentTag;
    }
    OS_RestoreInterrupts(enabled);
    return tag;
}

// Returns 1 when tag is not after the finished tag (compared as a wrapping counter).
BOOL SND_IsFinishedCommandTag(u32 result) {
    OSIntrMode enabled = OS_DisableInterrupts();
    if (result > cmdProcCount) {
        if ((result - cmdProcCount) < 0x80000000) {
            result = FALSE;
        } else {
            result = TRUE;
        }
    } else {
        result = (cmdProcCount - result) < 0x80000000 ? TRUE : FALSE;
    }
    OS_RestoreInterrupts(enabled);
    return result;
}

// Counts the records in the free list.
u32 SND_CountFreeCommand(void) {
    OSIntrMode enabled = OS_DisableInterrupts();
    u32 count = 0;
    SNDCommand *c = sCommandFreeList;
    for (; c != NULL; c = c->next) {
        count++;
    }
    OS_RestoreInterrupts(enabled);
    return count;
}

// Counts the records in the list of commands that wait to be sent.
u32 SND_CountReservedCommand(void) {
    OSIntrMode enabled = OS_DisableInterrupts();
    u32 count = 0;
    SNDCommand *c = cmdPendingHead;
    for (; c != NULL; c = c->next) {
        count++;
    }
    OS_RestoreInterrupts(enabled);
    return count;
}

// Counts the records that were sent and not yet taken back.
u32 SND_CountWaitingCommand(void) {
    s32 free;

    free = SND_CountFreeCommand();
    return 0x100 - free - SND_CountReservedCommand();
}

// Runs the alarm handler for data with interrupts off.
void PxiFifoCallback(int tag, u32 data, BOOL err) {
    u32 enabled;

    enabled = OS_DisableInterrupts();
    SNDi_CallAlarmHandler(data);
    OS_RestoreInterrupts(enabled);
}

// Sets the sound FIFO callback and, when the command channel is available, waits until the other side is ready.
void InitPXI(void) {
    PXI_SetFifoRecvCallback(7, PxiFifoCallback);
    if (IsCommandAvailable() == 0) {
        return;
    }
    if (PXI_IsCallbackReady(7, 1) != 0) {
        return;
    }
    do {
        OS_SpinWait(0x64);
    } while (PXI_IsCallbackReady(7, 1) == 0);
}

// Sends the request-command-processing message until the FIFO takes it.
void RequestCommandProc(void) {
    while (PXI_SendWordByFifo(7, 0, 0) < 0) {
    }
}

// Takes the first record off the free list, or returns 0 when it is empty.
SNDCommand *AllocCommand(void) {
    OSIntrMode enabled = OS_DisableInterrupts();
    SNDCommand *cmd = sCommandFreeList;
    if (cmd == NULL) {
        OS_RestoreInterrupts(enabled);
        return NULL;
    }
    {
        SNDCommand *next = cmd->next;
        sCommandFreeList = next;
        if (next == NULL) {
            sCommandFreeListEnd = NULL;
        }
    }
    OS_RestoreInterrupts(enabled);
    return cmd;
}

BOOL IsCommandAvailable(void) {
    u32 v;
    OSIntrMode e;
    if (OS_IsRunOnEmulator() == 0) {
        return TRUE;
    }
    e = OS_DisableInterrupts();
    *(vu32 *) 0x4fff200 = 0x10;
    v = *(vu32 *) 0x4fff200;
    OS_RestoreInterrupts(e);
    return v != 0;
}
