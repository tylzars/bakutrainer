#pragma once

#include "types.h"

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
