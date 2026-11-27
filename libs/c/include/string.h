#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

void *memcpy(void *dst, const void *srcBytes, size_t count);
void *memset(void *dst, int value, size_t count);
void *memchr(const void *buffer, int value, size_t count);
int memcmp(const void *left, const void *right, size_t count);
size_t strlen(const char *string);
char *strcpy(char *dst, const char *src);
char *strncpy(char *dst, const char *src, size_t count);
char *strchr(const char *s, int c);

#ifdef __cplusplus
}
#endif
