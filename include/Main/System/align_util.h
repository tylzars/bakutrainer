#pragma once

#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

u32 AlignUp32(u32 value);
void *AlignPtrUp4(void *pointer);
void *AlignPtrUp2(void *pointer);

#ifdef __cplusplus
}
#endif
