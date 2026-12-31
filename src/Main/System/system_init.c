#include <nitro/os.h>
#include <nitro/fs.h>
#include <nitro/card.h>
#include <nitro/gx.h>
#include <nitro/mi.h>
#include <nitro/mic.h>
#include <nitro/pm.h>
#include <nitro/rtc.h>
#include <nitro/snd.h>
#include <nitro/tp.h>
#include <Main/Input/touch_buttons.h>
#include <Main/Input/mic_input.h>
#include <Main/System/random_angle.h>
#include <Main/System/game_math.h>
#include <nitro/fx.h>
#include <nitro/wm.h>
#include <Main/Link/arm_system.h>
#include <Main/clib.h>
#include <nitro/math.h>
#include <Main/Save/save_blocks.h>
#include <Main/Save/backup_access.h>
#include <Main/System/bg_image.h>
#include <Main/System/screen_fade.h>
#include <Main/System/file_stream.h>
#include <Main/System/system_init.h>
#include <Main/Map/map_entries.h>
#include <Main/Graphics/model.h>
#include <Main/Graphics/text_draw.h>
#include <Main/System/engine_asm.h>
#include <Main/Graphics/texture_blocks.h>
#include <Main/Sound/wave_player.h>
#include <Main/Video/stream_audio.h>
#include <Main/System/file_loader.h>
#include <Main/System/align_util.h>
#include <Main/Sound/tracker_player.h>
#include <Main/Link/comm_link.h>
#include <Main/Link/wireless_helper.h>
#include <Main/Link/link_indicator.h>
#include <registers.h>

#define EZ10_MAGIC 0x30315a45
#define HW_DISPCNT 0x04000000
#define HW_VCOUNT 0x04000006
#define HW_BG3PA 0x04000030
#define HW_BG3PD 0x04000036
#define HW_BG3X 0x04000038
#define HW_BG3Y 0x0400003c
#define HW_WIN0H 0x04000040
#define HW_WIN1H 0x04000042
#define HW_WIN0V 0x04000044
#define HW_WIN1V 0x04000046
#define HW_KEYINPUT 0x04000130
#define HW_SWAP_BUFFERS 0x04000540
#define HW_SUB 0x1000
#define HW_SUB_OAM 0x07000400
#define HW_MAIN_RAM_END 0x027e0000
// Buttons the second processor shares: bit 15 is set while the console is closed.
#define HW_SHARED_BUTTONS 0x027fffa8
#define LID_CLOSED 0x8000
#define DISPCNT_FORCED_BLANK 0x80
#define DISPCNT_WINDOWS 0x6000
#define POWCNT1_SWAP_LCDS 0x8000
#define MATH_BUSY 0x8000

// Upper end of the range EaseLevel and AddLevel move a value in.
#define LEVEL_FULL 0x4000

// Half and full turn of an angle.
#define ANGLE_HALF 0x8000
#define ANGLE_FULL 0x10000

// Size of the whole store for SAVE_STORE_SMALL and SAVE_STORE_LARGE; GetSaveBlockSize divides it by the set's block
// count.
#define SMALL_BLOCK_SIZE 0x200
#define LARGE_BLOCK_SIZE 0x2000
#define CRC_POLY 0xa001

// Results of ReadSaveBlock.
#define BLOCK_CRC_OK 1
#define BLOCK_ID_OK 2
#define BLOCK_INTACT 3

// Marks of a field in the ordering list built by SortIndicesByKey.
#define ORDER_END (-1)
#define ORDER_USED (-2)

#define SYSTEM_BACKUP_READY 0x4000

#define TOUCH_BUTTON_COUNT 0x80
// Flag bits of a button id: a polygon hit area, and "insert before the existing buttons".
#define TOUCH_SHAPE 0x8000
#define TOUCH_ADD_FRONT 0x10000
#define TOUCH_NONE 0xffff
#define TOUCH_REPEAT 0x10000000
#define TOUCH_QUICK 0x08000000
#define TOUCH_QUICK_FRAMES 0xe
#define SYSTEM_TOUCH_LOCK 0x80000000
#define SYSTEM_TOUCH_QUIET 0x04000000

#define SAMPLE_SHIFT 12
#define POWER_SHIFT 22
#define MAX_SHIFT 9

void InitSystem(u32 transferLimit) {
    InitSystemEx(transferLimit, 0, 0);
}

void InitSystemEx(u32 transferLimit, int unused, int nopArgument) {
    u32 size;
    TPCalibrateParam tp;
    int heapEnd;
    u16 mode;
    void *buf;

    (void) REG_IME;
    REG_IME = 1;
    gSystemState.mTraceFlags = 0;
    gSystemState.mUnk_470 = 0;
    gMapState.mCamera.mMapFile = 0;
    gSystemState.mTransferLimit = transferLimit;
    gSystemState.mTextReplacementChar = 0x20;
    gSystemState.mTextLineBreakChar = 10;
    gSystemState.mTextFontEscapeChar[0] = 9;
    gSystemState.mTextFontEscapeChar[1] = 12;
    gSystemState.mTextDrawOrder = 0x80;
    gSystemState.mRotatedTextZAndAlpha[0] = 0;
    gSystemState.mRotatedTextZAndAlpha[1] = 0x1f;
    gSystemState.mFrameIrqCallback = NULL;
    OS_Init();
    OS_InitTick();
    RTC_Init();
    OS_InitAlarm();
    gArenaLo = OS_GetArenaLo(0);
    OS_SetArenaLo(0, OS_InitAlloc(0, gArenaLo, OS_GetArenaHi(0), 2));
    if (InitSystemExReturnZero() == 1) {
        heapEnd = 0x100000;
    } else {
        heapEnd = 0x96000;
    }
    gSystemState.mHeapBoundary = (u8 *) OS_GetArenaHi(0) - heapEnd;
    gSystemState.mLowHeap = OS_CreateHeap(0, OS_GetArenaLo(0), gSystemState.mHeapBoundary);
    gSystemState.mHighHeap = OS_CreateHeap(0, gSystemState.mHeapBoundary + 1, OS_GetArenaHi(0));
    OS_SetCurrentHeap(0, gSystemState.mLowHeap);
    if ((gSystemState.mFlags & SYSTEM_FLAG_NO_BANK) == 0) {
        FS_Init(-1);
        FS_InitFile(&gBankFile);
        FS_OpenFile(&gBankFile, "bank.bin");
        SeekBank(4);
        ReadBank(&size, 4);
        SeekBank(0);
        gSystemState.mFileTableSize = size;
        buf = Alloc(size);
        gSystemState.mFileTable = buf;
        ReadBank(buf, size);
    }
    InitFileCache();
    gSystemState.mTransfers = Alloc(sizeof(Transfer) * gSystemState.mTransferLimit);
    gSystemState.mTransferCount = 0;
    gSystemState.mTransferSize = 0;
    gSystemState.mTransferSizeLimitKb = 200;
    gSystemState.mPlttTransferFunc = NULL;
    MIi_CpuClearFast(0xc0, (void *) 0x07000000, 0x400);
    MIi_CpuClearFast(0, (void *) 0x05000000, 0x400);
    MIi_CpuClearFast(0xc0, (void *) 0x07000400, 0x400);
    MIi_CpuClearFast(0, (void *) 0x05000400, 0x400);
    gTextureBlocks.mLayers[0].mUnitShift = 0;
    gTextureBlocks.mLayers[1].mUnitShift = 0;
    gSystemState.mElapsedFrames = 0;
    gSystemState.mFadeState[0] = gSystemState.mFadeState[1] = FADE_STATE_CLEAR;
    reg_GXS_DB_MASTER_BRIGHT = reg_GX_MASTER_BRIGHT = 0;
    ResetKeys();
    (void) REG_IME;
    REG_IME = 0;
    OS_InitIrqTable();
    OS_SetIrqFunction(1, HandleFrameIrq);
    OS_EnableIrqMask(1);
    OS_EnableIrqMask(0x40000);
    (void) REG_IME;
    REG_IME = 1;
    GX_VBlankIntr(1);
    ResetVramBanks();
    TP_Init();
    if (TP_GetUserInfo(&tp) == TRUE) {
        TP_SetCalibrateParam(&tp);
    }
    gSystemState.mTouchEnabled = gSystemState.mTouchDown = gSystemState.mTouchReleased = gSystemState.mTouchPressed = 0;
    gSystemState.mTouchReleaseTimer = 0;
    gSystemState.mUseTouchReleaseTimer = TRUE;
    gSystemState.mWaitForNoTouch = TRUE;
    gSystemState.mFlags |= TOUCH_SAMPLING;
    ResetTouchButtons(0, 0);
    if (nopArgument != 0) {
        InitSystemExNop(nopArgument);
    }
    if (InitSystemExReturnZero() == 1) {
        mode = 0x1080;
    } else {
        mode = 0xb00;
    }
    gSystemState.mTransferBytesPerLine = mode;
    gSystemState.mPackedTexFile = -1;
    gSystemState.mUnk_340[2] = 0x1800;
    gSystemState.mUnk_340[0] = 0x100;
    gSystemState.mUnk_340[1] = 0x19;
    gSystemState.mUnk_340[3] = 0x1800;
    PM_Init();
    PM_SetLCDPower(1);
    gPmCallbackInfo.func = StartPostSleepVolumeRamp;
    gPmCallbackInfo.arg = 0;
    PM_AppendPostSleepCallback(&gPmCallbackInfo);
    SND_Init();
    reg_GX_POWCNT &= ~0xc;
    gSystemState.mCommErrorFunc = ShowCommError;
    gSystemState.mUnk_280 = 0;
    gSystemState.mIndicatorPlaceAndLinkState[0] = 0;
    gSystemState.mIndicatorFunc = NULL;
    gSystemState.mChildDisconnectedFunc = NULL;
    gSystemState.mUnk_234 = 0;
    gSystemState.mUnk_238 = 0;
    gSystemState.mUnk_23c = 0;
    gSystemState.mUnk_244 = 0;
    gSystemState.mUnk_248 = 0;
    gSystemState.mLinkWaitTimer = 0;
    gSystemState.mOamSpinFlags = 0;
    gSystemState.mClearedSaveBlocks[0] = 0;
    gSystemState.mOamSpinValue = 0xffff;
    gSystemState.mVolumeRampLimit = 0x7f;
}

// One frame of the system step, including the wait for the next frame; in the link error state (-2) it never returns.
void UpdateSystemAndWait(void) {
    UpdateSystem(0);
    HaltOnCommError();
}

void UpdateSystem(int flags) {
    u32 frame = gSystemState.mElapsedFrames;
    TPData tp2;
    TPData tp;
    u16 wmStatus[0x3e8];
    int engine;
    int i;
    int single;
    if (gSystemState.mTraceFlags & 0x400000) {
        if (IsCommReading() == 0) {
            ScanCacheNodesForEmpty();
        }
    }
    gSystemState.mFrameStartLine = *(vu16 *) HW_VCOUNT;
    gSystemState.mExtraSteps = gSystemState.mNextExtraSteps;
    gSystemState.mNextExtraSteps = -1;
    gSystemState.mExtraStepsInWindow += gSystemState.mExtraSteps;
    if (gSystemState.mElapsedFrames >= gSystemState.mStepWindowStartFrame + 0x3c) {
        gSystemState.mStepsInLastWindow = 0x3c - gSystemState.mExtraStepsInWindow;
        gSystemState.mExtraStepsInWindow = 0;
        gSystemState.mStepWindowStartFrame = gSystemState.mElapsedFrames;
    }
    if (gSystemState.mFlags & 0x20000000) {
        u16 line;
        *(vu32 *) HW_DISPCNT |= DISPCNT_FORCED_BLANK;
        line = gSystemState.mFrameStartLine;
        while (*(vu16 *) HW_VCOUNT == line) {
        }
        *(vu32 *) HW_DISPCNT &= ~DISPCNT_FORCED_BLANK;
    }
    gMapState.mCamera.mMapData = 0;
    MixRandomSeed();
    single = flags & 1;
    if (single == 0 && (gSystemState.mFlags & 0x20000)) {
        if (gSystemState.mFadeState[0] != FADE_STATE_TO_FADED && gSystemState.mFadeState[1] != FADE_STATE_TO_FADED) {
            StartFadeClear(3);
        }
    }
    if ((gSystemState.mFlags & 0x10000080) == 0x10000080) {
        if (IsCommReading() == 0) {
            ClearTrackCount();
            if (gMapState.mCamera.mView.mViewKind == VIEW_KIND_CAMERA && !(gSystemState.mFlags & 0x10000)) {
                *(vu32 *) HW_SWAP_BUFFERS = 3;
            } else {
                *(vu32 *) HW_SWAP_BUFFERS = 1;
            }
        }
    }
    if (single == 0 && (gSystemState.mFlags & SYSTEM_WAVE_PLAYER_READY)) {
        UpdateWaves();
    }
    UpdateSystemBeforeTransfersNop();
    ProcessTransfers(1);
    ProcessTransfers(2);
    ClearTransferQueue();
    if (((*(vu16 *) HW_SHARED_BUTTONS & LID_CLOSED) >> 15) == 1) {
        if (AreScreensOff() == 1) {
            ClearTouchButtons();
            flags |= 2;
        }
    }
    if ((flags & 1) == 0) {
        while (gSystemState.mElapsedFrames == frame) {
            OS_Halt();
        }
    }
    for (engine = 0; engine < 2; engine++) {
        if (gTextureBlocks.mLayers[engine].mLongSearch != 0) {
            gTextureBlocks.mLayers[engine].mLongSearch = FALSE;
            ResetTextureLayer(engine == 0 ? 1 : 2);
        }
    }
    if (gSystemState.mWaitForNoTouch == TRUE) {
        TP_RequestSamplingAsync();
        TP_WaitCalibratedResult(&tp2);
        if (tp2.touch == 0) {
            gSystemState.mWaitForNoTouch = FALSE;
        }
        ClearTouchButtons();
    } else if ((flags & 3) == 0 && (gSystemState.mFlags & TOUCH_SAMPLING)) {
        TP_RequestSamplingAsync();
        TP_WaitCalibratedResult(&tp);
        if (tp.touch == 0 || tp.validity == 0) {
            if (gSystemState.mTouchReleaseTimer == 0 || !gSystemState.mUseTouchReleaseTimer) {
                gSystemState.mTouchSample = tp.touch;
            } else {
                gSystemState.mTouchReleaseTimer--;
                gSystemState.mTouchSample = 0;
            }
            gSystemState.mTouchEnabled |= gSystemState.mTouchSample ^ 1;
            gSystemState.mTouchSample = gSystemState.mTouchSample & gSystemState.mTouchEnabled;
            gSystemState.mTouchPressed =
                (gSystemState.mTouchDown ^ gSystemState.mTouchSample) & gSystemState.mTouchSample;
            gSystemState.mTouchReleased =
                gSystemState.mTouchDown & (gSystemState.mTouchDown ^ gSystemState.mTouchSample);
            gSystemState.mTouchDown = gSystemState.mTouchSample;
            if (gSystemState.mTouchReleased == TRUE) {
                gSystemState.mTouchReleaseTimer = 8;
                if (gTouchInput.mTrail.mTouchState.mTrailCount < 10) {
                    if (LengthSquared2d(gSystemState.mTouchMaxX - gSystemState.mTouchMinX,
                                        gSystemState.mTouchMaxY - gSystemState.mTouchMinY) < 0x19) {
                        gSystemState.mTouchTapped = 1;
                    }
                }
            }
            if (gSystemState.mTouchPressed == TRUE) {
                gSystemState.mTouchMaxX = gSystemState.mTouchMaxY = 0;
                gSystemState.mTouchMinX = gSystemState.mTouchMinY = 0xff;
            }
            if (tp.touch == 1) {
                switch (tp.validity) {
                    case 0:
                        gSystemState.mTouchX = tp.x;
                        gSystemState.mTouchY = tp.y;
                        break;
                    case 1:
                        gSystemState.mTouchY = tp.y;
                        break;
                    case 2:
                        gSystemState.mTouchX = tp.x;
                        break;
                    case 3:
                        break;
                }
                gSystemState.mTouchTapped = 0;
                if (gSystemState.mTouchX > gSystemState.mTouchMaxX) {
                    gSystemState.mTouchMaxX = gSystemState.mTouchX;
                }
                if (gSystemState.mTouchX < gSystemState.mTouchMinX) {
                    gSystemState.mTouchMinX = gSystemState.mTouchX;
                }
                if (gSystemState.mTouchY > gSystemState.mTouchMaxY) {
                    gSystemState.mTouchMaxY = gSystemState.mTouchY;
                }
                if (gSystemState.mTouchY < gSystemState.mTouchMinY) {
                    gSystemState.mTouchMinY = gSystemState.mTouchY;
                }
            }
        }
        if (gSystemState.mFlags & 0x800000) {
            gTouchInput.mTrail.mTouchState.mButtonState = UpdateTouchButtons(TOUCH_NONE);
        }
        ClearTouchButtons();
    }
    if (gSystemState.mLinkWaitTimer == 0) {
        if (gSystemState.mFlags & 0x100) {
            gSystemState.mFlags &= ~0x100;
            if ((gSystemState.mFlags & 0x600) || gSystemState.mIndicatorPlaceAndLinkState[1] > 1) {
                if (gSystemState.mFlags & 0x200) {
                    ShutDownLink();
                    ClearCommSendData();
                    gSystemState.mIndicatorPlaceAndLinkState[1] = -2;
                } else {
                    ShutDownLink();
                }
            }
        }
        if (gSystemState.mIndicatorPlaceAndLinkState[1] > 0) {
            if (WM_ReadStatus(wmStatus) == 0) {
                u16 state = wmStatus[0];
                if (state != 7 && state != 9 && state != 10 && state != 5) {
                    flags |= 4;
                }
            }
        }
        gSystemState.mBackupTimer -= (gSystemState.mBackupTimer != 0) ? 1 : 0;
        if (gSystemState.mFlags & SYSTEM_VIDEO_PLAYING) {
            UpdateScreensForLid();
        } else if ((flags & 4) == 0 && ((*(vu16 *) HW_SHARED_BUTTONS & LID_CLOSED) >> 15) == 1 &&
                   gSystemState.mBackupTimer == 0) {
            if (gSystemState.mFlags & 0x200) {
                gSystemState.mFlags |= 0x100;
            } else if (gSystemState.mCommActive) {
                WaitForLinkStatus();
                ShutDownComm();
            } else if (gSystemState.mLinkActive) {
                WaitForLinkStatus();
                ShutDownLink();
            }
            SND_SetMasterVolume(0);
            while (SND_RecvCommandReply(0) != 0) {
            }
            SND_FlushCommand(2);
            if ((gSystemState.mFlags & 0x200) == 0 || gSystemState.mIndicatorPlaceAndLinkState[1] == -2) {
                u32 save = gSystemState.mUnk_470 & 4;
                int found = FALSE;
                UpdateSystemBeforeGoSleepModeNop();
                UpdateSystemBeforeCloseStreamNop();
                if (gWavePlayer.mStreamOpen == 1 && gWavePlayer.mStreamPaused == 0) {
                    found = TRUE;
                    CloseWaveStream(gWavePlayer.mStream);
                }
                PM_GoSleepMode(0xc, 0, 0);
                if (found == TRUE) {
                    OpenWaveStream(gWavePlayer.mStream, gWavePlayer.mStream->mName, gWavePlayer.mStream->mRate);
                }
                UpdateSystemAfterGoSleepModeNop();
                if (save & 4) {
                    UpdateSystemAfterGoSleepModeFlagNop();
                }
            }
        }
        if (gSystemState.mFlags & 0x200) {
            gLinkBufferFlags &= ~0x800;
            UpdateCommChild();
            EndLinkMessage();
        } else if (gSystemState.mFlags & 0x400) {
            gLinkBufferFlags &= ~0x800;
            EndLinkMessage();
            UpdateCommParent();
        } else if (gSystemState.mIndicatorPlaceAndLinkState[1] > 1) {
            int offset;
            EndLinkMessage();
            gSystemState.mDataSharingResult = WM_StepDataSharing(&gLinkDataSharing, gLinkSendBuffer, gLinkRecvBuffer);
            gLinkBufferFlags &= ~0x800;
            gSystemState.mLinkSlotMask = 0;
            i = 0;
            offset = 0;
            for (; i < 2; i++) {
                u8 *entry = WM_GetSharedDataAddress(&gLinkDataSharing, gLinkRecvBuffer, (u16) i);
                if (entry != 0) {
                    MIi_CpuCopy16(entry, gLinkRecvCopy + offset, 0x54);
                    gSystemState.mLinkSlotMask |= 1 << i;
                }
                offset += 0x54;
            }
            CountUnchangedSlotMask();
        }
    } else {
        gSystemState.mLinkWaitTimer--;
    }
    single = flags & 1;
    if (single == 0) {
        UpdateIndicator();
    }
    if (single == 0) {
        UpdateFade();
        WriteOam(1);
        WriteOam(2);
        if (IsCommReading() == 0 && (flags & 2) == 0) {
            UpdateKeys();
        }
        if (gSystemState.mFlags & SYSTEM_WAVE_PLAYER_READY) {
            DrainCommandReplies();
        }
        if (gSystemState.mFlags & SYSTEM_TRACK_LOADED) {
            UpdateTracker();
            TrackerPlayerNop();
        }
        UpdateSystemAfterTrackerNop();
        if (gSystemState.mVolumeRampTimer != 0) {
            gSystemState.mVolumeRampTimer--;
            if (gSystemState.mSkipVolumeRamp == 0) {
                u32 length = (0xb4 - gSystemState.mVolumeRampTimer) * 2;
                u32 tries;
                if (length >= gSystemState.mVolumeRampLimit) {
                    length = gSystemState.mVolumeRampLimit;
                }
                SND_SetMasterVolume(length);
                tries = 0;
                for (; SND_RecvCommandReply(0) != 0 && tries < 10; tries++) {
                }
                SND_FlushCommand(2);
                return;
            }
            if (gSystemState.mVolumeRampTimer == 0) {
                gSystemState.mSkipVolumeRamp = FALSE;
            }
        }
    }
}

