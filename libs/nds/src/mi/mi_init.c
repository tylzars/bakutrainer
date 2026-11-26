#include <nitro/mi.h>

void MI_Init(void) {
    MI_SetWramBank(3);
    MI_StopDma(0);
}
