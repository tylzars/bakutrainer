#pragma once

#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

// A touch sample: coordinates, whether the pen is down, and a validity code.
typedef struct {
    /* 00 */ u16 x;
    /* 02 */ u16 y;
    /* 04 */ u16 touch;
    /* 06 */ u16 validity;
} TPData;

// Linear map from raw touch coordinates to screen pixels.
typedef struct {
    /* 00 */ s16 x0;
    /* 02 */ s16 y0;
    /* 04 */ s16 xDotSize;
    /* 06 */ s16 yDotSize;
} TPCalibrateParam;

void TPi_TpCallback(int tag, u32 data, BOOL err);
void TP_Init(void);
BOOL TP_GetUserInfo(TPCalibrateParam *param);
void TP_SetCalibrateParam(const TPCalibrateParam *param);
void TP_RequestSamplingAsync(void);
int TP_GetCalibratedResult(TPData *result);
int TP_WaitCalibratedResult(TPData *result);
int TP_CalcCalibrateParam(TPCalibrateParam *param, u16 rawX1, u16 rawY1, u16 dx1, u16 dy1, u16 rawX2, u16 rawY2,
                          u16 dx2, u16 dy2);
void TP_GetCalibratedPoint(TPData *disp, const TPData *raw);
void TP_WaitBusy(u32 commandFlgs);

#ifdef __cplusplus
}
#endif
