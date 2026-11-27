#include <nitro/snd.h>

typedef struct {
    void (*callback)(void *);
    void *arg;
    u8 count;
} AlarmCallbackInfo;

static AlarmCallbackInfo gSndAlarmCallbackInfos[8];

// Clears the handler, argument and id of each of the 8 alarm table entries.
void SND_AlarmInit(void) {
    int alarmNo;
    for (alarmNo = 0; alarmNo < 8; alarmNo++) {
        gSndAlarmCallbackInfos[alarmNo].callback = NULL;
        gSndAlarmCallbackInfos[alarmNo].arg = NULL;
        gSndAlarmCallbackInfos[alarmNo].count = 0;
    }
}

// Raises the id byte of alarm table entry alarmNo and returns it.
void SNDi_IncAlarmId(int alarmNo) {
    AlarmCallbackInfo *e = &gSndAlarmCallbackInfos[alarmNo];
    e->count++;
}

// Stores handler and arg in the alarm table entry for alarmNo and returns the id byte of that entry after raising it.
u32 SNDi_SetAlarmHandler(int alarmNo, void (*callback)(void *), void *arg) {
    AlarmCallbackInfo *info = &gSndAlarmCallbackInfos[alarmNo];
    info->callback = callback;
    info->arg = arg;
    info->count++;
    return info->count;
}

// Calls the handler of the alarm in the low byte of alarmNo when the id byte in the next byte is still the entry's id.
void SNDi_CallAlarmHandler(u32 alarmNo) {
    AlarmCallbackInfo *info = &gSndAlarmCallbackInfos[alarmNo & 0xff];
    if (((int) alarmNo >> 8 & 0xff) != info->count) {
        return;
    }
    if (info->callback == NULL) {
        return;
    }
    info->callback(info->arg);
}
