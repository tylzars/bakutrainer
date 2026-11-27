#include <nitro/mi.h>

// Two reasons recur in the "Not compiled" lines below:
// - Branch pair: `blt storeHalfword; b testAdvance; storeHalfword:` jumps over a lone `b` that nothing else reaches.
// With optimisation on, the
//   compiler turns every such pair into one inverted branch. The merges that run after that could only leave a
//   moved instruction in front of the first branch or at the `b` target; the routines that cite this say why
//   neither is the case there. Without optimisation no parameter stays in its incoming register unless an asm
//   statement names it, but these routines use r0-r2 as they arrive.
// - Writeback: the compiler writes back an ldm/stm base only in push/pop on sp and in struct copies and fills,
//   which always use r0-r3 (r0-r1 for a two-word fill). The pass that merges loads or stores into one ldm/stm
//   never adds writeback.

// Stores the halfword data over size bytes at dest, two bytes at a time.
// Not compiled: branch pairs; only the compare is in front of `blt storeHalfword`, and testAdvance starts with a
// branch. As a counted C loop, -O2 and up give `strhlt; addlt; blt` (predicated, no branch pairs), -O1 gives `bxge lr`
// and an unconditional loop (also with `#pragma peephole off`), -O0 spills r0-r2.
// clang-format off
asm void MIi_CpuClear16(u16 data, void *dest, u32 size) {
    // r3 = offset
    mov r3, #0
    // while offset < size: store the halfword, step 2; each step sits behind its own branch pair
loop:
    cmp r3, r2
    blt storeHalfword
    b testAdvance
storeHalfword:
    strh r0, [r1, r3]
testAdvance:
    blt advance
    b testLoop
advance:
    add r3, r3, #2
testLoop:
    blt loop
    bx lr
}
// clang-format on

// Copies size bytes from src to dest as halfwords.
// Not compiled: branch pairs; only the compare is in front of `blt loadHalfword`, and testStore starts with a branch.
// As a counted C loop, -O2 and up give `ldrhlt; strhlt; addlt; blt`, -O1 gives `bxge lr` and an unconditional
// loop.
// clang-format off
asm void MIi_CpuCopy16(const void *src, void *dest, u32 size) {
    // ip = offset
    mov ip, #0
    // while offset < size: load a halfword, store it, step 2; each step sits behind its own branch pair
loop:
    cmp ip, r2
    blt loadHalfword
    b testStore
loadHalfword:
    ldrh r3, [r0, ip]
testStore:
    blt storeHalfword
    b testAdvance
storeHalfword:
    strh r3, [r1, ip]
testAdvance:
    blt advance
    b testLoop
advance:
    add ip, ip, #2
testLoop:
    blt loop
    bx lr
}
// clang-format on

// Stores the word data over size bytes at dest.
// Not compiled: writeback, `stmia r1!, {r0}` (one register).
// clang-format off
asm void MIi_CpuClear32(u32 data, void *dest, u32 size) {
    add ip, r1, r2
loop:
    cmp r1, ip
    blt storeWord
    b testLoop
storeWord:
    stmia r1!, {r0}
testLoop:
    blt loop
    bx lr
}
// clang-format on

// Copies size bytes from src to dest as words.
// Not compiled: writeback, `ldmia r0!, {r2}` and `stmia r1!, {r2}` (one register).
// clang-format off
asm void MIi_CpuCopy32(const void *src, void *dest, u32 size) {
    // ip = end of dest
    add ip, r1, r2
    // while dest < end: copy a word; the load and the store each sit behind a branch pair
loop:
    cmp r1, ip
    blt loadWord
    b testStore
loadWord:
    ldmia r0!, {r2}
testStore:
    blt storeWord
    b testLoop
storeWord:
    stmia r1!, {r2}
testLoop:
    blt loop
    bx lr
}
// clang-format on

