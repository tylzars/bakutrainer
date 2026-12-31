#include <nitro/os.h>

// Interrupt handler table at the start of data TCM, one entry per interrupt bit (0-21); the dispatcher in ITCM
// jumps through it and OS_SetIrqFunction fills it. The timer bits (3-6) start on the timer callback slots, the DMA
// bits (8-11) on the DMA callback slots, every other bit on the empty handler.
void (*OS_IRQTable[22])(void) = {
    OS_IrqDummy, OS_IrqDummy, OS_IrqDummy, OSi_IrqTimer0, OSi_IrqTimer1, OSi_IrqTimer2, OSi_IrqTimer3, OS_IrqDummy,
    OSi_IrqDma0, OSi_IrqDma1, OSi_IrqDma2, OSi_IrqDma3,   OS_IrqDummy,   OS_IrqDummy,   OS_IrqDummy,   OS_IrqDummy,
    OS_IrqDummy, OS_IrqDummy, OS_IrqDummy, OS_IrqDummy,   OS_IrqDummy,   OS_IrqDummy,
};

// Thread queue OS_WaitIrq sleeps on; the interrupt return path in ITCM wakes it.
OSThreadQueue OSi_IrqThreadQueue;
