#include <nitro/os.h>

// One callback slot: function, "stay enabled" flag, argument.
typedef struct {
    void (*fn)(void *);
    u32 keep;
    void *arg;
} IrqSlot;

// DMA slots 0-3 followed by timer slots 4-7.
IrqSlot data_020ca6a8[8];

#define TIMER_SLOTS (&data_020ca6a8[4])

// Interrupt bit number of each slot.
u16 data_020644a8[8] = {8, 9, 10, 11, 3, 4, 5, 6};

#define IRQ_CHECK_FLAGS (*(vu32 *) (HW_DTCM + 0x3ff8))

// Optionally clears the bits irqFlags of the IRQ check flag, then sleeps the thread until one of them is set.
void OS_WaitIrq(BOOL clear, OSIrqMask irqFlags) {
    OSIntrMode enabled = OS_DisableInterrupts();
    if (clear) {
        IRQ_CHECK_FLAGS &= ~irqFlags;
    }
    OS_RestoreInterrupts(enabled);
    while ((irqFlags & IRQ_CHECK_FLAGS) == 0) {
        OS_SleepThread(&data_027e0060);
    }
}

void OS_IrqDummy(void) {}

// Runs and clears the callback of entry index, marks its interrupt as handled and disables it again unless the entry
// stays enabled.
void OSi_IrqCallback(int index) {
    u32 bit = 1 << data_020644a8[index];
    void (*fn)(void *) = data_020ca6a8[index].fn;
    data_020ca6a8[index].fn = 0;
    if (fn != 0) {
        fn(data_020ca6a8[index].arg);
    }
    IRQ_CHECK_FLAGS |= bit;
    if (data_020ca6a8[index].keep == 0) {
        OS_DisableIrqMask(bit);
    }
}

void OSi_IrqDma0(void) {
    OSi_IrqCallback(0);
}
void OSi_IrqDma1(void) {
    OSi_IrqCallback(1);
}
void OSi_IrqDma2(void) {
    OSi_IrqCallback(2);
}
void OSi_IrqDma3(void) {
    OSi_IrqCallback(3);
}
void OSi_IrqTimer0(void) {
    OSi_IrqCallback(4);
}
void OSi_IrqTimer1(void) {
    OSi_IrqCallback(5);
}
void OSi_IrqTimer2(void) {
    OSi_IrqCallback(6);
}
void OSi_IrqTimer3(void) {
    OSi_IrqCallback(7);
}

// Empties the queue of threads waiting for an interrupt.
void OS_InitIrqTable(void) {
    data_027e0060.tail = 0;
    data_027e0060.head = 0;
}

// Sets the handler for each interrupt bit in intrBit. DMA and timer bits register a callback with no argument.
void OS_SetIrqFunction(OSIrqMask intrBit, void (*function)(void)) {
    int irqNo;
    IrqSlot *s;
    for (irqNo = 0; irqNo < 22; irqNo++, intrBit >>= 1) {
        if (intrBit & 1) {
            s = 0;
            if (irqNo >= 8 && irqNo <= 11) {
                s = &data_020ca6a8[irqNo - 8];
            } else if (irqNo >= 3 && irqNo <= 6) {
                s = &data_020ca6a8[irqNo + 1];
            } else {
                ((void (**)(void)) SDK_AUTOLOAD_DTCM_START)[irqNo] = function;
            }
            if (s != 0) {
                s->fn = (void (*)(void *)) function;
                s->arg = 0;
                s->keep = 1;
            }
        }
    }
}

// Registers callback with arg for DMA channel dmaNo and enables its interrupt; the interrupt is only disabled again
// after the callback when it was not already enabled.
void OSi_EnterDmaCallback(int dmaNo, void (*callback)(void *), void *arg) {
    u32 irqBit = 1 << (dmaNo + 8);
    data_020ca6a8[dmaNo].fn = callback;
    data_020ca6a8[dmaNo].arg = arg;
    data_020ca6a8[dmaNo].keep = OS_EnableIrqMask(irqBit) & irqBit;
}

// Registers callback with arg for timer timerNo and enables its interrupt, which stays enabled afterwards.
void OSi_EnterTimerCallback(int timerNo, void (*callback)(void *), void *arg) {
    TIMER_SLOTS[timerNo].fn = callback;
    TIMER_SLOTS[timerNo].arg = arg;
    OS_EnableIrqMask(1 << (timerNo + 3));
    TIMER_SLOTS[timerNo].keep = 1;
}
