#include <nitro/os.h>
#include <nitro/pxi.h>
#include <nitro/rtc.h>

#define RTC_PXI_TAG 5

typedef struct {
    /* 00 */ u16 init;
    /* 04 */ u32 mUnk_04;
    /* 08 */ u32 mUnk_08;
    /* 0c */ u32 busy;
    /* 10 */ RTCCallback cb;
    /* 14 */ void *buffer;
    /* 18 */ void *secondBuffer;
    /* 1c */ void *arg;
    /* 20 */ u32 command;
    /* 24 */ u32 index;
    /* 28 */ void (*alarmCb)(void);
} RTCWork;

RTCWork gClockRequest;

typedef struct {
    u32 year : 8;
    u32 month : 5;
    u32 : 3;
    u32 day : 6;
    u32 : 10;
} RTCRawDate;
typedef struct {
    u32 hour : 6;
    u32 : 2;
    u32 minute : 7;
    u32 : 1;
    u32 second : 7;
    u32 : 9;
} RTCRawTime;
typedef struct {
    u16 mode : 4;
    u16 : 2;
    u16 flag : 1;
    u16 : 9;
} RTCRawStat;
typedef struct {
    u32 week : 3;
    u32 : 4;
    u32 weekFlag : 1;
    u32 hour : 6;
    u32 : 1;
    u32 hourFlag : 1;
    u32 minute : 7;
    u32 minuteFlag : 1;
    u32 : 8;
} RTCRawAlarm;

#define RAW_DATE ((RTCRawDate *) 0x027ffde8)
#define RAW_TIME ((RTCRawTime *) 0x027ffdec)
#define RAW_STAT ((RTCRawStat *) 0x027ffdea)
#define RAW_ALARM ((RTCRawAlarm *) 0x027ffdec)

// Sets up the clock channel on the first call only.
void RTC_Init(void) {
    if (gClockRequest.init != 0) {
        return;
    }
    gClockRequest.init = 1;
    gClockRequest.busy = 0;
    gClockRequest.cb = 0;
    gClockRequest.alarmCb = 0;
    gClockRequest.buffer = 0;
    gClockRequest.secondBuffer = 0;
    PXI_Init();
    while (!PXI_IsCallbackReady(RTC_PXI_TAG, 1)) {
    }
    PXI_SetFifoRecvCallback(RTC_PXI_TAG, RtcCommonCallback);
}

