#include <string.h>

/* fills n bytes with the low byte of val, a word at a time when n is large */
extern void FillBytes(void *dst, int val, size_t n);

void *memcpy(void *dst, const void *s, size_t count) {
    char *dstBytes = dst;
    const char *srcBytes = s;
    if (count) {
        do {
            *dstBytes++ = *srcBytes++;
        } while (--count);
    }
    return dst;
}

void *memset(void *dst, int value, size_t count) {
    FillBytes(dst, value, count);
    return dst;
}

void *memchr(const void *buffer, int value, size_t count) {
    const unsigned char *s = buffer;
    unsigned char ch = value;
    if (count) {
        do {
            if (*s++ == ch) {
                return (void *) (s - 1);
            }
        } while (--count);
    }
    return 0;
}

int memcmp(const void *left, const void *right, size_t count) {
    const unsigned char *p = left, *q = right;
    if (count) {
        do {
            if (*p++ != *q++) {
                return (p[-1] < q[-1]) ? -1 : 1;
            }
        } while (--count);
    }
    return 0;
}

void FillBytes(void *dst, int val, size_t n) {
    unsigned char *p = dst;
    unsigned v = (unsigned char) val;
    if (n >= 32) {
        unsigned a = -(unsigned) p & 3;
        if (a) {
            n -= a;
            do {
                *p++ = (unsigned char) v;
            } while (--a);
        }
        if (v) {
            v = (v << 24) | (v << 16) | (v << 8) | v;
        }
        {
            unsigned blocks = n >> 5;
            unsigned *wp = (unsigned *) p;
            if (blocks) {
                do {
                    wp[0] = v;
                    wp[1] = v;
                    wp[2] = v;
                    wp[3] = v;
                    wp[4] = v;
                    wp[5] = v;
                    wp[6] = v;
                    wp[7] = v;
                    wp += 8;
                } while (--blocks);
            }
            blocks = (n & 0x1f) >> 2;
            if (blocks) {
                do {
                    *wp++ = v;
                } while (--blocks);
            }
            p = (unsigned char *) wp;
        }
        n &= 3;
    }
    if (n == 0) {
        return;
    }
    do {
        *p++ = (unsigned char) v;
    } while (--n);
}
