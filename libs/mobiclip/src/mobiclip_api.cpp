#include <mobiclip.h>
#include <nitro/fs.h>
#include <nitro/init.h>
#include <nitro/mi.h>

// Reads the file header and sets the player up; n is the number of pictures the decoder cycles through.
int MobiclipInit(Player *player, Reader *reader, u32 numPlanes) {
    OSi_ReferSymbol(BuildInfo.mMobiclipTag);
    return PlayerInit(player, reader, numPlanes);
}

// Opens a player on an open file; returns 0 and frees what it allocated when the file is not usable.
Player *MobiclipCreate(FSFile *src, u32 numPlanes) {
    Reader *reader;
    Player *player;
    reader = new Reader;
    if (reader == 0) {
        return 0;
    }
    if (ReaderInit(reader, src) == 0) {
        delete reader;
        return 0;
    }
    player = new Player;
    if (MobiclipInit(player, reader, numPlanes) == 0) {
        delete player;
        return 0;
    }
    return player;
}

void MobiclipDelete(Player *player) {
    if (player != 0) {
        delete player;
    }
}

int MobiclipGetAudioRate(Player *player) {
    if (player == 0) {
        return 0;
    }
    return PlayerGetAudioRate(player);
}

int MobiclipGetFrameRate(Player *player) {
    if (player == 0) {
        return 0;
    }
    return PlayerGetFrameRate(player);
}

int MobiclipGetFrameCount(Player *player) {
    if (player == 0) {
        return 0;
    }
    return PlayerGetFrameCount(player);
}

int MobiclipGetAudioBlockLength(Player *player) {
    if (player == 0) {
        return 0;
    }
    return PlayerGetAudioBlockLength(player);
}

int MobiclipNextFrame(Player *player) {
    if (player == 0) {
        return 0;
    }
    return PlayerNextFrame(player) == 1;
}

int MobiclipDecodeFrame(Player *player) {
    if (player == 0) {
        return 0;
    }
    return PlayerDecodeFrame(player) == 1;
}

int MobiclipConvertFrame(Player *player, void *dest, u32 rowLength, int filterMode) {
    if (player == 0) {
        return 0;
    }
    return PlayerConvertFrame(player, dest, rowLength, filterMode) == 1;
}

int MobiclipSkipFrame(Player *player) {
    if (player == 0) {
        return 0;
    }
    return PlayerSkipFrame(player) == 1;
}

int MobiclipGetAudioBlockCount(Player *player) {
    if (player == 0) {
        return 0;
    }
    return PlayerGetAudioBlockCount(player);
}

int MobiclipReadAudioBlock(Player *player, void *buffer) {
    if (player == 0) {
        return 0;
    }
    return PlayerReadAudioBlock(player, buffer) == 1;
}

// Ends a reader's lifetime without freeing it. Nothing calls it and the compiler drops it, but its
// destructor call emits ReaderBase's destructors here, after the other functions.
static void DestroyReader(ReaderBase *r) {
    r->~ReaderBase();
}
