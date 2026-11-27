#include <nitro/mi.h>
#include <nitro/gx.h>

// Writes bank to the WRAM bank control byte at 0x4000247.
void MI_SetWramBank(u8 bank) {
    reg_GX_VRAMCNT_WRAM = bank;
}
