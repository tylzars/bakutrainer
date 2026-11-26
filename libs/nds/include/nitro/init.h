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

// Parameter block read by the start-up code: autoload list start and end, first autoload source,
// BSS start and end, end of the compressed part, a version word, markers and library strings.
extern char BuildInfo[];

// Library identification strings after it (Mobiclip, card backup).
extern const char data_02000bc4[];
extern const char data_02000bec[];

// The game's entry point, called at the end of start-up.
void main(void);

#ifdef __cplusplus
}
#endif
