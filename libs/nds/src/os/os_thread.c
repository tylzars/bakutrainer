// Thread bookkeeping. The thread-info block holds the scheduler state, the current-thread pointer, the thread
// list, the idle and main threads and the idle thread's stack.
#include <nitro/os.h>
#include <nitro/cp.h>
#include <nitro/mi.h>

typedef struct {
    void (*switchHook)(OSThread *, OSThread *);
    u32 schedulerLock;
    OSThread **pCurrent;
    u32 initialized;
    u32 mUnk_10;
    u32 mUnk_14;
    u32 mUnk_18;
    u32 exitStack;
    u32 lastThreadId;
    OSThreadInfo ti;
} OSThreadSys;

OSThreadSys data_020ca70c;

#define OS_IRQ_MODE 0x12
#define STACK_CHECK_BOTTOM 0xfddb597d
#define STACK_CHECK_TOP 0x7bf9dd5b
#define IRQ_STACK_BOTTOM (HW_DTCM + 0x3f80 - (u32) SDK_IRQ_STACKSIZE)

// Adds 1 to the thread id counter and returns the new value.
u32 OSi_GetUnusedThreadId(void) {
    return ++data_020ca70c.lastThreadId;
}

// Inserts thread into queue behind the threads of equal or lower OSThread.mPriority value, and does nothing when it is
// already in it.
void OSi_InsertLinkToQueue(OSThreadQueue *queue, OSThread *thread) {
    OSThread *t = queue->head;
    OSThread *prev;
    while (t != NULL && t->priority <= thread->priority) {
        if (t == thread) {
            return;
        }
        t = t->link.next;
    }
    if (t == NULL) {
        prev = queue->tail;
        if (prev == NULL) {
            queue->head = thread;
        } else {
            prev->link.next = thread;
        }
        thread->link.prev = prev;
        thread->link.next = NULL;
        queue->tail = thread;
    } else {
        prev = t->link.prev;
        if (prev == NULL) {
            queue->head = thread;
        } else {
            prev->link.next = thread;
        }
        thread->link.prev = prev;
        thread->link.next = t;
        t->link.prev = thread;
    }
}

// Takes the first thread out of queue and returns it, or returns 0 when the queue is empty.
OSThread *OSi_RemoveLinkFromQueue(OSThreadQueue *queue) {
    OSThread *thread = queue->head;
    if (thread != NULL) {
        OSThread *next = thread->link.next;
        queue->head = next;
        if (next != NULL) {
            next->link.prev = NULL;
        } else {
            queue->tail = NULL;
            thread->queue = NULL;
        }
    }
    return thread;
}

OSThread *OSi_RemoveSpecifiedLinkFromQueue(OSThreadQueue *queue, OSThread *thread) {
    OSThread *t;
    OSThread *next;
    OSThread *prev;
    prev = queue->head;
    t = prev;
    while (t != NULL) {
        next = t->link.next;
        if (t == thread) {
            if (prev == t) {
                prev = t->link.prev;
                queue->head = next;
            } else {
                prev = t->link.prev;
                prev->link.next = next;
            }
            if (queue->tail == t) {
                queue->tail = prev;
            } else {
                next->link.prev = prev;
            }
            break;
        }
        t = next;
    }
    return t;
}

// Takes the first mutex out of queue and returns it, or returns 0 when the queue is empty.
OSMutex *OSi_RemoveMutexLinkFromQueue(OSMutexQueue *queue) {
    OSMutex *mutex = queue->head;
    if (mutex != NULL) {
        OSMutex *next = mutex->link.next;
        queue->head = next;
        if (next != NULL) {
            next->link.prev = NULL;
        } else {
            queue->tail = NULL;
        }
    }
    return mutex;
}

// Links thread into the thread list in increasing OSThread.mPriority.
void OSi_InsertThreadToList(OSThread *thread) {
    OSThread *current;
    OSThread *prev = NULL;
    OSThread *head = data_020ca70c.ti.list;
    current = head;
    while (current != NULL && current->priority < thread->priority) {
        prev = current;
        current = current->next;
    }
    if (prev == NULL) {
        thread->next = head;
        data_020ca70c.ti.list = thread;
    } else {
        thread->next = prev->next;
        prev->next = thread;
    }
}

