#include <nitro/os.h>
#include <nitro/snd.h>
#include <Main/Video/stream_audio.h>
#include <Main/System/system_init.h>

#include <nitro/fs.h>
#include <nitro/gx.h>
#include <nitro/pm.h>
#include <Main/System/bg_image.h>
#include <Main/System/screen_fade.h>
#include <mobiclip.h>
#include "Main/Sound/wave_player.h"
#include <registers.h>

VideoState gVideoState;

#pragma thumb off

// The allocation hooks of the movie player library (libs/mobiclip).
void *MobiclipAlloc(u32 size) {
    return Alloc(size);
}

// Frees through a local copy of the pointer, so the caller's pointer is not cleared.
void MobiclipFree(void *block) {
    void *blockCopy = block;
    Free(&blockCopy);
}

void VideoAudioCallback(void *arg) {
    gVideoState.mAudioCallbackCount++;
}

void StartVideoAudio(u32 audioRate, u32 entryLength) {
    u32 step = SOUND_TIMER_FOR_RATE(audioRate);
    u32 total = (entryLength >> 6) * (step * 2);
    DC_StoreRange(gVideoState.mAudioBuffer, (gVideoState.mAudioEntryCount * entryLength) << 1);
    SND_LockChannel(1, 0);
    SND_SetupChannelPcm(0, 1, gVideoState.mAudioBuffer, 1, 0, (gVideoState.mAudioEntryCount * entryLength) >> 1, 0x7f,
                        0, step, 0x40);
    SND_SetupAlarm(0, total, total, VideoAudioCallback, 0);
    SND_StartTimer(1, 0, 1, 0);
    SND_FlushCommand(1);
}

// The periodic alarm StartVideo sets.
void VideoAlarmCallback(void *arg) {
    gVideoState.mFrameDue = 1;
}

void *GetImageLayerAddr(u32 layer) {
    return (layer & 1) ? (void *) 0x6000000 : (void *) 0x6200000;
}

// Starts playing the movie file `path` on layer `layer`: reads the player's header, allocates the decoded audio ring
// and starts the alarm that paces the audio.
void StartVideo(const char *path, int layer) {
    u32 itcmSize;
    u32 dtcmSize;
    u8 *lo;
    u8 *hi;
    u32 audioRate;
    u32 playerRate;
    u32 entryLength;
    if (gSystemState.mFlags & SYSTEM_VIDEO_PLAYING) {
        StopVideo();
    }
    gVideoState.mLayer = layer;
    gVideoState.mQueuedFrames = 0;
    gVideoState.mAudioStarted = FALSE;
    gVideoState.mScreensOff = FALSE;
    gSystemState.mFlags |= SYSTEM_VIDEO_PLAYING;
    if (GetLayerColorCount(layer) != 0x8000 || GetLayerRowSize(layer) != 0x200) {
        SetupImageLayer(layer, 1, 0x100, 0xc0);
    }
    lo = OS_GetArenaLo(MEM_REGION_ITCM);
    hi = OS_GetArenaHi(MEM_REGION_ITCM);
    itcmSize = hi - lo;
    lo = OS_GetArenaLo(MEM_REGION_DTCM);
    hi = OS_GetArenaHi(MEM_REGION_DTCM);
    dtcmSize = hi - lo;
    if (itcmSize >= GetDecodeFuncSize()) {
        itcmSize = GetDecodeFuncSize();
    }
    SetDecodeFuncBuffer(OS_GetArenaLo(MEM_REGION_ITCM), itcmSize);
    if (dtcmSize >= GetTableBufferSize()) {
        dtcmSize = GetTableBufferSize();
    }
    SetTableBuffer(OS_GetArenaLo(MEM_REGION_DTCM), dtcmSize);
    FS_InitFile(&gVideoState.mFile);
    if (FS_OpenFile(&gVideoState.mFile, path) == FALSE) {
        OS_Terminate();
    }
    gVideoState.mAudioStartFrameCount = 6;
    gVideoState.mPlayer = MobiclipCreate(&gVideoState.mFile, 6);
    if (gVideoState.mPlayer == NULL) {
        OS_Terminate();
    }
    gVideoState.mFrameCount = MobiclipGetFrameCount(gVideoState.mPlayer);
    gVideoState.mAudioEntryLength = MobiclipGetAudioBlockLength(gVideoState.mPlayer);
    if (gVideoState.mAudioEntryLength != 0) {
        audioRate = MobiclipGetAudioRate(gVideoState.mPlayer);
        playerRate = MobiclipGetFrameRate(gVideoState.mPlayer);
        entryLength = gVideoState.mAudioEntryLength;
        gVideoState.mEntriesPerFrame = (u32) (((u64) audioRate << 24) / ((u64) entryLength * playerRate)) + 1;
        gVideoState.mAudioEntryCount = gVideoState.mEntriesPerFrame * (gVideoState.mAudioStartFrameCount + 1);
        gVideoState.mAudioBuffer = Alloc(gVideoState.mAudioEntryCount * gVideoState.mAudioEntryLength * 2);
        gVideoState.mAudioCallbackCount = 0;
        gVideoState.mAudioWritePos = 0;
        gVideoState.mAudioWriteCount = 0;
        OS_CreateAlarm(&gVideoState.mAlarm);
        {
            OSTick tick = OS_GetTick();
            u32 alarmDivisor = MobiclipGetFrameRate(gVideoState.mPlayer);
            u64 step = 0xf4240000000ULL / alarmDivisor;
            u32 period = (step * 0x82ea >> 6) / 1000;
            OS_SetPeriodicAlarm(&gVideoState.mAlarm, tick + 5, period, VideoAlarmCallback, 0);
        }
    }
    gVideoState.mUnk_44 = 0;
    gVideoState.mLastFrameSkipped = FALSE;
}

