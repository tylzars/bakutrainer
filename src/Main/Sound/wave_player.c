#include <Main/clib.h>
#include <nitro/fs.h>
#include <nitro/os.h>
#include <nitro/snd.h>
#include <Main/Sound/wave_player.h>
#include <Main/System/file_loader.h>
#include <Main/System/system_init.h>

WavePlayer gWavePlayer;

#pragma thumb off

int ClaimWaveChannel(int steal, u32 mask) {
    int second = 0;
    u32 i;
    u32 bit;

    for (;;) {
        for (i = 0; i < gWavePlayer.mChannelCount; i++) {
            bit = 1 << i;

            if ((mask & bit) && (gWavePlayer.mChannels[i].mUsed == FALSE || second == 1)) {
                WaveChannel *channel = &gWavePlayer.mChannels[i];

                if (channel->mUsed == TRUE) {
                    StopWaveChannels(bit);
                }
                channel->mUsed = TRUE;
                SND_LockChannel(bit, 0);
                return i;
            }
        }
        if (steal != 0) {
            second = 1;
            steal = 0;
            continue;
        }
        return i;
    }
}

#pragma thumb on

void PlayWaveBuffer(u32 id, int start, int volume, int repeat, int pan, u32 mask, WaveLoop *loop, const void *data,
                    int rate, u32 size, int mode) {
    WaveInfo info;
    info.mRate = rate;
    info.mUnk_02 = 1;
    info.mSize = size;
    info.mFormat = (mode == 1) ? 2 : 1;
    info.mUnk_0a = 0;
    PlayWaveData(&info, data, id | WAVE_ID_NO_FILE, start, volume, repeat, pan, mask, loop);
}

void PlayWave(int id, int volume, int repeat, int pan, u32 mask, WaveLoop *loop) {
    PlayWaveEx(id, 0, volume, repeat, pan, mask, loop);
}

void PlayWaveEx(u32 id, int start, int volume, int repeat, int pan, u32 mask, WaveLoop *loop) {
    PlayWaveData(NULL, FindOrLoadCachedFile((u16) id), id, start, volume, repeat, pan, mask, loop);
}

void PlayWaveData(const WaveInfo *info, const void *data, u32 id, int start, u32 volume, int repeat, int pan, u32 mask,
                  WaveLoop *loop) {
    WaveChannel *ch;
    u32 key;
    u32 size;
    u32 format;
    u32 mode;
    int index;
    u32 timer;
    u32 rate;
    u32 loopStart;
    const u8 *body;
    if ((u16) id == 0xffff) {
        OS_Terminate();
    }
    if (gSystemState.mUseWaves == 0) {
        return;
    }
    key = id & 0x4000ffff;
    index = ClaimWaveChannel((id & WAVE_ID_STEAL) ? 1 : 0, mask);
    if (index == gWavePlayer.mChannelCount) {
        return;
    }
    gWavePlayer.mChannels[index].mId = key;
    if (info == NULL) {
        const WaveHeader *hdr = data;
        if (hdr->mMagic != WAVE_FORMAT_MAGIC) {
            OS_Terminate();
        }
        rate = hdr->mRate;
        size = hdr->mSize;
        format = hdr->mFormat & 3;
        body = (const u8 *) data + sizeof(WaveHeader);
    } else {
        rate = info->mRate;
        size = info->mSize;
        format = info->mFormat & 3;
        body = data;
    }
    if (format == 0) {
        size >>= 2;
    }
    gWavePlayer.mChannels[index].mWave = data;
    ch = &gWavePlayer.mChannels[index];
    ch->mRepeat = repeat;
    timer = SOUND_TIMER_FOR_RATE(rate);
    loopStart = 0;
    ch->mScalesVolume = FALSE;
    gWavePlayer.mChannels[index].mTimer = timer;
    gWavePlayer.mChannels[index].mVolume = volume;
    ch->mFading = FALSE;
    if (start != 0) {
        start = rate * start / 60;
    }
    switch (format) {
        case 0:
            ch->mScalesVolume = TRUE;
            mode = 2;
            if (repeat == 1) {
                loopStart = 4;
            }
            break;
        case 1:
            mode = 1;
            start <<= 1;
            break;
        case 2:
            mode = 0;
            break;
    }
    if (size > start) {
        start &= ~3;
        size -= start;
        if (repeat == 1 && loop != NULL) {
            loopStart = loop->mStart >> 2;
            size = loop->mEnd - loop->mStart;
        }
        SND_SetupChannelPcm(index, mode, (u32) body + (start & ~1), (repeat == 1) ? 1 : 2, loopStart, size >> 2,
                            WAVE_COMMAND_VOLUME(volume), 0, timer, pan);
        SND_StartTimer(1 << index, 0, 0, 0);
        ch->mCommandTag = SND_GetCurrentCommandTag();
    }
}

