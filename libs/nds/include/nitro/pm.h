#pragma once

#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

// Callback list node: func(arg) runs around sleep.
typedef struct PMSleepCallbackInfo PMSleepCallbackInfo;
struct PMSleepCallbackInfo {
    /* 00 */ void (*func)(void *arg);
    /* 04 */ void *arg;
    /* 08 */ PMSleepCallbackInfo *next;
};

BOOL PMi_Lock(void);
void func_02043700(void);
void func_02043740(void);
void func_02043790(void);
void PMi_DummyCallback(u32 value, u32 *dest);
void PMi_CallCallbackAndUnlock(u32 result);
void PM_Init(void);
void PMi_CommonCallback(int tag, u32 data, BOOL err);
void func_02043954(u32 *words, int count);
int PMi_SendSleepStart(u32 trigger, u32 keyIntrData);
int func_02043aa0(u32 cmd, u32 data, u16 *res, void (*cb)(u32, u32 *), u32 *arg);
int func_02043b24(u32 cmd, u32 data, u16 *res);
int PMi_SetLEDAsync(u32 status, void (*cb)(u32, u32 *), u32 *arg);
int PMi_SetLED(u32 status);
int PM_SetBackLightAsync(u32 target, u32 sw, void (*cb)(u32, u32 *), u32 *arg);
int PM_SetBackLight(u32 target, u32 sw);
int PM_ForceToPowerOffAsync(void (*cb)(u32, u32 *), u32 *arg);
int func_02043d10(void);
int func_02043d5c(void);
int PM_SetAmp(u32 value);
int PMi_WriteRegister(u32 value);
int PM_SetAmpGain(u32 value);
int PM_GetBackLight(u32 *top, u32 *bottom);
void PMi_SendPxiData(u32 data);
void PM_GoSleepMode(u32 trigger, u32 logic, u32 keyPattern);
BOOL PMi_SetLCDPower(int sw, int led, int skip, int isSync);
BOOL PM_SetLCDPower(int sw);
BOOL PM_GetLCDPower(void);
void PMi_AppendList(PMSleepCallbackInfo **listp, PMSleepCallbackInfo *info);
void PMi_ExecuteList(PMSleepCallbackInfo *list);
void PM_AppendPostSleepCallback(PMSleepCallbackInfo *info);
void func_02044474(void);

#ifdef __cplusplus
}
#endif
