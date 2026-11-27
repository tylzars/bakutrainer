#include <nitro/os.h>
#include <nitro/pxi.h>
#include <nitro/mic.h>

#define MIC_PXI_TAG 9

// Shared memory words the other processor fills in: the sampling-buffer address it reached last, and the latest sample.
#define MIC_SHARED_LAST_ADDRESS ((vu32 *) 0x027fff90)
#define MIC_SHARED_SAMPLE ((vu16 *) 0x027fff94)

typedef struct {
    /* 00 */ u16 init;
    /* 04 */ vu32 busy;
    /* 08 */ void (*cb)(u32 result, void *arg);
    /* 0c */ void *cbArg;
    /* 10 */ u32 result;
    /* 14 */ void (*fullCb)(u32 result, void *arg);
    /* 18 */ void *fullArg;
    /* 1c */ u16 *lastAddr;
} MICWork;

MICWork gMicrophoneCommand;

// Sets up the microphone channel on the first call only.
void MIC_Init(void) {
    if (gMicrophoneCommand.init) {
        return;
    }
    gMicrophoneCommand.init = 1;
    gMicrophoneCommand.busy = 0;
    gMicrophoneCommand.cb = NULL;
    PXI_Init();
    while (!PXI_IsCallbackReady(MIC_PXI_TAG, 1)) {
    }
    *MIC_SHARED_LAST_ADDRESS = 0;
    PXI_SetFifoRecvCallback(MIC_PXI_TAG, MicCommonCallback);
}

// Checks the parameters and starts sampling into the buffer; callback is called with the result and arg when the reply
// arrives.
u32 MIC_StartAutoSamplingAsync(const MICAutoParam *param, void (*callback)(u32, void *), void *arg) {
    u32 flags, enabled;
    if ((u32) param->buffer & 0x1f) {
        return 2;
    }
    if (param->size & 0x1f) {
        return 2;
    }
    if (param->size == 0) {
        return 2;
    }
    if (param->rate < 0x400) {
        return 2;
    }
    switch (param->type) {
        case 0:
            flags = 0;
            break;
        case 1:
            flags = 1;
            break;
        case 2:
            flags = 2;
            break;
        case 3:
            flags = 3;
            break;
        case 4:
            flags = 5;
            break;
        case 5:
            flags = 7;
            break;
        default:
            return 2;
    }
    if (param->loop) {
        flags = (u8) (flags | 0x10);
    } else {
        flags = (u8) flags;
    }
    flags = (u8) flags;
    enabled = OS_DisableInterrupts();
    if (gMicrophoneCommand.busy) {
        OS_RestoreInterrupts(enabled);
        return 1;
    }
    gMicrophoneCommand.busy = 1;
    OS_RestoreInterrupts(enabled);
    gMicrophoneCommand.cb = callback;
    gMicrophoneCommand.cbArg = arg;
    gMicrophoneCommand.fullCb = param->full;
    gMicrophoneCommand.fullArg = param->fullArg;
    return MicStartAutoSampling(param->buffer, param->size, param->rate, flags) ? 0 : 3;
}

// Starts sampling and waits for the reply.
u32 MIC_StartAutoSampling(const MICAutoParam *param) {
    gMicrophoneCommand.result = MIC_StartAutoSamplingAsync(param, MicGetResultCallback, NULL);
    if (gMicrophoneCommand.result == 0) {
        MicWaitBusy();
    }
    return gMicrophoneCommand.result;
}

// Sends the stop command; callback is called with the result and arg when the reply arrives.
u32 MIC_StopAutoSamplingAsync(void (*callback)(u32, void *), void *arg) {
    u32 enabled = OS_DisableInterrupts();
    if (gMicrophoneCommand.busy) {
        OS_RestoreInterrupts(enabled);
        return 1;
    }
    gMicrophoneCommand.busy = 1;
    OS_RestoreInterrupts(enabled);
    gMicrophoneCommand.cb = callback;
    gMicrophoneCommand.cbArg = arg;
    return MicStopAutoSampling() ? 0 : 3;
}

// Stops sampling and waits for the reply.
u32 MIC_StopAutoSampling(void) {
    gMicrophoneCommand.result = MIC_StopAutoSamplingAsync(MicGetResultCallback, NULL);
    if (gMicrophoneCommand.result == 0) {
        MicWaitBusy();
    }
    return gMicrophoneCommand.result;
}