// After sleep, restarts the 180-frame countdown that UpdateSystem uses to raise the master volume.
void StartPostSleepVolumeRamp(void *arg) {
    gSystemState.mVolumeRampTimer = 0xb4;
    gSystemState.mSkipVolumeRamp = FALSE;
}

void HandleFrameIrq(void) {
    if (gSystemState.mFrameIrqCallback != NULL) {
        gSystemState.mFrameIrqCallback();
    }
    if ((gSystemState.mOamSpinFlags & 2) && gSystemState.mOamSpinValue != 0xffff) {
        int angle = (gSystemState.mElapsedFrames & 0xff) << 8;
        if (gSystemState.mOamSpinFlags & 4) {
            gSystemState.mOamSpinFlags &= ~6;
        } else {
            int index = (angle >> 4) * 2;
            vu16 *oam = (vu16 *) HW_SUB_OAM;
            oam[3] = FX_SinCosTable_[index + 1] >> 4;
            oam[15] = oam[3];
            oam[7] = FX_SinCosTable_[index] >> 4;
            oam[11] = -oam[7];
        }
    }
    if (!(gSystemState.mFlags & 0x100000)) {
        *(vu32 *) HW_BG3X = gSystemState.mBg3X;
        *(vu32 *) HW_BG3Y = gSystemState.mBg3Y;
        *(vu32 *) (HW_BG3X + HW_SUB) = gSystemState.mSubBg3X;
        *(vu32 *) (HW_BG3Y + HW_SUB) = gSystemState.mSubBg3Y;
    }
    if (!(gSystemState.mFlags & 0x40000000)) {
        *(vu16 *) HW_BG3PA = gSystemState.mBg3Pa;
        *(vu16 *) HW_BG3PD = gSystemState.mBg3Pd;
    }
    if (!(gSystemState.mFlags & 0x200000)) {
        *(vu16 *) HW_WIN0H = gSystemState.mWin0H;
        *(vu16 *) HW_WIN0V = gSystemState.mWin0V;
        *(vu16 *) HW_WIN1H = gSystemState.mWin1H;
        *(vu16 *) HW_WIN1V = gSystemState.mWin1V;
        *(vu16 *) HW_DISPCNT = (*(vu16 *) HW_DISPCNT & ~DISPCNT_WINDOWS) | (gSystemState.mWindowBits << 13);
        *(vu16 *) (HW_WIN0H + HW_SUB) = gSystemState.mSubWin0H;
        *(vu16 *) (HW_WIN0V + HW_SUB) = gSystemState.mSubWin0V;
        *(vu16 *) (HW_WIN1H + HW_SUB) = gSystemState.mSubWin1H;
        *(vu16 *) (HW_WIN1V + HW_SUB) = gSystemState.mSubWin1V;
        *(vu16 *) (HW_DISPCNT + HW_SUB) =
            (*(vu16 *) (HW_DISPCNT + HW_SUB) & ~DISPCNT_WINDOWS) | (gSystemState.mSubWindowBits << 13);
    }
    gSystemState.mElapsedFrames++;
    gSystemState.mNextExtraSteps++;
    {
        vu32 *shared = (vu32 *) HW_MAIN_RAM_END;
        shared[0xffe] |= 1;
    }
}

void UpdateKeys(void) {
    u16 keys = (((*(vu16 *) HW_KEYINPUT) | (*(vu16 *) HW_SHARED_BUTTONS)) ^ 0x2fff) & 0x2fff;
    u16 held;
    int i = 0;
    u16 repeat = 0;

    held = keys;
    gSystemState.mKeysEnabled |= 0xffff ^ keys;
    held &= gSystemState.mKeysEnabled;
    gSystemState.mKeysPressed = held & (held ^ gSystemState.mKeysDown);
    gSystemState.mKeysReleased = gSystemState.mKeysDown & (held ^ gSystemState.mKeysDown);
    gSystemState.mKeysDown = held;
    for (; held != 0; held >>= 1) {
        if (held & 1) {
            if (gSystemState.mKeyRepeatTimers[i] != 0) {
                if (gSystemState.mKeyRepeatTimers[i] < 0x10 || (gSystemState.mKeysRepeatDown & (1 << i))) {
                    repeat = repeat | 1 << i;
                }
            }
            gSystemState.mKeyRepeatTimers[i] = 0x10;
        } else if (gSystemState.mKeyRepeatTimers[i] != 0) {
            gSystemState.mKeyRepeatTimers[i]--;
        }
        ++i;
    }
    for (; i < 12; i++) {
        if (gSystemState.mKeyRepeatTimers[i] != 0) {
            gSystemState.mKeyRepeatTimers[i]--;
        }
    }
    gSystemState.mKeysRepeatPressed = repeat & (repeat ^ gSystemState.mKeysRepeatDown);
    gSystemState.mKeysRepeatReleased = gSystemState.mKeysRepeatDown & (repeat ^ gSystemState.mKeysRepeatDown);
    gSystemState.mKeysRepeatDown = repeat;
    if (gSystemState.mKeysPressed & 0xf00) {
        gSystemState.mKeyHistoryIndex = (1 + gSystemState.mKeyHistoryIndex) & 0xf;
        gSystemState.mKeyHistory[gSystemState.mKeyHistoryIndex] = (gSystemState.mKeysPressed >> 8) & 0xf;
    }
}

void ResetKeys(void) {
    gSystemState.mKeysEnabled = 0;
    gSystemState.mKeysReleased = 0;
    gSystemState.mKeysPressed = gSystemState.mKeysDown = gSystemState.mKeysReleased;
}

void *Alloc(u32 size) {
    return AllocWithFlags(size, 0);
}

// Flags: 1 leaves the block uncleared, 2 forces the low heap, 4 takes the high heap at any size (no caller passes 4
// in this build). While the block does not fit, least recently used file cache entries are dropped.
void *AllocWithFlags(u32 size, u32 flags) {
    int first = TRUE;
    int useHigh;
    void *block;
    size = ((((size >> 1) | size) & 1) + (size >> 2)) << 2;
    if ((flags & 2) == 0 && ((flags & 4) != 0 || size < 0x8000) &&
        OS_GetMaxFreeSize(0, gSystemState.mHighHeap) >= size) {
        OS_SetCurrentHeap(0, gSystemState.mHighHeap);
        useHigh = TRUE;
    } else {
        OS_SetCurrentHeap(0, gSystemState.mLowHeap);
        useHigh = FALSE;
    }
    if (size != 0) {
        block = OS_AllocFromHeap(0, -1, size);
        while (block == NULL) {
            if (useHigh == TRUE) {
                OS_SetCurrentHeap(0, gSystemState.mLowHeap);
                useHigh = FALSE;
            } else {
                if (first == TRUE) {
                    first = FALSE;
                }
                RemoveLeastRecentCacheEntry();
            }
            block = OS_AllocFromHeap(0, -1, size);
        }
        if ((flags & 1) == 0) {
            MIi_CpuClearFast(0, block, size);
        }
    } else {
        block = NULL;
    }
    if (block == NULL) {
        OS_Terminate();
    }
    return block;
}

BOOL Free(void *holder) {
    void **pp = holder;
    u32 *block;
    if (pp != 0 && (block = *pp) != 0) {
        if ((u8 *) block > gSystemState.mHeapBoundary) {
            OS_SetCurrentHeap(0, gSystemState.mHighHeap);
        } else {
            OS_SetCurrentHeap(0, gSystemState.mLowHeap);
        }
        OS_FreeToHeap(0, -1, block);
        *block = 0x43495245;
        *pp = NULL;
        return TRUE;
    }
    return FALSE;
}

u16 GetTexFileKeyCount(void) {
    return gGxState.mTexFileKeyCount;
}

u16 GetPlttFileKeyCount(void) {
    return gGxState.mPlttFileKeyCount;
}

// The texture file's key count plus 128 keys for each block; FindOrLoadTex subtracts it from kind 2 keys.
u32 GetBlockKeyEnd(void) {
    return GetTexFileKeyCount() + (GetBlockCount() << 7);
}

u32 GetPaletteFileKeyEnd(void) {
    return GetPlttFileKeyCount() + ((GetStoredFileSize(gTextureBlocks.mPaletteFile) >> 5) << 2);
}

#pragma thumb off
// Queues a transfer for ProcessTransfers; when the queue is full it waits for it to drain (and stops if it stays full).
void QueueTransferEx(u32 file, u32 src, u32 dst, u32 size, u32 unpackedSize, u8 widthShiftAndPalette, u8 paletteRemap) {
    Transfer entry;
    int limit;
    if (unpackedSize == 0) {
        unpackedSize = size;
    }
    if (IsCommReading() == 0) {
        limit = gSystemState.mTransferLimit;
    } else {
        limit = (u32) gSystemState.mTransferLimit >> 1;
    }
    if (!(gSystemState.mTransferCount < limit && gSystemState.mTransferSize < gSystemState.mTransferSizeLimitKb << 10 &&
          gSystemState.mTransferSize + unpackedSize < (gSystemState.mTransferSizeLimitKb + 0x40) << 10)) {
        UpdateSystem(3);
        if (gSystemState.mTransferCount >= gSystemState.mTransferLimit) {
            OS_Terminate();
        }
    }
    entry.mWidthShiftAndPalette = widthShiftAndPalette;
    entry.mPaletteRemap = paletteRemap;
    entry.mFile = file;
    entry.mSrc = src;
    entry.mSize = size;
    entry.mUnpackedSize = unpackedSize;
    entry.mDst = dst;
    if (gSystemState.mTransferCount != 0) {
        memcmp(&entry, &gSystemState.mTransfers[gSystemState.mTransferCount - 1], sizeof(Transfer));
    }
    gSystemState.mTransfers[gSystemState.mTransferCount++] = entry;
    gSystemState.mTransferSize += unpackedSize;
}

// Queues a transfer whose unpacked size equals its stored size.
void QueueTransfer(u16 file, u32 src, u32 dst, u32 size) {
    QueueTransferEx(file, src, dst, size, 0, 0, 0);
}

// Empties the transfer queue when the system is not busy.
void ClearTransferQueue(void) {
    if (IsCommReading() == 0) {
        gSystemState.mTransferCount = 0;
        gSystemState.mTransferSize = 0;
    }
}

// While screen 1 is FADE_STATE_CLEAR: waits for the scanline window (lines 0xbf-0xd6) and cuts the size to what fits
// before it ends. Otherwise the size is returned as it is.
u32 LimitTransferSize(u32 size) {
    u32 result = size;
    if (gSystemState.mFadeState[0] == FADE_STATE_CLEAR) {
        int line = *(vu16 *) HW_VCOUNT;
        if (!(line >= 0xbf && line < 0xd6)) {
            result = gSystemState.mTransferBytesPerLine * 0x16;
            while (*(vu16 *) HW_VCOUNT >= 0xd6 || *(vu16 *) HW_VCOUNT < 0xbf) {
            }
        } else {
            result = (0xd6 - line) * gSystemState.mTransferBytesPerLine;
        }
    }
    if (result >= size) {
        result = size;
    }
    return result;
}

// While screen 1's fade state is FADE_STATE_CLEAR, waits until the display reaches line 0xc0.
void WaitForLineIfFadeClear(void) {
    if (gSystemState.mFadeState[0] == FADE_STATE_CLEAR) {
        while (*(vu16 *) HW_VCOUNT < 0xc0) {
        }
    }
}
#pragma thumb on

