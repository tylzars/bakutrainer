#pragma once

#include "types.h"
#include <nitro/fs.h>

// Bytes of the file header, and the format version the player accepts.
#define MOBICLIP_HEADER_SIZE 0x30
#define MOBICLIP_VERSION 10
// Widest picture accepted, and the fewest pictures the player must be given to work with.
#define MOBICLIP_MAX_WIDTH 0x100
#define MOBICLIP_MIN_PLANES 6
// Bytes of decoder state per audio channel, and the slack after each stream buffer.
#define MOBICLIP_AUDIO_STRIDE 0x14f8
#define MOBICLIP_BUFFER_PAD 0x400

#ifdef __cplusplus

// Source of the video data. Every slot but the destructor is pure here.
struct ReaderBase {
    ReaderBase() {
        mSize = 0;
        mPos = 0;
    }
    virtual ~ReaderBase() {}
    virtual int Seek(void *addr) = 0;
    virtual int Read(void *dst, u32 size) = 0;
    virtual int StartAlignedRead(u8 *dst, u32 size) = 0;
    virtual void WaitForRead() = 0;
    virtual void Close() = 0;
    s32 mSize;
    s32 mPos;
};

// The video data read from an open file.
struct Reader : ReaderBase {
    static void *operator new(unsigned long size);
    static void operator delete(void *p);
    virtual ~Reader() {}
    virtual int Seek(void *addr);
    virtual int Read(void *dst, u32 size);
    virtual int StartAlignedRead(u8 *dst, u32 size);
    virtual void WaitForRead();
    virtual void Close();
    FSFile *file;
    u8 mAsyncReadPending;
};

// Decoder state; its first word is the read position in the frame being decoded.
struct Ctx {
    u8 *ptr;
    u32 mWidth;
    u32 mHeight;
    void *mPlanesY[6];
    void *mPlanesC[6];
    void *mCodeTable;
    void *mAltCodeTable;
    void *mClampTable;
    u8 mPad48[0x3b4 - 0x48];
    void *mCoefficientScale;
    u8 mPad3b8[0x454 - 0x3b8];
};

// Predictor and step index of one channel of 4-bit audio.
struct AdSt {
    s32 pred;
    s32 idx;
};

// Decoder state of one audio channel; the first two words depend on the audio type.
struct Chan {
    u8 *mInput;
    u32 mOutput;
    u8 mPad8[MOBICLIP_AUDIO_STRIDE - 8];
};

struct Player {
    Reader *mReader;       // 00
    char mMagic[6];        // 04
    u16 mVersion;          // 0a
    u32 mFrames;           // 0c
    u32 mWidth;            // 10
    u32 mHeight;           // 14
    u32 mRate;             // 18
    u16 mAudioType;        // 1c
    u16 mChannels;         // 1e
    u32 mAudioRate;           // 20
    u32 mMaxFrameSize;           // 24
    u32 mAudioTableOffset;           // 28
    u32 mTableOffset;           // 2c
    u32 mTableCount;           // 30
    Ctx *mCtx;             // 34
    int (*mDecodeFunc)(Ctx *); // 38
    void *mConvertY;         // 3c
    void *mConvertUV;         // 40
    void *mConvertDest;         // 44
    u32 mConvertStride;           // 48
    u32 mConvertWidth;           // 4c
    u32 mConvertHeight;           // 50
    void *mConvertTable;         // 54
    u8 *mAudio;            // 58
    u8 **mPlaneY;          // 5c
    u8 **mPlaneC;          // 60
    void **mPlaneCoefficientScales;        // 64
    void *mFilteredPlaneY;         // 68
    void *mFilteredPlaneC;         // 6c
    u8 *mBuf[2];           // 70
    u32 mFrameSize[2];        // 78
    u32 mFrameOffset[2];        // 80
    u32 mAudioBlockCount[2];        // 88
    s32 mCur;              // 90
    u8 *mTable;           // 94
    u32 mAdvancedFrames;           // 98
    u32 mConsumedFrames;           // 9c
    u32 mDecodedFrames;           // a0
    u32 mAdpcmStatePending;           // a4
    u32 mNumPlanes;        // a8
    u32 mPlaneIndices[6];        // ac
    u32 mConvertPlaneIndex;           // c4
    u32 mFrameAudioBlockCount;           // c8
    u32 mAudioBlocksRead;           // cc
    u32 mAudioChannelIndex;           // d0
    u32 mBase;             // d4
    static void *operator new(unsigned long size);
    static void operator delete(void *p);
    Player();
    ~Player();
};

