#include <nitro/fs.h>
#include <nitro/mi.h>

FSArchive *arc_list;
FSDirPos current_dir_pos;

// Packs up to three characters of an archive name into one word, folding the case of ASCII letters.
u32 FSi_GetPackedName(const u8 *name, int name_len) {
    u32 packed = 0;
    int i, shift;
    if (name_len <= 3) {
        i = 0;
        if (name_len > 0) {
            shift = 0;
            do {
                u32 c = name[i];
                u32 d;
                if (c == 0) {
                    break;
                }
                d = c - 'A';
                if (d <= 25) {
                    c = d + 'a';
                } else {
                    c = d + 'A';
                }
                i++;
                packed |= c << shift;
                shift += 8;
            } while (i < name_len);
        }
    }
    return packed;
}

FSResult FSi_ReadMemCallback(FSArchive *p_arc, void *dst, u32 pos, u32 size) {
    MI_CpuCopy8((u8 *) p_arc->base + pos, dst, size);
    return FS_RESULT_OK;
}

FSResult FSi_WriteMemCallback(FSArchive *p_arc, const void *src, u32 pos, u32 size) {
    MI_CpuCopy8(src, (u8 *) p_arc->base + pos, size);
    return FS_RESULT_OK;
}

// Ends canceled commands and returns the file at the head of the queue to run next. Returns NULL when nothing can
// start, or when the head is a synchronous caller, which is woken instead.
FSFile *FSi_NextCommand(FSArchive *p_arc) {
    OSIntrMode intr = OS_DisableInterrupts();
    FSFile *file, *next;
    if (FS_ARCHIVE_HAS(p_arc, FS_ARCHIVE_CANCEL_PENDING) != 0) {
        p_arc->flag &= ~FS_ARCHIVE_CANCEL_PENDING;
        file = p_arc->list.next;
        if (file != NULL) {
            do {
                next = file->link.next;
                if (FS_FILE_HAS(file, FS_FILE_CANCEL_REQUESTED) != 0) {
                    if (p_arc->list.next == file) {
                        p_arc->list.next = next;
                    }
                    FSi_ReleaseCommand(file, FS_RESULT_CANCELED);
                    if (next == NULL) {
                        next = p_arc->list.next;
                    }
                }
                file = next;
            } while (file != NULL);
        }
    }
    if (FS_ARCHIVE_HAS(p_arc, FS_ARCHIVE_STOP_REQUESTED) == 0 && FS_ARCHIVE_HAS(p_arc, FS_ARCHIVE_STOPPED) == 0 &&
        (file = p_arc->list.next) != NULL) {
        BOOL first = FS_ARCHIVE_HAS(p_arc, FS_ARCHIVE_RUNNING) == 0;
        if (first) {
            p_arc->flag |= FS_ARCHIVE_RUNNING;
        }
        OS_RestoreInterrupts(intr);
        if (first && (p_arc->proc_flag & (1 << FS_EVENT_START))) {
            p_arc->proc(file, FS_EVENT_START);
        }
        intr = OS_DisableInterrupts();
        file->stat |= FS_FILE_STARTED;
        if (FS_FILE_HAS(file, FS_FILE_SYNC) != 0) {
            OS_WakeupThread(&file->queue);
            OS_RestoreInterrupts(intr);
            return NULL;
        }
        OS_RestoreInterrupts(intr);
        return file;
    }
    if (FS_ARCHIVE_HAS(p_arc, FS_ARCHIVE_RUNNING) != 0) {
        p_arc->flag &= ~FS_ARCHIVE_RUNNING;
        if (p_arc->proc_flag & (1 << FS_EVENT_END)) {
            FSFile tmp;
            FS_InitFile(&tmp);
            tmp.arc = p_arc;
            p_arc->proc(&tmp, FS_EVENT_END);
        }
    }
    if (FS_ARCHIVE_HAS(p_arc, FS_ARCHIVE_STOP_REQUESTED) != 0) {
        p_arc->flag = (p_arc->flag & ~FS_ARCHIVE_STOP_REQUESTED) | FS_ARCHIVE_STOPPED;
        OS_WakeupThread(&p_arc->stat_q);
    }
    OS_RestoreInterrupts(intr);
    return NULL;
}