#pragma thumb off
// Runs the queued transfers: unpacks the picked entries into one buffer, then copies each with the VRAM banks mapped.
// The removal of finished entries at the end never runs: it is for a busy system, and while busy no entry is picked
// and the function returns earlier.
// Matching: the block-run search and the plain file read take the list through its address
// (`*(Transfer ***) &list`). The block-run search declares its block locals first (scanIndex and listAlias), with
// `first` an unsigned long. The plain file read takes the file id through a cast of entry, and the entry as list[j - 1]
// after j = i + 1. cachedFile and tilesWide are u32. A plain `list`, `entry->mFile` or `list[i]`, a u16 cachedFile, a
// u32 first or an int tilesWide changes the register choice or the order of loads and stores.
void ProcessTransfers(int flags) {
    int i;
    Transfer **list;
    Transfer *entry;
    int j;
    BOOL busy;
    u32 cachedFile;
    u32 total;
    int cachedSize;
    u8 *buf;
    u32 bits;
    int rest;
    u8 *dst;
    int cachedOff;
    u32 lastDst;
    u32 part;
    u32 saved;
    u32 count;
    u8 *src;
    u8 *tmp;
    u32 hdr[4];
    u8 *tex;
    u32 bankIndex;

    busy = IsCommReading();
    if (gSystemState.mTransferCount == 0) {
        return;
    }
    if (busy && (gSystemState.mFlags & 3) == 0) {
        return;
    }
    list = Alloc(gSystemState.mTransferLimit << 2);
    bits = 0;
    cachedFile = 0;
    tmp = NULL;
    tex = NULL;
    if (gSystemState.mVramBanksChanged == TRUE) {
        gSystemState.mTexVramGroup.mBankCount = 0;
        gSystemState.mPlttVramGroup.mBankCount = 0;
        for (i = 0; i < 9; i++) {
            u32 idx = gSystemState.mVramBankRecordIndex[i];
            u32 use;
            const VramBankRecord *head;
            const VramBankRecord *rec;
            if (idx == 0xff) {
                continue;
            }
            use = gVramBankRecords[idx].mUse;
            if (use != VRAM_USE_PLTT_GROUP && use != VRAM_USE_TEX_GROUP && use != VRAM_USE_PLTT_LAYER1 &&
                use != VRAM_USE_PLTT_LAYER2) {
                continue;
            }
            for (j = idx - 1; gVramBankRecords[j].mUse != VRAM_USE_LCDC; j--) {
            }
            head = &gVramBankRecords[j];
            rec = &gVramBankRecords[idx];
            switch (use) {
                case VRAM_USE_PLTT_GROUP:
                    gSystemState.mPlttVramGroup.mCtrl[gSystemState.mPlttVramGroup.mBankCount] =
                        (vu8 *) (gVramCtrlAddrs[head->mBank] + (gVramCtrlBitOffsets[head->mBank] / 8));
                    gSystemState.mPlttVramGroup.mCtrlValue[gSystemState.mPlttVramGroup.mBankCount] =
                        (rec->mOfs << 3) + 0x80 + rec->mMst;
                    gSystemState.mPlttVramGroup.mAddr[gSystemState.mPlttVramGroup.mBankCount] = head->mAddr;
                    gSystemState.mPlttVramGroup.mBankCount++;
                    break;
                case VRAM_USE_TEX_GROUP:
                    gSystemState.mTexVramGroup.mCtrl[gSystemState.mTexVramGroup.mBankCount] =
                        (vu8 *) (gVramCtrlAddrs[head->mBank] + (gVramCtrlBitOffsets[head->mBank] / 8));
                    gSystemState.mTexVramGroup.mCtrlValue[gSystemState.mTexVramGroup.mBankCount] =
                        (rec->mOfs << 3) + 0x80 + rec->mMst;
                    gSystemState.mTexVramGroup.mSizeKb[gSystemState.mTexVramGroup.mBankCount] = head->mSizeKb;
                    gSystemState.mTexVramGroup.mAddr[gSystemState.mTexVramGroup.mBankCount] = head->mAddr;
                    gSystemState.mTexVramGroup.mBankCount++;
                    break;
                case VRAM_USE_PLTT_LAYER1:
                    gSystemState.mLayer1PlttBank.mCtrl =
                        (vu8 *) (gVramCtrlAddrs[head->mBank] + (gVramCtrlBitOffsets[head->mBank] / 8));
                    gSystemState.mLayer1PlttBank.mCtrlValue = (rec->mOfs << 3) + 0x80 + rec->mMst;
                    gSystemState.mLayer1PlttBank.mAddr = head->mAddr;
                    break;
                case VRAM_USE_PLTT_LAYER2:
                    gSystemState.mLayer2PlttBank.mCtrl =
                        (vu8 *) (gVramCtrlAddrs[head->mBank] + (gVramCtrlBitOffsets[head->mBank] / 8));
                    gSystemState.mLayer2PlttBank.mCtrlValue = (rec->mOfs << 3) + 0x80 + rec->mMst;
                    gSystemState.mLayer2PlttBank.mAddr = head->mAddr;
                    break;
            }
        }
        for (i = 1; i < gSystemState.mTexVramGroup.mBankCount; i++) {
            if (gSystemState.mTexVramGroup.mAddr[i] !=
                gSystemState.mTexVramGroup.mAddr[i - 1] + (gSystemState.mTexVramGroup.mSizeKb[i - 1] << 10)) {
                OS_Terminate();
            }
        }
        gSystemState.mVramBanksChanged = FALSE;
    }

    count = 0;
    for (i = 0; i < gSystemState.mTransferCount; i++) {
        u32 addr;
        if (gSystemState.mTransfers[i].mSize == 0) {
            continue;
        }
        addr = gSystemState.mTransfers[i].mDst;
        if ((addr >> 28) == VRAM_USE_PLTT_GROUP || (addr >> 28) == VRAM_USE_TEX_GROUP ||
            (addr >= 0x06000000 && addr < 0x06400000)) {
            if ((flags & 2) && !busy) {
                list[count] = &gSystemState.mTransfers[i];
                count++;
            }
        } else {
            if ((flags & 1) && !busy) {
                list[count] = &gSystemState.mTransfers[i];
                count++;
            }
        }
    }
    if (count == 0) {
        Free(&list);
        return;
    }

    if (count > 1) {
        int gap = (1 << (32 - LeadingZeroCount(count))) - 1;
        while (gap > 0) {
            for (i = 0; i < (int) (count - gap); i++) {
                j = i;
                while (list[j]->mFile < list[j + gap]->mFile ||
                       (list[j]->mFile == list[j + gap]->mFile && list[j]->mSrc > list[j + gap]->mSrc)) {
                    Transfer *held = list[j];
                    list[j] = list[j + gap];
                    list[j + gap] = held;
                    j -= gap;
                    if (j < 0) {
                        break;
                    }
                }
            }
            gap = (gap - 1) / 2;
        }
    }

    total = 0;
    for (i = 0; i < count; i++) {
        total += list[i]->mUnpackedSize;
    }
    buf = AllocWithFlags(total + 0x80, 1);
    dst = buf;
    cachedOff = 0;
    cachedSize = 0;
    for (i = 0; i < count; i++) {
        entry = list[i];
        if (gTextureBlocks.mBlockFile == entry->mFile && gTextureBlocks.mBlockFileKind == BLOCK_FILE_PACK) {
            if (gTextureBlocks.mPreloadValid != 0 && entry->mSrc == gTextureBlocks.mPreloadOffset << 3) {
                MIi_CpuCopy32(gTextureBlocks.mPreloadData, dst, entry->mUnpackedSize);
                gTextureBlocks.mPreloadUnused = 0;
            } else {
                int size;
                unsigned long first;
                u32 last;
                Transfer **listAlias;
                u32 next;
                int scanIndex;
                first = entry->mSrc >> 11;
                last = (entry->mSrc + entry->mSize) >> 11;
                for (scanIndex = i + 1, listAlias = *(Transfer ***) &list;
                     scanIndex < count &&
                     (next = (listAlias[scanIndex]->mSrc + listAlias[scanIndex]->mSize) >> 11) <= last + 1 &&
                     gTextureBlocks.mPackOffsets[next + 1] - gTextureBlocks.mPackOffsets[first] <= 0x8000;
                     scanIndex++) {
                    if (next > last) {
                        last = next;
                    }
                }
                size = gTextureBlocks.mPackOffsets[last + 1] - gTextureBlocks.mPackOffsets[first];
                if (tmp == NULL) {
                    tmp = AllocWithFlags(0x8000, 1);
                }
                if ((int) gTextureBlocks.mPackOffsets[first] + size > cachedOff + cachedSize || scanIndex == 0 ||
                    list[i]->mFile != cachedFile) {
                    ReadFileBytes(list[i]->mFile, tmp, size, gTextureBlocks.mPackOffsets[first]);
                    cachedSize = size;
                    cachedOff = gTextureBlocks.mPackOffsets[first];
                }
                UnpackRlePart(tmp + (gTextureBlocks.mPackOffsets[first] - cachedOff), dst, list[i]->mSrc & 0x7ff,
                              list[i]->mSize);
            }
        } else if (gTextureBlocks.mBlockFile == entry->mFile && gTextureBlocks.mBlockFileKind == BLOCK_FILE_EZ10) {
            u32 sub = (entry->mSrc << 25) >> 20;
            u32 off;
            entry->mSrc = (entry->mSrc >> 7) << 2;
            entry = list[i];
            off = entry->mSrc;
            if (gTextureBlocks.mPreloadValid != 0 && gTextureBlocks.mPreloadOffset == off + (sub << 20)) {
                MIi_CpuCopy32(gTextureBlocks.mPreloadData, dst, entry->mUnpackedSize);
                gTextureBlocks.mPreloadUnused = 0;
            } else if (cachedOff != off || cachedFile != entry->mFile) {
                ReadFileBytes(entry->mFile, hdr, sizeof(hdr), off);
                if (hdr[0] == EZ10_MAGIC) {
                    u8 *packed;
                    if (tmp == NULL) {
                        tmp = AllocWithFlags(0x8000, 1);
                    }
                    if (hdr[1] > 0x8000) {
                        OS_Terminate();
                    }
                    if (hdr[1] < 0x10) {
                        OS_Terminate();
                    }
                    packed = (u8 *) (((u32) tmp + 0x8000 - hdr[3]) & ~3);
                    memcpy(packed, hdr, sizeof(hdr));
                    ReadFileBytes(list[i]->mFile, packed + 0x10, hdr[3] - 0x10, off + 0x10);
                    UnpackEz10(packed, tmp);
                    MIi_CpuCopy32(tmp + sub, dst, list[i]->mUnpackedSize);
                    cachedOff = off;
                    cachedFile = list[i]->mFile;
                } else {
                    ReadFileBytes(list[i]->mFile, dst, list[i]->mUnpackedSize, off + sub);
                }
            } else {
                MIi_CpuCopy32(tmp + sub, dst, entry->mUnpackedSize);
            }
        } else if (gSystemState.mPackedTexFile == entry->mFile) {
            u32 sub = (entry->mSrc << 26) >> 20;
            u32 off = (entry->mSrc >> 6) << 2;
            if (gSystemState.mUnpackBufferOffset != off || gSystemState.mUnpackBufferFile != entry->mFile) {
                u32 *packed;
                if (gSystemState.mUnpackBuffer == NULL) {
                    gSystemState.mUnpackBuffer = Alloc(0x1200);
                }
                packed = (u32 *) (((u32) gSystemState.mUnpackBuffer + 0x1000 - list[i]->mSize) & ~3);
                ReadFileBytes(list[i]->mFile, packed, list[i]->mSize, off);
                if (packed[0] != EZ10_MAGIC) {
                    gSystemState.mUnpackBufferOffset = off;
                    gSystemState.mUnpackBufferFile = list[i]->mFile;
                    MIi_CpuCopyFast(packed, gSystemState.mUnpackBuffer, list[i]->mSize);
                    MIi_CpuCopyFast(gSystemState.mUnpackBuffer + sub, dst, list[i]->mUnpackedSize);
                    list[i]->mSize = list[i]->mUnpackedSize;
                } else {
                    if (packed[0] != EZ10_MAGIC) {
                        OS_Terminate();
                    }
                    if (packed[1] > 0x8000) {
                        OS_Terminate();
                    }
                    if (packed[3] != list[i]->mSize) {
                        OS_Terminate();
                    }
                    UnpackEz10(packed, gSystemState.mUnpackBuffer);
                    MIi_CpuCopyFast(gSystemState.mUnpackBuffer + sub, dst, list[i]->mUnpackedSize);
                    gSystemState.mUnpackBufferOffset = off;
                    gSystemState.mUnpackBufferFile = list[i]->mFile;
                    list[i]->mSize = list[i]->mUnpackedSize;
                }
            } else {
                MIi_CpuCopyFast(gSystemState.mUnpackBuffer + sub, dst, entry->mUnpackedSize);
                list[i]->mSize = list[i]->mUnpackedSize;
            }
        } else if (gGxState.mTexFile == entry->mFile && entry->mSize < entry->mUnpackedSize) {
            u32 size = entry->mSize;
            u32 *packed = (u32 *) (((u32) dst + entry->mUnpackedSize + 0x80 - size) & ~3);
            ReadFileBytes(entry->mFile, packed, size, entry->mSrc);
            gTexUnpackStats.mPackedBytes += size;
            gTexUnpackStats.mPackedReadCount++;
            if (packed[0] != EZ10_MAGIC) {
                OS_Terminate();
            }
            if (packed[1] != list[i]->mUnpackedSize) {
                OS_Terminate();
            }
            if (-packed[2] >= list[i]->mUnpackedSize + 0x80 - size) {
                OS_Terminate();
            }
            UnpackEz10(packed, dst);
            list[i]->mSize = list[i]->mUnpackedSize;
        } else if (entry->mFile != 0) {
            u32 size = entry->mSize;
            j = i + 1;
            if (cachedFile != entry->mFile || entry->mSrc + size > cachedOff + cachedSize ||
                (i > 0 && list[i - 1]->mSrc == list[i]->mSrc) || (lastDst & ~0x3ffff) != (entry->mDst & ~0x3ffff)) {
                cachedFile = ((Transfer *) entry)->mFile;
                cachedOff = entry->mSrc;
                lastDst = (*(Transfer ***) &list)[j - 1]->mDst;
                cachedSize = size;
                ReadFileBytes(cachedFile, dst, size, cachedOff);
                if (gSystemState.mPlttTransferFunc != NULL && (list[i]->mDst >> 28) == VRAM_USE_PLTT_GROUP) {
                    DC_FlushRange(dst, size);
                    gSystemState.mPlttTransferFunc(dst, size);
                }
            }
        } else {
            if (entry->mSize & 1) {
                OS_Terminate();
            }
            MIi_CpuCopy16((void *) list[i]->mSrc, dst, list[i]->mSize);
        }

        entry = list[i];
        if (gTextureBlocks.mBlockFile == entry->mFile) {
            BOOL bg = FALSE;
            u32 area = entry->mDst >> 20;
            if (area < 0x64 && area >= 0x60) {
                bg = TRUE;
            }
            if (entry->mPaletteRemap != 0 && entry->mPaletteRemap != 0xff) {
                TextureLayer *textureLayer = &gTextureBlocks.mLayers[entry->mPaletteRemap & 1];
                RemapPaletteRows(
                    (u16 *) dst,
                    &textureLayer->mPalettePositions[textureLayer->mTransferRunStarts[entry->mPaletteRemap >> 1]],
                    entry->mSize >> 1);
            }
            entry = list[i];
            if ((entry->mDst >> 28) == VRAM_USE_TEX_GROUP || bg == TRUE) {
                u32 tilesWide = (1 << (entry->mWidthShiftAndPalette & 0xf)) / 8;
                u32 tilesHigh = entry->mSize / (entry->mPaletteRemap == 0 ? 0x20 : 0x40) / tilesWide;
                if (tex == NULL) {
                    tex = AllocWithFlags(0x4000, 1);
                }
                ArrangeTilesInRows(tex, dst, tilesWide, tilesHigh, list[i]->mPaletteRemap == 0);
                entry = list[i];
                if ((entry->mDst >> 28) == VRAM_USE_TEX_GROUP) {
                    MIi_CpuCopy16(tex, dst, entry->mSize);
                } else {
                    ExpandRowsToColors(entry, tex, tilesWide);
                }
            }
        }
        dst += list[i]->mSize;
    }

    DC_StoreAll();
    src = buf;
    for (i = 0; i < count;) {
        u32 base;
        u32 run;
        rest = 0;
        part = 0;
        entry = list[i];
        if (entry->mWidthShiftAndPalette == 0xff) {
            src += entry->mSize;
            i++;
            continue;
        }
        base = entry->mSrc;
        run = entry->mSize;
        for (j = i + 1; j < count && base + run == list[j]->mSrc && run == 0 && list[i]->mFile == list[j]->mFile; j++) {
            run += list[j]->mSize;
        }
        while (i < j) {
            u32 addr;
            u32 type;
            entry = list[i];
            addr = entry->mDst;
            type = addr >> 28;
            if (type == VRAM_USE_PLTT_LAYER1) {
                bits |= 0x20;
                entry->mDst = gSystemState.mLayer1PlttBank.mAddr + (addr & 0x1fff);
                WaitForLineIfFadeClear();
                *gSystemState.mLayer1PlttBank.mCtrl = 0x80;
            } else if (type == VRAM_USE_PLTT_LAYER2) {
                bits |= 0x200;
                entry->mDst = gSystemState.mLayer2PlttBank.mAddr + (addr & 0x1fff);
                WaitForLineIfFadeClear();
                *gSystemState.mLayer2PlttBank.mCtrl = 0x80;
            } else if (type == VRAM_USE_PLTT_GROUP) {
                if (gSystemState.mPlttVramGroup.mBankCount != 0) {
                    saved = addr;
                    entry->mDst = gSystemState.mPlttVramGroup.mAddr[0] + (addr & 0x7fffff);
                    bits |= 0x800;
                    part = LimitTransferSize(list[i]->mSize);
                    entry = list[i];
                    rest = entry->mSize - part;
                    entry->mSize = part;
                    *gSystemState.mPlttVramGroup.mCtrl[0] = 0x80;
                } else {
                    rest = 0;
                    goto next;
                }
            } else if (type == VRAM_USE_TEX_GROUP) {
                VramGroup *group = &gSystemState.mTexVramGroup;
                if (gSystemState.mTexVramGroup.mBankCount != 0) {
                    saved = addr;
                    entry->mDst = group->mAddr[0] + (addr & 0x7fffff);
                    bits |= 0x400;
                    part = LimitTransferSize(list[i]->mSize);
                    entry = list[i];
                    rest = entry->mSize - part;
                    entry->mSize = part;
                    for (bankIndex = 0; bankIndex < group->mBankCount; bankIndex++) {
                        Transfer *transfer = list[i];
                        if (group->mAddr[bankIndex] <= transfer->mDst + transfer->mSize &&
                            group->mAddr[bankIndex] + (group->mSizeKb[bankIndex] << 10) >= transfer->mDst) {
                            *gSystemState.mTexVramGroup.mCtrl[bankIndex] = 0x80;
                        }
                    }
                } else {
                    rest = 0;
                    goto next;
                }
            }
            entry = list[i];
            if (entry->mSize < 0x100) {
                MIi_CpuCopyFast(src, (void *) entry->mDst, entry->mSize);
            } else {
                MI_DmaCopy32(3, src, (void *) entry->mDst, entry->mSize);
            }
            if (bits & 0x400) {
                u32 restoreIndex;

                for (restoreIndex = 0; restoreIndex < gSystemState.mTexVramGroup.mBankCount; restoreIndex++) {
                    *gSystemState.mTexVramGroup.mCtrl[restoreIndex] =
                        gSystemState.mTexVramGroup.mCtrlValue[restoreIndex];
                }
                bits &= ~0x400;
            } else if (bits & 0x800) {
                *gSystemState.mPlttVramGroup.mCtrl[0] = gSystemState.mPlttVramGroup.mCtrlValue[0];
                bits &= ~0x800;
            } else if (bits & 0x20) {
                *gSystemState.mLayer1PlttBank.mCtrl = gSystemState.mLayer1PlttBank.mCtrlValue;
                bits &= ~0x20;
            } else if (bits & 0x200) {
                *gSystemState.mLayer2PlttBank.mCtrl = gSystemState.mLayer2PlttBank.mCtrlValue;
                bits &= ~0x200;
            }
        next:
            entry = list[i];
            src += entry->mSize;
            if (rest > 0) {
                entry->mDst = saved + part;
                list[i]->mSize = rest;
                rest = 0;
            } else {
                i++;
            }
        }
    }

    Free(&tmp);
    Free(&tex);
    Free(&buf);
    Free(&list);
    if (busy == TRUE) {
        i = 0;
        while (1) {
            if (i == gSystemState.mTransferCount) {
                return;
            }
            entry = &gSystemState.mTransfers[i];
            if (entry->mSize == 0 || entry->mWidthShiftAndPalette == 0xff ||
                gTextureBlocks.mBlockFile == entry->mFile) {
                if (i != gSystemState.mTransferCount - 1) {
                    memcpy(entry, &gSystemState.mTransfers[gSystemState.mTransferCount - 1], sizeof(Transfer));
                }
                gSystemState.mTransferCount--;
            } else {
                i++;
            }
        }
    }
}
#pragma thumb on

void SeekBank(int offset) {
    if ((gSystemState.mFlags & SYSTEM_FLAG_NO_BANK) == 0) {
        FS_SeekFile(&gBankFile, offset, 0);
    } else {
        gSystemState.mCommFileWork.mFileOffset = offset;
    }
}

void ReadBank(void *dst, u32 size) {
    int remaining;
    int state;
    int i;
    int j;
    u32 len;
    u32 sum;
    u8 *cmd = gCommSendData;

    if ((gSystemState.mFlags & SYSTEM_FLAG_NO_BANK) == 0) {
        FS_ReadFile(&gBankFile, dst, size);
        return;
    }
restart:
    state = 0;
    i = 0;
    remaining = size;
    // An expression, not an `if`: it keeps a register copy that an `if` drops.
    (void) (size <= 0xfb800 || (OS_Terminate(), 0));
    for (; remaining > 0; remaining -= 0x1f7) {
        gSystemState.mCommFileWork.mChunkBits[i >> 3] &= ~(1 << (i & 7));
        i++;
    }
    gSystemState.mCommFileWork.mChunkBits[i >> 3] |= 1 << (i & 7);
    gSystemState.mCommFileWork.mRemainingSize = size;
    gSystemState.mCommFileWork.mTotalSize = size;
    gSystemState.mCommFileWork.mDestination = dst;
    gSystemState.mFlags |= 3 << 18;
    remaining = size;
    while (gSystemState.mCommFileWork.mRemainingSize != 0 && gSystemState.mIndicatorPlaceAndLinkState[1] >= 0) {
        if (gSystemState.mCommFileWork.mRemainingSize == remaining) {
            if (state-- == 0) {
                i = 0;
                while (gSystemState.mCommFileWork.mChunkBits[i >> 3] & (1 << (i & 7))) {
                    i++;
                }
                j = i;
                sum = 0;
                while (!(gSystemState.mCommFileWork.mChunkBits[j >> 3] & (1 << (j & 7)))) {
                    j++;
                    sum += 0x1f7;
                }
                len = (j - i) * 0x1f7;
                if (len >= gSystemState.mCommFileWork.mTotalSize) {
                    len = gSystemState.mCommFileWork.mTotalSize;
                }
                cmd[0] = 0x51;
                WriteU32AsHalfwords(gSystemState.mCommFileWork.mFileOffset + 0x1f7 * i, cmd + 6);
                WriteU32AsHalfwords(len, cmd + 2);
                state = 5;
                if (ReadU32FromHalfwords(cmd + 6) <=
                    gSystemState.mCommFileWork.mFileOffset + gSystemState.mCommFileWork.mTotalSize) {
                } else {
                    goto restart;
                }
            }
        } else {
            remaining = gSystemState.mCommFileWork.mRemainingSize;
            state = 5;
        }
        UpdateSystemAndWait();
    }
    gSystemState.mCommFileWork.mFileOffset += size;
    gSystemState.mFlags &= 0xfff3ffff;
}

// Returns LAYER_COLORS_15BIT for a layer in 15-bit colour mode and LAYER_COLORS_PALETTE for one in palette mode.
u32 GetLayerColorCount(int layer) {
    u16 control;

    if (layer != 1 && layer != 2) {
        OS_Terminate();
    }
    if (layer & 1) {
        control = reg_G2_BG3CNT;
    } else {
        control = reg_G2S_DB_BG3CNT;
    }
    if ((control & 0x84) == 0x84) {
        return LAYER_COLORS_15BIT;
    }
    return LAYER_COLORS_PALETTE;
}

