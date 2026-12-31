#include "types.h"
#include <nitro/init.h>

// The autoload list: in the image after the static data, at ARM9_BSS_START + 0x420 (lcf_edits.txt).
extern u8 gAutoloadListStart[];
extern u8 gAutoloadListEnd[];
extern u8 ARM9_BSS_START[];

// End of the .bss (delinks.txt), the end of the range the start-up code clears.
#define ARM9_BSS_END 0x020ce200

// The block sits in .text right after the start-up code, where the start-up code reads it.
#pragma define_section BUILD_INFO_TEXT ".text"                                                                         \
                                       ".bss" abs32 RWX
#pragma section BUILD_INFO_TEXT begin

BuildInfoBlock BuildInfo = {
    gAutoloadListStart,
    gAutoloadListEnd,
    ARM9_BSS_START,
    ARM9_BSS_START,
    (void *) ARM9_BSS_END,
    NULL,
    0x04027539,
    0xdec00621,
    0x2106c0de,
    "[SDK+Actimagine:Mobiclip SDK V1.0.3]",
    "[SDK+NINTENDO:BACKUP]",
};

#pragma section BUILD_INFO_TEXT end
