#include <nitro/os.h>
#include <nitro/mi.h>
#include <nitro/ctrdg.h>

CTRDGGlobal gCtrdgGlobal;
// Stack of the cartridge thread.
u8 gCtrdgThreadStack[0x400];

void CTRDGi_InitTaskThread(u32 *threadWork) {
    u32 e = OS_DisableInterrupts();
    if (gCtrdgGlobal.work == 0) {
        gCtrdgGlobal.work = threadWork;
        CTRDGi_InitTaskInfo(threadWork + 0x31);
        CTRDGi_InitTaskInfo(gCtrdgGlobal.mTask);
        threadWork[0x30] = 0;
        OS_CreateThread((OSThread *) threadWork, (void *) CTRDGi_TaskThread, threadWork, gCtrdgThreadStack + 0x400,
                        0x400, 0x14);
        OS_WakeupThreadDirect((OSThread *) threadWork);
    }
    OS_RestoreInterrupts(e);
}

void CTRDGi_InitTaskInfo(void *p) {
    MI_CpuFill8(p, 0, 0x24);
}

void CTRDGi_TaskThread(u32 *threadWork) {
    CTRDGTask t;
    u32 e;
    void (*cb)(CTRDGTask *);
    for (;;) {
        MI_CpuFill8(&t, 0, sizeof(t));
        e = OS_DisableInterrupts();
        while (((vu32 *) threadWork)[0x30] == 0) {
            OS_SleepThread(0);
        }
        t = *(CTRDGTask *) threadWork[0x30];
        OS_RestoreInterrupts(e);
        if (t.func) {
            t.result = ((u32(*)(CTRDGTask *)) t.func)(&t);
        }
        e = OS_DisableInterrupts();
        cb = t.cb;
        gCtrdgGlobal.mUnk_26 = 0;
        if (cb) {
            cb(&t);
        }
        if (gCtrdgGlobal.work == 0) {
            break;
        }
        threadWork[0x30] = 0;
        OS_RestoreInterrupts(e);
    }
    OS_ExitThread();
}