// Width and height of a bitmap background for each screen size (control register bits 14-15).
const u16 gLayerWidths[4] = {0x80, 0x100, 0x200, 0x200};
const u16 gLayerHeights[4] = {0x80, 0x100, 0x100, 0x200};

int GetLayerWidth(int layer) {
    if (layer != 1 && layer != 2) {
        OS_Terminate();
    }
    if (layer & 1) {
        return gLayerWidths[reg_G2_BG3CNT >> 14];
    }
    return gLayerWidths[reg_G2S_DB_BG3CNT >> 14];
}

int GetLayerRowSize(int layer) {
    int rowSize = GetLayerWidth(layer);

    if (GetLayerColorCount(layer) == LAYER_COLORS_15BIT) {
        rowSize <<= 1;
    }
    return rowSize;
}

#pragma thumb off
void CopyStripRows(u16 *src, u32 dst, u32 width, u32 stride, u8 *lut) {
    u32 row = 16;
    int i;
    u16 *out;

    if (lut == NULL) {
        do {
            MIi_CpuCopy16(src, (void *) dst, width * 2);
            src += 0x200;
            dst += stride * 2;
        } while (--row != 0);
        return;
    }
    out = (u16 *) ((dst & 0xfff00000) + ((dst & 0xfffff) >> 1));
    do {
        for (i = 0; i < width / 2; i++) {
            u8 lo = lut[src[0] - 0x8000];
            u8 hi = lut[src[1] - 0x8000];
            src += 2;
            *out++ = lo | (hi << 8);
        }
        src += 0x200 - width;
        out += stride - width;
    } while (--row != 0);
}
#pragma thumb on

void CopyStripToLayers(u16 *src, u32 layers, u32 row, u32 width, u32 total, u8 *lut) {
    u32 half;
    int layerWidth;

    switch (layers & 3) {
        case 1:
            layerWidth = GetLayerWidth(layers);
            CopyStripRows(src, 0x06000000 + row * layerWidth * 2, width, layerWidth, lut);
            break;
        case 2:
            layerWidth = GetLayerWidth(layers);
            CopyStripRows(src, 0x06200000 + row * layerWidth * 2, width, layerWidth, lut);
            break;
        case 3:
            half = total >> 1;
            if (row < half) {
                layerWidth = GetLayerWidth(1);
                CopyStripRows(src, 0x06000000 + row * layerWidth * 2, width, layerWidth, lut);
            } else {
                layerWidth = GetLayerWidth(2);
                CopyStripRows(src, 0x06200000 + (row - half) * layerWidth * 2, width, layerWidth, lut);
            }
            break;
    }
}

void CopyImageToLayer(u8 *src, u32 dst, u32 width, u32 rows) {
    int layer;
    int step;

    if (dst == 0x06000000) {
        layer = 1;
    } else {
        layer = 2;
    }
    if (GetLayerColorCount(layer) == LAYER_COLORS_15BIT) {
        width += width;
    }
    if (MATH_CountPopulation(width) == 1) {
        MIi_CpuCopy16(src, (void *) dst, width * rows);
        return;
    }
    step = GetLayerRowSize(layer);
    while (rows != 0) {
        MIi_CpuCopy16(src, (void *) dst, width);
        src += width;
        dst += step;
        rows--;
    }
}

void LoadImage(int id, int layers) {
    LoadImageEx(id, layers, 0, 0);
}

void LoadImageEx(int id, int layers, int paletteFile, u16 flags) {
    int found;
    void *buf;

    found = FindCachedFile(id);
    if (found > 0) {
        LoadImageData((u8 *) found, layers, paletteFile, flags);
    } else {
        buf = LoadFile(id);
        LoadImageData(buf, layers, paletteFile, flags);
        Free(&buf);
    }
    if (layers == 3) {
        gSystemState.mImageIds[1] = id;
        gSystemState.mImageIds[0] = gSystemState.mImageIds[1];
    } else if (layers == 1) {
        gSystemState.mImageIds[0] = id;
    } else if (layers == 2) {
        gSystemState.mImageIds[1] = id;
    }
}

void LoadImageData(u8 *data, int layers, int paletteFile, u16 flags) {
    void *tmp = NULL;
    void *rgb = NULL;
    u32 imageWidth;
    u32 imageHeight;
    u32 magic;
    u32 count;
    u32 pixelCount;
    u32 i;
    u32 j;
    int indexed = FALSE;
    u16 *top;
    u32 mode;
    u8 *pix;
    u32 screenHeight;
    u32 size;
    u8 *src;
    u8 *pal;
    u16 *out;
    u16 *bottom;
    u16 color;

    magic = *(u32 *) data;
    if (magic == 0xe0ffd8ff) {
        u32 height;

        GetJpegSize(data, &imageWidth, &imageHeight);
        gSystemState.mImageWidth = imageWidth;
        gSystemState.mImageHeight = imageHeight;
        gSystemState.mImageColorCount = 0x8000;
        height = imageHeight;
        if ((layers & 3) == 3 && imageHeight >= 0x180) {
            height >>= 1;
        }
        if (paletteFile == 0) {
            if (!(flags & 2)) {
                SetupImageLayer(layers, 1, imageWidth, height);
            }
        } else {
            if (!(flags & 2)) {
                SetupImageLayer(layers, 0, imageWidth, height);
            }
            tmp = CreateNearestColorTable(paletteFile, layers);
        }
        if (layers & 1) {
            DecodeJpegToLayers(data, layers, tmp);
        }
        if (layers & 2) {
            DecodeJpegToLayers(data, 2, tmp);
        }
        Free(&tmp);
    } else {
        if (magic == 0x6177686d) {
            imageWidth = (data[8] << 8) + data[9];
            imageHeight = (data[10] << 8) + data[11];
            screenHeight = imageHeight;
            count = (data[12] << 8) + data[13];
        } else {
            imageWidth = *(u16 *) (data + 0xc);
            imageHeight = *(u16 *) (data + 0xe);
            screenHeight = imageHeight;
            if (*(u16 *) (data + 0x10) != 0xf) {
                OS_Terminate();
            }
            count = 0;
            indexed = TRUE;
        }
        gSystemState.mImageWidth = imageWidth;
        gSystemState.mImageHeight = imageHeight;
        mode = layers & 3;
        if (mode == 3 && imageHeight >= 0x180) {
            screenHeight = imageHeight >> 1;
        }
        if (count != 0) {
            if (!(flags & 1)) {
                gSystemState.mImageColorCount = 0x100;
                if (!(flags & 2)) {
                    SetupImageLayer(layers, 0, imageWidth, screenHeight);
                }
                pix = UploadPalette(data + 0x20, count, 0, layers);
                DC_StoreRange(pix, imageWidth * imageHeight + 0x320);
                size = imageWidth * screenHeight;
            } else {
                pal = data + 0x20;
                src = pal + count * 3;
                gSystemState.mImageColorCount = 0x8000;
                if (!(flags & 2)) {
                    SetupImageLayer(layers, 1, imageWidth, screenHeight);
                }
                DC_StoreRange(data, imageWidth * imageHeight + 0x320);
                size = imageWidth * screenHeight * 2;
                rgb = Alloc(imageWidth * imageHeight * 2);
                out = rgb;
                for (pixelCount = imageWidth * imageHeight; pixelCount != 0; pixelCount--) {
                    u8 *paletteEntry;
                    u16 *pixelOut = out++;

                    paletteEntry = pal + *src++ * 3;
                    color = (paletteEntry[0] >> 3) | ((paletteEntry[1] >> 3) << 5) | ((paletteEntry[2] >> 3) << 10);
                    *pixelOut = color + 0x8000;
                }
                pix = rgb;
            }
        } else {
            top = (u16 *) (data + 0x12);
            pal = data + 0x20;
            gSystemState.mImageColorCount = 0x8000;
            if (!(flags & 2)) {
                SetupImageLayer(layers, 1, imageWidth, screenHeight);
            }
            DC_StoreRange(data, imageWidth * imageHeight * 3 + 0x20);
            pix = pal;
            if (indexed == 0) {
                out = (u16 *) pal;
                for (i = imageWidth * imageHeight; i != 0; i--) {
                    *out++ = (u16) ((pal[0] >> 3) | ((pal[1] >> 3) << 5) | ((pal[2] >> 3) << 10)) + 0x8000;
                    pal += 3;
                }
            } else {
                bottom = top + imageWidth * (imageHeight - 1);
                pix = (u8 *) top;
                for (i = 0; i < imageHeight / 2; i++) {
                    for (j = 0; j < imageWidth; j++) {
                        u16 bottomPixel = bottom[j];
                        u16 topPixel = top[j];

                        top[j] = bottomPixel + 0x8000;
                        bottom[j] = topPixel + 0x8000;
                    }
                    top += imageWidth;
                    bottom -= imageWidth;
                }
            }
            size = imageWidth * screenHeight * 2;
        }
        switch (mode) {
            case 1:
                CopyImageToLayer(pix, 0x06000000, imageWidth, imageHeight);
                break;
            case 2:
                CopyImageToLayer(pix, 0x06200000, imageWidth, imageHeight);
                break;
            case 3:
                CopyImageToLayer(pix, 0x06000000, imageWidth, screenHeight);
                if (imageHeight < 0x180) {
                    size = 0;
                }
                CopyImageToLayer(pix + size, 0x06200000, imageWidth, screenHeight);
                break;
        }
    }
    Free(&rgb);
}

// JPEG reader state, also used by the asm block decoder DecodeJpegBlock: the count of buffered bits, the read pointer
// (just past the marker of the current segment) and the bit buffer. gArenaLo is the arena start and gPmCallbackInfo
// the sleep callback node the start-up code keeps.
u8 gJpegBitCount;
u32 gJpegBitBuffer;
void *gArenaLo;
u8 *gJpegReadPointer;
PMSleepCallbackInfo gPmCallbackInfo;

// The texture unpack counters, the bank.bin file, the game's shared state, the touch-button
// state and the texture block pool.
TexUnpackStats gTexUnpackStats;
FSFile gBankFile;
SystemState gSystemState;
TouchInput gTouchInput;
TextureBlocks gTextureBlocks;

// Word address of each bank's control register, shared by up to four banks.
const u32 gVramCtrlAddrs[9] = {
    0x04000240, 0x04000240, 0x04000240, 0x04000240, 0x04000244, 0x04000244, 0x04000244, 0x04000248, 0x04000248,
};

// VRAM address of each use, taken when the caller passes -1.
const u32 gVramUseAddrs[13] = {
    0x06800000, 0x00000000, 0x06000000, 0x06400000, 0x00000000, 0x00000000, 0x06200000,
    0x06600000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
};

// Blocks per MCU and quantisation table of each colour component (4:2:0 Y, Cb, Cr).
const u8 gJpegComponentQuantIndices[4] = {0, 1, 1, 0};

const u8 gJpegComponentBlockCounts[4] = {4, 1, 1, 0};

// Low and high bound of each of the four microphone bands. Defined here for the .rodata layout: the compiler sorts
// a file's constants by size, and equal sizes by definition order. Next to the microphone code or in address order,
// gLayerWidths or gJpegComponentBlockCounts would move.
const u16 gMicBandRanges[8] = {90, 150, 150, 200, 200, 300, 300, 400};

const u8 gVramCtrlBitOffsets[9] = {0, 8, 16, 24, 0, 8, 16, 0, 8};

// Zigzag order of the 64 coefficients of a block.
const u8 gJpegZigzagOrder[64] = {
    0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33, 40, 48,
    41, 34, 27, 20, 13, 6,  7,  14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23,
    30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63,
};

// Inverse DCT scale factors (4.12 fixed point) applied to the quantisation tables.
const u16 gJpegQuantScales[64] = {
    0x4000, 0x58c5, 0x539f, 0x4b42, 0x4000, 0x3249, 0x22a3, 0x11a8, 0x58c5, 0x7b21, 0x73fc, 0x6862, 0x58c5,
    0x45bf, 0x300b, 0x187e, 0x539f, 0x73fc, 0x6d41, 0x6254, 0x539f, 0x41b3, 0x2d41, 0x1712, 0x4b42, 0x6862,
    0x6254, 0x587e, 0x4b42, 0x3b21, 0x28ba, 0x14c3, 0x4000, 0x58c5, 0x539f, 0x4b42, 0x4000, 0x3249, 0x22a3,
    0x11a8, 0x3249, 0x45bf, 0x41b3, 0x3b21, 0x3249, 0x2782, 0x1b37, 0x0de0, 0x22a3, 0x300b, 0x2d41, 0x28ba,
    0x22a3, 0x1b37, 0x12bf, 0x098e, 0x11a8, 0x187e, 0x1712, 0x14c3, 0x11a8, 0x0de0, 0x098e, 0x04df,
};

// Hash steps of the graphics pools and the file cache: 1 and the odd primes up to 719.
const u16 gHashSteps[128] = {
    1,   3,   5,   7,   11,  13,  17,  19,  23,  29,  31,  37,  41,  43,  47,  53,  59,  61,  67,  71,  73,  79,
    83,  89,  97,  101, 103, 107, 109, 113, 127, 131, 137, 139, 149, 151, 157, 163, 167, 173, 179, 181, 191, 193,
    197, 199, 211, 223, 227, 229, 233, 239, 241, 251, 257, 263, 269, 271, 277, 281, 283, 293, 307, 311, 313, 317,
    331, 337, 347, 349, 353, 359, 367, 373, 379, 383, 389, 397, 401, 409, 419, 421, 431, 433, 439, 443, 449, 457,
    461, 463, 467, 479, 487, 491, 499, 503, 509, 521, 523, 541, 547, 557, 563, 569, 571, 577, 587, 593, 599, 601,
    607, 613, 617, 619, 631, 641, 643, 647, 653, 659, 661, 673, 677, 683, 691, 701, 709, 719,
};

// VRAM bank records, each bank's LCDC record first; a record with size 0 ends the table.
const VramBankRecord gVramBankRecords[] = {
    {0, 128, 0, 0, 0x06800000, 0, 0},  {0, 128, 2, 0, 0x06000000, 1, 0},  {0, 128, 2, 0, 0x06020000, 1, 1},
    {0, 128, 2, 0, 0x06040000, 1, 2},  {0, 128, 2, 0, 0x06060000, 1, 3},  {0, 128, 3, 0, 0x06400000, 2, 0},
    {0, 128, 3, 0, 0x06420000, 2, 1},  {0, 128, 10, 0, 0x00000000, 3, 0}, {0, 128, 10, 0, 0x00020000, 3, 1},
    {0, 128, 10, 0, 0x00040000, 3, 2}, {0, 128, 10, 0, 0x00060000, 3, 3}, {1, 128, 0, 0, 0x06820000, 0, 0},
    {1, 128, 2, 0, 0x06000000, 1, 0},  {1, 128, 2, 0, 0x06020000, 1, 1},  {1, 128, 2, 0, 0x06040000, 1, 2},
    {1, 128, 2, 0, 0x06060000, 1, 3},  {1, 128, 3, 0, 0x06400000, 2, 0},  {1, 128, 3, 0, 0x06420000, 2, 1},
    {1, 128, 10, 0, 0x00000000, 3, 0}, {1, 128, 10, 0, 0x00020000, 3, 1}, {1, 128, 10, 0, 0x00040000, 3, 2},
    {1, 128, 10, 0, 0x00060000, 3, 3}, {2, 128, 0, 0, 0x06840000, 0, 0},  {2, 128, 2, 0, 0x06000000, 1, 0},
    {2, 128, 2, 0, 0x06020000, 1, 1},  {2, 128, 2, 0, 0x06040000, 1, 2},  {2, 128, 2, 0, 0x06060000, 1, 3},
    {2, 128, 1, 0, 0x06000000, 2, 0},  {2, 128, 1, 0, 0x06020000, 2, 1},  {2, 128, 10, 0, 0x00000000, 3, 0},
    {2, 128, 10, 0, 0x00020000, 3, 1}, {2, 128, 10, 0, 0x00040000, 3, 2}, {2, 128, 10, 0, 0x00060000, 3, 3},
    {2, 128, 6, 0, 0x06200000, 4, 0},  {3, 128, 0, 0, 0x06860000, 0, 0},  {3, 128, 2, 0, 0x06000000, 1, 0},
    {3, 128, 2, 0, 0x06020000, 1, 1},  {3, 128, 2, 0, 0x06040000, 1, 2},  {3, 128, 2, 0, 0x06060000, 1, 3},
    {3, 128, 1, 0, 0x06000000, 2, 0},  {3, 128, 1, 0, 0x06020000, 2, 1},  {3, 128, 10, 0, 0x00000000, 3, 0},
    {3, 128, 10, 0, 0x00020000, 3, 1}, {3, 128, 10, 0, 0x00040000, 3, 2}, {3, 128, 10, 0, 0x00060000, 3, 3},
    {3, 128, 7, 0, 0x06600000, 4, 0},  {4, 64, 0, 0, 0x06880000, 0, 0},   {4, 64, 2, 0, 0x06000000, 1, 0},
    {4, 64, 3, 0, 0x06400000, 2, 0},   {4, 64, 11, 0, 0x00000000, 3, 0},  {4, 32, 12, 0, 0x00000000, 4, 0},
    {5, 16, 0, 0, 0x06890000, 0, 0},   {5, 16, 2, 0, 0x06000000, 1, 0},   {5, 16, 2, 0, 0x06004000, 1, 1},
    {5, 16, 2, 0, 0x06010000, 1, 2},   {5, 16, 2, 0, 0x06014000, 1, 3},   {5, 16, 3, 0, 0x06400000, 2, 0},
    {5, 16, 3, 0, 0x06404000, 2, 1},   {5, 16, 3, 0, 0x06410000, 2, 2},   {5, 16, 3, 0, 0x06414000, 2, 3},
    {5, 16, 11, 0, 0x00000000, 3, 0},  {5, 16, 11, 0, 0x00010000, 3, 1},  {5, 16, 11, 0, 0x00014000, 3, 2},
    {5, 16, 11, 0, 0x00018000, 3, 3},  {5, 16, 12, 0, 0x00000000, 4, 1},  {5, 16, 5, 0, 0x00000000, 5, 0},
    {6, 16, 0, 0, 0x06894000, 0, 0},   {6, 16, 2, 0, 0x06000000, 1, 0},   {6, 16, 2, 0, 0x06004000, 1, 1},
    {6, 16, 2, 0, 0x06010000, 1, 2},   {6, 16, 2, 0, 0x06014000, 1, 3},   {6, 16, 3, 0, 0x06400000, 2, 0},
    {6, 16, 3, 0, 0x06404000, 2, 1},   {6, 16, 3, 0, 0x06410000, 2, 2},   {6, 16, 3, 0, 0x06414000, 2, 3},
    {6, 16, 11, 0, 0x00000000, 3, 0},  {6, 16, 11, 0, 0x00010000, 3, 1},  {6, 16, 11, 0, 0x00014000, 3, 2},
    {6, 16, 11, 0, 0x00018000, 3, 3},  {6, 16, 12, 0, 0x00000000, 4, 1},  {6, 16, 5, 0, 0x00000000, 5, 0},
    {7, 32, 0, 0, 0x06898000, 0, 0},   {7, 32, 6, 0, 0x06200000, 1, 0},   {8, 16, 0, 0, 0x068a0000, 0, 0},
    {8, 16, 6, 0, 0x06208000, 1, 0},   {8, 16, 7, 0, 0x06600000, 2, 0},   {8, 16, 9, 0, 0x00000000, 3, 0},
    {0, 0, 0, 0, 0x00000000, 0, 0},
};