void StopWaveChannels(u32 mask) {
    u32 i;
    if (mask != 0) {
        SND_StopTimer(mask, 0, 0, 0);
        SND_UnlockChannel(mask, 0);
        for (i = 0; i < gWavePlayer.mChannelCount; i++) {
            if (mask & (1 << i)) {
                ClearWaveChannel(i);
            }
        }
    }
}

BOOL StopWave(u32 id) {
    u32 mask = 0;
    u32 i;
    for (i = 0; i < gWavePlayer.mChannelCount; i++) {
        if (gWavePlayer.mChannels[i].mUsed == TRUE && id == gWavePlayer.mChannels[i].mId) {
            mask |= 1 << i;
        }
    }
    StopWaveChannels(mask);
    if (mask == 0) {
        return FALSE;
    }
    return TRUE;
}

BOOL IsWavePlaying(u32 id) {
    return FindWaveChannel(id, NULL);
}

BOOL FindWaveChannel(u32 id, int *index) {
    u32 i;
    for (i = 0; i < gWavePlayer.mChannelCount; i++) {
        if (gWavePlayer.mChannels[i].mUsed == TRUE && id == gWavePlayer.mChannels[i].mId) {
            if (index != NULL) {
                *index = i;
            }
            return TRUE;
        }
    }
    return FALSE;
}

// Sets the volume of the channels playing id. Its only caller is UpdateWaves' fade branch.
void SetWaveVolume(u32 id, u32 volume) {
    u32 i;
    u32 mask = 0;
    for (i = 0; i < gWavePlayer.mChannelCount; i++) {
        if (gWavePlayer.mChannels[i].mUsed == TRUE && id == gWavePlayer.mChannels[i].mId) {
            mask |= 1 << i;
        }
    }
    if (mask != 0) {
        u32 out = volume;
        for (i = 0; i < gWavePlayer.mChannelCount; i++) {
            // Tests the channel number itself against the mask, not its bit.
            if ((mask & i) && gWavePlayer.mChannels[i].mScalesVolume == TRUE) {
                out = volume * 0x30 >> 8;
                gWavePlayer.mChannels[i].mVolume = out;
            }
        }
        SND_SetChannelVolume(mask, WAVE_COMMAND_VOLUME(out), 0);
    }
}

void StopAllWaves(void) {
    u32 mask = 0;
    u32 i;
    for (i = 0; i < gWavePlayer.mChannelCount; i++) {
        if (gWavePlayer.mChannels[i].mUsed == TRUE) {
            mask |= 1 << i;
        }
    }
    StopWaveChannels(mask);
}

