#pragma once

#include "types.h"

// Registers this module reads and writes.
#define reg_PXI_SUBPINTF (*(vu16 *) 0x04000180)
#define reg_PXI_SUBP_FIFO_CNT (*(vu16 *) 0x04000184)
#define reg_PXI_SEND_FIFO (*(vu32 *) 0x04000188)
#define reg_PXI_RECV_FIFO (*(vu32 *) 0x04100000)

#ifdef __cplusplus
extern "C" {
#endif

// Receive callback for one FIFO tag: the tag, the 26-bit data word and the error bit.
typedef void (*PXIFifoCallback)(int tag, u32 data, BOOL err);

void PXI_Init(void);
void PxiFifoSetup(void);
void PXI_SetFifoRecvCallback(int fifotag, PXIFifoCallback callback);
BOOL PXI_IsCallbackReady(int fifotag, int proc);
int PXI_SendWordByFifo(int fifotag, u32 data, BOOL err);
void PXIi_HandlerRecvFifoNotEmpty(void);

#ifdef __cplusplus
}
#endif
