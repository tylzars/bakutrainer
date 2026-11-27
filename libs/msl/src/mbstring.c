#include <stdlib.h>
#include <string.h>
#include <runtime.h>

int mbtowc(wchar_t *dst, const char *src, size_t n) {
    if (src == 0) {
        return 0;
    }
    if (n == 0) {
        return -1;
    }
    if (dst) {
        *dst = *(unsigned char *) src;
    }
    if (*src == 0) {
        return 0;
    }
    return 1;
}

int wctomb(char *dst, wchar_t wc) {
    if (dst == 0) {
        return 0;
    }
    *dst = wc;
    return 1;
}

/* wide char to multibyte through the active locale's converter */
int WcToMbLocale(char *s, wchar_t wc) {
    return data_02064520.conv->wctomb(s, wc);
}

size_t wcstombs(char *dst, const wchar_t *src, size_t count) {
    char tmp[4];
    size_t len = 0;
    size_t cl;
    if (dst == 0 || src == 0) {
        return 0;
    }
    while (1) {
        if (*src == 0) {
            dst[len] = 0;
            break;
        }
        cl = WcToMbLocale(tmp, *src++);
        if (len + cl > count) {
            break;
        }
        strncpy(dst + len, tmp, cl);
        len += cl;
        if (len > count) {
            break;
        }
    }
    return len;
}