void UpdateWaves(void) {
    u32 mask = 0;
    u32 busy = SND_GetChannelStatus();
    u32 i;
    WaveChannel *channel;
    for (i = 0; i < gWavePlayer.mChannelCount; i++) {
        channel = &gWavePlayer.mChannels[i];
        // Never runs: mFading is only ever 0.
        if (channel->mFading && channel->mVolume != 0) {
            u32 volume = channel->mVolume;
            channel->mVolume = volume - 1;
            SetWaveVolume(channel->mId, volume);
        }
        if (channel->mUsed == TRUE) {
            if ((channel->mRepeat == FALSE || gSystemState.mUseWaves == 0) && (busy & (1 << i)) == 0 &&
                SND_IsFinishedCommandTag(channel->mCommandTag) == 1) {
                mask |= 1 << i;
            } else if ((channel->mId & WAVE_ID_NO_FILE) == 0) {
                if (FindOrLoadCachedFile(channel->mId) != channel->mWave) {
                    mask |= 1 << i;
                }
            }
        }
    }
    if (mask != 0) {
        StopWaveChannels(mask);
    }
    while (SND_RecvCommandReply(0) != 0) {
    }
    SND_FlushCommand(2);
}

void DrainCommandReplies(void) {
    while (SND_RecvCommandReply(0) != 0) {
    }
}

// Frees a channel: clears mUsed, mKeepAlive and mWave; the other fields keep their values.
void ClearWaveChannel(u32 index) {
    WaveChannel *channel = &gWavePlayer.mChannels[index];
    channel->mUsed = FALSE;
    gWavePlayer.mChannels[index].mKeepAlive = 0;
    gWavePlayer.mChannels[index].mWave = NULL;
}

// Sets the channel count (16, or mRequestedChannelCount while a song is loaded), sets flag 0x2000 and frees every
// channel. In this build it runs once, at boot, before any song and before flag 0x2000 is set, so the
// mRequestedChannelCount branch never runs.
void InitWavePlayer(void) {
    u32 i;
    StopWavePlayer();
    if ((gSystemState.mFlags & SYSTEM_TRACK_LOADED) == 0) {
        gWavePlayer.mChannelCount = 0x10;
    } else {
        gWavePlayer.mChannelCount = gWavePlayer.mRequestedChannelCount;
    }
    gSystemState.mFlags |= SYSTEM_WAVE_PLAYER_READY;
    SND_Init();
    for (i = 0; i < gWavePlayer.mChannelCount; i++) {
        ClearWaveChannel(i);
    }
}

// Stops every wave and clears flag 0x2000. Never does anything in this build: InitWavePlayer, its only caller, runs
// before the flag is set.
void StopWavePlayer(void) {
    if (gSystemState.mFlags & SYSTEM_WAVE_PLAYER_READY) {
        StopAllWaves();
        gSystemState.mFlags &= ~SYSTEM_WAVE_PLAYER_READY;
    }
}

// Makes mChannelCount equal to mRequestedChannelCount, freeing the added channels or stopping the removed ones. Its
// only caller PlayTrack sets flag 0x1000000 first, and flag 0x2000 stays set from boot, so in this build the first
// two branches never run.
void RefreshWaveChannelCount(void) {
    u32 i;
    u32 cur;
    u32 want;
    u32 mask;
    if ((gSystemState.mFlags & SYSTEM_WAVE_PLAYER_READY) == 0) {
        InitWavePlayer();
        return;
    }
    if ((gSystemState.mFlags & SYSTEM_TRACK_LOADED) == 0) {
        gWavePlayer.mRequestedChannelCount = 0x10;
        for (i = gWavePlayer.mChannelCount; i < gWavePlayer.mRequestedChannelCount; i++) {
            ClearWaveChannel(i);
        }
        gWavePlayer.mChannelCount = gWavePlayer.mRequestedChannelCount;
        return;
    }
    want = gWavePlayer.mRequestedChannelCount;
    cur = gWavePlayer.mChannelCount;
    if (cur == want) {
        return;
    }
    if (cur < want) {
        for (; cur < gWavePlayer.mRequestedChannelCount; cur++) {
            ClearWaveChannel(cur);
        }
        gWavePlayer.mChannelCount = gWavePlayer.mRequestedChannelCount;
    } else {
        mask = 0;
        for (i = want; i < cur; i++) {
            mask |= 1 << i;
        }
        StopWaveChannels(mask);
        gWavePlayer.mChannelCount = gWavePlayer.mRequestedChannelCount;
    }
}

