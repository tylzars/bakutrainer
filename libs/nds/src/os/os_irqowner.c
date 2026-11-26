#include <nitro/os.h>

static u32 sIrqOwnerMask;
static u16 sIrqOwnerTable[9];

void OSi_InitVramExclusive(void) {
    int i;
    sIrqOwnerMask = 0;
    for (i = 0; i < 9; i++) {
        sIrqOwnerTable[i] = 0;
    }
}
