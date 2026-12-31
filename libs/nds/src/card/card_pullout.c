#include <nitro/card.h>
#include <nitro/mi.h>
#include <nitro/os.h>
#include <nitro/pxi.h>
#include <nitro/svc.h>
#include <nitro/pm.h>

CardPullout gCardPullout;

// No code in the ROM uses it; the link keeps it (force_active.txt).
u8 data_020cd0e8[0x18];

// Installs CARDi_PulledOutCallback on tag 14 and clears the user callback.
void CARD_InitPulledOutCallback(void) {
    PXI_Init();
    PXI_SetFifoRecvCallback(CARD_PULLOUT_PXI_TAG, CARDi_PulledOutCallback);
    gCardPullout.callback = NULL;
}

// Tag 14 callback: on the pulled-out command sets gRemovalSeen, calls the user callback and ends the program when there
// is none or it returns non-zero. Any other command ends in OS_Terminate.
void CARDi_PulledOutCallback(int tag, u32 data, BOOL err) {
    if ((data & 0x3f) == CARD_PULLOUT_MESSAGE) {
        BOOL terminate;
        if (gCardPullout.pulledOut != 0) {
            return;
        }
        gCardPullout.pulledOut = 1;
        terminate = 1;
        if (gCardPullout.callback != NULL) {
            terminate = gCardPullout.callback();
        }
        if (terminate == 0) {
            return;
        }
        CARD_TerminateForPulledOut();
    } else {
        OS_Terminate();
    }
}

// Returns 1 once a card removal was reported.
BOOL CARD_IsPulledOut(void) {
    return gCardPullout.pulledOut;
}

void CARD_TerminateForPulledOut(void) {
    int doit = 1;
    MI_StopDma(0);
    MI_StopDma(1);
    MI_StopDma(2);
    MI_StopDma(3);
    if (((s32) (*(vu16 *) 0x27fffa8 & 0x8000)) >> 15) {
        int r = PM_ForceToPowerOff();
        if (r == 4) {
            do {
                OS_SpinWait(0xa3a47);
                r = PM_ForceToPowerOff();
            } while (r == 4);
        }
        if (r == 0) {
            doit = 0;
        }
    }
    if (doit) {
        CARDi_SendtoPxi(1, 1);
    }
    OS_Terminate();
}

void CARDi_CheckPulledOutCore(u32 id) {
    vu32 cur;
    u32 e;
    u32 *p;
    if (*(vu16 *) 0x27ffc10 == 0) {
        p = (u32 *) 0x27ff800;
    } else {
        p = (u32 *) 0x27ffc00;
    }
    cur = *p;
    if (id == cur) {
        return;
    }
    e = OS_DisableInterrupts();
    CARDi_PulledOutCallback(CARD_PULLOUT_PXI_TAG, CARD_PULLOUT_MESSAGE, 0);
    OS_RestoreInterrupts(e);
}

// Sends the word on tag 14, waiting and trying again until it is accepted.
void CARDi_SendtoPxi(u32 data, u32 wait) {
    if (PXI_SendWordByFifo(CARD_PULLOUT_PXI_TAG, data, 0) == 0) {
        return;
    }
    do {
        WaitByLoop(wait);
    } while (PXI_SendWordByFifo(CARD_PULLOUT_PXI_TAG, data, 0) != 0);
}