#define WAVE_STREAM_ID 0x4d2
#define WAVE_STREAM_KEY (WAVE_ID_NO_FILE | WAVE_STREAM_ID)

// With repeat 0 the same as PlayWave. Otherwise, if id is not playing, plays it and marks its repeating channels. If
// it plays, renews the mark of its first repeating channel and sends the pan and a changed volume. A caller keeps the
// wave by calling this every frame: UpdateKeepAliveWaves stops a channel whose mark was not renewed.
void PlayWaveKeepAlive(int id, int volume, int repeat, int pan, int mask, int loop) {
    u32 i;
    u32 bit;
    u32 index;
    if (repeat == 0) {
        PlayWave(id, volume, repeat, pan, mask, (WaveLoop *) loop);
        return;
    }
    if (IsWavePlaying(id) == FALSE) {
        PlayWave(id, volume, repeat, pan, mask, (WaveLoop *) loop);
        for (i = 0; i < gWavePlayer.mChannelCount; i++) {
            WaveChannel *channel = &gWavePlayer.mChannels[i];
            if (id == channel->mId && channel->mRepeat == TRUE) {
                channel->mKeepAlive = WAVE_KEEP_ALIVE_RENEWED;
            }
        }
        return;
    }
    for (i = 0; i < gWavePlayer.mChannelCount; i++) {
        WaveChannel *channel = &gWavePlayer.mChannels[i];
        if (id == channel->mId && channel->mRepeat == TRUE) {
            index = i;
            gWavePlayer.mChannels[index].mKeepAlive = WAVE_KEEP_ALIVE_RENEWED;
            bit = 1 << i;
            SND_SetChannelPan(bit, pan);
            if (volume != gWavePlayer.mChannels[index].mVolume) {
                if (gWavePlayer.mChannels[index].mScalesVolume == TRUE) {
                    volume = ((u32) volume * 0x30) >> 8;
                }
                SND_SetChannelVolume(bit, WAVE_COMMAND_VOLUME((u32) volume), 0);
                gWavePlayer.mChannels[index].mVolume = volume;
            }
            return;
        }
    }
}

void UpdateKeepAliveWaves(void) {
    u32 mask = 0;
    u32 i;
    for (i = 0; i < gWavePlayer.mChannelCount; i++) {
        WaveChannel *channel = &gWavePlayer.mChannels[i];
        if (channel->mKeepAlive == WAVE_KEEP_ALIVE_NOT_RENEWED) {
            mask |= 1 << i;
        } else if (channel->mKeepAlive == WAVE_KEEP_ALIVE_RENEWED) {
            channel->mKeepAlive = WAVE_KEEP_ALIVE_NOT_RENEWED;
        }
    }
    StopWaveChannels(mask);
}

// Sends the timer of the last active channel playing id, scaled by scale / 0x100, to all of them (mTimer is not
// changed). Never called in this build: PlaySeEx calls it only for a scale other than 0x100, and PlaySe, the only
// caller of PlaySeEx, passes 0x100.
void ScaleWaveTimer(int id, int scale) {
    int i;
    u32 mask = 0;
    u32 timer = 0;
    for (i = 0; i < (u32) gWavePlayer.mChannelCount; i++) {
        WaveChannel *channel = &gWavePlayer.mChannels[i];
        if (channel->mUsed == TRUE && id == channel->mId) {
            mask |= 1 << i;
            timer = channel->mTimer;
        }
    }
    SND_SetChannelTimer(mask, (timer * (u32) scale) >> 8);
}

