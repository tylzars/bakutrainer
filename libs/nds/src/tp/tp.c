#include <nitro/os.h>
#include <nitro/pxi.h>
#include <nitro/tp.h>
#include <nitro/cp.h>

#define TP_PXI_TAG 6

// Touch sample as the other processor writes it into shared memory.
#define TP_SHARED ((vu16 *) 0x027fffaa)

// Calibration data in the user settings copy.
#define TP_USER_DATA 0x027ffc80

#define REG_CP_DIVCNT_BUSY_MASK 0x8000

#define TP_REQUEST_COMMAND_AUTO_SAMPLING 0x10
#define TP_FIFO_FLAG_REPLY 0x1000000

typedef struct {
    u32 x : 12;
    u32 y : 12;
    u32 touch : 1;
    u32 validity : 2;
    u32 pad : 5;
} TPRawBits;

typedef union {
    TPRawBits b;
    u16 h[2];
} TPRawUnion;

typedef struct {
    /* 00 */ u16 initialized;
    /* 04 */ void (*callback)(u32 cmd, u32 arg, u32 sampleIndex);
    /* 08 */ TPData raw;
    /* 10 */ u16 index;
    /* 14 */ TPData *buf;
    /* 18 */ u16 bufSize;
    /* 1c */ struct TPiCalibrateParam {
        s32 x0, xDotSize, xDotSizeInv, y0, yDotSize, yDotSizeInv;
    } cal;
    /* 34 */ u16 calibrate;
    /* 36 */ u16 state;
    /* 38 */ u16 err;
    /* 3a */ u16 busy;
} TPWork;

TPWork gTouchPanelState;

// Handles a word from the other processor: stores automatic samples, finishes requests and reports errors.
void TPi_TpCallback(int tag, u32 data, BOOL err) {
    u16 tpCommand = ((u16) data & 0x7f00) >> 8;
    if (err) {
        gTouchPanelState.err |= 1 << tpCommand;
        if (gTouchPanelState.callback) {
            gTouchPanelState.callback(tpCommand, 4, 0);
        }
        return;
    }
    if (tpCommand == TP_REQUEST_COMMAND_AUTO_SAMPLING) {
        TPRawUnion u;
        TPData *e;
        gTouchPanelState.index++;
        if (gTouchPanelState.index >= gTouchPanelState.bufSize) {
            gTouchPanelState.index = 0;
        }
        u.h[0] = TP_SHARED[0];
        u.h[1] = TP_SHARED[1];
        e = &gTouchPanelState.buf[gTouchPanelState.index];
        e->x = u.b.x;
        e->y = u.b.y;
        e->touch = (u8) u.b.touch;
        e->validity = (u8) u.b.validity;
        if (gTouchPanelState.callback) {
            gTouchPanelState.callback(tpCommand, 0, gTouchPanelState.index & 0xff);
        }
        return;
    }
    if (!(data & TP_FIFO_FLAG_REPLY)) {
        return;
    }
    {
        u32 res = (u16) data & 0xff;
        u32 callbackResult;
        switch (res) {
            case 0:
                switch (tpCommand) {
                    case 0: {
                        TPRawUnion u;
                        u.h[0] = TP_SHARED[0];
                        u.h[1] = TP_SHARED[1];
                        gTouchPanelState.raw.x = u.b.x;
                        gTouchPanelState.raw.y = u.b.y;
                        gTouchPanelState.raw.touch = (u8) u.b.touch;
                        gTouchPanelState.raw.validity = (u8) u.b.validity;
                        gTouchPanelState.state = 0;
                        break;
                    }
                    case 1:
                        gTouchPanelState.state = 2;
                        break;
                    case 2:
                        gTouchPanelState.state = 0;
                        break;
                }
                gTouchPanelState.busy &= ~(1 << tpCommand);
                if (gTouchPanelState.callback) {
                    gTouchPanelState.callback(tpCommand, 0, 0);
                }
                return;
            case 4:
                callbackResult = 3;
                break;
            case 2:
                callbackResult = 1;
                break;
            case 3:
                callbackResult = 2;
                break;
            default:
                goto term;
        }
        gTouchPanelState.err |= 1 << tpCommand;
        gTouchPanelState.busy &= ~(1 << tpCommand);
        if (gTouchPanelState.callback) {
            gTouchPanelState.callback(tpCommand, callbackResult & 0xff, 0);
        }
        return;
    }
term:
    OS_Terminate();
}

