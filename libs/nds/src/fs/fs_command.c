#include <nitro/fs.h>
#include <nitro/mi.h>

// Built-in handlers by command number.
static FSResult (*const fsi_default_command[])(FSFile *) = {
    FSi_ReadFileCommand, FSi_WriteFileCommand,    FSi_SeekDirCommand,        FSi_ReadDirCommand,   FSi_FindPathCommand,
    FSi_GetPathCommand,  FSi_OpenFileFastCommand, FSi_OpenFileDirectCommand, FSi_CloseFileCommand,
};

// Unlinks a finished command from its archive list, stores the result and wakes the waiting threads.
void FSi_ReleaseCommand(FSFile *file, FSResult result) {
    OSIntrMode enabled = OS_DisableInterrupts();
    FSFile *prev = file->link.prev;
    FSFile *next = file->link.next;
    if (prev != NULL) {
        prev->link.next = next;
    }
    if (next != NULL) {
        next->link.prev = prev;
    }
    file->link.prev = NULL;
    file->link.next = NULL;
    file->stat &= ~FILE_STAT_COMMAND_MASK;
    file->error = result;
    OS_WakeupThread(&file->queue);
    OS_RestoreInterrupts(enabled);
}

// Runs a command through FSArchive.mProc when it handles it, else through the default command table.
FSResult FSi_TranslateCommand(FSFile *file, FSCommandType command) {
    FSResult result;
    FSArchive *arc = file->arc;
    u32 mask = 1 << command;
    BOOL isSync = FS_FILE_HAS(file, FILE_STAT_SYNC);
    u32 flags = arc->flag;
    if (isSync != 0) {
        flags |= FS_ARCHIVE_SYNC_BUSY;
    } else {
        flags |= FS_ARCHIVE_ASYNC_BUSY;
    }
    arc->flag = flags;
    if (arc->proc_flag & mask) {
        result = arc->proc(file, command);
        switch (result) {
            case ARCHIVE_RESULT_SUCCESS:
            case ARCHIVE_RESULT_FAILED:
            case ARCHIVE_RESULT_UNSUPPORTED:
                file->error = result;
                break;
            case ARCHIVE_RESULT_NOT_HANDLED:
                arc->proc_flag &= ~mask;
                result = ARCHIVE_RESULT_USE_DEFAULT;
                break;
            default:
                break;
        }
    } else {
        result = ARCHIVE_RESULT_USE_DEFAULT;
    }
    if (result == ARCHIVE_RESULT_USE_DEFAULT) {
        result = fsi_default_command[command](file);
    }
    if (result == ARCHIVE_RESULT_RUNNING_IN_BACKGROUND) {
        if (FS_FILE_HAS(file, FILE_STAT_SYNC) != 0) {
            OSIntrMode intr = OS_DisableInterrupts();
            if (FS_ARCHIVE_HAS(arc, FS_ARCHIVE_SYNC_BUSY) != 0) {
                do {
                    OS_SleepThread(&arc->sync_q);
                } while (FS_ARCHIVE_HAS(arc, FS_ARCHIVE_SYNC_BUSY) != 0);
            }
            result = file->error;
            OS_RestoreInterrupts(intr);
        }
    } else {
        if (FS_FILE_HAS(file, FILE_STAT_SYNC) == 0) {
            arc->flag &= ~FS_ARCHIVE_ASYNC_BUSY;
            FSi_ReleaseCommand(file, result);
        } else {
            arc->flag &= ~FS_ARCHIVE_SYNC_BUSY;
            file->error = result;
        }
    }
    return result;
}

// Compares two names for len characters, ignoring case; returns the difference of the first pair that differs.
int FSi_StrNICmp(const u8 *str1, const u8 *str2, u32 len) {
    u32 charIndex;
    u32 firstChar;
    u32 secondChar;

    for (charIndex = 0; charIndex < len; charIndex++) {
        firstChar = str1[charIndex] - 0x41;
        secondChar = str2[charIndex] - 0x41;
        if (firstChar <= 0x19) {
            firstChar += 0x20;
        }
        if (secondChar <= 0x19) {
            secondChar += 0x20;
        }
        if (firstChar != secondChar) {
            return firstChar - secondChar;
        }
    }
    return 0;
}

