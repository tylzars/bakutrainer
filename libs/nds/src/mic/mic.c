#include <nitro/os.h>
#include <nitro/pxi.h>
#include <nitro/mic.h>

#define MIC_PXI_TAG 9

// Shared memory words the other processor fills in: a status word and the address of the latest sample.
#define MIC_SHARED_STATUS ((vu32 *) 0x027fff90)
#define MIC_SHARED_LAST ((vu16 *) 0x027fff94)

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

MICWork micWork;

void MIC_Init(void) {
    if (micWork.init) {
        return;
    }
    micWork.init = 1;
    micWork.busy = 0;
    micWork.cb = NULL;
    PXI_Init();
    while (!PXI_IsCallbackReady(MIC_PXI_TAG, 1)) {
    }
    *MIC_SHARED_STATUS = 0;
    PXI_SetFifoRecvCallback(MIC_PXI_TAG, MicCommonCallback);
}

u32 MIC_StartAutoSamplingAsync(MICAutoParam *param, void (*callback)(u32, void *), void *arg) {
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
    if (micWork.busy) {
        OS_RestoreInterrupts(enabled);
        return 1;
    }
    micWork.busy = 1;
    OS_RestoreInterrupts(enabled);
    micWork.cb = callback;
    micWork.cbArg = arg;
    micWork.fullCb = param->full;
    micWork.fullArg = param->fullArg;
    return MicStartAutoSampling((u32) param->buffer, param->size, param->rate, flags) ? 0 : 3;
}

u32 MIC_StartAutoSampling(MICAutoParam *param) {
    micWork.result = MIC_StartAutoSamplingAsync(param, MicGetResultCallback, NULL);
    if (micWork.result == 0) {
        MicWaitBusy();
    }
    return micWork.result;
}

u32 MIC_StopAutoSamplingAsync(void (*callback)(u32, void *), void *arg) {
    u32 enabled = OS_DisableInterrupts();
    if (micWork.busy) {
        OS_RestoreInterrupts(enabled);
        return 1;
    }
    micWork.busy = 1;
    OS_RestoreInterrupts(enabled);
    micWork.cb = callback;
    micWork.cbArg = arg;
    return MicStopAutoSampling() ? 0 : 3;
}

u32 MIC_StopAutoSampling(void) {
    micWork.result = MIC_StopAutoSamplingAsync(MicGetResultCallback, NULL);
    if (micWork.result == 0) {
        MicWaitBusy();
    }
    return micWork.result;
}

u32 MIC_GetLastSamplingAddress(void) {
    return *MIC_SHARED_STATUS;
}

// Receive handler for the microphone's FIFO channel.
void MicCommonCallback(int tag, u32 data, BOOL err) {
    u32 result;
    u16 cmd, code;
    if (err) {
        if (micWork.busy) {
            micWork.busy = 0;
        }
        if (micWork.cb) {
            void (*callback)(u32, void *) = micWork.cb;
            micWork.cb = NULL;
            callback(6, micWork.cbArg);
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
        if (micWork.fullCb) {
            micWork.fullCb(result, micWork.fullArg);
        }
        return;
    }
    if (cmd == 0x40) {
        if (micWork.lastAddr) {
            *micWork.lastAddr = *MIC_SHARED_LAST;
        }
    }
    if (micWork.busy) {
        micWork.busy = 0;
    }
    if (micWork.cb) {
        void (*callback)(u32, void *) = micWork.cb;
        micWork.cb = NULL;
        callback(result, micWork.cbArg);
    }
}

// Sends the start command and its parameters, one 16-bit piece per word.
BOOL MicStartAutoSampling(u32 buf, u32 size, u32 span, u32 flags) {
    if (PXI_SendWordByFifo(MIC_PXI_TAG, (flags | 0x4100) | 0x2000000, 0) < 0) {
        return 0;
    }
    if (PXI_SendWordByFifo(MIC_PXI_TAG, (buf >> 16) | 0x10000, 0) < 0) {
        return 0;
    }
    if (PXI_SendWordByFifo(MIC_PXI_TAG, (u16) buf | 0x20000, 0) < 0) {
        return 0;
    }
    if (PXI_SendWordByFifo(MIC_PXI_TAG, (size >> 16) | 0x30000, 0) < 0) {
        return 0;
    }
    if (PXI_SendWordByFifo(MIC_PXI_TAG, (u16) size | 0x40000, 0) < 0) {
        return 0;
    }
    if (PXI_SendWordByFifo(MIC_PXI_TAG, (span >> 16) | 0x50000, 0) < 0) {
        return 0;
    }
    return PXI_SendWordByFifo(MIC_PXI_TAG, 0x1060000 | (u16) span, 0) >= 0;
}

BOOL MicStopAutoSampling(void) {
    return PXI_SendWordByFifo(MIC_PXI_TAG, 0x3004200, 0) >= 0;
}

void MicGetResultCallback(u32 result, void *arg) {
    micWork.result = result;
}

// Waits while a request is still pending (spins on micWork.busy).
// Not compiled: the address of micWork.busy is kept in ip, with r1-r3 unused. The compiler gives a value the
// lowest-numbered free register of r0-r3 and ip, so ip only when values live at the same time hold all of r0-r3;
// here only the loaded word (r0) overlaps the address, and compiled C puts the address in r1.
// `vu32 *busy = &micWork.busy; while (*busy == 1) {}` compiles to the same code with `ldr r1, =micWork+4`.
// clang-format off
asm void MicWaitBusy(void) {
    ldr ip, =micWork+4
L1:
    ldr r0, [ip, #0]
    cmp r0, #1
    beq L1
    bx lr
}
// clang-format on
