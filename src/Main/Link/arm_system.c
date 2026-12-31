#include <Main/clib.h>
#include <Main/System/system_init.h>
#include <Main/Link/arm_system.h>
#include <Main/Link/comm_link.h>
#include <Main/Link/wireless_helper.h>
#include <Main/Link/link_indicator.h>

CommWork gCommWork[1];
u32 gCommRecordReceived[16] __attribute__((aligned(32)));
u8 gCommConnectData[0xc0] __attribute__((aligned(32)));
u8 gCommSendData[0x100] __attribute__((aligned(32)));
u8 gCommRecords[0x1fc] __attribute__((aligned(32)));

#pragma thumb off

// The host side of the file link in comm_link.c. Like the rest of that link it does not run in this build: UpdateSystem
// calls UpdateCommParent only while gSystemState.mFlags has 0x400 set, which nothing sets.

void ReleaseComm(void) {
    Free(&gCommWork->mPacket);
    Free(&gSystemState.mCommFileWork.mChunkBits);
    memset(&gSystemState.mCommFileWork, 0, sizeof(gSystemState.mCommFileWork));
    gSystemState.mConnectAttemptCount = 0;
    gSystemState.mDataSharingResult = 0;
    gSystemState.mLinkMessageSize = 0;
    gSystemState.mUnk_292 = 0;
    memset(gCommSendData, 0, COMM_RECORD_SIZE);
    memset(gCommRecords, 0, sizeof(gCommRecords));
    memset(gCommRecordReceived, 0, sizeof(gCommRecordReceived));
    memset(gCommConnectData, 0, sizeof(gCommConnectData));
    gCommWork->mUnk_04 = 0;
}

// Waits up to `timeout` frames for the comm link state to read 0, running the frame update meanwhile; FALSE on timeout.
BOOL WaitForCommLinkStateZero(u32 timeout) {
    u32 start = gSystemState.mElapsedFrames;
    u32 last = gSystemState.mElapsedFrames;

    if (GetCommLinkState() != 0) {
        do {
            if (gSystemState.mElapsedFrames != last) {
                UpdateSystem(3);
                last = gSystemState.mElapsedFrames;
            }
            if (gSystemState.mElapsedFrames - start > timeout) {
                return FALSE;
            }
        } while (GetCommLinkState() != 0);
    }
    return TRUE;
}

// Shuts the file link down. Unless the comm link state is 0 or 5, it first runs StartCommShutDownStep and waits up
// to 0x3c frames for the state to clear. Then releases the link's buffers and shuts the link down. In this build the
// state stays 0, so the wait never runs; and the function is never reached, as its caller needs mCommActive, which is
// never set.
void ShutDownComm(void) {
    gSystemState.mCommActive = FALSE;
    gSystemState.mLinkWaitTimer = 0x10;
    if (GetCommLinkState() != 5 && GetCommLinkState() != 0) {
        StartCommShutDownStep();
        WaitForCommLinkStateZero(0x3c);
    }
    ReleaseComm();
    ShutDownLink();
}

void UpdateCommParent(void) {
    switch (WhGetSysState()) {
        case WH_SYSSTATE_IDLE:
            WhConnectAsParent(WH_CONNECT_MODE_PARENT_DATASHARING, gSystemState.mUnk_294 + 1, gCommWork->mChannel);
            break;
        case WH_SYSSTATE_CONNECTED:
        case WH_SYSSTATE_DATASHARING:
        case WH_SYSSTATE_KEYSHARING:
            ServeCommFiles();
            ExchangeCommRecords();
            break;
    }
}

#pragma thumb on
