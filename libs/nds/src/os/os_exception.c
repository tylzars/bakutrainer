#include <nitro/os.h>

static struct {
    u32 handler;
    u32 callbackArg;
    u32 callback;
} sExceptionState;

void OS_InitException(void) {
    u32 handler = *(vu32 *) 0x27ffd9c;
    if (handler >= 0x2600000 && handler < 0x2800000) {
        sExceptionState.handler = handler;
    } else {
        sExceptionState.handler = 0;
    }
    if (sExceptionState.handler == 0) {
        vu8 *dtcm = (vu8 *) 0x27e3000;
        *(vu32 *) 0x27ffd9c = (u32) OSi_ExceptionHandler;
        *(vu32 *) (dtcm + 0xfdc) = (u32) OSi_ExceptionHandler;
    }
    sExceptionState.callback = 0;
}

// Eight words between the state and the context block that no code reads or writes.
u32 gUnusedExceptionWords[8];

static char sExceptionContext[0x80];

// Entry for processor exceptions (abort or undefined instruction). A non-zero first word of sExceptionState (the
// shared-memory word OS_InitException read) is called first, with lr pointing at the `b Lnojump` so it returns
// here. Then r0-r3, the entry sp and lr are pushed on a small stack growing down from the base of main RAM, r0 gets
// the entry sp's low bit and sp moves to that stack. In modes 0x17 and 0x1b (abort, undefined) the context capture
// OSi_GetAndDisplayContext runs. Afterwards the code loops forever either way; the restore of r0-r3, sp (through ip)
// and lr and the return after the loops are never reached. Not compiled: reads the processor mode from CPSR with mrs,
// which C has no expression for.
// clang-format off
asm void OSi_ExceptionHandler(void) {
    ldr ip, =sExceptionState
    ldr ip, [ip]
    cmp ip, #0
    bne Lcall
    b Lskip
Lcall:
    mov lr, pc
Lskip:
    bne Ljump
    b Lnojump
Ljump:
    bx ip
Lnojump:
    ldr ip, =0x2000000
    stmdb ip!, {r0, r1, r2, r3, sp, lr}
    and r0, sp, #1
    mov sp, ip
    mrs r1, cpsr
    and r1, r1, #0x1f
    teq r1, #0x17               // abort mode
    bne Ltry2
    bl OSi_GetAndDisplayContext
    b Ldone
Ltry2:
    teq r1, #0x1b               // undefined-instruction mode
    bne Ldone
    bl OSi_GetAndDisplayContext
Ldone:
    ldr ip, =sExceptionState
    ldr ip, [ip]
    cmp ip, #0
Lspin:
    beq Lspin                   // first word zero: halt here
Lnop:
    mov r0, r0
    b Lnop                      // non-zero: loop forever as well
    // unreachable: both paths above loop forever
    ldmfd sp!, {r0, r1, r2, r3, ip, lr}
    mov sp, ip
    bx lr
}
// clang-format on

// Saves r0 and lr, runs the register capture (OSi_SetExContext) and the hook launcher (OSi_DisplayExContext), then
// returns. Not compiled: saves r0 beside lr and returns with `ldmfd sp!, {r0, lr}; bx lr`. A compiled function saves r0
// only as an interrupt function, which saves every register among r0-r7 it writes (the calls here write r1-r3
// too), and a compiled function that saved lr returns by loading it into pc. It also passes the handler's r0 and
// ip on to OSi_SetExContext, which no C call does.
// clang-format off
asm void OSi_GetAndDisplayContext(void) {
    stmfd sp!, {r0, lr}
    bl OSi_SetExContext
    bl OSi_DisplayExContext
    ldmfd sp!, {r0, lr}
    bx lr
}
// clang-format on

