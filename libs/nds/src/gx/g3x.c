#include <nitro/fx.h>
#include <nitro/gx.h>
#include <nitro/mi.h>

#define G3X_GXSTAT_BUSY 0x08000000
#define G3X_GXSTAT_ERROR_CLEAR 0x8000

s32 data_020644a4 = 3;

// Resets the geometry engine and its registers to the start state: clears the FIFO and the matrix stacks, sets the
// clear color, depth, fog and BG0 registers, clears the tables and sets the default polygon attributes.
void G3X_Init(void) {
    G3X_ClearFifo();
    reg_G3X_END_VTXS = 0;
    while (reg_G3X_GXSTAT & G3X_GXSTAT_BUSY) {
    }
    reg_GX_DISP3DCNT = 0;
    reg_G3X_GXSTAT = 0;
    reg_G2_BG0OFS = 0;
    reg_GX_DISP3DCNT |= 0x2000;
    reg_GX_DISP3DCNT |= 0x1000;
    reg_GX_DISP3DCNT &= ~0x3002;
    reg_GX_DISP3DCNT = (u16) ((reg_GX_DISP3DCNT & ~0x3000) | 0x10);
    reg_GX_DISP3DCNT &= 0xcffb;
    reg_G3X_GXSTAT |= G3X_GXSTAT_ERROR_CLEAR;
    reg_G3X_GXSTAT = (reg_G3X_GXSTAT & ~0xc0000000) | 0x80000000;
    G3X_InitMtxStack();
    reg_G3X_CLEAR_COLOR = 0;
    reg_G3X_CLEAR_DEPTH = 0x7fff;
    reg_G3X_CLRIMAGE_OFFSET = 0;
    reg_G3X_FOG_COLOR = 0;
    reg_G3X_FOG_OFFSET = 0;
    reg_G2_BG0CNT &= ~3;
    G3X_InitTable();
    *(vu32 *) 0x040004a4 = 0x1f0080;
    *(vu32 *) 0x040004a8 = 0;
    *(vu32 *) 0x040004ac = 0;
}

// Waits for the geometry engine, resets the matrix stacks and sets the default polygon attributes, texture
// parameters and palette base.
void G3X_Reset(void) {
    while (reg_G3X_GXSTAT & G3X_GXSTAT_BUSY) {
    }
    reg_G3X_GXSTAT |= G3X_GXSTAT_ERROR_CLEAR;
    reg_GX_DISP3DCNT |= 0x2000;
    reg_GX_DISP3DCNT |= 0x1000;
    G3X_ResetMtxStack();
    *(vu32 *) 0x040004a4 = 0x1f0080;
    *(vu32 *) 0x040004a8 = 0;
    *(vu32 *) 0x040004ac = 0;
}

// Writes 128 zero words to the geometry FIFO, then waits for the geometry engine.
void G3X_ClearFifo(void) {
    GXi_NopClearFifo128_((void *) &reg_G3X_GXFIFO);
    while (reg_G3X_GXSTAT & 0x8000000) {
    }
}

// Pops the projection and position vector stacks to their bottom and loads the identity matrix into the texture,
// projection and position vector matrices.
void G3X_InitMtxStack(void) {
    u32 positionLevel;
    u32 pj;
    reg_G3X_GXSTAT |= G3X_GXSTAT_ERROR_CLEAR;
// Reads the position/vector matrix stack level (GXSTAT bits 8-12) into *level. Returns -1 while the stack is busy
// (GXSTAT bit 14 set).
    while (G3X_GetMtxStackLevelPV(&positionLevel) != 0) {
    }
// Reads the projection matrix stack level (GXSTAT bit 13) into *level. Returns -1 while the stack is busy
// (GXSTAT bit 14 set).
    while (G3X_GetMtxStackLevelPJ(&pj) != 0) {
    }
    reg_G3X_MTX_MODE = 3;
    reg_G3X_MTX_IDENTITY = 0;
    reg_G3X_MTX_MODE = 0;
    if (pj != 0) {
        reg_G3X_MTX_POP = pj;
    }
    reg_G3X_MTX_IDENTITY = 0;
    reg_G3X_MTX_MODE = 2;
    reg_G3X_MTX_POP = positionLevel;
    reg_G3X_MTX_IDENTITY = 0;
}

// As G3X_InitMtxStack, except that the projection matrix does not get the identity matrix.
void G3X_ResetMtxStack(void) {
    u32 positionLevel;
    u32 pj;
    reg_G3X_GXSTAT |= G3X_GXSTAT_ERROR_CLEAR;
    while (G3X_GetMtxStackLevelPV(&positionLevel) != 0) {
    }
    while (G3X_GetMtxStackLevelPJ(&pj) != 0) {
    }
    reg_G3X_MTX_MODE = 3;
    reg_G3X_MTX_IDENTITY = 0;
    reg_G3X_MTX_MODE = 0;
    if (pj != 0) {
        reg_G3X_MTX_POP = pj;
    }
    reg_G3X_MTX_MODE = 2;
    reg_G3X_MTX_POP = positionLevel;
    reg_G3X_MTX_IDENTITY = 0;
}

// With enable nonzero, sets the fog offset and the fog mode and slope bits of DISP3DCNT and turns the fog on;
// otherwise clears the fog bits.
void G3X_SetFog(BOOL enable, int fogMode, int fogSlope, int fogOffset) {
    if (enable) {
        reg_G3X_FOG_OFFSET = (u16) fogOffset;
        reg_GX_DISP3DCNT = (u16) ((fogSlope << 8) | (fogMode << 6) | 0x80 | (reg_GX_DISP3DCNT & ~0x3f40));
    } else {
        reg_GX_DISP3DCNT &= 0xcf7f;
    }
}

