#include <nitro/os.h>
#include <nitro/wm.h>

WMTaskThread *mbi_task_work;

BOOL MBi_IsTaskAvailable(void) {
    return mbi_task_work != 0;
}

void MBi_SetTask(WMTask *task, u32 run, void *done, u32 prio) {
    WMTaskThread *t = mbi_task_work;
    u32 e;
    WMTask *queued;
    WMTask *following;
    if (!MBi_IsTaskAvailable()) {
        return;
    }
    if (task->busy) {
        return;
    }
    if (prio > 31) {
        u32 cur = OS_GetThreadPriority(&t->thread);
        if (prio == 32) {
            prio = cur != 0 ? cur - 1 : 0;
        } else if (prio == 33) {
            prio = cur < 31 ? cur + 1 : 31;
        } else if (prio == 34) {
            prio = cur;
        } else {
            prio = 31;
        }
    }
    e = OS_DisableInterrupts();
    task->busy = 1;
    task->prio = prio;
    task->mRun = run;
    task->mDone = done;
    if (t->queue == 0) {
        if (task == &t->exitTask) {
            mbi_task_work = 0;
        }
        t->queue = task;
        OS_WakeupThreadDirect(&t->thread);
    } else {
        queued = t->queue;
        if (task == &t->exitTask) {
            while (queued->next != 0) {
                queued = queued->next;
            }
            queued->next = task;
            mbi_task_work = 0;
        } else if (prio < queued->prio) {
            t->queue = task;
            task->next = queued;
        } else {
            while ((following = queued->next) != 0 && prio >= following->prio) {
                queued = following;
            }
            task->next = following;
            queued->next = task;
        }
    }
    OS_RestoreInterrupts(e);
}

void MBi_EndTaskThread(void *callback) {
    u32 e = OS_DisableInterrupts();
    if (MBi_IsTaskAvailable()) {
        MBi_SetTask(&mbi_task_work->exitTask, 0, callback, 0);
    }
    OS_RestoreInterrupts(e);
}
