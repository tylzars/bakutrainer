#pragma once

#include "types.h"

// Registers this module reads and writes.
#define reg_MI_DMA0SAD (*(vu32 *) 0x040000b0)
#define reg_MI_DMA0CNT (*(vu32 *) 0x040000b8)
#define reg_MI_MCCNT1 (*(vu32 *) 0x040001a4)

#ifdef __cplusplus
extern "C" {
#endif

// DMA (mi_dma.c)
void MI_DmaFill32(u32 dmaNo, void *dest, u32 data, u32 size);
void MI_DmaCopy32(u32 dmaNo, const void *src, void *dest, u32 size);
void MI_DmaCopy16(u32 dmaNo, const void *src, void *dest, u32 size);
void MI_DmaFill32Async(u32 dmaNo, void *dest, u32 data, u32 size, void (*callback)(void *), void *arg);
void MI_WaitDma(u32 dmaNo);
void MI_StopDma(u32 dmaNo);
void MI_StopAllDma(void);
void MIi_CheckAnotherAutoDMA(u32 dmaNo, u32 dmaType);
void MIi_CheckDma0SourceAddress(u32 dmaNo, u32 src, u32 size, u32 dir);

// DMA register set-up and the geometry FIFO sender (mi_dma_itcm.c, in ITCM)
void MIi_DmaSetParams(u32 dmaNo, u32 src, u32 dest, u32 ctrl);
void MIi_DmaSetParams_wait(u32 dmaNo, u32 src, u32 dest, u32 ctrl);
void MIi_DmaSetParams_noInt(u32 dmaNo, u32 src, u32 dest, u32 ctrl);
void MIi_DmaSetParams_wait_noInt(u32 dmaNo, u32 src, u32 dest, u32 ctrl);
void MI_SendGXCommand(int dmaNo, const void *src, u32 commandLength);

// CPU copies and fills (mi_memory.c)
void MIi_CpuClear16(u16 data, void *dest, u32 size);
void MIi_CpuCopy16(const void *src, void *dest, u32 size);
void MIi_CpuClear32(u32 data, void *dest, u32 size);
void MIi_CpuCopy32(const void *src, void *dest, u32 size);
void MIi_CpuClearFast(u32 data, void *dest, u32 size);

static inline void MI_CpuClearFast(void *dest, u32 size) {
    MIi_CpuClearFast(0, dest, size);
}
void MIi_CpuCopyFast(const void *src, void *dest, u32 size);
void MI_Copy32B(const void *src, void *dest);
void MI_Copy36B(const void *src, void *dest);
void MI_Copy48B(const void *src, void *dest);
void MI_CpuFill8(void *dest, u8 data, u32 size);
void MI_CpuCopy8(const void *src, void *dest, u32 size);

static inline void MI_CpuClear32(void *dest, u32 size) {
    MIi_CpuClear32(0, dest, size);
}

// Swap (mi_swap.c)
u32 MI_SwapWord(u32 setData, vu32 *destp);

// Card-slot DMA (mi_dma_card.c)
void MIi_CardDmaCopy32(u32 dmaNo, const void *src, void *dest, u32 size);

// Start-up of the MI state (mi_init.c)
void MI_Init(void);

// Work RAM (mi_wram.c)
void MI_SetWramBank(u8 bank);

#ifdef __cplusplus
}
#endif