// Receives the reply of the other processor: decodes the shared date and time words into the buffer by mSequence,
// then ends the request and calls its callback.
void RtcCommonCallback(int tag, u32 data, BOOL err) {
    u32 res;
    u8 cmd;
    if (err) {
        if (gClockRequest.index) {
            gClockRequest.index = 0;
        }
        if (gClockRequest.busy) {
            gClockRequest.busy = 0;
        }
        if (gClockRequest.cb) {
            RTCCallback cb = gClockRequest.cb;
            gClockRequest.cb = 0;
            cb(6, gClockRequest.arg);
        }
        return;
    }
    cmd = (data & 0x7f00) >> 8;
    err = data & 0xff;
    if (cmd == 0x30) {
        if (gClockRequest.alarmCb) {
            gClockRequest.alarmCb();
        }
        return;
    }
    if (err == 0) {
        res = 0;
        switch (gClockRequest.command) {
            case 0: {
                RTCDate *d = gClockRequest.buffer;
                d->year = RtcBCD2HEX(RAW_DATE->year);
                d->month = RtcBCD2HEX(RAW_DATE->month);
                d->day = RtcBCD2HEX(RAW_DATE->day);
                d->week = RTC_GetDayOfWeek(d);
                break;
            }
            case 1: {
                RTCTime *t = gClockRequest.buffer;
                t->hour = RtcBCD2HEX(RAW_TIME->hour);
                t->minute = RtcBCD2HEX(RAW_TIME->minute);
                t->second = RtcBCD2HEX(RAW_TIME->second);
                break;
            }
            case 2: {
                RTCDate *d = gClockRequest.buffer;
                RTCTime *t;
                d->year = RtcBCD2HEX((u8) * (vu32 *) 0x027ffde8);
                d->month = RtcBCD2HEX(RAW_DATE->month);
                d->day = RtcBCD2HEX(RAW_DATE->day);
                d->week = RTC_GetDayOfWeek(d);
                t = gClockRequest.secondBuffer;
                t->hour = RtcBCD2HEX(RAW_TIME->hour);
                t->minute = RtcBCD2HEX(RAW_TIME->minute);
                t->second = RtcBCD2HEX(RAW_TIME->second);
                break;
            }
            case 6: {
                s32 *p = gClockRequest.buffer;
                switch (RAW_STAT->mode) {
                    case 4:
                        *p = 1;
                        break;
                    default:
                        *p = res;
                        break;
                }
                break;
            }
            case 7: {
                s32 *p = gClockRequest.buffer;
                if (RAW_STAT->flag) {
                    *p = 1;
                } else {
                    *p = res;
                }
                break;
            }
            case 8: {
                s32 *p = gClockRequest.buffer;
                p[0] = RAW_ALARM->week;
                p[1] = RtcBCD2HEX(RAW_ALARM->hour);
                p[2] = RtcBCD2HEX(RAW_ALARM->minute);
                p[3] = res;
                if (RAW_ALARM->weekFlag) {
                    p[3] += 1;
                }
                if (RAW_ALARM->hourFlag) {
                    p[3] += 2;
                }
                if (RAW_ALARM->minuteFlag) {
                    p[3] += 4;
                }
                break;
            }
            case 9: {
                u32 i = gClockRequest.index;
                if (i == 0) {
                    if (*(s32 *) gClockRequest.buffer == 1) {
                        if (RAW_STAT->mode == 4) {
                            break;
                        }
                        gClockRequest.index = i + 1;
                        RAW_STAT->mode = 4;
// Sends the command that writes status register 2.
                        if (!RTCi_WriteRawStatus2Async()) {
                            gClockRequest.index = 0;
                            res = 3;
                        }
                    } else {
                        if (RAW_STAT->mode == 0) {
                            break;
                        }
                        gClockRequest.index = i + 1;
                        RAW_STAT->mode = 0;
                        if (!RTCi_WriteRawStatus2Async()) {
                            gClockRequest.index = 0;
                            res = 3;
                        }
                    }
                } else {
                    gClockRequest.index = 0;
                }
                break;
            }
            case 10: {
                u32 i = gClockRequest.index;
                if (i == 0) {
                    if (*(s32 *) gClockRequest.buffer == 1) {
                        if (RAW_STAT->flag) {
                            break;
                        }
                        gClockRequest.index = i + 1;
                        RAW_STAT->flag = 1;
                        if (!RTCi_WriteRawStatus2Async()) {
                            gClockRequest.index = 0;
                            res = 3;
                        }
                    } else {
                        if (!RAW_STAT->flag) {
                            break;
                        }
                        gClockRequest.index = i + 1;
                        RAW_STAT->flag = 0;
                        if (!RTCi_WriteRawStatus2Async()) {
                            gClockRequest.index = 0;
                            res = 3;
                        }
                    }
                } else {
                    gClockRequest.index = 0;
                }
                break;
            }
            case 3:
            case 4:
            case 5:
            case 11:
            case 12:
            case 13:
            case 14:
            case 15:
                break;
            default:
                gClockRequest.index = 0;
                res = 4;
                break;
        }
    } else {
        gClockRequest.index = 0;
        switch (err) {
            case 1:
                res = 4;
                break;
            case 2:
                res = 5;
                break;
            case 3:
                res = 1;
                break;
            case 0:
            case 4:
            default:
                res = 6;
                break;
        }
    }
    if (gClockRequest.index == 0) {
        if (gClockRequest.busy) {
            gClockRequest.busy = 0;
        }
        if (gClockRequest.cb) {
            RTCCallback cb = gClockRequest.cb;
            gClockRequest.cb = 0;
            cb(res, gClockRequest.arg);
        }
    }
}

// Returns bcd read as 8 decimal digits (4 bits each, least significant first), or 0 when a digit is above 9.
u32 RtcBCD2HEX(u32 bcd) {
    u32 hex;
    u32 scale;
    s32 digitIndex;

    hex = 0;
    for (digitIndex = 0; digitIndex < 8; digitIndex++) {
        if (((bcd >> (digitIndex * 4)) & 0xf) >= 10) {
            return 0;
        }
    }
    scale = 1;
    for (digitIndex = 0; digitIndex < 8; digitIndex++) {
        hex += scale * ((bcd >> (digitIndex * 4)) & 0xf);
        scale *= 10;
    }
    return hex;
}

// Sends the command that writes status register 2.
BOOL RTCi_WriteRawStatus2Async(void) {
    return RtcSendPxiCommand(0x27);
}

// Sends command number command on tag 5; TRUE when the FIFO took the word.
BOOL RtcSendPxiCommand(u32 command) {
    return PXI_SendWordByFifo(5, (command << 8) & 0x7f00, 0) >= 0;
}

// Day of the week (0-6) for a date, computed from year, month and day.
u32 RTC_GetDayOfWeek(RTCDate *date) {
    s32 shiftedMonth;
    s32 fullYear;
    s32 century;
    s32 yearInCentury;
    s32 total;
    s32 day;
    day = date->day;
    fullYear = date->year + 2000;
    shiftedMonth = date->month - 2;
    if (shiftedMonth < 1) {
        fullYear -= 1;
        shiftedMonth += 12;
    }
    century = fullYear / 100;
    yearInCentury = fullYear % 100;
    total = yearInCentury + (day + (shiftedMonth * 26 - 2) / 10) + yearInCentury / 4 + century / 4 + century * 5;
    return total % 7;
}