// Decodes the next movie frame and its audio into the ring, starts the audio once enough frames are queued, and
// pauses or resumes the player to keep the audio and video in step. Returns 0 when the movie is over.
BOOL UpdateVideo(void) {
    u32 i;
    if (gVideoState.mScreensOff == FALSE || gVideoState.mAudioStarted == FALSE) {
        if (MobiclipNextFrame(gVideoState.mPlayer) == 0) {
            return FALSE;
        }
        MobiclipDecodeFrame(gVideoState.mPlayer);
        gVideoState.mQueuedFrames++;
    }
    gVideoState.mFrameAudioEntryCount = MobiclipGetAudioBlockCount(gVideoState.mPlayer);
    for (i = 0; i < gVideoState.mFrameAudioEntryCount; i++) {
        if (gVideoState.mAudioStarted != FALSE && gVideoState.mAudioCallbackCount < gVideoState.mAudioWriteCount) {
            while (gVideoState.mAudioEntryCount - (gVideoState.mAudioWriteCount - gVideoState.mAudioCallbackCount) ==
                   0) {
            }
        }
        MobiclipReadAudioBlock(gVideoState.mPlayer, gVideoState.mAudioBuffer + gVideoState.mAudioWritePos);
        DC_StoreRange(gVideoState.mAudioBuffer + gVideoState.mAudioWritePos, gVideoState.mAudioEntryLength * 2);
        gVideoState.mAudioWritePos += gVideoState.mAudioEntryLength;
        if (gVideoState.mAudioWritePos == gVideoState.mAudioEntryCount * gVideoState.mAudioEntryLength) {
            gVideoState.mAudioWritePos = 0;
        }
        gVideoState.mAudioWriteCount++;
        if (gVideoState.mAudioStarted == FALSE && gVideoState.mQueuedFrames >= gVideoState.mAudioStartFrameCount) {
            StartVideoAudio(MobiclipGetAudioRate(gVideoState.mPlayer), gVideoState.mAudioEntryLength);
            gVideoState.mAudioStarted = TRUE;
        }
    }
    if (gVideoState.mAudioStarted == TRUE || MobiclipGetAudioRate(gVideoState.mPlayer) == 0) {
        s32 queued = gVideoState.mAudioWriteCount - gVideoState.mAudioCallbackCount;
        if (gVideoState.mScreensOff != FALSE ||
            (queued <= gVideoState.mEntriesPerFrame * 3 && gVideoState.mLastFrameSkipped == FALSE &&
             MobiclipGetAudioRate(gVideoState.mPlayer) != 0)) {
            gVideoState.mQueuedFrames--;
            MobiclipSkipFrame(gVideoState.mPlayer);
            gVideoState.mLastFrameSkipped = TRUE;
        } else {
            gVideoState.mQueuedFrames--;
            MobiclipConvertFrame(gVideoState.mPlayer, GetImageLayerAddr(gVideoState.mLayer), 0x100, 0);
            gVideoState.mLastFrameSkipped = FALSE;
        }
    }
    return TRUE;
}