extern "C" {

#else

typedef struct Player Player;
typedef struct Reader Reader;
typedef struct AdSt AdSt;
typedef struct Chan Chan;
typedef struct Ctx Ctx;

#endif

int MobiclipInit(Player *player, Reader *reader, u32 numPlanes);
Player *MobiclipCreate(FSFile *src, u32 numPlanes);
void MobiclipDelete(Player *player);
int MobiclipGetAudioRate(Player *player);
int MobiclipGetFrameRate(Player *player);
int MobiclipGetFrameCount(Player *player);
int MobiclipGetAudioBlockLength(Player *player);
int MobiclipNextFrame(Player *player);
int MobiclipDecodeFrame(Player *player);
int MobiclipConvertFrame(Player *player, void *dest, u32 rowLength, int filterMode);
int MobiclipSkipFrame(Player *player);
int MobiclipGetAudioBlockCount(Player *player);
int MobiclipReadAudioBlock(Player *player, void *buffer);
int PlayerInit(Player *player, Reader *reader, u32 numPlanes);
void PlayerRelease(Player *player);
int PlayerGetAudioRate(Player *player);
int PlayerGetFrameRate(Player *player);
int PlayerGetFrameCount(Player *player);
int PlayerGetAudioBlockLength(Player *player);
int PlayerNextFrame(Player *player);
int PlayerDecodeFrame(Player *player);
int PlayerConvertFrame(Player *player, void *dest, u32 rowLength, int filterMode);
int PlayerSkipFrame(Player *player);
int PlayerGetAudioBlockCount(Player *player);
int PlayerReadAudioBlock(Player *player, void *buffer);
int ReaderInit(Reader *reader, FSFile *file);
void ConvertPlanes(void *args);
u32 GetDecodeFuncSize(void);
u32 GetTableBufferSize(void);
void SetDecodeFuncBuffer(u8 *buffer, u32 size);
void SetTableBuffer(u8 *buffer, u32 size);
void *GetDecodeFunc(void);
void *GetCodeTable(void);
void *GetConvertTable(void);
void *GetClampTable(void);
void MobiclipSetAdpcmState(AdSt *state, u8 *header);
void MobiclipDecodeAdpcm(AdSt *state, u8 *in, int numBytes, u32 *out);

// Code table of the picture decoder, looked up by the next 12 bits of the stream. Each entry holds the code's
// length in bits 0-3, a 5-bit value in bits 4-8, a 6-bit value in bits 9-14 and a flag in bit 15. The two
// byte tables after it are added in the decoder's two escape forms: mValue5Add to the 5-bit value, by the flag and
// the 6-bit value; mValue6Add to the 6-bit value, by the flag and the 5-bit value.
typedef struct {
    /* 0000 */ u16 mCodes[0x1000];
    /* 2000 */ u8 mValue5Add[2][0x40];
    /* 2080 */ u8 mValue6Add[2][0x40];
} VideoCodeTable;

// The picture decoder's two code tables (Ctx.mAltCodeTable and, through a copy, Ctx.mCodeTable), and the tables of the
// picture filter, the colour conversion and the 4-bit audio.
extern const VideoCodeTable gMobiclipAltCodeTable;
extern const VideoCodeTable gMobiclipCodeTable;
extern const u32 gMobiclipType1FrameSizes[4];
extern const u8 gMobiclipClampTable[384];
extern const u8 gMobiclipConvertTable[768];
extern const s8 gMobiclipAdpcmIndexAdjust[];
extern const s16 gMobiclipAdpcmDiffScale[];

// Decoder entry points: picture decoder (run from a copy; returns the stream bytes used), picture filter (nine
// argument words), and the two audio channel decoders (each a jump to the assembly routine below it).
int MobiclipDecodePicture(Ctx *ctx);
void MobiclipFilterFrameEdges(void *args);
int MobiclipDecodeType1Frame(Chan *ch);
void MobiclipDecodeType2Block(Chan *ch);

#ifdef __cplusplus
}
#endif
