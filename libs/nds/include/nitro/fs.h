#pragma once

#include "types.h"
#include <nitro/os.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct FSFile FSFile;
typedef struct FSArchive FSArchive;

typedef int FSResult;
typedef int FSCommandType;
typedef int FSSeekFileMode;

typedef struct {
    /* 00 */ FSArchive *arc;
    /* 04 */ u32 file_id;
} FSFileID;

// A position in a directory listing: the directory number, the number of the next file and the byte offset of the
// next name in the name table.
typedef struct {
    /* 00 */ FSArchive *arc;
    /* 04 */ u16 own_id;
    /* 06 */ u16 index;
    /* 08 */ u32 pos;
} FSDirPos;

// One entry of a directory listing: a file (arc, id) or a subdirectory (arc, own_id, index, pos) with its name.
#define FS_NAME_MAX 0x7f

typedef struct {
    union {
        /* 00 */ FSFileID file_id;
        /* 00 */ FSDirPos dir_id;
    } id;
    /* 0c */ u32 is_directory;
    /* 10 */ u32 name_len;
    /* 14 */ char name[FS_NAME_MAX + 1];
} FSDirEntry; /* 94 */

typedef FSResult (*FS_ARCHIVE_READ_FUNC)(FSArchive *p_arc, void *dst, u32 pos, u32 size);
typedef FSResult (*FS_ARCHIVE_WRITE_FUNC)(FSArchive *p_arc, const void *src, u32 pos, u32 size);
typedef FSResult (*FS_ARCHIVE_PROC_FUNC)(FSFile *p_file, FSCommandType command);

typedef struct {
    /* 00 */ FSFile *prev;
    /* 04 */ FSFile *next;
} FSFileLink;

// A byte offset in an archive's tables.
typedef struct {
    /* 00 */ FSArchive *arc;
    /* 04 */ u32 pos;
} FSiSyncReadParam;

// One entry of the file allocation table.
typedef struct {
    /* 00 */ u32 top;
    /* 04 */ u32 bottom;
} FSArchiveFAT;

// One directory entry of the name table.
typedef struct {
    /* 00 */ u32 start;
    /* 04 */ u16 index;
    /* 06 */ u16 parent;
} FSArchiveFNT;

// Archive flags.
#define FS_ARCHIVE_REGISTERED 0x001
#define FS_ARCHIVE_LOADED 0x002
#define FS_ARCHIVE_STOPPED 0x008
#define FS_ARCHIVE_RUNNING 0x010
#define FS_ARCHIVE_CANCEL_PENDING 0x020
#define FS_ARCHIVE_STOP_REQUESTED 0x040
#define FS_ARCHIVE_CLOSED 0x080
#define FS_ARCHIVE_ASYNC_BUSY 0x100
#define FS_ARCHIVE_SYNC_BUSY 0x200

// File flags.
#define FS_FILE_BUSY 0x01
#define FS_FILE_CANCEL_REQUESTED 0x02
#define FS_FILE_SYNC 0x04
#define FS_FILE_EXECUTING 0x08
#define FS_FILE_IS_FILE 0x10
#define FS_FILE_IS_DIR 0x20
#define FS_FILE_STARTED 0x40
// The flags a finished command clears.
#define FS_FILE_DONE_MASK (FS_FILE_BUSY | FS_FILE_CANCEL_REQUESTED | FS_FILE_SYNC | FS_FILE_EXECUTING | FS_FILE_STARTED)

// Commands.
#define FS_COMMAND_READ 0
#define FS_COMMAND_WRITE 1
#define FS_COMMAND_SEEK_DIR 2
#define FS_COMMAND_READ_DIR 3
#define FS_COMMAND_FIND_PATH 4
#define FS_COMMAND_GET_PATH 5
#define FS_COMMAND_OPEN_BY_ID 6
#define FS_COMMAND_OPEN_RANGE 7
#define FS_COMMAND_CLOSE 8
#define FS_COMMAND_NONE 0xe

// Commands 2 to 8 are always run to completion before the caller continues.
#define FS_COMMANDS_SYNC_MASK 0x1fc

// Events handed to an archive's callback in addition to the commands: a command sequence starts or ends.
#define FS_EVENT_START 9
#define FS_EVENT_END 10

