#pragma once

#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

// Bytes of one comm record: a received record, and the send buffer's cleared part.
#define COMM_RECORD_SIZE 254

// State block of the comm link; mStatus is written by SetCommLinkState and returned by GetCommLinkState.
typedef struct CommLinkState {
    u8 mUnk_00[0xc];
    u16 mStatus;
    u8 mUnk_0e[0x38 - 0xe];
} CommLinkState;

extern CommLinkState gCommLinkState;

void ExchangeCommRecords(void);
void CountUnchangedSlotMask(void);
void ClearCommSendData(void);
void ShowCommError(int showMessage);
void HaltOnCommError(void);
void UpdateCommChild(void);
void ConnectCommAsChild(void);
void UpdateCommChildErrorNop(void);
void WriteU32AsHalfwords(u32 value, void *dst);
u32 ReadU32FromHalfwords(void *src);
void WriteU32Bytes(u32 value, u8 *dst);
void ServeCommFiles(void);
BOOL IsCommReading(void);
void StartCommShutDownStep(void);
void SetCommLinkState(u16 value);
int GetCommLinkState(void);

#ifdef __cplusplus
}
#endif
