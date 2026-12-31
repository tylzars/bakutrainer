#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// Decimal digits of a double: sign, exponent, digit count and up to 32 digits (values 0-9 while computing, ASCII
// once formatted; text[0] is 'I' or 'N' for infinity and NaN).
typedef struct {
    /* 00 */ char sign;
    /* 01 */ char mUnk_01;
    /* 02 */ short exp;
    /* 04 */ unsigned char len;
    /* 05 */ unsigned char text[32];
    /* 25 */ unsigned char mUnk_25;
} DecDigits; /* 26 */

// How many digits the conversion keeps.
typedef struct {
    /* 00 */ unsigned char mode;
    /* 02 */ short ndigits;
} DecForm;

// Multibyte conversion functions of the active locale.
typedef struct {
    /* 00 */ int (*mbtowc)(unsigned short *, const char *, size_t);
    /* 04 */ int (*wctomb)(char *, unsigned short);
} CharConv;

typedef struct {
    /* 00 */ void *mTime;
    /* 04 */ void *mSort;
    /* 08 */ CharConv *conv;
} Locale;

extern Locale sLocale;
// Character-class bits for the 128 ASCII codes (8: digit, 0x200: upper case).
extern const unsigned short gCharTypeMap[];
// Collation order of the characters 0x20-0x7f.
extern unsigned short sCharSortWeights[];

// Double to decimal digits.
int GetRoundDirection(const DecDigits *d, int n);
void RoundUpDigits(DecDigits *d, int n);
void RoundDigits(DecDigits *d, int n);
void SetDigitsFromU64(DecDigits *d, unsigned long long v);
void MultiplyDigits(DecDigits *res, const DecDigits *a, const DecDigits *b);
void SetDigitsFromString(DecDigits *d, const char *s, short exp);
void SetDigitsPow2(DecDigits *d, int n);
void DoubleToDigits(DecDigits *out, double value);
void DoubleToAsciiDigits(const DecForm *form, double x, DecDigits *d);
int PopCount64(unsigned long long x);

// Sign bit and class (FP_* in math.h) of a double.
int DoubleSignBit(double x);
int DoubleFpClassify(double x);

// Frees a block unless the pointer is null (operator delete calls it).
void FreeIfNotNull(void *ptr);

// Start-up hooks of the C runtime: an empty one and the walk over the static-initializer table.
void _fp_init(void);
void CallStaticConstructors(void);

// Fills n bytes at dst with val (mem.c; memset hands the long fills to it).
void FillBytes(void *dst, int val, size_t n);
#ifdef __cplusplus
}
#endif
