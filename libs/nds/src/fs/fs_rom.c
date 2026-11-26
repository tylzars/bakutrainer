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
    /* 08 */ u32 mUnk_08;
    /* 0c */ u32 mUnk_0c;
    /* 10 */ u32 mUnk_10;
    /* 14 */ u32 mUnk_14;
} FSRomWork; /* 18 */

FSRomWork data_020cc6bc;
FSArchive fsi_arc_rom;

static char data_020644c0[] = "rom";

// Ends the pending command with the card's result.
void FSi_OnRomReadDone(void *p_arc) {
    FS_NotifyArchiveAsyncEnd(p_arc, CARD_IsPulledOut() ? FS_RESULT_ERROR : FS_RESULT_OK);
}

// Starts a DMA transfer from the card and completes later.
FSResult FSi_ReadRomCallback(FSArchive *p_arc, void *dst, u32 src, u32 len) {
    CARDi_ReadRom(data_020cc6bc.dma, src, dst, len, FSi_OnRomReadDone, p_arc, 1);
    return FS_RESULT_ASYNC;
}

FSResult FSi_WriteDummyCallback(FSArchive *p_arc, const void *src, u32 dst, u32 len) {
    return FS_RESULT_FAILURE;
}

// Takes the card lock around a command sequence and refuses writes.
FSResult FSi_RomArchiveProc(FSFile *p_file, FSCommandType cmd) {
    switch (cmd) {
        case FS_EVENT_START:
            CARD_LockRom((u16) data_020cc6bc.lock_id);
            return FS_RESULT_OK;
        case FS_EVENT_END:
            CARD_UnlockRom((u16) data_020cc6bc.lock_id);
            return FS_RESULT_OK;
        case FS_COMMAND_WRITE:
            return FS_RESULT_UNSUPPORTED;
    }
    return FS_RESULT_DEFAULT_ALWAYS;
}

FSResult FSi_ReadDummyCallback(FSArchive *p_arc, void *dst, u32 src, u32 len) {
    return FS_RESULT_FAILURE;
}

FSResult FSi_EmptyArchiveProc(FSFile *p_file, FSCommandType cmd) {
    return FS_RESULT_UNSUPPORTED;
}

// Registers the card ROM archive under the name "rom"; the mode word selects an archive with no tables.
void FSi_InitRom(u32 default_dma_no) {
    volatile FSRomInfo *header;
    FSModeAddr addr;
    u32 fnt, fat;
    data_020cc6bc.dma = default_dma_no;
    data_020cc6bc.lock_id = OS_GetLockID();
    data_020cc6bc.mUnk_08 = 0;
    data_020cc6bc.mUnk_0c = 0;
    data_020cc6bc.mUnk_10 = 0;
    data_020cc6bc.mUnk_14 = 0;
    CARD_Init();
    FS_InitArchive(&fsi_arc_rom);
    FS_RegisterArchiveName(&fsi_arc_rom, data_020644c0, 3);
    addr = FS_MODE_ADDR;
    header = (volatile FSRomInfo *) addr;
    if (header->mode == FS_MODE_NO_TABLES) {
        data_020cc6bc.mUnk_08 = -1;
        data_020cc6bc.mUnk_0c = 0;
        data_020cc6bc.mUnk_10 = -1;
        data_020cc6bc.mUnk_14 = 0;
        FS_SetArchiveProc(&fsi_arc_rom, FSi_EmptyArchiveProc, -1);
        FS_LoadArchive(&fsi_arc_rom, 0, 0, 0, 0, 0, FSi_ReadDummyCallback, FSi_WriteDummyCallback);
    } else {
        FS_SetArchiveProc(&fsi_arc_rom, FSi_RomArchiveProc,
                          (1 << FS_COMMAND_WRITE) | (1 << FS_EVENT_START) | (1 << FS_EVENT_END));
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