// Unlinks thread from the thread list.
void OSi_RemoveThreadFromList(OSThread *thread) {
    OSThread *prev = NULL;
    OSThread *current = data_020ca70c.ti.list;
    while (current != NULL && current != thread) {
        prev = current;
        current = current->next;
    }
    if (prev == NULL) {
        data_020ca70c.ti.list = thread->next;
    } else {
        prev->next = thread->next;
    }
}

// Switches to the first ready thread when that is not the current one. Inside an interrupt, or with the scheduler
// disabled, it only notes that a switch is due.
void OSi_RescheduleThread(void) {
    OSThreadInfo *system;
    OSThread *next;
    OSThread *cur;
    if (data_020ca70c.schedulerLock != 0) {
        return;
    }
    system = &data_020ca70c.ti;
    if (data_020ca70c.ti.irqDepth != 0 || OS_GetProcMode() == OS_IRQ_MODE) {
        system->isNeedRescheduling = TRUE;
        return;
    }
    cur = *data_020ca70c.pCurrent;
    next = OS_SelectThread();
    if (cur == next || next == NULL) {
        return;
    }
    if (cur->state != THREAD_STATE_FINISHED) {
        if (OS_SaveContext(&cur->context) != 0) {
            return;
        }
    }
    if (data_020ca70c.switchHook != NULL) {
        data_020ca70c.switchHook(cur, next);
    }
    if (system->switchCallback != NULL) {
        system->switchCallback(cur, next);
    }
    data_020ca70c.ti.current = next;
    OS_LoadContext(&next->context);
}

// Sets up the thread system once: the main thread record and the idle thread.
void OS_InitThread(void) {
    u32 stackTop;
    if (data_020ca70c.initialized != 0) {
        return;
    }
    data_020ca70c.initialized = TRUE;
    data_020ca70c.pCurrent = &data_020ca70c.ti.current;
    data_020ca70c.ti.mainThread.priority = 0x10;
    data_020ca70c.ti.mainThread.id = 0;
    data_020ca70c.ti.mainThread.state = THREAD_STATE_RUNNABLE;
    data_020ca70c.ti.mainThread.next = NULL;
    data_020ca70c.ti.mainThread.profiler = NULL;
    data_020ca70c.ti.list = &data_020ca70c.ti.mainThread;
    data_020ca70c.ti.current = &data_020ca70c.ti.mainThread;
    if ((s32) SDK_SYS_STACKSIZE > 0) {
        stackTop = IRQ_STACK_BOTTOM - (s32) SDK_SYS_STACKSIZE;
    } else {
        stackTop = 0x27e0080 - (s32) SDK_SYS_STACKSIZE;
    }
    data_020ca70c.ti.mainThread.stackBottom = IRQ_STACK_BOTTOM;
    data_020ca70c.ti.mainThread.stackTop = stackTop;
    data_020ca70c.ti.mainThread.stackWarningOffset = 0;
    *(u32 *) (data_020ca70c.ti.mainThread.stackBottom - 4) = STACK_CHECK_BOTTOM;
    *(u32 *) data_020ca70c.ti.mainThread.stackTop = STACK_CHECK_TOP;
    data_020ca70c.ti.mainThread.joinQueue.tail = NULL;
    data_020ca70c.ti.mainThread.joinQueue.head = NULL;
    data_020ca70c.ti.isNeedRescheduling = FALSE;
    data_020ca70c.ti.irqDepth = 0;
    *(void **) 0x27fffa0 = &data_020ca70c.ti.isNeedRescheduling;
    OS_SetSwitchThreadCallback(NULL);
    OS_CreateThread(&data_020ca70c.ti.idleThread, (void (*)(void *)) OSi_IdleThreadProc, NULL,
                    data_020ca70c.ti.idleStack + sizeof(data_020ca70c.ti.idleStack), sizeof(data_020ca70c.ti.idleStack),
                    0x1f);
    data_020ca70c.ti.idleThread.priority = 0x20;
    data_020ca70c.ti.idleThread.state = THREAD_STATE_RUNNABLE;
}

static inline void OS_InitThreadQueue(OSThreadQueue *queue) {
    queue->head = queue->tail = NULL;
}