#pragma thumb off
// Returns the address after the segment at the read pointer; its length is in its first two bytes.
u8 *GetNextJpegSegment(void) {
    u8 *readPointer = gJpegReadPointer;

    return readPointer + (readPointer[0] << 8) + readPointer[1] + 2;
}

// Inverse DCT of one 8x8 block: dequantised columns into an s16 workspace, then rows through the clamp table.
void ComputeInverseDctBlock(s16 *in, s16 *quant, u8 *out, u8 *clamp) {
    s16 work[64];
    s16 *ws = work;
    int line;
    int a0, a1, a2, a3;
    int b0, b1, b2, b3;
    int evenPart0, evenPart1, evenPart2, evenPart3;
    int oddSharedTerm, c10, c11, c12, evenSecondSum;

    for (line = 8; line > 0; line--) {
        if ((in[8] || in[16] || in[24] || in[32] || in[40] || in[48] || in[56]) == 0) {
            ws[0] = ws[8] = ws[16] = ws[24] = ws[32] = ws[40] = ws[48] = ws[56] = in[0] * quant[0];
            in++;
            quant++;
            ws++;
            continue;
        }
        a0 = in[0] * quant[0];
        a1 = in[16] * quant[16];
        a2 = in[32] * quant[32];
        a3 = in[48] * quant[48];
        c10 = a0 + a2;
        c11 = a0 - a2;
        evenSecondSum = a1 + a3;
        c12 = (((a1 - a3) * 362) >> 8) - evenSecondSum;
        evenPart0 = c10 + evenSecondSum;
        evenPart3 = c10 - evenSecondSum;
        evenPart1 = c11 + c12;
        evenPart2 = c11 - c12;

        b0 = in[8] * quant[8];
        b1 = in[24] * quant[24];
        b2 = in[40] * quant[40];
        b3 = in[56] * quant[56];
        a0 = b2 + b1;
        a1 = b2 - b1;
        a2 = b0 + b3;
        a3 = b0 - b3;
        b3 = a2 + a0;
        c11 = ((a2 - a0) * 362) >> 8;
        oddSharedTerm = ((a1 + a3) * 473) >> 8;
        c10 = ((a3 * 277) >> 8) - oddSharedTerm;
        c12 = ((a1 * -669) >> 8) + oddSharedTerm;
        b2 = c12 - b3;
        b1 = c11 - b2;
        b0 = c10 + b1;

        ws[0] = evenPart0 + b3;
        ws[56] = evenPart0 - b3;
        ws[8] = evenPart1 + b2;
        ws[48] = evenPart1 - b2;
        ws[16] = evenPart2 + b1;
        ws[40] = evenPart2 - b1;
        ws[32] = evenPart3 + b0;
        ws[24] = evenPart3 - b0;
        in++;
        quant++;
        ws++;
    }

    ws = work;
    for (line = 0; line < 8; line++) {
        c10 = ws[0] + ws[4];
        c11 = ws[0] - ws[4];
        evenSecondSum = ws[2] + ws[6];
        c12 = (((ws[2] - ws[6]) * 362) >> 8) - evenSecondSum;
        evenPart0 = c10 + evenSecondSum;
        evenPart3 = c10 - evenSecondSum;
        evenPart1 = c11 + c12;
        evenPart2 = c11 - c12;

        a0 = ws[5] + ws[3];
        a1 = ws[5] - ws[3];
        a2 = ws[1] + ws[7];
        a3 = ws[1] - ws[7];
        b3 = a2 + a0;
        c11 = ((a2 - a0) * 362) >> 8;
        oddSharedTerm = ((a1 + a3) * 473) >> 8;
        c10 = ((a3 * 277) >> 8) - oddSharedTerm;
        c12 = ((a1 * -669) >> 8) + oddSharedTerm;
        b2 = c12 - b3;
        b1 = c11 - b2;
        b0 = c10 + b1;

        out[0] = clamp[(evenPart0 + b3) >> 5];
        out[7] = clamp[(evenPart0 - b3) >> 5];
        out[1] = clamp[(evenPart1 + b2) >> 5];
        out[6] = clamp[(evenPart1 - b2) >> 5];
        out[2] = clamp[(evenPart2 + b1) >> 5];
        out[5] = clamp[(evenPart2 - b1) >> 5];
        out[4] = clamp[(evenPart3 + b0) >> 5];
        out[3] = clamp[(evenPart3 - b0) >> 5];
        ws += 8;
        out += 8;
    }
}

// Walks the segments to the one marked 0xc0 and stores the width and height it holds.
void GetJpegSize(u8 *data, u32 *width, u32 *height) {
    data += 4;
    while (data[-1] != 0xc0) {
        data += (data[0] << 8) + data[1] + 2;
    }
    *height = (data[3] << 8) + data[4];
    *width = (data[5] << 8) + data[6];
}

// Decodes a JPEG 16 lines at a time into `layers` (through `lut`); a height over 192 stops it unless layer 1 is set.
void DecodeJpegToLayers(u8 *data, int layers, void *lut) {
    s16 quant[2][64];
    u8 bits[4][32];
    u8 huffval[4][256];
    u8 valptr[4][32];
    s16 maxcode[4][32];
    u16 mincode[4][32];
    s16 dc[3];
    u8 *buf;
    s16 *block;
    u16 *out;
    u8 *mcu;
    u8 *huffsize;
    u16 *huffcode;
    u16 height;
    u32 row;
    u16 width;
    u32 ncomp;
    u32 x;
    u32 component;
    u32 index;
    u32 i;
    u32 codeLength;
    u32 k;
    u32 total;
    u32 table;
    u32 code;
    u32 si;
    u8 *cursor;

    ncomp = 0;
    height = 0;
    width = 0;
    gJpegReadPointer = data + 4;
    huffsize = Alloc(0x300);
    buf = huffsize;
    huffcode = (u16 *) (buf + 0x100);
    block = Alloc(0x80);
    while (gJpegReadPointer[-1] != 0xda) {
        switch (gJpegReadPointer[-1]) {
            case 0xdb:
                cursor = gJpegReadPointer;
                total = cursor[1] + (cursor[0] << 8);
                cursor += 2;
                total -= 2;
                while (total != 0) {
                    table = *cursor;
                    cursor++;
                    for (index = 0; index < 64; index++) {
                        quant[table][gJpegZigzagOrder[index]] = *cursor++;
                    }
                    total -= 65;
                }
                break;
            case 0xc4:
                cursor = gJpegReadPointer;
                x = cursor[1] + (cursor[0] << 8);
                cursor += 2;
                x -= 2;
                while (x != 0) {
                    si = *cursor++;
                    total = 0;
                    table = (si & 1) + (si >> 3);
                    for (codeLength = 1; codeLength <= 16; codeLength++) {
                        bits[table][codeLength] = *cursor++;
                        total += bits[table][codeLength];
                    }
                    for (index = 0; index < total; index++) {
                        huffval[table][index] = *cursor++;
                    }
                    x -= total + 17;
                    k = 0;
                    for (si = 1; si <= 16; si++) {
                        // codeLength is reused here: the number of codes of length si.
                        codeLength = bits[table][si];
                        while (codeLength--) {
                            huffsize[k++] = si;
                        }
                    }
                    huffsize[k] = 0;
                    code = 0;
                    si = huffsize[0];
                    k = 0;
                    while (huffsize[k] != 0) {
                        while (huffsize[k] == si) {
                            huffcode[k] = code;
                            k++;
                            code++;
                        }
                        code <<= 1;
                        si++;
                    }
                    k = 0;
                    for (codeLength = 1; codeLength <= 16; codeLength++) {
                        if (bits[table][codeLength] != 0) {
                            valptr[table][codeLength] = k;
                            mincode[table][codeLength] = huffcode[k];
                            k += bits[table][codeLength] - 1;
                            maxcode[table][codeLength] = huffcode[k];
                            k++;
                        } else {
                            maxcode[table][codeLength] = -1;
                        }
                    }
                }
                break;
            case 0xc0:
                height = (gJpegReadPointer[3] << 8) + gJpegReadPointer[4];
                if (height > 192 && !(layers & 1)) {
                    goto end;
                }
                width = (gJpegReadPointer[5] << 8) + gJpegReadPointer[6];
                ncomp = gJpegReadPointer[7];
                break;
        }
        gJpegReadPointer = GetNextJpegSegment();
    }
    out = Alloc(0x4000);
    if (width > 0x200) {
        OS_Terminate();
    }
    for (table = 0; table < (ncomp == 1 ? 1 : 2); table++) {
        for (k = 0; k < 64; k++) {
            quant[table][k] = (quant[table][k] * gJpegQuantScales[k]) >> 12;
        }
    }
    mcu = Alloc(0x1c0);
    for (i = 0; i < 0x100; i++) {
        buf[i] = 0;
        buf[i + 0x100] = i;
        buf[i + 0x200] = 0xff;
    }
    gJpegReadPointer += gJpegReadPointer[1];
    gJpegBitCount = 0;
    gJpegBitBuffer = 0;
    dc[0] = dc[1] = dc[2] = 0;
    for (row = 0; row < height; row += 16) {
        for (x = 0; x < width; x += 16) {
            u8 *dst = mcu;

            for (component = 0; component < ncomp; component++) {
                for (index = 0; index < gJpegComponentBlockCounts[component]; index++) {
                    DecodeJpegBlock(block, component, maxcode[0], valptr[0], mincode[0], huffval[0], dc,
                                    gJpegZigzagOrder);
                    ComputeInverseDctBlock(block, quant[gJpegComponentQuantIndices[component]], dst, buf + 0x180);
                    dst += 64;
                }
            }
            ConvertJpegBlocksToColor(mcu, out + x, buf + 0x100);
        }
        DC_StoreAll();
        CopyStripToLayers(out, layers, row, width, height, lut);
    }
end:
    Free(&out);
    Free(&mcu);
    Free(&buf);
    Free(&block);
}
#pragma thumb on

void ResetVramBanks(void) {
    u32 i;

    for (i = 0; i < 9; i++) {
        gSystemState.mVramBankRecordIndex[i] = 0xff;
        *(vu8 *) (gVramCtrlAddrs[i] + (gVramCtrlBitOffsets[i] / 8)) = 0;
    }
    gSystemState.mVramBanksChanged = TRUE;
    gSystemState.mImageIds[0] = gSystemState.mImageIds[1] = IMAGE_ID_NONE;
}

void FreeVramBanks(int type) {
    u32 i;

    if (type == 2) {
        gSystemState.mImageIds[0] = IMAGE_ID_NONE;
    } else if (type == 6) {
        gSystemState.mImageIds[1] = IMAGE_ID_NONE;
    }
    for (i = 0; i < 9; i++) {
        if (gSystemState.mVramBankRecordIndex[i] != 0xff &&
            type == gVramBankRecords[gSystemState.mVramBankRecordIndex[i]].mUse) {
            *(vu8 *) (gVramCtrlAddrs[i] + (gVramCtrlBitOffsets[i] / 8)) = 0;
            gSystemState.mVramBankRecordIndex[i] = 0xff;
        }
    }
    gSystemState.mVramBanksChanged = TRUE;
}

void ReallocVramBanks(int type, int size, int addr) {
    if (type == VRAM_USE_TEX_GROUP) {
        gSystemState.mTexVramGroup.mSize16Kb = 0;
    } else if (type == VRAM_USE_PLTT_GROUP) {
        gSystemState.mPlttVramGroup.mSize16Kb = 0;
    }
    FreeVramBanks(type);
    AllocVramBanks(type, size, addr);
}

void AllocVramBanks(int type, u32 size, u32 addr) {
    int i;
    const VramBankRecord *rec;
    u32 bank;
    u32 bankCount;
    s32 used = 0;
    u32 headIndex;
    int cur;
    u32 best;
    u32 kb;
    s32 bestRem;
    u32 bestN;
    u32 bestList0;
    s32 rem[5];
    u32 bestList1;
    int bestList2;
    int bestList3;
    u32 recordIndex;
    u32 list[5];
    u32 bestList4;
    u32 addrs[5];

    if (addr == -1) {
        addr = gVramUseAddrs[type];
    }
    for (i = 0; i < 9; i++) {
        if (gSystemState.mVramBankRecordIndex[i] != 0xff) {
            used |= 1 << i;
        }
    }
    i = 0;
    best = -1;
    for (; gVramBankRecords[i].mSizeKb != 0; i++) {
        if (type == gVramBankRecords[i].mUse && !((1 << gVramBankRecords[i].mBank) & used) &&
            addr == gVramBankRecords[i].mAddr && gVramBankRecords[i].mSizeKb >= size) {
            if (best == -1 || gVramBankRecords[i].mSizeKb < gVramBankRecords[best].mSizeKb) {
                best = i;
            }
        }
    }
    if (best != -1 && size == gVramBankRecords[best].mSizeKb) {
        bankCount = 1;
        list[1] = best;
    } else {
        addrs[0] = addr;
        rem[0] = size;
        list[0] = 0xff;
        bankCount = 0;
        recordIndex = 0;
        bestRem = 0x7fffffff;
        bestN = 0;
        for (;;) {
            for (; rec = &gVramBankRecords[recordIndex], gVramBankRecords[recordIndex].mSizeKb != 0; recordIndex++) {
                if (type == rec->mUse) {
                    u32 bit = 1 << rec->mBank;

                    if (!(used & bit) && rec->mAddr == addrs[bankCount]) {
                        cur = rem[bankCount];
                        rem[bankCount + 1] = cur - rec->mSizeKb;
                        addrs[bankCount + 1] = rec->mAddr + (rec->mSizeKb << 10);
                        list[bankCount + 1] = recordIndex;
                        bankCount++;
                        used |= bit;
                        if (rem[bankCount] < 0 && -rem[bankCount] < bestRem) {
                            bestRem = -rem[bankCount];
                            bestList0 = list[0];
                            bestN = bankCount;
                            bestList1 = list[1];
                            bestList2 = list[2];
                            bestList3 = list[3];
                            bestList4 = list[4];
                        }
                        if (rem[bankCount] == 0 || bankCount >= 4) {
                            break;
                        }
                    }
                }
            }
            if (bankCount == 0) {
                if (best != -1) {
                    list[1] = best;
                    bankCount = 1;
                }
                break;
            }
            if (rem[bankCount] == 0) {
                break;
            }
            recordIndex = list[bankCount--];
            used &= ~(1 << gVramBankRecords[recordIndex].mBank);
            recordIndex++;
        }
    }
    if (bankCount == 0) {
        list[0] = bestList0;
        bankCount = bestN;
        list[1] = bestList1;
        list[2] = bestList2;
        list[3] = bestList3;
        list[4] = bestList4;
    }
    if (bankCount == 0) {
        OS_Terminate();
    }
    while (bankCount != 0) {
        recordIndex = list[bankCount--];
        for (headIndex = recordIndex; gVramBankRecords[headIndex].mUse != VRAM_USE_LCDC; headIndex--) {
        }
        bank = gVramBankRecords[recordIndex].mBank;
        *(vu8 *) (gVramCtrlAddrs[bank] + gVramCtrlBitOffsets[bank] / 8) = 0x80;
        kb = gVramBankRecords[headIndex].mSizeKb;
        MI_DmaFill32(3, (void *) gVramBankRecords[headIndex].mAddr, 0, kb << 10);
        *(vu8 *) (gVramCtrlAddrs[bank] + gVramCtrlBitOffsets[bank] / 8) =
            (gVramBankRecords[recordIndex].mOfs << 3) + 0x80 + gVramBankRecords[recordIndex].mMst;
        gSystemState.mVramBankRecordIndex[bank] = recordIndex;
        if (type == VRAM_USE_TEX_GROUP) {
            gSystemState.mTexVramGroup.mSize16Kb += kb >> 4;
        } else if (type == VRAM_USE_PLTT_GROUP) {
            gSystemState.mPlttVramGroup.mSize16Kb += kb >> 4;
        }
    }
    gSystemState.mVramBanksChanged = TRUE;
}

#pragma thumb off
u16 ColorDistanceSquared(u8 (*pal)[3], int red, int green, int blue, int index) {
    int blueDiff = pal[index][2] - blue;
    int greenDiff = pal[index][1] - green;
    int redDiff = pal[index][0] - red;

    return blueDiff * blueDiff + greenDiff * greenDiff + redDiff * redDiff;
}

void *CreateNearestColorTable(int id, int layers) {
    u8 *cube;
    u32 red;
    u32 green;
    u16 distanceSquared;
    u32 blue;
    u8 *paletteEntry;
    u32 idx;
    u32 head;
    u32 tail;
    u8 *redLowCell;
    u8 *redHighCell;
    u8 *greenLowCell;
    u8 *greenHighCell;
    u8 *blueLowCell;
    u8 *blueHighCell;
    u8 *src;
    u8(*pal)[3];
    int cell;
    u32 i;
    u16 *dist;
    ColorQueueEntry *queue;

    src = FindOrLoadCachedFile(id);
    pal = Alloc(0x300);
    cube = Alloc(0x8000);
    dist = Alloc(0x10000);
    queue = Alloc(0x8000);
    tail = 0;
    head = 0;
    UploadPalette(src, 0x100, 0, layers);
    MIi_CpuClear16(0xffff, dist, 0x10000);
    for (i = 0; i < 0x100; i++) {
        paletteEntry = pal[i];
        paletteEntry[0] = src[0] >> 3;
        paletteEntry[1] = src[1] >> 3;
        paletteEntry[2] = src[2] >> 3;
        src += 3;
        queue[tail].mRed = paletteEntry[0];
        queue[tail].mGreen = paletteEntry[1];
        queue[tail].mBlue = paletteEntry[2];
        queue[tail++].mPaletteIndex = i;
        cube[paletteEntry[0] + ((paletteEntry[2] << 10) + (paletteEntry[1] << 5))] = i;
        dist[paletteEntry[0] + ((paletteEntry[2] << 10) + (paletteEntry[1] << 5))] = 0;
    }
    while (head != tail) {
        red = queue[head].mRed;
        green = queue[head].mGreen;
        blue = queue[head].mBlue;
        idx = queue[head].mPaletteIndex;
        head = (head + 1) & 0x1fff;
        cell = red + ((blue << 10) + (green << 5));
        // Offers entry idx to each neighbouring cell. A cell takes it if it is nearer to the cell's colour than the
        // cell's current entry, and then joins the queue.
        if (red != 0) {
            redLowCell = cube + cell - 1;
            if (idx != *redLowCell) {
                distanceSquared = ColorDistanceSquared(pal, red - 1, green, blue, idx);
                if (dist[cell - 1] > distanceSquared) {
                    *redLowCell = idx;
                    dist[cell - 1] = distanceSquared;
                    queue[tail].mRed = red - 1;
                    queue[tail].mGreen = green;
                    queue[tail].mBlue = blue;
                    queue[tail].mPaletteIndex = idx;
                    tail = (tail + 1) & 0x1fff;
                }
            }
        }
        if (red < 31) {
            redHighCell = cube + cell;
            if (idx != redHighCell[1]) {
                distanceSquared = ColorDistanceSquared(pal, red + 1, green, blue, idx);
                if (dist[cell + 1] > distanceSquared) {
                    redHighCell[1] = idx;
                    dist[cell + 1] = distanceSquared;
                    queue[tail].mRed = red + 1;
                    queue[tail].mGreen = green;
                    queue[tail].mBlue = blue;
                    queue[tail].mPaletteIndex = idx;
                    tail = (tail + 1) & 0x1fff;
                }
            }
        }
        if (green != 0) {
            greenLowCell = cube + cell - 32;
            if (idx != *greenLowCell) {
                distanceSquared = ColorDistanceSquared(pal, red, green - 1, blue, idx);
                if (dist[cell - 32] > distanceSquared) {
                    *greenLowCell = idx;
                    dist[cell - 32] = distanceSquared;
                    queue[tail].mRed = red;
                    queue[tail].mGreen = green - 1;
                    queue[tail].mBlue = blue;
                    queue[tail].mPaletteIndex = idx;
                    tail = (tail + 1) & 0x1fff;
                }
            }
        }
        if (green < 31) {
            greenHighCell = cube + cell;
            if (idx != greenHighCell[32]) {
                distanceSquared = ColorDistanceSquared(pal, red, green + 1, blue, idx);
                if (dist[cell + 32] > distanceSquared) {
                    greenHighCell[32] = idx;
                    dist[cell + 32] = distanceSquared;
                    queue[tail].mRed = red;
                    queue[tail].mGreen = green + 1;
                    queue[tail].mBlue = blue;
                    queue[tail].mPaletteIndex = idx;
                    tail = (tail + 1) & 0x1fff;
                }
            }
        }
        if (blue != 0) {
            blueLowCell = cube + cell - 0x400;
            if (idx != *blueLowCell) {
                distanceSquared = ColorDistanceSquared(pal, red, green, blue - 1, idx);
                if (dist[cell - 0x400] > distanceSquared) {
                    *blueLowCell = idx;
                    dist[cell - 0x400] = distanceSquared;
                    queue[tail].mRed = red;
                    queue[tail].mGreen = green;
                    queue[tail].mBlue = blue - 1;
                    queue[tail].mPaletteIndex = idx;
                    tail = (tail + 1) & 0x1fff;
                }
            }
        }
        if (blue < 31) {
            blueHighCell = cube + cell;
            if (idx != blueHighCell[0x400]) {
                distanceSquared = ColorDistanceSquared(pal, red, green, blue + 1, idx);
                if (dist[cell + 0x400] > distanceSquared) {
                    blueHighCell[0x400] = idx;
                    dist[cell + 0x400] = distanceSquared;
                    queue[tail].mRed = red;
                    queue[tail].mGreen = green;
                    queue[tail].mBlue = blue + 1;
                    queue[tail].mPaletteIndex = idx;
                    tail = (tail + 1) & 0x1fff;
                }
            }
        }
    }
    Free(&pal);
    Free(&dist);
    Free(&queue);
    return cube;
}
#pragma thumb on

