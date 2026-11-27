#include <nitro/fs.h>

extern FSDirPos current_dir_pos;

static int is_init;

// Initializes the file system once.
void FS_Init(u32 dmaNo) {
    if (is_init != 0) {
        return;
    }
    is_init = 1;
    FSi_InitRom(dmaNo);
}

// Clears a file record so it is idle and not linked to an archive.
void FS_InitFile(FSFile *file) {
    file->link.prev = NULL;
    file->link.next = NULL;
    file->queue.head = file->queue.tail = NULL;
    file->arc = NULL;
    file->command = ARCHIVE_COMMAND_UNSET;
    file->stat = 0;
}

// Starts a path lookup: a leading slash starts at the root of the current archive, an optional "name:" prefix picks a
// loaded archive (returns 0 if it is unknown or not loaded), otherwise it starts at the current directory; the result
// goes to dirPos when that is set, else to fileID.
BOOL FSi_FindPath(FSFile *p_dir, const u8 *path, FSFileID *fileID, FSDirPos *dirPos) {
    FSDirPos pos;
    int i;
    if (path[0] == '/' || path[0] == '\\') {
        pos.own_id = 0;
        pos.arc = current_dir_pos.arc;
        pos.pos = 0;
        pos.index = 0;
        path++;
    } else {
        pos = current_dir_pos;
        for (i = 0; i <= 3; i++) {
            u32 c = path[i];
            if (c == 0 || c == '/' || c == '\\') {
                break;
            }
            if (c == ':') {
                FSArchive *arc = FS_FindArchive((const char *) path, i);
                if (arc == NULL) {
                    return FALSE;
                }
                if (!FS_ARCHIVE_HAS(arc, ARCHIVE_FLAG_LOADED)) {
                    return FALSE;
                }
                pos.arc = arc;
                pos.pos = 0;
                pos.index = 0;
                pos.own_id = 0;
                path += i + 1;
                if (*path == '/' || *path == '\\') {
                    path++;
                }
                break;
            }
        }
    }
    p_dir->arc = pos.arc;
    p_dir->arg.findpath.path = path;
    p_dir->arg.findpath.pos = pos;
    if (dirPos != NULL) {
        p_dir->arg.findpath.find_directory = 1;
        p_dir->arg.findpath.result.dir = dirPos;
    } else {
        p_dir->arg.findpath.find_directory = 0;
        p_dir->arg.findpath.result.file = fileID;
    }
    return FSi_SendCommand(p_dir, FS_COMMAND_FIND_PATH);
}

// Reads up to len bytes from the file position; waits for the result unless async is set.
s32 FSi_ReadFileCore(FSFile *p_file, void *dst, s32 len, BOOL async) {
    u32 start = p_file->prop.file.pos;
    int remain = p_file->prop.file.bottom - start;
    int requested = len;
    p_file->arg.readfile.dst = dst;
    if (len > remain) {
        len = remain;
    }
    if (len < 0) {
        len = 0;
    }
    p_file->arg.readfile.len_org = requested;
    p_file->arg.readfile.len = len;
    if (!async) {
        p_file->stat |= FILE_STAT_SYNC;
    }
    FSi_SendCommand(p_file, FS_COMMAND_READ);
    if (!async) {
// Waits until the file has no command pending; runs the command itself if it has neither started nor been
        // marked to wait. Returns 1 when the command finished without error.
        if (FS_WaitAsync(p_file)) {
            len = p_file->prop.file.pos - start;
        } else {
            len = -1;
        }
    }
    return len;
}

// Looks up a path and stores the archive and file index.
BOOL FS_ConvertPathToFileID(FSFileID *fileID, const char *path) {
    FSFile file;

    FS_InitFile(&file);
    return FSi_FindPath(&file, path, fileID, 0) != 0;
}

// Opens a file from the archive and index found by FS_ConvertPathToFileID.
BOOL FS_OpenFileFast(FSFile *file, FSFileID fileID) {
    FSArchive *arc = fileID.arc;
    if (arc == NULL) {
        return FALSE;
    }
    file->arc = arc;
    file->arg.openfilefast.id = fileID;
    if (!FSi_SendCommand(file, FS_COMMAND_OPEN_BY_ID)) {
        return FALSE;
    }
    file->stat = (file->stat | FILE_STAT_IS_FILE) & ~FILE_STAT_IS_DIRECTORY;
    return TRUE;
}

BOOL FS_OpenFile(FSFile *file, const char *path) {
    FSFileID fileID;

    if (FS_ConvertPathToFileID(&fileID, path) != 0) {
        if (FS_OpenFileFast(file, fileID) != 0) {
            return 1;
        }
    }
    return 0;
}

BOOL FS_CloseFile(FSFile *file) {
    if (!FSi_SendCommand(file, FS_COMMAND_CLOSE)) {
        return FALSE;
    }
    file->arc = NULL;
    file->command = ARCHIVE_COMMAND_UNSET;
    file->stat &= ~(FILE_STAT_IS_FILE | FILE_STAT_IS_DIRECTORY);
    return TRUE;
}

// Waits until the file's pending command is done; returns whether it succeeded.
BOOL FS_WaitAsync(FSFile *file) {
    BOOL needsRun = FALSE;
    OSIntrMode intr = OS_DisableInterrupts();
    if (FS_FILE_HAS(file, FILE_STAT_BUSY)) {
        needsRun = !(file->stat & (FILE_STAT_STARTED | FILE_STAT_SYNC));
        if (needsRun) {
            file->stat |= FILE_STAT_SYNC;
            do {
                OS_SleepThread(&file->queue);
            } while (!(file->stat & FILE_STAT_STARTED));
        } else {
            do {
                OS_SleepThread(&file->queue);
            } while (FS_FILE_HAS(file, FILE_STAT_BUSY));
        }
    }
    OS_RestoreInterrupts(intr);
    if (needsRun) {
        return FSi_ExecuteSyncCommand(file);
    }
    return file->error == 0;
}

// Starts a read without waiting for it; returns the byte count that will be read, cut to the end of the file.
s32 FS_ReadFileAsync(FSFile *file, void *dst, s32 len) {
    return FSi_ReadFileCore(file, dst, len, 1);
}

// Reads and waits; returns the byte count or -1.
s32 FS_ReadFile(FSFile *file, void *dst, s32 len) {
    return FSi_ReadFileCore(file, dst, len, 0);
}

// Moves the file position, clamped to the file range; origin 0 is the start, 1 the current position, 2 the end; any
// other origin returns 0 and moves nothing.
BOOL FS_SeekFile(FSFile *p_file, s32 offset, FSSeekFileMode origin) {
    switch (origin) {
        case 0:
            offset += p_file->prop.file.top;
            break;
        case 1:
            offset += p_file->prop.file.pos;
            break;
        case 2:
            offset += p_file->prop.file.bottom;
            break;
        default:
            return FALSE;
    }
    if (offset < (int) p_file->prop.file.top) {
        offset = p_file->prop.file.top;
    }
    if (offset > (int) p_file->prop.file.bottom) {
        offset = p_file->prop.file.bottom;
    }
    p_file->prop.file.pos = offset;
    return TRUE;
}
