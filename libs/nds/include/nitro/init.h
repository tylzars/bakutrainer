#pragma once

#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

// Start-up code.
void Entry(void);
void INITi_CpuClear32(u32 data, void *destp, u32 size);
void MIi_UncompressBackward(void *bottom);
void AutoloadCallback(void);
void NitroStartUp(void);
void OSi_ReferSymbol(const void *symbol);

// Parameter block read by the start-up code, followed by the library identification strings that the libraries
// carrying them pass to OSi_ReferSymbol (an empty function: the call only keeps the string linked).
typedef struct {
    /* 00 */ void *mAutoloadListStart;
    /* 04 */ void *mAutoloadListEnd;
    /* 08 */ void *mAutoloadSource;
    /* 0c */ void *mBssStart;
    /* 10 */ void *mBssEnd;
    /* 14 */ void *mCompressedEnd; // 0: nothing to expand (MIi_UncompressBackward returns on NULL)
    /* 18 */ u32 mVersion;
    // Read by nothing; the second word is the first with its bytes reversed.
    /* 1c */ u32 mUnk_1c;
    /* 20 */ u32 mUnk_20;
    /* 24 */ char mMobiclipTag[40];
    /* 4c */ char mBackupTag[24];
} BuildInfoBlock; /* 64 */

extern BuildInfoBlock BuildInfo;

// The game's entry point, called at the end of start-up.
void main(void);

#ifdef __cplusplus
}
#endif