void SetupImageLayer(int layers, int colorMode, u32 width, u32 height) {
    u32 cls = 0;
    u32 size = gLayerWidths[0];
    u32 rows;
    if (width > gLayerWidths[0] || height > gLayerHeights[0]) {
        cls = 1;
        size = gLayerWidths[1];
        if (width > gLayerWidths[1] || height > gLayerHeights[1]) {
            cls = 2;
            size = gLayerWidths[2];
            if (width > gLayerWidths[2] || height > gLayerHeights[2]) {
                cls = 3;
            }
        }
    }
    rows = (size * height) >> 10;
    if (layers & 1) {
        reg_GX_DISPCNT =
            (gTextureBlocks.mLayers[0].mHasChainTable << 31) + (gTextureBlocks.mLayers[0].mUnitShift << 20) + 0x11833;
        gSystemState.mUnk_474[0] &= ~4;
        gSystemState.mBg3X = 0;
        gSystemState.mBg3Y = 0;
        gSystemState.mBg3Pa = 0x100;
        gSystemState.mBg3Pd = 0x100;
        reg_G2_BG3PA = 0x100;
        reg_G2_BG3PD = 0x100;
        reg_G2_BG3PB = 0;
        reg_G2_BG3PC = 0;
        reg_G2_BG3X = 0;
        reg_G2_BG3Y = 0;
        switch (colorMode) {
            case 0:
                ReallocVramBanks(VRAM_USE_IMAGE_LAYER1, rows, -1);
                reg_G2_BG3CNT = (cls << 14) + 0x80;
                break;
            case 1:
                ReallocVramBanks(VRAM_USE_IMAGE_LAYER1, rows * 2, -1);
                reg_G2_BG3CNT = (cls << 14) + 0x84;
                break;
            default:
                OS_Terminate();
                break;
        }
        MIi_CpuClear16(0, (void *) 0x05000000, 0x200);
    }
    if (layers & 2) {
        reg_GXS_DB_DISPCNT =
            (gTextureBlocks.mLayers[1].mHasChainTable << 31) + (gTextureBlocks.mLayers[1].mUnitShift << 20) + 0x11813;
        gSystemState.mUnk_474[0] &= ~8;
        gSystemState.mSubBg3X = 0;
        gSystemState.mSubBg3Y = 0;
        reg_G2S_DB_BG3PA = 0x100;
        reg_G2S_DB_BG3PD = 0x100;
        reg_G2S_DB_BG3PB = 0;
        reg_G2S_DB_BG3PC = 0;
        reg_G2S_DB_BG3X = 0;
        reg_G2S_DB_BG3Y = 0;
        switch (colorMode) {
            case 0:
                ReallocVramBanks(VRAM_USE_IMAGE_LAYER2, rows, -1);
                reg_G2S_DB_BG3CNT = (cls << 14) + 0x80;
                break;
            case 1:
                ReallocVramBanks(VRAM_USE_IMAGE_LAYER2, rows * 2, -1);
                reg_G2S_DB_BG3CNT = (cls << 14) + 0x84;
                break;
        }
        MIi_CpuClear16(0, (void *) 0x05000400, 0x200);
    }
}

u8 *UploadPalette(u8 *palette, u32 count, int firstIndex, int layers) {
    u8 *start = palette;
    u32 i;
    u16 *dst;
    u8 red;
    u8 green;
    u8 blue;

    if (layers & 1) {
        dst = (u16 *) 0x05000000 + firstIndex;
        for (i = 0; i < count; i++) {
            red = palette[0] >> 3;
            green = palette[1] >> 3;
            blue = palette[2] >> 3;
            *dst = red + (green << 5) + (blue << 10);
            dst++;
            palette += 3;
        }
    }
    if (layers & 2) {
        palette = start;
        dst = (u16 *) 0x05000400 + firstIndex;
        for (i = 0; i < count; i++) {
            red = palette[0] >> 3;
            green = palette[1] >> 3;
            blue = palette[2] >> 3;
            *dst = red + (green << 5) + (blue << 10);
            dst++;
            palette += 3;
        }
    }
    return palette;
}

// The unused array's initializer is what sits in .rodata just before the register table (01 01 00 00).
void UpdateFade(void) {
    u8 unused[2] = {1, 1};
    vu16 *regs[2] = {&reg_GX_MASTER_BRIGHT, &reg_GXS_DB_MASTER_BRIGHT};
    int i;

    for (i = 0; i < 2; i++) {
        if (gSystemState.mFadeState[i] == FADE_STATE_TO_CLEAR) {
            u32 level = *regs[i] & 0x1f;
            if (level != 0) {
                *regs[i] = 0x8000 | (level - 1);
            } else {
                *regs[i] = 0;
                gSystemState.mFadeState[i] = FADE_STATE_CLEAR;
            }
        } else if (gSystemState.mFadeState[i] == FADE_STATE_TO_FADED) {
            u32 level = *regs[i] & 0x1f;
            if (level < 0x10) {
                *regs[i] = 0x8000 | (level + 1);
            } else {
                *regs[i] = 0x8011;
                gSystemState.mFadeState[i] = FADE_STATE_FADED;
            }
        }
    }
}

// Shows `image` on both screens with an animated sprite until a release or a timeout, then fades both; frames count
// only once UpdateSystem's automatic fade to clear (mFlags 0x20000) has cleared both screens.
void RunImageWithSprite(int paletteFile, int tableFile, int blockFile, u16 image, u16 sprite) {
    int phase = 0;
    int touched = FALSE;
    u32 frames = 0;
    u32 step = 0;

    SetFaded(3);
    LoadImage(image, 3);
    ReleaseTextureLayers();
    SetupTextureLayer(tableFile, blockFile, paletteFile, 0, 1);
    SetLcdSwap(1);
    while (UpdateWaitForReleaseOrTimeout(&frames, &touched, 0x3c, 0x78, 3) == 0) {
        if (phase == 0) {
            if ((gSystemState.mElapsedFrames & 3) == 0) {
                step++;
                if (step == 10) {
                    phase = 1;
                }
            }
        } else {
            step++;
            if (step >= 0x19) {
                step = 10;
            }
        }
        UpdateSystemAndWait();
        DrawSprite(sprite + step, 0x2c, 0x5d, 0, 1);
    }
    gSystemState.mFlags |= 0x40000;
    FadeAndWait(3);
    gSystemState.mFlags &= ~0x40000;
}

BOOL IsFadeState(int layers, int state) {
    if ((layers & 1) && gSystemState.mFadeState[0] != state) {
        return FALSE;
    }
    if ((layers & 2) && gSystemState.mFadeState[1] != state) {
        return FALSE;
    }
    return TRUE;
}

BOOL TestBits(int value, int mask) {
    if (value & mask) {
        return TRUE;
    }
    return FALSE;
}

void StartFade(int layers) {
    if (TestBits(layers, 1) == TRUE) {
        gSystemState.mFadeState[0] = FADE_STATE_TO_FADED;
    }
    if (TestBits(layers, 2) == TRUE) {
        gSystemState.mFadeState[1] = FADE_STATE_TO_FADED;
    }
}

void StartFadeClear(int layers) {
    if (TestBits(layers, 1) == TRUE) {
        if (gSystemState.mFadeState[0] != FADE_STATE_CLEAR) {
            gSystemState.mFadeState[0] = FADE_STATE_TO_CLEAR;
        }
    }
    if (TestBits(layers, 2) == TRUE) {
        if (gSystemState.mFadeState[1] != FADE_STATE_CLEAR) {
            gSystemState.mFadeState[1] = FADE_STATE_TO_CLEAR;
        }
    }
}

void FadeClearAndWait(int layers) {
    StartFadeClear(layers);
    while (IsFadeState(layers, FADE_STATE_CLEAR) != TRUE) {
        UpdateSystemAndWait();
    }
}

void FadeAndWait(int layers) {
    while (IsFadeState(layers, FADE_STATE_FADED) != TRUE) {
        StartFade(layers);
        UpdateSystemAndWait();
    }
}

void SetFaded(int layers) {
    if (TestBits(layers, 1) == TRUE) {
        gSystemState.mFadeState[0] = FADE_STATE_FADED;
        reg_GX_MASTER_BRIGHT = 0x8011;
        ResetOam(1);
    }
    if (TestBits(layers, 2) == TRUE) {
        gSystemState.mFadeState[1] = FADE_STATE_FADED;
        reg_GXS_DB_MASTER_BRIGHT = 0x8011;
        ResetOam(2);
    }
}

void SetFadeClear(int layers) {
    if (TestBits(layers, 1) == TRUE) {
        gSystemState.mFadeState[0] = FADE_STATE_CLEAR;
        reg_GX_MASTER_BRIGHT = 0;
    }
    if (TestBits(layers, 2) == TRUE) {
        gSystemState.mFadeState[1] = FADE_STATE_CLEAR;
        reg_GXS_DB_MASTER_BRIGHT = 0;
    }
}

// One frame of a wait: TRUE once a release follows a hold after minFrames frames, or *frames reaches maxFrames.
// *touched latches a hold; *frames counts only while the screens in `layers` are FADE_STATE_CLEAR.
BOOL UpdateWaitForReleaseOrTimeout(u32 *frames, int *touched, u32 minFrames, u32 maxFrames, int layers) {
    if ((gSystemState.mKeysDown & 9) || ReadTouchAndAppendTrail(NULL, NULL) == TRUE) {
        *touched = TRUE;
    }
    if (!(gSystemState.mKeysDown & 9) && ReadTouchAndAppendTrail(NULL, NULL) == FALSE && *frames > minFrames &&
        *touched == TRUE) {
        return TRUE;
    }
    if (*frames >= maxFrames) {
        return TRUE;
    }
    if (IsFadeState(layers, FADE_STATE_CLEAR) == TRUE) {
        (*frames)++;
    }
    return FALSE;
}

// Shows `imageId` on `layers` until a release or a timeout, then fadeMode 0 sets them faded, 1 leaves them, 2 fades
// them and waits.
void RunImage(int imageId, int minFrames, int maxFrames, int fadeMode, int layers) {
    u32 frames = 0;
    int touched = FALSE;

    FadeAndWait(layers);
    LoadImage(imageId, layers);
    StartFadeClear(layers);
    while (UpdateWaitForReleaseOrTimeout(&frames, &touched, minFrames, maxFrames, layers) == 0) {
        UpdateSystemAndWait();
    }
    if (fadeMode != 0) {
        if (fadeMode == 2) {
            FadeAndWait(layers);
        }
    } else {
        SetFaded(layers);
    }
    if (layers & 1) {
        FreeVramBanks(VRAM_USE_IMAGE_LAYER1);
    }
    if (layers & 2) {
        FreeVramBanks(VRAM_USE_IMAGE_LAYER2);
    }
}

#pragma thumb off
void MoveIndexNode16ToEnd(IndexNode16 *list, u32 index) {
    IndexNode16 *node = &list[index];
    list[node->mNext].mPrev = node->mPrev;
    list[node->mPrev].mNext = node->mNext;
    node->mNext = 0;
    node->mPrev = list[0].mPrev;
    list[0].mPrev = index;
    list[node->mPrev].mNext = index;
}
#pragma thumb on

#pragma thumb off
void MoveIndexNodeToEnd(IndexNode *list, u32 index) {
    IndexNode *node = &list[index];
    list[node->mNext].mPrev = node->mPrev;
    list[node->mPrev].mNext = node->mNext;
    node->mNext = 0;
    node->mPrev = list[0].mPrev;
    list[0].mPrev = index;
    list[node->mPrev].mNext = index;
}
#pragma thumb on

// Quadratic Bezier, weight in 1/1024 steps: startValue at 0, endValue at 1024, controlValue as the control point.
int InterpolateQuadratic(int startValue, int endValue, int controlValue, int weight) {
    int inverseWeight = 1024 - weight;
    int startAndControl = startValue * inverseWeight + controlValue * 2 * weight;
    int blended = inverseWeight * startAndControl + endValue * weight * weight;
    return blended / 1024 / 1024;
}

u32 LengthSquared2d(int vectorX, int vectorY) {
    return vectorX * vectorX + vectorY * vectorY;
}

u32 Length2d(int vectorX, int vectorY) {
    return SqrtU32(LengthSquared2d(vectorX, vectorY));
}

s64 LengthSquared2d64(int vectorX, int vectorY) {
    return (s64) vectorX * vectorX + (s64) vectorY * vectorY;
}

// Moves *value toward 0 (speed < 0) or LEVEL_FULL (speed > 0) by 1/|speed| of the distance. Within 2 * |speed| of
// the target it lands on the step directly.
void EaseLevel(u16 *value, int speed) {
    int target;
    int diff;
    if (speed > 0) {
        target = LEVEL_FULL;
    } else {
        target = 0;
        speed = -speed;
    }
    diff = target - *value;
    if (abs(diff) > speed * 2) {
        diff = diff / speed;
    }
    *value += diff;
}

void AddLevel(u16 *level, int add) {
    if (*level < LEVEL_FULL) {
        int sum = *level + add;
        if (sum < LEVEL_FULL) {
            *level = sum;
        } else {
            *level = LEVEL_FULL;
        }
    }
}

// Linear map of value from [0, fromMax] to [toMin, toMax].
int MapRangeFromZero(int value, int fromMax, int toMin, int toMax) {
    int scaled;
    int bitsRange;
    int bitsA;
    if (value == 0) {
        return toMin;
    }
    if (value == fromMax) {
        return toMax;
    }
    bitsRange = 32 - LeadingZeroCount(abs(toMax - toMin));
    bitsA = 32 - LeadingZeroCount(value);
    if (bitsRange + bitsA > 30) {
        scaled = (s64) value * ((s64) toMax - toMin) / fromMax;
    } else {
        scaled = DivideRounded((toMax - toMin) * value, fromMax);
    }
    return toMin + scaled;
}

// Linear map of value from [fromMin, fromMax] to [toMin, toMax].
int MapRange(int value, int fromMin, int fromMax, int toMin, int toMax) {
    if (fromMin == fromMax) {
        OS_Terminate();
    }
    return toMin + DivideRounded((value - fromMin) * (toMax - toMin), fromMax - fromMin);
}

char *FormatDecimal(int value, char *buf) {
    return FormatDecimalGrouped(value, buf, 0);
}

// Writes value in decimal to buf, with separator after the digit of each thousands place unless it is 0.
char *FormatDecimalGrouped(int value, char *buf, char separator) {
    int pow10[11] = {1000000000, 100000000, 10000000, 1000000, 100000, 10000, 1000, 100, 10, 1, 0};
    char *start = buf;
    int *power = pow10;
    u32 magnitude = value;
    if (value < 0) {
        *buf++ = '-';
        magnitude = -value;
    }
    while (*power > magnitude) {
        power++;
    }
    if (*power == 0) {
        *start = '0';
        return start + 1;
    }
    do {
        int digit = '0';
        while (magnitude >= *power) {
            magnitude -= *power;
            digit++;
        }
        *buf++ = digit;
        if (separator != 0 && (*power == 1000 || *power == 1000000 || *power == 1000000000)) {
            *buf++ = separator;
        }
        power++;
    } while (*power != 0);
    return buf;
}

// numerator / denominator rounded to nearest; a denominator of 0 gives 0x0fffffff, or 0xf0000000 when numerator < 0.
int DivideRounded(int numerator, int denominator) {
    int doubledQuotient;
    if (denominator == 0) {
        return 0x0fffffff ^ (numerator >> 31);
    }
    doubledQuotient = Divide(numerator * 2, denominator);
    return (doubledQuotient + (doubledQuotient >> 31) + 1) >> 1;
}

u32 SqrtU32(u32 value) {
    reg_CP_SQRTCNT = 0;
    reg_CP_SQRT_PARAM_L = value;
    while (reg_CP_SQRTCNT & MATH_BUSY) {
    }
    return reg_CP_SQRT_RESULT;
}

u32 SqrtU64(u64 value) {
    reg_CP_SQRTCNT = 1;
    reg_CP_SQRT_PARAM = value;
    while (reg_CP_SQRTCNT & MATH_BUSY) {
    }
    return reg_CP_SQRT_RESULT;
}

u32 DivideWithRemainder(u32 numerator, u32 denominator, u32 *remainder) {
    reg_CP_DIVCNT = 0;
    reg_CP_DIV_NUMER_L = numerator;
    reg_CP_DIV_DENOM = denominator;
    while (reg_CP_DIVCNT & MATH_BUSY) {
    }
    *remainder = reg_CP_DIVREM_RESULT_L;
    return reg_CP_DIV_RESULT_L;
}

s32 Divide(s32 numerator, s32 denominator) {
    reg_CP_DIVCNT = 0;
    reg_CP_DIV_NUMER_L = numerator;
    reg_CP_DIV_DENOM = (u32) denominator;
    while (reg_CP_DIVCNT & MATH_BUSY) {
    }
    return reg_CP_DIV_RESULT_L;
}

