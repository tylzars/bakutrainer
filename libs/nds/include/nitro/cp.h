#pragma once

#include "types.h"

// Registers of the divider and square root unit.
#define reg_CP_DIVCNT (*(vu16 *) 0x04000280)
#define reg_CP_DIV_NUMER_L (*(vu32 *) 0x04000290)
#define reg_CP_DIV_DENOM (*(vu64 *) 0x04000298)
#define reg_CP_DIV_RESULT_L (*(vu32 *) 0x040002a0)
#define reg_CP_DIVREM_RESULT_L (*(vu32 *) 0x040002a8)
#define reg_CP_SQRTCNT (*(vu16 *) 0x040002b0)
#define reg_CP_SQRT_RESULT (*(vu32 *) 0x040002b4)
#define reg_CP_SQRT_PARAM_L (*(vu32 *) 0x040002b8)
#define reg_CP_SQRT_PARAM (*(vu64 *) 0x040002b8)

#ifdef __cplusplus
extern "C" {
#endif

// Divider and square-root unit state.
typedef struct CPContext {
    /* 00 */ u64 div_numer;
    /* 08 */ u64 div_denom;
    /* 10 */ u64 sqrt;
    /* 18 */ u16 div_mode;
    /* 1a */ u16 sqrt_mode;
} CPContext;

void CP_SaveContext(CPContext *context);
void CPi_RestoreContext(const CPContext *context);

#ifdef __cplusplus
}
#endif
