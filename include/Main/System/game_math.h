// Side header of system_init.c: its math helpers (interpolation, square roots, division, number formatting).
#pragma once

#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

int InterpolateQuadratic(int startValue, int endValue, int controlValue, int weight);
u32 LengthSquared2d(int vectorX, int vectorY);
u32 Length2d(int vectorX, int vectorY);
s64 LengthSquared2d64(int vectorX, int vectorY);
void EaseLevel(u16 *value, int speed);
void AddLevel(u16 *level, int add);
int MapRangeFromZero(int value, int fromMax, int toMin, int toMax);
int MapRange(int value, int fromMin, int fromMax, int toMin, int toMax);
char *FormatDecimal(int value, char *buf);
char *FormatDecimalGrouped(int value, char *buf, char separator);
int DivideRounded(int numerator, int denominator);
u32 SqrtU32(u32 value);
u32 SqrtU64(u64 value);
u32 DivideWithRemainder(u32 numerator, u32 denominator, u32 *remainder);
s32 Divide(s32 numerator, s32 denominator);

#ifdef __cplusplus
}
#endif
