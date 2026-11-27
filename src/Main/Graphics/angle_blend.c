#include "types.h"
#include <Main/System/random_angle.h>
#include <Main/Graphics/angle_blend.h>

#pragma thumb off

void BlendAngles(u32 weight, u32 shift, u16 *cur, const u16 *target) {
    int delta[3];
    int altDelta[3];
    u16 alt[3];
    u32 i;
    int firstDelta;
    int secondDelta;
    int thirdDelta;

    delta[0] = AngleDelta(cur[0], target[0]);
    delta[1] = AngleDelta(cur[1], target[1]);
    delta[2] = AngleDelta(cur[2], target[2]);
    secondDelta = delta[1];
    firstDelta = delta[0];
    thirdDelta = delta[2];
    if (((firstDelta | secondDelta | thirdDelta) & 0x7fff) == 0) {
        return;
    }
    if (firstDelta < 0) {
        firstDelta = -firstDelta;
    }
    if (secondDelta < 0) {
        secondDelta = -secondDelta;
    }
    if (thirdDelta < 0) {
        thirdDelta = -thirdDelta;
    }
    if (firstDelta > 0x2800 || secondDelta > 0x2800 || thirdDelta > 0x2800) {
        alt[0] = cur[0] + 0x8000;
        alt[1] = 0x8000 - cur[1];
        alt[2] = cur[2] + 0x8000;
        altDelta[0] = AngleDelta(alt[0], target[0]);
        altDelta[1] = AngleDelta(alt[1], target[1]);
        altDelta[2] = AngleDelta(alt[2], target[2]);
        if ((altDelta[0] < 0 ? -altDelta[0] : altDelta[0]) + (altDelta[1] < 0 ? -altDelta[1] : altDelta[1]) +
                (altDelta[2] < 0 ? -altDelta[2] : altDelta[2]) <
            firstDelta + secondDelta + thirdDelta) {
            for (i = 0; i < 3; i++) {
                s16 altStep;
                altStep = (weight * altDelta[i]) >> shift;
                cur[i] = alt[i] + altStep;
            }
            return;
        }
    }
    for (i = 0; i < 3; i++) {
        s16 directStep;
        directStep = (weight * delta[i]) >> shift;
        cur[i] = cur[i] + directStep;
    }
}

void BlendVec3(int weight, int shift, Vec3 *dst, const Vec3 *target) {
    dst->x = dst->x + ((weight * (target->x - dst->x)) >> shift);
    dst->y = dst->y + ((weight * (target->y - dst->y)) >> shift);
    dst->z = dst->z + ((weight * (target->z - dst->z)) >> shift);
}

#pragma thumb on
