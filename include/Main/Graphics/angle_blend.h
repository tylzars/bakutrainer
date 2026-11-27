#pragma once

#include "types.h"
#include <nitro/fx.h>

#ifdef __cplusplus
extern "C" {
#endif

void BlendAngles(u32 weight, u32 shift, u16 *cur, const u16 *target);
void BlendVec3(int weight, int shift, Vec3 *dst, const Vec3 *target);

#ifdef __cplusplus
}
#endif
