; Audio decoders of the movie player, both working on one channel state (Chan): word 0 the read position in the
; frame data, word 1 the output buffer of 16-bit samples.
;   - Type 1, MobiclipDecodeType1Frame: frames of 10 to 20 bytes, 128 samples each. Eight filter coefficients are the sum of
;     three vectors picked from tables in the channel state, added to the previous frame's coefficients; they
;     are turned into the factors of an eight-tap filter on its own last eight outputs and moved from the last
;     frame's filter to the new one in four steps of 32 samples. The filter's input is the previous input
;     repeated after a delay (or silence) plus pulses of 2 or 3 bits at a fixed spacing.
;   - Type 2, MobiclipDecodeType2Block: blocks of 40 bytes, 256 samples each. Eight stage factors are looked up by bit
;     fields of the block; four groups of 21 pulses of 3 bits, every third sample from a 2-bit start, scaled by
;     a 6-bit step, feed an eight-stage filter (each stage takes its factor times its stored value from the
;     sample, and stores for the next stage its value plus its factor times the result) and a one-step feedback
;     (each output plus 0.86 times the one before).
; Channel state of type 1 (byte offsets): 8 the coefficient vector of the last frame (8 words), 40 and 72 the
; filters of the last two frames, 104 the pulse step, 108 which of the two input buffers is the current one,
; 112-114 the three vector indices, 115 the pulse layout, 116 the output pointer of the filter, 120 the filter's
; last eight outputs, 192 two input buffers of 1024 bytes (the previous 128 words, then the new 128), 2240, 3264
; and 4288 the three vector tables (64 vectors of eight halfwords), 5312 the eight factors of the pulse step,
; 5328 the coefficient vector of a frame that starts over, 5360 the pulse step of such a frame, 5364 the step
; between output samples in bytes.
; Most routines keep the eight coefficients or filter values in r5-r12 and pass the state in r1, the current
; input buffer in r3 and other values in r0, r2, r4 and r6 from one routine to the next. The C-callable
; ones are MobiclipDecodeType1Frame and MobiclipDecodeType2Block, each a branch to the routine that does the work.
; Each routine's "Not compiled" line says why the compiler cannot have produced it. It rests on these facts
; about compiled code (the compile test in docs/decompiling.md):
;   - the compiler puts each function in .text; all of this sits in .rodata, among its tables;
;   - a compiled ARM function takes its arguments in r0-r3 (the rest on the stack) and keeps r4-r11: every
;     callee-saved register it writes is in its stmfd/ldmfd list. r12 is never in that list, and r0-r3 only all
;     four for a variable argument list (r1-r3 with lr, in the DSi builds, for a function of six arguments);
;   - the compiler places constant tables in .rodata apart from the code and loads their address from a literal
;     pool; it never makes an address with `add rX, pc, #imm`, and it never emits a conditional call (`blne`);
;   - each compiled function starts its own 4-byte-aligned section with its own literal pool.

	.section .rodata, text		; code and its tables, in .rodata

; Not read by the code here.
	.global data_02052458
	.type data_02052458, @object
data_02052458:
	.byte 254, 168, 126, 100, 84, 70, 56, 46, 38, 32, 26, 22, 18, 14, 12, 0
	.size data_02052458, 16

; ---- Type 1 ----

; MobiclipDecodeType1Frame(channel): decodes one frame of type 1 into the channel's output buffer and returns the frame's
; size in bytes (MobiclipDecodeType1FrameInner).
; Not compiled: sits in .rodata. The branch itself is what a compiled tail call gives.
	.global MobiclipDecodeType1Frame
	.type MobiclipDecodeType1Frame, @function
MobiclipDecodeType1Frame:
	b MobiclipDecodeType1FrameInner
	.size MobiclipDecodeType1Frame, .-MobiclipDecodeType1Frame
	.word 0, 0, 0

; MobiclipClearAudioInput(input in r3): clears the new half of the filter input (the 128 words at r3 + 512).
; Not compiled: takes its argument in r3 and writes r6-r11 without saving them.
	.global MobiclipClearAudioInput
	.type MobiclipClearAudioInput, @function
MobiclipClearAudioInput:
	mov r6, #32
	add r7, r3, #512
	mov r8, #0
	mov r9, #0
	mov r10, #0
	mov r11, #0
.Lclear_input_next:
	stmia r7!, {r8, r9, r10, r11}
	subs r6, r6, #1
	bne .Lclear_input_next
	mov pc, lr
	.size MobiclipClearAudioInput, .-MobiclipClearAudioInput
	.word 0, 0

; MobiclipRepeatDelayedInput(input in r3, previous input in r4, delay in r6): fills the new half of the filter input with
; 128 words of the previous input buffer from word 127 - r6 on, weighted 1/16, 2/16 ... 7/16 over the
; first seven words, 1/2 over the middle 114 and 7/16 ... 1/16 over the last seven. Keeps r1, r3 and r4.
; Not compiled: takes its arguments in r3, r4 and r6, saves r1 and r3 with r4, and writes r6-r12 without saving
; them.
	.global MobiclipRepeatDelayedInput
	.type MobiclipRepeatDelayedInput, @function
MobiclipRepeatDelayedInput:
	stmfd sp!, {r1, r3, r4}
	add r3, r3, #512
	rsb r12, r6, #127
	add r4, r4, r12, lsl #2
	ldr r2, [r4], #4
	mov r1, #2
	mov r2, r2, asr #4
	str r2, [r3], #4
	ldr r2, [r4], #4
	ldr r7, [r4], #4
	ldr r8, [r4], #4
	ldr r9, [r4], #4
	ldr r10, [r4], #4
	ldr r11, [r4], #4
	mul r12, r2, r1
	add r1, r1, #1
	mov r12, r12, asr #4
	str r12, [r3], #4
	mul r12, r7, r1
	add r1, r1, #1
	mov r12, r12, asr #4
	str r12, [r3], #4
	mul r12, r8, r1
	add r1, r1, #1
	mov r12, r12, asr #4
	str r12, [r3], #4
	mul r12, r9, r1
	add r1, r1, #1
	mov r12, r12, asr #4
	str r12, [r3], #4
	mul r12, r10, r1
	add r1, r1, #1
	mov r12, r12, asr #4
	str r12, [r3], #4
	mul r12, r11, r1
	mov r12, r12, asr #4
	str r12, [r3], #4
	mov r12, #114
.Ldelay_copy_middle:
	ldmia r4!, {r6, r7, r8, r9, r10, r11}
	mov r6, r6, asr #1
	mov r7, r7, asr #1
	mov r8, r8, asr #1
	mov r9, r9, asr #1
	mov r10, r10, asr #1
	mov r11, r11, asr #1
	stmia r3!, {r6, r7, r8, r9, r10, r11}
	subs r12, r12, #6
	bne .Ldelay_copy_middle
	ldr r2, [r4], #4
	ldr r7, [r4], #4
	ldr r8, [r4], #4
	ldr r9, [r4], #4
	ldr r10, [r4], #4
	ldr r11, [r4], #4
	mul r12, r2, r1
	sub r1, r1, #1
	mov r12, r12, asr #4
	str r12, [r3], #4
	mul r12, r7, r1
	sub r1, r1, #1
	mov r12, r12, asr #4
	str r12, [r3], #4
	mul r12, r8, r1
	sub r1, r1, #1
	mov r12, r12, asr #4
	str r12, [r3], #4
	mul r12, r9, r1
	sub r1, r1, #1
	mov r12, r12, asr #4
	str r12, [r3], #4
	mul r12, r10, r1
	sub r1, r1, #1
	mov r12, r12, asr #4
	str r12, [r3], #4
	mul r12, r11, r1
	ldr r2, [r4], #4
	mov r12, r12, asr #4
	str r12, [r3], #4
	mov r2, r2, asr #4
	str r2, [r3], #4
	ldmfd sp!, {r1, r3, r4}
	mov pc, lr
	.size MobiclipRepeatDelayedInput, .-MobiclipRepeatDelayedInput
	.word 0, 0

; MobiclipAddPulses2Bit(frame data in r0, input in r3, pulse step in r6, first pulse in r7, halfwords in r8, spacing
; in bytes in r9): reads r8 halfwords of eight 2-bit pulses each (from bit 15 down) and adds -3, -1, 1 or 3 times
; the step to every r9 / 4-th word of the new input, from word r7 on. Returns r0 past the pulses.
; Not compiled: entered by a branch from MobiclipReadHeaderAndAddPulses with its arguments in r0, r3 and r6-r9, and returns by
; popping the r1 and lr that MobiclipReadHeaderAndAddPulses pushed.
	.global MobiclipAddPulses2Bit
	.type MobiclipAddPulses2Bit, @function
