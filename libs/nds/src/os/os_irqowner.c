#include <nitro/os.h>

static u32 gVramBankLockedMask;
static u16 gVramBankLockIds[9];

// Sets the locked-bank mask and the nine bank lock ids to 0.
void OSi_InitVramExclusive(void) {
    int bankIndex;
    gVramBankLockedMask = 0;
    for (bankIndex = 0; bankIndex < 9; bankIndex++) {
        gVramBankLockIds[bankIndex] = 0;
    }
}
