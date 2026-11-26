#include <nitro/fs.h>
#include <nitro/mi.h>

// Built-in handlers by command number.
static FSResult (*const fsi_default_command[])(FSFile *) = {
    FSi_ReadFileCommand, FSi_WriteFileCommand,    FSi_SeekDirCommand,        FSi_ReadDirCommand,   FSi_FindPathCommand,
    FSi_GetPathCommand,  FSi_OpenFileFastCommand, FSi_OpenFileDirectCommand, FSi_CloseFileCommand,
};

// Unlinks the file from its archive's queue, clears its run flags, stores the result and wakes the waiting threads.
void FSi_ReleaseCommand(FSFile *p_file, FSResult ret) {
    OSIntrMode intr = OS_DisableInterrupts();
    FSFile *prev = p_file->link.prev;
    FSFile *next = p_file->link.next;
    if (prev != NULL) {
        prev->link.next = next;
    }
    if (next != NULL) {
        next->link.prev = prev;
    }
    p_file->link.prev = NULL;
    p_file->link.next = NULL;
    p_file->stat &= ~FS_FILE_DONE_MASK;
    p_file->error = ret;
    OS_WakeupThread(&p_file->queue);
    OS_RestoreInterrupts(intr);
}

// The archive's callback gets the first go; the built-in handler runs when it answers FS_RESULT_DEFAULT or does not
// take the command. A synchronous caller waits here for an asynchronous handler to finish.
FSResult FSi_TranslateCommand(FSFile *p_file, FSCommandType command) {
    FSResult ret;
    FSArchive *arc = p_file->arc;
    u32 bit = 1 << command;
    BOOL isSync = FS_FILE_HAS(p_file, FS_FILE_SYNC);
    u32 flags = arc->flag;
    if (isSync != 0) {
        flags |= FS_ARCHIVE_SYNC_BUSY;
    } else {
        flags |= FS_ARCHIVE_ASYNC_BUSY;
    }
    arc->flag = flags;
    if (arc->proc_flag & bit) {
        ret = arc->proc(p_file, command);
        switch (ret) {
            case FS_RESULT_OK:
            case FS_RESULT_FAILURE:
            case FS_RESULT_UNSUPPORTED:
                p_file->error = ret;
                break;
            case FS_RESULT_DEFAULT_ALWAYS:
                arc->proc_flag &= ~bit;
                ret = FS_RESULT_DEFAULT;
                break;
            default:
                break;
        }
    } else {
        ret = FS_RESULT_DEFAULT;
    }
    if (ret == FS_RESULT_DEFAULT) {
        ret = fsi_default_command[command](p_file);
    }
    if (ret == FS_RESULT_ASYNC) {
        if (FS_FILE_HAS(p_file, FS_FILE_SYNC) != 0) {
            OSIntrMode intr = OS_DisableInterrupts();
            if (FS_ARCHIVE_HAS(arc, FS_ARCHIVE_SYNC_BUSY) != 0) {
                do {
                    OS_SleepThread(&arc->sync_q);
                } while (FS_ARCHIVE_HAS(arc, FS_ARCHIVE_SYNC_BUSY) != 0);
            }
            ret = p_file->error;
            OS_RestoreInterrupts(intr);
        }
    } else {
        if (FS_FILE_HAS(p_file, FS_FILE_SYNC) == 0) {
            arc->flag &= ~FS_ARCHIVE_ASYNC_BUSY;
            FSi_ReleaseCommand(p_file, ret);
        } else {
            arc->flag &= ~FS_ARCHIVE_SYNC_BUSY;
            p_file->error = ret;
        }
    }
    return ret;
}

// Compares len characters, ignoring ASCII case; returns the difference of the first pair that differs.
int FSi_StrNICmp(const u8 *str1, const u8 *str2, u32 len) {
    u32 i;
    for (i = 0; i < len; i++) {
        int x = str1[i] - 'A';
        int y = str2[i] - 'A';
        if ((u32) x <= 25) {
            x += 32;
        }
        if ((u32) y <= 25) {
            y += 32;
        }
        if (x != y) {
            return x - y;
        }
    }
    return 0;
}