// Runs queued commands one after another until one is left pending or the queue is empty.
void FSi_ExecuteAsyncCommand(FSFile *p_file) {
    FSArchive *arc = p_file->arc;
    OSIntrMode intr;
    if (p_file == NULL) {
        return;
    }
    do {
        intr = OS_DisableInterrupts();
        p_file->stat |= FS_FILE_STARTED;
        if (FS_FILE_HAS(p_file, FS_FILE_SYNC) != 0) {
            OS_WakeupThread(&p_file->queue);
            OS_RestoreInterrupts(intr);
            return;
        }
        p_file->stat |= FS_FILE_EXECUTING;
        OS_RestoreInterrupts(intr);
        if (FSi_TranslateCommand(p_file, p_file->command) == FS_RESULT_ASYNC) {
            return;
        }
        p_file = FSi_NextCommand(arc);
    } while (p_file != NULL);
}

// Runs the queued command of a synchronous caller to completion and starts the next one.
BOOL FSi_ExecuteSyncCommand(FSFile *p_file) {
    FSFile *next;
    FSi_ReleaseCommand(p_file, FSi_TranslateCommand(p_file, p_file->command));
    next = FSi_NextCommand(p_file->arc);
    if (next != NULL) {
        FSi_ExecuteAsyncCommand(next);
    }
    return p_file->error == 0;
}

// Queues a command on the file's archive and runs it when the archive is idle. Synchronous commands return after
// completion.
BOOL FSi_SendCommand(FSFile *p_file, FSCommandType command) {
    FSArchive *arc = p_file->arc;
    u32 bit = 1 << command;
    OSIntrMode intr;
    FSFile *tail;
    FSFile *prev;
    FSFile *next;
    p_file->command = command;
    p_file->error = FS_RESULT_IN_PROGRESS;
    p_file->stat |= FS_FILE_BUSY;
    intr = OS_DisableInterrupts();
    if (arc->flag & FS_ARCHIVE_CLOSED) {
        FSi_ReleaseCommand(p_file, FS_RESULT_CANCELED);
        OS_RestoreInterrupts(intr);
        return FALSE;
    }
    if (bit & FS_COMMANDS_SYNC_MASK) {
        p_file->stat |= FS_FILE_SYNC;
    }
    tail = (FSFile *) &arc->list;
    prev = p_file->link.prev;
    next = p_file->link.next;
    if (prev != NULL) {
        prev->link.next = next;
    }
    if (next != NULL) {
        next->link.prev = prev;
    }
    while (tail->link.next != NULL) {
        tail = tail->link.next;
    }
    tail->link.next = p_file;
    p_file->link.prev = tail;
    p_file->link.next = NULL;
    if (FS_ARCHIVE_HAS(arc, FS_ARCHIVE_STOPPED) == 0 && FS_ARCHIVE_HAS(arc, FS_ARCHIVE_RUNNING) == 0) {
        arc->flag |= FS_ARCHIVE_RUNNING;
        OS_RestoreInterrupts(intr);
        if (arc->proc_flag & (1 << FS_EVENT_START)) {
            arc->proc(p_file, FS_EVENT_START);
        }
        intr = OS_DisableInterrupts();
        p_file->stat |= FS_FILE_STARTED;
        if (FS_FILE_HAS(p_file, FS_FILE_SYNC) == 0) {
            OS_RestoreInterrupts(intr);
            FSi_ExecuteAsyncCommand(p_file);
            return TRUE;
        }
        OS_RestoreInterrupts(intr);
    } else {
        if (FS_FILE_HAS(p_file, FS_FILE_SYNC) == 0) {
            OS_RestoreInterrupts(intr);
            return TRUE;
        }
        do {
            OS_SleepThread(&p_file->queue);
        } while (!(p_file->stat & FS_FILE_STARTED));
        OS_RestoreInterrupts(intr);
    }
    return FSi_ExecuteSyncCommand(p_file);
}