// Stores the word data over size bytes at dest: eight words per store while 32 bytes remain, then single words.
// Not compiled: writeback, `stmia r1!, {r0, r2-r8}` and `stmia r1!, {r0}`.
// clang-format off
asm void MIi_CpuClearFast(u32 data, void *dest, u32 size) {
    stmfd sp!, {r4, r5, r6, r7, r8, r9}
    // r9 = end of dest, ip = end of the whole 32-byte blocks
    add r9, r1, r2
    mov ip, r2, lsr #5
    add ip, r1, ip, lsl #5
    // copy data into r2-r8
    mov r2, r0
    mov r3, r2
    mov r4, r2
    mov r5, r2
    mov r6, r2
    mov r7, r2
    mov r8, r2
    // store eight words at a time up to the block end
blockLoop:
    cmp r1, ip
    blt storeBlock
    b testBlockLoop
storeBlock:
    stmia r1!, {r0, r2, r3, r4, r5, r6, r7, r8}
testBlockLoop:
    blt blockLoop
    // store single words up to the end
wordLoop:
    cmp r1, r9
    blt storeWord
    b testWordLoop
storeWord:
    stmia r1!, {r0}
testWordLoop:
    blt wordLoop
    ldmfd sp!, {r4, r5, r6, r7, r8, r9}
    bx lr
}
// clang-format on

// Copies size bytes from src to dest: eight words per step while 32 bytes remain, then single words.
// Not compiled: saves seven registers (r4-r10) and has no stack frame. A compiled function adds r3 to its save
// list whenever the saved registers and its frame come to an odd number of words, so it would save {r3-r10}.
// clang-format off
asm void MIi_CpuCopyFast(const void *src, void *dest, u32 size) {
    stmfd sp!, {r4, r5, r6, r7, r8, r9, r10}
    // r10 = end of dest, ip = end of the whole 32-byte blocks
    add r10, r1, r2
    mov ip, r2, lsr #5
    add ip, r1, ip, lsl #5
    // copy eight words at a time up to the block end
blockLoop:
    cmp r1, ip
    blt loadBlock
    b testStoreBlock
loadBlock:
    ldmia r0!, {r2, r3, r4, r5, r6, r7, r8, r9}
testStoreBlock:
    blt storeBlock
    b testBlockLoop
storeBlock:
    stmia r1!, {r2, r3, r4, r5, r6, r7, r8, r9}
testBlockLoop:
    blt blockLoop
    // copy single words up to the end
wordLoop:
    cmp r1, r10
    blt loadWord
    b testStoreWord
loadWord:
    ldmia r0!, {r2}
testStoreWord:
    blt storeWord
    b testWordLoop
storeWord:
    stmia r1!, {r2}
testWordLoop:
    blt wordLoop
    ldmfd sp!, {r4, r5, r6, r7, r8, r9, r10}
    bx lr
}
// clang-format on

// Copies 32 bytes (eight words) from src to dest.
// Not compiled: writeback, `ldmia r0!, {r2, r3, ip}` and `stmia r1!, {r2, r3, ip}`.
// clang-format off
asm void MI_Copy32B(const void *src, void *dest) {
    ldmia r0!, {r2, r3, ip}
    stmia r1!, {r2, r3, ip}
    ldmia r0!, {r2, r3, ip}
    stmia r1!, {r2, r3, ip}
    ldmia r0!, {r2, r3}
    stmia r1!, {r2, r3}
    bx lr
}
// clang-format on

// Copies 36 bytes (nine words) from src to dest.
// Not compiled: writeback, `ldmia r0!, {r2, r3, ip}` and `stmia r1!, {r2, r3, ip}`.
// clang-format off
asm void MI_Copy36B(const void *src, void *dest) {
    ldmia r0!, {r2, r3, ip}
    stmia r1!, {r2, r3, ip}
    ldmia r0!, {r2, r3, ip}
    stmia r1!, {r2, r3, ip}
    ldmia r0!, {r2, r3, ip}
    stmia r1!, {r2, r3, ip}
    bx lr
}
// clang-format on

