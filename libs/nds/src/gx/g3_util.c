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

// Builds an orthographic projection and optionally loads it as the projection matrix.
void G3i_OrthoW_(fx32 t, fx32 b, fx32 l, fx32 r, fx32 n, fx32 f, fx32 scaleW, BOOL draw, MtxFx44 *mtx) {
    MtxFx44 tmp;
    if (mtx == 0) {
        mtx = &tmp;
    }
    MTX_OrthoW(t, b, l, r, n, f, scaleW, mtx);
    if (draw) {
        reg_G3X_MTX_MODE = G3X_MTXMODE_PROJECTION;
        G3_LoadMtx44(mtx);
    }
}

// Builds a view matrix and optionally loads it as the position matrix.
void G3i_LookAt_(const VecFx32 *camPos, const VecFx32 *camUp, const VecFx32 *target, BOOL draw, MtxFx43 *mtx) {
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
    vu32 *fifo = (vu32 *) 0x04000468;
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
