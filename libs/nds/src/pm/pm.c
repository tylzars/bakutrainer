#include <nitro/os.h>
#include <nitro/mi.h>
#include <nitro/pxi.h>
#include <nitro/svc.h>
#include <nitro/pm.h>
#include <nitro/ctrdg.h>
#include <nitro/gx.h>

#define PM_PXI_TAG 8

#define REG_POWCNT (reg_GX_POWCNT)
#define REG_DISPCNT_A (&reg_GX_DISPCNT)
#define REG_DISPCNT_B (&reg_GXS_DB_DISPCNT)

// Words in shared memory: a frame counter the other processor advances, and a status word.
#define PM_SHARED_FRAME_COUNT ((vu32 *) 0x027ffc3c)
#define PM_SHARED_WORD_C40 ((vu16 *) 0x027ffc40)

#define PM_IRQ_ALL 0x3fffff
#define PM_IRQ_VCOUNT 0x8
#define PM_IRQ_FIFO_RECV 0x40000
#define PM_IRQ_BIT20 0x100000

// Spin count used between retries of a request.
#define PM_RETRY_WAIT 0xa3a47

typedef struct {
    /* 00 */ u16 init;
    /* 04 */ u32 mLcdOffFrame;
    /* 08 */ u32 mLcdOnFrame;
    /* 0c */ u32 mIsSleepEnded;
    /* 10 */ u32 mLcdOnRegisterValue;
    /* 14 */ PMSleepCallbackInfo *postList;
    /* 18 */ PMSleepCallbackInfo *preList;
    /* 1c */ u32 lock;
    /* 20 */ void (*cb)(u32 result, void *arg);
    /* 24 */ void *cbArg;
    /* 28 */ u16 *resultPtr;
} PMWork;

PMWork gPowerCommand;
void (*pmWaitFunc)(void) = WaitPowerLockInIrqMode;

// Marks a command as in flight and returns 1; returns 0 when one already is.
BOOL PMi_Lock(void) {
    if (gPowerCommand.lock != 0) {
        return 0;
    }
    gPowerCommand.lock = 1;
    return 1;
}

// Waits for the pending request to finish, servicing the FIFO by hand while in IRQ mode.
void WaitPowerLockInIrqMode(void) {
    vu32 *l = (vu32 *) &gPowerCommand.lock;
    if (gPowerCommand.lock == 0) {
        return;
    }
    do {
        if (OS_GetProcMode() == 0x12) {
            PXIi_HandlerRecvFifoNotEmpty();
        }
    } while (*l != 0);
}

// Waits for the pending request to finish, servicing the FIFO by hand while interrupts are masked.
void WaitPowerLockWithIrqOff(void) {
    vu32 *l = (vu32 *) &gPowerCommand.lock;
    if (gPowerCommand.lock == 0) {
        return;
    }
    do {
        if (OS_GetCpsrIrqBits() == 0x80 || REG_IME == 0) {
            PXIi_HandlerRecvFifoNotEmpty();
        }
    } while (*l != 0);
}

// Waits for the pending request to finish, servicing the FIFO by hand in either case.
void WaitPowerLockWithIrqOffOrIrqMode(void) {
    vu32 *l = (vu32 *) &gPowerCommand.lock;
    if (gPowerCommand.lock == 0) {
        return;
    }
    do {
        if (OS_GetCpsrIrqBits() == 0x80 || REG_IME == 0 || OS_GetProcMode() == 0x12) {
            PXIi_HandlerRecvFifoNotEmpty();
        }
    } while (*l != 0);
}

// Callback of the blocking commands: stores the result through arg.
void PMi_DummyCallback(u32 result, u32 *p) {
    if (p != NULL) {
        *p = result;
    }
}

// Clears the in-flight mark, then calls the stored callback once with the result and PMiWork.mCallbackArg.
void PMi_CallCallbackAndUnlock(u32 result) {
    void (*cb)(u32, void *) = gPowerCommand.cb;
    void *arg = gPowerCommand.cbArg;
    gPowerCommand.lock = 0;
    if (cb == NULL) {
        return;
    }
    gPowerCommand.cb = NULL;
    cb(result, arg);
}