// Advances the generator state: add a constant, rotate right by 3.
u32 NextRandom(void) {
    u32 seed = gSystemState.mRandomSeed + 0x5cfae23d;
    seed = (seed >> 3) + (seed << 29);
    gSystemState.mRandomSeed = seed;
    return seed;
}

// Random value between lo and hi. With lo == hi there is no return statement: lo is still in r0, and an explicit
// `return lo;` changes the code.
u32 RandomRange(u32 lo, u32 hi) {
    if (lo != hi) {
        return MapRangeFromZero((u16) NextRandom(), ANGLE_FULL, lo, hi);
    }
}

// Mixes the current scanline into the generator state.
void MixRandomSeed(void) {
    gSystemState.mRandomSeed += reg_GX_VCOUNT;
}

// Reads the bits lo..hi (inclusive, bit 0 = lowest bit of the first byte) of a byte array.
u32 ReadBits(const void *data, u32 lo, u32 hi) {
    const u8 *base = data;
    u32 result = 0;
    u32 shift = 0;
    const u8 *last = base + hi / 8;
    u32 pos = lo;
    while (pos <= hi) {
        const u8 *bytePointer = base + pos / 8;
        u32 count;
        if (bytePointer != last) {
            count = 8 - (pos & 7);
        } else {
            count = hi - pos + 1;
        }
        result |= ((*bytePointer >> (pos & 7)) & (u8) ((1 << count) - 1)) << shift;
        pos += count;
        shift += count;
    }
    return result;
}

// Shortest distance between two angles.
u32 AngleDistance(u32 first, u32 second) {
    int distance;
    if (first < second) {
        u32 held = first;
        first = second;
        second = held;
    }
    distance = first - second;
    if (distance > ANGLE_HALF) {
        second += ANGLE_FULL;
        distance = second - first;
    }
    return distance;
}

// Shortest signed distance from start to target (target - start, taken the short way round).
int AngleDelta(u32 start, u32 target) {
    int distance;
    int sign;
    if (start < target) {
        u32 held = start;
        start = target;
        target = held;
        sign = 1;
    } else {
        sign = -1;
    }
    distance = start - target;
    if (distance > ANGLE_HALF) {
        target += ANGLE_FULL;
        distance = target - start;
        sign = -sign;
    }
    if (sign > 0) {
        return distance;
    }
    return -distance;
}

// 1 when the short way from `from` to `to` runs upward.
BOOL IsAngleIncreasing(u16 to, u16 from) {
    u32 distance;
    int up;
    if (from < to) {
        distance = to - from;
        up = 1;
    } else {
        distance = from - to;
        up = 0;
    }
    if (distance > ANGLE_FULL - distance) {
        up ^= 1;
    }
    return up;
}

// Moves start toward target by half the shortest distance.
u32 AngleHalfway(u16 target, u16 start) {
    u32 distance = AngleDistance(target, start);
    int up = IsAngleIncreasing(target, start);
    return (u16) (start + (up * 2 - 1) * (distance >> 1));
}

u32 AngleOfVector(s32 vectorX, s32 vectorY) {
    return FX_Atan2Idx(vectorX, -vectorY);
}

// Cross product of the vectors b->a and b->c.
int Cross2d(int ax, int ay, int bx, int by, int cx, int cy) {
    return (ax - bx) * (cy - by) - (cx - bx) * (ay - by);
}

// Waits for the save callback's screen to be dismissed or to time out, then clears its state; no screen, no wait.
void WaitForSaveCallbackScreen(int flags) {
    u32 elapsed;
    u32 flag;
    u32 limit;
    if (gSystemState.mSaveStatus == 0) {
        return;
    }
    if (gSystemState.mSaveStatus == 4 && (flags & 1) == 0) {
        return;
    }
    elapsed = gSystemState.mElapsedFrames - gSystemState.mSaveStatusStartFrame;
    flag = 0;
    limit = gSystemState.mSaveWaitFrameCount;
    if (limit == 0) {
        limit = 180;
    }
    while (UpdateWaitForReleaseOrTimeout(&elapsed, &flag, 60, limit, 3) == 0) {
        UpdateSystemAndWait();
    }
    gSystemState.mOamSpinFlags |= 4;
    while (gSystemState.mSaveStatus == 3 || gSystemState.mSaveStatus == 10 || gSystemState.mSaveStatus == 4) {
        UpdateSystemAndWait();
    }
    gSystemState.mLastSaveStatus = gSystemState.mSaveStatus;
    gSystemState.mSaveStatus = 0;
    gSystemState.mFlags &= 0xfff7ffff;
}

int GetSaveBlockSize(u32 id) {
    return gSystemState.mSaveStoreSize / GetFileValue(id, gSystemState.mSaveLastField + 1);
}

int GetSaveFieldCount(void) {
    int fieldSpan = gSystemState.mSaveLastField - gSystemState.mSaveFirstField;
    if (!(gSystemState.mSaveFirstField < gSystemState.mSaveLastField)) {
        OS_Terminate();
    }
    return fieldSpan + 1;
}

void *AllocSaveRecord(void) {
    return Alloc(GetSaveFieldCount() * 4);
}

void FreeSaveRecord(void *recordHolder) {
    Free(recordHolder);
}

// Returns the 16-bit tag of a block: the table bytes at 2 * index and 2 * index + 1, each taken modulo the table's
// length.
u16 GetSaveBlockTag(int id, u32 index) {
    const u8 *table = GetFileString(id, gSystemState.mSaveLastField + 2);
    u32 count = CountFileStringChars(id, gSystemState.mSaveLastField + 2, 0);
    if (count < 2) {
        OS_Terminate();
    }
    return (table[(index * 2) % count] << 8) + table[(index * 2 + 1) % count];
}

// Sets up the block store for file `fileId`: kind, first and last field, status callback and mOamSpinValue (-1
// leaves it; otherwise the callback is also called with 4). Reads every block, writes a zero record over each one
// that does not read back intact, then waits for the store.
void InitSaveStore(u32 fileId, int kind, u16 firstField, int lastField, void (*fn)(u32), int newValue) {
    u32 count = GetFileValue(fileId, lastField + 1);
    u32 result;
    u32 i;
    if (kind != SAVE_STORE_SMALL && kind != SAVE_STORE_LARGE) {
        OS_Terminate();
    }
    gSystemState.mSaveCallback = fn;
    gSystemState.mSaveStatus = 0;
    gSystemState.mLastSaveStatus = gSystemState.mSaveStatus;
    gSystemState.mSaveFirstField = firstField;
    gSystemState.mSaveLastField = lastField;
    gSystemState.mSaveStatusStartFrame = 0;
    if (newValue != -1) {
        gSystemState.mOamSpinValue = newValue;
        fn(4);
    }
    InitBackup(kind);
    if (kind == SAVE_STORE_SMALL) {
        gSystemState.mSaveStoreSize = SMALL_BLOCK_SIZE;
    } else {
        gSystemState.mSaveStoreSize = LARGE_BLOCK_SIZE;
    }
    // Volatile read of the frame counter; the value is not used.
    gSystemState.mElapsedFrames;
    for (i = 0; i < count; i++) {
        result = ReadSaveBlock(i, NULL, fileId);
        if (result == BLOCK_ID_OK) {
            gSystemState.mSaveCallback(1);
        }
        if (result != BLOCK_INTACT) {
            if (gSystemState.mSaveStoreSize > SMALL_BLOCK_SIZE && result != BLOCK_ID_OK) {
                gSystemState.mSaveCallback(6);
            }
            WriteZeroSaveBlock(i, fileId);
        }
    }
    WaitForSaveCallbackScreen(1);
    if (gSystemState.mLastSaveStatus == 1) {
        gSystemState.mSaveCallback(2);
        while (ConsumeKeyOrTouchPress() == 0) {
            UpdateSystemAndWait();
        }
        gSystemState.mFlags &= ~0xc0000;
    }
    gSystemState.mOamSpinFlags |= 4;
}

// Reads block index of file `fileId`. Result bit 0: the checksum matches (the record is then unpacked into buf, if
// buf is not null). Bit 1: the stored tag matches the block's tag.
u32 ReadSaveBlock(u32 index, void *buf, int fileId) {
    u16 table[256];
    u16 crc;
    int size = GetSaveBlockSize(fileId);
    u8 *data = Alloc(size);
    u32 result = 0;
    int check = GetSaveBlockTag(fileId, index);
    if (index >= GetFileValue(fileId, gSystemState.mSaveLastField + 1)) {
        OS_Terminate();
    }
    if (ReadBackup(data, index * size, size) == 0) {
        if (gSystemState.mSaveBuffer != NULL) {
            memcpy(data, gSystemState.mSaveBuffer + index * size, size);
        } else {
            gSystemState.mSaveCallback(10);
        }
    }
    MATHi_CRC16InitTableRev(table, CRC_POLY);
    crc = MATH_CalcCRC16(table, data + 4, size - 4);
    if (crc == data[0] + (data[1] << 8)) {
        if (buf != NULL) {
            UnpackSaveFields(buf, (u32 *) (data + 4), fileId);
        }
        result |= BLOCK_CRC_OK;
    }
    if (data[2] == (check & 0xff) && data[3] == (check >> 8)) {
        result |= BLOCK_ID_OK;
    }
    if (gSystemState.mSaveStatus != 1) {
        WaitForSaveCallbackScreen(0);
    }
    Free(&data);
    return result;
}

// Writes a zero-filled record (Alloc clears it) to block index of file `fileId` and sets the block's bit in
// mClearedSaveBlocks.
void WriteZeroSaveBlock(u32 index, int fileId) {
    void *buf = Alloc(GetSaveFieldCount() * 4);
    WriteSaveBlock(index, buf, fileId);
    Free(&buf);
    gSystemState.mClearedSaveBlocks[0] |= 1 << index;
}

// Packs the record in buf into block index of file `fileId` with its checksum and tag and writes the block.
void WriteSaveBlock(u32 index, void *buf, int fileId) {
    u16 table[256];
    u16 crc;
    int size = GetSaveBlockSize(fileId);
    u8 *data = Alloc(size);
    int payloadWritten = TRUE;
    int check = GetSaveBlockTag(fileId, index);
    int payload;
    u32 offset;
    int headWritten;
    if (index >= GetFileValue(fileId, gSystemState.mSaveLastField + 1)) {
        OS_Terminate();
    }
    memset(data, 0, size);
    PackSaveFields(buf, (u32 *) (data + 4), fileId);
    MATHi_CRC16InitTableRev(table, CRC_POLY);
    payload = size - 4;
    crc = MATH_CalcCRC16(table, data + 4, payload);
    memcpy(data, &crc, 2);
    data[2] = check;
    data[3] = check >> 8;
    if (size > 4) {
        payloadWritten = WriteBackup(data + 4, index * size + 4, payload);
    }
    offset = index * size;
    headWritten = WriteBackup(data, offset, 4);
    if (payloadWritten == 0 || headWritten == 0) {
        if (gSystemState.mSaveBuffer != NULL) {
            memcpy(gSystemState.mSaveBuffer + offset, data, size);
        } else {
            gSystemState.mSaveCallback(4);
        }
    }
    if (gSystemState.mSaveStatus != 1) {
        WaitForSaveCallbackScreen(1);
    }
    Free(&data);
}

void ClearBackupTimer(void) {
    gSystemState.mBackupTimer = 0;
}

#pragma thumb off
// Fills order with 0..count-1, ends it with ORDER_END and sorts it by descending key (shell sort).
void SortIndicesByKey(u32 *order, const u32 *key, int count) {
    int gap;
    u32 held;
    int offset;
    int i;
    int span;
    int first;
    for (i = 0; i < count; i++) {
        order[i] = i;
    }
    order[i] = ORDER_END;
    gap = (1 << (32 - LeadingZeroCount(count))) - 1;
    for (; gap > 0; gap = (gap - 1) / 2) {
        span = count - gap;
        for (first = 0; first < span; first++) {
            offset = 0;
            if (key[order[first]] < key[order[first + gap]]) {
                do {
                    held = order[first + offset];
                    order[first + offset] = order[first + gap + offset];
                    order[first + gap + offset] = held;
                    offset -= gap;
                } while (first + offset >= 0 && key[order[first + offset]] < key[order[first + gap + offset]]);
            }
        }
    }
}

// Packs the field values into 32-bit words, mixed radix: each field's radix is its largest value plus one. Returns
// the number of bytes written to out.
int PackSaveFields(const u32 *values, u32 *out, u32 id) {
    int fields;
    u32 *radix;
    u32 *order;
    int i;
    int outCount;
    u64 prod;
    u64 old;
    u32 acc;
    fields = GetSaveFieldCount();
    radix = Alloc(fields * 4);
    order = Alloc((fields + 1) * 4);
    for (i = 0; i < fields; i++) {
        radix[i] = GetFileValue(id, gSystemState.mSaveFirstField + i) + 1;
    }
    SortIndicesByKey(order, radix, fields);
    outCount = 0;
    while (1) {
        i = 0;
        acc = 0;
        prod = 1;
        if (order[0] != ORDER_END) {
            do {
                if (order[i] != ORDER_USED) {
                    old = prod;
                    prod = prod * radix[order[i]];
                    if (prod - 1 > 0xffffffff) {
                        prod = old;
                    } else {
                        if (values[order[i]] >= radix[order[i]]) {
                            OS_Terminate();
                        }
                        acc = radix[order[i]] * acc + values[order[i]];
                        order[i] = ORDER_USED;
                        if (prod * 2 - 1 > 0xffffffff) {
                            break;
                        }
                    }
                }
                i++;
            } while (order[i] != ORDER_END);
        }
        if (prod == 1) {
            break;
        }
        out[outCount] = acc;
        outCount++;
    }
    Free(&radix);
    Free(&order);
    return outCount * 4;
}

// Unpacks the words written by PackSaveFields back into the field values; the packed words are divided in place.
void UnpackSaveFields(u32 *out, u32 *packed, u32 id) {
    int fields = GetSaveFieldCount();
    u32 *radix = Alloc(fields * 4);
    u32 *order = Alloc((fields + 1) * 4);
    u32 list[32];
    int i;
    int wordIndex;
    int count;
    u64 prod;
    for (i = 0; i < fields; i++) {
        radix[i] = GetFileValue(id, gSystemState.mSaveFirstField + i) + 1;
    }
    SortIndicesByKey(order, radix, fields);
    for (wordIndex = 0;; wordIndex++) {
        i = 0;
        count = 0;
        prod = 1;
        if (order[0] != ORDER_END) {
            do {
                if (order[i] != ORDER_USED) {
                    u32 candidate = order[i];
                    u32 fieldRadix = radix[candidate];
                    u64 old = prod;
                    prod = prod * fieldRadix;
                    if (prod - 1 > 0xffffffff) {
                        prod = old;
                    } else {
                        order[i] = ORDER_USED;
                        list[count] = candidate;
                        count++;
                        if (prod * 2 - 1 > 0xffffffff) {
                            break;
                        }
                    }
                }
                i++;
            } while (order[i] != ORDER_END);
        }
        if (count == 0) {
            break;
        }
        while (count-- != 0) {
            u32 field = list[count];
            out[field] = packed[wordIndex] % radix[field];
            packed[wordIndex] = packed[wordIndex] / radix[field];
        }
    }
    Free(&radix);
    Free(&order);
}
#pragma thumb on

// Sets (swap == 1) or clears the LCD swap bit of the power control register.
void SetLcdSwap(int swap) {
    if (swap == 1) {
        reg_GX_POWCNT |= POWCNT1_SWAP_LCDS;
    } else {
        reg_GX_POWCNT &= ~POWCNT1_SWAP_LCDS;
    }
}

BOOL IsLcdSwapped(void) {
    if (reg_GX_POWCNT & POWCNT1_SWAP_LCDS) {
        return TRUE;
    }
    return FALSE;
}

// Only while both screens are FADE_STATE_CLEAR: returns 1 for a press of key bit 0 or of the touch, and clears both.
BOOL ConsumeKeyOrTouchPress(void) {
    if (gSystemState.mFadeState[0] == FADE_STATE_CLEAR && gSystemState.mFadeState[1] == FADE_STATE_CLEAR &&
        ((gSystemState.mKeysPressed & 1) || gSystemState.mTouchPressed == TRUE)) {
        gSystemState.mKeysPressed &= ~1;
        gSystemState.mTouchPressed = 0;
        return TRUE;
    }
    return FALSE;
}

// Sets the sound ids and key mask of the newest button (or of the first one when ids are inserted in front).
void SetTouchButtonSoundsAndKeys(int flags, u16 pressSoundId, u16 releaseSoundId, u16 keys) {
    int index;
    if ((flags & TOUCH_ADD_FRONT) == 0) {
        index = gTouchInput.mTrail.mTouchState.mButtonCount - 1;
    } else {
        index = 0;
    }
    gTouchInput.mButtons[index].mReleaseSoundId = releaseSoundId;
    gTouchInput.mButtons[index].mPressSoundId = pressSoundId;
    gTouchInput.mButtons[index].mKeys = keys;
}

// Under SYSTEM_TOUCH_LOCK no button is added, but the sounds and key mask still go to the newest button in the list.
void AddTouchButtonEx(int buttonId, int posX, int posY, int maxX, int maxY, int spriteId, u16 pressSoundId,
                      u16 releaseSoundId, u16 keys) {
    AddTouchButtonWithSounds(buttonId, posX, posY, maxX, maxY, spriteId, pressSoundId, releaseSoundId);
    SetTouchButtonSoundsAndKeys(buttonId, pressSoundId, releaseSoundId, keys);
}

void AddTouchButtonWithSounds(int buttonId, int posX, int posY, int maxX, int maxY, int spriteId, u16 pressSoundId,
                              u16 releaseSoundId) {
    if (!(gSystemState.mFlags & SYSTEM_TOUCH_LOCK)) {
        AddTouchButton(buttonId, posX, posY, maxX, maxY, spriteId);
        SetTouchButtonSoundsAndKeys(buttonId, pressSoundId, releaseSoundId, 0);
    }
}

void AddTouchButton(int id, int posX, int posY, int maxX, int maxY, int spriteId) {
    s32 rect[4];
    int index;
    int shifting;
    TouchButton *button;
    if (gTouchInput.mTrail.mTouchState.mButtonCount >= TOUCH_BUTTON_COUNT) {
        OS_Terminate();
    }
    if (gSystemState.mFlags & SYSTEM_TOUCH_LOCK) {
        return;
    }
    shifting = id & TOUCH_ADD_FRONT;
    if (shifting == 0) {
        index = gTouchInput.mTrail.mTouchState.mButtonCount;
    } else {
        index = gTouchInput.mTrail.mTouchState.mButtonCount++;
        while (index != 0) {
            gTouchInput.mButtons[index] = gTouchInput.mButtons[index - 1];
            index--;
        }
    }
    button = &gTouchInput.mButtons[index];
    button->mReleaseSoundId = 0;
    button->mPressSoundId = 0;
    button->mKeys = 0;
    if (spriteId == -1) {
        button->mMinY = posY;
        button->mMaxY = maxY;
        button->mMinX = posX;
        button->mMaxX = maxX;
    } else if (!(id & TOUCH_SHAPE)) {
        if (GetSpriteRect(spriteId, 0, rect) == 0) {
            return;
        }
        button->mMinY = posY + rect[1];
        button->mMaxY = posY + rect[3];
        button->mMinX = posX + rect[0];
        button->mMaxX = posX + rect[2];
    } else {
        button->mMinX = posX;
        button->mMinY = posY;
        button->mMaxY = spriteId;
    }
    if (gTouchInput.mTrail.mTouchState.mCornerSpriteId != 0) {
        int layer = IsLcdSwapped() == TRUE ? 2 : 1;
        DrawSprite(gTouchInput.mTrail.mTouchState.mCornerSpriteId, button->mMinX, button->mMinY, 0, layer);
        DrawSprite(gTouchInput.mTrail.mTouchState.mCornerSpriteId, button->mMaxX, button->mMaxY, 0, layer);
    }
    button->mId = id;
    if (shifting == 0) {
        gTouchInput.mTrail.mTouchState.mButtonCount++;
    }
}

