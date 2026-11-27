#pragma once

#define FP_NAN 1
#define FP_INFINITE 2
#define FP_ZERO 3
#define FP_NORMAL 4
#define FP_SUBNORMAL 5

#ifdef __cplusplus
extern "C" {
#endif

double copysign(double magnitude, double sign);
double fabs(double value);
double frexp(double value, int *exponentOut);
double scalbn(double x, int n);

#ifdef __cplusplus
}
#endif