// Reads len bytes of an archive table through the archive's table function (waiting for an asynchronous one) and
// advances the position.
FSResult FSi_ReadTable(FSiSyncReadParam *p, void *dst, u32 len) {
    FSArchive *arc = p->arc;
    FSResult result;
    arc->flag |= FS_ARCHIVE_SYNC_BUSY;
    result = arc->table_func(arc, dst, p->pos, len);
    switch (result) {
        case FS_RESULT_OK:
        case FS_RESULT_FAILURE:
            arc->flag &= ~FS_ARCHIVE_SYNC_BUSY;
            break;
        case FS_RESULT_ASYNC: {
            OSIntrMode intr = OS_DisableInterrupts();
            if (FS_ARCHIVE_HAS(arc, FS_ARCHIVE_SYNC_BUSY) != 0) {
                do {
                    OS_SleepThread(&arc->sync_q);
                } while (FS_ARCHIVE_HAS(arc, FS_ARCHIVE_SYNC_BUSY) != 0);
            }
            OS_RestoreInterrupts(intr);
            result = arc->list.next->error;
            break;
        }
    }
    p->pos += len;
    return result;
}

void FSi_SeekDirDirect(FSFile *p_dir, u32 id) {
    p_dir->stat |= FS_FILE_SYNC;
    p_dir->arg.seekdir.pos.arc = p_dir->arc;
    p_dir->arg.seekdir.pos.pos = 0;
    p_dir->arg.seekdir.pos.index = 0;
    p_dir->arg.seekdir.pos.own_id = id;
    FSi_TranslateCommand(p_dir, FS_COMMAND_SEEK_DIR);
}

FSResult FSi_ReadFileCommand(FSFile *p_file) {
    u32 pos = p_file->prop.file.pos;
    u32 len = p_file->arg.readfile.len;
    FSArchive *arc = p_file->arc;
    void *dst = p_file->arg.readfile.dst;
    p_file->prop.file.pos = pos + len;
    return arc->read_func(arc, dst, pos, len);
}

FSResult FSi_WriteFileCommand(FSFile *p_file) {
    u32 pos = p_file->prop.file.pos;
    u32 len = p_file->arg.writefile.len;
    FSArchive *arc = p_file->arc;
    const void *src = p_file->arg.writefile.src;
    p_file->prop.file.pos = pos + len;
    return arc->write_func(arc, src, pos, len);
}

// Reads the directory's table entry and makes it the current directory.
FSResult FSi_SeekDirCommand(FSFile *p_dir) {
    FSArchive *arc = p_dir->arc;
    FSArchiveFNT entry;
    FSiSyncReadParam param;
    FSDirPos *dirPos = &p_dir->arg.seekdir.pos;
    FSResult result;
    param.arc = arc;
    param.pos = arc->fnt + dirPos->own_id * 8;
    result = FSi_ReadTable(&param, &entry, 8);
    if (result == FS_RESULT_OK) {
        p_dir->prop.dir.pos = *dirPos;
        if (dirPos->index == 0 && dirPos->pos == 0) {
            p_dir->prop.dir.pos.index = entry.index;
            p_dir->prop.dir.pos.pos = arc->fnt + entry.start;
        }
        p_dir->prop.dir.parent = entry.parent & 0xfff;
    }
    return result;
}