MobiclipAddPulses2Bit:
	add r1, r3, #512
	add r1, r1, r7, lsl #2
	rsb r7, r6, #0
	mov r6, r6, lsl #1
	sub r7, r7, r6			; -3 steps
.Lpulses_2bit_halfword:
	ldrh r5, [r0], #2
	mov r11, #14
.Lpulses_2bit_next:
	ldr r10, [r1]
	mov r2, r5, lsr r11
	and r2, r2, #3
	mla r2, r6, r2, r7
	add r10, r10, r2
	str r10, [r1], r9
	subs r11, r11, #2
	bge .Lpulses_2bit_next
	subs r8, r8, #1
	bne .Lpulses_2bit_halfword
	ldmfd sp!, {r1, pc}
	.size MobiclipAddPulses2Bit, .-MobiclipAddPulses2Bit
	.word 0, 0

; MobiclipAddPulses3Bit(frame data in r0, input in r3, pulse step in r6, first pulse in r7): reads eight halfwords
; of five 3-bit pulses each (bits 15-1) and adds -7, -5 ... 7 times the step to every third word of the new
; input, from word r7 on; bit 0 of the eight halfwords gives two more pulses at the end (42 in all).
; Returns r0 past the pulses.
; Not compiled: entered by a conditional branch from MobiclipReadHeaderAndAddPulses with its arguments in r0, r3, r6 and r7, and
; returns by popping the r1 and lr that MobiclipReadHeaderAndAddPulses pushed.
	.global MobiclipAddPulses3Bit
	.type MobiclipAddPulses3Bit, @function
MobiclipAddPulses3Bit:
	add r1, r3, #512
	add r1, r1, r7, lsl #2
	rsb r7, r6, #0
	mov r6, r6, lsl #1
	sub r7, r7, r6, lsl #1
	sub r7, r7, r6			; -7 steps
	mov r9, #0
	mov r8, #8
.Lpulses_3bit_halfword:
	ldrh r5, [r0], #2
	mov r11, #13
.Lpulses_3bit_next:
	ldr r10, [r1]
	mov r2, r5, lsr r11
	and r2, r2, #7
	mla r2, r6, r2, r7
	add r10, r10, r2
	str r10, [r1], #12
	subs r11, r11, #3
	bge .Lpulses_3bit_next
	and r5, r5, #1
	orr r9, r5, r9, lsl #1		; collect the low bits
	subs r8, r8, #1
	bne .Lpulses_3bit_halfword
	ldr r10, [r1]
	mov r2, r9, lsr #5
	and r2, r2, #7
	mla r2, r6, r2, r7
	add r10, r10, r2
	str r10, [r1], #12
	ldr r10, [r1]
	mov r2, r9, lsr #2
	and r2, r2, #7
	mla r2, r6, r2, r7
	add r10, r10, r2
	str r10, [r1]
	ldmfd sp!, {r1, pc}
	.size MobiclipAddPulses3Bit, .-MobiclipAddPulses3Bit
	.word 0

; MobiclipBuildFilter(state in r1, last coefficient vector in r2): adds the three vectors picked by the bytes at
; state + 112-114 to the eight words at r2, stores the sum at state + 8, and turns it into the eight
; factors of the filter of MobiclipRunFilter (for each coefficient in turn, its products with the results before
; it are added to them, in 1.15 fixed point), halved and negated, in r5-r12.
; Not compiled: returns its results in r5-r12 and writes r5-r11 without saving them.
	.global MobiclipBuildFilter
	.type MobiclipBuildFilter, @function
MobiclipBuildFilter:
	stmfd sp!, {r3, r4, lr}
	ldmia r2, {r5, r6, r7, r8, r9, r10, r11, r12}
	add r3, r1, #112
	ldrb r4, [r3]
	add r2, r1, #2240
	add r4, r2, r4, lsl #4
	bl MobiclipAddCoefficientVector
	add r3, r1, #113
	ldrb r4, [r3]
	add r2, r1, #3264
	add r4, r2, r4, lsl #4
	bl MobiclipAddCoefficientVector
	add r3, r1, #114
	ldrb r4, [r3]
	add r2, r1, #4288
	add r4, r2, r4, lsl #4
	bl MobiclipAddCoefficientVector
	add r2, r1, #8
	stmia r2, {r5, r6, r7, r8, r9, r10, r11, r12}
	mul r3, r5, r6
	add r5, r5, r3, asr #15
	mul r3, r6, r7
	mul r4, r5, r7
	add r5, r5, r3, asr #15
	add r6, r6, r4, asr #15
	mul r3, r7, r8
	mul r4, r5, r8
	add r5, r5, r3, asr #15
	mul r3, r6, r8
	add r7, r7, r4, asr #15
	add r6, r6, r3, asr #15
	mul r3, r8, r9
	mul r4, r5, r9
	add r5, r5, r3, asr #15
	add r8, r8, r4, asr #15
	mul r3, r7, r9
	mul r4, r6, r9
	add r6, r6, r3, asr #15
	add r7, r7, r4, asr #15
	mul r3, r9, r10
	mul r4, r5, r10
	add r5, r5, r3, asr #15
	add r9, r9, r4, asr #15
	mul r3, r8, r10
	mul r4, r6, r10
	add r6, r6, r3, asr #15
	mul r3, r7, r10
	add r8, r8, r4, asr #15
	add r7, r7, r3, asr #15
	mul r3, r10, r11
	mul r4, r5, r11
	add r5, r5, r3, asr #15
	add r10, r10, r4, asr #15
	mul r3, r9, r11
	mul r4, r6, r11
	add r6, r6, r3, asr #15
	add r9, r9, r4, asr #15
	mul r3, r8, r11
	mul r4, r7, r11
	add r7, r7, r3, asr #15
	add r8, r8, r4, asr #15
	mul r3, r11, r12
	mul r4, r5, r12
	add r5, r5, r3, asr #15
	add r11, r11, r4, asr #15
	mul r3, r10, r12
	mul r4, r6, r12
	add r6, r6, r3, asr #15
	add r10, r10, r4, asr #15
	mul r3, r9, r12
	mul r4, r7, r12
	add r7, r7, r3, asr #15
	mul r3, r8, r12
	add r9, r9, r4, asr #15
	add r8, r8, r3, asr #15
	mov r5, r5, asr #1
	rsb r5, r5, #0
	mov r6, r6, asr #1
	rsb r6, r6, #0
	mov r7, r7, asr #1
	rsb r7, r7, #0
	mov r8, r8, asr #1
	rsb r8, r8, #0
	mov r9, r9, asr #1
	rsb r9, r9, #0
	mov r10, r10, asr #1
	rsb r10, r10, #0
	mov r11, r11, asr #1
	rsb r11, r11, #0
	mov r12, r12, asr #1
	rsb r12, r12, #0
	ldmfd sp!, {r3, r4, pc}
	.size MobiclipBuildFilter, .-MobiclipBuildFilter

; MobiclipAddCoefficientVector(vector in r4): adds its eight halfwords to r5-r12 and returns r4 past them.
; Not compiled: takes and returns its values in r4-r12.
	.global MobiclipAddCoefficientVector
	.type MobiclipAddCoefficientVector, @function
MobiclipAddCoefficientVector:
	ldrsh r0, [r4], #2
	ldrsh r3, [r4], #2
	ldrsh r2, [r4], #2
	add r5, r5, r0
	add r6, r6, r3
	add r7, r7, r2
	ldrsh r0, [r4], #2
	ldrsh r3, [r4], #2
	ldrsh r2, [r4], #2
	add r8, r8, r0
	add r9, r9, r3
	add r10, r10, r2
	ldrsh r0, [r4], #2
	ldrsh r3, [r4], #2
	add r11, r11, r0
	add r12, r12, r3
	mov pc, lr
	.size MobiclipAddCoefficientVector, .-MobiclipAddCoefficientVector
	.word 0, 0, 0

; MobiclipRunFilter(input in r0, state in r1, samples in r2, filter in r5-r12): runs r2 words of input
; (a multiple of 8) through the eight-tap filter: each output is (input << 14 plus the sum of the coefficients
; times the last eight outputs) >> 14. The last outputs are kept at state + 120 (eight words, used in turn);
; the outputs go to the pointer at state + 116, which is advanced. Returns r0 past the input. Keeps r1, r3, r4.
; Not compiled: takes the filter in r5-r12, saves r1 and r3 with r4, and pushes and pops r2 inside its loop.
	.global MobiclipRunFilter
	.type MobiclipRunFilter, @function
