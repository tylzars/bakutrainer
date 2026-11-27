#include <nitro/fx.h>
#include <nitro/cp.h>

#define REG_DIVCNT (reg_CP_DIVCNT)
#define REG_DIV_NUMER (*(vs64 *) 0x04000290)
#define REG_DIV_DENOM (*(vs64 *) 0x04000298)
#define REG_DIV_RESULT (*(s64 *) 0x040002a0)

#define REG_CP_DIVCNT_BUSY_MASK 0x8000
#define DIVCNT_MODE_64_32 1

// Divides numer by denom and returns the 20.12 quotient.
fx32 FX_Div(fx32 numer, fx32 denom) {
    FX_DivAsync(numer, denom);
    return FX_GetDivResult();
}

// Waits for the divider and returns the raw 64-bit quotient.
fx64 FX_GetDivResultFx64c(void) {
    while (REG_DIVCNT & REG_CP_DIVCNT_BUSY_MASK) {
    }
    return REG_DIV_RESULT;
}

// Waits for the divider and returns the quotient rounded to 20.12.
fx32 FX_GetDivResult(void) {
    s64 r;
    while (REG_DIVCNT & REG_CP_DIVCNT_BUSY_MASK) {
    }
    r = REG_DIV_RESULT;
    return (fx32) ((r + 0x80000) >> 20);
}

// Starts 1.0 / denom on the divider without waiting.
void FX_InvAsync(fx32 denom) {
    REG_DIVCNT = DIVCNT_MODE_64_32;
    REG_DIV_NUMER = 0x1000LL << 32;
    REG_DIV_DENOM = (u32) denom;
}

// Starts numer / denom on the divider without waiting.
void FX_DivAsync(fx32 numer, fx32 denom) {
    REG_DIVCNT = DIVCNT_MODE_64_32;
    REG_DIV_NUMER = (s64) numer << 32;
    REG_DIV_DENOM = (u32) denom;
}
