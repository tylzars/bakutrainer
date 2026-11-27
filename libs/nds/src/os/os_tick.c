#include <nitro/os.h>

static struct {
    u16 initialized;
    int needReset;
    volatile OSTick counter;
} sTickState;

// Runs once: reserves timer 0, clears gTickOverflowCount, starts timer 0 and installs OSi_CountUpTick for its
// interrupt.
void OS_InitTick(void) {
    if (sTickState.initialized) {
        return;
    }
    sTickState.initialized = TRUE;
    OSi_SetTimerReserved(0);
    sTickState.counter = 0;
    reg_OS_TM0CNT_H = 0;
    reg_OS_TM0CNT_L = 0;
    reg_OS_TM0CNT_H = 0xc1;
    OS_SetIrqFunction(8, OSi_CountUpTick);
    OS_EnableIrqMask(8);
    sTickState.needReset = FALSE;
}

// Returns gTickInitialized.
BOOL OS_IsTickAvailable(void) {
    return sTickState.initialized;
}

void OSi_CountUpTick(void) {
    sTickState.counter++;
    if (sTickState.needReset) {
        reg_OS_TM0CNT_H = 0;
        reg_OS_TM0CNT_L = 0;
        reg_OS_TM0CNT_H = 0xc1;
        sTickState.needReset = FALSE;
    }
    OSi_EnterTimerCallback(0, (void (*)(void *)) OSi_CountUpTick, NULL);
}

// Returns gTickOverflowCount shifted left by 16 plus the timer 0 count, adding 1 to the overflow count when an overflow
// is pending that the count does not yet include.
OSTick OS_GetTick(void) {
    OSIntrMode enabled = OS_DisableInterrupts();
    volatile u16 countL = reg_OS_TM0CNT_L;
    volatile u64 overflows = sTickState.counter & 0x0000ffffffffffffULL;
    if ((reg_OS_IF & 8) && !(countL & 0x8000)) {
        overflows++;
    }
    OS_RestoreInterrupts(enabled);
    return (overflows << 16) | countL;
}