// Sets up the touch panel channel on the first call only.
void TP_Init(void) {
    if (gTouchPanelState.initialized) {
        return;
    }
    gTouchPanelState.initialized = 1;
    PXI_Init();
    gTouchPanelState.index = 0;
    gTouchPanelState.callback = NULL;
    gTouchPanelState.buf = NULL;
    gTouchPanelState.state = 0;
    gTouchPanelState.calibrate = 0;
    gTouchPanelState.busy = 0;
    gTouchPanelState.err = 0;
    while (!PXI_IsCallbackReady(TP_PXI_TAG, 1)) {
    }
    PXI_SetFifoRecvCallback(TP_PXI_TAG, TPi_TpCallback);
}

typedef struct {
    u8 pad[0x58];
    u16 rawX1, rawY1;
    u8 px1, py1;
    u16 rawX2, rawY2;
    u8 px2, py2;
} TPUserCalibration;

// Computes the calibration from the values stored in the shared block; zeroes it when there are none or they are
// refused.
BOOL TP_GetUserInfo(TPCalibrateParam *calibrate) {
    TPUserCalibration *info = (TPUserCalibration *) TP_USER_DATA;
    u16 rawX1 = info->rawX1, ay1 = info->rawY1;
    u16 rawX2 = info->rawX2, ay2 = info->rawY2;
    u8 px1 = info->px1, py1 = info->py1, px2 = info->px2, py2 = info->py2;
    if ((rawX1 == 0 && rawX2 == 0 && ay1 == 0 && ay2 == 0) ||
        // Computes the calibration from two raw points and their screen positions; 1 when a value is refused, otherwise
        // 0.
        TP_CalcCalibrateParam(calibrate, rawX1, ay1, px1, py1, rawX2, ay2, px2, py2) != 0) {
        calibrate->x0 = 0;
        calibrate->y0 = 0;
        calibrate->xDotSize = 0;
        calibrate->yDotSize = 0;
        return 1;
    }
    return 1;
}

// Stores the calibration, with 0x10000000 divided by each dot size.
void TP_SetCalibrateParam(const TPCalibrateParam *param) {
    u32 enabled;
    s32 xd, yd;
    if (param == NULL) {
        gTouchPanelState.calibrate = 0;
        return;
    }
    enabled = OS_DisableInterrupts();
    xd = param->xDotSize;
    if (xd != 0) {
        reg_CP_DIVCNT = 0;
        reg_CP_DIV_NUMER_L = 0x10000000;
        reg_CP_DIV_DENOM = (u32) xd;
        gTouchPanelState.cal.x0 = param->x0;
        gTouchPanelState.cal.xDotSize = param->xDotSize;
        while (reg_CP_DIVCNT & REG_CP_DIVCNT_BUSY_MASK) {
        }
        gTouchPanelState.cal.xDotSizeInv = reg_CP_DIV_RESULT_L;
    } else {
        gTouchPanelState.cal.x0 = 0;
        gTouchPanelState.cal.xDotSize = 0;
        gTouchPanelState.cal.xDotSizeInv = 0;
    }
    yd = param->yDotSize;
    if (yd != 0) {
        reg_CP_DIVCNT = 0;
        reg_CP_DIV_NUMER_L = 0x10000000;
        reg_CP_DIV_DENOM = (u32) yd;
        gTouchPanelState.cal.y0 = param->y0;
        gTouchPanelState.cal.yDotSize = param->yDotSize;
        while (reg_CP_DIVCNT & REG_CP_DIVCNT_BUSY_MASK) {
        }
        gTouchPanelState.cal.yDotSizeInv = reg_CP_DIV_RESULT_L;
    } else {
        gTouchPanelState.cal.y0 = 0;
        gTouchPanelState.cal.yDotSize = 0;
        gTouchPanelState.cal.yDotSizeInv = 0;
    }
    OS_RestoreInterrupts(enabled);
    gTouchPanelState.calibrate = 1;
}

static inline BOOL TpSendFifo(u32 data) {
    return PXI_SendWordByFifo(TP_PXI_TAG, data, 0) >= 0;
}

// Sends the command word for one sample.
void TP_RequestSamplingAsync(void) {
    u32 enabled = OS_DisableInterrupts();
    if (!TpSendFifo(0x3000000)) {
        OS_RestoreInterrupts(enabled);
        gTouchPanelState.err |= 1;
        if (gTouchPanelState.callback) {
            gTouchPanelState.callback(0, 4, 0);
        }
        return;
    }
    gTouchPanelState.busy |= 1;
    gTouchPanelState.err &= ~1;
    OS_RestoreInterrupts(enabled);
}

