#pragma once

#include "types.h"

#define FX32_SHIFT 12

static inline fx32 FX_Mul(fx32 v1, fx32 v2) {
    return (fx32) (((fx64) v1 * v2 + 0x800LL) >> FX32_SHIFT);
}

// Sine and cosine of 4096 angles, interleaved (sin, cos), in fx16.
extern const s16 FX_SinCosTable_[];

// 3D vector of fixed-point values.
typedef struct {
    fx32 x;
    fx32 y;
    fx32 z;
} Vec3;

// 3x3 matrix (rotation and scale only), row-major.
typedef struct {
    fx32 _[9];
} MtxFx33;

// 4x3 matrix (three basis rows plus translation), row-major.
typedef struct {
    fx32 _[12];
} MtxFx43;

// 4x4 matrix, row-major.
typedef struct {
    fx32 _[16];
} MtxFx44;

#ifdef __cplusplus
extern "C" {
#endif

fx32 FX_Div(fx32 numer, fx32 denom);
fx64 FX_GetDivResultFx64c(void);
fx32 FX_GetDivResult(void);
void FX_InvAsync(fx32 denom);
void FX_DivAsync(fx32 numer, fx32 denom);
u16 FX_Atan2Idx(fx32 y, fx32 x);

void MTX_ScaleApply33(const MtxFx33 *src, MtxFx33 *dst, fx32 scaleX, fx32 scaleY, fx32 scaleZ);
void MTX_Transpose33_(const MtxFx33 *src, MtxFx33 *dst);
void MTX_RotZ33_(MtxFx33 *m, fx32 sin, fx32 cos);
void MTX_MultVec33(const Vec3 *vec, const MtxFx33 *mtx, Vec3 *dst);
void MTX_ScaleApply43(const MtxFx43 *src, MtxFx43 *dst, fx32 scaleX, fx32 scaleY, fx32 scaleZ);
int MTX_Inverse43(const MtxFx43 *src, MtxFx43 *dst);
void MTX_Concat43(const MtxFx43 *lhs, const MtxFx43 *rhs, MtxFx43 *ab);
void MTX_LookAt(const Vec3 *pos, const Vec3 *up, const Vec3 *target, MtxFx43 *mtx);
void MTX_PerspectiveW(fx32 sinFov, fx32 cosFov, fx32 aspect, fx32 n, fx32 f, fx32 scale, MtxFx44 *mtx);
void MTX_OrthoW(fx32 t, fx32 b, fx32 l, fx32 r, fx32 n, fx32 f, fx32 scale, MtxFx44 *mtx);

fx32 VEC_DotProduct(const Vec3 *firstVec, const Vec3 *secondVec);
void VEC_CrossProduct(const Vec3 *firstVec, const Vec3 *secondVec, Vec3 *result);
void VEC_Normalize(const Vec3 *src, Vec3 *dst);

#ifdef __cplusplus
}
#endif