// Sets up thread to run func with arg on the given stack at priority prio, and links it into the thread list.
void OS_CreateThread(OSThread *thread, void (*func)(void *), void *arg, void *stack, u32 stackSize, u32 prio) {
    OSIntrMode enabled = OS_DisableInterrupts();
    u32 stackTop;
    u32 id = OSi_GetUnusedThreadId();
    thread->priority = prio;
    thread->id = id;
    thread->state = THREAD_STATE_PARKED;
    thread->profiler = NULL;
    OSi_InsertThreadToList(thread);
    thread->stackBottom = (u32) stack;
    stackTop = (u32) stack - stackSize;
    thread->stackTop = stackTop;
    thread->stackWarningOffset = 0;
    *(u32 *) (thread->stackBottom - 4) = STACK_CHECK_BOTTOM;
    *(u32 *) thread->stackTop = STACK_CHECK_TOP;
    OS_InitThreadQueue(&thread->joinQueue);
    OS_InitContext(&thread->context, (u32) func, (u32) stack - 4);
    thread->context.r[0] = (u32) arg;
    thread->context.lr = (u32) OS_ExitThread;
    MI_CpuClear32((void *) (stackTop + 4), stackSize - 8);
    thread->mutex = NULL;
    thread->mutexQueue.head = NULL;
    thread->mutexQueue.tail = NULL;
    OS_SetThreadDestructor(thread, NULL);
    thread->queue = NULL;
    thread->link.next = NULL;
    thread->link.prev = NULL;
    MI_CpuClear32(&thread->specific, sizeof(thread->specific));
    thread->alarmForSleep = NULL;
    OS_RestoreInterrupts(enabled);
}

// Ends the current thread.
void OS_ExitThread(void) {
    OS_DisableInterrupts();
    OSi_ExitThread_ArgSpecified(data_020ca70c.ti.current, NULL);
}

void OSi_ExitThread_ArgSpecified(OSThread *thread, void *arg) {
    if (data_020ca70c.exitStack != 0) {
        OS_InitContext(&thread->context, (u32) OSi_ExitThread, data_020ca70c.exitStack);
        thread->context.r[0] = (u32) arg;
        thread->context.cpsr |= 0x80;
        thread->state = THREAD_STATE_RUNNABLE;
        OS_LoadContext(&thread->context);
    } else {
        OSi_ExitThread(arg);
    }
}

// Runs and clears OSThread.mDestructor of the current thread with arg, then ends the thread.
void OSi_ExitThread(void *arg) {
    OSThread *current = *data_020ca70c.pCurrent;
    void (*dtor)(void *) = current->destructor;
    if (dtor != NULL) {
        current->destructor = NULL;
        dtor(arg);
        OS_DisableInterrupts();
    }
    OSi_ExitThread_Destroy();
}

// Releases the mutexes of the current thread, unlists it, marks it terminated, wakes the threads joining it and
// switches away for good.
void OSi_ExitThread_Destroy(void) {
    OSThread *current = *data_020ca70c.pCurrent;
    OS_DisableScheduler();
    OSi_UnlockAllMutex(current);
    if (current->queue != NULL) {
        OSi_RemoveSpecifiedLinkFromQueue(current->queue, current);
    }
    OSi_RemoveThreadFromList(current);
    current->state = THREAD_STATE_FINISHED;
    OS_WakeupThread(&current->joinQueue);
    OS_EnableScheduler();
    OS_RescheduleThread();
    OS_Terminate();
}

// Puts the current thread to sleep, on queue when there is one, and switches to another thread.
void OS_SleepThread(OSThreadQueue *queue) {
    OSIntrMode enabled = OS_DisableInterrupts();
    OSThread *cur = *data_020ca70c.pCurrent;
    if (queue != NULL) {
        cur->queue = queue;
        OSi_InsertLinkToQueue(queue, cur);
    }
    cur->state = THREAD_STATE_PARKED;
    OSi_RescheduleThread();
    OS_RestoreInterrupts(enabled);
}

// Makes every thread on queue ready and empties the queue.
void OS_WakeupThread(OSThreadQueue *queue) {
    OSIntrMode enabled = OS_DisableInterrupts();
    if (queue->head != NULL) {
        while (queue->head != NULL) {
            OSThread *t = OSi_RemoveLinkFromQueue(queue);
            t->state = THREAD_STATE_RUNNABLE;
            t->queue = NULL;
            t->link.next = NULL;
            t->link.prev = NULL;
        }
        queue->tail = NULL;
        queue->head = NULL;
        OSi_RescheduleThread();
    }
    OS_RestoreInterrupts(enabled);
}

