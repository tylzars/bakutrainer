#include <nitro/mi.h>

// Writes bank to the WRAM bank control byte at 0x4000247.
void MI_SetWramBank(u8 bank) {
    *(vu8 *) 0x4000247 = bank;
}