// Reads len bytes of the archive tables through FSArchive.mTable, waiting if it runs in the background; advances
// the position.
FSResult FSi_ReadTable(FSiSyncReadParam *param, void *dst, u32 len) {
    FSArchive *archive = param->arc;
    FSResult result;
    archive->flag |= FS_ARCHIVE_SYNC_BUSY;
    result = archive->table_func(archive, dst, param->pos, len);
    switch (result) {
        case ARCHIVE_RESULT_SUCCESS:
        case ARCHIVE_RESULT_FAILED:
            archive->flag &= ~FS_ARCHIVE_SYNC_BUSY;
            break;
        case ARCHIVE_RESULT_RUNNING_IN_BACKGROUND: {
            OSIntrMode savedInterrupts = OS_DisableInterrupts();
            if (FS_ARCHIVE_HAS(archive, FS_ARCHIVE_SYNC_BUSY) != 0) {
                do {
                    OS_SleepThread(&archive->sync_q);
                } while (FS_ARCHIVE_HAS(archive, FS_ARCHIVE_SYNC_BUSY) != 0);
            }
            OS_RestoreInterrupts(savedInterrupts);
            result = archive->list.next->error;
            break;
        }
    }
    param->pos += len;
    return result;
}

// Moves a directory file to the directory with the given number.
void FSi_SeekDirDirect(FSFile *dir, u32 id) {
    dir->stat |= FILE_STAT_SYNC;
    dir->arg.seekdir.pos.arc = dir->arc;
    dir->arg.seekdir.pos.pos = 0;
    dir->arg.seekdir.pos.index = 0;
    dir->arg.seekdir.pos.own_id = id;
    FSi_TranslateCommand(dir, ARCHIVE_COMMAND_MOVE_DIR_CURSOR);
}

// File read command: advances FSFile position and calls FSArchive.mRead.
FSResult FSi_ReadFileCommand(FSFile *p_file) {
    u32 pos = p_file->prop.file.pos;
    u32 len = p_file->arg.readfile.len;
    FSArchive *arc = p_file->arc;
    void *dst = p_file->arg.readfile.dst;
    p_file->prop.file.pos = pos + len;
    return arc->read_func(arc, dst, pos, len);
}

// File write command: advances FSFile position and calls FSArchive.mWrite.
FSResult FSi_WriteFileCommand(FSFile *p_file) {
    u32 pos = p_file->prop.file.pos;
    u32 len = p_file->arg.writefile.len;
    FSArchive *arc = p_file->arc;
    const void *src = p_file->arg.writefile.src;
    p_file->prop.file.pos = pos + len;
    return arc->write_func(arc, src, pos, len);
}

// Directory seek command: copies FSFile.mArg to mProp, taking mProp's index and position from the directory table entry
// only when both are 0, and sets mParentId from it.
FSResult FSi_SeekDirCommand(FSFile *p_dir) {
    FSArchive *arc = p_dir->arc;
    FSArchiveFNT tableEntry;
    FSiSyncReadParam param;
    FSDirPos *dirPos = &p_dir->arg.seekdir.pos;
    FSResult result;
    param.arc = arc;
    param.pos = arc->fnt + dirPos->own_id * 8;
    result = FSi_ReadTable(&param, &tableEntry, 8);
    if (result == ARCHIVE_RESULT_SUCCESS) {
        p_dir->prop.dir.pos = *dirPos;
        if (dirPos->index == 0 && dirPos->pos == 0) {
            p_dir->prop.dir.pos.index = tableEntry.index;
            p_dir->prop.dir.pos.pos = arc->fnt + tableEntry.start;
        }
        p_dir->prop.dir.parent = tableEntry.parent & 0xfff;
    }
    return result;
}