// Makes thread ready.
void OS_WakeupThreadDirect(OSThread *thread) {
    OSIntrMode enabled = OS_DisableInterrupts();
    thread->state = THREAD_STATE_RUNNABLE;
    OSi_RescheduleThread();
    OS_RestoreInterrupts(enabled);
}

// Returns the first ready thread of the thread list, or 0.
OSThread *OS_SelectThread(void) {
    OSThread *thread = data_020ca70c.ti.list;
    while (thread != NULL && thread->state != THREAD_STATE_RUNNABLE) {
        thread = thread->next;
    }
    return thread;
}

void OS_RescheduleThread(void) {
    OSIntrMode e = OS_DisableInterrupts();
    OSi_RescheduleThread();
    OS_RestoreInterrupts(e);
}

// Gives thread the priority prio and relists it. Returns 0 for the idle thread and for a thread that is not listed.
BOOL OS_SetThreadPriority(OSThread *thread, u32 prio) {
    OSThread *current = data_020ca70c.ti.list;
    OSThread *prev = NULL;
    OSIntrMode enabled = OS_DisableInterrupts();
    while (current != NULL && current != thread) {
        prev = current;
        current = current->next;
    }
    if (current == NULL || current == &data_020ca70c.ti.idleThread) {
        OS_RestoreInterrupts(enabled);
        return FALSE;
    }
    if (current->priority != prio) {
        if (prev == NULL) {
            data_020ca70c.ti.list = thread->next;
        } else {
            prev->next = thread->next;
        }
        thread->priority = prio;
        OSi_InsertThreadToList(thread);
        OSi_RescheduleThread();
    }
    OS_RestoreInterrupts(enabled);
    return TRUE;
}

// Returns OSThread.mPriority of thread.
u32 OS_GetThreadPriority(const OSThread *thread) {
    return thread->priority;
}

void *OS_SetSwitchThreadCallback(void (*callback)(OSThread *, OSThread *)) {
    OSIntrMode enabled = OS_DisableInterrupts();
    void *old = (void *) data_020ca70c.ti.switchCallback;
    data_020ca70c.ti.switchCallback = callback;
    OS_RestoreInterrupts(enabled);
    return old;
}

// Thread function of the idle thread: enables interrupts, then halts in an endless loop.
void OSi_IdleThreadProc(void) {
    OS_EnableInterrupts();
    while (1) {
        OS_Halt();
    }
}

// Raises the scheduler disable count and returns its previous value.
u32 OS_DisableScheduler(void) {
    OSIntrMode enabled = OS_DisableInterrupts();
    u32 cnt = data_020ca70c.schedulerLock;
    u32 old;
    if (cnt < 0xffffffff) {
        old = cnt;
        data_020ca70c.schedulerLock = cnt + 1;
    }
    OS_RestoreInterrupts(enabled);
    return old;
}

// Lowers the scheduler disable count when it is not 0 and returns its previous value.
u32 OS_EnableScheduler(void) {
    OSIntrMode enabled = OS_DisableInterrupts();
    u32 old = 0;
    u32 cnt = data_020ca70c.schedulerLock;
    if (cnt != 0) {
        old = cnt;
        data_020ca70c.schedulerLock = cnt - 1;
    }
    OS_RestoreInterrupts(enabled);
    return old;
}

// Stores dtor in OSThread.mDestructor.
void OS_SetThreadDestructor(OSThread *thread, void (*destructor)(void *)) {
    thread->destructor = destructor;
}

