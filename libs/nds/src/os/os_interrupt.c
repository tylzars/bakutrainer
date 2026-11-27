// Each function turns the interrupt master enable off around the register update and returns the previous register
// value.

#include <nitro/os.h>

// Writes the interrupt enable mask with interrupts off and returns the previous mask.
OSIrqMask OS_SetIrqMask(OSIrqMask intr) {
    u16 prev = REG_IME;
    u32 old;
    REG_IME = 0;
    old = REG_IE;
    REG_IE = intr;
    (void) REG_IME;
    REG_IME = prev;
    return old;
}

// Sets the bits of intr in the interrupt enable mask and returns the previous mask.
OSIrqMask OS_EnableIrqMask(OSIrqMask intr) {
    u16 prev = REG_IME;
    u32 old;
    REG_IME = 0;
    old = REG_IE;
    REG_IE = old | intr;
    (void) REG_IME;
    REG_IME = prev;
    return old;
}

// Clears the bits of intr in the interrupt enable mask and returns the previous mask.
OSIrqMask OS_DisableIrqMask(OSIrqMask intr) {
    u16 prev = REG_IME;
    u32 old;
    REG_IME = 0;
    old = REG_IE;
    REG_IE = old & ~intr;
    (void) REG_IME;
    REG_IME = prev;
    return old;
}

// Writes the interrupt request flags with interrupts off and returns the previous flags.
OSIrqMask OS_ResetRequestIrqMask(OSIrqMask intr) {
    u16 prev = REG_IME;
    u32 old;
    REG_IME = 0;
    old = REG_IF;
    REG_IF = intr;
    (void) REG_IME;
    REG_IME = prev;
    return old;
}

// Writes the check values at both ends of the interrupt stack.
void OS_SetIrqStackChecker(void) {
    u32 top = HW_DTCM + 0x3f80;
    *(u32 *) (HW_DTCM + 0x3f7c) = 0xfddb597d;
    *(u32 *) (top - (u32) SDK_IRQ_STACKSIZE) = 0x7bf9dd5b;
}
