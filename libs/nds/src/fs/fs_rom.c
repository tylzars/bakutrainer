#include <nitro/fs.h>
#include <nitro/card.h>

// With this value in the mode halfword the archive gets no tables and refuses every command.
#define FS_MODE_NO_TABLES 2

// Address of the mode halfword; the table positions and sizes follow at offset 0x200. Written as an enum
// constant, the compiler keeps it in one register across the calls.
typedef enum { FS_MODE_ADDR = 0x027ffc40 } FSModeAddr;

typedef struct {
    /* 000 */ u16 mode;
    /* 002 */ u8 mUnk_002[0x1fe];
    /* 200 */ u32 fnt;
    /* 204 */ u32 fnt_size;
    /* 208 */ u32 fat;
    /* 20c */ u32 fat_size;
} FSRomInfo;

typedef struct {
    /* 00 */ int lock_id;
    /* 04 */ u32 dma;
    /* 08 */ u32 mOvt9Data;
    /* 0c */ u32 mOvt9Size;
    /* 10 */ u32 mOvt7Data;
    /* 14 */ u32 mOvt7Size;
} FSRomWork; /* 18 */

FSRomWork gFsRomWork;
FSArchive fsi_arc_rom;

static char gRomArchiveLabel[] = "rom";

// Ends the asynchronous ROM read of an archive.
void FSi_OnRomReadDone(void *p_arc) {
    FS_NotifyArchiveAsyncEnd(p_arc, CARD_IsPulledOut() ? FS_RESULT_ERROR : ARCHIVE_RESULT_SUCCESS);
}

// Archive read callback that reads from the card in the background.
FSResult FSi_ReadRomCallback(FSArchive *archive, void *dst, u32 src, u32 len) {
    CARDi_ReadRom(gFsRomWork.dma, src, dst, len, FSi_OnRomReadDone, archive, 1);
    return ARCHIVE_RESULT_RUNNING_IN_BACKGROUND;
}

// Archive write callback that always fails.
FSResult FSi_WriteDummyCallback(FSArchive *archive, const void *src, u32 dst, u32 len) {
    return ARCHIVE_RESULT_FAILED;
}

// ROM archive callback: locks and unlocks the card.
FSResult FSi_RomArchiveProc(FSFile *file, FSCommandType command) {
    switch (command) {
        case ARCHIVE_COMMAND_START_RUN:
            CARD_LockRom((u16) gFsRomWork.lock_id);
            return ARCHIVE_RESULT_SUCCESS;
        case ARCHIVE_COMMAND_STOP_RUN:
            CARD_UnlockRom((u16) gFsRomWork.lock_id);
            return ARCHIVE_RESULT_SUCCESS;
        case FS_COMMAND_WRITE:
            return ARCHIVE_RESULT_UNSUPPORTED;
    }
    return ARCHIVE_RESULT_NOT_HANDLED;
}

// Archive read callback that always fails.
FSResult FSi_ReadDummyCallback(FSArchive *archive, void *dst, u32 src, u32 len) {
    return ARCHIVE_RESULT_FAILED;
}

// Archive callback that rejects every command.
FSResult FSi_EmptyArchiveProc(FSFile *file, FSCommandType command) {
    return ARCHIVE_RESULT_UNSUPPORTED;
}

// Registers the "rom" archive and loads its tables from the ROM header.
void FSi_InitRom(u32 dmaNo) {
    volatile FSRomInfo *header;
    FSModeAddr addr;
    u32 fnt, fat;
    gFsRomWork.dma = dmaNo;
    gFsRomWork.lock_id = OS_GetLockID();
    gFsRomWork.mOvt9Data = 0;
    gFsRomWork.mOvt9Size = 0;
    gFsRomWork.mOvt7Data = 0;
    gFsRomWork.mOvt7Size = 0;
    CARD_Init();
    FS_InitArchive(&fsi_arc_rom);
    FS_RegisterArchiveName(&fsi_arc_rom, gRomArchiveLabel, 3);
    addr = FS_MODE_ADDR;
    header = (volatile FSRomInfo *) addr;
    if (header->mode == FS_MODE_NO_TABLES) {
        gFsRomWork.mOvt9Data = -1;
        gFsRomWork.mOvt9Size = 0;
        gFsRomWork.mOvt7Data = -1;
        gFsRomWork.mOvt7Size = 0;
        FS_SetArchiveProc(&fsi_arc_rom, FSi_EmptyArchiveProc, -1);
        FS_LoadArchive(&fsi_arc_rom, 0, 0, 0, 0, 0, FSi_ReadDummyCallback, FSi_WriteDummyCallback);
    } else {
        FS_SetArchiveProc(&fsi_arc_rom, FSi_RomArchiveProc,
                          (1 << FS_COMMAND_WRITE) | (1 << ARCHIVE_COMMAND_START_RUN) | (1 << ARCHIVE_COMMAND_STOP_RUN));
        fnt = header->fnt;
        if (fnt != -1 && fnt != 0) {
            fat = header->fat;
            if (fat != -1 && fat != 0) {
                FS_LoadArchive(&fsi_arc_rom, 0, fat, header->fat_size, fnt, header->fnt_size, FSi_ReadRomCallback,
                               FSi_WriteDummyCallback);
            }
        }
    }
}