// Directory read command: reads the next entry of the directory into the FSDirEntry in FSFile.mArg.
FSResult FSi_ReadDirCommand(FSFile *p_dir) {
    FSDirEntry *entry = p_dir->arg.readdir.p_entry;
    u8 header;
    u16 dirId;
    FSiSyncReadParam param;
    FSResult result;
    param.arc = p_dir->arc;
    param.pos = p_dir->prop.dir.pos.pos;
    result = FSi_ReadTable(&param, &header, 1);
    if (result != ARCHIVE_RESULT_SUCCESS) {
        return result;
    }
    entry->name_len = header & 0x7f;
    entry->is_directory = (header >> 7) & 1;
    if (entry->name_len == 0) {
        return ARCHIVE_RESULT_FAILED;
    }
    if (p_dir->arg.readdir.skip_string == 0) {
        result = FSi_ReadTable(&param, entry->name, entry->name_len);
        if (result != ARCHIVE_RESULT_SUCCESS) {
            return result;
        }
        entry->name[entry->name_len] = 0;
    } else {
        param.pos += entry->name_len;
    }
    if (entry->is_directory != 0) {
        result = FSi_ReadTable(&param, &dirId, 2);
        if (result != ARCHIVE_RESULT_SUCCESS) {
            return result;
        }
        entry->id.dir_id.arc = p_dir->arc;
        entry->id.dir_id.own_id = dirId & 0xfff;
        entry->id.dir_id.index = 0;
        entry->id.dir_id.pos = 0;
    } else {
        entry->id.file_id.arc = p_dir->arc;
        entry->id.file_id.file_id = p_dir->prop.dir.pos.index;
        p_dir->prop.dir.pos.index++;
    }
    p_dir->prop.dir.pos.pos = param.pos;
    return result;
}

static inline BOOL IsPathNameChar(u32 character) {
    int result;

    result = 0;
    if (character != 0 && character != 0x2f && character != 0x5c) {
        result = 1;
    }
    return result;
}

// Path search command: walks the path through the directory entries and stores the file or directory found.
FSResult FSi_FindPathCommand(FSFile *p_dir) {
    FSDirEntry entry;
    const u8 *path = p_dir->arg.findpath.path;
    u32 wantsDir = p_dir->arg.findpath.find_directory;
    FSi_TranslateCommand(p_dir, ARCHIVE_COMMAND_MOVE_DIR_CURSOR);
    while (*path != 0) {
        int nameLen = 0;
        u32 terminator;
        while (IsPathNameChar(terminator = path[nameLen])) {
            nameLen++;
        }
        if (terminator != 0 || wantsDir != 0) {
            terminator = 1;
        }
        if (nameLen == 0) {
            return ARCHIVE_RESULT_FAILED;
        }
        if (*path == '.') {
            if (nameLen == 1) {
                path += 1;
                goto next;
            }
            if ((nameLen == 2) & (path[1] == '.')) {
                if (p_dir->prop.dir.pos.own_id != 0) {
                    FSi_SeekDirDirect(p_dir, p_dir->prop.dir.parent);
                }
                path += 2;
                goto next;
            }
        }
        if (nameLen > FS_NAME_MAX) {
            return ARCHIVE_RESULT_FAILED;
        }
        p_dir->arg.readdir.p_entry = &entry;
        p_dir->arg.readdir.skip_string = 0;
        do {
            if (FSi_TranslateCommand(p_dir, ARCHIVE_COMMAND_LIST_DIR_ENTRY) != 0) {
                return ARCHIVE_RESULT_FAILED;
            }
        } while (terminator != entry.is_directory || nameLen != entry.name_len ||
                 FSi_StrNICmp(path, (u8 *) entry.name, nameLen) != 0);
        if (terminator != 0) {
            p_dir->arg.seekdir.pos = entry.id.dir_id;
            path += nameLen;
            FSi_TranslateCommand(p_dir, ARCHIVE_COMMAND_MOVE_DIR_CURSOR);
        } else {
            if (wantsDir != 0) {
                return ARCHIVE_RESULT_FAILED;
            }
            *p_dir->arg.findpath.result.file = entry.id.file_id;
            return ARCHIVE_RESULT_SUCCESS;
        }
    next:
        path += (*path != 0);
    }
    if (wantsDir == 0) {
        return ARCHIVE_RESULT_FAILED;
    }
    *p_dir->arg.findpath.result.dir = p_dir->prop.dir.pos;
    return ARCHIVE_RESULT_SUCCESS;
}