// Copies the 8 words of fogTable to the fog table registers.
void G3X_SetFogTable(const u16 *fogTable) {
    MI_Copy32B(fogTable, (void *) 0x4000360);
}

void G3X_SetClearColor(int rgb, int alpha, int depth, int polygonID, BOOL fog) {
    u32 value;

    value = rgb | (alpha << 16) | (polygonID << 24);
    if (fog != 0) {
        value |= 0x8000;
    }
    reg_G3X_CLEAR_COLOR = value;
    reg_G3X_CLEAR_DEPTH = depth;
}

void G3X_InitTable(void) {
    int writeIndex;
    if (data_020644a4 != -1) {
        MI_DmaFill32Async(data_020644a4, (void *) 0x04000330, 0, 0x10, 0, 0);
        MI_DmaFill32(data_020644a4, (void *) 0x04000360, 0, 0x60);
    } else {
        MIi_CpuClear32(0, (void *) 0x04000330, 0x10);
        MIi_CpuClear32(0, (void *) 0x04000360, 0x60);
    }
    for (writeIndex = 0; writeIndex < 32; writeIndex++) {
        *(vu32 *) 0x040004d0 = 0;
    }
}

// Reads the position/vector matrix stack level (GXSTAT bits 8-12) into *level. Returns -1 while the stack is busy
// (GXSTAT bit 14 set).
int G3X_GetMtxStackLevelPV(u32 *level) {
    if (reg_G3X_GXSTAT & 0x4000) {
        return -1;
    }
    *level = (reg_G3X_GXSTAT & 0x1f00) >> 8;
    return 0;
}

// Reads the projection matrix stack level (GXSTAT bit 13) into *level. Returns -1 while the stack is busy
// (GXSTAT bit 14 set).
int G3X_GetMtxStackLevelPJ(u32 *level) {
    if (reg_G3X_GXSTAT & 0x4000) {
        return -1;
    }
    *level = (reg_G3X_GXSTAT & 0x2000) >> 13;
    return 0;
}

int G3X_GetBoxTestResult(u32 *result) {
    if (reg_G3X_GXSTAT & 1) {
        return -1;
    }
    *result = reg_G3X_GXSTAT & 2;
    return 0;
}

// Reads the vertex position test result; -1 while the test is running.
int G3X_GetPositionTestResult(Vec3 *vec, fx32 *w) {
    if (reg_G3X_GXSTAT & 1) {
        return -1;
    }
    vec->x = *(vu32 *) 0x04000620;
    vec->y = *(vu32 *) 0x04000624;
    vec->z = *(vu32 *) 0x04000628;
    *w = *(vu32 *) 0x0400062c;
    return 0;
}

// Writes 32 groups of four zero words (128 words in all) to the same write-only FIFO port.
// Not compiled: zeroes r1, r2, r3 and ip and stores them with 32 `stmia r0, {r1, r2, r3, ip}`. One stm of four
// stores needs four different registers, but the compiler loads a constant at each use and merges equal constants
// of a straight-line block into one register before colouring (after colouring, a repeated constant becomes a
// register copy), so every store gets the same register; struct copies move data through r0-r3 only. Without
// optimisation nothing is merged, but register variables then live in r4-r7 and stores are not combined.
// clang-format off
asm void GXi_NopClearFifo128_(volatile void *fifo) {
    // four zero registers
    mov r1, #0
    mov r2, #0
    mov r3, #0
    mov ip, #0
    // 32 stores of four words to the port
    stmia r0, {r1, r2, r3, ip}
    stmia r0, {r1, r2, r3, ip}
    stmia r0, {r1, r2, r3, ip}
    stmia r0, {r1, r2, r3, ip}
    stmia r0, {r1, r2, r3, ip}
    stmia r0, {r1, r2, r3, ip}
    stmia r0, {r1, r2, r3, ip}
    stmia r0, {r1, r2, r3, ip}
    stmia r0, {r1, r2, r3, ip}
    stmia r0, {r1, r2, r3, ip}
    stmia r0, {r1, r2, r3, ip}
    stmia r0, {r1, r2, r3, ip}
    stmia r0, {r1, r2, r3, ip}
    stmia r0, {r1, r2, r3, ip}
    stmia r0, {r1, r2, r3, ip}
    stmia r0, {r1, r2, r3, ip}
    stmia r0, {r1, r2, r3, ip}
    stmia r0, {r1, r2, r3, ip}
    stmia r0, {r1, r2, r3, ip}
    stmia r0, {r1, r2, r3, ip}
    stmia r0, {r1, r2, r3, ip}
    stmia r0, {r1, r2, r3, ip}
    stmia r0, {r1, r2, r3, ip}
    stmia r0, {r1, r2, r3, ip}
    stmia r0, {r1, r2, r3, ip}
    stmia r0, {r1, r2, r3, ip}
    stmia r0, {r1, r2, r3, ip}
    stmia r0, {r1, r2, r3, ip}
    stmia r0, {r1, r2, r3, ip}
    stmia r0, {r1, r2, r3, ip}
    stmia r0, {r1, r2, r3, ip}
    stmia r0, {r1, r2, r3, ip}
    bx lr
}
// clang-format on