// Runs once: opens the power-management channel (PXI tag 8), waits for the other processor, installs
// PMi_CommonCallback as its handler and clears the register buffers.
void PM_Init(void) {
    if (gPowerCommand.init) {
        return;
    }
    gPowerCommand.init = 1;
    gPowerCommand.lock = 0;
    gPowerCommand.cb = NULL;
    PXI_Init();
    if (!PXI_IsCallbackReady(PM_PXI_TAG, 1)) {
        while (1) {
            WaitByLoop(100);
            if (PXI_IsCallbackReady(PM_PXI_TAG, 1)) {
                break;
            }
        }
    }
    PXI_SetFifoRecvCallback(PM_PXI_TAG, PMi_CommonCallback);
    gPowerCommand.mLcdOffFrame = gPowerCommand.mLcdOnFrame = *PM_SHARED_FRAME_COUNT;
}

// Receive handler for the power-management FIFO channel.
void PMi_CommonCallback(int tag, u32 data, BOOL err) {
    u16 cmd = (data & 0x7f00) >> 8;
    u16 arg = data & 0xff;
    if (err) {
        switch (cmd) {
            case 0x61:
            case 0x62:
                arg = 1;
                break;
            default:
                arg = 2;
                break;
        }
        PMi_CallCallbackAndUnlock(arg);
        return;
    }
    switch (cmd) {
        case 0x61:
            if (gPowerCommand.resultPtr) {
                *gPowerCommand.resultPtr = arg;
            }
            arg = 0;
            break;
        case 0x60:
            arg = 0;
            break;
        case 0x62:
            break;
        case 0x63:
            gPowerCommand.mIsSleepEnded = 1;
            break;
    }
    PMi_CallCallbackAndUnlock(arg);
}

// Sends n words as one request and repeats the request until the reply reports success.
void SendPmPxiWordsAndWait(u32 *cmd, int count) {
    vu32 result;
    int i;
    u32 irqState;
    while (1) {
        irqState = OS_DisableInterrupts();
        if (!PMi_Lock()) {
            OS_RestoreInterrupts(irqState);
            continue;
        }
        result = 0xffff0000;
        gPowerCommand.cb = (void (*)(u32, void *)) PMi_DummyCallback;
        gPowerCommand.cbArg = (void *) &result;
        for (i = 0; i < count; i++) {
            PMi_SendPxiData(cmd[i]);
        }
        OS_RestoreInterrupts(irqState);
        while (result == 0xffff0000) {
            OS_SpinWait(PM_RETRY_WAIT);
        }
        if (result == 0) {
            return;
        }
        OS_SpinWait(PM_RETRY_WAIT);
    }
}

// Locks the command, sends the handshake word and waits for its reply, switches the screens off with the LED set to 2,
// then sends the sleep word (trigger) and the key word (keyIntrData). Returns 1 when busy.
int PMi_SendSleepStart(u32 trigger, u32 keyIntrData) {
    u32 cmd[2];
    cmd[0] = 0x3006000;
    SendPmPxiWordsAndWait(cmd, 1);
    // sw = 1 turns the screens on, sw = 0 off. On: returns 0 and changes nothing when fewer than 8 counts of the shared
    // frame counter have passed since the last turn-off, unless skip is nonzero. led != 0 also sets that LED
    // (waiting for it when isSync is nonzero). Off: stores the counter for that guard. Returns 1 when done.
    while (PMi_SetLCDPower(0, 2, 0, 1) != 1) {
    }
    cmd[0] = (trigger & 0xff) | 0x6200 | 0x2000000;
    cmd[1] = 0x1010000 | (u16) keyIntrData;
    SendPmPxiWordsAndWait(cmd, 2);
    return 0;
}

// Starts a request (command byte and 16-bit data) on the power-management channel; the reply byte goes to res and the
// result to cb.
int SendPmCommandAsync(u32 cmd, u32 data, u16 *res, void (*cb)(u32, u32 *), u32 *arg) {
    u32 e = OS_DisableInterrupts();
    if (!PMi_Lock()) {
        OS_RestoreInterrupts(e);
        return 1;
    }
    gPowerCommand.cb = (void (*)(u32, void *)) cb;
    gPowerCommand.cbArg = arg;
    gPowerCommand.resultPtr = res;
    PMi_SendPxiData((cmd & 0xff) | 0x6100 | 0x2000000);
    PMi_SendPxiData(0x1010000 | (u16) data);
    OS_RestoreInterrupts(e);
    return 0;
}