// Copies 48 bytes (twelve words) from src to dest.
// Not compiled: writeback, `ldmia r0!, {r2, r3, ip}` and `stmia r1!, {r2, r3, ip}`.
// clang-format off
asm void MI_Copy48B(const void *src, void *dest) {
    // four steps of three words
    ldmia r0!, {r2, r3, ip}
    stmia r1!, {r2, r3, ip}
    ldmia r0!, {r2, r3, ip}
    stmia r1!, {r2, r3, ip}
    ldmia r0!, {r2, r3, ip}
    stmia r1!, {r2, r3, ip}
    ldmia r0!, {r2, r3, ip}
    stmia r1!, {r2, r3, ip}
    bx lr
}
// clang-format on

// Fills size bytes at dest with the low byte of data using halfword and word stores. An odd first or last byte
// is merged into its halfword by read-modify-write. Does nothing when size is 0.
// Not compiled: branch pairs (`beq returnSizeZero; b checkOddDest; returnSizeZero: bx lr`); only the compare is in
// front of `beq returnSizeZero`, and returnSizeZero returns instead of falling into checkOddDest. In C at -O4,p each
// skipped instruction comes out predicated (`bxeq lr`, `strhne r3, [r0], #2`).
// clang-format off
asm void MI_CpuFill8(void *dest, u8 data, u32 size) {
    // size 0: return
    cmp r2, #0
    beq returnSizeZero
    b checkOddDest
returnSizeZero:
    bx lr
    // odd dest: put the byte in the high half of the halfword at dest - 1; step 1, return if nothing is left
checkOddDest:
    tst r0, #1
    beq startHalfwords
    ldrh ip, [r0, #-1]
    and ip, ip, #0xff
    orr r3, ip, r1, lsl #8
    strh r3, [r0, #-1]
    add r0, r0, #1
    subs r2, r2, #1
    beq returnAfterOddByte
    b startHalfwords
returnAfterOddByte:
    bx lr
    // under 2 bytes left: go to the last byte. Otherwise repeat the byte into a halfword, and store one
    // halfword if dest is not word aligned; return if nothing is left
startHalfwords:
    cmp r2, #2
    bcc tailByte
    orr r1, r1, r1, lsl #8
    tst r0, #2
    beq fillWords
    strh r1, [r0], #2
    subs r2, r2, #2
    beq returnAfterHalfword
    b fillWords
returnAfterHalfword:
    bx lr
    // repeat the halfword into a word and store words for the whole words of size
fillWords:
    orr r1, r1, r1, lsl #16
    bics r3, r2, #3
    beq tailHalfword
    sub r2, r2, r3
    add ip, r3, r0
wordStoreLoop:
    str r1, [r0], #4
    cmp r0, ip
    bcc wordStoreLoop
    // a halfword left: store it
tailHalfword:
    tst r2, #2
    bne storeTailHalfword
    b tailByte
storeTailHalfword:
    strh r1, [r0], #2
    // a byte left: put it in the low half of the halfword at dest, keeping the high half
tailByte:
    tst r2, #1
    beq returnNoTailByte
    b mergeTailByte
returnNoTailByte:
    bx lr
mergeTailByte:
    ldrh r3, [r0]
    and r3, r3, #0xff00
    and r1, r1, #0xff
    orr r1, r1, r3
    strh r1, [r0]
    bx lr
}
// clang-format on

// Copies size bytes from src to dest using halfword and word accesses only, for any alignment of src and dest.
// An odd first or last byte is merged into its halfword by read-modify-write; when src and dest differ in parity
// the source halfwords are shifted by a byte on the way.
// Not compiled: `subs r2, r2, #2` is followed by `bcc` and `bcs`, branches on the subtract's carry. The compiler
// makes a flag-setting subtract only by folding a following `cmp rd, #0` into it, which leaves the branch testing
// eq, ne, mi or pl (ge and lt become pl and mi, hs becomes always; lo, gt and le are not folded), or inside 64-bit
// subtract, compare and shift sequences, where the next sbc, sbcs or conditional orr reads the flags.
// clang-format off
asm void MI_CpuCopy8(const void *src, void *dest, u32 size) {
    // size 0: return
    cmp r2, #0
    beq returnSizeZero
    b checkOddDest
returnSizeZero:
    bx lr
    // odd dest: ip = the byte below dest; r3 = the src byte (high half of the halfword at src - 1 for an odd
    // src, low half of the halfword at src for an even one)
checkOddDest:
    tst r1, #1
    beq checkParity
    ldrh ip, [r1, #-1]
    and ip, ip, #0xff
    tst r0, #1
    bne loadOddSrc
    b testShiftOddSrc
loadOddSrc:
    ldrh r3, [r0, #-1]
testShiftOddSrc:
    bne shiftOddSrc
    b testLoadEvenSrc
shiftOddSrc:
    mov r3, r3, lsr #8
testLoadEvenSrc:
    beq loadEvenSrc
    b storeFirstByte
loadEvenSrc:
    ldrh r3, [r0]
    // store the two bytes as the halfword at dest - 1; step 1, return if nothing is left
storeFirstByte:
    orr r3, ip, r3, lsl #8
    strh r3, [r1, #-1]
    add r0, r0, #1
    add r1, r1, #1
    subs r2, r2, #1
    beq returnAfterFirstByte
    b checkParity
returnAfterFirstByte:
    bx lr
    // dest is even here. src odd: align src down, r3 = its first byte
checkParity:
    eor ip, r1, r0
    tst ip, #1
    beq checkWordAlign
    bic r0, r0, #1
    ldrh ip, [r0], #2
    mov r3, ip, lsr #8
    subs r2, r2, #2
    bcc shiftedTail
    // per halfword: next src halfword, store the carried byte with its low byte above it, carry its high byte
shiftedLoop:
    ldrh ip, [r0], #2
    orr ip, r3, ip, lsl #8
    strh ip, [r1], #2
    mov r3, ip, lsr #16
    subs r2, r2, #2
    bcs shiftedLoop
    // a byte left: put the carried byte in the low half of the halfword at dest
shiftedTail:
    tst r2, #1
    beq returnNoShiftedByte
    b mergeShiftedByte
returnNoShiftedByte:
    bx lr
mergeShiftedByte:
    ldrh ip, [r1]
    and ip, ip, #0xff00
    orr ip, ip, r3
    strh ip, [r1]
    bx lr
    // same parity but not the same word alignment: copy halfwords, then the last byte
checkWordAlign:
    tst ip, #2
    beq startSameAlign
    bics r3, r2, #1
    beq tailByte
    sub r2, r2, r3
    add ip, r3, r1
halfwordLoop:
    ldrh r3, [r0], #2
    strh r3, [r1], #2
    cmp r1, ip
    bcc halfwordLoop
    b tailByte
    // same word alignment: under 2 bytes left, go to the last byte; copy a halfword if dest is not word
    // aligned, return if nothing is left
startSameAlign:
    cmp r2, #2
    bcc tailByte
    tst r1, #2
    beq copyWords
    ldrh r3, [r0], #2
    strh r3, [r1], #2
    subs r2, r2, #2
    beq returnAfterHalfword
    b copyWords
returnAfterHalfword:
    bx lr
    // copy words for the whole words of size
copyWords:
    bics r3, r2, #3
    beq tailHalfword
    sub r2, r2, r3
    add ip, r3, r1
wordLoop:
    ldr r3, [r0], #4
    str r3, [r1], #4
    cmp r1, ip
    bcc wordLoop
    // a halfword left: copy it
tailHalfword:
    tst r2, #2
    bne loadTailHalfword
    b testStoreTailHalfword
loadTailHalfword:
    ldrh r3, [r0], #2
testStoreTailHalfword:
    bne storeTailHalfword
    b tailByte
storeTailHalfword:
    strh r3, [r1], #2
    // a byte left: put the src byte in the low half of the halfword at dest
tailByte:
    tst r2, #1
    beq returnNoTailByte
    b mergeTailByte
returnNoTailByte:
    bx lr
mergeTailByte:
    ldrh r2, [r1]
    ldrh r0, [r0]
    and r2, r2, #0xff00
    and r0, r0, #0xff
    orr r0, r2, r0
    strh r0, [r1]
    bx lr
}
// clang-format on