// Reads the next entry of the current directory; FS_RESULT_FAILURE marks the end of the directory.
FSResult FSi_ReadDirCommand(FSFile *p_dir) {
    FSDirEntry *entry = p_dir->arg.readdir.p_entry;
    u8 header;
    u16 dirId;
    FSiSyncReadParam param;
    FSResult result;
    param.arc = p_dir->arc;
    param.pos = p_dir->prop.dir.pos.pos;
    result = FSi_ReadTable(&param, &header, 1);
    if (result != FS_RESULT_OK) {
        return result;
    }
    entry->name_len = header & 0x7f;
    entry->is_directory = (header >> 7) & 1;
    if (entry->name_len == 0) {
        return FS_RESULT_FAILURE;
    }
    if (p_dir->arg.readdir.skip_string == 0) {
        result = FSi_ReadTable(&param, entry->name, entry->name_len);
        if (result != FS_RESULT_OK) {
            return result;
        }
        entry->name[entry->name_len] = 0;
    } else {
        param.pos += entry->name_len;
    }
    if (entry->is_directory != 0) {
        result = FSi_ReadTable(&param, &dirId, 2);
        if (result != FS_RESULT_OK) {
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

static inline BOOL IsPathNameChar(u32 c) {
    BOOL result = FALSE;
    if (c != 0 && c != '/' && c != '\\') {
        result = TRUE;
    }
    return result;
}

// Walks a path (dot and double-dot parts allowed, separated by / or \) from the start directory and stores the file
// id, or the directory position when a directory is wanted.
FSResult FSi_FindPathCommand(FSFile *p_dir) {
    FSDirEntry entry;
    const u8 *path = p_dir->arg.findpath.path;
    u32 wantDir = p_dir->arg.findpath.find_directory;
    FSi_TranslateCommand(p_dir, FS_COMMAND_SEEK_DIR);
    while (*path != 0) {
        int len = 0;
        u32 terminator;
        while (IsPathNameChar(terminator = path[len])) {
            len++;
        }
        if (terminator != 0 || wantDir != 0) {
            terminator = 1;
        }
        if (len == 0) {
            return FS_RESULT_FAILURE;
        }
        if (*path == '.') {
            if (len == 1) {
                path += 1;
                goto next;
            }
            if ((len == 2) & (path[1] == '.')) {
                if (p_dir->prop.dir.pos.own_id != 0) {
                    FSi_SeekDirDirect(p_dir, p_dir->prop.dir.parent);
                }
                path += 2;
                goto next;
            }
        }
        if (len > FS_NAME_MAX) {
            return FS_RESULT_FAILURE;
        }
        p_dir->arg.readdir.p_entry = &entry;
        p_dir->arg.readdir.skip_string = 0;
        do {
            if (FSi_TranslateCommand(p_dir, FS_COMMAND_READ_DIR) != 0) {
                return FS_RESULT_FAILURE;
            }
        } while (terminator != entry.is_directory || len != entry.name_len ||
                 FSi_StrNICmp(path, (u8 *) entry.name, len) != 0);
        if (terminator != 0) {
            p_dir->arg.seekdir.pos = entry.id.dir_id;
            path += len;
            FSi_TranslateCommand(p_dir, FS_COMMAND_SEEK_DIR);
        } else {
            if (wantDir != 0) {
                return FS_RESULT_FAILURE;
            }
            *p_dir->arg.findpath.result.file = entry.id.file_id;
            return FS_RESULT_OK;
        }
    next:
        path += (*path != 0);
    }
    if (wantDir == 0) {
        return FS_RESULT_FAILURE;
    }
    *p_dir->arg.findpath.result.dir = p_dir->prop.dir.pos;
    return FS_RESULT_OK;
}

static char data_020644bc[] = ":/";

// Stands for "no directory": the object a path is built for is a directory itself, or it was not found.
#define FS_NO_DIR 0x10000

// Builds the archive-qualified path of the open file or directory into the buffer and records its length; with no
// buffer it only measures.
FSResult FSi_GetPathCommand(FSFile *p_file) {
    FSArchive *arc = p_file->arc;
    FSDirEntry entry;
    FSFile tmp;
    int pos;
    u8 *buf;
    u32 target;
    int result;
    u32 i;
    u32 dirCount;
    u32 j;
    int len;
    u32 dir;
    FS_InitFile(&tmp);
    tmp.arc = p_file->arc;
    if (FS_FILE_HAS(p_file, FS_FILE_IS_DIR)) {
        dir = p_file->prop.dir.pos.own_id;
        target = FS_NO_DIR;
    } else {
        target = p_file->prop.file.own_id;
        if (p_file->arg.getpath.total_len != 0) {
            dir = p_file->arg.getpath.dir_id;
        } else {
            i = 0;
            dirCount = 0;
            dir = FS_NO_DIR;
            do {
                FSi_SeekDirDirect(&tmp, i);
                if (i == 0) {
                    // The root directory's parent field holds the number of directories.
                    dirCount = tmp.prop.dir.parent;
                }
                tmp.arg.readdir.p_entry = &entry;
                tmp.arg.readdir.skip_string = 1;
                if (FSi_TranslateCommand(&tmp, FS_COMMAND_READ_DIR) == 0) {
                    do {
                        if (entry.is_directory == 0 && entry.id.file_id.file_id == target) {
                            dir = tmp.prop.dir.pos.own_id;
                            break;
                        }
                    } while (FSi_TranslateCommand(&tmp, FS_COMMAND_READ_DIR) == 0);
                }
                if (dir != FS_NO_DIR) {
                    break;
                }
                i++;
            } while (i < dirCount);
        }
    }
    if (dir == FS_NO_DIR) {
        p_file->arg.getpath.total_len = 0;
        return FS_RESULT_FAILURE;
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
                if (FSi_TranslateCommand(&tmp, FS_COMMAND_READ_DIR) == 0) {
                    do {
                        if (entry.is_directory != 0 && entry.id.dir_id.own_id == j) {
                            len += entry.name_len + 1;
                            break;
                        }
                    } while (FSi_TranslateCommand(&tmp, FS_COMMAND_READ_DIR) == 0);
                }
                j = tmp.prop.dir.pos.own_id;
            } while (j != 0);
        }
        p_file->arg.getpath.total_len = len + 1;
        p_file->arg.getpath.dir_id = dir;
    }
    buf = p_file->arg.getpath.buf;
    if (buf == NULL) {
        return FS_RESULT_OK;
    }
    pos = p_file->arg.getpath.total_len;
    if (p_file->arg.getpath.buf_len < pos) {
        return FS_RESULT_FAILURE;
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
        MI_CpuCopy8(data_020644bc, buf + off, 2);
    }
    FSi_SeekDirDirect(&tmp, dir);
    if (target != FS_NO_DIR) {
        tmp.arg.readdir.p_entry = &entry;
        tmp.arg.readdir.skip_string = 0;
        if (FSi_TranslateCommand(&tmp, FS_COMMAND_READ_DIR) == 0) {
            do {
                if (entry.is_directory == 0 && entry.id.file_id.file_id == target) {
                    break;
                }
            } while (FSi_TranslateCommand(&tmp, FS_COMMAND_READ_DIR) == 0);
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
        if (FSi_TranslateCommand(&tmp, FS_COMMAND_READ_DIR) == 0) {
            do {
                if (entry.is_directory != 0 && entry.id.dir_id.own_id == dir) {
                    dir = entry.name_len;
                    MI_CpuCopy8(entry.name, buf + pos - dir, dir);
                    pos -= dir;
                    break;
                }
            } while (FSi_TranslateCommand(&tmp, FS_COMMAND_READ_DIR) == 0);
        }
        dir = tmp.prop.dir.pos.own_id;
    }
    return FS_RESULT_OK;
}

// Reads the file's allocation table entry and opens that range.
FSResult FSi_OpenFileFastCommand(FSFile *p_file) {
    FSArchive *arc = p_file->arc;
    u32 index = p_file->arg.openfilefast.id.file_id;
    u32 pos = index * 8;
    FSArchiveFAT entry;
    FSiSyncReadParam param;
    FSResult result;
    if (pos >= arc->fat_size) {
        return FS_RESULT_FAILURE;
    }
    param.arc = arc;
    param.pos = arc->fat + pos;
    result = FSi_ReadTable(&param, &entry, 8);
    if (result != FS_RESULT_OK) {
        return result;
    }
    p_file->arg.openfiledirect.top = entry.top;
    p_file->arg.openfiledirect.bottom = entry.bottom;
    p_file->arg.openfiledirect.index = index;
    return FSi_TranslateCommand(p_file, FS_COMMAND_OPEN_RANGE);
}

FSResult FSi_OpenFileDirectCommand(FSFile *p_file) {
    p_file->prop.file.top = p_file->arg.openfiledirect.top;
    p_file->prop.file.pos = p_file->arg.openfiledirect.top;
    p_file->prop.file.bottom = p_file->arg.openfiledirect.bottom;
    p_file->prop.file.own_id = p_file->arg.openfiledirect.index;
    return FS_RESULT_OK;
}

FSResult FSi_CloseFileCommand(FSFile *p_file) {
    return FS_RESULT_OK;
}
