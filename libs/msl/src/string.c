#include <string.h>

size_t strlen(const char *string) {
    int length = -1;
    do {
        length++;
    } while (*string++);
    return length;
}

char *strcpy(char *dst, const char *src) {
    unsigned char c;
    unsigned sa = (unsigned) src & 3;
    unsigned dstAlign = (unsigned) dst & 3;
    unsigned k;
    const unsigned char *s = (const unsigned char *) src;
    unsigned char *d = (unsigned char *) dst;
    if (dstAlign == sa) {
        if (sa != 0) {
            c = *s;
            *d = c;
            if (c == 0) {
                return dst;
            }
            k = 3 - sa;
            if (k != 0) {
                do {
                    c = *++s;
                    *++d = c;
                    if (c == 0) {
                        return dst;
                    }
                } while (--k);
            }
            d++;
            s++;
        }
        {
            unsigned w = *(const unsigned *) s;
            if (!(((w + 0xfefefeff) & ~w) & 0x80808080)) {
                d -= 4;
                do {
                    unsigned t;
                    *(unsigned *) (d += 4) = w;
                    w = *(const unsigned *) (s += 4);
                    t = w + 0xfefefeff;
                    t = t & ~w;
                    if (t & 0x80808080) {
                        break;
                    }
                } while (1);
                d += 4;
            }
        }
    }
    c = *s;
    *d = c;
    if (c == 0) {
        return dst;
    }
    do {
        c = *++s;
        *++d = c;
    } while (c != 0);
    return dst;
}

char *strncpy(char *dst, const char *src, size_t count) {
    char *cursor = dst;
    if (count == 0) {
        return dst;
    }
    do {
        if ((*cursor++ = *src++) == 0) {
            if (--count == 0) {
                return dst;
            }
            do {
                *cursor++ = 0;
            } while (--count);
            return dst;
        }
    } while (--count);
    return dst;
}

char *strchr(const char *s, int c) {
    char ch = c;
    char current = *s++;
    if (current) {
        do {
            if (current == ch) {
                return (char *) (s - 1);
            }
            current = *s++;
        } while (current);
    }
    if (ch != 0) {
        return 0;
    }
    return (char *) (s - 1);
}
