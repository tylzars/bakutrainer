#include <nitro/snd.h>

// Starts the channels, captures and alarms in the three bit masks together.
void SND_StartTimer(u32 chBitMask, u32 capBitMask, u32 alarmBitMask, u32 flags) {
    PushCommand_impl(0xc, chBitMask, capBitMask, alarmBitMask, flags);
}

// Counts up the id of each alarm in alarmBitMask, then stops the channels, captures and alarms in the three bit masks.
void SND_StopTimer(u32 chBitMask, u32 capBitMask, u32 alarmBitMask, u32 flags) {
    int alarmNo;
    u32 mask;

    mask = alarmBitMask;
    for (alarmNo = 0; alarmNo < 8 && mask != 0; alarmNo++, mask >>= 1) {
        if (mask & 1) {
            SNDi_IncAlarmId(alarmNo);
        }
    }
    PushCommand_impl(0xd, chBitMask, capBitMask, alarmBitMask, flags);
}

// Stores handler and arg for the alarm and sends its timing; the alarm id byte that SNDi_SetAlarmHandler returns goes
// with it.
void SND_SetupAlarm(u32 alarmNo, u32 tick, u32 period, void (*callback)(void *), void *arg) {
    u32 id = SNDi_SetAlarmHandler(alarmNo, callback, arg);
    PushCommand_impl(0x12, alarmNo, tick, period, id);
}

// Locks the channels in chBitMask.
void SND_LockChannel(u32 chBitMask, u32 flags) {
    PushCommand_impl(0x1a, chBitMask, flags, 0, 0);
}

// Unlocks the channels in chBitMask.
void SND_UnlockChannel(u32 chBitMask, u32 flags) {
    PushCommand_impl(0x1b, chBitMask, flags, 0, 0);
}

void SND_SetChannelTimer(u32 a, u32 b) {
    PushCommand_impl(0x13, a, b, 0, 0);
}

// Sets the volume and data shift of the channels in chBitMask.
void SND_SetChannelVolume(u32 chBitMask, u32 volume, u32 shift) {
    PushCommand_impl(0x14, chBitMask, volume, shift, 0);
}

void SND_SetChannelPan(u32 a, u32 b) {
    PushCommand_impl(0x15, a, b, 0, 0);
}

// Sets up channel chNo to play PCM wave data; the settings are packed into the last three words.
void SND_SetupChannelPcm(u32 chNo, u32 format, const void *dataaddr, u32 loop, u32 loopStart, u32 loopLen, u32 volume,
                         u32 shift, u32 timer, u32 pan) {
    PushCommand_impl(0xe, chNo | (timer << 16), dataaddr, (volume << 24) | (shift << 22) | loopLen,
                     (loop << 26) | (format << 24) | (pan << 16) | loopStart);
}

// Sets the master volume.
void SND_SetMasterVolume(u32 volume) {
    PushCommand_impl(0x17, volume, 0, 0, 0);
}

// Takes a command record, fills in the id and four arguments and queues it.
void PushCommand_impl(u32 id, u32 firstArg, u32 secondArg, u32 thirdArg, u32 fourthArg) {
    SNDCommand *command = SND_AllocCommand(1);
    if (command == NULL) {
        return;
    }
    command->id = id;
    command->arg[0] = firstArg;
    command->arg[1] = secondArg;
    command->arg[2] = thirdArg;
    command->arg[3] = fourthArg;
    SND_PushCommand(command);
}