// Returns the address in the sampling buffer up to which samples have been written.
void *MIC_GetLastSamplingAddress(void) {
    return *(void **) 0x27fff90;
}

// Handles a word from the other processor: turns it into a result, then finishes the command or reports a full buffer.
void MicCommonCallback(int tag, u32 data, BOOL err) {
    u32 result;
    u16 cmd, code;
    if (err) {
        if (gMicrophoneCommand.busy) {
            gMicrophoneCommand.busy = 0;
        }
        if (gMicrophoneCommand.cb) {
            void (*callback)(u32, void *) = gMicrophoneCommand.cb;
            gMicrophoneCommand.cb = NULL;
            callback(6, gMicrophoneCommand.cbArg);
        }
    }
    cmd = (data & 0x7f00) >> 8;
    code = data & 0xff;
    switch (code) {
        case 0:
            result = 0;
            break;
        case 1:
            result = 4;
            break;
        case 2:
            result = 2;
            break;
        case 3:
            result = 5;
            break;
        case 4:
            result = 1;
            break;
        default:
            result = 6;
            break;
    }
    if (cmd == 0x51) {
        if (gMicrophoneCommand.fullCb) {
            gMicrophoneCommand.fullCb(result, gMicrophoneCommand.fullArg);
        }
        return;
    }
    if (cmd == 0x40) {
        if (gMicrophoneCommand.lastAddr) {
            *gMicrophoneCommand.lastAddr = *MIC_SHARED_SAMPLE;
        }
    }
    if (gMicrophoneCommand.busy) {
        gMicrophoneCommand.busy = 0;
    }
    if (gMicrophoneCommand.cb) {
        void (*callback)(u32, void *) = gMicrophoneCommand.cb;
        gMicrophoneCommand.cb = NULL;
        callback(result, gMicrophoneCommand.cbArg);
    }
}

// Sends the seven words of the start command; FALSE at the first word the FIFO refuses.
BOOL MicStartAutoSampling(void *buf, u32 size, u32 span, u32 flags) {
    if (PXI_SendWordByFifo(9, flags | 0x2004100, 0) < 0) {
        return FALSE;
    }
    if (PXI_SendWordByFifo(9, ((u32) buf >> 16) | 0x10000, 0) < 0) {
        return FALSE;
    }
    if (PXI_SendWordByFifo(9, ((u32) buf & 0xffff) | 0x20000, 0) < 0) {
        return FALSE;
    }
    if (PXI_SendWordByFifo(9, (size >> 16) | 0x30000, 0) < 0) {
        return FALSE;
    }
    if (PXI_SendWordByFifo(9, (size & 0xffff) | 0x40000, 0) < 0) {
        return FALSE;
    }
    if (PXI_SendWordByFifo(9, (span >> 16) | 0x50000, 0) < 0) {
        return FALSE;
    }
    return PXI_SendWordByFifo(9, (span & 0xffff) | 0x1060000, 0) >= 0;
}

// Sends the stop command word.
BOOL MicStopAutoSampling(void) {
    return PXI_SendWordByFifo(9, 0x3004200, 0) >= 0;
}

// Stores the result of the waiting calls.
void MicGetResultCallback(u32 result, void *arg) {
    gMicrophoneCommand.result = result;
}

// Waits while a request is still pending (spins on gMicrophoneCommand.busy).
// Not compiled: the address of gMicrophoneCommand.busy is kept in ip, with r1-r3 unused. The compiler gives a value the
// lowest-numbered free register of r0-r3 and ip, so ip only when values live at the same time hold all of r0-r3;
// here only the loaded word (r0) overlaps the address, and compiled C puts the address in r1.
// `vu32 *busy = &gMicrophoneCommand.busy; while (*busy == 1) {}` compiles to the same code with `ldr r1,
// =gMicrophoneCommand+4`.
// clang-format off
asm void MicWaitBusy(void) {
    ldr ip, =gMicrophoneCommand+4
waitWhileBusy:
    ldr r0, [ip, #0]
    cmp r0, #1
    beq waitWhileBusy
    bx lr
}
// clang-format on