static char gArchivePathDelimiter[] = ":/";

// Stands for "no directory": the object a path is built for is a directory itself, or it was not found.
#define FS_NO_DIR 0x10000

// Path query command: sizes and writes the full path of a file or directory, starting with the archive name.
FSResult FSi_GetPathCommand(FSFile *p_file) {
    FSArchive *arc = p_file->arc;
    FSDirEntry entry;
    FSFile tmp;
    int pos;
    u8 *buf;
    u32 target;
    int result;
    u32 dirIndex;
    u32 dirCount;
    u32 j;
    int len;
    u32 dir;
    FS_InitFile(&tmp);
    tmp.arc = p_file->arc;
    if (FS_FILE_HAS(p_file, FILE_STAT_IS_DIRECTORY)) {
        dir = p_file->prop.dir.pos.own_id;
        target = FS_NO_DIR;
    } else {
        target = p_file->prop.file.own_id;
        if (p_file->arg.getpath.total_len != 0) {
            dir = p_file->arg.getpath.dir_id;
        } else {
            dirIndex = 0;
            dirCount = 0;
            dir = FS_NO_DIR;
            do {
                FSi_SeekDirDirect(&tmp, dirIndex);
                if (dirIndex == 0) {
                    // The root directory's parent field holds the number of directories.
                    dirCount = tmp.prop.dir.parent;
                }
                tmp.arg.readdir.p_entry = &entry;
                tmp.arg.readdir.skip_string = 1;
                if (FSi_TranslateCommand(&tmp, ARCHIVE_COMMAND_LIST_DIR_ENTRY) == 0) {
                    do {
                        if (entry.is_directory == 0 && entry.id.file_id.file_id == target) {
                            dir = tmp.prop.dir.pos.own_id;
                            break;
                        }
                    } while (FSi_TranslateCommand(&tmp, ARCHIVE_COMMAND_LIST_DIR_ENTRY) == 0);
                }
                if (dir != FS_NO_DIR) {
                    break;
                }
                dirIndex++;
            } while (dirIndex < dirCount);
        }
    }
    if (dir == FS_NO_DIR) {
        p_file->arg.getpath.total_len = 0;
        return ARCHIVE_RESULT_FAILED;
    }
    if (p_file->arg.getpath.total_len == 0) {
        u32 name;
        len = 0;
        name = arc->name.pack;
        if (name <= 0xff) {
            len += 1;
        } else if (name <= 0xff00) {
            len += 2;
        } else {
            len += 3;
        }
        len += 2;
        if (target != FS_NO_DIR) {
            len += entry.name_len;
        }
        j = dir;
        if (j != 0) {
            FSi_SeekDirDirect(&tmp, dir);
            do {
                FSi_SeekDirDirect(&tmp, tmp.prop.dir.parent);
                tmp.arg.readdir.p_entry = &entry;
                tmp.arg.readdir.skip_string = 1;
                if (FSi_TranslateCommand(&tmp, ARCHIVE_COMMAND_LIST_DIR_ENTRY) == 0) {
                    do {
                        if (entry.is_directory != 0 && entry.id.dir_id.own_id == j) {
                            len += entry.name_len + 1;
                            break;
                        }
                    } while (FSi_TranslateCommand(&tmp, ARCHIVE_COMMAND_LIST_DIR_ENTRY) == 0);
                }
                j = tmp.prop.dir.pos.own_id;
            } while (j != 0);
        }
        p_file->arg.getpath.total_len = len + 1;
        p_file->arg.getpath.dir_id = dir;
    }
    buf = p_file->arg.getpath.buf;
    if (buf == NULL) {
        return ARCHIVE_RESULT_SUCCESS;
    }
    pos = p_file->arg.getpath.total_len;
    if (p_file->arg.getpath.buf_len < pos) {
        return ARCHIVE_RESULT_FAILED;
    }
    {
        u32 name = arc->name.pack;
        u32 off = 0;
        if (name <= 0xff) {
            len = 1;
        } else if (name <= 0xff00) {
            len = 2;
        } else {
            len = 3;
        }
        MI_CpuCopy8(arc->name.ptr, buf, len);
        off += len;
        MI_CpuCopy8(gArchivePathDelimiter, buf + off, 2);
    }
    FSi_SeekDirDirect(&tmp, dir);
    if (target != FS_NO_DIR) {
        tmp.arg.readdir.p_entry = &entry;
        tmp.arg.readdir.skip_string = 0;
        if (FSi_TranslateCommand(&tmp, ARCHIVE_COMMAND_LIST_DIR_ENTRY) == 0) {
            do {
                if (entry.is_directory == 0 && entry.id.file_id.file_id == target) {
                    break;
                }
            } while (FSi_TranslateCommand(&tmp, ARCHIVE_COMMAND_LIST_DIR_ENTRY) == 0);
        }
        result = entry.name_len + 1;
        MI_CpuCopy8(entry.name, buf + pos - result, result);
        pos -= result;
    } else {
        *(buf + pos - 1) = 0;
        pos -= 1;
    }
    while (dir != 0) {
        FSi_SeekDirDirect(&tmp, tmp.prop.dir.parent);
        tmp.arg.readdir.p_entry = &entry;
        tmp.arg.readdir.skip_string = 0;
        *(buf + pos - 1) = '/';
        pos--;
        if (FSi_TranslateCommand(&tmp, ARCHIVE_COMMAND_LIST_DIR_ENTRY) == 0) {
            do {
                if (entry.is_directory != 0 && entry.id.dir_id.own_id == dir) {
                    dir = entry.name_len;
                    MI_CpuCopy8(entry.name, buf + pos - dir, dir);
                    pos -= dir;
                    break;
                }
            } while (FSi_TranslateCommand(&tmp, ARCHIVE_COMMAND_LIST_DIR_ENTRY) == 0);
        }
        dir = tmp.prop.dir.pos.own_id;
    }
    return ARCHIVE_RESULT_SUCCESS;
}