// Copies the last sample and converts it to screen coordinates; 1 if the request failed.
int TP_GetCalibratedResult(TPData *result) {
    if (gTouchPanelState.err & 1) {
        return 1;
    }
    *result = gTouchPanelState.raw;
    TP_GetCalibratedPoint(result, result);
    return 0;
}

int TP_WaitCalibratedResult(TPData *result) {
    TP_WaitBusy(1);
    return TP_GetCalibratedResult(result);
}

int TP_CalcCalibrateParam(TPCalibrateParam *calibrate, u16 rawX1, u16 rawY1, u16 dx1, u16 dy1, u16 rawX2, u16 rawY2,
                          u16 dx2, u16 dy2) {
    u32 e;
    s32 r, dy, ty;
    u16 lx2, lpx2, lpy2, lpy1, ly2;
    if (!(rawX1 < 0x1000 && rawY1 < 0x1000 && rawX2 < 0x1000 && rawY2 < 0x1000)) {
        return 1;
    }
    if (!(dx1 < 0x100 && dx2 < 0x100 && dy1 < 0xc0 && dy2 < 0xc0)) {
        return 1;
    }
    if (dx1 == dx2 || dy1 == dy2 || rawX1 == rawX2 || rawY1 == rawY2) {
        return 1;
    }
    e = OS_DisableInterrupts();
    lx2 = rawX2;
    lpx2 = dx2;
    lpy2 = dy2;
    lpy1 = dy1;
    ly2 = rawY2;
    reg_CP_DIVCNT = 0;
    reg_CP_DIV_NUMER_L = (rawX1 - lx2) << 8;
    reg_CP_DIV_DENOM = (u32) (dx1 - lpx2);
    ty = rawY1 - ly2;
    dy = lpy1 - lpy2;
    while (reg_CP_DIVCNT & REG_CP_DIVCNT_BUSY_MASK) {
    }
    r = reg_CP_DIV_RESULT_L;
    reg_CP_DIVCNT = 0;
    reg_CP_DIV_NUMER_L = ty << 8;
    *(u64 *) 0x04000298 = (u32) dy;
    if (r >= 0x8000 || r < -0x8000) {
        OS_RestoreInterrupts(e);
        return 1;
    }
    calibrate->xDotSize = r;
    // Offsets are narrowed to 16 bits and range-checked.
    {
        s32 value = (s16) ((((rawX1 + lx2) << 8) - calibrate->xDotSize * (dx1 + lpx2)) >> 7);
        if (value >= 0x8000 || value < -0x8000) {
            OS_RestoreInterrupts(e);
            return 1;
        }
        calibrate->x0 = value;
    }
    while (reg_CP_DIVCNT & REG_CP_DIVCNT_BUSY_MASK) {
    }
    r = reg_CP_DIV_RESULT_L;
    OS_RestoreInterrupts(e);
    if (r >= 0x8000 || r < -0x8000) {
        return 1;
    }
    calibrate->yDotSize = r;
    {
        s32 value = (s16) ((((rawY1 + ly2) << 8) - calibrate->yDotSize * (lpy1 + lpy2)) >> 7);
        if (value >= 0x8000 || value < -0x8000) {
            return 1;
        }
        calibrate->y0 = value;
    }
    return 0;
}

// Converts the raw sample to screen coordinates, clamped to the screen; copies it unchanged when not calibrated.
void TP_GetCalibratedPoint(TPData *disp, const TPData *raw) {
    s32 *calibration;
    s32 v;
    if (!gTouchPanelState.calibrate) {
        *disp = *raw;
        return;
    }
    calibration = &gTouchPanelState.cal.x0;
    disp->touch = raw->touch;
    disp->validity = raw->validity;
    if (raw->touch == 0) {
        disp->x = 0;
        disp->y = 0;
        return;
    }
    disp->x = ((s64) calibration[2] * ((s64) (raw->x << 2) - calibration[0])) >> 22;
    v = (s16) disp->x;
    if (v < 0) {
        disp->x = 0;
    } else if (v > 0xff) {
        disp->x = 0xff;
    }
    disp->y = ((s64) calibration[5] * ((s64) (raw->y << 2) - calibration[3])) >> 22;
    v = (s16) disp->y;
    if (v < 0) {
        disp->y = 0;
    } else if (v > 0xbf) {
        disp->y = 0xbf;
    }
}

// Spins until none of the busy bits in commandFlgs is set.
void TP_WaitBusy(u32 commandFlgs) {
    while ((*(vu16 *) &gTouchPanelState.busy & commandFlgs) != 0) {
    }
}