// Same request, waiting for the reply.
int SendPmCommand(u32 cmd, u32 data, u16 *res) {
    u32 r;
    int ret = SendPmCommandAsync(cmd, data, res, PMi_DummyCallback, &r);
    if (ret != 0) {
        return ret;
    }
    pmWaitFunc();
    return r;
}

// status 1, 2, 3 sends utility command 1, 3, 2; any other value returns 0xffff.
int PMi_SetLEDAsync(u32 status, void (*cb)(u32, u32 *), u32 *arg) {
    u32 utilityCommand;
    switch (status) {
        case 1:
            utilityCommand = 1;
            break;
        case 3:
            utilityCommand = 2;
            break;
        case 2:
            utilityCommand = 3;
            break;
        default:
            utilityCommand = 0;
            break;
    }
    if (utilityCommand == 0) {
        return 0xffff;
    }
    return SendPmCommandAsync(utilityCommand, 0, 0, cb, arg);
}

// PMi_SetLEDAsync, then waits; returns the result.
int PMi_SetLED(u32 status) {
    u32 replyCode;
    int ret = PMi_SetLEDAsync(status, PMi_DummyCallback, &replyCode);
    if (ret != 0) {
        return ret;
    }
    pmWaitFunc();
    return replyCode;
}

// target picks the screen (0, 1, or 2 for both), sw is 1 for on and 0 for off; sends utility command 6/7, 4/5 or 8/9.
// Returns 0xffff for any other pair.
int PM_SetBackLightAsync(u32 target, u32 sw, void (*cb)(u32, u32 *), u32 *arg) {
    u32 utilityCommand = 0;
    if (target == 0) {
        if (sw == 1) {
            utilityCommand = 6;
        }
        if (sw == 0) {
            utilityCommand = 7;
        }
    } else if (target == 1) {
        if (sw == 1) {
            utilityCommand = 4;
        }
        if (sw == 0) {
            utilityCommand = 5;
        }
    } else if (target == 2) {
        if (sw == 1) {
            utilityCommand = 8;
        }
        if (sw == 0) {
            utilityCommand = 9;
        }
    }
    if (utilityCommand == 0) {
        return 0xffff;
    }
    return SendPmCommandAsync(utilityCommand, 0, 0, cb, arg);
}

// PM_SetBackLightAsync, then waits for the reply and returns it.
int PM_SetBackLight(u32 target, u32 sw) {
    u32 replyCode;
    int ret = PM_SetBackLightAsync(target, sw, PMi_DummyCallback, &replyCode);
    if (ret != 0) {
        return ret;
    }
    pmWaitFunc();
    return replyCode;
}

// Sends the power-off utility command (14) and returns.
int PM_ForceToPowerOffAsync(void (*cb)(u32, u32 *), u32 *arg) {
    void (*old)(void) = pmWaitFunc;
    pmWaitFunc = WaitPowerLockWithIrqOffOrIrqMode;
    PrepareLcdForPowerOff();
    pmWaitFunc = old;
    return SendPmCommandAsync(0xe, 0, 0, cb, arg);
}

int ForceToPowerOffAndWait(void) {
    u32 r;
    int ret = PM_ForceToPowerOffAsync(PMi_DummyCallback, &r);
    if (ret != 0) {
        return ret;
    }
    pmWaitFunc = WaitPowerLockWithIrqOff;
    pmWaitFunc();
    pmWaitFunc = WaitPowerLockInIrqMode;
    return r;
}

int PM_ForceToPowerOff(void) {
    if (ForceToPowerOffAndWait() != 0) {
        do {
            OS_SpinWait(PM_RETRY_WAIT);
        } while (ForceToPowerOffAndWait() != 0);
    }
    OS_DisableInterrupts();
    MI_StopAllDma();
    while (1) {
        OS_Halt();
    }
}

// Writes register 2 and waits for the reply; start-up code passes 1 after initialising the microphone.
int PM_SetAmp(u32 status) {
    gPowerCommand.mLcdOnRegisterValue = status;
    return PMi_WriteRegister(status);
}

int PMi_WriteRegister(u32 value) {
    if (!PM_GetLCDPower()) {
        return 0;
    }
    return SendPmCommand(0x10, (u16) value, 0);
}

