#include <nitro/snd.h>

void SND_StartTimer(u32 a, u32 b, u32 c, u32 d) {
    PushCommand_impl(0xc, a, b, c, d);
}

void SND_StopTimer(u32 a, u32 b, u32 c, u32 d) {
    int i;
    u32 mask = c;
    for (i = 0; i < 8 && mask != 0; i++, mask >>= 1) {
        if (mask & 1) {
            SNDi_IncAlarmId(i);
        }
    }
    PushCommand_impl(0xd, a, b, c, d);
}

void SND_SetupAlarm(u32 a, u32 b, u32 c, void (*callback)(void *), void *arg) {
    u32 tag = SNDi_SetAlarmHandler(a, callback, arg);
    PushCommand_impl(0x12, a, b, c, tag);
}

void SND_LockChannel(u32 a, u32 b) {
    PushCommand_impl(0x1a, a, b, 0, 0);
}

void SND_UnlockChannel(u32 a, u32 b) {
    PushCommand_impl(0x1b, a, b, 0, 0);
}

void SND_SetChannelTimer(u32 a, u32 b) {
    PushCommand_impl(0x13, a, b, 0, 0);
}

void SND_SetChannelVolume(u32 a, u32 b, u32 c) {
    PushCommand_impl(0x14, a, b, c, 0);
}

void SND_SetChannelPan(u32 a, u32 b) {
    PushCommand_impl(0x15, a, b, 0, 0);
}

void SND_SetupChannelPcm(u32 p0, u32 p1, u32 p2, u32 p3, u32 p4, u32 p5, u32 p6, u32 p7, u32 p8, u32 p9) {
    PushCommand_impl(0xe, p0 | (p8 << 16), p2, (p6 << 24) | (p7 << 22) | p5, (p3 << 26) | (p1 << 24) | (p9 << 16) | p4);
}

void SND_SetMasterVolume(u32 a) {
    PushCommand_impl(0x17, a, 0, 0, 0);
}

void PushCommand_impl(u32 id, u32 a, u32 b, u32 c, u32 d) {
    SNDCommand *cmd = SND_AllocCommand(1);
    if (cmd == NULL) {
        return;
    }
    cmd->id = id;
    cmd->arg[0] = a;
    cmd->arg[1] = b;
    cmd->arg[2] = c;
    cmd->arg[3] = d;
    SND_PushCommand(cmd);
}