// Captures the faulting context into sExceptionContext. On entry r0 is the entry sp's low bit (set by the handler)
// and ip points at the pushed frame { r0, r1, r2, r3, sp, lr }. Stores CPSR (+0x74), r0 (+0x6c), the pushed r0-r3
// (+4..+0x10), r4-r11 (+0x14) and the frame address (+0x70), then four words read from the address in the frame's
// fifth word with bit 0 cleared (+0x64, +0, +0x34, +0x40). It then briefly writes the second of those words to
// CPSR (IRQ bit set, Thumb bit cleared) to enter that mode and store its sp (+0x38), lr (+0x3c) and SPSR (+0x7c),
// and restores the handler's CPSR.
// Not compiled: reads CPSR and SPSR with mrs and changes mode with msr, which C has no expression for.
// clang-format off
asm void OSi_SetExContext(void) {
    // CPSR and r0
    ldr r1, =sExceptionContext
    mrs r2, cpsr
    str r2, [r1, #0x74]
    str r0, [r1, #0x6c]
    // the pushed r0-r3
    ldr r0, [ip, #0]
    str r0, [r1, #4]
    ldr r0, [ip, #4]
    str r0, [r1, #8]
    ldr r0, [ip, #8]
    str r0, [r1, #0xc]
    ldr r0, [ip, #0xc]
    str r0, [r1, #0x10]
    // r2 = the frame's fifth word, bit 0 cleared; r4-r11 and the frame address
    ldr r2, [ip, #0x10]
    bic r2, r2, #1
    add r0, r1, #0x14
    stmia r0, {r4, r5, r6, r7, r8, r9, r10, r11}
    str ip, [r1, #0x70]
    // four words from r2
    ldr r0, [r2, #0]
    str r0, [r1, #0x64]
    ldr r3, [r2, #4]
    str r3, [r1, #0]
    ldr r0, [r2, #8]
    str r0, [r1, #0x34]
    ldr r0, [r2, #0xc]
    str r0, [r1, #0x40]
    // that mode's sp, lr and SPSR
    mrs r0, cpsr
    orr r3, r3, #0x80
    bic r3, r3, #0x20
    msr cpsr_fsxc, r3           // enter the captured mode
    str sp, [r1, #0x38]
    str lr, [r1, #0x3c]
    mrs r2, spsr
    str r2, [r1, #0x7c]
    msr cpsr_fsxc, r0           // back to the handler's mode
    bx lr
}
// clang-format on

// If the third word of sExceptionState is non-zero, calls that function in system mode with IRQ masked (CPSR 0x9f)
// on the caller's stack: pushes system mode's own sp and the caller's CPSR there, calls OS_EnableProtectionUnit, then
// jumps to the function with r0 = sExceptionContext, r1 = the second word and lr preset to the `bl
// OS_DisableProtectionUnit` after it (its address held as a constant). After the function returns, calls
// OS_DisableProtectionUnit, restores system mode's sp and the caller's CPSR and returns. Not compiled: switches to
// system mode and back with mrs/msr, which C has no expression for.
// clang-format off
asm void OSi_DisplayExContext(void) {
    // third word zero: return
    stmfd sp!, {r3, lr}
    ldr r0, =sExceptionState
    ldr r0, [r0, #8]
    cmp r0, #0
    ldmeqfd sp!, {r3, pc}
    // system mode with IRQ masked, still on the caller's stack; push system mode's sp and the caller's CPSR
    mrs r2, cpsr
    mov r0, sp
    ldr r1, =0x9f
    msr cpsr_fsxc, r1
    mov r1, sp
    mov sp, r0
    stmfd sp!, {r1, r2}
    bl OS_EnableProtectionUnit
    // call the function, returning to Lret
    ldr r0, =sExceptionContext
    ldr r1, =sExceptionState+4
    ldr r1, [r1, #0]
    ldr ip, =sExceptionState+8
    ldr ip, [ip, #0]
    ldr lr, =Lret
    bx ip
Lret:
    // restore system mode's sp and the caller's CPSR
    bl OS_DisableProtectionUnit
    ldmfd sp!, {r1, r2}
    mov sp, r1
    msr cpsr_fsxc, r2
    ldmfd sp!, {r3, pc}
}
// clang-format on