// Does nothing unless the audio has started.
void StopVideoAudio(void) {
    if (gVideoState.mAudioStarted != TRUE) {
        return;
    }
    SND_StopTimer(1, 0, 1, 0);
    SND_UnlockChannel(1, 0);
    SND_FlushCommand(1);
}

// Ends the movie: stops audio and the alarm, frees the ring and the player, closes the file, restores the screen.
void StopVideo(void) {
    if (!(gSystemState.mFlags & SYSTEM_VIDEO_PLAYING)) {
        return;
    }
    StopVideoAudio();
    OS_CancelAlarm(&gVideoState.mAlarm);
    Free(&gVideoState.mAudioBuffer);
    MobiclipDelete(gVideoState.mPlayer);
    FS_CloseFile(&gVideoState.mFile);
    FreeVramBanks(gVideoState.mLayer == 1 ? VRAM_USE_IMAGE_LAYER1 : VRAM_USE_IMAGE_LAYER2);
    TurnScreensOn();
    gSystemState.mFlags &= ~SYSTEM_VIDEO_PLAYING;
}

// Follows the lid while a movie plays. The test reads bit 15 of the shared key state: LID_CLOSED of
// HW_SHARED_BUTTONS, written as literals here because those defines are local to system_init.c.
// Lid closed and mScreensOff 0: switches the displays off (GX_DispOff) and clears bit 16 of 0x04001000; sets
// mScreensOff if PM_SetLCDPower(0) then returns TRUE.
// Lid open and mScreensOff 1: calls TurnScreensOn, then SND_SetMasterVolume(0x7f).
void UpdateScreensForLid(void) {
    if (((s32) (*(vu16 *) 0x27fffa8 & 0x8000)) >> 15 == 1) {
        if (gVideoState.mScreensOff != FALSE) {
            return;
        }
        OS_WaitVBlankIntr();
        GX_DispOff();
        reg_GXS_DB_DISPCNT &= ~0x10000;
        OS_WaitVBlankIntr();
        if (PM_SetLCDPower(0) != TRUE) {
            return;
        }
        gVideoState.mScreensOff = TRUE;
    } else {
        if (gVideoState.mScreensOff != TRUE) {
            return;
        }
        TurnScreensOn();
        SND_SetMasterVolume(0x7f);
    }
}

// Only when mScreensOff is 1 and PM_SetLCDPower(1) returns TRUE: switches the displays on, sets bit 16 of 0x04001000
// again and clears mScreensOff.
void TurnScreensOn(void) {
    if (gVideoState.mScreensOff != TRUE) {
        return;
    }
    if (PM_SetLCDPower(1) != TRUE) {
        return;
    }
    OS_WaitVBlankIntr();
    GX_DispOn();
    reg_GXS_DB_DISPCNT |= 0x10000;
    OS_WaitVBlankIntr();
    gVideoState.mScreensOff = FALSE;
}

// Whether the screens are currently off.
BOOL AreScreensOff(void) {
    return gVideoState.mScreensOff;
}

#pragma thumb on