BOOL IsTouchInShape(int shapeX, int shapeY, int shape) {
    if (gSystemState.mTouchDown) {
        return IsPointInShape(shapeX, shapeY, shape, gSystemState.mTouchX, gSystemState.mTouchY);
    }
    return FALSE;
}

typedef struct TouchPoint {
    s32 x;
    s32 y;
} TouchPoint;

// Tests whether the point (px, py) lies inside a polygon of the shape table, placed at (shapeX, shapeY).
BOOL IsPointInShape(int shapeX, int shapeY, int shape, int px, int py) {
    int found = 1;
    int next = 0;
    int inside;
    u32 i;
    TouchPoint points[16];
    s32 corner[2];
    u32 count;
    TouchPoint *point;
    while (next == 0 || found == 1) {
        count = 0;
        inside = 0;
        for (;;) {
            found = GetSpritePoint(shape, next++ + 2, corner);
            if (found != 1) {
                break;
            }
            if (count != 0 && points[0].x == shapeX + corner[0] && points[0].y == shapeY + corner[1]) {
                break;
            }
            points[count].x = shapeX + corner[0];
            points[count++].y = shapeY + corner[1];
        }
        if (count != 0 && count <= 2) {
            OS_Terminate();
        }
        if (count > 2) {
            points[count] = points[0];
            point = points;
            for (i = 0; i < count; i++) {
                inside = inside * 2 + ((Cross2d(point[0].x, point[0].y, point[1].x, point[1].y, px, py) >> 31) & 1);
                point++;
            }
            if (inside == (1 << count) - 1) {
                return TRUE;
            }
        }
    }
    return FALSE;
}

void ClearTouchButtons(void) {
    gTouchInput.mTrail.mTouchState.mButtonCount = 0;
}

// Polls the touch screen and the keys and returns the button id (low half) and the TOUCH_* flags (high half). Then
// empties the button list and plays the hit button's sound on a press or release.
u32 UpdateTouchButtons(u32 mask) {
    u32 result = gTouchInput.mTrail.mTouchState.mHitId;
    u32 wanted = result;
    int hit = -1;
    u8 pos[2];
    u32 i;
    if (mask != TOUCH_NONE && mask != result) {
        wanted = mask;
    }
    if (ReadTouchAndAppendTrail(&pos[1], &pos[0]) == TRUE) {
        for (i = 0; i < gTouchInput.mTrail.mTouchState.mButtonCount; i++) {
            TouchButton *button = &gTouchInput.mButtons[i];
            if (!(button->mId & TOUCH_SHAPE)) {
                if (pos[0] >= button->mMinY && pos[0] <= button->mMaxY && pos[1] >= button->mMinX &&
                    pos[1] <= button->mMaxX) {
                    hit = i;
                    gTouchInput.mTrail.mTouchState.mHitId = gTouchInput.mButtons[i].mId & 0x7fff;
                    break;
                }
            } else if (IsTouchInShape(button->mMinX, button->mMinY, button->mMaxY)) {
                hit = i;
                gTouchInput.mTrail.mTouchState.mHitId = gTouchInput.mButtons[i].mId & 0x7fff;
                break;
            }
        }
        if (i == gTouchInput.mTrail.mTouchState.mButtonCount) {
            gTouchInput.mTrail.mTouchState.mHitId = TOUCH_NONE;
        }
        result = gTouchInput.mTrail.mTouchState.mHitId | TOUCH_DOWN;
        if (gTouchInput.mTrail.mTouchState.mPrevDown == FALSE ||
            (wanted != gTouchInput.mTrail.mTouchState.mHitId && !(gSystemState.mFlags & SYSTEM_TOUCH_QUIET))) {
            result |= TOUCH_PRESSED;
            if (wanted == gTouchInput.mTrail.mTouchState.mHitId) {
                result |= TOUCH_REPEAT;
                if (gSystemState.mElapsedFrames - gTouchInput.mTrail.mTouchState.mPressFrame < TOUCH_QUICK_FRAMES) {
                    result |= TOUCH_QUICK;
                }
            }
            if (gTouchInput.mTrail.mTouchState.mPrevDown == FALSE) {
                gTouchInput.mTrail.mTouchState.mPressFrame = gSystemState.mElapsedFrames;
            }
        }
        gTouchInput.mTrail.mTouchState.mPrevDown = TRUE;
    } else {
        if (gTouchInput.mTrail.mTouchState.mPrevDown == TRUE) {
            result |= TOUCH_RELEASED;
            for (i = 0; i < gTouchInput.mTrail.mTouchState.mButtonCount; i++) {
                if ((u16) result == gTouchInput.mButtons[i].mId) {
                    hit = i;
                    break;
                }
            }
        }
        gTouchInput.mTrail.mTouchState.mPrevDown = FALSE;
    }
    if ((result & (TOUCH_DOWN | TOUCH_PRESSED | TOUCH_RELEASED)) == 0) {
        if ((u16) (gSystemState.mKeysDown | gSystemState.mKeysPressed | gSystemState.mKeysReleased) != 0) {
            for (i = 0; i < gTouchInput.mTrail.mTouchState.mButtonCount; i++) {
                u16 keys = gTouchInput.mButtons[i].mKeys;
                if (keys != 0) {
                    if (gSystemState.mKeysDown & keys) {
                        result = (result & 0xffff0000) | gTouchInput.mButtons[i].mId | TOUCH_DOWN;
                    }
                    if (gSystemState.mKeysPressed & keys) {
                        result = (result & 0xffff0000) | gTouchInput.mButtons[i].mId | TOUCH_PRESSED;
                    }
                    if (keys & gSystemState.mKeysReleased) {
                        result = (result & 0xffff0000) | gTouchInput.mButtons[i].mId | TOUCH_RELEASED;
                    }
                }
            }
        }
    }
    gTouchInput.mTrail.mTouchState.mButtonCount = 0;
    if (hit != -1 && (u16) result != TOUCH_NONE) {
        if (result & TOUCH_RELEASED) {
            if (gTouchInput.mButtons[hit].mReleaseSoundId != 0) {
                PlayWave(gTouchInput.mButtons[hit].mReleaseSoundId, 100, 0, 0x40, TOUCH_NONE, 0);
                if (gTouchInput.mButtons[hit].mPressSoundId != 0) {
                    StopWave(gTouchInput.mButtons[hit].mPressSoundId);
                }
            }
        } else if (result & TOUCH_PRESSED) {
            if (gTouchInput.mButtons[hit].mPressSoundId != 0) {
                PlayWave(gTouchInput.mButtons[hit].mPressSoundId, 100, 0, 0x40, TOUCH_NONE, 0);
            }
        }
    }
    return result;
}

void ResetTouchTrail(void) {
    gTouchInput.mTrail.mTouchState.mStrokeState = TOUCH_STROKE_NONE;
    gTouchInput.mTrail.mTouchState.mTrailCount = 0;
    MIi_CpuClear16(0xffff, gTouchInput.mTrail.mPoints, sizeof(gTouchInput.mTrail.mPoints));
}

void ResetTouchButtons(u16 cornerSpriteId, int unused) {
    gTouchInput.mTrail.mTouchState.mHitId = TOUCH_NONE;
    gTouchInput.mTrail.mTouchState.mButtonCount = 0;
    gTouchInput.mTrail.mTouchState.mPrevDown = 0;
    gTouchInput.mTrail.mTouchState.mPressFrame = 0;
    gTouchInput.mTrail.mTouchState.mCornerSpriteId = cornerSpriteId;
    gTouchInput.mTrail.mTouchState.mButtonState = TOUCH_NONE;
    ResetTouchTrail();
}

BOOL ReadTouchAndAppendTrail(u8 *outX, u8 *outY) {
    if (gSystemState.mTouchDown == 0) {
        if (outX != NULL) {
            *outX = 0xff;
        }
        if (outY != NULL) {
            *outY = 0xff;
        }
        if (gTouchInput.mTrail.mTouchState.mStrokeState == TOUCH_STROKE_TOUCHING) {
            gTouchInput.mTrail.mTouchState.mStrokeEnds[2] = gSystemState.mTouchX;
            gTouchInput.mTrail.mTouchState.mStrokeEnds[3] = gSystemState.mTouchY;
            gTouchInput.mTrail.mTouchState.mStrokeState = TOUCH_STROKE_RELEASED;
        } else if (gTouchInput.mTrail.mTouchState.mStrokeState == TOUCH_STROKE_RELEASED) {
            gTouchInput.mTrail.mTouchState.mStrokeState = TOUCH_STROKE_AFTER_RELEASE;
        }
        return FALSE;
    }
    if (gTouchInput.mTrail.mTouchState.mStrokeState != TOUCH_STROKE_TOUCHING) {
        ResetTouchTrail();
        gTouchInput.mTrail.mTouchState.mStrokeEnds[0] = gSystemState.mTouchX;
        gTouchInput.mTrail.mTouchState.mStrokeEnds[1] = gSystemState.mTouchY;
        gTouchInput.mTrail.mTouchState.mStrokeState = TOUCH_STROKE_TOUCHING;
    }
    {
        u8 px = gSystemState.mTouchX;
        u32 pointIndex = gTouchInput.mTrail.mTouchState.mTrailCount;
        gTouchInput.mTrail.mPoints[pointIndex].mX = px;
        gTouchInput.mTrail.mPoints[pointIndex].mY = gSystemState.mTouchY;
        gTouchInput.mTrail.mTouchState.mTrailCount = (gTouchInput.mTrail.mTouchState.mTrailCount + 1) & 0x7f;
        if (outX != NULL) {
            *outX = px;
        }
    }
    if (outY != NULL) {
        *outY = gSystemState.mTouchY;
    }
    return TRUE;
}

// Marks the backup memory as ready after taking the card lock id and checking the backup type.
void InitBackup(u32 kind) {
    int ok;
    if (!(gSystemState.mFlags & SYSTEM_BACKUP_READY)) {
        gSystemState.mBackupTimer = 0xb4;
        CARD_Init();
        gSystemState.mBackupLockId = OS_GetLockID();
        CARD_LockBackup(gSystemState.mBackupLockId);
        ok = CARD_IdentifyBackup(kind);
        CARD_UnlockBackup(gSystemState.mBackupLockId);
        if (ok != 0) {
            gSystemState.mFlags |= SYSTEM_BACKUP_READY;
        }
    }
}

// Writes size bytes from buf to the backup memory at address; returns 0 when the backup memory is not ready.
int WriteBackup(const void *buf, u32 address, u32 size) {
    int result;
    if (!(gSystemState.mFlags & SYSTEM_BACKUP_READY)) {
        return 0;
    }
    gSystemState.mBackupTimer = 0xf0;
    CARD_LockBackup(gSystemState.mBackupLockId);
    result = CARDi_RequestStreamCommand((u32) buf, (void *) address, size, 0, 0, 0, 8, 10, 2);
    CARD_UnlockBackup(gSystemState.mBackupLockId);
    return result;
}

int ReadBackup(void *buf, u32 address, u32 size) {
    int result;
    if ((gSystemState.mFlags & SYSTEM_BACKUP_READY) == 0) {
        return 0;
    }
    CARD_LockBackup(gSystemState.mBackupLockId);
    result = CARDi_RequestStreamCommand(address, buf, size, 0, 0, 0, 6, 1, 0);
    CARD_UnlockBackup(gSystemState.mBackupLockId);
    return result;
}

void SetupMic(int size, int gain) {
    if (gSystemState.mFlags & MIC_FLAG_ACTIVE) {
        ReleaseMic();
    }
    gSystemState.mMicBufferSize = size;
    gSystemState.mMicBuffer = Alloc(size + 0x1f);
    gSystemState.mMicSamples = Alloc(size);
    MIC_Init();
    PM_SetAmp(1);
    PM_SetAmpGain(gain);
    gSystemState.mFlags |= MIC_FLAG_ACTIVE;
    ClearMicBands();
}

void SetMicGain(int gain) {
    if ((gSystemState.mFlags & MIC_FLAG_ACTIVE) == 0) {
        OS_Terminate();
    }
    PM_SetAmpGain(gain);
}

void StartMicSampling(int rate, int type) {
    gSystemState.mMicParam.buffer = (void *) AlignUp32((u32) gSystemState.mMicBuffer);
    gSystemState.mMicParam.size = gSystemState.mMicBufferSize;
    gSystemState.mMicParam.type = type;
    gSystemState.mMicParam.rate = rate;
    gSystemState.mMicParam.loop = 1;
    gSystemState.mMicParam.full = 0;
    gSystemState.mVolumeRampTimer = 0xb4;
    gSystemState.mSkipVolumeRamp = TRUE;
    if (MIC_StartAutoSampling(&gSystemState.mMicParam) != 0) {
        OS_Terminate();
    }
    ClearMicBands();
}

void StopMicSampling(void) {
    MIC_StopAutoSampling();
}

u32 GetMicSampleAddr(void) {
    u32 pos = MIC_GetLastSamplingAddress();
    if (pos >= AlignUp32((u32) gSystemState.mMicBuffer) &&
        pos < AlignUp32((u32) gSystemState.mMicBuffer) + gSystemState.mMicBufferSize &&
        gSystemState.mVolumeRampTimer == 0) {
        DC_InvalidateRange((void *) (pos & ~0x1f), 0x20);
        return pos;
    }
    return 0;
}

void CopyMicSamples(u32 count) {
    u32 i;
    u32 pos;
    u32 start;
    if ((gSystemState.mFlags & MIC_FLAG_ACTIVE) == 0) {
        OS_Terminate();
    }
    pos = GetMicSampleAddr();
    if (pos != 0) {
        pos -= count;
        start = AlignUp32((u32) gSystemState.mMicBuffer);
        if (start == 0) {
            OS_Terminate();
        }
        if (pos < start) {
            pos += gSystemState.mMicBufferSize;
        }
        for (i = 0; i < count; i++) {
            if ((pos & 0x1f) == 0) {
                DC_InvalidateRange((void *) pos, 0x20);
                if (pos >= start + gSystemState.mMicBufferSize) {
                    pos = start;
                }
            }
            gSystemState.mMicSamples[i] = *(u8 *) pos;
            pos++;
        }
    }
}

void ClearMicBands(void) {
    int j;
    int i;
    for (i = 0; i < MIC_HISTORY; i++) {
        for (j = 0; j < MIC_MAX_BANDS; j++) {
            gSystemState.mMicBandHistory[i][j] = 0;
        }
    }
    MI_CpuClearFast(gSystemState.mMicBandHistoryTotals, sizeof(gSystemState.mMicBandHistoryTotals));
    MI_CpuClearFast(gSystemState.mMicBandSums, sizeof(gSystemState.mMicBandSums));
}

// Sums the spectrum over each band's range, stores the sums in the current history slot and totals each band over
// the history.
void SumMicBands(const u8 *spectrum, const u16 *ranges, u32 count, u32 *totals, u32 *sums) {
    int i;
    u32 j;
    u32 lo;
    u32 hi;
    if (count >= MIC_MAX_BANDS) {
        OS_Terminate();
    }
    if (gSystemState.mMicParam.buffer == NULL) {
        OS_Terminate();
    }
    for (i = 0; i < count; i++) {
        lo = GetMicSpectrumIndex(ranges[0]);
        hi = GetMicSpectrumIndex(ranges[1]);
        sums[i] = 0;
        for (; lo < hi; lo++) {
            sums[i] += spectrum[lo];
        }
        ranges += 2;
    }
    j = gSystemState.mElapsedFrames & 0xf;
    for (i = 0; i < count; i++) {
        gSystemState.mMicBandHistory[j][i] = sums[i];
    }
    for (j = 0; j < count; j++) {
        totals[j] = 0;
        for (i = 0; i < MIC_HISTORY; i++) {
            totals[j] += gSystemState.mMicBandHistory[i][j];
        }
    }
}

typedef struct FftComplex {
    fx32 re;
    fx32 im;
} FftComplex;

void ComputeMicSpectrum(u8 *out, u32 nShift) {
    u32 count = 1 << nShift;
    fx16 sinTable[(3 << MAX_SHIFT) / 4];
    FftComplex buf[1 << MAX_SHIFT];
    u32 i;
    if (nShift > MAX_SHIFT) {
        OS_Terminate();
    }
    gSystemState.mMicSpectrumShift = nShift;
    CopyMicSamples(count);
    for (i = 0; i < count; i++) {
        buf[i].re = gSystemState.mMicSamples[i] << SAMPLE_SHIFT;
        buf[i].im = 0;
    }
    MATH_MakeFFTSinTable(sinTable, nShift);
    MATH_FFT((fx32 *) buf, nShift, sinTable);
    for (i = 1; i < count; i++) {
        out[i - 1] = (buf[i].re * buf[i].re + buf[i].im * buf[i].im) >> POWER_SHIFT;
    }
}

u32 GetMicSpectrumIndex(u32 rangeBound) {
    return (rangeBound << gSystemState.mMicSpectrumShift) / gSystemState.mMicParam.rate;
}

u32 GetMicBandAverage(u32 index) {
    return gSystemState.mMicBandHistoryTotals[index] >> 4;
}

void UpdateMicBands(void) {
    u8 spectrum[0x400];
    if ((gSystemState.mFlags & MIC_FLAG_ACTIVE) == 0) {
        SetupMic(0x400, 1);
        StartMicSampling(0x82e, 0);
    }
    ComputeMicSpectrum(spectrum, 8);
    SumMicBands(spectrum, gMicBandRanges, 4, gSystemState.mMicBandHistoryTotals, gSystemState.mMicBandSums);
}

// Updates the mic bands; returns 0, or 1 to 7 when the first band average exceeds `threshold` and the others fit.
int UpdateMicBandsAndGetLevel(u32 threshold) {
    int firstBandAverage;
    int secondBandAverage;
    int thirdBandAverage;
    int fourthBandAverage;
    u32 limit;
    UpdateMicBands();
    firstBandAverage = GetMicBandAverage(0);
    secondBandAverage = GetMicBandAverage(1);
    thirdBandAverage = GetMicBandAverage(2);
    fourthBandAverage = GetMicBandAverage(3);
    if (firstBandAverage > threshold && 40 * fourthBandAverage > firstBandAverage &&
        fourthBandAverage < firstBandAverage && secondBandAverage < firstBandAverage &&
        abs(secondBandAverage - thirdBandAverage) < secondBandAverage / 2 && firstBandAverage > 2 * fourthBandAverage) {
        limit = threshold * 6;
        if (firstBandAverage >= limit) {
            firstBandAverage = limit;
        }
        return MapRangeFromZero(firstBandAverage, limit, 1, 7);
    }
    return 0;
}

void ReleaseMic(void) {
    if (gSystemState.mFlags & MIC_FLAG_ACTIVE) {
        StopMicSampling();
        PM_SetAmp(0);
        Free(&gSystemState.mMicBuffer);
        Free(&gSystemState.mMicSamples);
        gSystemState.mFlags &= ~MIC_FLAG_ACTIVE;
    }
}
