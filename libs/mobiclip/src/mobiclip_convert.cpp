#include <mobiclip.h>
#include <nitro/mi.h>

// Step index change for each 4-bit audio sample (indexed by its low three bits).
const s8 gMobiclipAdpcmIndexAdjust[16] = {
    -1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8,
};

// Step size for each step index of the 4-bit audio.
const s16 gMobiclipAdpcmDiffScale[89] = {
    7,    8,     9,     10,    11,    12,    13,    14,    16,    17,    19,    21,    23,    25,    28,
    31,   34,    37,    41,    45,    50,    55,    60,    66,    73,    80,    88,    97,    107,   118,
    130,  143,   157,   173,   190,   209,   230,   253,   279,   307,   337,   371,   408,   449,   494,
    544,  598,   658,   724,   796,   876,   963,   1060,  1166,  1282,  1411,  1552,  1707,  1878,  2066,
    2272, 2499,  2749,  3024,  3327,  3660,  4026,  4428,  4871,  5358,  5894,  6484,  7132,  7845,  8630,
    9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767,
};

// YUV-to-RGB555 conversion (hand-written assembly): args points at {Y, UV, dst, stride, width, height, table}.
// Y rows are 0x100 bytes apart; each U/V row (0x100 bytes, U in the first 0x80, V in the second) serves two Y
// rows, one U/V pair per 2x2 pixels. Output pixels are 16-bit with bit 15 set. The loops take 16 pixels and two
// rows per pass.
// Not compiled: saves ip (r12) with r4-r11 and lr. A compiled function saves r12 only as an interrupt function,
// which saves every register among r0-r7 it writes; this one writes r0-r3 and does not save them.
// clang-format off
asm void ConvertPlanes(void *args) {
    // save the registers; unpack the argument block
    stmfd sp!, {r4, r5, r6, r7, r8, r9, r10, r11, ip, lr}
    ldr r8, [r0, #0xc]              // stride: bytes per output row
    ldr r9, [r0, #0x10]             // width in pixels
    ldr r10, [r0, #0x14]            // height in pixels
    ldr r3, [r0, #0x18]             // lookup table
    mov r4, #0x100
    rsb r5, r9, r4, lsl #1          // Y step to the next row pair: 0x200 - width
    sub r6, r4, r9, lsr #1          // U/V step to the next row: 0x100 - width / 2
    sub r7, r8, r9
    mov r7, r7, lsl #1              // output step over the second row: 2 * (stride - width)
    stmfd sp!, {r5, r6, r7, r8, r9, r10} // kept on the stack for the whole call
    ldr r1, [r0, #4]                // r1 = U/V
    ldr r2, [r0, #8]                // r2 = output, first row of the pair
    ldr r0, [r0, #0]                // r0 = Y
    add r3, r3, #0x100              // r3 = table + 0x100, indexed with signed offsets
    add lr, r2, r8                  // lr = output, second row of the pair
    // one pass per pair of rows
row_pair:
    str r10, [sp, #-4]!             // save the rows left
    ldr r10, [sp, #0x14]            // r10 = pixels left in this row pair
pixel_block:
    // 16 pixels per pass, as eight 2x2 blocks. Each block shares one U and one V byte: three table bases
    // are formed from them, each indexed by a Y byte, and the three results are packed into one 16-bit
    // pixel. Two of the four pixels use Y - 4.
    ldrb r5, [r1], #0x80            // U
    ldrb r6, [r1], #-0x7f           // V, 0x80 bytes after U; r1 moves on to the next U
    ldrb r4, [r0], #1               // Y, first row, left pixel
    sub r5, r5, #0x80               // u = U - 0x80
    sub r6, r6, #0x80               // v = V - 0x80
    add r7, r3, r6                  // r7 = table + v
    sub r6, r5, r6
    add r6, r6, r3                  // r6 = table + u - v
    sub r5, r6, r5, lsl #1          // r5 = table - u - v
    ldrb r8, [r7, r4]               // each base indexed by Y
    ldrb r11, [r6, r4]
    ldrb ip, [r5, r4]
    ldrb r4, [r0], #0xff            // Y, first row, right pixel; r0 moves to the second row
    add r8, r11, r8, lsl #5         // r6 lookup in bits 0-4, r7 in bits 5-9
    add r8, r8, ip, lsl #10         // r5 in bits 10-14
    orr r8, r8, #0x8000             // and bit 15
    sub r4, r4, #4                  // this pixel uses Y - 4
    ldrb r9, [r7, r4]
    ldrb r11, [r6, r4]
    ldrb ip, [r5, r4]
    ldrb r4, [r0], #1               // Y, second row, left pixel
    add r8, r8, r9, lsl #21         // same packing for the upper halfword
    add r8, r8, r11, lsl #16
    add r8, r8, ip, lsl #26
    orr r8, r8, #0x80000000         // bit 31
    str r8, [r2], #4                // two pixels to the first row
    sub r4, r4, #4                  // this pixel uses Y - 4 too
    ldrb r8, [r7, r4]
    ldrb r11, [r6, r4]
    ldrb ip, [r5, r4]
    ldrb r4, [r0], #-0xff           // Y, second row, right pixel; r0 back to the first row, next pair of columns
    add r8, r11, r8, lsl #5
    add r8, r8, ip, lsl #10
    orr r8, r8, #0x8000
    ldrb r9, [r7, r4]
    ldrb r11, [r6, r4]
    ldrb ip, [r5, r4]
    add r8, r8, r9, lsl #21
    add r8, r8, r11, lsl #16
    add r8, r8, ip, lsl #26
    orr r8, r8, #0x80000000
    str r8, [lr], #4                // two pixels to the second row
    // block 2: the same, two columns on
    ldrb r5, [r1], #0x80
    ldrb r6, [r1], #-0x7f
    ldrb r4, [r0], #1
    sub r5, r5, #0x80
    sub r6, r6, #0x80
    add r7, r3, r6
    sub r6, r5, r6
    add r6, r6, r3
    sub r5, r6, r5, lsl #1
    ldrb r8, [r7, r4]
    ldrb r11, [r6, r4]
    ldrb ip, [r5, r4]
    ldrb r4, [r0], #0xff
    add r8, r11, r8, lsl #5
    add r8, r8, ip, lsl #10
    orr r8, r8, #0x8000
    sub r4, r4, #4
    ldrb r9, [r7, r4]
    ldrb r11, [r6, r4]
    ldrb ip, [r5, r4]
    ldrb r4, [r0], #1
    add r8, r8, r9, lsl #21
    add r8, r8, r11, lsl #16
    add r8, r8, ip, lsl #26
    orr r8, r8, #0x80000000
    str r8, [r2], #4
    sub r4, r4, #4
    ldrb r8, [r7, r4]
    ldrb r11, [r6, r4]
    ldrb ip, [r5, r4]
    ldrb r4, [r0], #-0xff
    add r8, r11, r8, lsl #5
    add r8, r8, ip, lsl #10
    orr r8, r8, #0x8000
    ldrb r9, [r7, r4]
    ldrb r11, [r6, r4]
    ldrb ip, [r5, r4]
    add r8, r8, r9, lsl #21
    add r8, r8, r11, lsl #16
    add r8, r8, ip, lsl #26
    orr r8, r8, #0x80000000
    str r8, [lr], #4
    // block 3: the same, two columns on
    ldrb r5, [r1], #0x80
    ldrb r6, [r1], #-0x7f
    ldrb r4, [r0], #1
    sub r5, r5, #0x80
    sub r6, r6, #0x80
    add r7, r3, r6
    sub r6, r5, r6
    add r6, r6, r3
    sub r5, r6, r5, lsl #1
    ldrb r8, [r7, r4]
    ldrb r11, [r6, r4]
    ldrb ip, [r5, r4]
    ldrb r4, [r0], #0xff
    add r8, r11, r8, lsl #5
    add r8, r8, ip, lsl #10
    orr r8, r8, #0x8000
    sub r4, r4, #4
    ldrb r9, [r7, r4]
    ldrb r11, [r6, r4]
    ldrb ip, [r5, r4]
    ldrb r4, [r0], #1
    add r8, r8, r9, lsl #21
    add r8, r8, r11, lsl #16
    add r8, r8, ip, lsl #26
    orr r8, r8, #0x80000000
    str r8, [r2], #4
    sub r4, r4, #4
    ldrb r8, [r7, r4]
    ldrb r11, [r6, r4]
    ldrb ip, [r5, r4]
    ldrb r4, [r0], #-0xff
    add r8, r11, r8, lsl #5
    add r8, r8, ip, lsl #10
    orr r8, r8, #0x8000
    ldrb r9, [r7, r4]
    ldrb r11, [r6, r4]
    ldrb ip, [r5, r4]
    add r8, r8, r9, lsl #21
    add r8, r8, r11, lsl #16
    add r8, r8, ip, lsl #26
    orr r8, r8, #0x80000000
    str r8, [lr], #4
    // block 4: the same, two columns on
    ldrb r5, [r1], #0x80
    ldrb r6, [r1], #-0x7f
    ldrb r4, [r0], #1
    sub r5, r5, #0x80
    sub r6, r6, #0x80
    add r7, r3, r6
    sub r6, r5, r6
    add r6, r6, r3
    sub r5, r6, r5, lsl #1
    ldrb r8, [r7, r4]
    ldrb r11, [r6, r4]
    ldrb ip, [r5, r4]
    ldrb r4, [r0], #0xff
    add r8, r11, r8, lsl #5
    add r8, r8, ip, lsl #10
    orr r8, r8, #0x8000
    sub r4, r4, #4
    ldrb r9, [r7, r4]
    ldrb r11, [r6, r4]
    ldrb ip, [r5, r4]
    ldrb r4, [r0], #1
    add r8, r8, r9, lsl #21
    add r8, r8, r11, lsl #16
    add r8, r8, ip, lsl #26
    orr r8, r8, #0x80000000
    str r8, [r2], #4
    sub r4, r4, #4
    ldrb r8, [r7, r4]
    ldrb r11, [r6, r4]
    ldrb ip, [r5, r4]
    ldrb r4, [r0], #-0xff
    add r8, r11, r8, lsl #5
    add r8, r8, ip, lsl #10
    orr r8, r8, #0x8000
    ldrb r9, [r7, r4]
    ldrb r11, [r6, r4]
    ldrb ip, [r5, r4]
    add r8, r8, r9, lsl #21
    add r8, r8, r11, lsl #16
    add r8, r8, ip, lsl #26
    orr r8, r8, #0x80000000
    str r8, [lr], #4
    // block 5: the same, two columns on
    ldrb r5, [r1], #0x80
    ldrb r6, [r1], #-0x7f
    ldrb r4, [r0], #1
    sub r5, r5, #0x80
    sub r6, r6, #0x80
    add r7, r3, r6
    sub r6, r5, r6
    add r6, r6, r3
    sub r5, r6, r5, lsl #1
    ldrb r8, [r7, r4]
    ldrb r11, [r6, r4]
    ldrb ip, [r5, r4]
    ldrb r4, [r0], #0xff
    add r8, r11, r8, lsl #5
    add r8, r8, ip, lsl #10
    orr r8, r8, #0x8000
    sub r4, r4, #4
    ldrb r9, [r7, r4]
    ldrb r11, [r6, r4]
    ldrb ip, [r5, r4]
    ldrb r4, [r0], #1
    add r8, r8, r9, lsl #21
    add r8, r8, r11, lsl #16
    add r8, r8, ip, lsl #26
    orr r8, r8, #0x80000000
    str r8, [r2], #4
    sub r4, r4, #4
    ldrb r8, [r7, r4]
    ldrb r11, [r6, r4]
    ldrb ip, [r5, r4]
    ldrb r4, [r0], #-0xff
    add r8, r11, r8, lsl #5
    add r8, r8, ip, lsl #10
    orr r8, r8, #0x8000
    ldrb r9, [r7, r4]
    ldrb r11, [r6, r4]
    ldrb ip, [r5, r4]
    add r8, r8, r9, lsl #21
    add r8, r8, r11, lsl #16
    add r8, r8, ip, lsl #26
    orr r8, r8, #0x80000000
    str r8, [lr], #4
    // block 6: the same, two columns on
    ldrb r5, [r1], #0x80
    ldrb r6, [r1], #-0x7f
    ldrb r4, [r0], #1
    sub r5, r5, #0x80
    sub r6, r6, #0x80
    add r7, r3, r6
    sub r6, r5, r6
    add r6, r6, r3
    sub r5, r6, r5, lsl #1
    ldrb r8, [r7, r4]
    ldrb r11, [r6, r4]
    ldrb ip, [r5, r4]
    ldrb r4, [r0], #0xff
    add r8, r11, r8, lsl #5
    add r8, r8, ip, lsl #10
    orr r8, r8, #0x8000
    sub r4, r4, #4
    ldrb r9, [r7, r4]
    ldrb r11, [r6, r4]
    ldrb ip, [r5, r4]
    ldrb r4, [r0], #1
    add r8, r8, r9, lsl #21
    add r8, r8, r11, lsl #16
    add r8, r8, ip, lsl #26
    orr r8, r8, #0x80000000
    str r8, [r2], #4
    sub r4, r4, #4
    ldrb r8, [r7, r4]
    ldrb r11, [r6, r4]
    ldrb ip, [r5, r4]
    ldrb r4, [r0], #-0xff
    add r8, r11, r8, lsl #5
    add r8, r8, ip, lsl #10
    orr r8, r8, #0x8000
    ldrb r9, [r7, r4]
    ldrb r11, [r6, r4]
    ldrb ip, [r5, r4]
    add r8, r8, r9, lsl #21
    add r8, r8, r11, lsl #16
    add r8, r8, ip, lsl #26
    orr r8, r8, #0x80000000
    str r8, [lr], #4
    // block 7: the same, two columns on
    ldrb r5, [r1], #0x80
    ldrb r6, [r1], #-0x7f
    ldrb r4, [r0], #1
    sub r5, r5, #0x80
    sub r6, r6, #0x80
    add r7, r3, r6
    sub r6, r5, r6
    add r6, r6, r3
    sub r5, r6, r5, lsl #1
    ldrb r8, [r7, r4]
    ldrb r11, [r6, r4]
    ldrb ip, [r5, r4]
    ldrb r4, [r0], #0xff
    add r8, r11, r8, lsl #5
    add r8, r8, ip, lsl #10
    orr r8, r8, #0x8000
    sub r4, r4, #4
    ldrb r9, [r7, r4]
    ldrb r11, [r6, r4]
    ldrb ip, [r5, r4]
    ldrb r4, [r0], #1
    add r8, r8, r9, lsl #21
    add r8, r8, r11, lsl #16
    add r8, r8, ip, lsl #26
    orr r8, r8, #0x80000000
    str r8, [r2], #4
    sub r4, r4, #4
    ldrb r8, [r7, r4]
    ldrb r11, [r6, r4]
    ldrb ip, [r5, r4]
    ldrb r4, [r0], #-0xff
    add r8, r11, r8, lsl #5
    add r8, r8, ip, lsl #10
    orr r8, r8, #0x8000
    ldrb r9, [r7, r4]
    ldrb r11, [r6, r4]
    ldrb ip, [r5, r4]
    add r8, r8, r9, lsl #21
    add r8, r8, r11, lsl #16
    add r8, r8, ip, lsl #26
    orr r8, r8, #0x80000000
    str r8, [lr], #4
    // block 8: the same, two columns on
    ldrb r5, [r1], #0x80
    ldrb r6, [r1], #-0x7f
    ldrb r4, [r0], #1
    sub r5, r5, #0x80
    sub r6, r6, #0x80
    add r7, r3, r6
    sub r6, r5, r6
    add r6, r6, r3
    sub r5, r6, r5, lsl #1
    ldrb r8, [r7, r4]
    ldrb r11, [r6, r4]
    ldrb ip, [r5, r4]
    ldrb r4, [r0], #0xff
    add r8, r11, r8, lsl #5
    add r8, r8, ip, lsl #10
    orr r8, r8, #0x8000
    sub r4, r4, #4
    ldrb r9, [r7, r4]
    ldrb r11, [r6, r4]
    ldrb ip, [r5, r4]
    ldrb r4, [r0], #1
    add r8, r8, r9, lsl #21
    add r8, r8, r11, lsl #16
    add r8, r8, ip, lsl #26
    orr r8, r8, #0x80000000
    str r8, [r2], #4
    sub r4, r4, #4
    ldrb r8, [r7, r4]
    ldrb r11, [r6, r4]
    ldrb ip, [r5, r4]
    ldrb r4, [r0], #-0xff
    add r8, r11, r8, lsl #5
    add r8, r8, ip, lsl #10
    orr r8, r8, #0x8000
    ldrb r9, [r7, r4]
    ldrb r11, [r6, r4]
    ldrb ip, [r5, r4]
    add r8, r8, r9, lsl #21
    add r8, r8, r11, lsl #16
    add r8, r8, ip, lsl #26
    orr r8, r8, #0x80000000
    str r8, [lr], #4
    subs r10, r10, #16              // 16 pixels done
    bgt pixel_block
    ldr r10, [sp], #4               // rows left
    // next row pair: advance Y, U/V and both output rows by the saved steps
    ldr r5, [sp, #0]
    ldr r6, [sp, #4]
    ldr r7, [sp, #8]
    add r0, r0, r5
    add r1, r1, r6
    add r2, r2, r7
    add lr, lr, r7
    subs r10, r10, #2               // two rows done
    bgt row_pair
    add sp, sp, #0x18               // drop the six saved values
    ldmfd sp!, {r4, r5, r6, r7, r8, r9, r10, r11, ip, pc}
}
// clang-format on

// Run-time copies of the decoder's tables and the buffers that hold them. A table is duplicated once, on first
// use, into the buffer given by the setters below; when the buffer is too small the table in place is used.
struct {
    u32 mConvertTable;
    u32 mCodeTable;
    u32 mDecodeFunc;
    u32 mTableBytesRemaining;
    u8 *mTableBuffer;
    u32 mFuncBytesRemaining;
    u8 *mFuncBuffer;
    u32 mUnk_1c;
    u32 mClampTable;
} gMobiclipRamCopies;

// Size of the buffer SetDecodeFuncBuffer takes.
u32 GetDecodeFuncSize() {
    return 0x659c;
}

// Size of the buffer SetTableBuffer takes: room for the three tables it holds.
u32 GetTableBufferSize() {
    return 0x2580;
}

void SetDecodeFuncBuffer(u8 *buffer, u32 size) {
    gMobiclipRamCopies.mFuncBuffer = buffer;
    gMobiclipRamCopies.mFuncBytesRemaining = size & ~3;
    gMobiclipRamCopies.mDecodeFunc = 0;
}

void SetTableBuffer(u8 *buffer, u32 size) {
    gMobiclipRamCopies.mTableBuffer = buffer;
    gMobiclipRamCopies.mTableBytesRemaining = size & ~3;
    gMobiclipRamCopies.mCodeTable = 0;
    gMobiclipRamCopies.mConvertTable = 0;
    gMobiclipRamCopies.mClampTable = 0;
}

void *GetDecodeFunc() {
    if (gMobiclipRamCopies.mDecodeFunc == 0) {
        if (gMobiclipRamCopies.mFuncBytesRemaining >= 0x659c) {
            gMobiclipRamCopies.mDecodeFunc = (u32) gMobiclipRamCopies.mFuncBuffer;
            MIi_CpuCopyFast((void *) MobiclipDecodePicture, gMobiclipRamCopies.mFuncBuffer, 0x659c);
            gMobiclipRamCopies.mFuncBuffer += 0x659c;
            gMobiclipRamCopies.mFuncBytesRemaining -= 0x659c;
        } else {
            return (void *) MobiclipDecodePicture;
        }
    }
    return (void *) gMobiclipRamCopies.mDecodeFunc;
}

void *GetCodeTable() {
    if (gMobiclipRamCopies.mCodeTable == 0) {
        if (gMobiclipRamCopies.mTableBytesRemaining >= 0x2100) {
            gMobiclipRamCopies.mCodeTable = (u32) gMobiclipRamCopies.mTableBuffer;
            MIi_CpuCopyFast(&gMobiclipCodeTable, gMobiclipRamCopies.mTableBuffer, 0x2100);
            gMobiclipRamCopies.mTableBuffer += 0x2100;
            gMobiclipRamCopies.mTableBytesRemaining -= 0x2100;
        } else {
            return (void *) &gMobiclipCodeTable;
        }
    }
    return (void *) gMobiclipRamCopies.mCodeTable;
}

void *GetConvertTable() {
    if (gMobiclipRamCopies.mConvertTable == 0) {
        if (gMobiclipRamCopies.mTableBytesRemaining >= 0x300) {
            gMobiclipRamCopies.mConvertTable = (u32) gMobiclipRamCopies.mTableBuffer;
            MIi_CpuCopyFast(gMobiclipConvertTable, gMobiclipRamCopies.mTableBuffer, 0x300);
            gMobiclipRamCopies.mTableBuffer += 0x300;
            gMobiclipRamCopies.mTableBytesRemaining -= 0x300;
        } else {
            return (void *) gMobiclipConvertTable;
        }
    }
    return (void *) gMobiclipRamCopies.mConvertTable;
}

void *GetClampTable() {
    if (gMobiclipRamCopies.mClampTable == 0) {
        if (gMobiclipRamCopies.mTableBytesRemaining >= 0x180) {
            gMobiclipRamCopies.mClampTable = (u32) gMobiclipRamCopies.mTableBuffer;
            MIi_CpuCopyFast(gMobiclipClampTable, gMobiclipRamCopies.mTableBuffer, 0x180);
            gMobiclipRamCopies.mTableBuffer += 0x180;
            gMobiclipRamCopies.mTableBytesRemaining -= 0x180;
        } else {
            return (void *) gMobiclipClampTable;
        }
    }
    return (void *) gMobiclipRamCopies.mClampTable;
}

// Reads the predictor and step index at the start of a block of 4-bit audio samples.
void MobiclipSetAdpcmState(AdSt *state, u8 *header) {
    state->idx = header[0];
    state->pred = *(s16 *) (header + 2);
}

// Applies one 4-bit sample n to the channel state.
#define DECODE_NIBBLE(st, n)                                                                                           \
    {                                                                                                                  \
        s16 step = gMobiclipAdpcmDiffScale[(st)->idx];                                                                 \
        (st)->idx += gMobiclipAdpcmIndexAdjust[(n) & 7];                                                               \
        if ((st)->idx < 0)                                                                                             \
            (st)->idx = 0;                                                                                             \
        if ((st)->idx > 0x58)                                                                                          \
            (st)->idx = 0x58;                                                                                          \
        int diff = step >> 3;                                                                                          \
        if ((n) & 4)                                                                                                   \
            diff += step;                                                                                              \
        if ((n) & 2)                                                                                                   \
            diff += step >> 1;                                                                                         \
        if ((n) & 1)                                                                                                   \
            diff += step >> 2;                                                                                         \
        if ((n) & 8)                                                                                                   \
            (st)->pred -= diff;                                                                                        \
        else                                                                                                           \
            (st)->pred += diff;                                                                                        \
        if ((st)->pred < -0x8000)                                                                                      \
            (st)->pred = -0x8000;                                                                                      \
        if ((st)->pred > 0x7fff)                                                                                       \
            (st)->pred = 0x7fff;                                                                                       \
    }

// Decodes n bytes of 4-bit samples into n words of two 16-bit samples each.
void MobiclipDecodeAdpcm(AdSt *state, u8 *in, int numBytes, u32 *out) {
    for (int i = 0; i < numBytes; i++) {
        int b = in[i];
        DECODE_NIBBLE(state, b)
        int s1 = state->pred;
        b >>= 4;
        DECODE_NIBBLE(state, b)
        *out++ = (u16) s1 | (state->pred << 16);
    }
}
