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
    *(vu16 *) 0x4000102 = 0;
    *(vu16 *) 0x4000100 = 0;
    *(vu16 *) 0x4000102 = 0xc1;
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
        *(vu16 *) 0x4000102 = 0;
        *(vu16 *) 0x4000100 = 0;
        *(vu16 *) 0x4000102 = 0xc1;
        sTickState.needReset = FALSE;
    }
    OSi_EnterTimerCallback(0, (void (*)(void *)) OSi_CountUpTick, NULL);
}

// Returns gTickOverflowCount shifted left by 16 plus the timer 0 count, adding 1 to the overflow count when an overflow
// is pending that the count does not yet include.
OSTick OS_GetTick(void) {
    OSIntrMode enabled = OS_DisableInterrupts();
    volatile u16 countL = *(vu16 *) 0x4000100;
    volatile u64 overflows = sTickState.counter & 0x0000ffffffffffffULL;
    if ((*(vu32 *) 0x4000214 & 8) && !(countL & 0x8000)) {
        overflows++;
    }
    OS_RestoreInterrupts(enabled);
    return (overflows << 16) | countL;
}