// Results of a command. An archive's callback answers FS_RESULT_DEFAULT to leave the command to the built-in
// handler, or FS_RESULT_DEFAULT_ALWAYS to leave it to the built-in handler from now on.
#define FS_RESULT_OK 0
#define FS_RESULT_FAILURE 1
#define FS_RESULT_IN_PROGRESS 2
#define FS_RESULT_CANCELED 3
#define FS_RESULT_UNSUPPORTED 4
#define FS_RESULT_ERROR 5
#define FS_RESULT_ASYNC 6
#define FS_RESULT_DEFAULT 7
#define FS_RESULT_DEFAULT_ALWAYS 8

struct FSArchive {
    union {
        /* 00 */ char ptr[4];
        /* 00 */ u32 pack;
    } name;
    /* 04 */ FSArchive *next;
    /* 08 */ FSArchive *prev;
    /* 0c */ OSThreadQueue sync_q;
    /* 14 */ OSThreadQueue stat_q;
    /* 1c */ vu32 flag;
    /* 20 */ FSFileLink list;
    /* 28 */ u32 base;
    /* 2c */ u32 fat;
    /* 30 */ u32 fat_size;
    /* 34 */ u32 fnt;
    /* 38 */ u32 fnt_size;
    /* 3c */ u32 fat_bak;
    /* 40 */ u32 fnt_bak;
    /* 44 */ void *load_mem;
    /* 48 */ FS_ARCHIVE_READ_FUNC read_func;
    /* 4c */ FS_ARCHIVE_WRITE_FUNC write_func;
    /* 50 */ FS_ARCHIVE_READ_FUNC table_func;
    /* 54 */ FS_ARCHIVE_PROC_FUNC proc;
    /* 58 */ u32 proc_flag;
}; /* 5c */

typedef struct {
    /* 00 */ void *dst;
    /* 04 */ u32 len_org;
    /* 08 */ u32 len;
} FSReadFileInfo;

typedef struct {
    /* 00 */ const void *src;
    /* 04 */ u32 len_org;
    /* 08 */ u32 len;
} FSWriteFileInfo;

typedef struct {
    /* 00 */ FSDirPos pos;
} FSSeekDirInfo;

typedef struct {
    /* 00 */ FSDirEntry *p_entry;
    /* 04 */ BOOL skip_string;
} FSReadDirInfo;

typedef struct {
    /* 00 */ FSDirPos pos;
    /* 0c */ const u8 *path;
    /* 10 */ BOOL find_directory;
    union {
        /* 14 */ FSFileID *file;
        /* 14 */ FSDirPos *dir;
    } result;
} FSFindPathInfo;

typedef struct {
    /* 00 */ u8 *buf;
    /* 04 */ u32 buf_len;
    /* 08 */ u16 total_len;
    /* 0a */ u16 dir_id;
} FSGetPathInfo;

typedef struct {
    /* 00 */ FSFileID id;
} FSOpenFileFastInfo;

typedef struct {
    /* 00 */ u32 top;
    /* 04 */ u32 bottom;
    /* 08 */ u32 index;
} FSOpenFileDirectInfo;

typedef struct {
    /* 00 */ u32 reserved;
} FSCloseFileInfo;

struct FSFile {
    /* 00 */ FSFileLink link;
    /* 08 */ FSArchive *arc;
    /* 0c */ vu32 stat;
    /* 10 */ FSCommandType command;
    /* 14 */ FSResult error;
    /* 18 */ OSThreadQueue queue;
    // What the file or directory is positioned at.
    union {
        struct {
            /* 20 */ u32 own_id;
            /* 24 */ u32 top;
            /* 28 */ u32 bottom;
            /* 2c */ u32 pos;
        } file;
        struct {
            /* 20 */ FSDirPos pos;
            /* 2c */ u32 parent;
        } dir;
    } prop;
    // Arguments of the command being run.
    union {
        /* 30 */ FSReadFileInfo readfile;
        /* 30 */ FSWriteFileInfo writefile;
        /* 30 */ FSSeekDirInfo seekdir;
        /* 30 */ FSReadDirInfo readdir;
        /* 30 */ FSFindPathInfo findpath;
        /* 30 */ FSGetPathInfo getpath;
        /* 30 */ FSOpenFileFastInfo openfilefast;
        /* 30 */ FSOpenFileDirectInfo openfiledirect;
        /* 30 */ FSCloseFileInfo closefile;
    } arg;
}; /* 48 */