MobiclipRunFilter:
	stmfd sp!, {r1, r3, r4, lr}
	add lr, r1, #120
	ldr r1, [r1, #116]
.Lfilter_next_eight:
	str r2, [sp, #-4]!
	ldr r4, [r0], #4
	ldr r3, [lr, #28]
	mov r4, r4, lsl #14
	ldr r2, [lr, #24]
	mla r4, r5, r3, r4
	ldr r3, [lr, #20]
	mla r4, r6, r2, r4
	ldr r2, [lr, #16]
	mla r4, r7, r3, r4
	ldr r3, [lr, #12]
	mla r4, r8, r2, r4
	ldr r2, [lr, #8]
	mla r4, r9, r3, r4
	ldr r3, [lr, #4]
	mla r4, r10, r2, r4
	ldr r2, [lr]
	mla r4, r11, r3, r4
	mla r4, r12, r2, r4
	mov r4, r4, asr #14
	str r4, [lr]
	str r4, [r1], #4
	ldr r4, [r0], #4
	ldr r3, [lr]
	mov r4, r4, lsl #14
	ldr r2, [lr, #28]
	mla r4, r5, r3, r4
	ldr r3, [lr, #24]
	mla r4, r6, r2, r4
	ldr r2, [lr, #20]
	mla r4, r7, r3, r4
	ldr r3, [lr, #16]
	mla r4, r8, r2, r4
	ldr r2, [lr, #12]
	mla r4, r9, r3, r4
	ldr r3, [lr, #8]
	mla r4, r10, r2, r4
	ldr r2, [lr, #4]
	mla r4, r11, r3, r4
	mla r4, r12, r2, r4
	mov r4, r4, asr #14
	str r4, [lr, #4]
	str r4, [r1], #4
	ldr r4, [r0], #4
	ldr r3, [lr, #4]
	mov r4, r4, lsl #14
	ldr r2, [lr]
	mla r4, r5, r3, r4
	ldr r3, [lr, #28]
	mla r4, r6, r2, r4
	ldr r2, [lr, #24]
	mla r4, r7, r3, r4
	ldr r3, [lr, #20]
	mla r4, r8, r2, r4
	ldr r2, [lr, #16]
	mla r4, r9, r3, r4
	ldr r3, [lr, #12]
	mla r4, r10, r2, r4
	ldr r2, [lr, #8]
	mla r4, r11, r3, r4
	mla r4, r12, r2, r4
	mov r4, r4, asr #14
	str r4, [lr, #8]
	str r4, [r1], #4
	ldr r4, [r0], #4
	ldr r3, [lr, #8]
	mov r4, r4, lsl #14
	ldr r2, [lr, #4]
	mla r4, r5, r3, r4
	ldr r3, [lr]
	mla r4, r6, r2, r4
	ldr r2, [lr, #28]
	mla r4, r7, r3, r4
	ldr r3, [lr, #24]
	mla r4, r8, r2, r4
	ldr r2, [lr, #20]
	mla r4, r9, r3, r4
	ldr r3, [lr, #16]
	mla r4, r10, r2, r4
	ldr r2, [lr, #12]
	mla r4, r11, r3, r4
	mla r4, r12, r2, r4
	mov r4, r4, asr #14
	str r4, [lr, #12]
	str r4, [r1], #4
	ldr r4, [r0], #4
	ldr r3, [lr, #12]
	mov r4, r4, lsl #14
	ldr r2, [lr, #8]
	mla r4, r5, r3, r4
	ldr r3, [lr, #4]
	mla r4, r6, r2, r4
	ldr r2, [lr]
	mla r4, r7, r3, r4
	ldr r3, [lr, #28]
	mla r4, r8, r2, r4
	ldr r2, [lr, #24]
	mla r4, r9, r3, r4
	ldr r3, [lr, #20]
	mla r4, r10, r2, r4
	ldr r2, [lr, #16]
	mla r4, r11, r3, r4
	mla r4, r12, r2, r4
	mov r4, r4, asr #14
	str r4, [lr, #16]
	str r4, [r1], #4
	ldr r4, [r0], #4
	ldr r3, [lr, #16]
	mov r4, r4, lsl #14
	ldr r2, [lr, #12]
	mla r4, r5, r3, r4
	ldr r3, [lr, #8]
	mla r4, r6, r2, r4
	ldr r2, [lr, #4]
	mla r4, r7, r3, r4
	ldr r3, [lr]
	mla r4, r8, r2, r4
	ldr r2, [lr, #28]
	mla r4, r9, r3, r4
	ldr r3, [lr, #24]
	mla r4, r10, r2, r4
	ldr r2, [lr, #20]
	mla r4, r11, r3, r4
	mla r4, r12, r2, r4
	mov r4, r4, asr #14
	str r4, [lr, #20]
	str r4, [r1], #4
	ldr r4, [r0], #4
	ldr r3, [lr, #20]
	mov r4, r4, lsl #14
	ldr r2, [lr, #16]
	mla r4, r5, r3, r4
	ldr r3, [lr, #12]
	mla r4, r6, r2, r4
	ldr r2, [lr, #8]
	mla r4, r7, r3, r4
	ldr r3, [lr, #4]
	mla r4, r8, r2, r4
	ldr r2, [lr]
	mla r4, r9, r3, r4
	ldr r3, [lr, #28]
	mla r4, r10, r2, r4
	ldr r2, [lr, #24]
	mla r4, r11, r3, r4
	mla r4, r12, r2, r4
	mov r4, r4, asr #14
	str r4, [lr, #24]
	str r4, [r1], #4
	ldr r4, [r0], #4
	ldr r3, [lr, #24]
	mov r4, r4, lsl #14
	ldr r2, [lr, #20]
	mla r4, r5, r3, r4
	ldr r3, [lr, #16]
	mla r4, r6, r2, r4
	ldr r2, [lr, #12]
	mla r4, r7, r3, r4
	ldr r3, [lr, #8]
	mla r4, r8, r2, r4
	ldr r2, [lr, #4]
	mla r4, r9, r3, r4
	ldr r3, [lr]
	mla r4, r10, r2, r4
	ldr r2, [lr, #28]
	mla r4, r11, r3, r4
	mla r4, r12, r2, r4
	mov r4, r4, asr #14
	str r4, [lr, #28]
	str r4, [r1], #4
	ldr r2, [sp], #4
	subs r2, r2, #8
	bne .Lfilter_next_eight
	ldr r4, [sp]			; the saved state
	str r1, [r4, #116]
	ldmfd sp!, {r1, r3, r4, pc}
	.size MobiclipRunFilter, .-MobiclipRunFilter
	.word 0, 0

; MobiclipAverageFilters(filter in r5-r12, other filter in r2): replaces r5-r12 with the mean of the two filters and
; returns r2 past the other one. Keeps r0.
; Not compiled: takes and returns its values in r5-r12, and saves r0 with lr.
	.global MobiclipAverageFilters
	.type MobiclipAverageFilters, @function
MobiclipAverageFilters:
	stmfd sp!, {r0, lr}
	ldr r0, [r2], #4
	ldr lr, [r2], #4
	add r5, r5, r0
	add r6, r6, lr
	ldr r0, [r2], #4
	ldr lr, [r2], #4
	add r7, r7, r0
	add r8, r8, lr
	ldr r0, [r2], #4
	ldr lr, [r2], #4
	add r9, r9, r0
	add r10, r10, lr
	ldr r0, [r2], #4
	ldr lr, [r2], #4
	add r11, r11, r0
	add r12, r12, lr
	mov r5, r5, asr #1
	mov r6, r6, asr #1
	mov r7, r7, asr #1
	mov r8, r8, asr #1
	mov r9, r9, asr #1
	mov r10, r10, asr #1
	mov r11, r11, asr #1
	mov r12, r12, asr #1
	ldmfd sp!, {r0, pc}
	.size MobiclipAverageFilters, .-MobiclipAverageFilters
	.word 0, 0

; MobiclipRunBlendedFilter(state in r1, input in r3, output in r4, new filter in r5-r12): stores the new filter in the
; slot at state + 40 or + 72 (by state + 108) and filters the 128 new input words in four runs of 32 with
; filters 1/4, 1/2, 3/4 and all the way from the last frame's filter (in the other slot) to the new one.
; Not compiled: takes the filter in r5-r12, and pushes and pops r5-r12 in its body.
	.global MobiclipRunBlendedFilter
	.type MobiclipRunBlendedFilter, @function
MobiclipRunBlendedFilter:
	stmfd sp!, {r1, r4, lr}
	ldr r2, [r1, #108]
	cmp r2, #1
	add r0, r3, #512
	str r4, [r1, #116]
	addne r3, r1, #40
	addne r4, r3, #32
	addeq r4, r1, #40
	addeq r3, r4, #32
	stmia r3, {r5, r6, r7, r8, r9, r10, r11, r12}
	mov r2, r4
	bl MobiclipAverageFilters		; halfway
	stmfd sp!, {r5, r6, r7, r8, r9, r10, r11, r12}
	mov r2, r4
	bl MobiclipAverageFilters		; a quarter of the way
	mov r2, #32
	bl MobiclipRunFilter
	ldmfd sp!, {r5, r6, r7, r8, r9, r10, r11, r12}
	mov r2, #32
	bl MobiclipRunFilter
	mov r2, r3
	bl MobiclipAverageFilters		; three quarters of the way
	mov r2, #32
	bl MobiclipRunFilter
	ldmia r3, {r5, r6, r7, r8, r9, r10, r11, r12}
	mov r2, #32
	bl MobiclipRunFilter
	ldmfd sp!, {r1, r4, pc}
	.size MobiclipRunBlendedFilter, .-MobiclipRunBlendedFilter

; MobiclipRestartAudioStream(state in r1): starts the stream over: the pulse step from state + 5360, the current input
; buffer flag to 1, the filter's last outputs to 0.
; Not compiled: takes its argument in r1 and writes r7-r9 without saving them.
	.global MobiclipRestartAudioStream
	.type MobiclipRestartAudioStream, @function
MobiclipRestartAudioStream:
	add r8, r1, #2240
	ldr r7, [r8, #3120]
	mov r9, #1
	str r7, [r1, #104]
	mov r7, #8
	str r9, [r1, #108]
	add r8, r1, #120
	mov r9, #0
.Lclear_history_next:
	str r9, [r8], #4
	subs r7, r7, #1
	bne .Lclear_history_next
	mov pc, lr
	.size MobiclipRestartAudioStream, .-MobiclipRestartAudioStream

; MobiclipDecodeType1FrameInner(channel): decodes one frame of type 1. Bits 15-9 of its first halfword are the delay: 127
; marks a frame that starts over (MobiclipDecodeRestartFrame), any other value a frame built on the previous one
; (MobiclipDecodeContinuedFrame). Swaps the input buffers, writes the 128 filtered samples, clamped to 16 bits, to the output
; buffer, and returns the frame's size by its pulse layout (20, 14, 12 or 10 bytes).
; Not compiled: saves r12 with the callee-saved registers, calls through bleq / blne (the blne relying on the
; flags MobiclipDecodeRestartFrame leaves), reads a byte table after its code through `add r2, pc`, and loads its clamp
; limits from words after MobiclipDecodeContinuedFrame.
	.global MobiclipDecodeType1FrameInner
	.type MobiclipDecodeType1FrameInner, @function
MobiclipDecodeType1FrameInner:
	stmfd sp!, {r4, r5, r6, r7, r8, r9, r10, r11, r12, lr}
	mov r1, r0
	ldr r0, [r0]
	ldrh r5, [r0], #2
	mov r6, r5, lsr #9
	cmp r6, #127
	bleq MobiclipDecodeRestartFrame
	blne MobiclipDecodeContinuedFrame
	ldr r7, [r1, #108]
	eor r7, r7, #1
	str r7, [r1, #108]
	add r3, r1, #4096
	ldr r2, [r1, #4]
	mov r0, #128
	ldr r5, .Lsample_max
	ldr r6, .Lsample_min
	ldr r3, [r3, #1268]		; output step
.Lclamp_next:
	ldr r7, [r4], #4
	cmp r7, r5
	movgt r7, r5
	cmp r7, r6
	movlt r7, r6
	strh r7, [r2], r3
	subs r0, r0, #1
	bne .Lclamp_next
	ldrb r0, [r1, #115]
.Lframe_size_base:
	add r2, pc, #.Lframe_sizes - (.Lframe_size_base + 8)
	ldrb r0, [r2, r0]
	ldmfd sp!, {r4, r5, r6, r7, r8, r9, r10, r11, r12, lr}
	bx lr
	.size MobiclipDecodeType1FrameInner, .-MobiclipDecodeType1FrameInner

; Pulse layouts 1-3 (MobiclipReadHeaderAndAddPulses): halfwords of 2-bit pulses and the spacing of the pulses in bytes.
.Lpulse_layouts:
	.byte 5, 12, 4, 16, 3, 20
; Frame size in bytes by pulse layout (0: 42 pulses of 3 bits).
.Lframe_sizes:
	.byte 20, 14, 12, 10
	.byte 0, 0
	.word 0, 0, 0

; MobiclipReadHeaderAndAddPulses(frame data in r0 after the first halfword, state in r1, first halfword in r5, input in
; r3): reads the rest of the frame header: bits 5-0 of the first halfword the first vector index, bits 8-6 the
; factor of the pulse step (state + 5312, applied in 3.13 fixed point); in the second halfword bits 15-14 the
; first pulse, bits 13-12 the pulse layout, bits 11-6 and 5-0 the other two vector indices. Then adds the
; pulses (MobiclipAddPulses3Bit for layout 0, MobiclipAddPulses2Bit for the others), which return for it.
; Not compiled: takes its arguments in r0, r1, r3 and r5, ends in branches to MobiclipAddPulses3Bit / MobiclipAddPulses2Bit
; that pop its frame, and reads a byte table after MobiclipDecodeType1FrameInner through `sub r10, pc`.
	.global MobiclipReadHeaderAndAddPulses
	.type MobiclipReadHeaderAndAddPulses, @function
MobiclipReadHeaderAndAddPulses:
	stmfd sp!, {r1, lr}
	add r12, r1, #112
	mov r6, r5, lsr #6
	and r6, r6, #7
	and r5, r5, #63
	strb r5, [r12], #1
	ldrh r5, [r0], #2
	add r8, r1, #5312
	mov r7, r5, lsr #14
	and r7, r7, #3
	add r6, r8, r6, lsl #1
	ldrsh r8, [r6]
	ldr r6, [r1, #104]
	mov r11, r5, lsr #12
	mul r6, r8, r6
	mov r10, r5, lsr #6
	mov r6, r6, asr #13
	str r6, [r1, #104]
	and r10, r10, #63
	strb r10, [r12], #1
	and r5, r5, #63
	strb r5, [r12]
	ands r11, r11, #3
	strb r11, [r1, #115]
	beq MobiclipAddPulses3Bit
.Lpulse_layout_base:
	add r10, pc, #.Lpulse_layouts - 2 - (.Lpulse_layout_base + 8)
	add r10, r10, r11, lsl #1
	ldrb r8, [r10]
	ldrb r9, [r10, #1]
	b MobiclipAddPulses2Bit
	.size MobiclipReadHeaderAndAddPulses, .-MobiclipReadHeaderAndAddPulses
	.word 0, 0

; MobiclipDecodeRestartFrame(frame data in r0, state in r1, first halfword in r5): decodes a frame that starts over: starts
; the stream over (MobiclipRestartAudioStream), clears the input and adds the pulses, builds the filter from the coefficient
; vector at state + 5328 and filters the 128 samples into the first input buffer.
; Not compiled: takes its arguments in r0, r1 and r5, and passes values to the routines it calls in r3-r12.
	.global MobiclipDecodeRestartFrame
	.type MobiclipDecodeRestartFrame, @function
MobiclipDecodeRestartFrame:
	stmfd sp!, {r1, lr}
	bl MobiclipRestartAudioStream
	add r4, r1, #192
	add r3, r4, #1024
	bl MobiclipClearAudioInput
	bl MobiclipReadHeaderAndAddPulses
	add r2, r1, #2240
	add r2, r2, #3088
	bl MobiclipBuildFilter
	add r2, r1, #72
	stmia r2, {r5, r6, r7, r8, r9, r10, r11, r12}
	str r4, [r1, #116]
	add r0, r3, #512
	mov r2, #128
	bl MobiclipRunFilter
	ldmfd sp!, {r1, pc}
	.size MobiclipDecodeRestartFrame, .-MobiclipDecodeRestartFrame

; MobiclipDecodeContinuedFrame(frame data in r0, state in r1, first halfword in r5, delay in r6): decodes a frame built on the
; previous one: moves the previous input into the history half of the other buffer, repeats it after the
; delay (MobiclipRepeatDelayedInput; delay 126 means silence, MobiclipClearAudioInput), adds the pulses, builds the filter from the
; last frame's coefficient vector (state + 8) and filters the samples (MobiclipRunBlendedFilter).
; Not compiled: takes its arguments in r0, r1, r5 and r6, calls through bleq / blne (the blne relying on the
; flags MobiclipClearAudioInput leaves), and passes values to the routines it calls in r3-r12.
	.global MobiclipDecodeContinuedFrame
	.type MobiclipDecodeContinuedFrame, @function
MobiclipDecodeContinuedFrame:
	stmfd sp!, {r1, lr}
	mov r7, #1024
	ldr r2, [r1, #108]
	add r8, r1, #192
	mla r3, r2, r7, r8
	eor r2, r2, #1
	mla r4, r2, r7, r8
	mov r8, r3
	add r7, r4, #512
	mov r2, #32
.Lcopy_history_next:
	ldmia r7!, {r9, r10, r11, r12}
	stmia r8!, {r9, r10, r11, r12}
	subs r2, r2, #1
	bne .Lcopy_history_next
	cmp r6, #126
	bleq MobiclipClearAudioInput
	blne MobiclipRepeatDelayedInput
	bl MobiclipReadHeaderAndAddPulses
	add r2, r1, #8
	bl MobiclipBuildFilter
	bl MobiclipRunBlendedFilter
	ldmfd sp!, {r1, pc}
	.size MobiclipDecodeContinuedFrame, .-MobiclipDecodeContinuedFrame

; Clamp limits of the output samples (MobiclipDecodeType1FrameInner).
.Lsample_max:
	.word 32767
.Lsample_min:
	.word -32768

; ---- Type 2 ----

; MobiclipDecodeType2Block(channel): decodes one block of type 2 (40 bytes) into 256 samples of the channel's output
; buffer (MobiclipDecodeType2BlockInner).
; Not compiled: sits in .rodata. The branch itself is what a compiled tail call gives.
	.global MobiclipDecodeType2Block
	.type MobiclipDecodeType2Block, @function
MobiclipDecodeType2Block:
	b MobiclipDecodeType2BlockInner
	.size MobiclipDecodeType2Block, .-MobiclipDecodeType2Block

; Stage factors of type 2 in 1.15 fixed point by their bit field: 64 values for the first two, 32 for the third
; and fourth, 16 for the fifth (and the sixth, in the table after MobiclipUnpackType2Block), 8 for the seventh and the
; eighth.
.Lstage_factors_64:
	.word -32665, -32460, -32256, -32051, -31846, -31641, -31436, -31232
	.word -30719, -29901, -29081, -28261, -27443, -26623, -25805, -24985
	.word -24165, -23347, -22527, -21300, -19660, -18024, -16384, -14744
	.word -13108, -11468, -9832, -8192, -6552, -4916, -3276, -1640
	.word 0, 1640, 3276, 4916, 6552, 8192, 9832, 11468
	.word 13108, 14744, 16384, 18024, 19660, 21300, 22527, 23347
	.word 24167, 24985, 25805, 26623, 27443, 28261, 29081, 29901
	.word 30719, 31232, 31436, 31641, 31846, 32051, 32256, 32460
.Lstage_factors_32_third:
	.word -27443, -26623, -25805, -24985, -24165, -23347, -22527, -21300
	.word -19660, -18024, -16384, -14744, -13108, -11468, -9832, -8192
	.word -6552, -4916, -3276, -1640, 0, 1640, 3276, 4916
	.word 6552, 8192, 9832, 11468, 13108, 14744, 16384, 18024
.Lstage_factors_32_fourth:
	.word -18024, -16384, -14744, -13108, -11468, -9832, -8192, -6552
	.word -4916, -3276, -1640, 0, 1640, 3276, 4916, 6552
	.word 8192, 9832, 11468, 13108, 14744, 16384, 18024, 19660
	.word 21300, 22527, 23347, 24167, 24985, 25805, 26623, 27443
.Lstage_factors_16:
	.word -19664, -17260, -14860, -12456, -10052, -7648, -5248, -2844
	.word -440, 1960, 4364, 6768, 9172, 11572, 13976, 16380
.Lstage_factors_8_seventh:
	.word -13108, -9176, -5244, -1312, 2620, 6552, 10484, 14412
.Lstage_factors_8_eighth:
	.word -6556, -2844, 872, 4584, 8296, 12012, 15724, 19436

; MobiclipUnpackType2Block(block in r0, parameters in r2): unpacks the 40-byte block, read as ten 32-bit words of two
; halfwords each (low first). Word 0: the eight stage factors (6, 6, 5, 5, 4 and 3, 3 bits; the sixth
; is the four bits left over by words 3, 5, 7 and 9), stored at parameters + 0-28. Word 1: four pulse steps of 6
; bits (parameters + 60 down to 48) and four start positions of 2 bits (parameters + 44 down to 32). Words 2-9:
; 84 pulses of 3 bits, at parameters + 64 on. Returns r0 past the block.
; Not compiled: reads its tables (before its code and after it) through `sub r12, pc` / `add r12, pc`, writes
; r4-r8 without saving them, and returns its block pointer in r0.
	.global MobiclipUnpackType2Block
	.type MobiclipUnpackType2Block, @function
MobiclipUnpackType2Block:
	ldrh r3, [r0], #2
	ldrh r4, [r0], #2
	orr r3, r3, r4, lsl #16
.Lstage_factors_64_base:
	add r12, pc, #.Lstage_factors_64 - (.Lstage_factors_64_base + 8)
	mov r4, r3, lsr #26
	ldr r5, [r12, r4, lsl #2]
	str r5, [r2]
	mov r4, r3, lsr #20
	and r4, r4, #63
	ldr r5, [r12, r4, lsl #2]
	str r5, [r2, #4]
.Lstage_factors_32_third_base:
	add r12, pc, #.Lstage_factors_32_third - (.Lstage_factors_32_third_base + 8)
	mov r4, r3, lsr #15
	and r4, r4, #31
	ldr r5, [r12, r4, lsl #2]
	str r5, [r2, #8]
.Lstage_factors_32_fourth_base:
	add r12, pc, #.Lstage_factors_32_fourth - (.Lstage_factors_32_fourth_base + 8)
	mov r4, r3, lsr #10
	and r4, r4, #31
	ldr r5, [r12, r4, lsl #2]
	str r5, [r2, #12]
.Lstage_factors_16_base:
	add r12, pc, #.Lstage_factors_16 - (.Lstage_factors_16_base + 8)
	mov r4, r3, lsr #6
	and r4, r4, #15
	ldr r5, [r12, r4, lsl #2]
	str r5, [r2, #16]
.Lstage_factors_8_seventh_base:
	add r12, pc, #.Lstage_factors_8_seventh - (.Lstage_factors_8_seventh_base + 8)
	mov r4, r3, lsr #3
	and r4, r4, #7
	ldr r5, [r12, r4, lsl #2]
	str r5, [r2, #24]
.Lstage_factors_8_eighth_base:
	add r12, pc, #.Lstage_factors_8_eighth - (.Lstage_factors_8_eighth_base + 8)
	and r3, r3, #7
	ldr r5, [r12, r3, lsl #2]
	str r5, [r2, #28]
	ldrh r3, [r0], #2		; word 1
	ldrh r4, [r0], #2
	orr r3, r3, r4, lsl #16
	mov r4, r3, lsr #26
	str r4, [r2, #60]
	mov r4, r3, lsr #20
	and r4, r4, #63
	str r4, [r2, #56]
	mov r4, r3, lsr #14
	and r4, r4, #63
	str r4, [r2, #52]
	mov r4, r3, lsr #8
	and r4, r4, #63
	str r4, [r2, #48]
	mov r4, r3, lsr #6
	and r4, r4, #3
	str r4, [r2, #44]
	mov r4, r3, lsr #4
	and r4, r4, #3
	str r4, [r2, #40]
	mov r4, r3, lsr #2
	and r4, r4, #3
	str r4, [r2, #36]
	and r3, r3, #3
	str r3, [r2, #32]
	ldrh r3, [r0], #2		; word 2
	ldrh r4, [r0], #2
	orr r3, r3, r4, lsl #16
	mov r4, r3, lsr #29
	str r4, [r2, #64]
	mov r4, r3, lsr #26
	and r4, r4, #7
	str r4, [r2, #68]
	mov r4, r3, lsr #23
	and r4, r4, #7
	str r4, [r2, #72]
	mov r4, r3, lsr #20
	and r4, r4, #7
	str r4, [r2, #76]
	mov r4, r3, lsr #17
	and r4, r4, #7
	str r4, [r2, #80]
	mov r4, r3, lsr #14
	and r4, r4, #7
	str r4, [r2, #84]
	mov r4, r3, lsr #11
	and r4, r4, #7
	str r4, [r2, #88]
	mov r4, r3, lsr #8
	and r4, r4, #7
	str r4, [r2, #92]
	mov r4, r3, lsr #5
	and r4, r4, #7
	str r4, [r2, #96]
	mov r4, r3, lsr #2
	and r4, r4, #7
	str r4, [r2, #100]
	ldrh r5, [r0], #2		; word 3
	ldrh r4, [r0], #2
	orr r5, r5, r4, lsl #16
	mov r4, r5, lsr #29
	str r4, [r2, #104]
	mov r4, r5, lsr #26
	and r4, r4, #7
	str r4, [r2, #108]
	mov r4, r5, lsr #23
	and r4, r4, #7
	str r4, [r2, #112]
	mov r4, r5, lsr #20
	and r4, r4, #7
	str r4, [r2, #116]
	mov r4, r5, lsr #17
	and r4, r4, #7
	str r4, [r2, #120]
	mov r4, r5, lsr #14
	and r4, r4, #7
	str r4, [r2, #124]
	mov r4, r5, lsr #11
	and r4, r4, #7
	str r4, [r2, #128]
	mov r4, r5, lsr #8
	and r4, r4, #7
	str r4, [r2, #132]
	mov r4, r5, lsr #5
	and r4, r4, #7
	str r4, [r2, #136]
	mov r4, r5, lsr #2
	and r4, r4, #7
	str r4, [r2, #140]
	and r3, r3, #3
	mov r4, r5, lsr #1
	and r4, r4, #1
	orr r4, r4, r3, lsl #1
	str r4, [r2, #144]
	ldrh r3, [r0], #2		; word 4
	ldrh r4, [r0], #2
	orr r3, r3, r4, lsl #16
	mov r4, r3, lsr #29
	str r4, [r2, #148]
	mov r4, r3, lsr #26
	and r4, r4, #7
	str r4, [r2, #152]
	mov r4, r3, lsr #23
	and r4, r4, #7
	str r4, [r2, #156]
	mov r4, r3, lsr #20
	and r4, r4, #7
	str r4, [r2, #160]
	mov r4, r3, lsr #17
	and r4, r4, #7
	str r4, [r2, #164]
	mov r4, r3, lsr #14
	and r4, r4, #7
	str r4, [r2, #168]
	mov r4, r3, lsr #11
	and r4, r4, #7
	str r4, [r2, #172]
	mov r4, r3, lsr #8
	and r4, r4, #7
	str r4, [r2, #176]
	mov r4, r3, lsr #5
	and r4, r4, #7
	str r4, [r2, #180]
	mov r4, r3, lsr #2
	and r4, r4, #7
	str r4, [r2, #184]
	ldrh r6, [r0], #2		; word 5
	ldrh r4, [r0], #2
	orr r6, r6, r4, lsl #16
	mov r4, r6, lsr #29
	str r4, [r2, #188]
	mov r4, r6, lsr #26
	and r4, r4, #7
	str r4, [r2, #192]
	mov r4, r6, lsr #23
	and r4, r4, #7
	str r4, [r2, #196]
	mov r4, r6, lsr #20
	and r4, r4, #7
	str r4, [r2, #200]
	mov r4, r6, lsr #17
	and r4, r4, #7
	str r4, [r2, #204]
	mov r4, r6, lsr #14
	and r4, r4, #7
	str r4, [r2, #208]
	mov r4, r6, lsr #11
	and r4, r4, #7
	str r4, [r2, #212]
	mov r4, r6, lsr #8
	and r4, r4, #7
	str r4, [r2, #216]
	mov r4, r6, lsr #5
	and r4, r4, #7
	str r4, [r2, #220]
	mov r4, r6, lsr #2
	and r4, r4, #7
	str r4, [r2, #224]
	and r3, r3, #3
	mov r4, r6, lsr #1
	and r4, r4, #1
	orr r4, r4, r3, lsl #1
	str r4, [r2, #228]
	ldrh r3, [r0], #2		; word 6
	ldrh r4, [r0], #2
	orr r3, r3, r4, lsl #16
	mov r4, r3, lsr #29
	str r4, [r2, #232]
	mov r4, r3, lsr #26
	and r4, r4, #7
	str r4, [r2, #236]
	mov r4, r3, lsr #23
	and r4, r4, #7
	str r4, [r2, #240]
	mov r4, r3, lsr #20
	and r4, r4, #7
	str r4, [r2, #244]
	mov r4, r3, lsr #17
	and r4, r4, #7
	str r4, [r2, #248]
	mov r4, r3, lsr #14
	and r4, r4, #7
	str r4, [r2, #252]
	mov r4, r3, lsr #11
	and r4, r4, #7
	str r4, [r2, #256]
	mov r4, r3, lsr #8
	and r4, r4, #7
	str r4, [r2, #260]
	mov r4, r3, lsr #5
	and r4, r4, #7
	str r4, [r2, #264]
	mov r4, r3, lsr #2
	and r4, r4, #7
	str r4, [r2, #268]
	ldrh r7, [r0], #2		; word 7
	ldrh r4, [r0], #2
	orr r7, r7, r4, lsl #16
	mov r4, r7, lsr #29
	str r4, [r2, #272]
	mov r4, r7, lsr #26
	and r4, r4, #7
	str r4, [r2, #276]
	mov r4, r7, lsr #23
	and r4, r4, #7
	str r4, [r2, #280]
	mov r4, r7, lsr #20
	and r4, r4, #7
	str r4, [r2, #284]
	mov r4, r7, lsr #17
	and r4, r4, #7
	str r4, [r2, #288]
	mov r4, r7, lsr #14
	and r4, r4, #7
	str r4, [r2, #292]
	mov r4, r7, lsr #11
	and r4, r4, #7
	str r4, [r2, #296]
	mov r4, r7, lsr #8
	and r4, r4, #7
	str r4, [r2, #300]
	mov r4, r7, lsr #5
	and r4, r4, #7
	str r4, [r2, #304]
	mov r4, r7, lsr #2
	and r4, r4, #7
	str r4, [r2, #308]
	and r3, r3, #3
	mov r4, r7, lsr #1
	and r4, r4, #1
	orr r4, r4, r3, lsl #1
	str r4, [r2, #312]
	ldrh r3, [r0], #2		; word 8
	ldrh r4, [r0], #2
	orr r3, r3, r4, lsl #16
	mov r4, r3, lsr #29
	str r4, [r2, #316]
	mov r4, r3, lsr #26
	and r4, r4, #7
	str r4, [r2, #320]
	mov r4, r3, lsr #23
	and r4, r4, #7
	str r4, [r2, #324]
	mov r4, r3, lsr #20
	and r4, r4, #7
	str r4, [r2, #328]
	mov r4, r3, lsr #17
	and r4, r4, #7
	str r4, [r2, #332]
	mov r4, r3, lsr #14
	and r4, r4, #7
	str r4, [r2, #336]
	mov r4, r3, lsr #11
	and r4, r4, #7
	str r4, [r2, #340]
	mov r4, r3, lsr #8
	and r4, r4, #7
	str r4, [r2, #344]
	mov r4, r3, lsr #5
	and r4, r4, #7
	str r4, [r2, #348]
	mov r4, r3, lsr #2
	and r4, r4, #7
	str r4, [r2, #352]
	ldrh r8, [r0], #2		; word 9
	ldrh r4, [r0], #2
	orr r8, r8, r4, lsl #16
	mov r4, r8, lsr #29
	str r4, [r2, #356]
	mov r4, r8, lsr #26
	and r4, r4, #7
	str r4, [r2, #360]
	mov r4, r8, lsr #23
	and r4, r4, #7
	str r4, [r2, #364]
	mov r4, r8, lsr #20
	and r4, r4, #7
	str r4, [r2, #368]
	mov r4, r8, lsr #17
	and r4, r4, #7
	str r4, [r2, #372]
	mov r4, r8, lsr #14
	and r4, r4, #7
	str r4, [r2, #376]
	mov r4, r8, lsr #11
	and r4, r4, #7
	str r4, [r2, #380]
	mov r4, r8, lsr #8
	and r4, r4, #7
	str r4, [r2, #384]
	mov r4, r8, lsr #5
	and r4, r4, #7
	str r4, [r2, #388]
	mov r4, r8, lsr #2
	and r4, r4, #7
	str r4, [r2, #392]
	and r3, r3, #3
	mov r4, r8, lsr #1
	and r4, r4, #1
	orr r4, r4, r3, lsl #1
	str r4, [r2, #396]
.Lstage_factors_sixth_base:
	add r12, pc, #.Lstage_factors_sixth - (.Lstage_factors_sixth_base + 8)
	and r5, r5, #1
	and r6, r6, #1
	and r7, r7, #1
	and r8, r8, #1
	orr r8, r8, r7, lsl #1
	orr r8, r8, r6, lsl #2
	orr r8, r8, r5, lsl #3
	ldr r4, [r12, r8, lsl #2]
	str r4, [r2, #20]
	mov pc, lr
	.size MobiclipUnpackType2Block, .-MobiclipUnpackType2Block

; Sixth stage factor in 1.15 fixed point by its 4-bit field.
.Lstage_factors_sixth:
	.word -9832, -7644, -5460, -3276, -1092, 1092, 3276, 5460
	.word 7644, 9832, 12016, 14200, 16384, 18568, 20752, 22527

; MobiclipWritePulseGroup(output in r3, pulses in r4, zero in r6, pulse values in r7, start in r8, sample step in r10):
; writes one group of 64 samples: r8 zeros, then 21 pulses (each looked up in r7) with two zeros after each
; but the last, then zeros up to 64. Returns r3 and r4 past what it used.
; Not compiled: takes its arguments in r3, r4 and r6-r10.
	.global MobiclipWritePulseGroup
	.type MobiclipWritePulseGroup, @function
MobiclipWritePulseGroup:
	cmp r8, #0
	beq .Lpulse_group_first
	mov r12, r8
.Lpulse_group_lead:
	strh r6, [r3], r10
	subs r12, r12, #1
	bne .Lpulse_group_lead
.Lpulse_group_first:
	ldr r9, [r4], #4		; pulse 1
	ldr r9, [r7, r9, lsl #2]
	strh r9, [r3], r10
	strh r6, [r3], r10
	strh r6, [r3], r10
	ldr r9, [r4], #4		; pulse 2
	ldr r9, [r7, r9, lsl #2]
	strh r9, [r3], r10
	strh r6, [r3], r10
	strh r6, [r3], r10
	ldr r9, [r4], #4		; pulse 3
	ldr r9, [r7, r9, lsl #2]
	strh r9, [r3], r10
	strh r6, [r3], r10
	strh r6, [r3], r10
	ldr r9, [r4], #4		; pulse 4
	ldr r9, [r7, r9, lsl #2]
	strh r9, [r3], r10
	strh r6, [r3], r10
	strh r6, [r3], r10
	ldr r9, [r4], #4		; pulse 5
	ldr r9, [r7, r9, lsl #2]
	strh r9, [r3], r10
	strh r6, [r3], r10
	strh r6, [r3], r10
	ldr r9, [r4], #4		; pulse 6
	ldr r9, [r7, r9, lsl #2]
	strh r9, [r3], r10
	strh r6, [r3], r10
	strh r6, [r3], r10
	ldr r9, [r4], #4		; pulse 7
	ldr r9, [r7, r9, lsl #2]
	strh r9, [r3], r10
	strh r6, [r3], r10
	strh r6, [r3], r10
	ldr r9, [r4], #4		; pulse 8
	ldr r9, [r7, r9, lsl #2]
	strh r9, [r3], r10
	strh r6, [r3], r10
	strh r6, [r3], r10
	ldr r9, [r4], #4		; pulse 9
	ldr r9, [r7, r9, lsl #2]
	strh r9, [r3], r10
	strh r6, [r3], r10
	strh r6, [r3], r10
	ldr r9, [r4], #4		; pulse 10
	ldr r9, [r7, r9, lsl #2]
	strh r9, [r3], r10
	strh r6, [r3], r10
	strh r6, [r3], r10
	ldr r9, [r4], #4		; pulse 11
	ldr r9, [r7, r9, lsl #2]
	strh r9, [r3], r10
	strh r6, [r3], r10
	strh r6, [r3], r10
	ldr r9, [r4], #4		; pulse 12
	ldr r9, [r7, r9, lsl #2]
	strh r9, [r3], r10
	strh r6, [r3], r10
	strh r6, [r3], r10
	ldr r9, [r4], #4		; pulse 13
	ldr r9, [r7, r9, lsl #2]
	strh r9, [r3], r10
	strh r6, [r3], r10
	strh r6, [r3], r10
	ldr r9, [r4], #4		; pulse 14
	ldr r9, [r7, r9, lsl #2]
	strh r9, [r3], r10
	strh r6, [r3], r10
	strh r6, [r3], r10
	ldr r9, [r4], #4		; pulse 15
	ldr r9, [r7, r9, lsl #2]
	strh r9, [r3], r10
	strh r6, [r3], r10
	strh r6, [r3], r10
	ldr r9, [r4], #4		; pulse 16
	ldr r9, [r7, r9, lsl #2]
	strh r9, [r3], r10
	strh r6, [r3], r10
	strh r6, [r3], r10
	ldr r9, [r4], #4		; pulse 17
	ldr r9, [r7, r9, lsl #2]
	strh r9, [r3], r10
	strh r6, [r3], r10
	strh r6, [r3], r10
	ldr r9, [r4], #4		; pulse 18
	ldr r9, [r7, r9, lsl #2]
	strh r9, [r3], r10
	strh r6, [r3], r10
	strh r6, [r3], r10
	ldr r9, [r4], #4		; pulse 19
	ldr r9, [r7, r9, lsl #2]
	strh r9, [r3], r10
	strh r6, [r3], r10
	strh r6, [r3], r10
	ldr r9, [r4], #4		; pulse 20
	ldr r9, [r7, r9, lsl #2]
	strh r9, [r3], r10
	strh r6, [r3], r10
	strh r6, [r3], r10
	ldr r9, [r4], #4		; pulse 21
	ldr r9, [r7, r9, lsl #2]
	strh r9, [r3], r10
	rsbs r12, r8, #3
	moveq pc, lr
.Lpulse_group_tail:
	strh r6, [r3], r10
	subs r12, r12, #1
	bne .Lpulse_group_tail
	mov pc, lr
	.size MobiclipWritePulseGroup, .-MobiclipWritePulseGroup

; Constants of MobiclipDecodeType2BlockInner: the feedback factor (0.86 in 1.15 fixed point), the rounding term of a 1.15
; product, and the clamp limits of the output samples.
.Lfeedback_factor:
	.word 28180
.Lround_15:
	.word 16384
.Lsample_min_type2:
	.word -32768
.Lsample_max_type2:
	.word 32767

; MobiclipDecodeType2BlockInner(channel): decodes one block of type 2: unpacks it into the parameters at channel + 8
; (MobiclipUnpackType2Block), writes the four pulse groups into the output buffer (MobiclipWritePulseGroup) at the step in bytes at
; channel + 460, then runs the 256 samples there through the eight-stage filter (its stored values at
; channel + 408) and the one-step feedback (its last output at channel + 444), doubled and clamped to 16 bits.
; Not compiled: saves r12 with the callee-saved registers, reads its pulse value table after its code through
; `add r5, pc`, and loads constants from words before its code.
	.global MobiclipDecodeType2BlockInner
	.type MobiclipDecodeType2BlockInner, @function
MobiclipDecodeType2BlockInner:
	stmfd sp!, {r4, r5, r6, r7, r8, r9, r10, r11, r12, lr}
	ldr r1, [r0, #4]		; output
	add r2, r0, #8			; parameters
	ldr r10, [r0, #460]		; sample step
	ldr r0, [r0]			; block
	bl MobiclipUnpackType2Block
	mov r3, r1
	add r4, r2, #64			; pulses
.Lpulse_values_base:
	add r5, pc, #.Lpulse_values - (.Lpulse_values_base + 8)
	mov r6, #0
	ldr r7, [r2, #48]
	add r7, r5, r7, lsl #5
	ldr r8, [r2, #32]
	bl MobiclipWritePulseGroup
	ldr r7, [r2, #52]
	add r7, r5, r7, lsl #5
	ldr r8, [r2, #36]
	bl MobiclipWritePulseGroup
	ldr r7, [r2, #56]
	add r7, r5, r7, lsl #5
	ldr r8, [r2, #40]
	bl MobiclipWritePulseGroup
	ldr r7, [r2, #60]
	add r7, r5, r7, lsl #5
	ldr r8, [r2, #44]
	bl MobiclipWritePulseGroup
	ldr r11, .Lfeedback_factor
	ldr r12, .Lround_15
	add r3, r2, #400		; stored values of the eight stages
	ldr r9, [r2, #436]		; last output of the feedback
	ldr r0, .Lsample_min_type2
	ldr r4, .Lsample_max_type2
	mov lr, #256
.Lstages_next:
	ldrsh r5, [r1]
	ldr r6, [r2, #28]
	ldr r7, [r3, #28]
	mla r8, r6, r7, r12
	sub r5, r5, r8, asr #15
	mla r8, r6, r5, r12
	add r8, r7, r8, asr #15
	str r8, [r3, #32]
	ldr r6, [r2, #24]
	ldr r7, [r3, #24]
	mla r8, r6, r7, r12
	sub r5, r5, r8, asr #15
	mla r8, r6, r5, r12
	add r8, r7, r8, asr #15
	str r8, [r3, #28]
	ldr r6, [r2, #20]
	ldr r7, [r3, #20]
	mla r8, r6, r7, r12
	sub r5, r5, r8, asr #15
	mla r8, r6, r5, r12
	add r8, r7, r8, asr #15
	str r8, [r3, #24]
	ldr r6, [r2, #16]
	ldr r7, [r3, #16]
	mla r8, r6, r7, r12
	sub r5, r5, r8, asr #15
	mla r8, r6, r5, r12
	add r8, r7, r8, asr #15
	str r8, [r3, #20]
	ldr r6, [r2, #12]
	ldr r7, [r3, #12]
	mla r8, r6, r7, r12
	sub r5, r5, r8, asr #15
	mla r8, r6, r5, r12
	add r8, r7, r8, asr #15
	str r8, [r3, #16]
	ldr r6, [r2, #8]
	ldr r7, [r3, #8]
	mla r8, r6, r7, r12
	sub r5, r5, r8, asr #15
	mla r8, r6, r5, r12
	add r8, r7, r8, asr #15
	str r8, [r3, #12]
	ldr r6, [r2, #4]
	ldr r7, [r3, #4]
	mla r8, r6, r7, r12
	sub r5, r5, r8, asr #15
	mla r8, r6, r5, r12
	add r8, r7, r8, asr #15
	str r8, [r3, #8]
	ldr r6, [r2]
	ldr r7, [r3]
	mla r8, r6, r7, r12
	sub r5, r5, r8, asr #15
	mla r8, r6, r5, r12
	add r8, r7, r8, asr #15
	str r8, [r3, #4]
	str r5, [r3]
	mla r6, r9, r11, r12
	add r9, r5, r6, asr #15
	add r8, r9, r9
	cmp r8, r0
	movlt r8, r0
	cmp r8, r4
	movgt r8, r4
	strh r8, [r1], r10
	subs lr, lr, #1
	bne .Lstages_next
	str r9, [r3, #36]
	ldmfd sp!, {r4, r5, r6, r7, r8, r9, r10, r11, r12, lr}
	bx lr
	.size MobiclipDecodeType2BlockInner, .-MobiclipDecodeType2BlockInner

; Pulse values by pulse step (64 rows) and 3-bit pulse (eight values each).
.Lpulse_values:
	.word -28, -20, -12, -4, 4, 12, 20, 28
	.word -56, -40, -24, -8, 8, 24, 40, 56
	.word -84, -60, -36, -12, 12, 36, 60, 84
	.word -112, -80, -48, -16, 16, 48, 80, 112
	.word -140, -100, -60, -20, 20, 60, 100, 140
	.word -168, -120, -72, -24, 24, 72, 120, 168
	.word -196, -140, -84, -28, 28, 84, 140, 196
	.word -224, -160, -96, -32, 32, 96, 160, 224
	.word -252, -180, -108, -36, 36, 108, 180, 252
	.word -280, -200, -120, -40, 40, 120, 200, 280
	.word -308, -220, -132, -44, 44, 132, 220, 308
	.word -336, -240, -144, -48, 48, 144, 240, 336
	.word -364, -260, -156, -52, 52, 156, 260, 364
	.word -392, -280, -168, -56, 56, 168, 280, 392
	.word -420, -300, -180, -60, 60, 180, 300, 420
	.word -448, -320, -192, -64, 64, 192, 320, 448
	.word -504, -360, -216, -72, 72, 216, 360, 504
	.word -560, -400, -240, -80, 80, 240, 400, 560
	.word -616, -440, -264, -88, 88, 264, 440, 616
	.word -672, -480, -288, -96, 96, 288, 480, 672
	.word -728, -520, -312, -104, 104, 312, 520, 728
	.word -784, -560, -336, -112, 112, 336, 560, 784
	.word -840, -600, -360, -120, 120, 360, 600, 840
	.word -896, -640, -384, -128, 128, 384, 640, 896
	.word -1008, -720, -432, -144, 144, 432, 720, 1008
	.word -1120, -800, -480, -160, 160, 480, 800, 1120
	.word -1232, -880, -528, -176, 176, 528, 880, 1232
	.word -1344, -960, -576, -192, 192, 576, 960, 1344
	.word -1456, -1040, -624, -208, 208, 624, 1040, 1456
	.word -1568, -1120, -672, -224, 224, 672, 1120, 1568
	.word -1680, -1200, -720, -240, 240, 720, 1200, 1680
	.word -1792, -1280, -768, -256, 256, 768, 1280, 1792
	.word -2016, -1440, -864, -288, 288, 864, 1440, 2016
	.word -2240, -1600, -960, -320, 320, 960, 1600, 2240
	.word -2464, -1760, -1056, -352, 352, 1056, 1760, 2464
	.word -2688, -1920, -1152, -384, 384, 1152, 1920, 2688
	.word -2912, -2080, -1248, -416, 416, 1248, 2080, 2912
	.word -3136, -2240, -1344, -448, 448, 1344, 2240, 3136
	.word -3360, -2400, -1440, -480, 480, 1440, 2400, 3360
	.word -3584, -2560, -1536, -512, 512, 1536, 2560, 3584
	.word -4032, -2880, -1728, -576, 576, 1728, 2880, 4032
	.word -4480, -3200, -1920, -640, 640, 1920, 3200, 4480
	.word -4928, -3520, -2112, -704, 704, 2112, 3520, 4928
	.word -5376, -3840, -2304, -768, 768, 2304, 3840, 5376
	.word -5824, -4160, -2496, -832, 832, 2496, 4160, 5824
	.word -6272, -4480, -2688, -896, 896, 2688, 4480, 6272
	.word -6720, -4800, -2880, -960, 960, 2880, 4800, 6720
	.word -7168, -5120, -3072, -1024, 1024, 3072, 5120, 7168
	.word -8063, -5759, -3456, -1152, 1152, 3456, 5760, 8064
	.word -8959, -6399, -3840, -1280, 1280, 3840, 6400, 8960
	.word -9855, -7039, -4224, -1408, 1408, 4224, 7040, 9856
	.word -10751, -7679, -4608, -1536, 1536, 4608, 7680, 10752
	.word -11647, -8319, -4992, -1664, 1664, 4992, 8320, 11648
	.word -12543, -8959, -5376, -1792, 1792, 5376, 8960, 12544
	.word -13439, -9599, -5760, -1920, 1920, 5760, 9600, 13440
	.word -14335, -10239, -6144, -2048, 2048, 6144, 10240, 14336
	.word -16127, -11519, -6912, -2304, 2304, 6912, 11519, 16127
	.word -17919, -12799, -7680, -2560, 2560, 7680, 12799, 17919
	.word -19711, -14079, -8448, -2816, 2816, 8448, 14079, 19711
	.word -21503, -15359, -9216, -3072, 3072, 9216, 15359, 21503
	.word -23295, -16639, -9984, -3328, 3328, 9984, 16639, 23295
	.word -25087, -17919, -10752, -3584, 3584, 10752, 17919, 25087
	.word -26879, -19199, -11520, -3840, 3840, 11520, 19199, 26879
	.word -28671, -20479, -12288, -4096, 4096, 12288, 20479, 28671
