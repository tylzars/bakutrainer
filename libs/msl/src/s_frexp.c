/*
 * ====================================================
 * Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.
 *
 * Developed at SunPro, a Sun Microsystems, Inc. business.
 * Permission to use, copy, modify, and distribute this
 * software is freely granted, provided that this notice
 * is preserved.
 * ====================================================
 */

#include <math.h>

#define __HI(x) *(1 + (int *) &x)
#define __LO(x) *(int *) &x

static const double two54 = 1.80143985094819840000e+16;

// Splits value into a fraction and the exponent count stored to *exponentOut.
double frexp(double value, int *exponentOut) {
    int hx, ix, lx;
    hx = __HI(value);
    ix = 0x7fffffff & hx;
    lx = __LO(value);
    *exponentOut = 0;
    if (ix >= 0x7ff00000 || ((ix | lx) == 0)) {
        return value;
    }
    if (ix < 0x00100000) {
        value *= two54;
        hx = __HI(value);
        ix = hx & 0x7fffffff;
        *exponentOut = -54;
    }
    *exponentOut += (ix >> 20) - 1022;
    hx = (hx & 0x800fffff) | 0x3fe00000;
    __HI(value) = hx;
    return value;
}
