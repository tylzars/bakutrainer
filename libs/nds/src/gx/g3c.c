#include <nitro/fx.h>
#include <nitro/gx.h>
#include <nitro/mi.h>

#define G3_CMD_LOAD_MTX44 0x16
#define G3_CMD_LOAD_MTX43 0x17
#define G3_CMD_MULT_MTX33 0x1a

// Sends the load 4x4 matrix command and the 16 words of mtx to the geometry FIFO.
void G3_LoadMtx44(const MtxFx44 *mtx) {
    reg_G3X_GXFIFO = 0x16;
    GX_SendFifo64B(mtx, (void *) &reg_G3X_GXFIFO);
}

// Sends the load 4x3 matrix command and the 12 words of mtx to the geometry FIFO.
void G3_LoadMtx43(const MtxFx43 *mtx) {
    reg_G3X_GXFIFO = 0x17;
    GX_SendFifo48B(mtx, (void *) &reg_G3X_GXFIFO);
}

// Sends the multiply by 3x3 matrix command and the 9 words of mtx to the geometry FIFO.
void G3_MultMtx33(const MtxFx33 *mtx) {
    reg_G3X_GXFIFO = 0x1a;
    MI_Copy36B(mtx, (void *) &reg_G3X_GXFIFO);
}