// Open command by file number: reads the file range from the file table and opens it.
FSResult FSi_OpenFileFastCommand(FSFile *file) {
    FSArchive *arc = file->arc;
    u32 index = file->arg.openfilefast.id.file_id;
    u32 pos = index * 8;
    FSArchiveFAT entry;
    FSiSyncReadParam param;
    FSResult result;
    if (pos >= arc->fat_size) {
        return ARCHIVE_RESULT_FAILED;
    }
    param.arc = arc;
    param.pos = arc->fat + pos;
    result = FSi_ReadTable(&param, &entry, 8);
    if (result != ARCHIVE_RESULT_SUCCESS) {
        return result;
    }
    file->arg.openfiledirect.top = entry.top;
    file->arg.openfiledirect.bottom = entry.bottom;
    file->arg.openfiledirect.index = index;
    return FSi_TranslateCommand(file, ARCHIVE_COMMAND_OPEN_BY_RANGE);
}

// Open command by byte range: sets the file range and position.
FSResult FSi_OpenFileDirectCommand(FSFile *p_file) {
    p_file->prop.file.top = p_file->arg.openfiledirect.top;
    p_file->prop.file.pos = p_file->arg.openfiledirect.top;
    p_file->prop.file.bottom = p_file->arg.openfiledirect.bottom;
    p_file->prop.file.own_id = p_file->arg.openfiledirect.index;
    return ARCHIVE_RESULT_SUCCESS;
}

// Close command: nothing to do.
FSResult FSi_CloseFileCommand(FSFile *file) {
    return ARCHIVE_RESULT_SUCCESS;
}
