#include <nitro/fs.h>
#include <nitro/mi.h>

FSArchive *arc_list;
FSDirPos current_dir_pos;

// Packs a name of at most three characters into a word, one byte each, upper case folded to lower; a longer name gives
// 0.
u32 FSi_GetPackedName(const u8 *name, int nameLen) {
    u32 packed;
    u32 diff;
    int charIndex;

    packed = 0;
    if (nameLen <= 3) {
        for (charIndex = 0; charIndex < nameLen; charIndex++) {
            if (name[charIndex] == 0) {
                break;
            }
            diff = name[charIndex] - 0x41;
            packed |= ((diff <= 0x19) ? diff + 0x61 : diff + 0x41) << (charIndex * 8);
        }
    }
    return packed;
}

// Archive read callback that copies from the archive memory image.
FSResult FSi_ReadMemCallback(FSArchive *archive, void *dst, u32 pos, u32 size) {
    MI_CpuCopy8((u8 *) archive->base + pos, dst, size);
    return ARCHIVE_RESULT_SUCCESS;
}

// Archive write callback that copies into the archive memory image.
FSResult FSi_WriteMemCallback(FSArchive *archive, const void *src, u32 pos, u32 size) {
    MI_CpuCopy8(src, (u8 *) archive->base + pos, size);
    return ARCHIVE_RESULT_SUCCESS;
}

// Cancels flagged commands, then starts the first queued command and returns it; returns 0 when a suspend is requested
// or done, or when the command's own thread waits for it (that thread is woken instead). With nothing to run it stops
// the archive's run and completes a requested suspend.
FSFile *FSi_NextCommand(FSArchive *archive) {
    OSIntrMode intr = OS_DisableInterrupts();
    FSFile *file, *next;
    if (FS_ARCHIVE_HAS(archive, ARCHIVE_FLAG_CANCEL_PENDING) != 0) {
        archive->flag &= ~ARCHIVE_FLAG_CANCEL_PENDING;
        file = archive->list.next;
        if (file != NULL) {
            do {
                next = file->link.next;
                if (FS_FILE_HAS(file, FS_FILE_CANCEL_REQUESTED) != 0) {
                    if (archive->list.next == file) {
                        archive->list.next = next;
                    }
                    FSi_ReleaseCommand(file, ARCHIVE_RESULT_CANCELED);
                    if (next == NULL) {
                        next = archive->list.next;
                    }
                }
                file = next;
            } while (file != NULL);
        }
    }
    if (FS_ARCHIVE_HAS(archive, FS_ARCHIVE_STOP_REQUESTED) == 0 && FS_ARCHIVE_HAS(archive, FS_ARCHIVE_STOPPED) == 0 &&
        (file = archive->list.next) != NULL) {
        BOOL first = FS_ARCHIVE_HAS(archive, ARCHIVE_FLAG_RUNNING) == 0;
        if (first) {
            archive->flag |= ARCHIVE_FLAG_RUNNING;
        }
        OS_RestoreInterrupts(intr);
        if (first && (archive->proc_flag & (1 << ARCHIVE_COMMAND_START_RUN))) {
            archive->proc(file, ARCHIVE_COMMAND_START_RUN);
        }
        intr = OS_DisableInterrupts();
        file->stat |= FILE_STAT_STARTED;
        if (FS_FILE_HAS(file, FILE_STAT_SYNC) != 0) {
            OS_WakeupThread(&file->queue);
            OS_RestoreInterrupts(intr);
            return NULL;
        }
        OS_RestoreInterrupts(intr);
        return file;
    }
    if (FS_ARCHIVE_HAS(archive, ARCHIVE_FLAG_RUNNING) != 0) {
        archive->flag &= ~ARCHIVE_FLAG_RUNNING;
        if (archive->proc_flag & (1 << ARCHIVE_COMMAND_STOP_RUN)) {
            FSFile procFile;
            FS_InitFile(&procFile);
            procFile.arc = archive;
            archive->proc(&procFile, ARCHIVE_COMMAND_STOP_RUN);
        }
    }
    if (FS_ARCHIVE_HAS(archive, FS_ARCHIVE_STOP_REQUESTED) != 0) {
        archive->flag = (archive->flag & ~FS_ARCHIVE_STOP_REQUESTED) | FS_ARCHIVE_STOPPED;
        OS_WakeupThread(&archive->stat_q);
    }
    OS_RestoreInterrupts(intr);
    return NULL;
}