// Fills a context record for a fresh start: +0x40 = newpc + 4 (OS_LoadContext resumes 4 below it), +0x44 = newsp,
// the sp slot +0x38 = newsp - 0x40, lowered by 4 more if that leaves bit 2 set; the CPSR slot +0 = 0x3f if newpc
// has bit 0 set, else 0x1f; r0-r12 (+4..+0x34) and lr (+0x3c) are zeroed.
// Not compiled: at chk, `beq arm` uses the flags of the `ands` before the split, yet chk sets no flags and is
// reached two ways (`b chk`, and the fall-through after `mov r1, #0x3f`). The compiler leaves a branch with no
// flag-setting instruction in its block only right after a call to a float or double compare helper, or when the
// branch merge pass deletes that instruction as a repeat of the one ending the block's single predecessor; such a
// block never gains a predecessor afterwards.
// clang-format off
asm void OS_InitContext(OSContext *context, u32 newpc, u32 newsp) {
    // resume address and stack top
    add r1, r1, #4
    str r1, [r0, #0x40]
    str r2, [r0, #0x44]
    // sp slot: newsp - 0x40, lowered by 4 if bit 2 is set
    sub r2, r2, #0x40
    tst r2, #4
    bne sp_adj
    b sp_done
sp_adj:
    sub r2, r2, #4
sp_done:
    str r2, [r0, #0x38]
    // CPSR slot: 0x3f for an odd newpc, 0x1f for an even one
    ands r1, r1, #1
    bne thumb
    b chk
thumb:
    mov r1, #0x3f
chk:
    beq arm
    b store
arm:
    mov r1, #0x1f
store:
    str r1, [r0, #0]
    // zero r0-r12 and lr
    mov r1, #0
    str r1, [r0, #4]
    str r1, [r0, #8]
    str r1, [r0, #0xc]
    str r1, [r0, #0x10]
    str r1, [r0, #0x14]
    str r1, [r0, #0x18]
    str r1, [r0, #0x1c]
    str r1, [r0, #0x20]
    str r1, [r0, #0x24]
    str r1, [r0, #0x28]
    str r1, [r0, #0x2c]
    str r1, [r0, #0x30]
    str r1, [r0, #0x34]
    str r1, [r0, #0x3c]
    bx lr
}
// clang-format on

// Saves the caller's state in the context record at r0: the divider and square-root registers at +0x48, CPSR at
// +0, the supervisor-mode sp at +0x44, r0-lr at +4..+0x3c (the r0 slot holds 1, the r1 slot ctx + 4 and the r2
// slot the CPSR value) and, at +0x40, the address 4 bytes past the final `bx lr`. Returns 0. OS_LoadContext
// resumes at that address minus 4, the `bx lr`, with r0 = 1, so the caller sees a second return of 1.
// Not compiled: reads CPSR with mrs and changes mode with msr, which C has no expression for.
// clang-format off
asm u32 OS_SaveContext(OSContext *context) {
    // divider and square-root registers to +0x48
    stmfd sp!, {r0, lr}
    add r0, r0, #0x48
    ldr r1, =CP_SaveContext
    blx r1
    ldmfd sp!, {r0, lr}
    // CPSR to +0; r1 = record + 4
    add r1, r0, #0
    mrs r2, cpsr
    str r2, [r1], #4
    // supervisor-mode sp to +0x44
    mov r0, #0xd3
    msr cpsr_c, r0
    str sp, [r1, #0x40]
    msr cpsr_c, r2
    // r0-lr to +4..+0x3c with r0 = 1, the resume address to +0x40
    mov r0, #1
    stmia r1, {r0, r1, r2, r3, r4, r5, r6, r7, r8, r9, r10, r11, ip, sp, lr}
    add r0, pc, #8
    str r0, [r1, #0x3c]
    // direct return: 0
    mov r0, #0
    bx lr
}
// clang-format on

// Resumes the context record at r0 (made by OS_SaveContext): restores the divider and square-root registers from
// +0x48, enters supervisor mode with IRQ and FIQ masked, loads SPSR from the saved CPSR (+0), the supervisor sp
// from +0x44 and lr from +0x40, then r0-r12 and the user/system-bank sp and lr from +4..+0x3c, and returns to
// lr - 4 with CPSR restored from SPSR.
// Not compiled: writes CPSR and SPSR with msr, which C has no expression for, and returns with
// `subs pc, lr, #4`.
// clang-format off
asm void OS_LoadContext(OSContext *context) {
    // divider and square-root registers from +0x48
    stmfd sp!, {r0, lr}
    add r0, r0, #0x48
    ldr r1, =CPi_RestoreContext
    blx r1
    ldmfd sp!, {r0, lr}
    // supervisor mode, IRQ and FIQ masked
    mrs r1, cpsr
    bic r1, r1, #0x1f
    orr r1, r1, #0xd3
    msr cpsr_c, r1
    // SPSR = saved CPSR; supervisor sp and lr (the resume address + 4) from the record
    ldr r1, [r0], #4
    msr spsr_fsxc, r1
    ldr sp, [r0, #0x40]
    ldr lr, [r0, #0x3c]
    // user/system-bank r0-lr, then return to lr - 4 with CPSR = SPSR
    ldmia r0, {r0, r1, r2, r3, r4, r5, r6, r7, r8, r9, r10, r11, ip, sp, lr}^
    mov r0, r0
    subs pc, lr, #4
}
// clang-format on