void FS_InitArchive(FSArchive *p_arc) {
    MI_CpuFill8(p_arc, 0, sizeof(FSArchive));
    p_arc->sync_q.head = p_arc->sync_q.tail = NULL;
    p_arc->stat_q.head = p_arc->stat_q.tail = NULL;
}

FSArchive *FS_FindArchive(const char *name, int name_len) {
    u32 packed = FSi_GetPackedName((const u8 *) name, name_len);
    OSIntrMode intr = OS_DisableInterrupts();
    FSArchive *arc = arc_list;
    while (arc != NULL && arc->name.pack != packed) {
        arc = arc->next;
    }
    OS_RestoreInterrupts(intr);
    return arc;
}

// The first archive registered also becomes the current directory.
BOOL FS_RegisterArchiveName(FSArchive *p_arc, const char *name, u32 name_len) {
    BOOL registered = FALSE;
    OSIntrMode intr = OS_DisableInterrupts();
    if (FS_FindArchive(name, name_len) == NULL) {
        if (arc_list == NULL) {
            arc_list = p_arc;
            current_dir_pos.arc = p_arc;
            current_dir_pos.pos = 0;
            current_dir_pos.index = 0;
            current_dir_pos.own_id = 0;
        } else {
            FSArchive *last = arc_list;
            while (last->next != NULL) {
                last = last->next;
            }
            last->next = p_arc;
            p_arc->prev = last;
        }
        p_arc->name.pack = FSi_GetPackedName((const u8 *) name, name_len);
        p_arc->flag |= FS_ARCHIVE_REGISTERED;
        registered = TRUE;
    }
    OS_RestoreInterrupts(intr);
    return registered;
}

// Reads and writes default to memory copies when no function is given.
BOOL FS_LoadArchive(FSArchive *p_arc, u32 base, u32 fat, u32 fat_size, u32 fnt, u32 fnt_size,
                    FS_ARCHIVE_READ_FUNC read_func, FS_ARCHIVE_WRITE_FUNC write_func) {
    p_arc->base = base;
    p_arc->fat_size = fat_size;
    p_arc->fat = p_arc->fat_bak = fat;
    p_arc->fnt_size = fnt_size;
    p_arc->fnt = p_arc->fnt_bak = fnt;
    p_arc->read_func = read_func != NULL ? read_func : FSi_ReadMemCallback;
    p_arc->write_func = write_func != NULL ? write_func : FSi_WriteMemCallback;
    p_arc->table_func = p_arc->read_func;
    p_arc->load_mem = NULL;
    p_arc->flag |= FS_ARCHIVE_LOADED;
    return TRUE;
}

// flags is the mask of commands and events the callback handles.
void FS_SetArchiveProc(FSArchive *p_arc, FS_ARCHIVE_PROC_FUNC proc, u32 flags) {
    if (flags == 0) {
        proc = NULL;
    } else if (proc == NULL) {
        flags = 0;
    }
    p_arc->proc = proc;
    p_arc->proc_flag = flags;
}

// Finishes the command of an asynchronous operation, or wakes the thread waiting for a table read.
void FS_NotifyArchiveAsyncEnd(FSArchive *p_arc, FSResult ret) {
    FSFile *file, *next;
    OSIntrMode intr;
    if (FS_ARCHIVE_HAS(p_arc, FS_ARCHIVE_ASYNC_BUSY) != 0) {
        FSFile *current = p_arc->list.next;
        p_arc->flag &= ~FS_ARCHIVE_ASYNC_BUSY;
        FSi_ReleaseCommand(current, ret);
        next = FSi_NextCommand(p_arc);
        if (next != NULL) {
            FSi_ExecuteAsyncCommand(next);
        }
    } else {
        file = p_arc->list.next;
        intr = OS_DisableInterrupts();
        file->error = ret;
        p_arc->flag &= ~FS_ARCHIVE_SYNC_BUSY;
        OS_WakeupThread(&p_arc->sync_q);
        OS_RestoreInterrupts(intr);
    }
}
