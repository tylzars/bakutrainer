#pragma once

#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

// Sampling request: buffer and size must be 32-byte aligned; loop selects repeating sampling;
// full is called when the buffer fills.
typedef struct {
    /* 00 */ u32 type;
    /* 04 */ void *buffer;
    /* 08 */ u32 size;
    /* 0c */ u32 rate;
    /* 10 */ u32 loop;
    /* 14 */ void (*full)(u32 result, void *arg);
    /* 18 */ void *fullArg;
} MICAutoParam;

void MIC_Init(void);
u32 MIC_StartAutoSamplingAsync(const MICAutoParam *param, void (*callback)(u32 result, void *arg), void *arg);
u32 MIC_StartAutoSampling(const MICAutoParam *param);
u32 MIC_StopAutoSamplingAsync(void (*callback)(u32 result, void *arg), void *arg);
u32 MIC_StopAutoSampling(void);
void *MIC_GetLastSamplingAddress(void);
void MicCommonCallback(int tag, u32 data, BOOL err);
BOOL MicStartAutoSampling(void *buf, u32 size, u32 span, u32 flags);
BOOL MicStopAutoSampling(void);
void MicGetResultCallback(u32 result, void *arg);
void MicWaitBusy(void);

#ifdef __cplusplus
}
#endif
