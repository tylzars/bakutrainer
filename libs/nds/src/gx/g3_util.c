#include <nitro/fx.h>
#include <nitro/gx.h>

#define G3X_MTXMODE_PROJECTION 0
#define G3X_MTXMODE_POSITION_VECTOR 2

// Builds a perspective projection (into a temporary when mtx is null) and optionally loads it as the projection matrix.
void G3i_PerspectiveW_(fx32 fovySin, fx32 fovyCos, fx32 aspect, fx32 n, fx32 f, fx32 scaleW, BOOL draw, MtxFx44 *mtx) {
    MtxFx44 tmp;
    if (mtx == 0) {
        mtx = &tmp;
    }
    MTX_PerspectiveW(fovySin, fovyCos, aspect, n, f, scaleW, mtx);
    if (draw) {
        reg_G3X_MTX_MODE = G3X_MTXMODE_PROJECTION;
        G3_LoadMtx44(mtx);
    }
}

// Builds an orthographic projection matrix from the six edge values, scaled by scaleW. With draw nonzero it sets the
// projection matrix mode and loads the 16 words with the 4x4 load command; with mtx not null it stores them there.
void G3i_OrthoW_(fx32 top, fx32 bottom, fx32 left, fx32 right, fx32 nearPlane, fx32 farPlane, fx32 scaleW, BOOL draw,
                 MtxFx44 *mtx) {
    MtxFx44 tmp;
    if (mtx == 0) {
        mtx = &tmp;
    }
    MTX_OrthoW(top, bottom, left, right, nearPlane, farPlane, scaleW, mtx);
    if (draw) {
        reg_G3X_MTX_MODE = G3X_MTXMODE_PROJECTION;
        G3_LoadMtx44(mtx);
    }
}

// Builds a view matrix from the camera position, the up vector and the target. With draw nonzero it sets the position
// vector matrix mode and loads the 12 words with the 4x3 load command; with mtx not null it stores them there.
void G3i_LookAt_(const Vec3 *camPos, const Vec3 *camUp, const Vec3 *target, BOOL draw, MtxFx43 *mtx) {
    MtxFx43 tmp;
    if (mtx == 0) {
        mtx = &tmp;
    }
    MTX_LookAt(camPos, camUp, target, mtx);
    if (draw) {
        reg_G3X_MTX_MODE = G3X_MTXMODE_POSITION_VECTOR;
        G3_LoadMtx43(mtx);
    }
}

// Multiplies the current matrix by a rotation about the Z axis.
void G3_RotZ(fx32 sin, fx32 cos) {
    vu32 *fifo = &reg_G3_MTX_MULT_3x3;
    *fifo = cos;
    *fifo = sin;
    *fifo = 0;
    *fifo = -sin;
    *fifo = cos;
    *fifo = 0;
    *fifo = 0;
    *fifo = 0;
    *fifo = 0x1000;
}
