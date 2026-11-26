#include <nitro/snd.h>

typedef struct {
    void (*callback)(void *);
    void *arg;
    u8 count;
} AlarmCallbackInfo;

static AlarmCallbackInfo alarmTable[8];

void SND_AlarmInit(void) {
    int i;
    for (i = 0; i < 8; i++) {
        alarmTable[i].callback = NULL;
        alarmTable[i].arg = NULL;
        alarmTable[i].count = 0;
    }
}

void SNDi_IncAlarmId(int index) {
    AlarmCallbackInfo *e = &alarmTable[index];
    e->count++;
}

u32 SNDi_SetAlarmHandler(int index, void (*callback)(void *), void *arg) {
    AlarmCallbackInfo *e = &alarmTable[index];
    e->callback = callback;
    e->arg = arg;
    e->count++;
    return e->count;
}

void SNDi_CallAlarmHandler(u32 data) {
    AlarmCallbackInfo *e = &alarmTable[data & 0xff];
    if (((int) data >> 8 & 0xff) != e->count) {
        return;
    }
    if (e->callback == NULL) {
        return;
    }
    e->callback(e->arg);
}
