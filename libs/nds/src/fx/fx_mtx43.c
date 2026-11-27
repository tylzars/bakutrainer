#include <nitro/fx.h>
#include <nitro/mi.h>

#define MUL_FIXED12_NO_ROUND(a, b) ((fx32) (((fx64) (a) * (b)) >> FX32_SHIFT))

// Scales the three rows of the 3x3 part by x, y and z and copies the translation.
void MTX_ScaleApply43(const MtxFx43 *src, MtxFx43 *dst, fx32 scaleX, fx32 scaleY, fx32 scaleZ) {
    MTX_ScaleApply33((const MtxFx33 *) src, (MtxFx33 *) dst, scaleX, scaleY, scaleZ);
    dst->_[9] = src->_[9];
    dst->_[10] = src->_[10];
    dst->_[11] = src->_[11];
}

#define CROSS64(a, d, b, c) ((fx64) (a) * (d) - (fx64) (b) * (c))
// Back from a 64-bit product sum to fx32: truncated, or rounded to the nearest 1/4096.
#define DOT3_FIXED12(x) ((fx32) ((x) >> 12))
#define ROUND12(x) ((fx32) (((x) + (fx64) 0x800) >> 12))

// Writes the inverse of the 4x3 matrix at src to dst and returns 0, or returns -1 without writing when the determinant
// is 0.
int MTX_Inverse43(const MtxFx43 *src, MtxFx43 *dst) {
    MtxFx43 resultBuffer;
    MtxFx43 *out;
    fx32 det;                  // the determinant, later its reciprocal
    fx32 minor0, minor1, minor2;
    fx32 minor3, minor6, minor4, minor7;   // named after the element each one ends up in (transposed)

    if (src == dst) {
        out = &resultBuffer;
    } else {
        out = dst;
    }

    // Minors of the first row (rounded), then the determinant by expansion along that row.
    minor0 = ROUND12(CROSS64(src->_[4], src->_[8], src->_[5], src->_[7]));
    minor1 = ROUND12(CROSS64(src->_[3], src->_[8], src->_[5], src->_[6]));
    minor2 = ROUND12(CROSS64(src->_[3], src->_[7], src->_[4], src->_[6]));

    det = ROUND12(CROSS64(src->_[0], minor0, src->_[1], minor1) + (fx64) src->_[2] * minor2);

    if (det == 0) {
        return -1;
    }

    // Start 1/det on the divider and fill the wait with four more minors (truncated).
    FX_InvAsync(det);

    minor3 = DOT3_FIXED12(CROSS64(src->_[1], src->_[8], src->_[7], src->_[2]));
    minor6 = DOT3_FIXED12(CROSS64(src->_[1], src->_[5], src->_[4], src->_[2]));
    minor4 = DOT3_FIXED12(CROSS64(src->_[0], src->_[8], src->_[6], src->_[2]));
    minor7 = DOT3_FIXED12(CROSS64(src->_[0], src->_[5], src->_[3], src->_[2]));

    // Adjugate times 1/det, with the checkerboard signs; the last two minors are formed in place.
    det = FX_GetDivResult();
    out->_[0] = MUL_FIXED12_NO_ROUND(det, minor0);
    out->_[1] = -MUL_FIXED12_NO_ROUND(det, minor3);
    out->_[2] = MUL_FIXED12_NO_ROUND(det, minor6);

    out->_[3] = -MUL_FIXED12_NO_ROUND(det, minor1);
    out->_[4] = MUL_FIXED12_NO_ROUND(det, minor4);
    out->_[5] = -MUL_FIXED12_NO_ROUND(det, minor7);

    out->_[6] = MUL_FIXED12_NO_ROUND(det, minor2);
    out->_[7] = -MUL_FIXED12_NO_ROUND(det, DOT3_FIXED12(CROSS64(src->_[0], src->_[7], src->_[6], src->_[1])));
    out->_[8] = MUL_FIXED12_NO_ROUND(det, DOT3_FIXED12(CROSS64(src->_[0], src->_[4], src->_[3], src->_[1])));

    // New translation: -(old translation) * (new 3x3 part), one column at a time.
    out->_[9] = -DOT3_FIXED12((fx64) out->_[0] * src->_[9] + (fx64) out->_[3] * src->_[10] + (fx64) out->_[6] * src->_[11]);
    out->_[10] = -DOT3_FIXED12((fx64) out->_[1] * src->_[9] + (fx64) out->_[4] * src->_[10] + (fx64) out->_[7] * src->_[11]);
    out->_[11] = -DOT3_FIXED12((fx64) out->_[2] * src->_[9] + (fx64) out->_[5] * src->_[10] + (fx64) out->_[8] * src->_[11]);

    if (out == &resultBuffer) {
        MI_Copy48B(&resultBuffer, dst);
    }
    return 0;
}

#undef CROSS64
#undef DOT3_FIXED12
#undef ROUND12

