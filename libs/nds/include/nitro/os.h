#pragma once

#include "types.h"

// Registers this module reads and writes.
#define reg_OS_TM0CNT_L (*(vu16 *) 0x04000100)
#define reg_OS_TM0CNT_H (*(vu16 *) 0x04000102)
#define reg_OS_TM1CNT_L (*(vu16 *) 0x04000104)
#define reg_OS_TM1CNT_H (*(vu16 *) 0x04000106)
#define reg_OS_IME (*(vu16 *) 0x04000208)
#define reg_OS_IF (*(vu32 *) 0x04000214)

#ifdef __cplusplus
extern "C" {
#endif

// Start of the fast data memory (DTCM) and the stack sizes; the linker provides them.
extern char SDK_AUTOLOAD_DTCM_START[];
extern char SDK_IRQ_STACKSIZE[];
extern char SDK_SYS_STACKSIZE[];
#define HW_DTCM ((u32) SDK_AUTOLOAD_DTCM_START)
// The interrupt check flags: a word near the top of DTCM that OS_WaitIrq waits on and the handlers set.
#define IRQ_CHECK_FLAGS (*(vu32 *) (HW_DTCM + 0x3ff8))

// Hardware registers (ARM9).
#define REG_EXMEMCNT (*(vu16 *) 0x4000204)
#define REG_IME (*(vu16 *) 0x4000208)
#define REG_IE (*(vu32 *) 0x4000210)
#define REG_IF (*(vu32 *) 0x4000214)

typedef u32 OSIntrMode;
typedef u32 OSIrqMask;
typedef u64 OSTick;
typedef s32 OSArenaId;
typedef s32 OSHeapHandle;

typedef struct OSThread OSThread;
typedef struct OSMutex OSMutex;
typedef struct OSAlarm OSAlarm;

typedef struct {
    /* 00 */ OSThread *head;
    /* 04 */ OSThread *tail;
} OSThreadQueue;

typedef struct {
    /* 00 */ OSMutex *head;
    /* 04 */ OSMutex *tail;
} OSMutexQueue;

typedef struct {
    /* 00 */ OSThread *prev;
    /* 04 */ OSThread *next;
} OSThreadLink;

typedef struct {
    /* 00 */ OSMutex *next;
    /* 04 */ OSMutex *prev;
} OSMutexLink;

// Register state saved for a thread.
typedef struct {
    /* 00 */ u32 cpsr;
    /* 04 */ u32 r[13];
    /* 38 */ u32 sp;
    /* 3c */ u32 lr;
    /* 40 */ u32 pc_plus4;
    /* 44 */ u32 sp_svc;
    /* 48 */ u32 cp_context[7];
} OSContext; /* 64 */

#define THREAD_STATE_PARKED 0
#define THREAD_STATE_RUNNABLE 1
#define THREAD_STATE_FINISHED 2

struct OSThread {
    /* 00 */ OSContext context;
    /* 64 */ u32 state;
    /* 68 */ OSThread *next;
    /* 6c */ u32 id;
    /* 70 */ u32 priority;
    /* 74 */ void *profiler;
    /* 78 */ OSThreadQueue *queue;
    /* 7c */ OSThreadLink link;
    /* 84 */ OSMutex *mutex;
    /* 88 */ OSMutexQueue mutexQueue;
    /* 90 */ u32 stackTop;
    /* 94 */ u32 stackBottom;
    /* 98 */ u32 stackWarningOffset;
    /* 9c */ OSThreadQueue joinQueue;
    /* a4 */ void *specific[3];
    /* b0 */ OSAlarm *alarmForSleep;
    /* b4 */ void (*destructor)(void *);
    /* b8 */ void *userParameter;
    /* bc */ int systemErrno;
}; /* c0 */

// Thread-info block: scheduler state, current thread, thread list, switch callback, the idle and main threads and
// the idle thread's stack.
typedef struct {
    /* 00 */ u16 isNeedRescheduling;
    /* 02 */ u16 irqDepth;
    /* 04 */ OSThread *current;
    /* 08 */ OSThread *list;
    /* 0c */ void (*switchCallback)(OSThread *, OSThread *);
    /* 10 */ OSThread idleThread;
    /* d0 */ OSThread mainThread;
    /* 190 */ u8 idleStack[0xc8];
} OSThreadInfo;

extern OSThreadInfo OSi_ThreadInfo;

struct OSMutex {
    /* 00 */ OSThreadQueue queue;
    /* 08 */ OSThread *thread;
    /* 0c */ s32 count;
    /* 10 */ OSMutexLink link;
}; /* 18 */

typedef struct {
    /* 00 */ OSThreadQueue queueSend;
    /* 08 */ OSThreadQueue queueReceive;
    /* 10 */ void **msgArray;
    /* 14 */ s32 msgCount;
    /* 18 */ s32 firstIndex;
    /* 1c */ s32 usedCount;
} OSMessageQueue; /* 20 */

#define OS_MESSAGE_NOBLOCK 0
#define OS_MESSAGE_BLOCK 1

// Hardware lock word shared between the processors.
typedef struct {
    /* 00 */ u32 lockFlag;
    /* 04 */ u16 ownerID;
    /* 06 */ u16 extension;
} OSLockWord;

struct OSAlarm {
    /* 00 */ void (*handler)(void *);
    /* 04 */ void *arg;
    /* 08 */ u32 tag;
    /* 0c */ u64 fire;
    /* 14 */ OSAlarm *prev;
    /* 18 */ OSAlarm *next;
    /* 1c */ u64 period;
    /* 24 */ u64 start;
}; /* 2c */

// Owner information from the firmware settings.
typedef struct {
    /* 00 */ u8 language;
    /* 01 */ u8 favoriteColor;
    /* 02 */ u8 birthMonth;
    /* 03 */ u8 birthDay;
    /* 04 */ u16 nickName[10];
    /* 18 */ u16 nickNameEnd;
    /* 1a */ u16 nickNameLength;
    /* 1c */ u16 comment[26];
    /* 50 */ u16 commentEnd;
    /* 52 */ u16 commentLength;
} OSOwnerInfo; /* 54 */

// Arenas.
#define MEM_REGION_MAIN_RAM 0
#define MEM_REGION_MAIN_RAM_EXTRA 2
#define MEM_REGION_ITCM 3
#define MEM_REGION_DTCM 4
#define MEM_REGION_SHARED 5
#define MEM_REGION_WRAM 6

// Heap cell header.
typedef struct Cell {
    /* 00 */ struct Cell *prev;
    /* 04 */ struct Cell *next;
    /* 08 */ s32 size;
} Cell;

// Interrupt dispatch and the thread-switch return path (os_irq_itcm.c, in ITCM)
void OS_IrqHandler(void);
void OS_IrqHandler_ThreadSwitch(void);

// Thread queue the interrupt-wait function sleeps on (in DTCM).
extern OSThreadQueue OSi_IrqThreadQueue;

// Interrupt table (os_irqtable.c)
void OS_WaitIrq(BOOL clear, OSIrqMask irqFlags);
void OS_IrqDummy(void);
void OSi_IrqCallback(int index);
void OSi_IrqDma0(void);
void OSi_IrqDma1(void);
void OSi_IrqDma2(void);
void OSi_IrqDma3(void);
void OSi_IrqTimer0(void);
void OSi_IrqTimer1(void);
void OSi_IrqTimer2(void);
void OSi_IrqTimer3(void);
void OS_InitIrqTable(void);
void OS_SetIrqFunction(OSIrqMask intrBit, void (*function)(void));
void OSi_EnterDmaCallback(int dmaNo, void (*callback)(void *), void *arg);
void OSi_EnterTimerCallback(int timerNo, void (*callback)(void *), void *arg);

// Interrupt masks (os_interrupt.c)
OSIrqMask OS_SetIrqMask(OSIrqMask intr);
OSIrqMask OS_EnableIrqMask(OSIrqMask intr);
OSIrqMask OS_DisableIrqMask(OSIrqMask intr);
OSIrqMask OS_ResetRequestIrqMask(OSIrqMask intr);
void OS_SetIrqStackChecker(void);

// Spinlocks (os_spinlock.c)
void OS_InitLock(void);
s32 OSi_DoLockByWord(u16 lockID, OSLockWord *lockp, void (*ctrlFuncp)(void), BOOL disableFiq);
s32 OS_LockByWord(u16 lockID, OSLockWord *lockp, void (*ctrlFuncp)(void));
s32 OSi_DoUnlockByWord(u16 lockID, OSLockWord *lockp, void (*ctrlFuncp)(void), BOOL disableFiq);
s32 OS_UnlockByWord(u16 lockID, OSLockWord *lockp, void (*ctrlFuncp)(void));
s32 OSi_DoTryLockByWord(u16 lockID, OSLockWord *lockp, void (*ctrlFuncp)(void), BOOL disableFiq);
s32 OS_UnlockCartridge(u16 lockID);
s32 OS_UnLockCartridge(u16 lockID);
s32 OS_TryLockCartridge(u16 lockID);
s32 OS_LockCard(u16 lockID);
s32 OS_UnlockCard(u16 lockID);
u16 OS_ReadOwnerOfLockWord(OSLockWord *lockp);
int OS_GetLockID(void);

// Threads (os_thread.c)
u32 OSi_GetUnusedThreadId(void);
void OSi_InsertLinkToQueue(OSThreadQueue *queue, OSThread *thread);
OSThread *OSi_RemoveLinkFromQueue(OSThreadQueue *queue);
OSThread *OSi_RemoveSpecifiedLinkFromQueue(OSThreadQueue *queue, OSThread *thread);
OSMutex *OSi_RemoveMutexLinkFromQueue(OSMutexQueue *queue);
void OSi_InsertThreadToList(OSThread *thread);
void OSi_RemoveThreadFromList(OSThread *thread);
void OSi_RescheduleThread(void);
void OS_InitThread(void);
void OS_CreateThread(OSThread *thread, void (*func)(void *), void *arg, void *stack, u32 stackSize, u32 prio);
void OS_ExitThread(void);
void OSi_ExitThread_ArgSpecified(OSThread *thread, void *arg);
void OSi_ExitThread(void *arg);
void OSi_ExitThread_Destroy(void);
void OS_SleepThread(OSThreadQueue *queue);
void OS_WakeupThread(OSThreadQueue *queue);
void OS_WakeupThreadDirect(OSThread *thread);
OSThread *OS_SelectThread(void);
void OS_RescheduleThread(void);
BOOL OS_SetThreadPriority(OSThread *thread, u32 prio);
u32 OS_GetThreadPriority(const OSThread *thread);
void *OS_SetSwitchThreadCallback(void (*callback)(OSThread *, OSThread *));
void OSi_IdleThreadProc(void);
u32 OS_DisableScheduler(void);
u32 OS_EnableScheduler(void);
void OS_SetThreadDestructor(OSThread *thread, void (*destructor)(void *));
void OS_InitContext(OSContext *context, u32 newpc, u32 newsp);
u32 OS_SaveContext(OSContext *context);
void OS_LoadContext(OSContext *context);

// Messages and mutexes (os_message.c)
u32 OS_IsRunOnEmulator(void);
u32 OS_GetConsoleType(void);
BOOL OS_SendMessage(OSMessageQueue *queue, void *message, s32 flags);
BOOL OS_ReceiveMessage(OSMessageQueue *queue, void **message, s32 flags);
BOOL OS_JamMessage(OSMessageQueue *queue, void *message, s32 flags);
void OS_InitMutex(OSMutex *mutex);
void OSi_UnlockAllMutex(OSThread *thread);

// Cache (os_cache.c)
void DC_StoreAll(void);
void DC_FlushAll(void);
void DC_InvalidateRange(void *addr, u32 size);
void DC_StoreRange(const void *addr, u32 size);
void DC_FlushRange(const void *addr, u32 size);
void DC_WaitWriteBufferEmpty(void);
void IC_InvalidateAll(void);
void IC_InvalidateRange(void *addr, u32 size);

// Initialisation (os_init.c)
void OSi_WaitVCount0(void);
void OS_Init(void);

// Arenas (os_arena.c)
void OS_InitArena(void);
void OS_InitArenaEx(void);
void *OS_GetArenaHi(OSArenaId id);
void *OS_GetArenaLo(OSArenaId id);
void *OS_GetInitArenaHi(OSArenaId id);
void *OS_GetInitArenaLo(OSArenaId id);
void OS_SetArenaHi(OSArenaId id, void *newHi);
void OS_SetArenaLo(OSArenaId id, void *newLo);

// Heaps (os_alloc.c)
Cell *DLAddFront(Cell *list, Cell *cell);
Cell *DLExtract(Cell *list, Cell *cell);
Cell *DLInsert(Cell *list, Cell *cell);
void *OS_AllocFromHeap(OSArenaId id, OSHeapHandle heap, u32 size);
void OS_FreeToHeap(OSArenaId id, OSHeapHandle heap, void *ptr);
OSHeapHandle OS_SetCurrentHeap(OSArenaId id, OSHeapHandle heap);
void *OS_InitAlloc(OSArenaId id, void *lo, void *hi, int maxHeaps);
OSHeapHandle OS_CreateHeap(OSArenaId id, void *lo, void *hi);
s32 OS_GetMaxFreeSize(OSArenaId id, OSHeapHandle heap);

// Protection unit (os_protection.c)
u32 OS_GetDTCMAddress(void);
void OS_EnableProtectionUnit(void);
void OS_DisableProtectionUnit(void);
void OS_SetDPermissionsForProtectionRegion(u32 clear, u32 set);
void OS_SetProtectionRegion1(u32 value);
void OS_SetProtectionRegion2(u32 value);

// Exceptions (os_exception.c)
void OS_InitException(void);
void OSi_ExceptionHandler(void);
void OSi_GetAndDisplayContext(void);
void OSi_SetExContext(void);
void OSi_DisplayExContext(void);

// Timers (os_timer.c)
void OSi_SetTimerReserved(int timerNum);
void OS_StartTimer(int timerNum, u32 count, u32 control);
void OS_StopTimer(int timerNum);

// Tick (os_tick.c)
void OS_InitTick(void);
BOOL OS_IsTickAvailable(void);
void OSi_CountUpTick(void);
OSTick OS_GetTick(void);

// Alarms (os_alarm.c, os_valarm.c)
void OSi_SetTimer(OSAlarm *alarm);
void OS_InitAlarm(void);
void OS_CreateAlarm(OSAlarm *alarm);
void OSi_InsertAlarm(OSAlarm *alarm, OSTick fire);
void OS_SetPeriodicAlarm(OSAlarm *alarm, OSTick start, OSTick period, void (*handler)(void *), void *arg);
void OS_CancelAlarm(OSAlarm *alarm);
void AlarmTimerEntry(void *arg);
void OSi_AlarmHandler(void);
void OS_InitVAlarm(void);

// Interrupts and CPU state (os_system.c)
OSIntrMode OS_EnableInterrupts(void);
OSIntrMode OS_DisableInterrupts(void);
OSIntrMode OS_RestoreInterrupts(OSIntrMode old);
OSIntrMode OS_DisableInterrupts_IrqAndFiq(void);
OSIntrMode OS_RestoreInterrupts_IrqAndFiq(OSIntrMode old);
u32 OS_GetCpsrIrqBits(void);
u32 OS_GetProcMode(void);
void OS_SpinWait(u32 n);

// Reset (os_reset.c)
void OS_WaitVBlankIntr(void);
void OS_InitReset(void);
void ResetFifoReceive(int tag, u32 data, BOOL err);

// Owner (os_owner.c)
void OS_GetMacAddress(u8 *macAddress);
void OS_GetOwnerInfo(OSOwnerInfo *info);

// Interrupt owner table (os_irqowner.c)
void OSi_InitVramExclusive(void);

// Termination (os_terminate.c)
void OS_Terminate(void);
void OS_Halt(void);

#ifdef __cplusplus
}
#endif