// Tests flag bits of an archive or a file; the result is a BOOL.
#define FS_ARCHIVE_HAS(arc, mask) ((((arc)->flag & (mask))) ? TRUE : FALSE)
#define FS_FILE_HAS(file, mask) ((((file)->stat & (mask))) ? TRUE : FALSE)

// Commands and their built-in handlers (fs_command.c).
void FSi_ReleaseCommand(FSFile *p_file, FSResult ret);
FSResult FSi_TranslateCommand(FSFile *p_file, FSCommandType command);
int FSi_StrNICmp(const u8 *str1, const u8 *str2, u32 len);
FSResult FSi_ReadTable(FSiSyncReadParam *p, void *dst, u32 len);
void FSi_SeekDirDirect(FSFile *p_dir, u32 id);
FSResult FSi_ReadFileCommand(FSFile *p_file);
FSResult FSi_WriteFileCommand(FSFile *p_file);
FSResult FSi_SeekDirCommand(FSFile *p_dir);
FSResult FSi_ReadDirCommand(FSFile *p_dir);
FSResult FSi_FindPathCommand(FSFile *p_dir);
FSResult FSi_GetPathCommand(FSFile *p_file);
FSResult FSi_OpenFileFastCommand(FSFile *p_file);
FSResult FSi_OpenFileDirectCommand(FSFile *p_file);
FSResult FSi_CloseFileCommand(FSFile *p_file);

// Archives (fs_archive.c)
u32 FSi_GetPackedName(const u8 *name, int name_len);
FSResult FSi_ReadMemCallback(FSArchive *p_arc, void *dst, u32 pos, u32 size);
FSResult FSi_WriteMemCallback(FSArchive *p_arc, const void *src, u32 pos, u32 size);
FSFile *FSi_NextCommand(FSArchive *p_arc);
void FSi_ExecuteAsyncCommand(FSFile *p_file);
BOOL FSi_ExecuteSyncCommand(FSFile *p_file);
BOOL FSi_SendCommand(FSFile *p_file, FSCommandType command);
void FS_InitArchive(FSArchive *p_arc);
FSArchive *FS_FindArchive(const char *name, int name_len);
BOOL FS_RegisterArchiveName(FSArchive *p_arc, const char *name, u32 name_len);
BOOL FS_LoadArchive(FSArchive *p_arc, u32 base, u32 fat, u32 fat_size, u32 fnt, u32 fnt_size,
                    FS_ARCHIVE_READ_FUNC read_func, FS_ARCHIVE_WRITE_FUNC write_func);
void FS_SetArchiveProc(FSArchive *p_arc, FS_ARCHIVE_PROC_FUNC proc, u32 flags);
void FS_NotifyArchiveAsyncEnd(FSArchive *p_arc, FSResult ret);

// Files (fs_file.c)
void FS_Init(u32 default_dma_no);
void FS_InitFile(FSFile *p_file);
BOOL FSi_FindPath(FSFile *p_dir, const u8 *path, FSFileID *p_file_id, FSDirPos *p_dir_pos);
s32 FSi_ReadFileCore(FSFile *p_file, void *dst, s32 len, BOOL async);
BOOL FS_ConvertPathToFileID(FSFileID *p_file_id, const char *path);
BOOL FS_OpenFileFast(FSFile *p_file, FSFileID file_id);
BOOL FS_OpenFile(FSFile *p_file, const char *path);
BOOL FS_CloseFile(FSFile *p_file);
BOOL FS_WaitAsync(FSFile *p_file);
s32 FS_ReadFileAsync(FSFile *p_file, void *dst, s32 len);
s32 FS_ReadFile(FSFile *p_file, void *dst, s32 len);
BOOL FS_SeekFile(FSFile *p_file, s32 offset, FSSeekFileMode origin);

// The ROM archive (fs_rom.c)
void FSi_OnRomReadDone(void *p_arc);
FSResult FSi_ReadRomCallback(FSArchive *p_arc, void *dst, u32 src, u32 len);
FSResult FSi_WriteDummyCallback(FSArchive *p_arc, const void *src, u32 dst, u32 len);
FSResult FSi_RomArchiveProc(FSFile *p_file, FSCommandType cmd);
FSResult FSi_ReadDummyCallback(FSArchive *p_arc, void *dst, u32 src, u32 len);
FSResult FSi_EmptyArchiveProc(FSFile *p_file, FSCommandType cmd);
void FSi_InitRom(u32 default_dma_no);

#ifdef __cplusplus
}
#endif
