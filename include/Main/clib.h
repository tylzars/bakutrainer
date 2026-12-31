#pragma once

#include "types.h"
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// C library functions the game calls. Game code takes these declarations from here, not from <string.h>, so
// that memset and memcpy stay real calls.
void *memcpy(void *dst, const void *srcBytes, size_t count);
void *memset(void *dst, int value, size_t count);
char *strcpy(char *dst, const char *src);
int abs(int x);
int memcmp(const void *left, const void *right, size_t count);
void qsort(void *base, size_t count, size_t size, int (*compare)(const void *, const void *));

#ifdef __cplusplus
}
#endif