// Runs the given command and then the following queued ones, until one continues in the background or one has a thread
// waiting for it (that thread is woken).
void FSi_ExecuteAsyncCommand(FSFile *file) {
    FSArchive *archive = file->arc;
    OSIntrMode intr;
    if (file == NULL) {
        return;
    }
    do {
        intr = OS_DisableInterrupts();
        file->stat |= FILE_STAT_STARTED;
        if (FS_FILE_HAS(file, FILE_STAT_SYNC) != 0) {
            OS_WakeupThread(&file->queue);
            OS_RestoreInterrupts(intr);
            return;
        }
        file->stat |= FILE_STAT_ASYNC;
        OS_RestoreInterrupts(intr);
        if (FSi_TranslateCommand(file, file->command) == ARCHIVE_RESULT_RUNNING_IN_BACKGROUND) {
            return;
        }
        file = FSi_NextCommand(archive);
    } while (file != NULL);
}

// Runs one command to completion, then runs the commands queued behind it; returns 1 when the command finished without
// error.
BOOL FSi_ExecuteSyncCommand(FSFile *file) {
    FSFile *next;
    FSi_ReleaseCommand(file, FSi_TranslateCommand(file, file->command));
    next = FSi_NextCommand(file->arc);
    if (next != NULL) {
        FSi_ExecuteAsyncCommand(next);
    }
    return file->error == 0;
}

// Queues a command on its archive; returns 0 if the archive is unloading. A command not waited for is started or left
// queued and 1 is returned; a waited-for one runs here once it is its turn and its result is returned.
BOOL FSi_SendCommand(FSFile *file, FSCommandType command) {
    FSArchive *archive = file->arc;
    u32 bit = 1 << command;
    OSIntrMode intr;
    FSFile *tail;
    FSFile *prev;
    FSFile *next;
    file->command = command;
    file->error = ARCHIVE_RESULT_PENDING;
    file->stat |= FILE_STAT_BUSY;
    intr = OS_DisableInterrupts();
    if (archive->flag & ARCHIVE_FLAG_UNLOADING) {
        FSi_ReleaseCommand(file, ARCHIVE_RESULT_CANCELED);
        OS_RestoreInterrupts(intr);
        return FALSE;
    }
    if (bit & ARCHIVE_SYNC_COMMANDS_MASK) {
        file->stat |= FILE_STAT_SYNC;
    }
    tail = (FSFile *) &archive->list;
    prev = file->link.prev;
    next = file->link.next;
    if (prev != NULL) {
        prev->link.next = next;
    }
    if (next != NULL) {
        next->link.prev = prev;
    }
    while (tail->link.next != NULL) {
        tail = tail->link.next;
    }
    tail->link.next = file;
    file->link.prev = tail;
    file->link.next = NULL;
    if (FS_ARCHIVE_HAS(archive, FS_ARCHIVE_STOPPED) == 0 && FS_ARCHIVE_HAS(archive, ARCHIVE_FLAG_RUNNING) == 0) {
        archive->flag |= ARCHIVE_FLAG_RUNNING;
        OS_RestoreInterrupts(intr);
        if (archive->proc_flag & (1 << ARCHIVE_COMMAND_START_RUN)) {
            archive->proc(file, ARCHIVE_COMMAND_START_RUN);
        }
        intr = OS_DisableInterrupts();
        file->stat |= FILE_STAT_STARTED;
        if (FS_FILE_HAS(file, FILE_STAT_SYNC) == 0) {
            OS_RestoreInterrupts(intr);
            FSi_ExecuteAsyncCommand(file);
            return TRUE;
        }
        OS_RestoreInterrupts(intr);
    } else {
        if (FS_FILE_HAS(file, FILE_STAT_SYNC) == 0) {
            OS_RestoreInterrupts(intr);
            return TRUE;
        }
        do {
            OS_SleepThread(&file->queue);
        } while (!(file->stat & FILE_STAT_STARTED));
        OS_RestoreInterrupts(intr);
    }
    return FSi_ExecuteSyncCommand(file);
}

