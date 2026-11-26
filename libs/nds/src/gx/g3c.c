#include <nitro/fx.h>
#include <nitro/gx.h>
#include <nitro/mi.h>

#define G3_CMD_LOAD_MTX44 0x16
#define G3_CMD_LOAD_MTX43 0x17
#define G3_CMD_MULT_MTX33 0x1a

void G3_LoadMtx44(const MtxFx44 *mtx) {
    reg_G3X_GXFIFO = G3_CMD_LOAD_MTX44;
    GX_SendFifo64B(mtx, &reg_G3X_GXFIFO);
}

void G3_LoadMtx43(const MtxFx43 *mtx) {
    reg_G3X_GXFIFO = G3_CMD_LOAD_MTX43;
    GX_SendFifo48B(mtx, &reg_G3X_GXFIFO);
}

void G3_MultMtx33(const MtxFx33 *mtx) {
    reg_G3X_GXFIFO = G3_CMD_MULT_MTX33;
    MI_Copy36B(mtx, &reg_G3X_GXFIFO);
}