// Multiplies the 4x3 matrices a and b and writes the product to ab; ab may be the same as a or b.
void MTX_Concat43(const MtxFx43 *lhs, const MtxFx43 *rhs, MtxFx43 *ab) {
    MtxFx43 resultBuffer;
    MtxFx43 *p;
    fx32 rowElement0, y, z;
    fx32 columnElement0, yy, zz;

    if (ab == rhs) {
        p = &resultBuffer;
    } else {
        p = ab;
    }
    rowElement0 = lhs->_[0];
    y = lhs->_[1];
    z = lhs->_[2];
    p->_[0] = (fx32) (((fx64) rowElement0 * rhs->_[0] + (fx64) y * rhs->_[3] + (fx64) z * rhs->_[6]) >> FX32_SHIFT);
    p->_[1] = (fx32) (((fx64) rowElement0 * rhs->_[1] + (fx64) y * rhs->_[4] + (fx64) z * rhs->_[7]) >> FX32_SHIFT);
    columnElement0 = rhs->_[2];
    yy = rhs->_[5];
    zz = rhs->_[8];
    p->_[2] = (fx32) (((fx64) rowElement0 * columnElement0 + (fx64) y * yy + (fx64) z * zz) >> FX32_SHIFT);
    rowElement0 = lhs->_[3];
    y = lhs->_[4];
    z = lhs->_[5];
    p->_[5] = (fx32) (((fx64) rowElement0 * columnElement0 + (fx64) y * yy + (fx64) z * zz) >> FX32_SHIFT);
    p->_[4] = (fx32) (((fx64) rowElement0 * rhs->_[1] + (fx64) y * rhs->_[4] + (fx64) z * rhs->_[7]) >> FX32_SHIFT);
    columnElement0 = rhs->_[0];
    yy = rhs->_[3];
    zz = rhs->_[6];
    p->_[3] = (fx32) (((fx64) rowElement0 * columnElement0 + (fx64) y * yy + (fx64) z * zz) >> FX32_SHIFT);
    rowElement0 = lhs->_[6];
    y = lhs->_[7];
    z = lhs->_[8];
    p->_[6] = (fx32) (((fx64) rowElement0 * columnElement0 + (fx64) y * yy + (fx64) z * zz) >> FX32_SHIFT);
    p->_[7] = (fx32) (((fx64) rowElement0 * rhs->_[1] + (fx64) y * rhs->_[4] + (fx64) z * rhs->_[7]) >> FX32_SHIFT);
    columnElement0 = rhs->_[2];
    yy = rhs->_[5];
    zz = rhs->_[8];
    p->_[8] = (fx32) (((fx64) rowElement0 * columnElement0 + (fx64) y * yy + (fx64) z * zz) >> FX32_SHIFT);
    rowElement0 = lhs->_[9];
    y = lhs->_[10];
    z = lhs->_[11];
    p->_[11] =
        (fx32) ((((fx64) rowElement0 * columnElement0 + (fx64) y * yy + (fx64) z * zz) >> FX32_SHIFT) + rhs->_[11]);
    p->_[10] = (fx32) ((((fx64) rowElement0 * rhs->_[1] + (fx64) y * rhs->_[4] + (fx64) z * rhs->_[7]) >> FX32_SHIFT) +
                       rhs->_[10]);
    columnElement0 = rhs->_[0];
    yy = rhs->_[3];
    zz = rhs->_[6];
    p->_[9] =
        (fx32) ((((fx64) rowElement0 * columnElement0 + (fx64) y * yy + (fx64) z * zz) >> FX32_SHIFT) + rhs->_[9]);

    if (p == &resultBuffer) {
        *ab = resultBuffer;
    }
}

// View matrix from the camera position, the up vector and the target.
void MTX_LookAt(const Vec3 *pos, const Vec3 *up, const Vec3 *target, MtxFx43 *mtx) {
    Vec3 vz, vx, vy;
    vz.x = pos->x - target->x;
    vz.y = pos->y - target->y;
    vz.z = pos->z - target->z;
    VEC_Normalize(&vz, &vz);
    VEC_CrossProduct(up, &vz, &vx);
    VEC_Normalize(&vx, &vx);
    VEC_CrossProduct(&vz, &vx, &vy);
    mtx->_[0] = vx.x;
    mtx->_[1] = vy.x;
    mtx->_[2] = vz.x;
    mtx->_[3] = vx.y;
    mtx->_[4] = vy.y;
    mtx->_[5] = vz.y;
    mtx->_[6] = vx.z;
    mtx->_[7] = vy.z;
    mtx->_[8] = vz.z;
    mtx->_[9] = -VEC_DotProduct(pos, &vx);
    mtx->_[10] = -VEC_DotProduct(pos, &vy);
    mtx->_[11] = -VEC_DotProduct(pos, &vz);
}
