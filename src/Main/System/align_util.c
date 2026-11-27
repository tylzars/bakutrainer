#include <Main/System/align_util.h>

#pragma thumb off

u32 AlignUp32(u32 value) {
    return value + (31 - ((value - 1) & 31));
}

void *AlignPtrUp4(void *pointer) {
    return (void *) ((u32) pointer + (3 - (((u32) pointer - 1) & 3)));
}

void *AlignPtrUp2(void *pointer) {
    return (void *) ((u32) pointer + (1 - (((u32) pointer - 1) & 1)));
}

#pragma thumb on
