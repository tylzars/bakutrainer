#include <nitro/fs.h>

extern FSDirPos current_dir_pos;

static int fs_initialized;

// Initializes the file system once.
void FS_Init(u32 default_dma_no) {
    if (fs_initialized) {
        return;
    }
    fs_initialized = 1;
    FSi_InitRom(default_dma_no);
}

void FS_InitFile(FSFile *p_file) {
    p_file->link.prev = NULL;
    p_file->link.next = NULL;
    p_file->queue.head = p_file->queue.tail = NULL;
    p_file->arc = NULL;
    p_file->command = FS_COMMAND_NONE;
    p_file->stat = 0;
}

// The path may begin with an archive name and a colon, or with a slash. The file id or the directory position is
// stored in p_file_id or p_dir_pos (one of them is NULL).
BOOL FSi_FindPath(FSFile *p_dir, const u8 *path, FSFileID *p_file_id, FSDirPos *p_dir_pos) {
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
                if (!FS_ARCHIVE_HAS(arc, FS_ARCHIVE_LOADED)) {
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
    if (p_dir_pos != NULL) {
        p_dir->arg.findpath.find_directory = 1;
        p_dir->arg.findpath.result.dir = p_dir_pos;
    } else {
        p_dir->arg.findpath.find_directory = 0;
        p_dir->arg.findpath.result.file = p_file_id;
    }
    return FSi_SendCommand(p_dir, FS_COMMAND_FIND_PATH);
}

// Waits for completion unless async is set. Returns the byte count read, or -1 when the read failed.
s32 FSi_ReadFileCore(FSFile *p_file, void *dst, s32 len, BOOL async) {
    u32 pos = p_file->prop.file.pos;
    int remain = p_file->prop.file.bottom - pos;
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
        p_file->stat |= FS_FILE_SYNC;
    }
    FSi_SendCommand(p_file, FS_COMMAND_READ);
    if (!async) {
        if (FS_WaitAsync(p_file)) {
            len = p_file->prop.file.pos - pos;
        } else {
            len = -1;
        }
    }
    return len;
}

BOOL FS_ConvertPathToFileID(FSFileID *p_file_id, const char *path) {
    FSFile file;
    FS_InitFile(&file);
    return FSi_FindPath(&file, (const u8 *) path, p_file_id, NULL) ? TRUE : FALSE;
}

BOOL FS_OpenFileFast(FSFile *p_file, FSFileID file_id) {
    FSArchive *arc = file_id.arc;
    if (arc == NULL) {
        return FALSE;
    }
    p_file->arc = arc;
    p_file->arg.openfilefast.id = file_id;
    if (!FSi_SendCommand(p_file, FS_COMMAND_OPEN_BY_ID)) {
        return FALSE;
    }
    p_file->stat = (p_file->stat | FS_FILE_IS_FILE) & ~FS_FILE_IS_DIR;
    return TRUE;
}

BOOL FS_OpenFile(FSFile *p_file, const char *path) {
    FSFileID id;
    if (FS_ConvertPathToFileID(&id, path) && FS_OpenFileFast(p_file, id)) {
        return TRUE;
    }
    return FALSE;
}

BOOL FS_CloseFile(FSFile *p_file) {
    if (!FSi_SendCommand(p_file, FS_COMMAND_CLOSE)) {
        return FALSE;
    }
    p_file->arc = NULL;
    p_file->command = FS_COMMAND_NONE;
    p_file->stat &= ~(FS_FILE_IS_FILE | FS_FILE_IS_DIR);
    return TRUE;
}

// Waits until the file's pending command is done; returns whether it succeeded.
BOOL FS_WaitAsync(FSFile *p_file) {
    BOOL sync = FALSE;
    OSIntrMode intr = OS_DisableInterrupts();
    if (FS_FILE_HAS(p_file, FS_FILE_BUSY)) {
        sync = !(p_file->stat & (FS_FILE_STARTED | FS_FILE_SYNC));
        if (sync) {
            p_file->stat |= FS_FILE_SYNC;
            do {
                OS_SleepThread(&p_file->queue);
            } while (!(p_file->stat & FS_FILE_STARTED));
        } else {
            do {
                OS_SleepThread(&p_file->queue);
            } while (FS_FILE_HAS(p_file, FS_FILE_BUSY));
        }
    }
    OS_RestoreInterrupts(intr);
    if (sync) {
        return FSi_ExecuteSyncCommand(p_file);
    }
    return p_file->error == 0;
}

s32 FS_ReadFileAsync(FSFile *p_file, void *dst, s32 len) {
    return FSi_ReadFileCore(p_file, dst, len, TRUE);
}

s32 FS_ReadFile(FSFile *p_file, void *dst, s32 len) {
    return FSi_ReadFileCore(p_file, dst, len, FALSE);
}

// origin is the start (0), the current position (1) or the end (2) of the file. The position is clamped to the
// file; any other origin returns FALSE.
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
