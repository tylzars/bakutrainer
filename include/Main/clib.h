#pragma once

#include "types.h"
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// C library functions the game calls. Game code takes these declarations from here, not from <string.h>: the compiler
// treats memset and memcpy declared in a header named string.h as built-ins and expands small calls inline, while the
// game's code calls them.
void *memcpy(void *dst, const void *srcBytes, size_t count);
void *memset(void *dst, int value, size_t count);
char *strcpy(char *dst, const char *src);
int abs(int x);
int memcmp(const void *left, const void *right, size_t count);
void qsort(void *base, size_t count, size_t size, int (*compare)(const void *, const void *));

#ifdef __cplusplus
}
#endif
