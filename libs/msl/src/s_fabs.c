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

// Clears the sign bit of value.
double fabs(double value) {
    __HI(value) &= 0x7fffffff;
    return value;
}
