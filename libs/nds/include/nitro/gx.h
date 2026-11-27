#pragma once

#include "types.h"
#include <nitro/fx.h>

#define reg_GX_DISPCNT (*(vu32 *) 0x04000000)
#define reg_GX_DISPSTAT (*(vu16 *) 0x04000004)
#define reg_GX_DISP3DCNT (*(vu16 *) 0x04000060)

#define GX_DISPSTAT_VBLANK_IRQ 0x0008

#define GX_DISPCNT_MODE_MASK 0x30000
#define GX_DISPCNT_MODE_SHIFT 16
#define GX_DISPCNT_MODE_OFF 0
#define GX_DISPCNT_MODE_GRAPHICS 1

#define reg_G2_BG0CNT (*(vu16 *) 0x04000008)
#define reg_G2_BG3CNT (*(vu16 *) 0x0400000e)
#define reg_G2_BG0OFS (*(vu32 *) 0x04000010)

#define reg_G3X_GXFIFO (*(vu32 *) 0x04000400)
#define reg_G3X_CLEAR_COLOR (*(vu32 *) 0x04000350)
#define reg_G3X_CLEAR_DEPTH (*(vu16 *) 0x04000354)
#define reg_G3X_CLRIMAGE_OFFSET (*(vu16 *) 0x04000356)
#define reg_G3X_FOG_COLOR (*(vu32 *) 0x04000358)
#define reg_G3X_FOG_OFFSET (*(vu16 *) 0x0400035c)
#define reg_G3X_MTX_MODE (*(vu32 *) 0x04000440)
#define reg_G3X_MTX_PUSH (*(vu32 *) 0x04000444)
#define reg_G3X_MTX_POP (*(vu32 *) 0x04000448)
#define reg_G3X_MTX_STORE (*(vu32 *) 0x0400044c)
#define reg_G3X_MTX_IDENTITY (*(vu32 *) 0x04000454)
#define reg_G3X_MTX_SCALE (*(vu32 *) 0x0400046c)
#define reg_G3X_MTX_TRANS (*(vu32 *) 0x04000470)
#define reg_G3X_NORMAL (*(vu32 *) 0x04000484)
#define reg_G3X_TEXCOORD (*(vu32 *) 0x04000488)
#define reg_G3X_VTX_16 (*(vu32 *) 0x0400048c)
#define reg_G3X_VTX_XY (*(vu32 *) 0x04000494)
#define reg_G3X_POLYGON_ATTR (*(vu32 *) 0x040004a4)
#define reg_G3X_TEXIMAGE_PARAM (*(vu32 *) 0x040004a8)
#define reg_G3X_PLTT_BASE (*(vu32 *) 0x040004ac)
#define reg_G3X_DIF_AMB (*(vu32 *) 0x040004c0)
#define reg_G3X_SPE_EMI (*(vu32 *) 0x040004c4)
#define reg_G3X_LIGHT_COLOR (*(vu32 *) 0x040004cc)
#define reg_G3X_BEGIN_VTXS (*(vu32 *) 0x04000500)
#define reg_G3X_END_VTXS (*(vu32 *) 0x04000504)
#define reg_G3X_VIEWPORT (*(vu32 *) 0x04000580)
#define reg_G3X_BOX_TEST (*(vu32 *) 0x040005c0)
#define reg_G3X_POS_TEST (*(vu32 *) 0x040005c4)
#define reg_G3X_GXSTAT (*(vu32 *) 0x04000600)
#define reg_GX_VRAMCNT_WRAM (*(vu8 *) 0x04000247)
#define reg_GX_POWCNT (*(vu16 *) 0x04000304)
#define reg_G3_MTX_MULT_3x3 (*(vu32 *) 0x04000468)
#define reg_G3_POLYGON_ATTR (*(vu32 *) 0x040004a4)
#define reg_G3_TEXIMAGE_PARAM (*(vu32 *) 0x040004a8)
#define reg_G3_TEXPLTT_BASE (*(vu32 *) 0x040004ac)
#define reg_G3_SHININESS (*(vu32 *) 0x040004d0)
#define reg_GXS_DB_DISPCNT (*(vu32 *) 0x04001000)

#ifdef __cplusplus
extern "C" {
#endif

// DMA channel the GX code fills its tables with; -1 means CPU fills (it starts as 3).
extern s32 data_020644a4;

u16 GX_VBlankIntr(BOOL enable);
void GX_DispOff(void);
void GX_DispOn(void);
void GX_SetGraphicsMode(u32 dispMode, u32 bgMode, u32 bg0As);

// Copies 12 / 16 words to one fixed address (a FIFO port).
void GX_SendFifo48B(const void *src, volatile void *dst);
void GX_SendFifo64B(const void *src, volatile void *dst);

void G3_LoadMtx44(const MtxFx44 *mtx);
void G3_LoadMtx43(const MtxFx43 *mtx);
void G3_MultMtx33(const MtxFx33 *mtx);

void G3X_Init(void);
void G3X_Reset(void);
void G3X_ClearFifo(void);
void G3X_InitMtxStack(void);
void G3X_ResetMtxStack(void);
void G3X_SetFog(BOOL enable, int fogMode, int fogSlope, int fogOffset);
void G3X_SetFogTable(const u16 *fogTable);
void G3X_SetClearColor(int rgb, int alpha, int depth, int polygonID, BOOL fog);
void G3X_InitTable(void);
int G3X_GetMtxStackLevelPV(u32 *level);
int G3X_GetMtxStackLevelPJ(u32 *level);
int G3X_GetBoxTestResult(u32 *result);
int G3X_GetPositionTestResult(Vec3 *vec, fx32 *w);
void GXi_NopClearFifo128_(volatile void *fifo);

void G3i_PerspectiveW_(fx32 fovySin, fx32 fovyCos, fx32 aspect, fx32 n, fx32 f, fx32 scaleW, BOOL draw, MtxFx44 *mtx);
void G3i_OrthoW_(fx32 top, fx32 bottom, fx32 left, fx32 right, fx32 nearPlane, fx32 farPlane, fx32 scaleW, BOOL draw,
                 MtxFx44 *mtx);
void G3i_LookAt_(const Vec3 *camPos, const Vec3 *camUp, const Vec3 *target, BOOL draw, MtxFx43 *mtx);
void G3_RotZ(fx32 sin, fx32 cos);

#ifdef __cplusplus
}
#endif
