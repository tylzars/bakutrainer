#pragma once

#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

// An asm statement, because clz has no C expression. clz exists only in ARM code, so the function is ARM code
// whatever mode the including file compiles in; ARM functions of Thumb files (#pragma thumb off) can use it too.
#pragma push
#pragma thumb off
static inline u32 CountLeadingZeros(u32 x) {
    u32 result;
    asm { clz result, x }
    return result;
}
#pragma pop

u32 MATH_CountPopulation(u32 x);
void MATHi_CRC16InitTableRev(u16 *table, u16 poly);
void MATHi_CRC16UpdateRev(const u16 *table, u16 *context, const void *input, u32 length);
u16 MATH_CalcCRC16(const u16 *table, const void *data, u32 dataLength);
void MATH_MakeFFTSinTable(fx16 *sinTable, u32 nShift);
void MATHi_FFT(fx32 *data, u32 nShift, const fx16 *sinTable);
void MATH_FFT(fx32 *data, u32 nShift, const fx16 *sinTable);

#ifdef __cplusplus
}
#endif