// Writes register 3 and waits for the reply; the microphone set-up passes 3.
int PM_SetAmpGain(u32 gain) {
    return SendPmCommand(0x11, (u16) gain, 0);
}

// Reads register 0 and stores bit 0x8 through top and bit 0x4 through bottom as 0 or 1. Returns the read result.
int PM_GetBackLight(u32 *top, u32 *bottom) {
    u16 registerValue;
    int ret = SendPmCommand(0xf, 1, &registerValue);
    if (ret != 0) {
        return ret;
    }
    if (top) {
        *top = (registerValue & 8) != 0;
    }
    if (bottom) {
        *bottom = (registerValue & 4) != 0;
    }
    return ret;
}

// Sends one word on tag 8, retrying until the FIFO accepts it.
void PMi_SendPxiData(u32 data) {
    while (PXI_SendWordByFifo(8, data, 0) != 0) {
    }
}

// Runs the pre-sleep callbacks, switches both backlights and the screens off, asks the other processor to sleep (wake
// triggers trigger, key data logic | keyPattern), halts, then restores the screens and runs the post-sleep callbacks.
// When bit 0x8 of trigger is set and IRQ request bit 0x100000 is pending after the wake, it powers off instead of
// restoring.
void PM_GoSleepMode(u32 trigger, u32 logic, u32 keyPattern) {
    int ok = 0;
    u32 dispA;
    u32 led0;
    u32 e;
    u32 mask;
    u32 led1;
    u32 dispB;
    u32 lcd;
    vu32 tick;
    u32 savedIme;
    u16 ime;
    u32 t;
    PMi_ExecuteList(gPowerCommand.preList);
    ime = REG_IME;
    REG_IME = 0;
    e = OS_DisableInterrupts();
    mask = OS_DisableIrqMask(PM_IRQ_ALL);
    OS_SetIrqMask((OS_IsTickAvailable() ? PM_IRQ_VCOUNT : 0) | PM_IRQ_FIFO_RECV);
    OS_RestoreInterrupts(e);
    t = REG_IME;
    REG_IME = 1;
    if (trigger & 8) {
        if (*PM_SHARED_WORD_C40 == 2) {
            trigger &= ~8;
        }
    }
    if (trigger & 0x10) {
        if (CTRDG_IsExisting() == 0) {
            trigger &= ~0x10;
        }
    }
    dispA = *REG_DISPCNT_A;
    dispB = *REG_DISPCNT_B;
    lcd = PM_GetLCDPower();
    while (PM_GetBackLight(&led0, &led1)) {
        OS_SpinWait(PM_RETRY_WAIT);
    }
    while (PM_SetBackLight(2, 0)) {
        OS_SpinWait(PM_RETRY_WAIT);
    }
    tick = *PM_SHARED_FRAME_COUNT;
    do {
        savedIme = *PM_SHARED_FRAME_COUNT;
    } while (tick == savedIme);
    tick = *PM_SHARED_FRAME_COUNT;
    *REG_DISPCNT_A &= ~0x30000;
    *REG_DISPCNT_B &= ~0x10000;
    do {
        savedIme = *PM_SHARED_FRAME_COUNT;
    } while (tick == savedIme);
    tick = *PM_SHARED_FRAME_COUNT;
    do {
        savedIme = *PM_SHARED_FRAME_COUNT;
    } while (tick == savedIme);
    gPowerCommand.mIsSleepEnded = 0;
    PMi_SendSleepStart((u16) (trigger | (led0 ? 0x40 : 0) | (led1 ? 0x80 : 0)), (u16) (logic | keyPattern));
    while (gPowerCommand.mIsSleepEnded == 0) {
        OS_Halt();
    }
    if (trigger & 8) {
        if (REG_IF & PM_IRQ_BIT20) {
            ok = 1;
        }
    }
    if (!ok) {
        if (lcd == 1) {
            while (PMi_SetLCDPower(1, 1, 1, 1) != 1) {
            }
        } else {
            if (PMi_SetLED(1)) {
                do {
                    OS_SpinWait(PM_RETRY_WAIT);
                } while (PMi_SetLED(1));
            }
        }
        *REG_DISPCNT_A = dispA;
        *REG_DISPCNT_B = dispB;
    }
    OS_SpinWait(0x360000);
    OS_DisableInterrupts();
    OS_SetIrqMask(mask);
    OS_RestoreInterrupts(e);
    t = REG_IME;
    REG_IME = ime;
    if (ok) {
        PM_ForceToPowerOff();
    }
    PMi_ExecuteList(gPowerCommand.postList);
}

