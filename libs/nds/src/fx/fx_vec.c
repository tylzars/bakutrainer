#include <nitro/fx.h>
#include <nitro/cp.h>

#define REG_DIVCNT (reg_CP_DIVCNT)
#define REG_DIV_NUMER (*(vs64 *) 0x04000290)
#define REG_DIV_DENOM (*(vs64 *) 0x04000298)
#define REG_DIV_RESULT (*(s64 *) 0x040002a0)
#define REG_SQRTCNT (reg_CP_SQRTCNT)
#define REG_SQRT_RESULT (*(s32 *) 0x040002b4)
#define REG_SQRT_PARAM (*(s64 *) 0x040002b8)

#define REG_CP_DIVCNT_BUSY_MASK 0x8000
#define DIVCNT_MODE_64_64 2
#define REG_CP_SQRTCNT_BUSY_MASK 0x8000
#define SQRTCNT_MODE_64 1

// Dot product of two 20.12 vectors, rounded to 20.12.
fx32 VEC_DotProduct(const Vec3 *firstVec, const Vec3 *secondVec) {
    return (fx32) (((fx64) firstVec->x * secondVec->x + (fx64) firstVec->y * secondVec->y +
                    (fx64) firstVec->z * secondVec->z + 0x800LL) >>
                   FX32_SHIFT);
}

// Cross product of two 20.12 vectors, rounded to 20.12.
void VEC_CrossProduct(const Vec3 *firstVec, const Vec3 *secondVec, Vec3 *result) {
    fx32 resultX =
        (fx32) (((fx64) firstVec->y * secondVec->z - (fx64) firstVec->z * secondVec->y + 0x800LL) >> FX32_SHIFT);
    fx32 y = (fx32) (((fx64) firstVec->z * secondVec->x - (fx64) firstVec->x * secondVec->z + 0x800LL) >> FX32_SHIFT);
    fx32 resultZ =
        (fx32) (((fx64) firstVec->x * secondVec->y - (fx64) firstVec->y * secondVec->x + 0x800LL) >> FX32_SHIFT);
    result->x = resultX;
    result->y = y;
    result->z = resultZ;
}

// Scales a vector to length 1.0 using the divider and square root coprocessors.
void VEC_Normalize(const Vec3 *src, Vec3 *dst) {
    fx64 squared = (fx64) src->x * src->x;
    fx64 scale;
    s32 s;
    squared += (fx64) src->y * src->y;
    squared += (fx64) src->z * src->z;
    REG_DIVCNT = DIVCNT_MODE_64_64;
    REG_DIV_NUMER = 0x1000000LL << 32;
    REG_DIV_DENOM = squared;
    REG_SQRTCNT = SQRTCNT_MODE_64;
    REG_SQRT_PARAM = squared << 2;
    while (REG_SQRTCNT & REG_CP_SQRTCNT_BUSY_MASK) {
    }
    s = REG_SQRT_RESULT;
    while (REG_DIVCNT & REG_CP_DIVCNT_BUSY_MASK) {
    }
    scale = REG_DIV_RESULT * s;
    dst->x = (fx32) ((scale * src->x + (0x1000LL << 32)) >> 45);
    dst->y = (fx32) ((scale * src->y + (0x1000LL << 32)) >> 45);
    dst->z = (fx32) ((scale * src->z + (0x1000LL << 32)) >> 45);
}