void OpenWaveStream(WaveStream *stream, const char *name, u32 rate) {
    if (gWavePlayer.mStreamOpen != FALSE) {
        OS_Terminate();
    }
    gWavePlayer.mStreamOpen = TRUE;
    gWavePlayer.mStream = stream;
    if (FS_OpenFile(&stream->mFile, name) != 1) {
        OS_Terminate();
    }
    strcpy(stream->mName, name);
    stream->mRate = rate;
    stream->mChunk = stream->mRate * 2;
    stream->mBuffer = Alloc(stream->mChunk * 4);
    stream->mCurrent = -1;
    stream->mPause = 0;
    stream->mPlayFrames = 0;
}

void CloseWaveStream(WaveStream *stream) {
    if (gWavePlayer.mStreamOpen != TRUE) {
        OS_Terminate();
    }
    StopWave(WAVE_STREAM_KEY);
    FS_CloseFile(&stream->mFile);
    Free(&stream->mBuffer);
    gWavePlayer.mStreamOpen = FALSE;
}

void UpdateWaveStream(WaveStream *stream) {
    if (gWavePlayer.mStreamOpen != TRUE) {
        OS_Terminate();
    }
    if (stream->mPause != 1) {
        if (stream->mPause == 0) {
            if (stream->mCurrent == -1) {
                stream->mCurrent = 0;
                FS_SeekFile(&stream->mFile, 0, 0);
                FS_ReadFile(&stream->mFile, stream->mBuffer + stream->mCurrent * stream->mChunk, stream->mChunk);
                PlayWaveBuffer(WAVE_STREAM_ID, 0, 100, 1, 0x40, 0xfffe, NULL, stream->mBuffer, stream->mRate,
                               stream->mChunk * 4, 1);
            } else {
                s32 next = (stream->mCurrent + 1) % 4;
                u32 playChunk = (((stream->mRate << 8) / 60 * stream->mPlayFrames >> 8) / stream->mChunk) & 3;
                if (next != playChunk) {
                    u32 got;
                    stream->mCurrent = next;
                    got = FS_ReadFile(&stream->mFile, stream->mBuffer + stream->mCurrent * stream->mChunk,
                                      stream->mChunk);
                    if (got < stream->mChunk) {
                        FS_SeekFile(&stream->mFile, 0, 0);
                        FS_ReadFile(&stream->mFile, stream->mBuffer + got + stream->mCurrent * stream->mChunk,
                                    stream->mChunk - got);
                    }
                }
            }
            stream->mPlayFrames++;
        } else {
            ResumeWaveStream(stream);
        }
    }
}

void PauseWaveStream(WaveStream *stream) {
    int index;
    u32 replyFlags;
    if (gWavePlayer.mStreamOpen != TRUE) {
        OS_Terminate();
    }
    if (stream->mPause == 0) {
        FindWaveChannel(WAVE_STREAM_KEY, &index);
        stream->mPause = 1;
        SND_SetChannelTimer(1 << index, 0);
        SND_SetChannelVolume(1 << index, 0, 0);
        replyFlags = 0;
        while (SND_RecvCommandReply(replyFlags) != 0) {
        }
        SND_FlushCommand(2);
        gWavePlayer.mStreamPaused = TRUE;
    }
}

void ResumeWaveStream(WaveStream *stream) {
    int index;
    u32 replyFlags;
    if (gWavePlayer.mStreamOpen != TRUE) {
        OS_Terminate();
    }
    if (stream->mPause == 0) {
        return;
    }
    if (stream->mPause < 0x3c) {
        stream->mPause++;
        return;
    }
    FindWaveChannel(WAVE_STREAM_KEY, &index);
    stream->mPause = 0;
    SND_SetChannelTimer(1 << index, gWavePlayer.mChannels[index].mTimer);
    SND_SetChannelVolume(1 << index, WAVE_COMMAND_VOLUME(gWavePlayer.mChannels[index].mVolume), 0);
    replyFlags = 0;
    while (SND_RecvCommandReply(replyFlags) != 0) {
    }
    SND_FlushCommand(2);
    gWavePlayer.mStreamPaused = FALSE;
}
