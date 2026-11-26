#pragma once

#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

void InitGxPool(int texFile, int plttFile, int texVramSizeKb, int plttVramSizeKb);
void CopyFileChunkToFixedAddress(int fileId);
void ResetTexCache(void);
void ResetPlttCache(void);
void ReleaseGxPool(void);

#ifdef __cplusplus
}
#endif