// Clears an archive and its thread queues.
void FS_InitArchive(FSArchive *archive) {
    MI_CpuFill8(archive, 0, sizeof(FSArchive));
    archive->sync_q.head = archive->sync_q.tail = NULL;
    archive->stat_q.head = archive->stat_q.tail = NULL;
}

// Finds a registered archive by name.
FSArchive *FS_FindArchive(const char *name, int nameLen) {
    u32 packed = FSi_GetPackedName((const u8 *) name, nameLen);
    OSIntrMode intr = OS_DisableInterrupts();
    FSArchive *archive = arc_list;
    while (archive != NULL && archive->name.pack != packed) {
        archive = archive->next;
    }
    OS_RestoreInterrupts(intr);
    return archive;
}

// Adds an archive to the list under the given name unless that name is already taken; returns whether it was added. The
// first archive added becomes the current directory's archive.
BOOL FS_RegisterArchiveName(FSArchive *archive, const char *name, u32 nameLen) {
    BOOL result = FALSE;
    OSIntrMode intr = OS_DisableInterrupts();
    if (FS_FindArchive(name, nameLen) == NULL) {
        if (arc_list == NULL) {
            arc_list = archive;
            current_dir_pos.arc = archive;
            current_dir_pos.pos = 0;
            current_dir_pos.index = 0;
            current_dir_pos.own_id = 0;
        } else {
            FSArchive *tail = arc_list;
            while (tail->next != NULL) {
                tail = tail->next;
            }
            tail->next = archive;
            archive->prev = tail;
        }
        archive->name.pack = FSi_GetPackedName((const u8 *) name, nameLen);
        archive->flag |= FS_ARCHIVE_REGISTERED;
        result = TRUE;
    }
    OS_RestoreInterrupts(intr);
    return result;
}

// Sets the archive memory image, table offsets and read and write callbacks (the memory copy ones when none is given).
BOOL FS_LoadArchive(FSArchive *archive, u32 base, u32 fat, u32 fat_size, u32 fnt, u32 fnt_size,
                    FS_ARCHIVE_READ_FUNC read_func, FS_ARCHIVE_WRITE_FUNC write_func) {
    archive->base = base;
    archive->fat_size = fat_size;
    archive->fat = archive->fat_bak = fat;
    archive->fnt_size = fnt_size;
    archive->fnt = archive->fnt_bak = fnt;
    archive->read_func = read_func != NULL ? read_func : FSi_ReadMemCallback;
    archive->write_func = write_func != NULL ? write_func : FSi_WriteMemCallback;
    archive->table_func = archive->read_func;
    archive->load_mem = NULL;
    archive->flag |= ARCHIVE_FLAG_LOADED;
    return TRUE;
}

// Sets the archive's own command handler and the flags of the commands it handles; no handler or no flags clears both.
void FS_SetArchiveProc(FSArchive *archive, FS_ARCHIVE_PROC_FUNC proc, u32 flags) {
    if (flags == 0) {
        proc = NULL;
    } else if (proc == NULL) {
        flags = 0;
    }
    archive->proc = proc;
    archive->proc_flag = flags;
}

// Ends a command the archive left running in the background with the given result: finishes the queued asynchronous
// command and starts the next, or wakes the thread waiting on the archive's sync queue.
void FS_NotifyArchiveAsyncEnd(FSArchive *p_arc, FSResult result) {
    FSFile *file, *next;
    OSIntrMode savedInterrupts;
    if (FS_ARCHIVE_HAS(p_arc, FS_ARCHIVE_ASYNC_BUSY) != 0) {
        FSFile *current = p_arc->list.next;
        p_arc->flag &= ~FS_ARCHIVE_ASYNC_BUSY;
        FSi_ReleaseCommand(current, result);
        next = FSi_NextCommand(p_arc);
        if (next != NULL) {
            FSi_ExecuteAsyncCommand(next);
        }
    } else {
        file = p_arc->list.next;
        savedInterrupts = OS_DisableInterrupts();
        file->error = result;
        p_arc->flag &= ~FS_ARCHIVE_SYNC_BUSY;
        OS_WakeupThread(&p_arc->sync_q);
        OS_RestoreInterrupts(savedInterrupts);
    }
}