BOOL PMi_SetLCDPower(int sw, int led, int skip, int isSync) {
    switch (sw) {
        case 1:
            if (skip == 0) {
                if (*PM_SHARED_FRAME_COUNT - gPowerCommand.mLcdOffFrame <= 7) {
                    return 0;
                }
            }
            if (led) {
                if (isSync) {
                    if (PMi_SetLED(led)) {
                        do {
                            OS_SpinWait(PM_RETRY_WAIT);
                        } while (PMi_SetLED(led));
                    }
                } else {
                    if (PMi_SetLEDAsync(led, 0, 0)) {
                        do {
                            OS_SpinWait(PM_RETRY_WAIT);
                        } while (PMi_SetLEDAsync(led, 0, 0));
                    }
                }
            }
            REG_POWCNT |= 1;
            if (PMi_WriteRegister(gPowerCommand.mLcdOnRegisterValue)) {
                do {
                    OS_SpinWait(PM_RETRY_WAIT);
                } while (PMi_WriteRegister(gPowerCommand.mLcdOnRegisterValue));
            }
            break;
        case 0:
            if (PMi_WriteRegister(0)) {
                do {
                    OS_SpinWait(PM_RETRY_WAIT);
                } while (PMi_WriteRegister(0));
            }
            if (*PM_SHARED_FRAME_COUNT - gPowerCommand.mLcdOnFrame <= 2) {
                OS_WaitVBlankIntr();
                OS_WaitVBlankIntr();
            }
            REG_POWCNT &= ~1;
            gPowerCommand.mLcdOffFrame = *PM_SHARED_FRAME_COUNT;
            if (led) {
                if (isSync) {
                    if (PMi_SetLED(led)) {
                        do {
                            OS_SpinWait(PM_RETRY_WAIT);
                        } while (PMi_SetLED(led));
                    }
                } else {
                    if (PMi_SetLEDAsync(led, 0, 0)) {
                        do {
                            OS_SpinWait(PM_RETRY_WAIT);
                        } while (PMi_SetLEDAsync(led, 0, 0));
                    }
                }
            }
            break;
    }
    return 1;
}

// Anything but 1 counts as 0. Switches the screens on or off with no LED change; returns 0 when the turn-on guard of
// PMi_SetLCDPower refuses.
BOOL PM_SetLCDPower(int sw) {
    return PMi_SetLCDPower(sw == 1 ? sw : 0, 0, 0, 1);
}

BOOL PM_GetLCDPower(void) {
    return (REG_POWCNT & 1) != 0;
}

// Puts info last in *listp.
void PMi_AppendList(PMSleepCallbackInfo **listp, PMSleepCallbackInfo *info) {
    PMSleepCallbackInfo *last, *nx;
    if (listp == NULL) {
        return;
    }
    last = *listp;
    if (last == NULL) {
        info->next = NULL;
        *listp = info;
        return;
    }
    nx = last->next;
    while (nx != NULL) {
        last = nx;
        nx = nx->next;
    }
    info->next = nx;
    last->next = info;
}

// Calls PMSleepCallbackInfo.mCallback with mArg for each entry of the list.
void PMi_ExecuteList(PMSleepCallbackInfo *list) {
    if (list == NULL) {
        return;
    }
    do {
        list->func(list->arg);
        list = list->next;
    } while (list != NULL);
}

// Appends info to the list PM_GoSleepMode runs after the wake.
void PM_AppendPostSleepCallback(PMSleepCallbackInfo *info) {
    PMi_AppendList(&gPowerCommand.postList, info);
}

void PrepareLcdForPowerOff(void) {
    OS_SpinWait(0x360000);
    if (PM_GetLCDPower() == 1) {
        return;
    }
    while (PM_SetBackLight(2, 0)) {
        OS_SpinWait(PM_RETRY_WAIT);
    }
    while (!PM_SetLCDPower(1)) {
        OS_SpinWait(10);
    }
}
