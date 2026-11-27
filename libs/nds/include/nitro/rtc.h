#pragma once

#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    /* 00 */ s32 year;
    /* 04 */ s32 month;
    /* 08 */ s32 day;
    /* 0c */ s32 week;
} RTCDate;

typedef struct {
    /* 00 */ s32 hour;
    /* 04 */ s32 minute;
    /* 08 */ s32 second;
} RTCTime;

typedef void (*RTCCallback)(u32 result, void *arg);

void RTC_Init(void);
void RtcCommonCallback(int tag, u32 data, BOOL err);
u32 RtcBCD2HEX(u32 bcd);
BOOL RTCi_WriteRawStatus2Async(void);
BOOL RtcSendPxiCommand(u32 command);
u32 RTC_GetDayOfWeek(RTCDate *date);

#ifdef __cplusplus
}
#endif
