; Picture decoder of the movie player: decodes one picture of the video stream into the planes of the decoder state
; (Ctx). MobiclipDecodePicture is its only entry; mobiclip_convert.cpp copies the whole unit to RAM and runs it there, so
; every address inside it is made pc-relative and nothing here is relocated.
; The stream is read 16 bits at a time: r1 the read position, r3 the next bits from bit 31 down, r2 how many bits it
; holds beyond the 16 always kept (a routine that drops it below 0 calls .Lrefill).
; A picture is cut into 16x16 blocks, row by row. Planes are 256 bytes per row; r11 is the offset of the current
; block in the luma plane (half that in the chroma planes, whose second plane starts 128 bytes into each row), and in
; the fill and coefficient routines its address, with the plane's in r10.
; A block takes its pixels either from one of five earlier pictures along a vector (in half pixels), split into
; halves down to 2x2 as its mode codes say, or from its neighbours in the picture itself (the fill routines); then
; the coefficients the stream gives for its 8x8 or 4x4 parts are transformed and added.
; Decoder state (Ctx): ptr the stream, mWidth and mHeight, mPlanesY and mPlanesC the luma and chroma planes of six
; pictures (0 the one being decoded, 1-5 the earlier ones), mCodeTable and mAltCodeTable the two code tables (VideoCodeTable),
; mClampTable (the clamp table's entry for 0, 64 bytes in) and mCoefficientScale. Further state words (byte
; offsets): 72 a bit of filled pictures that no code reads, 76 the prediction modes of the 4x4 parts of a 16x16 block
; (rows of 8 bytes; row 0 (columns 1-4) and column 0 (rows 1-4) hold 9, no mode), 116 and 372 the coefficient tables
; of 8x8 and 4x4 blocks (a word per coefficient in stream order: its position in the block in bits 0-7 and its factor
; above), 436 the coefficients of the current block (64 words) and the transform's work area after them, 952 the code
; table in use, 956 the predicted vector, 964 a vector (x, y) per 16 pixels of the row of blocks above, after one for
; the left edge.
; Each routine's "Not compiled" line says why the compiler cannot have produced it. It rests on these facts about
; compiled code (the compile test in docs/decompiling.md):
;   - the compiler puts each function in .text; all of this sits in .rodata, among its tables;
;   - a compiled ARM function takes its arguments in r0-r3 (the rest on the stack) and keeps r4-r11: every
;     callee-saved register it writes is in its stmfd/ldmfd list. r12 is never in that list, and r0-r3 only all
;     four for a variable argument list (r1-r3 with lr, in the DSi builds, for a function of six arguments);
;   - the compiler places constant tables in .rodata apart from the code and loads their address from a literal
;     pool; it never makes an address with `add rX, pc, #imm` or `sub rX, pc, #imm`, and it never emits a
;     conditional call (`bllt`, `blne`).

	.section .rodata, text		; code and its tables, in .rodata

; MobiclipDecodePicture(ctx): decodes one picture (.Ldecode_picture) and returns how far Ctx.ptr moves: r1 - Ctx.ptr - 2,
; the stream bytes read less the halfword read ahead.
; Not compiled: sits in .rodata, and the words after its branch are the unit's tables of offsets, which the
; compiler would place apart from the code and reach through a literal pool.
	.global MobiclipDecodePicture
	.type MobiclipDecodePicture, @function
MobiclipDecodePicture:
	b .Ldecode_picture

; Two words not read by the code here.
	.word 256, 158

; Copy routines for a block 16 pixels wide, by case: bit 0 a half-pixel step across, bits 1-2 the source
; address modulo 4, bit 3 a half-pixel step down. The second table is the same for a block 8 pixels wide. The
; routines average two pixels as (a >> 1) + (b >> 1), four bytes at a time (.Lhalves16).
.Lcopy16_cases:
	.word .Lcopy16_align0 - .Lcopy16_cases
	.word .Lcopy16_align0_x - .Lcopy16_cases
	.word .Lcopy16_align1 - .Lcopy16_cases
	.word .Lcopy16_align1_x - .Lcopy16_cases
	.word .Lcopy16_align2 - .Lcopy16_cases
	.word .Lcopy16_align2_x - .Lcopy16_cases
	.word .Lcopy16_align3 - .Lcopy16_cases
	.word .Lcopy16_align3_x - .Lcopy16_cases
	.word .Lcopy16_align0_y - .Lcopy16_cases
	.word .Lcopy16_align0_xy - .Lcopy16_cases
	.word .Lcopy16_align1_y - .Lcopy16_cases
	.word .Lcopy16_align1_xy - .Lcopy16_cases
	.word .Lcopy16_align2_y - .Lcopy16_cases
	.word .Lcopy16_align2_xy - .Lcopy16_cases
	.word .Lcopy16_align3_y - .Lcopy16_cases
	.word .Lcopy16_align3_xy - .Lcopy16_cases
.Lcopy8_cases:
	.word .Lcopy8_align0 - .Lcopy8_cases
	.word .Lcopy8_align0_x - .Lcopy8_cases
	.word .Lcopy8_align1 - .Lcopy8_cases
	.word .Lcopy8_align1_x - .Lcopy8_cases
	.word .Lcopy8_align2 - .Lcopy8_cases
	.word .Lcopy8_align2_x - .Lcopy8_cases
	.word .Lcopy8_align3 - .Lcopy8_cases
	.word .Lcopy8_align3_x - .Lcopy8_cases
	.word .Lcopy8_align0_y - .Lcopy8_cases
	.word .Lcopy8_align0_xy - .Lcopy8_cases
	.word .Lcopy8_align1_y - .Lcopy8_cases
	.word .Lcopy8_align1_xy - .Lcopy8_cases
	.word .Lcopy8_align2_y - .Lcopy8_cases
	.word .Lcopy8_align2_xy - .Lcopy8_cases
	.word .Lcopy8_align3_y - .Lcopy8_cases
	.word .Lcopy8_align3_xy - .Lcopy8_cases

; .Lvector_copy16_read(r4 where to store the vector, r5 4 times the number of the earlier picture (1-5), r6 the block
; height, r11): reads a vector difference (a signed number for x, then one for y), adds the predicted vector (state
; word 956), stores the vector at r4 and copies the 16-pixel-wide block it points to from that picture into the
; picture being decoded: the luma rows (.Lcopy16_cases), then the same part of each chroma plane at half the size and
; with the vector halved (.Lcopy8_cases). .Lvector_copy16 does the same for a vector in r5 and r6 once r4-r6, r11,
; r12 and lr are on the stack. Advances r1-r3 (the stream); keeps r0, r4-r6, r11 and r12.
; Not compiled: takes its arguments in r4-r6 and r11, and jumps to the copy routines through tables it addresses with
; `sub r3, pc`, with return addresses made by `add lr, pc`.
.Lvector_copy16_read:
	stmfd sp!, {r4, r5, r6, r11, r12, lr}
	bl .Lread_signed
	mov r5, r6
	bl .Lread_signed
	add r9, r0, #956
	ldmia r9, {r7, r8}
	add r5, r5, r7
	add r6, r6, r8
.Lvector_copy16:
	stmia r4, {r5, r6}
	add r7, r5, r11, lsl #1
	and r7, r7, #7
	and r8, r6, #1
	add r7, r7, r8, lsl #3
	stmfd sp!, {r0, r1, r2, r3}
	ldr r2, [sp, #20]
	ldr r1, [r0, #12]
	add r0, r0, r2
	ldr r0, [r0, #12]
	mov r8, r6, asr #1
	add r0, r0, r11
	add r0, r0, r8, lsl #8
	add r0, r0, r5, asr #1
	add r1, r1, r11
	ldr r2, [sp, #24]
	sub r3, pc, #(. + 8) - .Lcopy16_cases
	add lr, pc, #.Lvector_copy16_chroma - (. + 8)
	ldr r8, [r3, r7, lsl #2]
	add pc, r8, r3
.Lvector_copy16_chroma:
	ldr r0, [sp]
	ldr r2, [sp, #20]
	ldr r1, [r0, #36]
	add r0, r0, r2
	ldr r0, [r0, #36]
	mov r8, r6, asr #2
	add r0, r0, r11, lsr #1
	add r0, r0, r8, lsl #8
	add r0, r0, r5, asr #2
	add r1, r1, r11, lsr #1
	ldr r2, [sp, #24]
	mov r2, r2, lsr #1
	sub r3, pc, #(. + 8) - .Lcopy8_cases
	add r5, r5, r11, lsl #1
	mov r5, r5, asr #1
	and r5, r5, #7
	mov r8, r6, asr #1
	and r8, r8, #1
	add r5, r5, r8, lsl #3
	add lr, pc, #.Lvector_copy16_second_chroma - (. + 8)
	mov r6, r0
	ldr r8, [r3, r5, lsl #2]
	add pc, r8, r3
.Lvector_copy16_second_chroma:
	ldr r2, [sp, #24]
	mov r2, r2, lsr #1
	add r0, r6, #128
	sub r1, r1, r2, lsl #8
	add r1, r1, #128
	sub r3, pc, #(. + 8) - .Lcopy8_cases
	add lr, pc, #.Lvector_copy16_done - (. + 8)
	ldr r8, [r3, r5, lsl #2]
	add pc, r8, r3
.Lvector_copy16_done:
	ldmfd sp!, {r0, r1, r2, r3, r4, r5, r6, r11, r12, pc}

; Mode of a 16x16 block by the next 5 bits of the stream, and each mode's code length in bits (the last two bytes
; unused).
.Lmode_16x16_codes:
	.byte 1, 1, 1, 1, 1, 1, 1, 1, 8, 8, 8, 8, 9, 9, 9, 9
	.byte 4, 3, 2, 2, 7, 7, 5, 6, 0, 0, 0, 0, 0, 0, 0, 0
.Lmode_16x16_cases:
	.word .Lblock16x16_predicted - .Lmode_16x16_cases
	.word .Lblock16x16_ref1 - .Lmode_16x16_cases
	.word .Lblock16x16_ref2 - .Lmode_16x16_cases
	.word .Lblock16x16_ref3 - .Lmode_16x16_cases
	.word .Lblock16x16_ref4 - .Lmode_16x16_cases
	.word .Lblock16x16_ref5 - .Lmode_16x16_cases
	.word .Lblock16x16_filled - .Lmode_16x16_cases
	.word .Lblock16x16_filled_each - .Lmode_16x16_cases
	.word .Lblock16x16_split_rows - .Lmode_16x16_cases
	.word .Lblock16x16_split_columns - .Lmode_16x16_cases
.Lmode_16x16_lengths:
	.byte 2, 2, 4, 5, 5, 5, 5, 4, 3, 3, 0, 0

; .Lblock16x16_predicted(r4, r11): copies the 16x16 block along the predicted vector from earlier picture 1, then
; adds its coefficients (.Ladd_coefficients_16x16).
; Not compiled: reached only through .Lmode_16x16_cases, a table of offsets .Lmode_16x16 addresses with `sub r6, pc`;
; it pushes the frame of .Lvector_copy16 and branches into it with lr made by `add lr, pc`.
.Lblock16x16_predicted:
	str lr, [sp, #-4]!
	mov r5, #4
	mov r6, #16
	add lr, pc, #.Lblock16x16_predicted_done - (. + 8)
	stmfd sp!, {r4, r5, r6, r11, r12, lr}
	add r9, r0, #956
	ldmia r9, {r5, r6}
	b .Lvector_copy16
.Lblock16x16_predicted_done:
	bl .Ladd_coefficients_16x16
	ldr pc, [sp], #4

; .Lblock16x16_ref1(r4, r11): reads a vector and copies the 16x16 block from earlier picture 1
; (.Lvector_copy16_read), then adds its coefficients (.Ladd_coefficients_16x16).
; Not compiled: reached only through .Lmode_16x16_cases, a table of offsets .Lmode_16x16 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock16x16_ref1:
	str lr, [sp, #-4]!
	mov r5, #4
	mov r6, #16
	bl .Lvector_copy16_read
	bl .Ladd_coefficients_16x16
	ldr pc, [sp], #4

; .Lblock16x16_ref2(r4, r11): reads a vector and copies the 16x16 block from earlier picture 2
; (.Lvector_copy16_read), then adds its coefficients (.Ladd_coefficients_16x16).
; Not compiled: reached only through .Lmode_16x16_cases, a table of offsets .Lmode_16x16 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock16x16_ref2:
	str lr, [sp, #-4]!
	mov r5, #8
	mov r6, #16
	bl .Lvector_copy16_read
	bl .Ladd_coefficients_16x16
	ldr pc, [sp], #4

; .Lblock16x16_ref3(r4, r11): reads a vector and copies the 16x16 block from earlier picture 3
; (.Lvector_copy16_read), then adds its coefficients (.Ladd_coefficients_16x16).
; Not compiled: reached only through .Lmode_16x16_cases, a table of offsets .Lmode_16x16 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock16x16_ref3:
	str lr, [sp, #-4]!
	mov r5, #12
	mov r6, #16
	bl .Lvector_copy16_read
	bl .Ladd_coefficients_16x16
	ldr pc, [sp], #4

; .Lblock16x16_ref4(r4, r11): reads a vector and copies the 16x16 block from earlier picture 4
; (.Lvector_copy16_read), then adds its coefficients (.Ladd_coefficients_16x16).
; Not compiled: reached only through .Lmode_16x16_cases, a table of offsets .Lmode_16x16 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock16x16_ref4:
	str lr, [sp, #-4]!
	mov r5, #16
	mov r6, #16
	bl .Lvector_copy16_read
	bl .Ladd_coefficients_16x16
	ldr pc, [sp], #4

; .Lblock16x16_ref5(r4, r11): reads a vector and copies the 16x16 block from earlier picture 5
; (.Lvector_copy16_read), then adds its coefficients (.Ladd_coefficients_16x16).
; Not compiled: reached only through .Lmode_16x16_cases, a table of offsets .Lmode_16x16 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock16x16_ref5:
	str lr, [sp, #-4]!
	mov r5, #20
	mov r6, #16
	bl .Lvector_copy16_read
	bl .Ladd_coefficients_16x16
	ldr pc, [sp], #4

; .Lblock16x16_split_rows(r4, r11): decodes the block as two 16x8 halves, the top one first, then adds the
; coefficients of the whole block (.Ladd_coefficients_16x16).
; Not compiled: reached only through .Lmode_16x16_cases, a table of offsets .Lmode_16x16 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock16x16_split_rows:
	str lr, [sp, #-4]!
	bl .Lmode_16x8
	add r11, r11, #2048
	bl .Lmode_16x8
	sub r11, r11, #2048
	bl .Ladd_coefficients_16x16
	ldr pc, [sp], #4

; .Lblock16x16_split_columns(r4, r11): decodes the block as two 8x16 halves, the left one first, then adds the
; coefficients of the whole block (.Ladd_coefficients_16x16).
; Not compiled: reached only through .Lmode_16x16_cases, a table of offsets .Lmode_16x16 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock16x16_split_columns:
	str lr, [sp, #-4]!
	bl .Lmode_8x16
	add r11, r11, #8
	bl .Lmode_8x16
	sub r11, r11, #8
	bl .Ladd_coefficients_16x16
	ldr pc, [sp], #4

; .Lmode_16x16(r4 where to store the block's vector, r11): reads the mode of a 16x16 block (its code looked up by the
; next bits of the stream in .Lmode_16x16_codes, its length in .Lmode_16x16_lengths) and jumps to the routine of the
; mode, which returns to the caller.
; Not compiled: takes its arguments in r4 and r11, calls .Lrefill through bllt and jumps through a table of offsets
; it addresses with `sub r6, pc`.
.Lmode_16x16:
	mov r6, r3, lsr #27
	sub r5, pc, #(. + 8) - .Lmode_16x16_codes
	ldrb r5, [r5, r6]
	sub r6, pc, #(. + 8) - .Lmode_16x16_lengths
	ldrb r6, [r6, r5]
	mov r3, r3, lsl r6
	subs r2, r2, r6
	mov r8, lr
	bllt .Lrefill
	sub r6, pc, #(. + 8) - .Lmode_16x16_cases
	ldr r5, [r6, r5, lsl #2]
	mov lr, r8
	add pc, r5, r6

; Copy routines for a block 4 pixels wide, by case as for 16 pixels.
.Lcopy4_cases:
	.word .Lcopy4_align0 - .Lcopy4_cases
	.word .Lcopy4_align0_x - .Lcopy4_cases
	.word .Lcopy4_align1 - .Lcopy4_cases
	.word .Lcopy4_align1_x - .Lcopy4_cases
	.word .Lcopy4_align2 - .Lcopy4_cases
	.word .Lcopy4_align2_x - .Lcopy4_cases
	.word .Lcopy4_align3 - .Lcopy4_cases
	.word .Lcopy4_align3_x - .Lcopy4_cases
	.word .Lcopy4_align0_y - .Lcopy4_cases
	.word .Lcopy4_align0_xy - .Lcopy4_cases
	.word .Lcopy4_align1_y - .Lcopy4_cases
	.word .Lcopy4_align1_xy - .Lcopy4_cases
	.word .Lcopy4_align2_y - .Lcopy4_cases
	.word .Lcopy4_align2_xy - .Lcopy4_cases
	.word .Lcopy4_align3_y - .Lcopy4_cases
	.word .Lcopy4_align3_xy - .Lcopy4_cases

; .Lvector_copy8_read(r4, r5, r6, r11): as .Lvector_copy16_read for a block 8 pixels wide (.Lcopy8_cases, then
; .Lcopy4_cases for the chroma); .Lvector_copy8 likewise.
; Not compiled: takes its arguments in r4-r6 and r11, and jumps to the copy routines through tables it addresses with
; `sub r3, pc`, with return addresses made by `add lr, pc`.
.Lvector_copy8_read:
	stmfd sp!, {r4, r5, r6, r11, r12, lr}
	bl .Lread_signed
	mov r5, r6
	bl .Lread_signed
	add r9, r0, #956
	ldmia r9, {r7, r8}
	add r5, r5, r7
	add r6, r6, r8
.Lvector_copy8:
	stmia r4, {r5, r6}
	add r7, r5, r11, lsl #1
	and r7, r7, #7
	and r8, r6, #1
	add r7, r7, r8, lsl #3
	stmfd sp!, {r0, r1, r2, r3}
	ldr r2, [sp, #20]
	ldr r1, [r0, #12]
	add r0, r0, r2
	ldr r0, [r0, #12]
	mov r8, r6, asr #1
	add r0, r0, r11
	add r0, r0, r8, lsl #8
	add r0, r0, r5, asr #1
	add r1, r1, r11
	ldr r2, [sp, #24]
	sub r3, pc, #(. + 8) - .Lcopy8_cases
	add lr, pc, #.Lvector_copy8_chroma - (. + 8)
	ldr r8, [r3, r7, lsl #2]
	add pc, r8, r3
.Lvector_copy8_chroma:
	ldr r0, [sp]
	ldr r2, [sp, #20]
	ldr r1, [r0, #36]
	add r0, r0, r2
	ldr r0, [r0, #36]
	mov r8, r6, asr #2
	add r0, r0, r11, lsr #1
	add r0, r0, r8, lsl #8
	add r0, r0, r5, asr #2
	add r1, r1, r11, lsr #1
	ldr r2, [sp, #24]
	mov r2, r2, lsr #1
	sub r3, pc, #(. + 8) - .Lcopy4_cases
	add r5, r5, r11, lsl #1
	mov r5, r5, asr #1
	and r5, r5, #7
	mov r8, r6, asr #1
	and r8, r8, #1
	add r5, r5, r8, lsl #3
	add lr, pc, #.Lvector_copy8_second_chroma - (. + 8)
	mov r6, r0
	ldr r8, [r3, r5, lsl #2]
	add pc, r8, r3
.Lvector_copy8_second_chroma:
	ldr r2, [sp, #24]
	mov r2, r2, lsr #1
	add r0, r6, #128
	sub r1, r1, r2, lsl #8
	add r1, r1, #128
	sub r3, pc, #(. + 8) - .Lcopy4_cases
	add lr, pc, #.Lvector_copy8_done - (. + 8)
	ldr r8, [r3, r5, lsl #2]
	add pc, r8, r3
.Lvector_copy8_done:
	ldmfd sp!, {r0, r1, r2, r3, r4, r5, r6, r11, r12, pc}

; Mode of an 8x16 block by the next 4 bits of the stream, the routine of each mode (6 and 7 unused) and each
; mode's code length (the last two bytes unused).
.Lmode_8x16_codes:
	.byte 0, 0, 0, 0, 9, 9, 5, 4, 2, 2, 3, 8, 1, 1, 1, 1
.Lmode_8x16_cases:
	.word .Lblock8x16_predicted - .Lmode_8x16_cases
	.word .Lblock8x16_ref1 - .Lmode_8x16_cases
	.word .Lblock8x16_ref2 - .Lmode_8x16_cases
	.word .Lblock8x16_ref3 - .Lmode_8x16_cases
	.word .Lblock8x16_ref4 - .Lmode_8x16_cases
	.word .Lblock8x16_ref5 - .Lmode_8x16_cases
	.word 0
	.word 0
	.word .Lblock8x16_split_rows - .Lmode_8x16_cases
	.word .Lblock8x16_split_columns - .Lmode_8x16_cases
.Lmode_8x16_lengths:
	.byte 2, 2, 3, 4, 4, 4, 0, 0, 4, 3, 0, 0

; .Lblock8x16_predicted(r4, r11): copies the 8x16 block along the predicted vector from earlier picture 1.
; Not compiled: reached only through .Lmode_8x16_cases, a table of offsets .Lmode_8x16 addresses with `sub r6, pc`;
; it pushes the frame of .Lvector_copy8 and branches into it.
.Lblock8x16_predicted:
	mov r5, #4
	mov r6, #16
	stmfd sp!, {r4, r5, r6, r11, r12, lr}
	add r9, r0, #956
	ldmia r9, {r5, r6}
	b .Lvector_copy8

; .Lblock8x16_ref1(r4, r11): reads a vector and copies the 8x16 block from earlier picture 1 (.Lvector_copy8_read).
; Not compiled: reached only through .Lmode_8x16_cases, a table of offsets .Lmode_8x16 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock8x16_ref1:
	str lr, [sp, #-4]!
	mov r5, #4
	mov r6, #16
	bl .Lvector_copy8_read
	ldr pc, [sp], #4

; .Lblock8x16_ref2(r4, r11): reads a vector and copies the 8x16 block from earlier picture 2 (.Lvector_copy8_read).
; Not compiled: reached only through .Lmode_8x16_cases, a table of offsets .Lmode_8x16 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock8x16_ref2:
	str lr, [sp, #-4]!
	mov r5, #8
	mov r6, #16
	bl .Lvector_copy8_read
	ldr pc, [sp], #4

; .Lblock8x16_ref3(r4, r11): reads a vector and copies the 8x16 block from earlier picture 3 (.Lvector_copy8_read).
; Not compiled: reached only through .Lmode_8x16_cases, a table of offsets .Lmode_8x16 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock8x16_ref3:
	str lr, [sp, #-4]!
	mov r5, #12
	mov r6, #16
	bl .Lvector_copy8_read
	ldr pc, [sp], #4

; .Lblock8x16_ref4(r4, r11): reads a vector and copies the 8x16 block from earlier picture 4 (.Lvector_copy8_read).
; Not compiled: reached only through .Lmode_8x16_cases, a table of offsets .Lmode_8x16 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock8x16_ref4:
	str lr, [sp, #-4]!
	mov r5, #16
	mov r6, #16
	bl .Lvector_copy8_read
	ldr pc, [sp], #4

; .Lblock8x16_ref5(r4, r11): reads a vector and copies the 8x16 block from earlier picture 5 (.Lvector_copy8_read).
; Not compiled: reached only through .Lmode_8x16_cases, a table of offsets .Lmode_8x16 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock8x16_ref5:
	str lr, [sp, #-4]!
	mov r5, #20
	mov r6, #16
	bl .Lvector_copy8_read
	ldr pc, [sp], #4

; .Lblock8x16_split_rows(r4, r11): decodes the block as two 8x8 halves, the top one first.
; Not compiled: reached only through .Lmode_8x16_cases, a table of offsets .Lmode_8x16 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock8x16_split_rows:
	str lr, [sp, #-4]!
	bl .Lmode_8x8
	add r11, r11, #2048
	bl .Lmode_8x8
	sub r11, r11, #2048
	ldr pc, [sp], #4

; .Lblock8x16_split_columns(r4, r11): decodes the block as two 4x16 halves, the left one first.
; Not compiled: reached only through .Lmode_8x16_cases, a table of offsets .Lmode_8x16 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock8x16_split_columns:
	str lr, [sp, #-4]!
	bl .Lmode_4x16
	add r11, r11, #4
	bl .Lmode_4x16
	sub r11, r11, #4
	ldr pc, [sp], #4

; .Lmode_8x16(r4 where to store the block's vector, r11): reads the mode of an 8x16 block (its code looked up by the
; next bits of the stream in .Lmode_8x16_codes, its length in .Lmode_8x16_lengths) and jumps to the routine of the
; mode, which returns to the caller.
; Not compiled: takes its arguments in r4 and r11, calls .Lrefill through bllt and jumps through a table of offsets
; it addresses with `sub r6, pc`.
.Lmode_8x16:
	mov r6, r3, lsr #28
	sub r5, pc, #(. + 8) - .Lmode_8x16_codes
	ldrb r5, [r5, r6]
	sub r6, pc, #(. + 8) - .Lmode_8x16_lengths
	ldrb r6, [r6, r5]
	mov r3, r3, lsl r6
	subs r2, r2, r6
	mov r8, lr
	bllt .Lrefill
	sub r6, pc, #(. + 8) - .Lmode_8x16_cases
	ldr r5, [r6, r5, lsl #2]
	mov lr, r8
	add pc, r5, r6

; Copy routines for a block 2 pixels wide, by case: bit 0 a half-pixel step across, bit 1 the source address
; modulo 2, bit 2 a half-pixel step down.
.Lcopy2_cases:
	.word .Lcopy2_align0 - .Lcopy2_cases
	.word .Lcopy2_align0_x - .Lcopy2_cases
	.word .Lcopy2_align1 - .Lcopy2_cases
	.word .Lcopy2_align1_x - .Lcopy2_cases
	.word .Lcopy2_align0_y - .Lcopy2_cases
	.word .Lcopy2_align0_xy - .Lcopy2_cases
	.word .Lcopy2_align1_y - .Lcopy2_cases
	.word .Lcopy2_align1_xy - .Lcopy2_cases

; .Lvector_copy4_read(r4, r5, r6, r11): as .Lvector_copy16_read for a block 4 pixels wide (.Lcopy4_cases, then
; .Lcopy2_cases for the chroma); .Lvector_copy4 likewise.
; Not compiled: takes its arguments in r4-r6 and r11, and jumps to the copy routines through tables it addresses with
; `sub r3, pc`, with return addresses made by `add lr, pc`.
.Lvector_copy4_read:
	stmfd sp!, {r4, r5, r6, r11, r12, lr}
	bl .Lread_signed
	mov r5, r6
	bl .Lread_signed
	add r9, r0, #956
	ldmia r9, {r7, r8}
	add r5, r5, r7
	add r6, r6, r8
.Lvector_copy4:
	stmia r4, {r5, r6}
	add r7, r5, r11, lsl #1
	and r7, r7, #7
	and r8, r6, #1
	add r7, r7, r8, lsl #3
	stmfd sp!, {r0, r1, r2, r3}
	ldr r2, [sp, #20]
	ldr r1, [r0, #12]
	add r0, r0, r2
	ldr r0, [r0, #12]
	mov r8, r6, asr #1
	add r0, r0, r11
	add r0, r0, r8, lsl #8
	add r0, r0, r5, asr #1
	add r1, r1, r11
	ldr r2, [sp, #24]
	sub r3, pc, #(. + 8) - .Lcopy4_cases
	add lr, pc, #.Lvector_copy4_chroma - (. + 8)
	ldr r8, [r3, r7, lsl #2]
	add pc, r8, r3
.Lvector_copy4_chroma:
	ldr r0, [sp]
	ldr r2, [sp, #20]
	ldr r1, [r0, #36]
	add r0, r0, r2
	ldr r0, [r0, #36]
	mov r8, r6, asr #2
	add r0, r0, r11, lsr #1
	add r0, r0, r8, lsl #8
	add r0, r0, r5, asr #2
	add r1, r1, r11, lsr #1
	ldr r2, [sp, #24]
	mov r2, r2, lsr #1
	sub r3, pc, #(. + 8) - .Lcopy2_cases
	add r5, r5, r11, lsl #1
	mov r5, r5, asr #1
	and r5, r5, #3
	mov r8, r6, asr #1
	and r8, r8, #1
	add r5, r5, r8, lsl #2
	add lr, pc, #.Lvector_copy4_second_chroma - (. + 8)
	mov r6, r0
	ldr r8, [r3, r5, lsl #2]
	add pc, r8, r3
.Lvector_copy4_second_chroma:
	ldr r2, [sp, #24]
	mov r2, r2, lsr #1
	add r0, r6, #128
	sub r1, r1, r2, lsl #8
	add r1, r1, #128
	sub r3, pc, #(. + 8) - .Lcopy2_cases
	add lr, pc, #.Lvector_copy4_done - (. + 8)
	ldr r8, [r3, r5, lsl #2]
	add pc, r8, r3
.Lvector_copy4_done:
	ldmfd sp!, {r0, r1, r2, r3, r4, r5, r6, r11, r12, pc}

; Mode of a 4x16 block by the next 4 bits of the stream, the routine of each mode (6 and 7 unused) and each
; mode's code length (the last two bytes unused).
.Lmode_4x16_codes:
	.byte 3, 3, 9, 5, 0, 0, 0, 0, 4, 8, 2, 2, 1, 1, 1, 1
.Lmode_4x16_cases:
	.word .Lblock4x16_predicted - .Lmode_4x16_cases
	.word .Lblock4x16_ref1 - .Lmode_4x16_cases
	.word .Lblock4x16_ref2 - .Lmode_4x16_cases
	.word .Lblock4x16_ref3 - .Lmode_4x16_cases
	.word .Lblock4x16_ref4 - .Lmode_4x16_cases
	.word .Lblock4x16_ref5 - .Lmode_4x16_cases
	.word 0
	.word 0
	.word .Lblock4x16_split_rows - .Lmode_4x16_cases
	.word .Lblock4x16_split_columns - .Lmode_4x16_cases
.Lmode_4x16_lengths:
	.byte 2, 2, 3, 3, 4, 4, 0, 0, 4, 4, 0, 0

; .Lblock4x16_predicted(r4, r11): copies the 4x16 block along the predicted vector from earlier picture 1.
; Not compiled: reached only through .Lmode_4x16_cases, a table of offsets .Lmode_4x16 addresses with `sub r6, pc`;
; it pushes the frame of .Lvector_copy4 and branches into it.
.Lblock4x16_predicted:
	mov r5, #4
	mov r6, #16
	stmfd sp!, {r4, r5, r6, r11, r12, lr}
	add r9, r0, #956
	ldmia r9, {r5, r6}
	b .Lvector_copy4

; .Lblock4x16_ref1(r4, r11): reads a vector and copies the 4x16 block from earlier picture 1 (.Lvector_copy4_read).
; Not compiled: reached only through .Lmode_4x16_cases, a table of offsets .Lmode_4x16 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock4x16_ref1:
	str lr, [sp, #-4]!
	mov r5, #4
	mov r6, #16
	bl .Lvector_copy4_read
	ldr pc, [sp], #4

; .Lblock4x16_ref2(r4, r11): reads a vector and copies the 4x16 block from earlier picture 2 (.Lvector_copy4_read).
; Not compiled: reached only through .Lmode_4x16_cases, a table of offsets .Lmode_4x16 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock4x16_ref2:
	str lr, [sp, #-4]!
	mov r5, #8
	mov r6, #16
	bl .Lvector_copy4_read
	ldr pc, [sp], #4

; .Lblock4x16_ref3(r4, r11): reads a vector and copies the 4x16 block from earlier picture 3 (.Lvector_copy4_read).
; Not compiled: reached only through .Lmode_4x16_cases, a table of offsets .Lmode_4x16 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock4x16_ref3:
	str lr, [sp, #-4]!
	mov r5, #12
	mov r6, #16
	bl .Lvector_copy4_read
	ldr pc, [sp], #4

; .Lblock4x16_ref4(r4, r11): reads a vector and copies the 4x16 block from earlier picture 4 (.Lvector_copy4_read).
; Not compiled: reached only through .Lmode_4x16_cases, a table of offsets .Lmode_4x16 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock4x16_ref4:
	str lr, [sp, #-4]!
	mov r5, #16
	mov r6, #16
	bl .Lvector_copy4_read
	ldr pc, [sp], #4

; .Lblock4x16_ref5(r4, r11): reads a vector and copies the 4x16 block from earlier picture 5 (.Lvector_copy4_read).
; Not compiled: reached only through .Lmode_4x16_cases, a table of offsets .Lmode_4x16 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock4x16_ref5:
	str lr, [sp, #-4]!
	mov r5, #20
	mov r6, #16
	bl .Lvector_copy4_read
	ldr pc, [sp], #4

; .Lblock4x16_split_rows(r4, r11): decodes the block as two 4x8 halves, the top one first.
; Not compiled: reached only through .Lmode_4x16_cases, a table of offsets .Lmode_4x16 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock4x16_split_rows:
	str lr, [sp, #-4]!
	bl .Lmode_4x8
	add r11, r11, #2048
	bl .Lmode_4x8
	sub r11, r11, #2048
	ldr pc, [sp], #4

; .Lblock4x16_split_columns(r4, r11): decodes the block as two 2x16 halves, the left one first.
; Not compiled: reached only through .Lmode_4x16_cases, a table of offsets .Lmode_4x16 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock4x16_split_columns:
	str lr, [sp, #-4]!
	bl .Lmode_2x16
	add r11, r11, #2
	bl .Lmode_2x16
	sub r11, r11, #2
	ldr pc, [sp], #4

; .Lmode_4x16(r4 where to store the block's vector, r11): reads the mode of a 4x16 block (its code looked up by the
; next bits of the stream in .Lmode_4x16_codes, its length in .Lmode_4x16_lengths) and jumps to the routine of the
; mode, which returns to the caller.
; Not compiled: takes its arguments in r4 and r11, calls .Lrefill through bllt and jumps through a table of offsets
; it addresses with `sub r6, pc`.
.Lmode_4x16:
	mov r6, r3, lsr #28
	sub r5, pc, #(. + 8) - .Lmode_4x16_codes
	ldrb r5, [r5, r6]
	sub r6, pc, #(. + 8) - .Lmode_4x16_lengths
	ldrb r6, [r6, r5]
	mov r3, r3, lsl r6
	subs r2, r2, r6
	mov r8, lr
	bllt .Lrefill
	sub r6, pc, #(. + 8) - .Lmode_4x16_cases
	ldr r5, [r6, r5, lsl #2]
	mov lr, r8
	add pc, r5, r6

; Copy routines for a block 1 pixel wide, by case: bit 0 a half-pixel step across, bit 1 a half-pixel step down.
.Lcopy1_cases:
	.word .Lcopy1 - .Lcopy1_cases
	.word .Lcopy1_x - .Lcopy1_cases
	.word .Lcopy1_y - .Lcopy1_cases
	.word .Lcopy1_xy - .Lcopy1_cases

; .Lvector_copy2_read(r4, r5, r6, r11): as .Lvector_copy16_read for a block 2 pixels wide (.Lcopy2_cases, then
; .Lcopy1_cases for the chroma); .Lvector_copy2 likewise.
; Not compiled: takes its arguments in r4-r6 and r11, and jumps to the copy routines through tables it addresses with
; `sub r3, pc`, with return addresses made by `add lr, pc`.
.Lvector_copy2_read:
	stmfd sp!, {r4, r5, r6, r11, r12, lr}
	bl .Lread_signed
	mov r5, r6
	bl .Lread_signed
	add r9, r0, #956
	ldmia r9, {r7, r8}
	add r5, r5, r7
	add r6, r6, r8
.Lvector_copy2:
	stmia r4, {r5, r6}
	add r7, r5, r11, lsl #1
	and r7, r7, #3
	and r8, r6, #1
	add r7, r7, r8, lsl #2
	stmfd sp!, {r0, r1, r2, r3}
	ldr r2, [sp, #20]
	ldr r1, [r0, #12]
	add r0, r0, r2
	ldr r0, [r0, #12]
	mov r8, r6, asr #1
	add r0, r0, r11
	add r0, r0, r8, lsl #8
	add r0, r0, r5, asr #1
	add r1, r1, r11
	ldr r2, [sp, #24]
	sub r3, pc, #(. + 8) - .Lcopy2_cases
	add lr, pc, #.Lvector_copy2_chroma - (. + 8)
	ldr r8, [r3, r7, lsl #2]
	add pc, r8, r3
.Lvector_copy2_chroma:
	ldr r0, [sp]
	ldr r2, [sp, #20]
	ldr r1, [r0, #36]
	add r0, r0, r2
	ldr r0, [r0, #36]
	mov r8, r6, asr #2
	add r0, r0, r11, lsr #1
	add r0, r0, r8, lsl #8
	add r0, r0, r5, asr #2
	add r1, r1, r11, lsr #1
	ldr r2, [sp, #24]
	mov r2, r2, lsr #1
	sub r3, pc, #(. + 8) - .Lcopy1_cases
	add r5, r5, r11, lsl #1
	mov r5, r5, asr #1
	and r5, r5, #1
	mov r8, r6, asr #1
	and r8, r8, #1
	add r5, r5, r8, lsl #1
	add lr, pc, #.Lvector_copy2_second_chroma - (. + 8)
	mov r6, r0
	ldr r8, [r3, r5, lsl #2]
	add pc, r8, r3
.Lvector_copy2_second_chroma:
	ldr r2, [sp, #24]
	mov r2, r2, lsr #1
	add r0, r6, #128
	sub r1, r1, r2, lsl #8
	add r1, r1, #128
	sub r3, pc, #(. + 8) - .Lcopy1_cases
	add lr, pc, #.Lvector_copy2_done - (. + 8)
	ldr r8, [r3, r5, lsl #2]
	add pc, r8, r3
.Lvector_copy2_done:
	ldmfd sp!, {r0, r1, r2, r3, r4, r5, r6, r11, r12, pc}

; Mode of a 2x16 block by the next 5 bits of the stream, the routine of each mode (6, 7 and 9 unused) and each
; mode's code length (the last ten bytes unused).
.Lmode_2x16_codes:
	.byte 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1
	.byte 3, 3, 3, 3, 4, 4, 8, 5, 2, 2, 2, 2, 0, 0, 0, 0
.Lmode_2x16_cases:
	.word .Lblock2x16_predicted - .Lmode_2x16_cases
	.word .Lblock2x16_ref1 - .Lmode_2x16_cases
	.word .Lblock2x16_ref2 - .Lmode_2x16_cases
	.word .Lblock2x16_ref3 - .Lmode_2x16_cases
	.word .Lblock2x16_ref4 - .Lmode_2x16_cases
	.word .Lblock2x16_ref5 - .Lmode_2x16_cases
	.word 0
	.word 0
	.word .Lblock2x16_split_rows - .Lmode_2x16_cases
	.word 0
.Lmode_2x16_lengths:
	.byte 3, 1, 3, 3, 4, 5, 0, 0, 5, 0
	.byte 0, 0, 0, 0, 0, 0, 0, 0, 0, 0

; .Lblock2x16_predicted(r4, r11): copies the 2x16 block along the predicted vector from earlier picture 1.
; Not compiled: reached only through .Lmode_2x16_cases, a table of offsets .Lmode_2x16 addresses with `sub r6, pc`;
; it pushes the frame of .Lvector_copy2 and branches into it.
.Lblock2x16_predicted:
	mov r5, #4
	mov r6, #16
	stmfd sp!, {r4, r5, r6, r11, r12, lr}
	add r9, r0, #956
	ldmia r9, {r5, r6}
	b .Lvector_copy2

; .Lblock2x16_ref1(r4, r11): reads a vector and copies the 2x16 block from earlier picture 1 (.Lvector_copy2_read).
; Not compiled: reached only through .Lmode_2x16_cases, a table of offsets .Lmode_2x16 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock2x16_ref1:
	str lr, [sp, #-4]!
	mov r5, #4
	mov r6, #16
	bl .Lvector_copy2_read
	ldr pc, [sp], #4

; .Lblock2x16_ref2(r4, r11): reads a vector and copies the 2x16 block from earlier picture 2 (.Lvector_copy2_read).
; Not compiled: reached only through .Lmode_2x16_cases, a table of offsets .Lmode_2x16 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock2x16_ref2:
	str lr, [sp, #-4]!
	mov r5, #8
	mov r6, #16
	bl .Lvector_copy2_read
	ldr pc, [sp], #4

; .Lblock2x16_ref3(r4, r11): reads a vector and copies the 2x16 block from earlier picture 3 (.Lvector_copy2_read).
; Not compiled: reached only through .Lmode_2x16_cases, a table of offsets .Lmode_2x16 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock2x16_ref3:
	str lr, [sp, #-4]!
	mov r5, #12
	mov r6, #16
	bl .Lvector_copy2_read
	ldr pc, [sp], #4

; .Lblock2x16_ref4(r4, r11): reads a vector and copies the 2x16 block from earlier picture 4 (.Lvector_copy2_read).
; Not compiled: reached only through .Lmode_2x16_cases, a table of offsets .Lmode_2x16 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock2x16_ref4:
	str lr, [sp, #-4]!
	mov r5, #16
	mov r6, #16
	bl .Lvector_copy2_read
	ldr pc, [sp], #4

; .Lblock2x16_ref5(r4, r11): reads a vector and copies the 2x16 block from earlier picture 5 (.Lvector_copy2_read).
; Not compiled: reached only through .Lmode_2x16_cases, a table of offsets .Lmode_2x16 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock2x16_ref5:
	str lr, [sp, #-4]!
	mov r5, #20
	mov r6, #16
	bl .Lvector_copy2_read
	ldr pc, [sp], #4

; .Lblock2x16_split_rows(r4, r11): decodes the block as two 2x8 halves, the top one first.
; Not compiled: reached only through .Lmode_2x16_cases, a table of offsets .Lmode_2x16 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock2x16_split_rows:
	str lr, [sp, #-4]!
	bl .Lmode_2x8
	add r11, r11, #2048
	bl .Lmode_2x8
	sub r11, r11, #2048
	ldr pc, [sp], #4

; .Lmode_2x16(r4 where to store the block's vector, r11): reads the mode of a 2x16 block (its code looked up by the
; next bits of the stream in .Lmode_2x16_codes, its length in .Lmode_2x16_lengths) and jumps to the routine of the
; mode, which returns to the caller.
; Not compiled: takes its arguments in r4 and r11, calls .Lrefill through bllt and jumps through a table of offsets
; it addresses with `sub r6, pc`.
.Lmode_2x16:
	mov r6, r3, lsr #27
	sub r5, pc, #(. + 8) - .Lmode_2x16_codes
	ldrb r5, [r5, r6]
	sub r6, pc, #(. + 8) - .Lmode_2x16_lengths
	ldrb r6, [r6, r5]
	mov r3, r3, lsl r6
	subs r2, r2, r6
	mov r8, lr
	bllt .Lrefill
	sub r6, pc, #(. + 8) - .Lmode_2x16_cases
	ldr r5, [r6, r5, lsl #2]
	mov lr, r8
	add pc, r5, r6

; Mode of a 16x8 block by the next 4 bits of the stream, the routine of each mode (6 and 7 unused) and each
; mode's code length (the last two bytes unused).
.Lmode_16x8_codes:
	.byte 0, 0, 0, 0, 5, 4, 8, 8, 2, 2, 3, 9, 1, 1, 1, 1
.Lmode_16x8_cases:
	.word .Lblock16x8_predicted - .Lmode_16x8_cases
	.word .Lblock16x8_ref1 - .Lmode_16x8_cases
	.word .Lblock16x8_ref2 - .Lmode_16x8_cases
	.word .Lblock16x8_ref3 - .Lmode_16x8_cases
	.word .Lblock16x8_ref4 - .Lmode_16x8_cases
	.word .Lblock16x8_ref5 - .Lmode_16x8_cases
	.word 0
	.word 0
	.word .Lblock16x8_split_rows - .Lmode_16x8_cases
	.word .Lblock16x8_split_columns - .Lmode_16x8_cases
.Lmode_16x8_lengths:
	.byte 2, 2, 3, 4, 4, 4, 0, 0, 3, 4, 0, 0

; .Lblock16x8_predicted(r4, r11): copies the 16x8 block along the predicted vector from earlier picture 1.
; Not compiled: reached only through .Lmode_16x8_cases, a table of offsets .Lmode_16x8 addresses with `sub r6, pc`;
; it pushes the frame of .Lvector_copy16 and branches into it.
.Lblock16x8_predicted:
	mov r5, #4
	mov r6, #8
	stmfd sp!, {r4, r5, r6, r11, r12, lr}
	add r9, r0, #956
	ldmia r9, {r5, r6}
	b .Lvector_copy16

; .Lblock16x8_ref1(r4, r11): reads a vector and copies the 16x8 block from earlier picture 1 (.Lvector_copy16_read).
; Not compiled: reached only through .Lmode_16x8_cases, a table of offsets .Lmode_16x8 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock16x8_ref1:
	str lr, [sp, #-4]!
	mov r5, #4
	mov r6, #8
	bl .Lvector_copy16_read
	ldr pc, [sp], #4

; .Lblock16x8_ref2(r4, r11): reads a vector and copies the 16x8 block from earlier picture 2 (.Lvector_copy16_read).
; Not compiled: reached only through .Lmode_16x8_cases, a table of offsets .Lmode_16x8 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock16x8_ref2:
	str lr, [sp, #-4]!
	mov r5, #8
	mov r6, #8
	bl .Lvector_copy16_read
	ldr pc, [sp], #4

; .Lblock16x8_ref3(r4, r11): reads a vector and copies the 16x8 block from earlier picture 3 (.Lvector_copy16_read).
; Not compiled: reached only through .Lmode_16x8_cases, a table of offsets .Lmode_16x8 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock16x8_ref3:
	str lr, [sp, #-4]!
	mov r5, #12
	mov r6, #8
	bl .Lvector_copy16_read
	ldr pc, [sp], #4

; .Lblock16x8_ref4(r4, r11): reads a vector and copies the 16x8 block from earlier picture 4 (.Lvector_copy16_read).
; Not compiled: reached only through .Lmode_16x8_cases, a table of offsets .Lmode_16x8 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock16x8_ref4:
	str lr, [sp, #-4]!
	mov r5, #16
	mov r6, #8
	bl .Lvector_copy16_read
	ldr pc, [sp], #4

; .Lblock16x8_ref5(r4, r11): reads a vector and copies the 16x8 block from earlier picture 5 (.Lvector_copy16_read).
; Not compiled: reached only through .Lmode_16x8_cases, a table of offsets .Lmode_16x8 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock16x8_ref5:
	str lr, [sp, #-4]!
	mov r5, #20
	mov r6, #8
	bl .Lvector_copy16_read
	ldr pc, [sp], #4

; .Lblock16x8_split_rows(r4, r11): decodes the block as two 16x4 halves, the top one first.
; Not compiled: reached only through .Lmode_16x8_cases, a table of offsets .Lmode_16x8 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock16x8_split_rows:
	str lr, [sp, #-4]!
	bl .Lmode_16x4
	add r11, r11, #1024
	bl .Lmode_16x4
	sub r11, r11, #1024
	ldr pc, [sp], #4

; .Lblock16x8_split_columns(r4, r11): decodes the block as two 8x8 halves, the left one first.
; Not compiled: reached only through .Lmode_16x8_cases, a table of offsets .Lmode_16x8 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock16x8_split_columns:
	str lr, [sp, #-4]!
	bl .Lmode_8x8
	add r11, r11, #8
	bl .Lmode_8x8
	sub r11, r11, #8
	ldr pc, [sp], #4

; .Lmode_16x8(r4 where to store the block's vector, r11): reads the mode of a 16x8 block (its code looked up by the
; next bits of the stream in .Lmode_16x8_codes, its length in .Lmode_16x8_lengths) and jumps to the routine of the
; mode, which returns to the caller.
; Not compiled: takes its arguments in r4 and r11, calls .Lrefill through bllt and jumps through a table of offsets
; it addresses with `sub r6, pc`.
.Lmode_16x8:
	mov r6, r3, lsr #28
	sub r5, pc, #(. + 8) - .Lmode_16x8_codes
	ldrb r5, [r5, r6]
	sub r6, pc, #(. + 8) - .Lmode_16x8_lengths
	ldrb r6, [r6, r5]
	mov r3, r3, lsl r6
	subs r2, r2, r6
	mov r8, lr
	bllt .Lrefill
	sub r6, pc, #(. + 8) - .Lmode_16x8_cases
	ldr r5, [r6, r5, lsl #2]
	mov lr, r8
	add pc, r5, r6

; Mode of a 16x4 block by the next 4 bits of the stream, the routine of each mode (6 and 7 unused) and each
; mode's code length (the last two bytes unused).
.Lmode_16x4_codes:
	.byte 0, 0, 0, 0, 3, 3, 8, 4, 2, 2, 5, 9, 1, 1, 1, 1
.Lmode_16x4_cases:
	.word .Lblock16x4_predicted - .Lmode_16x4_cases
	.word .Lblock16x4_ref1 - .Lmode_16x4_cases
	.word .Lblock16x4_ref2 - .Lmode_16x4_cases
	.word .Lblock16x4_ref3 - .Lmode_16x4_cases
	.word .Lblock16x4_ref4 - .Lmode_16x4_cases
	.word .Lblock16x4_ref5 - .Lmode_16x4_cases
	.word 0
	.word 0
	.word .Lblock16x4_split_rows - .Lmode_16x4_cases
	.word .Lblock16x4_split_columns - .Lmode_16x4_cases
.Lmode_16x4_lengths:
	.byte 2, 2, 3, 3, 4, 4, 0, 0, 4, 4, 0, 0

; .Lblock16x4_predicted(r4, r11): copies the 16x4 block along the predicted vector from earlier picture 1.
; Not compiled: reached only through .Lmode_16x4_cases, a table of offsets .Lmode_16x4 addresses with `sub r6, pc`;
; it pushes the frame of .Lvector_copy16 and branches into it.
.Lblock16x4_predicted:
	mov r5, #4
	mov r6, #4
	stmfd sp!, {r4, r5, r6, r11, r12, lr}
	add r9, r0, #956
	ldmia r9, {r5, r6}
	b .Lvector_copy16

; .Lblock16x4_ref1(r4, r11): reads a vector and copies the 16x4 block from earlier picture 1 (.Lvector_copy16_read).
; Not compiled: reached only through .Lmode_16x4_cases, a table of offsets .Lmode_16x4 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock16x4_ref1:
	str lr, [sp, #-4]!
	mov r5, #4
	mov r6, #4
	bl .Lvector_copy16_read
	ldr pc, [sp], #4

; .Lblock16x4_ref2(r4, r11): reads a vector and copies the 16x4 block from earlier picture 2 (.Lvector_copy16_read).
; Not compiled: reached only through .Lmode_16x4_cases, a table of offsets .Lmode_16x4 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock16x4_ref2:
	str lr, [sp, #-4]!
	mov r5, #8
	mov r6, #4
	bl .Lvector_copy16_read
	ldr pc, [sp], #4

; .Lblock16x4_ref3(r4, r11): reads a vector and copies the 16x4 block from earlier picture 3 (.Lvector_copy16_read).
; Not compiled: reached only through .Lmode_16x4_cases, a table of offsets .Lmode_16x4 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock16x4_ref3:
	str lr, [sp, #-4]!
	mov r5, #12
	mov r6, #4
	bl .Lvector_copy16_read
	ldr pc, [sp], #4

; .Lblock16x4_ref4(r4, r11): reads a vector and copies the 16x4 block from earlier picture 4 (.Lvector_copy16_read).
; Not compiled: reached only through .Lmode_16x4_cases, a table of offsets .Lmode_16x4 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock16x4_ref4:
	str lr, [sp, #-4]!
	mov r5, #16
	mov r6, #4
	bl .Lvector_copy16_read
	ldr pc, [sp], #4

; .Lblock16x4_ref5(r4, r11): reads a vector and copies the 16x4 block from earlier picture 5 (.Lvector_copy16_read).
; Not compiled: reached only through .Lmode_16x4_cases, a table of offsets .Lmode_16x4 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock16x4_ref5:
	str lr, [sp, #-4]!
	mov r5, #20
	mov r6, #4
	bl .Lvector_copy16_read
	ldr pc, [sp], #4

; .Lblock16x4_split_rows(r4, r11): decodes the block as two 16x2 halves, the top one first.
; Not compiled: reached only through .Lmode_16x4_cases, a table of offsets .Lmode_16x4 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock16x4_split_rows:
	str lr, [sp, #-4]!
	bl .Lmode_16x2
	add r11, r11, #512
	bl .Lmode_16x2
	sub r11, r11, #512
	ldr pc, [sp], #4

; .Lblock16x4_split_columns(r4, r11): decodes the block as two 8x4 halves, the left one first.
; Not compiled: reached only through .Lmode_16x4_cases, a table of offsets .Lmode_16x4 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock16x4_split_columns:
	str lr, [sp, #-4]!
	bl .Lmode_8x4
	add r11, r11, #8
	bl .Lmode_8x4
	sub r11, r11, #8
	ldr pc, [sp], #4

; .Lmode_16x4(r4 where to store the block's vector, r11): reads the mode of a 16x4 block (its code looked up by the
; next bits of the stream in .Lmode_16x4_codes, its length in .Lmode_16x4_lengths) and jumps to the routine of the
; mode, which returns to the caller.
; Not compiled: takes its arguments in r4 and r11, calls .Lrefill through bllt and jumps through a table of offsets
; it addresses with `sub r6, pc`.
.Lmode_16x4:
	mov r6, r3, lsr #28
	sub r5, pc, #(. + 8) - .Lmode_16x4_codes
	ldrb r5, [r5, r6]
	sub r6, pc, #(. + 8) - .Lmode_16x4_lengths
	ldrb r6, [r6, r5]
	mov r3, r3, lsl r6
	subs r2, r2, r6
	mov r8, lr
	bllt .Lrefill
	sub r6, pc, #(. + 8) - .Lmode_16x4_cases
	ldr r5, [r6, r5, lsl #2]
	mov lr, r8
	add pc, r5, r6

; Mode of a 16x2 block by the next 4 bits of the stream, the routine of each mode (6 to 8 unused) and each
; mode's code length (the last two bytes unused).
.Lmode_16x2_codes:
	.byte 1, 1, 1, 1, 1, 1, 1, 1, 9, 4, 2, 2, 0, 0, 5, 3
.Lmode_16x2_cases:
	.word .Lblock16x2_predicted - .Lmode_16x2_cases
	.word .Lblock16x2_ref1 - .Lmode_16x2_cases
	.word .Lblock16x2_ref2 - .Lmode_16x2_cases
	.word .Lblock16x2_ref3 - .Lmode_16x2_cases
	.word .Lblock16x2_ref4 - .Lmode_16x2_cases
	.word .Lblock16x2_ref5 - .Lmode_16x2_cases
	.word 0
	.word 0
	.word 0
	.word .Lblock16x2_split_columns - .Lmode_16x2_cases
.Lmode_16x2_lengths:
	.byte 3, 1, 3, 4, 4, 4, 0, 0, 0, 4, 0, 0

; .Lblock16x2_predicted(r4, r11): copies the 16x2 block along the predicted vector from earlier picture 1.
; Not compiled: reached only through .Lmode_16x2_cases, a table of offsets .Lmode_16x2 addresses with `sub r6, pc`;
; it pushes the frame of .Lvector_copy16 and branches into it.
.Lblock16x2_predicted:
	mov r5, #4
	mov r6, #2
	stmfd sp!, {r4, r5, r6, r11, r12, lr}
	add r9, r0, #956
	ldmia r9, {r5, r6}
	b .Lvector_copy16

; .Lblock16x2_ref1(r4, r11): reads a vector and copies the 16x2 block from earlier picture 1 (.Lvector_copy16_read).
; Not compiled: reached only through .Lmode_16x2_cases, a table of offsets .Lmode_16x2 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock16x2_ref1:
	str lr, [sp, #-4]!
	mov r5, #4
	mov r6, #2
	bl .Lvector_copy16_read
	ldr pc, [sp], #4

; .Lblock16x2_ref2(r4, r11): reads a vector and copies the 16x2 block from earlier picture 2 (.Lvector_copy16_read).
; Not compiled: reached only through .Lmode_16x2_cases, a table of offsets .Lmode_16x2 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock16x2_ref2:
	str lr, [sp, #-4]!
	mov r5, #8
	mov r6, #2
	bl .Lvector_copy16_read
	ldr pc, [sp], #4

; .Lblock16x2_ref3(r4, r11): reads a vector and copies the 16x2 block from earlier picture 3 (.Lvector_copy16_read).
; Not compiled: reached only through .Lmode_16x2_cases, a table of offsets .Lmode_16x2 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock16x2_ref3:
	str lr, [sp, #-4]!
	mov r5, #12
	mov r6, #2
	bl .Lvector_copy16_read
	ldr pc, [sp], #4

; .Lblock16x2_ref4(r4, r11): reads a vector and copies the 16x2 block from earlier picture 4 (.Lvector_copy16_read).
; Not compiled: reached only through .Lmode_16x2_cases, a table of offsets .Lmode_16x2 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock16x2_ref4:
	str lr, [sp, #-4]!
	mov r5, #16
	mov r6, #2
	bl .Lvector_copy16_read
	ldr pc, [sp], #4

; .Lblock16x2_ref5(r4, r11): reads a vector and copies the 16x2 block from earlier picture 5 (.Lvector_copy16_read).
; Not compiled: reached only through .Lmode_16x2_cases, a table of offsets .Lmode_16x2 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock16x2_ref5:
	str lr, [sp, #-4]!
	mov r5, #20
	mov r6, #2
	bl .Lvector_copy16_read
	ldr pc, [sp], #4

; .Lblock16x2_split_columns(r4, r11): decodes the block as two 8x2 halves, the left one first.
; Not compiled: reached only through .Lmode_16x2_cases, a table of offsets .Lmode_16x2 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock16x2_split_columns:
	str lr, [sp, #-4]!
	bl .Lmode_8x2
	add r11, r11, #8
	bl .Lmode_8x2
	sub r11, r11, #8
	ldr pc, [sp], #4

; .Lmode_16x2(r4 where to store the block's vector, r11): reads the mode of a 16x2 block (its code looked up by the
; next bits of the stream in .Lmode_16x2_codes, its length in .Lmode_16x2_lengths) and jumps to the routine of the
; mode, which returns to the caller.
; Not compiled: takes its arguments in r4 and r11, calls .Lrefill through bllt and jumps through a table of offsets
; it addresses with `sub r6, pc`.
.Lmode_16x2:
	mov r6, r3, lsr #28
	sub r5, pc, #(. + 8) - .Lmode_16x2_codes
	ldrb r5, [r5, r6]
	sub r6, pc, #(. + 8) - .Lmode_16x2_lengths
	ldrb r6, [r6, r5]
	mov r3, r3, lsl r6
	subs r2, r2, r6
	mov r8, lr
	bllt .Lrefill
	sub r6, pc, #(. + 8) - .Lmode_16x2_cases
	ldr r5, [r6, r5, lsl #2]
	mov lr, r8
	add pc, r5, r6

; Mode of an 8x8 block by the next 4 bits of the stream, the routine of each mode (6 and 7 unused) and each
; mode's code length (the last two bytes unused).
.Lmode_8x8_codes:
	.byte 0, 0, 0, 0, 3, 3, 5, 9, 4, 8, 2, 2, 1, 1, 1, 1
.Lmode_8x8_cases:
	.word .Lblock8x8_predicted - .Lmode_8x8_cases
	.word .Lblock8x8_ref1 - .Lmode_8x8_cases
	.word .Lblock8x8_ref2 - .Lmode_8x8_cases
	.word .Lblock8x8_ref3 - .Lmode_8x8_cases
	.word .Lblock8x8_ref4 - .Lmode_8x8_cases
	.word .Lblock8x8_ref5 - .Lmode_8x8_cases
	.word 0
	.word 0
	.word .Lblock8x8_split_rows - .Lmode_8x8_cases
	.word .Lblock8x8_split_columns - .Lmode_8x8_cases
.Lmode_8x8_lengths:
	.byte 2, 2, 3, 3, 4, 4, 0, 0, 4, 4, 0, 0

; .Lblock8x8_predicted(r4, r11): copies the 8x8 block along the predicted vector from earlier picture 1.
; Not compiled: reached only through .Lmode_8x8_cases, a table of offsets .Lmode_8x8 addresses with `sub r6, pc`; it
; pushes the frame of .Lvector_copy8 and branches into it.
.Lblock8x8_predicted:
	mov r5, #4
	mov r6, #8
	stmfd sp!, {r4, r5, r6, r11, r12, lr}
	add r9, r0, #956
	ldmia r9, {r5, r6}
	b .Lvector_copy8

; .Lblock8x8_ref1(r4, r11): reads a vector and copies the 8x8 block from earlier picture 1 (.Lvector_copy8_read).
; Not compiled: reached only through .Lmode_8x8_cases, a table of offsets .Lmode_8x8 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock8x8_ref1:
	str lr, [sp, #-4]!
	mov r5, #4
	mov r6, #8
	bl .Lvector_copy8_read
	ldr pc, [sp], #4

; .Lblock8x8_ref2(r4, r11): reads a vector and copies the 8x8 block from earlier picture 2 (.Lvector_copy8_read).
; Not compiled: reached only through .Lmode_8x8_cases, a table of offsets .Lmode_8x8 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock8x8_ref2:
	str lr, [sp, #-4]!
	mov r5, #8
	mov r6, #8
	bl .Lvector_copy8_read
	ldr pc, [sp], #4

; .Lblock8x8_ref3(r4, r11): reads a vector and copies the 8x8 block from earlier picture 3 (.Lvector_copy8_read).
; Not compiled: reached only through .Lmode_8x8_cases, a table of offsets .Lmode_8x8 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock8x8_ref3:
	str lr, [sp, #-4]!
	mov r5, #12
	mov r6, #8
	bl .Lvector_copy8_read
	ldr pc, [sp], #4

; .Lblock8x8_ref4(r4, r11): reads a vector and copies the 8x8 block from earlier picture 4 (.Lvector_copy8_read).
; Not compiled: reached only through .Lmode_8x8_cases, a table of offsets .Lmode_8x8 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock8x8_ref4:
	str lr, [sp, #-4]!
	mov r5, #16
	mov r6, #8
	bl .Lvector_copy8_read
	ldr pc, [sp], #4

; .Lblock8x8_ref5(r4, r11): reads a vector and copies the 8x8 block from earlier picture 5 (.Lvector_copy8_read).
; Not compiled: reached only through .Lmode_8x8_cases, a table of offsets .Lmode_8x8 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock8x8_ref5:
	str lr, [sp, #-4]!
	mov r5, #20
	mov r6, #8
	bl .Lvector_copy8_read
	ldr pc, [sp], #4

; .Lblock8x8_split_rows(r4, r11): decodes the block as two 8x4 halves, the top one first.
; Not compiled: reached only through .Lmode_8x8_cases, a table of offsets .Lmode_8x8 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock8x8_split_rows:
	str lr, [sp, #-4]!
	bl .Lmode_8x4
	add r11, r11, #1024
	bl .Lmode_8x4
	sub r11, r11, #1024
	ldr pc, [sp], #4

; .Lblock8x8_split_columns(r4, r11): decodes the block as two 4x8 halves, the left one first.
; Not compiled: reached only through .Lmode_8x8_cases, a table of offsets .Lmode_8x8 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock8x8_split_columns:
	str lr, [sp, #-4]!
	bl .Lmode_4x8
	add r11, r11, #4
	bl .Lmode_4x8
	sub r11, r11, #4
	ldr pc, [sp], #4

; .Lmode_8x8(r4 where to store the block's vector, r11): reads the mode of an 8x8 block (its code looked up by the
; next bits of the stream in .Lmode_8x8_codes, its length in .Lmode_8x8_lengths) and jumps to the routine of the
; mode, which returns to the caller.
; Not compiled: takes its arguments in r4 and r11, calls .Lrefill through bllt and jumps through a table of offsets
; it addresses with `sub r6, pc`.
.Lmode_8x8:
	mov r6, r3, lsr #28
	sub r5, pc, #(. + 8) - .Lmode_8x8_codes
	ldrb r5, [r5, r6]
	sub r6, pc, #(. + 8) - .Lmode_8x8_lengths
	ldrb r6, [r6, r5]
	mov r3, r3, lsl r6
	subs r2, r2, r6
	mov r8, lr
	bllt .Lrefill
	sub r6, pc, #(. + 8) - .Lmode_8x8_cases
	ldr r5, [r6, r5, lsl #2]
	mov lr, r8
	add pc, r5, r6

; Mode of an 8x4 block by the next 4 bits of the stream, the routine of each mode (6 and 7 unused) and each
; mode's code length (the last two bytes unused).
.Lmode_8x4_codes:
	.byte 2, 2, 2, 2, 8, 9, 3, 3, 5, 4, 0, 0, 1, 1, 1, 1
.Lmode_8x4_cases:
	.word .Lblock8x4_predicted - .Lmode_8x4_cases
	.word .Lblock8x4_ref1 - .Lmode_8x4_cases
	.word .Lblock8x4_ref2 - .Lmode_8x4_cases
	.word .Lblock8x4_ref3 - .Lmode_8x4_cases
	.word .Lblock8x4_ref4 - .Lmode_8x4_cases
	.word .Lblock8x4_ref5 - .Lmode_8x4_cases
	.word 0
	.word 0
	.word .Lblock8x4_split_rows - .Lmode_8x4_cases
	.word .Lblock8x4_split_columns - .Lmode_8x4_cases
.Lmode_8x4_lengths:
	.byte 3, 2, 2, 3, 4, 4, 0, 0, 4, 4, 0, 0

; .Lblock8x4_predicted(r4, r11): copies the 8x4 block along the predicted vector from earlier picture 1.
; Not compiled: reached only through .Lmode_8x4_cases, a table of offsets .Lmode_8x4 addresses with `sub r6, pc`; it
; pushes the frame of .Lvector_copy8 and branches into it.
.Lblock8x4_predicted:
	mov r5, #4
	mov r6, #4
	stmfd sp!, {r4, r5, r6, r11, r12, lr}
	add r9, r0, #956
	ldmia r9, {r5, r6}
	b .Lvector_copy8

; .Lblock8x4_ref1(r4, r11): reads a vector and copies the 8x4 block from earlier picture 1 (.Lvector_copy8_read).
; Not compiled: reached only through .Lmode_8x4_cases, a table of offsets .Lmode_8x4 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock8x4_ref1:
	str lr, [sp, #-4]!
	mov r5, #4
	mov r6, #4
	bl .Lvector_copy8_read
	ldr pc, [sp], #4

; .Lblock8x4_ref2(r4, r11): reads a vector and copies the 8x4 block from earlier picture 2 (.Lvector_copy8_read).
; Not compiled: reached only through .Lmode_8x4_cases, a table of offsets .Lmode_8x4 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock8x4_ref2:
	str lr, [sp, #-4]!
	mov r5, #8
	mov r6, #4
	bl .Lvector_copy8_read
	ldr pc, [sp], #4

; .Lblock8x4_ref3(r4, r11): reads a vector and copies the 8x4 block from earlier picture 3 (.Lvector_copy8_read).
; Not compiled: reached only through .Lmode_8x4_cases, a table of offsets .Lmode_8x4 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock8x4_ref3:
	str lr, [sp, #-4]!
	mov r5, #12
	mov r6, #4
	bl .Lvector_copy8_read
	ldr pc, [sp], #4

; .Lblock8x4_ref4(r4, r11): reads a vector and copies the 8x4 block from earlier picture 4 (.Lvector_copy8_read).
; Not compiled: reached only through .Lmode_8x4_cases, a table of offsets .Lmode_8x4 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock8x4_ref4:
	str lr, [sp, #-4]!
	mov r5, #16
	mov r6, #4
	bl .Lvector_copy8_read
	ldr pc, [sp], #4

; .Lblock8x4_ref5(r4, r11): reads a vector and copies the 8x4 block from earlier picture 5 (.Lvector_copy8_read).
; Not compiled: reached only through .Lmode_8x4_cases, a table of offsets .Lmode_8x4 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock8x4_ref5:
	str lr, [sp, #-4]!
	mov r5, #20
	mov r6, #4
	bl .Lvector_copy8_read
	ldr pc, [sp], #4

; .Lblock8x4_split_rows(r4, r11): decodes the block as two 8x2 halves, the top one first.
; Not compiled: reached only through .Lmode_8x4_cases, a table of offsets .Lmode_8x4 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock8x4_split_rows:
	str lr, [sp, #-4]!
	bl .Lmode_8x2
	add r11, r11, #512
	bl .Lmode_8x2
	sub r11, r11, #512
	ldr pc, [sp], #4

; .Lblock8x4_split_columns(r4, r11): decodes the block as two 4x4 halves, the left one first.
; Not compiled: reached only through .Lmode_8x4_cases, a table of offsets .Lmode_8x4 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock8x4_split_columns:
	str lr, [sp, #-4]!
	bl .Lmode_4x4
	add r11, r11, #4
	bl .Lmode_4x4
	sub r11, r11, #4
	ldr pc, [sp], #4

; .Lmode_8x4(r4 where to store the block's vector, r11): reads the mode of an 8x4 block (its code looked up by the
; next bits of the stream in .Lmode_8x4_codes, its length in .Lmode_8x4_lengths) and jumps to the routine of the
; mode, which returns to the caller.
; Not compiled: takes its arguments in r4 and r11, calls .Lrefill through bllt and jumps through a table of offsets
; it addresses with `sub r6, pc`.
.Lmode_8x4:
	mov r6, r3, lsr #28
	sub r5, pc, #(. + 8) - .Lmode_8x4_codes
	ldrb r5, [r5, r6]
	sub r6, pc, #(. + 8) - .Lmode_8x4_lengths
	ldrb r6, [r6, r5]
	mov r3, r3, lsl r6
	subs r2, r2, r6
	mov r8, lr
	bllt .Lrefill
	sub r6, pc, #(. + 8) - .Lmode_8x4_cases
	ldr r5, [r6, r5, lsl #2]
	mov lr, r8
	add pc, r5, r6

; Mode of an 8x2 block by the next 4 bits of the stream, the routine of each mode (6 to 8 unused) and each
; mode's code length (the last two bytes unused).
.Lmode_8x2_codes:
	.byte 2, 2, 2, 2, 4, 4, 9, 5, 3, 3, 0, 0, 1, 1, 1, 1
.Lmode_8x2_cases:
	.word .Lblock8x2_predicted - .Lmode_8x2_cases
	.word .Lblock8x2_ref1 - .Lmode_8x2_cases
	.word .Lblock8x2_ref2 - .Lmode_8x2_cases
	.word .Lblock8x2_ref3 - .Lmode_8x2_cases
	.word .Lblock8x2_ref4 - .Lmode_8x2_cases
	.word .Lblock8x2_ref5 - .Lmode_8x2_cases
	.word 0
	.word 0
	.word 0
	.word .Lblock8x2_split_columns - .Lmode_8x2_cases
.Lmode_8x2_lengths:
	.byte 3, 2, 2, 3, 3, 4, 0, 0, 0, 4, 0, 0

; .Lblock8x2_predicted(r4, r11): copies the 8x2 block along the predicted vector from earlier picture 1.
; Not compiled: reached only through .Lmode_8x2_cases, a table of offsets .Lmode_8x2 addresses with `sub r6, pc`; it
; pushes the frame of .Lvector_copy8 and branches into it.
.Lblock8x2_predicted:
	mov r5, #4
	mov r6, #2
	stmfd sp!, {r4, r5, r6, r11, r12, lr}
	add r9, r0, #956
	ldmia r9, {r5, r6}
	b .Lvector_copy8

; .Lblock8x2_ref1(r4, r11): reads a vector and copies the 8x2 block from earlier picture 1 (.Lvector_copy8_read).
; Not compiled: reached only through .Lmode_8x2_cases, a table of offsets .Lmode_8x2 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock8x2_ref1:
	str lr, [sp, #-4]!
	mov r5, #4
	mov r6, #2
	bl .Lvector_copy8_read
	ldr pc, [sp], #4

; .Lblock8x2_ref2(r4, r11): reads a vector and copies the 8x2 block from earlier picture 2 (.Lvector_copy8_read).
; Not compiled: reached only through .Lmode_8x2_cases, a table of offsets .Lmode_8x2 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock8x2_ref2:
	str lr, [sp, #-4]!
	mov r5, #8
	mov r6, #2
	bl .Lvector_copy8_read
	ldr pc, [sp], #4

; .Lblock8x2_ref3(r4, r11): reads a vector and copies the 8x2 block from earlier picture 3 (.Lvector_copy8_read).
; Not compiled: reached only through .Lmode_8x2_cases, a table of offsets .Lmode_8x2 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock8x2_ref3:
	str lr, [sp, #-4]!
	mov r5, #12
	mov r6, #2
	bl .Lvector_copy8_read
	ldr pc, [sp], #4

; .Lblock8x2_ref4(r4, r11): reads a vector and copies the 8x2 block from earlier picture 4 (.Lvector_copy8_read).
; Not compiled: reached only through .Lmode_8x2_cases, a table of offsets .Lmode_8x2 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock8x2_ref4:
	str lr, [sp, #-4]!
	mov r5, #16
	mov r6, #2
	bl .Lvector_copy8_read
	ldr pc, [sp], #4

; .Lblock8x2_ref5(r4, r11): reads a vector and copies the 8x2 block from earlier picture 5 (.Lvector_copy8_read).
; Not compiled: reached only through .Lmode_8x2_cases, a table of offsets .Lmode_8x2 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock8x2_ref5:
	str lr, [sp, #-4]!
	mov r5, #20
	mov r6, #2
	bl .Lvector_copy8_read
	ldr pc, [sp], #4

; .Lblock8x2_split_columns(r4, r11): decodes the block as two 4x2 halves, the left one first.
; Not compiled: reached only through .Lmode_8x2_cases, a table of offsets .Lmode_8x2 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock8x2_split_columns:
	str lr, [sp, #-4]!
	bl .Lmode_4x2
	add r11, r11, #4
	bl .Lmode_4x2
	sub r11, r11, #4
	ldr pc, [sp], #4

; .Lmode_8x2(r4 where to store the block's vector, r11): reads the mode of an 8x2 block (its code looked up by the
; next bits of the stream in .Lmode_8x2_codes, its length in .Lmode_8x2_lengths) and jumps to the routine of the
; mode, which returns to the caller.
; Not compiled: takes its arguments in r4 and r11, calls .Lrefill through bllt and jumps through a table of offsets
; it addresses with `sub r6, pc`.
.Lmode_8x2:
	mov r6, r3, lsr #28
	sub r5, pc, #(. + 8) - .Lmode_8x2_codes
	ldrb r5, [r5, r6]
	sub r6, pc, #(. + 8) - .Lmode_8x2_lengths
	ldrb r6, [r6, r5]
	mov r3, r3, lsl r6
	subs r2, r2, r6
	mov r8, lr
	bllt .Lrefill
	sub r6, pc, #(. + 8) - .Lmode_8x2_cases
	ldr r5, [r6, r5, lsl #2]
	mov lr, r8
	add pc, r5, r6

; Mode of a 4x8 block by the next 4 bits of the stream, the routine of each mode (6 and 7 unused) and each
; mode's code length (the last fourteen bytes unused).
.Lmode_4x8_codes:
	.byte 0, 0, 0, 0, 3, 3, 9, 5, 8, 4, 2, 2, 1, 1, 1, 1
.Lmode_4x8_cases:
	.word .Lblock4x8_predicted - .Lmode_4x8_cases
	.word .Lblock4x8_ref1 - .Lmode_4x8_cases
	.word .Lblock4x8_ref2 - .Lmode_4x8_cases
	.word .Lblock4x8_ref3 - .Lmode_4x8_cases
	.word .Lblock4x8_ref4 - .Lmode_4x8_cases
	.word .Lblock4x8_ref5 - .Lmode_4x8_cases
	.word 0
	.word 0
	.word .Lblock4x8_split_rows - .Lmode_4x8_cases
	.word .Lblock4x8_split_columns - .Lmode_4x8_cases
.Lmode_4x8_lengths:
	.byte 2, 2, 3, 3, 4, 4, 0, 0, 4, 4, 0, 0
	.byte 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0

; .Lblock4x8_predicted(r4, r11): copies the 4x8 block along the predicted vector from earlier picture 1.
; Not compiled: reached only through .Lmode_4x8_cases, a table of offsets .Lmode_4x8 addresses with `sub r6, pc`; it
; pushes the frame of .Lvector_copy4 and branches into it.
.Lblock4x8_predicted:
	mov r5, #4
	mov r6, #8
	stmfd sp!, {r4, r5, r6, r11, r12, lr}
	add r9, r0, #956
	ldmia r9, {r5, r6}
	b .Lvector_copy4

; .Lblock4x8_ref1(r4, r11): reads a vector and copies the 4x8 block from earlier picture 1 (.Lvector_copy4_read).
; Not compiled: reached only through .Lmode_4x8_cases, a table of offsets .Lmode_4x8 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock4x8_ref1:
	str lr, [sp, #-4]!
	mov r5, #4
	mov r6, #8
	bl .Lvector_copy4_read
	ldr pc, [sp], #4

; .Lblock4x8_ref2(r4, r11): reads a vector and copies the 4x8 block from earlier picture 2 (.Lvector_copy4_read).
; Not compiled: reached only through .Lmode_4x8_cases, a table of offsets .Lmode_4x8 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock4x8_ref2:
	str lr, [sp, #-4]!
	mov r5, #8
	mov r6, #8
	bl .Lvector_copy4_read
	ldr pc, [sp], #4

; .Lblock4x8_ref3(r4, r11): reads a vector and copies the 4x8 block from earlier picture 3 (.Lvector_copy4_read).
; Not compiled: reached only through .Lmode_4x8_cases, a table of offsets .Lmode_4x8 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock4x8_ref3:
	str lr, [sp, #-4]!
	mov r5, #12
	mov r6, #8
	bl .Lvector_copy4_read
	ldr pc, [sp], #4

; .Lblock4x8_ref4(r4, r11): reads a vector and copies the 4x8 block from earlier picture 4 (.Lvector_copy4_read).
; Not compiled: reached only through .Lmode_4x8_cases, a table of offsets .Lmode_4x8 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock4x8_ref4:
	str lr, [sp, #-4]!
	mov r5, #16
	mov r6, #8
	bl .Lvector_copy4_read
	ldr pc, [sp], #4

; .Lblock4x8_ref5(r4, r11): reads a vector and copies the 4x8 block from earlier picture 5 (.Lvector_copy4_read).
; Not compiled: reached only through .Lmode_4x8_cases, a table of offsets .Lmode_4x8 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock4x8_ref5:
	str lr, [sp, #-4]!
	mov r5, #20
	mov r6, #8
	bl .Lvector_copy4_read
	ldr pc, [sp], #4

; .Lblock4x8_split_rows(r4, r11): decodes the block as two 4x4 halves, the top one first.
; Not compiled: reached only through .Lmode_4x8_cases, a table of offsets .Lmode_4x8 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock4x8_split_rows:
	str lr, [sp, #-4]!
	bl .Lmode_4x4
	add r11, r11, #1024
	bl .Lmode_4x4
	sub r11, r11, #1024
	ldr pc, [sp], #4

; .Lblock4x8_split_columns(r4, r11): decodes the block as two 2x8 halves, the left one first.
; Not compiled: reached only through .Lmode_4x8_cases, a table of offsets .Lmode_4x8 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock4x8_split_columns:
	str lr, [sp, #-4]!
	bl .Lmode_2x8
	add r11, r11, #2
	bl .Lmode_2x8
	sub r11, r11, #2
	ldr pc, [sp], #4

; .Lmode_4x8(r4 where to store the block's vector, r11): reads the mode of a 4x8 block (its code looked up by the
; next bits of the stream in .Lmode_4x8_codes, its length in .Lmode_4x8_lengths) and jumps to the routine of the
; mode, which returns to the caller.
; Not compiled: takes its arguments in r4 and r11, calls .Lrefill through bllt and jumps through a table of offsets
; it addresses with `sub r6, pc`.
.Lmode_4x8:
	mov r6, r3, lsr #28
	sub r5, pc, #(. + 8) - .Lmode_4x8_codes
	ldrb r5, [r5, r6]
	sub r6, pc, #(. + 8) - .Lmode_4x8_lengths
	ldrb r6, [r6, r5]
	mov r3, r3, lsl r6
	subs r2, r2, r6
	mov r8, lr
	bllt .Lrefill
	sub r6, pc, #(. + 8) - .Lmode_4x8_cases
	ldr r5, [r6, r5, lsl #2]
	mov lr, r8
	add pc, r5, r6

; Mode of a 4x4 block by the next 5 bits of the stream, the routine of each mode (6 and 7 unused) and each
; mode's code length (the last fourteen bytes unused).
.Lmode_4x4_codes:
	.byte 0, 0, 0, 0, 0, 0, 0, 0, 4, 4, 4, 4, 3, 3, 3, 3
	.byte 8, 9, 5, 5, 2, 2, 2, 2, 1, 1, 1, 1, 1, 1, 1, 1
.Lmode_4x4_cases:
	.word .Lblock4x4_predicted - .Lmode_4x4_cases
	.word .Lblock4x4_ref1 - .Lmode_4x4_cases
	.word .Lblock4x4_ref2 - .Lmode_4x4_cases
	.word .Lblock4x4_ref3 - .Lmode_4x4_cases
	.word .Lblock4x4_ref4 - .Lmode_4x4_cases
	.word .Lblock4x4_ref5 - .Lmode_4x4_cases
	.word 0
	.word 0
	.word .Lblock4x4_split_rows - .Lmode_4x4_cases
	.word .Lblock4x4_split_columns - .Lmode_4x4_cases
.Lmode_4x4_lengths:
	.byte 2, 2, 3, 3, 3, 4, 0, 0, 5, 5, 0, 0
	.byte 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0

; .Lblock4x4_predicted(r4, r11): copies the 4x4 block along the predicted vector from earlier picture 1.
; Not compiled: reached only through .Lmode_4x4_cases, a table of offsets .Lmode_4x4 addresses with `sub r6, pc`; it
; pushes the frame of .Lvector_copy4 and branches into it.
.Lblock4x4_predicted:
	mov r5, #4
	mov r6, #4
	stmfd sp!, {r4, r5, r6, r11, r12, lr}
	add r9, r0, #956
	ldmia r9, {r5, r6}
	b .Lvector_copy4

; .Lblock4x4_ref1(r4, r11): reads a vector and copies the 4x4 block from earlier picture 1 (.Lvector_copy4_read).
; Not compiled: reached only through .Lmode_4x4_cases, a table of offsets .Lmode_4x4 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock4x4_ref1:
	str lr, [sp, #-4]!
	mov r5, #4
	mov r6, #4
	bl .Lvector_copy4_read
	ldr pc, [sp], #4

; .Lblock4x4_ref2(r4, r11): reads a vector and copies the 4x4 block from earlier picture 2 (.Lvector_copy4_read).
; Not compiled: reached only through .Lmode_4x4_cases, a table of offsets .Lmode_4x4 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock4x4_ref2:
	str lr, [sp, #-4]!
	mov r5, #8
	mov r6, #4
	bl .Lvector_copy4_read
	ldr pc, [sp], #4

; .Lblock4x4_ref3(r4, r11): reads a vector and copies the 4x4 block from earlier picture 3 (.Lvector_copy4_read).
; Not compiled: reached only through .Lmode_4x4_cases, a table of offsets .Lmode_4x4 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock4x4_ref3:
	str lr, [sp, #-4]!
	mov r5, #12
	mov r6, #4
	bl .Lvector_copy4_read
	ldr pc, [sp], #4

; .Lblock4x4_ref4(r4, r11): reads a vector and copies the 4x4 block from earlier picture 4 (.Lvector_copy4_read).
; Not compiled: reached only through .Lmode_4x4_cases, a table of offsets .Lmode_4x4 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock4x4_ref4:
	str lr, [sp, #-4]!
	mov r5, #16
	mov r6, #4
	bl .Lvector_copy4_read
	ldr pc, [sp], #4

; .Lblock4x4_ref5(r4, r11): reads a vector and copies the 4x4 block from earlier picture 5 (.Lvector_copy4_read).
; Not compiled: reached only through .Lmode_4x4_cases, a table of offsets .Lmode_4x4 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock4x4_ref5:
	str lr, [sp, #-4]!
	mov r5, #20
	mov r6, #4
	bl .Lvector_copy4_read
	ldr pc, [sp], #4

; .Lblock4x4_split_rows(r4, r11): decodes the block as two 4x2 halves, the top one first.
; Not compiled: reached only through .Lmode_4x4_cases, a table of offsets .Lmode_4x4 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock4x4_split_rows:
	str lr, [sp, #-4]!
	bl .Lmode_4x2
	add r11, r11, #512
	bl .Lmode_4x2
	sub r11, r11, #512
	ldr pc, [sp], #4

; .Lblock4x4_split_columns(r4, r11): decodes the block as two 2x4 halves, the left one first.
; Not compiled: reached only through .Lmode_4x4_cases, a table of offsets .Lmode_4x4 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock4x4_split_columns:
	str lr, [sp, #-4]!
	bl .Lmode_2x4
	add r11, r11, #2
	bl .Lmode_2x4
	sub r11, r11, #2
	ldr pc, [sp], #4

; .Lmode_4x4(r4 where to store the block's vector, r11): reads the mode of a 4x4 block (its code looked up by the
; next bits of the stream in .Lmode_4x4_codes, its length in .Lmode_4x4_lengths) and jumps to the routine of the
; mode, which returns to the caller.
; Not compiled: takes its arguments in r4 and r11, calls .Lrefill through bllt and jumps through a table of offsets
; it addresses with `sub r6, pc`.
.Lmode_4x4:
	mov r6, r3, lsr #27
	sub r5, pc, #(. + 8) - .Lmode_4x4_codes
	ldrb r5, [r5, r6]
	sub r6, pc, #(. + 8) - .Lmode_4x4_lengths
	ldrb r6, [r6, r5]
	mov r3, r3, lsl r6
	subs r2, r2, r6
	mov r8, lr
	bllt .Lrefill
	sub r6, pc, #(. + 8) - .Lmode_4x4_cases
	ldr r5, [r6, r5, lsl #2]
	mov lr, r8
	add pc, r5, r6

; Mode of a 4x2 block by the next 4 bits of the stream, the routine of each mode (6 to 8 unused) and each
; mode's code length (the last fourteen bytes unused).
.Lmode_4x2_codes:
	.byte 0, 0, 0, 0, 4, 4, 9, 5, 3, 3, 2, 2, 1, 1, 1, 1
.Lmode_4x2_cases:
	.word .Lblock4x2_predicted - .Lmode_4x2_cases
	.word .Lblock4x2_ref1 - .Lmode_4x2_cases
	.word .Lblock4x2_ref2 - .Lmode_4x2_cases
	.word .Lblock4x2_ref3 - .Lmode_4x2_cases
	.word .Lblock4x2_ref4 - .Lmode_4x2_cases
	.word .Lblock4x2_ref5 - .Lmode_4x2_cases
	.word 0
	.word 0
	.word 0
	.word .Lblock4x2_split_columns - .Lmode_4x2_cases
.Lmode_4x2_lengths:
	.byte 2, 2, 3, 3, 3, 4, 0, 0, 0, 4, 0, 0
	.byte 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0

; .Lblock4x2_predicted(r4, r11): copies the 4x2 block along the predicted vector from earlier picture 1.
; Not compiled: reached only through .Lmode_4x2_cases, a table of offsets .Lmode_4x2 addresses with `sub r6, pc`; it
; pushes the frame of .Lvector_copy4 and branches into it.
.Lblock4x2_predicted:
	mov r5, #4
	mov r6, #2
	stmfd sp!, {r4, r5, r6, r11, r12, lr}
	add r9, r0, #956
	ldmia r9, {r5, r6}
	b .Lvector_copy4

; .Lblock4x2_ref1(r4, r11): reads a vector and copies the 4x2 block from earlier picture 1 (.Lvector_copy4_read).
; Not compiled: reached only through .Lmode_4x2_cases, a table of offsets .Lmode_4x2 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock4x2_ref1:
	str lr, [sp, #-4]!
	mov r5, #4
	mov r6, #2
	bl .Lvector_copy4_read
	ldr pc, [sp], #4

; .Lblock4x2_ref2(r4, r11): reads a vector and copies the 4x2 block from earlier picture 2 (.Lvector_copy4_read).
; Not compiled: reached only through .Lmode_4x2_cases, a table of offsets .Lmode_4x2 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock4x2_ref2:
	str lr, [sp, #-4]!
	mov r5, #8
	mov r6, #2
	bl .Lvector_copy4_read
	ldr pc, [sp], #4

; .Lblock4x2_ref3(r4, r11): reads a vector and copies the 4x2 block from earlier picture 3 (.Lvector_copy4_read).
; Not compiled: reached only through .Lmode_4x2_cases, a table of offsets .Lmode_4x2 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock4x2_ref3:
	str lr, [sp, #-4]!
	mov r5, #12
	mov r6, #2
	bl .Lvector_copy4_read
	ldr pc, [sp], #4

; .Lblock4x2_ref4(r4, r11): reads a vector and copies the 4x2 block from earlier picture 4 (.Lvector_copy4_read).
; Not compiled: reached only through .Lmode_4x2_cases, a table of offsets .Lmode_4x2 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock4x2_ref4:
	str lr, [sp, #-4]!
	mov r5, #16
	mov r6, #2
	bl .Lvector_copy4_read
	ldr pc, [sp], #4

; .Lblock4x2_ref5(r4, r11): reads a vector and copies the 4x2 block from earlier picture 5 (.Lvector_copy4_read).
; Not compiled: reached only through .Lmode_4x2_cases, a table of offsets .Lmode_4x2 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock4x2_ref5:
	str lr, [sp, #-4]!
	mov r5, #20
	mov r6, #2
	bl .Lvector_copy4_read
	ldr pc, [sp], #4

; .Lblock4x2_split_columns(r4, r11): decodes the block as two 2x2 halves, the left one first.
; Not compiled: reached only through .Lmode_4x2_cases, a table of offsets .Lmode_4x2 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock4x2_split_columns:
	str lr, [sp, #-4]!
	bl .Lmode_2x2
	add r11, r11, #2
	bl .Lmode_2x2
	sub r11, r11, #2
	ldr pc, [sp], #4

; .Lmode_4x2(r4 where to store the block's vector, r11): reads the mode of a 4x2 block (its code looked up by the
; next bits of the stream in .Lmode_4x2_codes, its length in .Lmode_4x2_lengths) and jumps to the routine of the
; mode, which returns to the caller.
; Not compiled: takes its arguments in r4 and r11, calls .Lrefill through bllt and jumps through a table of offsets
; it addresses with `sub r6, pc`.
.Lmode_4x2:
	mov r6, r3, lsr #28
	sub r5, pc, #(. + 8) - .Lmode_4x2_codes
	ldrb r5, [r5, r6]
	sub r6, pc, #(. + 8) - .Lmode_4x2_lengths
	ldrb r6, [r6, r5]
	mov r3, r3, lsl r6
	subs r2, r2, r6
	mov r8, lr
	bllt .Lrefill
	sub r6, pc, #(. + 8) - .Lmode_4x2_cases
	ldr r5, [r6, r5, lsl #2]
	mov lr, r8
	add pc, r5, r6

; Mode of a 2x8 block by the next 5 bits of the stream, the routine of each mode (6, 7 and 9 unused) and each
; mode's code length (the last six bytes unused).
.Lmode_2x8_codes:
	.byte 0, 0, 0, 0, 0, 0, 0, 0, 2, 2, 2, 2, 2, 2, 2, 2
	.byte 3, 3, 3, 3, 4, 4, 8, 5, 1, 1, 1, 1, 1, 1, 1, 1
.Lmode_2x8_cases:
	.word .Lblock2x8_predicted - .Lmode_2x8_cases
	.word .Lblock2x8_ref1 - .Lmode_2x8_cases
	.word .Lblock2x8_ref2 - .Lmode_2x8_cases
	.word .Lblock2x8_ref3 - .Lmode_2x8_cases
	.word .Lblock2x8_ref4 - .Lmode_2x8_cases
	.word .Lblock2x8_ref5 - .Lmode_2x8_cases
	.word 0
	.word 0
	.word .Lblock2x8_split_rows - .Lmode_2x8_cases
	.word 0
.Lmode_2x8_lengths:
	.byte 2, 2, 2, 3, 4, 5, 0, 0, 5, 0, 0, 0
	.byte 0, 0, 0, 0

; .Lblock2x8_predicted(r4, r11): copies the 2x8 block along the predicted vector from earlier picture 1.
; Not compiled: reached only through .Lmode_2x8_cases, a table of offsets .Lmode_2x8 addresses with `sub r6, pc`; it
; pushes the frame of .Lvector_copy2 and branches into it.
.Lblock2x8_predicted:
	mov r5, #4
	mov r6, #8
	stmfd sp!, {r4, r5, r6, r11, r12, lr}
	add r9, r0, #956
	ldmia r9, {r5, r6}
	b .Lvector_copy2

; .Lblock2x8_ref1(r4, r11): reads a vector and copies the 2x8 block from earlier picture 1 (.Lvector_copy2_read).
; Not compiled: reached only through .Lmode_2x8_cases, a table of offsets .Lmode_2x8 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock2x8_ref1:
	str lr, [sp, #-4]!
	mov r5, #4
	mov r6, #8
	bl .Lvector_copy2_read
	ldr pc, [sp], #4

; .Lblock2x8_ref2(r4, r11): reads a vector and copies the 2x8 block from earlier picture 2 (.Lvector_copy2_read).
; Not compiled: reached only through .Lmode_2x8_cases, a table of offsets .Lmode_2x8 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock2x8_ref2:
	str lr, [sp, #-4]!
	mov r5, #8
	mov r6, #8
	bl .Lvector_copy2_read
	ldr pc, [sp], #4

; .Lblock2x8_ref3(r4, r11): reads a vector and copies the 2x8 block from earlier picture 3 (.Lvector_copy2_read).
; Not compiled: reached only through .Lmode_2x8_cases, a table of offsets .Lmode_2x8 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock2x8_ref3:
	str lr, [sp, #-4]!
	mov r5, #12
	mov r6, #8
	bl .Lvector_copy2_read
	ldr pc, [sp], #4

; .Lblock2x8_ref4(r4, r11): reads a vector and copies the 2x8 block from earlier picture 4 (.Lvector_copy2_read).
; Not compiled: reached only through .Lmode_2x8_cases, a table of offsets .Lmode_2x8 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock2x8_ref4:
	str lr, [sp, #-4]!
	mov r5, #16
	mov r6, #8
	bl .Lvector_copy2_read
	ldr pc, [sp], #4

; .Lblock2x8_ref5(r4, r11): reads a vector and copies the 2x8 block from earlier picture 5 (.Lvector_copy2_read).
; Not compiled: reached only through .Lmode_2x8_cases, a table of offsets .Lmode_2x8 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock2x8_ref5:
	str lr, [sp, #-4]!
	mov r5, #20
	mov r6, #8
	bl .Lvector_copy2_read
	ldr pc, [sp], #4

; .Lblock2x8_split_rows(r4, r11): decodes the block as two 2x4 halves, the top one first.
; Not compiled: reached only through .Lmode_2x8_cases, a table of offsets .Lmode_2x8 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock2x8_split_rows:
	str lr, [sp, #-4]!
	bl .Lmode_2x4
	add r11, r11, #1024
	bl .Lmode_2x4
	sub r11, r11, #1024
	ldr pc, [sp], #4

; .Lmode_2x8(r4 where to store the block's vector, r11): reads the mode of a 2x8 block (its code looked up by the
; next bits of the stream in .Lmode_2x8_codes, its length in .Lmode_2x8_lengths) and jumps to the routine of the
; mode, which returns to the caller.
; Not compiled: takes its arguments in r4 and r11, calls .Lrefill through bllt and jumps through a table of offsets
; it addresses with `sub r6, pc`.
.Lmode_2x8:
	mov r6, r3, lsr #27
	sub r5, pc, #(. + 8) - .Lmode_2x8_codes
	ldrb r5, [r5, r6]
	sub r6, pc, #(. + 8) - .Lmode_2x8_lengths
	ldrb r6, [r6, r5]
	mov r3, r3, lsl r6
	subs r2, r2, r6
	mov r8, lr
	bllt .Lrefill
	sub r6, pc, #(. + 8) - .Lmode_2x8_cases
	ldr r5, [r6, r5, lsl #2]
	mov lr, r8
	add pc, r5, r6

; Mode of a 2x4 block by the next 4 bits of the stream, the routine of each mode (6, 7 and 9 unused) and each
; mode's code length (the last six bytes unused).
.Lmode_2x4_codes:
	.byte 0, 0, 0, 0, 4, 4, 8, 5, 3, 3, 2, 2, 1, 1, 1, 1
.Lmode_2x4_cases:
	.word .Lblock2x4_predicted - .Lmode_2x4_cases
	.word .Lblock2x4_ref1 - .Lmode_2x4_cases
	.word .Lblock2x4_ref2 - .Lmode_2x4_cases
	.word .Lblock2x4_ref3 - .Lmode_2x4_cases
	.word .Lblock2x4_ref4 - .Lmode_2x4_cases
	.word .Lblock2x4_ref5 - .Lmode_2x4_cases
	.word 0
	.word 0
	.word .Lblock2x4_split_rows - .Lmode_2x4_cases
	.word 0
.Lmode_2x4_lengths:
	.byte 2, 2, 3, 3, 3, 4, 0, 0, 4, 0, 0, 0
	.byte 0, 0, 0, 0

; .Lblock2x4_predicted(r4, r11): copies the 2x4 block along the predicted vector from earlier picture 1.
; Not compiled: reached only through .Lmode_2x4_cases, a table of offsets .Lmode_2x4 addresses with `sub r6, pc`; it
; pushes the frame of .Lvector_copy2 and branches into it.
.Lblock2x4_predicted:
	mov r5, #4
	mov r6, #4
	stmfd sp!, {r4, r5, r6, r11, r12, lr}
	add r9, r0, #956
	ldmia r9, {r5, r6}
	b .Lvector_copy2

; .Lblock2x4_ref1(r4, r11): reads a vector and copies the 2x4 block from earlier picture 1 (.Lvector_copy2_read).
; Not compiled: reached only through .Lmode_2x4_cases, a table of offsets .Lmode_2x4 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock2x4_ref1:
	str lr, [sp, #-4]!
	mov r5, #4
	mov r6, #4
	bl .Lvector_copy2_read
	ldr pc, [sp], #4

; .Lblock2x4_ref2(r4, r11): reads a vector and copies the 2x4 block from earlier picture 2 (.Lvector_copy2_read).
; Not compiled: reached only through .Lmode_2x4_cases, a table of offsets .Lmode_2x4 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock2x4_ref2:
	str lr, [sp, #-4]!
	mov r5, #8
	mov r6, #4
	bl .Lvector_copy2_read
	ldr pc, [sp], #4

; .Lblock2x4_ref3(r4, r11): reads a vector and copies the 2x4 block from earlier picture 3 (.Lvector_copy2_read).
; Not compiled: reached only through .Lmode_2x4_cases, a table of offsets .Lmode_2x4 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock2x4_ref3:
	str lr, [sp, #-4]!
	mov r5, #12
	mov r6, #4
	bl .Lvector_copy2_read
	ldr pc, [sp], #4

; .Lblock2x4_ref4(r4, r11): reads a vector and copies the 2x4 block from earlier picture 4 (.Lvector_copy2_read).
; Not compiled: reached only through .Lmode_2x4_cases, a table of offsets .Lmode_2x4 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock2x4_ref4:
	str lr, [sp, #-4]!
	mov r5, #16
	mov r6, #4
	bl .Lvector_copy2_read
	ldr pc, [sp], #4

; .Lblock2x4_ref5(r4, r11): reads a vector and copies the 2x4 block from earlier picture 5 (.Lvector_copy2_read).
; Not compiled: reached only through .Lmode_2x4_cases, a table of offsets .Lmode_2x4 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock2x4_ref5:
	str lr, [sp, #-4]!
	mov r5, #20
	mov r6, #4
	bl .Lvector_copy2_read
	ldr pc, [sp], #4

; .Lblock2x4_split_rows(r4, r11): decodes the block as two 2x2 halves, the top one first.
; Not compiled: reached only through .Lmode_2x4_cases, a table of offsets .Lmode_2x4 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock2x4_split_rows:
	str lr, [sp, #-4]!
	bl .Lmode_2x2
	add r11, r11, #512
	bl .Lmode_2x2
	sub r11, r11, #512
	ldr pc, [sp], #4

; .Lmode_2x4(r4 where to store the block's vector, r11): reads the mode of a 2x4 block (its code looked up by the
; next bits of the stream in .Lmode_2x4_codes, its length in .Lmode_2x4_lengths) and jumps to the routine of the
; mode, which returns to the caller.
; Not compiled: takes its arguments in r4 and r11, calls .Lrefill through bllt and jumps through a table of offsets
; it addresses with `sub r6, pc`.
.Lmode_2x4:
	mov r6, r3, lsr #28
	sub r5, pc, #(. + 8) - .Lmode_2x4_codes
	ldrb r5, [r5, r6]
	sub r6, pc, #(. + 8) - .Lmode_2x4_lengths
	ldrb r6, [r6, r5]
	mov r3, r3, lsl r6
	subs r2, r2, r6
	mov r8, lr
	bllt .Lrefill
	sub r6, pc, #(. + 8) - .Lmode_2x4_cases
	ldr r5, [r6, r5, lsl #2]
	mov lr, r8
	add pc, r5, r6

; Mode of a 2x2 block by the next 3 bits of the stream, the routine of each mode (6 to 9 unused) and each
; mode's code length (the last fourteen bytes unused).
.Lmode_2x2_codes:
	.byte 5, 4, 1, 1, 0, 0, 3, 2
.Lmode_2x2_cases:
	.word .Lblock2x2_predicted - .Lmode_2x2_cases
	.word .Lblock2x2_ref1 - .Lmode_2x2_cases
	.word .Lblock2x2_ref2 - .Lmode_2x2_cases
	.word .Lblock2x2_ref3 - .Lmode_2x2_cases
	.word .Lblock2x2_ref4 - .Lmode_2x2_cases
	.word .Lblock2x2_ref5 - .Lmode_2x2_cases
	.word 0
	.word 0
	.word 0
	.word 0
.Lmode_2x2_lengths:
	.byte 2, 2, 3, 3, 3, 3, 0, 0, 0, 0, 0, 0
	.byte 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0

; .Lblock2x2_predicted(r4, r11): copies the 2x2 block along the predicted vector from earlier picture 1.
; Not compiled: reached only through .Lmode_2x2_cases, a table of offsets .Lmode_2x2 addresses with `sub r6, pc`; it
; pushes the frame of .Lvector_copy2 and branches into it.
.Lblock2x2_predicted:
	mov r5, #4
	mov r6, #2
	stmfd sp!, {r4, r5, r6, r11, r12, lr}
	add r9, r0, #956
	ldmia r9, {r5, r6}
	b .Lvector_copy2

; .Lblock2x2_ref1(r4, r11): reads a vector and copies the 2x2 block from earlier picture 1 (.Lvector_copy2_read).
; Not compiled: reached only through .Lmode_2x2_cases, a table of offsets .Lmode_2x2 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock2x2_ref1:
	str lr, [sp, #-4]!
	mov r5, #4
	mov r6, #2
	bl .Lvector_copy2_read
	ldr pc, [sp], #4

; .Lblock2x2_ref2(r4, r11): reads a vector and copies the 2x2 block from earlier picture 2 (.Lvector_copy2_read).
; Not compiled: reached only through .Lmode_2x2_cases, a table of offsets .Lmode_2x2 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock2x2_ref2:
	str lr, [sp, #-4]!
	mov r5, #8
	mov r6, #2
	bl .Lvector_copy2_read
	ldr pc, [sp], #4

; .Lblock2x2_ref3(r4, r11): reads a vector and copies the 2x2 block from earlier picture 3 (.Lvector_copy2_read).
; Not compiled: reached only through .Lmode_2x2_cases, a table of offsets .Lmode_2x2 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock2x2_ref3:
	str lr, [sp, #-4]!
	mov r5, #12
	mov r6, #2
	bl .Lvector_copy2_read
	ldr pc, [sp], #4

; .Lblock2x2_ref4(r4, r11): reads a vector and copies the 2x2 block from earlier picture 4 (.Lvector_copy2_read).
; Not compiled: reached only through .Lmode_2x2_cases, a table of offsets .Lmode_2x2 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock2x2_ref4:
	str lr, [sp, #-4]!
	mov r5, #16
	mov r6, #2
	bl .Lvector_copy2_read
	ldr pc, [sp], #4

; .Lblock2x2_ref5(r4, r11): reads a vector and copies the 2x2 block from earlier picture 5 (.Lvector_copy2_read).
; Not compiled: reached only through .Lmode_2x2_cases, a table of offsets .Lmode_2x2 addresses with `sub r6, pc`;
; takes its arguments in r4 and r11.
.Lblock2x2_ref5:
	str lr, [sp, #-4]!
	mov r5, #20
	mov r6, #2
	bl .Lvector_copy2_read
	ldr pc, [sp], #4

; .Lmode_2x2(r4 where to store the block's vector, r11): reads the mode of a 2x2 block (its code looked up by the
; next bits of the stream in .Lmode_2x2_codes, its length in .Lmode_2x2_lengths) and jumps to the routine of the
; mode, which returns to the caller.
; Not compiled: takes its arguments in r4 and r11, calls .Lrefill through bllt and jumps through a table of offsets
; it addresses with `sub r6, pc`.
.Lmode_2x2:
	mov r6, r3, lsr #29
	sub r5, pc, #(. + 8) - .Lmode_2x2_codes
	ldrb r5, [r5, r6]
	sub r6, pc, #(. + 8) - .Lmode_2x2_lengths
	ldrb r6, [r6, r5]
	mov r3, r3, lsl r6
	subs r2, r2, r6
	mov r8, lr
	bllt .Lrefill
	sub r6, pc, #(. + 8) - .Lmode_2x2_cases
	ldr r5, [r6, r5, lsl #2]
	mov lr, r8
	add pc, r5, r6

; .Ldecode_picture(r0 = ctx): the work of MobiclipDecodePicture. A first bit 1 starts a picture of filled blocks only
; (.Ldecode_filled_picture). Otherwise a signed number changes the scale when it is not 0 (.Lset_scale), and each
; 16x16 block takes as
; predicted vector the middle value, x and y apart, of the vectors of the blocks to its left, above and above to the
; right, sets its own vector to 0 and reads its mode (.Lmode_16x16). Returns the number of stream bytes used.
; Not compiled: saves r12 with r4-r11 and keeps the stream in r1-r3 across its calls, calls through bllt and blne,
; and for filled pictures calls through `bx r4` with addresses made by `add r4, pc` and `add lr, pc`.
.Ldecode_picture:
	stmfd sp!, {r4, r5, r6, r7, r8, r9, r10, r11, r12, lr}
	ldr r1, [r0]
	mov r2, #0
	ldrh r3, [r1], #2
	mov r3, r3, lsl #16
	adds r3, r3, r3
	bcs .Ldecode_filled_picture
	subs r2, r2, #1
	bllt .Lrefill
	bl .Lread_signed
	cmp r6, #0
	ldrne r4, [r0, #948]
	addne r4, r4, r6
	blne .Lset_scale
	ldr r11, [r0, #60]
	str r11, [r0, #952]
	add r4, r0, #964
	mov r5, #0
	mov r6, #0
	ldr r12, [r0, #4]
	add r12, r12, #32
.Lclear_vectors_next:
	stmia r4!, {r5, r6}
	subs r12, r12, #16
	bne .Lclear_vectors_next
	mov r11, #0
	ldr r12, [r0, #8]
.Lblock_row_next:
	str r12, [sp, #-4]!
	add r4, r0, #964
	ldr r12, [r0, #4]
.Lblock_next:
	ldmia r4, {r5, r6, r7, r8, r9, r10}
	add r4, r4, #8
	cmp r5, r7			; middle of the three x values into r7
	movgt lr, r5
	movgt r5, r7
	movgt r7, lr
	cmp r7, r9
	movgt lr, r7
	movgt r7, r9
	movgt r9, lr
	cmp r5, r7
	movgt lr, r5
	movgt r5, r7
	movgt r7, lr
	cmp r6, r8			; middle of the three y values into r8
	movgt lr, r6
	movgt r6, r8
	movgt r8, lr
	cmp r8, r10
	movgt lr, r8
	movgt r8, r10
	movgt r10, lr
	cmp r6, r8
	movgt lr, r6
	movgt r6, r8
	movgt r8, lr
	add lr, r0, #956
	stmia lr, {r7, r8}
	mov r7, #0
	mov r8, #0
	stmia r4, {r7, r8}
	bl .Lmode_16x16
	add r11, r11, #16
	subs r12, r12, #16
	bne .Lblock_next
	ldr r12, [sp], #4
	ldr r10, [r0, #4]
	add r11, r11, #4096
	sub r11, r11, r10
	subs r12, r12, #16
	bne .Lblock_row_next
	ldr r2, [r0]
	sub r0, r1, r2
	sub r0, r0, #2
	ldmfd sp!, {r4, r5, r6, r7, r8, r9, r10, r11, r12, lr}
	bx lr

; A picture of filled blocks: a bit for state word 72, a bit choosing the code table (Ctx.mAltCodeTable for 1, Ctx.mCodeTable
; for 0), a 6-bit scale, then for each 16x16 block a bit choosing .Lblock16x16_filled_each (1) or
; .Lblock16x16_filled.
.Ldecode_filled_picture:
	adds r3, r3, r3
	movcs r11, #1
	movcc r11, #0
	str r11, [r0, #72]
	adds r3, r3, r3
	ldrcc r11, [r0, #60]
	ldrcs r11, [r0, #64]
	str r11, [r0, #952]
	subs r2, r2, #3
	bllt .Lrefill
	mov r4, r3, lsr #26
	mov r3, r3, lsl #6
	subs r2, r2, #6
	bllt .Lrefill
	ldr r5, [r0, #948]
	cmp r5, r4
	blne .Lset_scale
	mov r11, #0
	ldr r12, [r0, #8]
.Lfilled_row_next:
	str r12, [sp, #-4]!
	ldr r12, [r0, #4]
.Lfilled_block_next:
	adds r3, r3, r3
	addcs r4, pc, #.Lblock16x16_filled_each - (. + 8)
	addcc r4, pc, #.Lblock16x16_filled - (. + 8)
	subs r2, r2, #1
	bllt .Lrefill
	add lr, pc, #.Lfilled_block_done - (. + 8)
	bx r4
.Lfilled_block_done:
	add r11, r11, #16
	subs r12, r12, #16
	bne .Lfilled_block_next
	ldr r12, [sp], #4
	ldr r10, [r0, #4]
	add r11, r11, #4096
	sub r11, r11, r10
	subs r12, r12, #16
	bne .Lfilled_row_next
	ldr r2, [r0]
	sub r0, r1, r2
	sub r0, r0, #2
	ldmfd sp!, {r4, r5, r6, r7, r8, r9, r10, r11, r12, lr}
	bx lr

; Which parts of a filled 16x16 block carry coefficients (bits 0-3 the four 8x8 luma parts, bits 4
; and 5 the two chroma blocks), by the number read from the stream.
.Lfill_coded_parts:
	.byte 0x00, 0x1f, 0x3f, 0x0f, 0x08, 0x04, 0x02, 0x01, 0x0b, 0x0e, 0x1b, 0x0d, 0x03, 0x07, 0x0c, 0x17
	.byte 0x1d, 0x0a, 0x1e, 0x05, 0x10, 0x2f, 0x37, 0x3b, 0x13, 0x3d, 0x3e, 0x09, 0x1c, 0x06, 0x15, 0x1a
	.byte 0x33, 0x11, 0x12, 0x14, 0x18, 0x20, 0x3c, 0x35, 0x19, 0x16, 0x3a, 0x30, 0x31, 0x32, 0x27, 0x34
	.byte 0x2b, 0x2d, 0x39, 0x38, 0x23, 0x36, 0x2e, 0x21, 0x25, 0x22, 0x24, 0x2c, 0x2a, 0x28, 0x29, 0x26

; .Lblock16x16_filled(r11): a block predicted from its neighbours with one mode for its luma. Reads which parts
; carry coefficients (.Lfill_coded_parts) and a 3-bit mode; mode 2 is done for the whole luma block at once
; (.Lfill16_mode2), and then stands as mode 9 for the parts. Each 8x8 luma part is predicted by the mode
; (.Lfill_cases) and gets its coefficients when its bit is set (.Lfill8_coded); the chroma blocks follow
; (.Lfill_chroma). Also mode 6 of .Lmode_16x16.
; Not compiled: takes the block in r11, calls through bleq and jumps through a table it addresses with `add r5, pc`,
; with return addresses made by `add lr, pc`.
.Lblock16x16_filled:
	stmfd sp!, {r4, r12, lr}
	bl .Lread_unsigned
	sub r4, pc, #(. + 8) - .Lfill_coded_parts
	ldrb r4, [r4, r6]
	mov r12, r3, lsr #29
	mov r3, r3, lsl #3
	subs r2, r2, #3
	bllt .Lrefill
	ldr r10, [r0, #12]
	add r11, r11, r10
	cmp r12, #2
	moveq r12, #9
	bleq .Lfill16_mode2
	str r4, [sp, #-4]!
	tst r4, #1
	add lr, pc, #.Lfill_top_right - (. + 8)
	bne .Lfill8_coded
	add r5, pc, #.Lfill_cases - (. + 8)
	ldr r6, [r5, r12, lsl #2]
	add pc, r6, r5
.Lfill_top_right:
	add r11, r11, #8
	ldr r4, [sp]
	tst r4, #2
	add lr, pc, #.Lfill_bottom_left - (. + 8)
	bne .Lfill8_coded
	add r5, pc, #.Lfill_cases - (. + 8)
	ldr r6, [r5, r12, lsl #2]
	add pc, r6, r5
.Lfill_bottom_left:
	add r11, r11, #2048
	sub r11, r11, #8
	ldr r4, [sp]
	tst r4, #4
	add lr, pc, #.Lfill_bottom_right - (. + 8)
	bne .Lfill8_coded
	add r5, pc, #.Lfill_cases - (. + 8)
	ldr r6, [r5, r12, lsl #2]
	add pc, r6, r5
.Lfill_bottom_right:
	add r11, r11, #8
	ldr r4, [sp]
	tst r4, #8
	add lr, pc, #.Lfill_parts_done - (. + 8)
	bne .Lfill8_coded
	add r5, pc, #.Lfill_cases - (. + 8)
	ldr r6, [r5, r12, lsl #2]
	add pc, r6, r5
.Lfill_parts_done:
	sub r11, r11, #2048
	sub r11, r11, #8
	sub r11, r11, r10
	b .Lfill_chroma

; .Lblock16x16_filled_each(r11): as .Lblock16x16_filled, but each 8x8 luma part reads its own mode
; (.Lfill_part_mode, or .Lfill_part_mode_coded when it carries coefficients), predicted from the modes of the
; parts to its left and above (state word 76). Also mode 7 of .Lmode_16x16.
; Not compiled: takes the block in r11 and passes the part's place in the mode grid in r5, with return addresses made
; by `add lr, pc`.
.Lblock16x16_filled_each:
	stmfd sp!, {r4, r12, lr}
	bl .Lread_unsigned
	sub r4, pc, #(. + 8) - .Lfill_coded_parts
	ldrb r4, [r4, r6]
	ldr r10, [r0, #12]
	add r11, r11, r10
	str r4, [sp, #-4]!
	add r5, r0, #85
	tst r4, #1
	add lr, pc, #.Lfill_each_top_right - (. + 8)
	beq .Lfill_part_mode
	bne .Lfill_part_mode_coded
.Lfill_each_top_right:
	add r11, r11, #8
	add r5, r0, #87
	ldr r4, [sp]
	tst r4, #2
	add lr, pc, #.Lfill_each_bottom_left - (. + 8)
	beq .Lfill_part_mode
	bne .Lfill_part_mode_coded
.Lfill_each_bottom_left:
	add r11, r11, #2048
	sub r11, r11, #8
	add r5, r0, #101
	ldr r4, [sp]
	tst r4, #4
	add lr, pc, #.Lfill_each_bottom_right - (. + 8)
	beq .Lfill_part_mode
	bne .Lfill_part_mode_coded
.Lfill_each_bottom_right:
	add r11, r11, #8
	add r5, r0, #103
	ldr r4, [sp]
	tst r4, #8
	add lr, pc, #.Lfill_each_parts_done - (. + 8)
	beq .Lfill_part_mode
	bne .Lfill_part_mode_coded
.Lfill_each_parts_done:
	sub r11, r11, #2048
	sub r11, r11, #8
	sub r11, r11, r10
	b .Lfill_chroma

; Which parts of a 16x16 block with a vector carry coefficients, as .Lfill_coded_parts.
.Lvector_coded_parts:
	.byte 0x00, 0x0f, 0x04, 0x01, 0x08, 0x02, 0x0c, 0x03, 0x05, 0x0a, 0x0d, 0x07, 0x0e, 0x0b, 0x1f, 0x09
	.byte 0x06, 0x10, 0x3f, 0x1e, 0x17, 0x1d, 0x1b, 0x1c, 0x13, 0x18, 0x1a, 0x12, 0x11, 0x14, 0x15, 0x20
	.byte 0x2f, 0x16, 0x19, 0x37, 0x3d, 0x3e, 0x3b, 0x3c, 0x33, 0x35, 0x21, 0x24, 0x22, 0x28, 0x23, 0x2c
	.byte 0x30, 0x27, 0x2d, 0x25, 0x3a, 0x2b, 0x2e, 0x2a, 0x31, 0x34, 0x38, 0x32, 0x29, 0x26, 0x39, 0x36

; .Ladd_coefficients_16x16(r11): reads which parts of a 16x16 block with a vector carry coefficients
; (.Lvector_coded_parts)
; and adds them to its four 8x8 luma parts and its two chroma blocks (.Ladd_coefficients8). Keeps r4, r11 and r12.
; Not compiled: takes the block in r11, keeps the stream in r1-r3 and calls through blne.
.Ladd_coefficients_16x16:
	stmfd sp!, {r4, r12, lr}
	bl .Lread_unsigned
	sub r12, pc, #(. + 8) - .Lvector_coded_parts
	ldrb r12, [r12, r6]
	ldr r10, [r0, #12]
	add r11, r11, r10
	tst r12, #1
	blne .Ladd_coefficients8
	add r11, r11, #8
	tst r12, #2
	blne .Ladd_coefficients8
	add r11, r11, #2048
	sub r11, r11, #8
	tst r12, #4
	blne .Ladd_coefficients8
	add r11, r11, #8
	tst r12, #8
	blne .Ladd_coefficients8
	sub r11, r11, #2048
	sub r11, r11, #8
	sub r11, r11, r10
	ldr r10, [r0, #36]
	add r11, r10, r11, lsr #1
	tst r12, #16
	blne .Ladd_coefficients8
	add r10, r10, #128
	add r11, r11, #128
	tst r12, #32
	blne .Ladd_coefficients8
	sub r11, r11, r10
	mov r11, r11, lsl #1
	ldmfd sp!, {r4, r12, pc}

; .Lfill_part_mode(r5 the part's first cell in the mode grid, r10, r11): reads the mode of an 8x8 part without
; coefficients: the smaller of the modes to its left and above (3 when neither exists), kept by a 1 bit, or after a 0
; bit one of the other eight by the next 3 bits. Stores it in the part's four cells and jumps to its prediction
; routine, which returns to the caller.
; Not compiled: takes its arguments in r5, r10 and r11, calls .Lrefill through bllt and jumps with `mov pc, r6` to an
; address from a table it addresses with `add r6, pc`.
.Lfill_part_mode:
	ldrb r12, [r5, #-8]
	ldrb r6, [r5, #-1]
	cmp r12, r6
	movgt r12, r6
	cmp r12, #9
	moveq r12, #3
	mov r6, r3, lsr #28
	cmp r6, r12
	addge r6, r6, #1
	cmp r6, #9
	movlt r12, r6
	movlt r7, #4
	movge r7, #1
	strb r12, [r5]
	strb r12, [r5, #1]
	strb r12, [r5, #8]
	strb r12, [r5, #9]
	add r6, pc, #.Lfill_cases - (. + 8)
	ldr r12, [r6, r12, lsl #2]
	add r6, r6, r12
	mov r3, r3, lsl r7
	subs r2, r2, r7
	mov r8, r10
	mov r12, lr
	bllt .Lrefill
	mov r10, r8
	mov lr, r12
	mov pc, r6

; The end of .Lblock16x16_filled and .Lblock16x16_filled_each: the chroma blocks take a 3-bit mode of their own (mode
; 2 done for each whole chroma block by .Lfill8_mode2) and are predicted, with coefficients when bits 4 and 5 of the
; parts say so.
.Lfill_chroma:
	mov r12, r3, lsr #29
	mov r3, r3, lsl #3
	subs r2, r2, #3
	bllt .Lrefill
	ldr r10, [r0, #36]
	add r11, r10, r11, lsr #1
	cmp r12, #2
	bne .Lfill_chroma_mode
	mov r12, #9
	bl .Lfill8_mode2
	add r10, r10, #128
	add r11, r11, #128
	bl .Lfill8_mode2
	sub r10, r10, #128
	sub r11, r11, #128
.Lfill_chroma_mode:
	ldr r4, [sp]
	tst r4, #16
	add lr, pc, #.Lfill_second_chroma - (. + 8)
	bne .Lfill8_coded
	add r5, pc, #.Lfill_cases - (. + 8)
	ldr r6, [r5, r12, lsl #2]
	add pc, r6, r5
.Lfill_second_chroma:
	add r10, r10, #128
	add r11, r11, #128
	ldr r4, [sp], #4
	tst r4, #32
	add lr, pc, #.Lfill_chroma_done - (. + 8)
	bne .Lfill8_coded
	add r5, pc, #.Lfill_cases - (. + 8)
	ldr r6, [r5, r12, lsl #2]
	add pc, r6, r5
.Lfill_chroma_done:
	sub r11, r11, r10
	mov r11, r11, lsl #1
	ldmfd sp!, {r4, r12, pc}

; Prediction routines of an 8x8 block by mode (0-9), then of a 4x4 block by mode (0-8; slot 19 is unused). Mode 9
; does nothing: it stands for mode 2 after the caller has done it for the whole block.
.Lfill_cases:
	.word .Lfill8_mode0 - .Lfill_cases
	.word .Lfill8_mode1 - .Lfill_cases
	.word .Lfill8_mode2 - .Lfill_cases
	.word .Lfill8_mode3 - .Lfill_cases
	.word .Lfill8_mode4 - .Lfill_cases
	.word .Lfill8_mode5 - .Lfill_cases
	.word .Lfill8_mode6 - .Lfill_cases
	.word .Lfill8_mode7 - .Lfill_cases
	.word .Lfill8_mode8 - .Lfill_cases
	.word .Lfill_none - .Lfill_cases
	.word .Lfill4_mode0 - .Lfill_cases
	.word .Lfill4_mode1 - .Lfill_cases
	.word .Lfill4_mode2 - .Lfill_cases
	.word .Lfill4_mode3 - .Lfill_cases
	.word .Lfill4_mode4 - .Lfill_cases
	.word .Lfill4_mode5 - .Lfill_cases
	.word .Lfill4_mode6 - .Lfill_cases
	.word .Lfill4_mode7 - .Lfill_cases
	.word .Lfill4_mode8 - .Lfill_cases
	.word .Lfill_none - .Lfill_cases

; .Lfill_part_mode_coded(r5, r10, r11): an 8x8 part with coefficients. A first bit 0 gives each 4x4 quarter its
; own mode (.Lfill_part_modes4); otherwise the part's mode is read as in .Lfill_part_mode, and the part is
; predicted and gets its coefficients (.Lfill8_coded_known).
; Not compiled: takes its arguments in r5, r10 and r11, and calls .Lrefill through bllt.
.Lfill_part_mode_coded:
	tst r3, #0x80000000
	beq .Lfill_part_modes4
	add r3, r3, r3
	sub r2, r2, #1
	ldrb r12, [r5, #-8]
	ldrb r6, [r5, #-1]
	cmp r12, r6
	movgt r12, r6
	cmp r12, #9
	moveq r12, #3
	mov r6, r3, lsr #28
	cmp r6, r12
	addge r6, r6, #1
	cmp r6, #9
	movlt r12, r6
	movlt r7, #4
	movge r7, #1
	mov r3, r3, lsl r7
	subs r2, r2, r7
	mov r7, lr
	mov r8, r10
	bllt .Lrefill
	mov lr, r7
	mov r10, r8
	strb r12, [r5]
	strb r12, [r5, #1]
	strb r12, [r5, #8]
	strb r12, [r5, #9]
	b .Lfill8_coded_known

; .Lread_mode4(r5 the quarter's cell, r10): reads the mode of a 4x4 quarter as .Lfill_part_mode does, stores it in
; its cell and returns it plus 10 (its place in .Lfill_cases) in r12. Keeps r10.
; Not compiled: takes its argument in r5, returns in r12 through `mov pc, r6` and calls .Lrefill through bllt.
.Lread_mode4:
	ldrb r12, [r5, #-8]
	ldrb r6, [r5, #-1]
	cmp r12, r6
	movgt r12, r6
	cmp r12, #9
	moveq r12, #3
	mov r6, r3, lsr #28
	cmp r6, r12
	addge r6, r6, #1
	cmp r6, #9
	movlt r12, r6
	movlt r7, #4
	movge r7, #1
	strb r12, [r5]
	add r12, r12, #10
	mov r3, r3, lsl r7
	subs r2, r2, r7
	mov r8, r10
	mov r6, lr
	bllt .Lrefill
	mov r10, r8
	mov pc, r6

; .Lfill_part_modes4(r5, r10, r11): reads which quarters of the 8x8 part carry coefficients (.Lfill_coded_quarters),
; then for each quarter its mode (.Lread_mode4), its prediction and, when its bit is set, its coefficients
; (.Lfill4_coded).
; Not compiled: takes its arguments in r5, r10 and r11, and jumps through a table it addresses with `sub r6, pc`,
; with return addresses made by `add lr, pc`.
.Lfill_part_modes4:
	stmfd sp!, {r5, lr}
	mov r8, r10
	bl .Lread_unsigned
	add r4, pc, #.Lfill_coded_quarters - (. + 8)
	ldrb r4, [r4, r6]
	mov r10, r8
	str r4, [sp, #-4]!
	bl .Lread_mode4
	tst r4, #1
	add lr, pc, #.Lfill_modes4_top_right - (. + 8)
	bne .Lfill4_coded
	sub r6, pc, #(. + 8) - .Lfill_cases
	ldr r7, [r6, r12, lsl #2]
	add pc, r6, r7
.Lfill_modes4_top_right:
	add r11, r11, #4
	ldmia sp, {r4, r5}
	add r5, r5, #1
	bl .Lread_mode4
	tst r4, #2
	add lr, pc, #.Lfill_modes4_bottom_left - (. + 8)
	bne .Lfill4_coded
	sub r6, pc, #(. + 8) - .Lfill_cases
	ldr r7, [r6, r12, lsl #2]
	add pc, r6, r7
.Lfill_modes4_bottom_left:
	add r11, r11, #1024
	sub r11, r11, #4
	ldmia sp, {r4, r5}
	add r5, r5, #8
	bl .Lread_mode4
	tst r4, #4
	add lr, pc, #.Lfill_modes4_bottom_right - (. + 8)
	bne .Lfill4_coded
	sub r6, pc, #(. + 8) - .Lfill_cases
	ldr r7, [r6, r12, lsl #2]
	add pc, r6, r7
.Lfill_modes4_bottom_right:
	add r11, r11, #4
	ldmfd sp!, {r4, r5}
	add r5, r5, #9
	bl .Lread_mode4
	tst r4, #8
	add lr, pc, #.Lfill_modes4_done - (. + 8)
	bne .Lfill4_coded
	sub r6, pc, #(. + 8) - .Lfill_cases
	ldr r7, [r6, r12, lsl #2]
	add pc, r6, r7
.Lfill_modes4_done:
	sub r11, r11, #1024
	sub r11, r11, #4
	ldr pc, [sp], #4

; Which 4x4 quarters of an 8x8 block carry coefficients (bits 0-3), by the number read from the stream (the last
; three bytes unused).
.Lfill_coded_quarters:
	.byte 0x00, 0x0f, 0x00, 0x02, 0x01, 0x04, 0x08, 0x0c, 0x03, 0x0b, 0x0d, 0x0e, 0x07, 0x0a, 0x05, 0x09
	.byte 0x06, 0x00, 0x00, 0x00

; .Lfill8_coded(r10, r11, r12 the mode): an 8x8 block predicted by mode r12 that carries coefficients. A first bit 1
; adds one 8x8 set of coefficients after the prediction (.Ladd_coefficients8_whole); a bit 0 splits it into 4x4
; quarters with the same mode (.Lfill8_coded_parts). .Lfill8_coded_known starts after that bit.
; Not compiled: takes its arguments in r10-r12 and jumps through a table it addresses with `sub r5, pc`, with the
; return address made by `add lr, pc`.
.Lfill8_coded:
	tst r3, #0x80000000
	beq .Lfill8_coded_parts
	add r3, r3, r3
	sub r2, r2, #1
.Lfill8_coded_known:
	stmfd sp!, {r10, r11, r12, lr}
	add lr, pc, #.Ladd_coefficients8_whole - (. + 8)
	sub r5, pc, #(. + 8) - .Lfill_cases
	ldr r12, [r5, r12, lsl #2]
	add pc, r12, r5

; .Ladd_coefficients8(r11): adds the coefficients of an 8x8 block. A first bit 1 reads one 8x8 set
; (.Lread_coefficients) and adds its transform, chosen by how far the coefficients reached: only the first
; (.Ltransform8_first1), the first 3 (.Ltransform8_first3), the first 10 (.Ltransform8_first10) or more
; (.Ltransform8). A bit 0 reads four 4x4 sets instead (.Ladd_coefficients8_parts). Keeps r10-r12.
; Not compiled: takes the block in r11, keeps the stream in r1-r3 and jumps to the transform with `movle pc, r4` from
; addresses made by `add r4, pc`.
.Ladd_coefficients8:
	tst r3, #0x80000000
	beq .Ladd_coefficients8_parts
	add r3, r3, r3
	sub r2, r2, #1
	stmfd sp!, {r10, r11, r12, lr}
.Ladd_coefficients8_whole:
	mov r4, #0
	mov r5, #0
	mov r6, #0
	mov r7, #0
	mov r8, #0
	mov r9, #0
	mov r10, #0
	mov r11, #0
	add r12, r0, #436
	stmia r12!, {r4, r5, r6, r7, r8, r9, r10, r11}
	stmia r12!, {r4, r5, r6, r7, r8, r9, r10, r11}
	stmia r12!, {r4, r5, r6, r7, r8, r9, r10, r11}
	stmia r12!, {r4, r5, r6, r7, r8, r9, r10, r11}
	stmia r12!, {r4, r5, r6, r7, r8, r9, r10, r11}
	stmia r12!, {r4, r5, r6, r7, r8, r9, r10, r11}
	stmia r12!, {r4, r5, r6, r7, r8, r9, r10, r11}
	stmia r12!, {r4, r5, r6, r7, r8, r9, r10, r11}
	add r12, r0, #116
	bl .Lread_coefficients
	sub r12, r12, r0
	add r4, pc, #(.Ltransform8_first1 - 9728) - (. + 8)
	add r4, r4, #9728
	cmp r12, #120
	movle pc, r4
	add r4, pc, #(.Ltransform8_first3 - 9472) - (. + 8)
	add r4, r4, #9472
	cmp r12, #128
	movle pc, r4
	add r4, pc, #(.Ltransform8_first10 - 8960) - (. + 8)
	add r4, r4, #8960
	cmp r12, #156
	movle pc, r4
	b .Ltransform8

; Which 4x4 quarters of an 8x8 block with a vector carry coefficients, as .Lfill_coded_quarters.
.Lvector_coded_quarters:
	.byte 0x00, 0x04, 0x01, 0x08, 0x02, 0x0c, 0x03, 0x05, 0x0a, 0x0f, 0x07, 0x0d, 0x0e, 0x0b, 0x09, 0x06

; .Ladd_coefficients8_parts(r11): reads which 4x4 quarters of the 8x8 block carry coefficients
; (.Lvector_coded_quarters) and adds them (.Ladd_coefficients4). Keeps r11 and r12.
; Not compiled: takes the block in r11, keeps the stream in r1-r3 and calls through blne.
.Ladd_coefficients8_parts:
	stmfd sp!, {r12, lr}
	mov r8, r10
	bl .Lread_unsigned
	mov r10, r8
	sub r12, pc, #(. + 8) - .Lvector_coded_quarters
	ldrb r12, [r12, r6]
	tst r12, #1
	blne .Ladd_coefficients4
	add r11, r11, #4
	tst r12, #2
	blne .Ladd_coefficients4
	add r11, r11, #1024
	sub r11, r11, #4
	tst r12, #4
	blne .Ladd_coefficients4
	add r11, r11, #4
	tst r12, #8
	blne .Ladd_coefficients4
	sub r11, r11, #1024
	sub r11, r11, #4
	ldmfd sp!, {r12, pc}

; .Lfill8_coded_parts(r10, r11, r12): the four 4x4 quarters of an 8x8 block, each predicted by mode r12 of the 4x4
; routines and given its coefficients when its bit (.Lfill_coded_quarters) is set (.Lfill4_coded).
; Not compiled: takes its arguments in r10-r12 and jumps through a table it addresses with `sub r6, pc`, with return
; addresses made by `add lr, pc`.
.Lfill8_coded_parts:
	stmfd sp!, {r12, lr}
	add r12, r12, #10
	mov r8, r10
	bl .Lread_unsigned
	sub r4, pc, #(. + 8) - .Lfill_coded_quarters
	ldrb r4, [r4, r6]
	mov r10, r8
	str r4, [sp, #-4]!
	tst r4, #1
	add lr, pc, #.Lfill8_coded_top_right - (. + 8)
	bne .Lfill4_coded
	sub r6, pc, #(. + 8) - .Lfill_cases
	ldr r7, [r6, r12, lsl #2]
	add pc, r6, r7
.Lfill8_coded_top_right:
	add r11, r11, #4
	ldr r4, [sp]
	tst r4, #2
	add lr, pc, #.Lfill8_coded_bottom_left - (. + 8)
	bne .Lfill4_coded
	sub r6, pc, #(. + 8) - .Lfill_cases
	ldr r7, [r6, r12, lsl #2]
	add pc, r6, r7
.Lfill8_coded_bottom_left:
	add r11, r11, #1024
	sub r11, r11, #4
	ldr r4, [sp]
	tst r4, #4
	add lr, pc, #.Lfill8_coded_bottom_right - (. + 8)
	bne .Lfill4_coded
	sub r6, pc, #(. + 8) - .Lfill_cases
	ldr r7, [r6, r12, lsl #2]
	add pc, r6, r7
.Lfill8_coded_bottom_right:
	add r11, r11, #4
	ldr r4, [sp], #4
	tst r4, #8
	add lr, pc, #.Lfill8_coded_parts_done - (. + 8)
	bne .Lfill4_coded
	sub r6, pc, #(. + 8) - .Lfill_cases
	ldr r7, [r6, r12, lsl #2]
	add pc, r6, r7
.Lfill8_coded_parts_done:
	sub r11, r11, #1024
	sub r11, r11, #4
	ldmfd sp!, {r12, pc}

; .Lfill4_coded(r10, r11, r12): a 4x4 block predicted by mode r12 (.Lfill_cases) that then gets its
; coefficients (.Ladd_coefficients4_whole).
; Not compiled: takes its arguments in r10-r12 and jumps through a table it addresses with `sub r6, pc`, with the
; return address made by `add lr, pc`.
.Lfill4_coded:
	stmfd sp!, {r10, r11, r12, lr}
	add lr, pc, #.Ladd_coefficients4_whole - (. + 8)
	sub r6, pc, #(. + 8) - .Lfill_cases
	ldr r7, [r6, r12, lsl #2]
	add pc, r6, r7

; .Ladd_coefficients4(r11): reads the coefficients of a 4x4 block (.Lread_coefficients) and adds their transform
; (.Ltransform4_first1 when only the first one was read, else .Ltransform4). Keeps r10-r12.
; Not compiled: takes the block in r11, keeps the stream in r1-r3 and jumps to the transform with `movle pc, r4` from
; an address made by `add r4, pc`.
.Ladd_coefficients4:
	stmfd sp!, {r10, r11, r12, lr}
.Ladd_coefficients4_whole:
	mov r4, #0
	mov r5, #0
	mov r6, #0
	mov r7, #0
	mov r8, #0
	mov r9, #0
	mov r10, #0
	mov r11, #0
	add r12, r0, #436
	stmia r12!, {r4, r5, r6, r7, r8, r9, r10, r11}
	stmia r12!, {r4, r5, r6, r7, r8, r9, r10, r11}
	add r12, r0, #372
	bl .Lread_coefficients
	sub r12, r12, r0
	add r4, pc, #(.Ltransform4_first1 - 9728) - (. + 8)
	add r4, r4, #9728
	cmp r12, #376
	movle pc, r4
	b .Ltransform4

; .Lread_unsigned: reads a number written as n zero bits, a one bit and n more bits, into r6 (0, then 1-2, 3-6 ...),
; and falls into .Lrefill when r2 drops below 0.
; Not compiled: takes and returns its values in r1-r3 and r6, and writes r9 and r10 without saving them.
.Lread_unsigned:
	clz r10, r3
	mov r3, r3, lsl r10
	add r3, r3, r3
	rsb r9, r10, #32
	mov r6, r3, lsr r9
	mov r9, #1
	add r6, r6, r9, lsl r10
	sub r6, r6, #1
	mov r3, r3, lsl r10
	sub r2, r2, r10, lsl #1
	subs r2, r2, #1
	movge pc, lr
; .Lrefill: puts the next 16 bits of the stream under the bits left in r3 and adds 16 to r2.
; Not compiled: takes and returns the stream in r1-r3, and writes r9 and r10 without saving them.
.Lrefill:
	ldrh r10, [r1], #2
	add r2, r2, #16
	rsb r9, r2, #16
	orr r3, r3, r10, lsl r9
	mov pc, lr

; .Lread_signed: reads a number as .Lread_unsigned does and turns 0, 1, 2, 3, 4 ... into 0, 1, -1, 2, -2 ... in r6.
; Not compiled: takes and returns its values in r1-r3 and r6, and writes r9 and r10 without saving them.
.Lread_signed:
	clz r10, r3
	mov r3, r3, lsl r10
	add r3, r3, r3
	rsb r9, r10, #32
	mov r6, r3, lsr r9
	mov r9, #1
	add r6, r6, r9, lsl r10
	tst r6, #1
	rsbne r6, r6, #1
	mov r6, r6, asr #1
	mov r3, r3, lsl r10
	sub r2, r2, r10, lsl #1
	subs r2, r2, #1
	movge pc, lr
	b .Lrefill

; .Lfill_none: mode 9, nothing to do.
; Not compiled: reached only through .Lfill_cases, a table its callers address with `add r5, pc, #imm` and the like,
; with lr already set by `add lr, pc, #imm`.
.Lfill_none:
	mov pc, lr

; .Lfill16_mode2(r11): mode 2 for a whole 16x16 luma block. The bottom right value is the average of the last pixel
; of the row above and the pixel left of the last row plus twice a signed number from the stream; the block is filled
; by interpolating between the row above, the column to the left and that value. Advances r1-r3 (the stream); keeps
; r0, r4, r10-r12.
; Not compiled: takes the block in r11, keeps r0-r3 by pushing them and writes r5-r9 without saving them.
.Lfill16_mode2:
	stmfd sp!, {r4, r10, r12, lr}
	bl .Lread_signed
	stmfd sp!, {r0, r1, r2, r3}
	sub lr, r11, #256
	ldmia lr, {r0, r1, r2, r3}
	add lr, r11, #3840
	ldrb r4, [lr, #-1]
	mov r10, r3, lsr #24
	add r5, r4, r10
	add r5, r5, #1
	mov r5, r5, asr #1
	add r5, r5, r6, lsl #1
	sub r6, r5, r4
	add r6, r6, #1
	mov r4, r4, lsl #3
	sub sp, sp, #128
	mov lr, sp
	add r4, r4, r6, asr #1
	mov r8, #255
	and r7, r8, r0
	sub r8, r4, r7, lsl #3
	add r8, r8, #1
	mov r7, r7, lsl #6
	add r4, r4, r6, asr #1
	mov r12, #255
	and r9, r12, r0, lsr #8
	sub r12, r4, r9, lsl #3
	add r12, r12, #1
	mov r9, r9, lsl #6
	stmia lr!, {r7, r8, r9, r12}
	add r4, r4, r6, asr #1
	mov r8, #255
	and r7, r8, r0, lsr #16
	sub r8, r4, r7, lsl #3
	add r8, r8, #1
	mov r7, r7, lsl #6
	add r4, r4, r6, asr #1
	mov r12, #255
	and r9, r12, r0, lsr #24
	sub r12, r4, r9, lsl #3
	add r12, r12, #1
	mov r9, r9, lsl #6
	stmia lr!, {r7, r8, r9, r12}
	add r4, r4, r6, asr #1
	mov r8, #255
	and r7, r8, r1
	sub r8, r4, r7, lsl #3
	add r8, r8, #1
	mov r7, r7, lsl #6
	add r4, r4, r6, asr #1
	mov r12, #255
	and r9, r12, r1, lsr #8
	sub r12, r4, r9, lsl #3
	add r12, r12, #1
	mov r9, r9, lsl #6
	stmia lr!, {r7, r8, r9, r12}
	add r4, r4, r6, asr #1
	mov r8, #255
	and r7, r8, r1, lsr #16
	sub r8, r4, r7, lsl #3
	add r8, r8, #1
	mov r7, r7, lsl #6
	add r4, r4, r6, asr #1
	mov r12, #255
	and r9, r12, r1, lsr #24
	sub r12, r4, r9, lsl #3
	add r12, r12, #1
	mov r9, r9, lsl #6
	stmia lr!, {r7, r8, r9, r12}
	add r4, r4, r6, asr #1
	mov r8, #255
	and r7, r8, r2
	sub r8, r4, r7, lsl #3
	add r8, r8, #1
	mov r7, r7, lsl #6
	add r4, r4, r6, asr #1
	mov r12, #255
	and r9, r12, r2, lsr #8
	sub r12, r4, r9, lsl #3
	add r12, r12, #1
	mov r9, r9, lsl #6
	stmia lr!, {r7, r8, r9, r12}
	add r4, r4, r6, asr #1
	mov r8, #255
	and r7, r8, r2, lsr #16
	sub r8, r4, r7, lsl #3
	add r8, r8, #1
	mov r7, r7, lsl #6
	add r4, r4, r6, asr #1
	mov r12, #255
	and r9, r12, r2, lsr #24
	sub r12, r4, r9, lsl #3
	add r12, r12, #1
	mov r9, r9, lsl #6
	stmia lr!, {r7, r8, r9, r12}
	add r4, r4, r6, asr #1
	mov r8, #255
	and r7, r8, r3
	sub r8, r4, r7, lsl #3
	add r8, r8, #1
	mov r7, r7, lsl #6
	add r4, r4, r6, asr #1
	mov r12, #255
	and r9, r12, r3, lsr #8
	sub r12, r4, r9, lsl #3
	add r12, r12, #1
	mov r9, r9, lsl #6
	stmia lr!, {r7, r8, r9, r12}
	add r4, r4, r6, asr #1
	mov r8, #255
	and r7, r8, r3, lsr #16
	sub r8, r4, r7, lsl #3
	add r8, r8, #1
	mov r7, r7, lsl #6
	add r4, r4, r6, asr #1
	mov r12, #255
	and r9, r12, r3, lsr #24
	sub r12, r4, r9, lsl #3
	add r12, r12, #1
	mov r9, r9, lsl #6
	stmia lr!, {r7, r8, r9, r12}
	sub r9, r5, r10
	add r9, r9, #1
	mov r10, r10, lsl #3
	mov lr, #16
.Lfill16_mode2_row:
	add r10, r10, r9, asr #1
	ldrb r8, [r11, #-1]
	sub r7, r10, r8, lsl #3
	add r7, r7, #1
	mov r8, r8, lsl #6
	add r12, sp, #0
	ldmia r12, {r0, r1, r2, r3, r4, r5, r6, r12}
	add r0, r0, r1, asr #1
	add r2, r2, r3, asr #1
	add r4, r4, r5, asr #1
	add r6, r6, r12, asr #1
	str r0, [sp]
	str r2, [sp, #8]
	str r4, [sp, #16]
	str r6, [sp, #24]
	add r8, r8, r7, asr #1
	add r5, r0, r8
	add r5, r5, #64
	mov r5, r5, asr #7
	add r8, r8, r7, asr #1
	add r12, r2, r8
	add r12, r12, #64
	mov r12, r12, asr #7
	orr r5, r5, r12, lsl #8
	add r8, r8, r7, asr #1
	add r12, r4, r8
	add r12, r12, #64
	mov r12, r12, asr #7
	orr r5, r5, r12, lsl #16
	add r8, r8, r7, asr #1
	add r12, r6, r8
	add r12, r12, #64
	mov r12, r12, asr #7
	orr r5, r5, r12, lsl #24
	str r5, [r11], #4
	add r12, sp, #32
	ldmia r12, {r0, r1, r2, r3, r4, r5, r6, r12}
	add r0, r0, r1, asr #1
	add r2, r2, r3, asr #1
	add r4, r4, r5, asr #1
	add r6, r6, r12, asr #1
	str r0, [sp, #32]
	str r2, [sp, #40]
	str r4, [sp, #48]
	str r6, [sp, #56]
	add r8, r8, r7, asr #1
	add r5, r0, r8
	add r5, r5, #64
	mov r5, r5, asr #7
	add r8, r8, r7, asr #1
	add r12, r2, r8
	add r12, r12, #64
	mov r12, r12, asr #7
	orr r5, r5, r12, lsl #8
	add r8, r8, r7, asr #1
	add r12, r4, r8
	add r12, r12, #64
	mov r12, r12, asr #7
	orr r5, r5, r12, lsl #16
	add r8, r8, r7, asr #1
	add r12, r6, r8
	add r12, r12, #64
	mov r12, r12, asr #7
	orr r5, r5, r12, lsl #24
	str r5, [r11], #4
	add r12, sp, #64
	ldmia r12, {r0, r1, r2, r3, r4, r5, r6, r12}
	add r0, r0, r1, asr #1
	add r2, r2, r3, asr #1
	add r4, r4, r5, asr #1
	add r6, r6, r12, asr #1
	str r0, [sp, #64]
	str r2, [sp, #72]
	str r4, [sp, #80]
	str r6, [sp, #88]
	add r8, r8, r7, asr #1
	add r5, r0, r8
	add r5, r5, #64
	mov r5, r5, asr #7
	add r8, r8, r7, asr #1
	add r12, r2, r8
	add r12, r12, #64
	mov r12, r12, asr #7
	orr r5, r5, r12, lsl #8
	add r8, r8, r7, asr #1
	add r12, r4, r8
	add r12, r12, #64
	mov r12, r12, asr #7
	orr r5, r5, r12, lsl #16
	add r8, r8, r7, asr #1
	add r12, r6, r8
	add r12, r12, #64
	mov r12, r12, asr #7
	orr r5, r5, r12, lsl #24
	str r5, [r11], #4
	add r12, sp, #96
	ldmia r12, {r0, r1, r2, r3, r4, r5, r6, r12}
	add r0, r0, r1, asr #1
	add r2, r2, r3, asr #1
	add r4, r4, r5, asr #1
	add r6, r6, r12, asr #1
	str r0, [sp, #96]
	str r2, [sp, #104]
	str r4, [sp, #112]
	str r6, [sp, #120]
	add r8, r8, r7, asr #1
	add r5, r0, r8
	add r5, r5, #64
	mov r5, r5, asr #7
	add r8, r8, r7, asr #1
	add r12, r2, r8
	add r12, r12, #64
	mov r12, r12, asr #7
	orr r5, r5, r12, lsl #8
	add r8, r8, r7, asr #1
	add r12, r4, r8
	add r12, r12, #64
	mov r12, r12, asr #7
	orr r5, r5, r12, lsl #16
	add r8, r8, r7, asr #1
	add r12, r6, r8
	add r12, r12, #64
	mov r12, r12, asr #7
	orr r5, r5, r12, lsl #24
	str r5, [r11], #244
	subs lr, lr, #1
	bne .Lfill16_mode2_row
	add sp, sp, #128
	sub r11, r11, #4096
	ldmfd sp!, {r0, r1, r2, r3, r4, r10, r12, pc}

; .Lfill8_mode0(r11): mode 0 of an 8x8 block: copies the row above into each row.
; Not compiled: takes the block in r11 and writes r4, r5 and r7 without saving them.
.Lfill8_mode0:
	sub r7, r11, #256
	ldmia r7, {r4, r5}
	add r7, r7, #256
	stmia r7, {r4, r5}
	add r7, r7, #256
	stmia r7, {r4, r5}
	add r7, r7, #256
	stmia r7, {r4, r5}
	add r7, r7, #256
	stmia r7, {r4, r5}
	add r7, r7, #256
	stmia r7, {r4, r5}
	add r7, r7, #256
	stmia r7, {r4, r5}
	add r7, r7, #256
	stmia r7, {r4, r5}
	add r7, r7, #256
	stmia r7, {r4, r5}
	mov pc, lr

; .Lfill8_mode1(r11): mode 1 of an 8x8 block: fills each row with the pixel to its left.
; Not compiled: takes the block in r11 and writes r6 and r7 without saving them.
.Lfill8_mode1:
	ldrb r6, [r11, #-1]
	orr r6, r6, r6, lsl #8
	orr r6, r6, r6, lsl #16
	mov r7, r6
	stmia r11, {r6, r7}
	add r11, r11, #256
	ldrb r6, [r11, #-1]
	orr r6, r6, r6, lsl #8
	orr r6, r6, r6, lsl #16
	mov r7, r6
	stmia r11, {r6, r7}
	add r11, r11, #256
	ldrb r6, [r11, #-1]
	orr r6, r6, r6, lsl #8
	orr r6, r6, r6, lsl #16
	mov r7, r6
	stmia r11, {r6, r7}
	add r11, r11, #256
	ldrb r6, [r11, #-1]
	orr r6, r6, r6, lsl #8
	orr r6, r6, r6, lsl #16
	mov r7, r6
	stmia r11, {r6, r7}
	add r11, r11, #256
	ldrb r6, [r11, #-1]
	orr r6, r6, r6, lsl #8
	orr r6, r6, r6, lsl #16
	mov r7, r6
	stmia r11, {r6, r7}
	add r11, r11, #256
	ldrb r6, [r11, #-1]
	orr r6, r6, r6, lsl #8
	orr r6, r6, r6, lsl #16
	mov r7, r6
	stmia r11, {r6, r7}
	add r11, r11, #256
	ldrb r6, [r11, #-1]
	orr r6, r6, r6, lsl #8
	orr r6, r6, r6, lsl #16
	mov r7, r6
	stmia r11, {r6, r7}
	add r11, r11, #256
	ldrb r6, [r11, #-1]
	orr r6, r6, r6, lsl #8
	orr r6, r6, r6, lsl #16
	mov r7, r6
	stmia r11, {r6, r7}
	add r11, r11, #256
	sub r11, r11, #2048
	mov pc, lr

; .Lfill8_mode2(r11): mode 2 of an 8x8 block: as .Lfill16_mode2 for an 8x8 block (also each whole chroma
; block).
; Not compiled: takes the block in r11, keeps r0-r3 by pushing them and writes r5-r9 without saving them.
.Lfill8_mode2:
	stmfd sp!, {r4, r10, r12, lr}
	bl .Lread_signed
	stmfd sp!, {r0, r1, r2, r3}
	sub lr, r11, #256
	ldmia lr, {r0, r1}
	add lr, r11, #1792
	ldrb r4, [lr, #-1]
	mov r10, r1, lsr #24
	add r5, r4, r10
	add r5, r5, #1
	mov r5, r5, asr #1
	add r5, r5, r6, lsl #1
	sub r6, r5, r4
	mov r4, r4, lsl #3
	sub sp, sp, #64
	mov lr, sp
	mov r2, #255
	add r4, r4, r6
	and r7, r2, r0
	sub r8, r4, r7, lsl #3
	mov r7, r7, lsl #6
	add r4, r4, r6
	and r9, r2, r0, lsr #8
	sub r12, r4, r9, lsl #3
	mov r9, r9, lsl #6
	stmia lr!, {r7, r8, r9, r12}
	add r4, r4, r6
	and r7, r2, r0, lsr #16
	sub r8, r4, r7, lsl #3
	mov r7, r7, lsl #6
	add r4, r4, r6
	and r9, r2, r0, lsr #24
	sub r12, r4, r9, lsl #3
	mov r9, r9, lsl #6
	stmia lr!, {r7, r8, r9, r12}
	add r4, r4, r6
	and r7, r2, r1
	sub r8, r4, r7, lsl #3
	mov r7, r7, lsl #6
	add r4, r4, r6
	and r9, r2, r1, lsr #8
	sub r12, r4, r9, lsl #3
	mov r9, r9, lsl #6
	stmia lr!, {r7, r8, r9, r12}
	add r4, r4, r6
	and r7, r2, r1, lsr #16
	sub r8, r4, r7, lsl #3
	mov r7, r7, lsl #6
	add r4, r4, r6
	and r9, r2, r1, lsr #24
	sub r12, r4, r9, lsl #3
	mov r9, r9, lsl #6
	stmia lr!, {r7, r8, r9, r12}
	sub r9, r5, r10
	mov r10, r10, lsl #3
	mov lr, #8
.Lfill8_mode2_row:
	add r10, r10, r9
	ldrb r8, [r11, #-1]
	sub r7, r10, r8, lsl #3
	mov r8, r8, lsl #6
	add r12, sp, #0
	ldmia r12, {r0, r1, r2, r3, r4, r5, r6, r12}
	add r0, r0, r1
	add r2, r2, r3
	add r4, r4, r5
	add r6, r6, r12
	str r0, [sp]
	str r2, [sp, #8]
	str r4, [sp, #16]
	str r6, [sp, #24]
	add r8, r8, r7
	add r5, r0, r8
	add r5, r5, #64
	mov r5, r5, asr #7
	add r8, r8, r7
	add r12, r2, r8
	add r12, r12, #64
	mov r12, r12, asr #7
	orr r5, r5, r12, lsl #8
	add r8, r8, r7
	add r12, r4, r8
	add r12, r12, #64
	mov r12, r12, asr #7
	orr r5, r5, r12, lsl #16
	add r8, r8, r7
	add r12, r6, r8
	add r12, r12, #64
	mov r12, r12, asr #7
	orr r5, r5, r12, lsl #24
	str r5, [r11], #4
	add r12, sp, #32
	ldmia r12, {r0, r1, r2, r3, r4, r5, r6, r12}
	add r0, r0, r1
	add r2, r2, r3
	add r4, r4, r5
	add r6, r6, r12
	str r0, [sp, #32]
	str r2, [sp, #40]
	str r4, [sp, #48]
	str r6, [sp, #56]
	add r8, r8, r7
	add r5, r0, r8
	add r5, r5, #64
	mov r5, r5, asr #7
	add r8, r8, r7
	add r12, r2, r8
	add r12, r12, #64
	mov r12, r12, asr #7
	orr r5, r5, r12, lsl #8
	add r8, r8, r7
	add r12, r4, r8
	add r12, r12, #64
	mov r12, r12, asr #7
	orr r5, r5, r12, lsl #16
	add r8, r8, r7
	add r12, r6, r8
	add r12, r12, #64
	mov r12, r12, asr #7
	orr r5, r5, r12, lsl #24
	str r5, [r11], #252
	subs lr, lr, #1
	bne .Lfill8_mode2_row
	add sp, sp, #64
	sub r11, r11, #2048
	ldmfd sp!, {r0, r1, r2, r3, r4, r10, r12, pc}

; .Lfill8_average_both(r11): fills the 8x8 block with the rounded average of the 8 pixels above and the 8 to the
; left.
; Not compiled: reached only through .Lfill8_average_cases, which .Lfill8_mode3 addresses with `sub r5, pc`;
; writes r6 without saving it.
.Lfill8_average_both:
	mov r6, #0
	sub r7, r11, #256
	ldmia r7, {r4, r5}
	add r6, r6, r4, lsr #24
	mov r4, r4, lsl #8
	add r6, r6, r4, lsr #24
	mov r4, r4, lsl #8
	add r6, r6, r4, lsr #24
	mov r4, r4, lsl #8
	add r6, r6, r4, lsr #24
	add r6, r6, r5, lsr #24
	mov r5, r5, lsl #8
	add r6, r6, r5, lsr #24
	mov r5, r5, lsl #8
	add r6, r6, r5, lsr #24
	mov r5, r5, lsl #8
	add r6, r6, r5, lsr #24
	sub r11, r11, #1
	ldrb r4, [r11], #256
	add r6, r6, r4
	ldrb r4, [r11], #256
	add r6, r6, r4
	ldrb r4, [r11], #256
	add r6, r6, r4
	ldrb r4, [r11], #256
	add r6, r6, r4
	ldrb r4, [r11], #256
	add r6, r6, r4
	ldrb r4, [r11], #256
	add r6, r6, r4
	ldrb r4, [r11], #256
	add r6, r6, r4
	ldrb r4, [r11], #1
	add r6, r6, r4
	add r6, r6, #8
	mov r6, r6, asr #4
	orr r6, r6, r6, lsl #8
	orr r6, r6, r6, lsl #16
	mov r7, r6
	sub r11, r11, #1792
	stmia r11, {r6, r7}
	add r11, r11, #256
	stmia r11, {r6, r7}
	add r11, r11, #256
	stmia r11, {r6, r7}
	add r11, r11, #256
	stmia r11, {r6, r7}
	add r11, r11, #256
	stmia r11, {r6, r7}
	add r11, r11, #256
	stmia r11, {r6, r7}
	add r11, r11, #256
	stmia r11, {r6, r7}
	add r11, r11, #256
	stmia r11, {r6, r7}
	sub r11, r11, #1792
	mov pc, lr

; .Lfill8_average_left(r11): fills the 8x8 block with the rounded average of the 8 pixels to the left.
; Not compiled: reached only through .Lfill8_average_cases, which .Lfill8_mode3 addresses with `sub r5, pc`;
; writes r6 without saving it.
.Lfill8_average_left:
	mov r6, #0
	sub r11, r11, #1
	ldrb r4, [r11], #256
	add r6, r6, r4
	ldrb r4, [r11], #256
	add r6, r6, r4
	ldrb r4, [r11], #256
	add r6, r6, r4
	ldrb r4, [r11], #256
	add r6, r6, r4
	ldrb r4, [r11], #256
	add r6, r6, r4
	ldrb r4, [r11], #256
	add r6, r6, r4
	ldrb r4, [r11], #256
	add r6, r6, r4
	ldrb r4, [r11], #1
	add r6, r6, r4
	add r6, r6, #4
	mov r6, r6, asr #3
	orr r6, r6, r6, lsl #8
	orr r6, r6, r6, lsl #16
	mov r7, r6
	sub r11, r11, #1792
	stmia r11, {r6, r7}
	add r11, r11, #256
	stmia r11, {r6, r7}
	add r11, r11, #256
	stmia r11, {r6, r7}
	add r11, r11, #256
	stmia r11, {r6, r7}
	add r11, r11, #256
	stmia r11, {r6, r7}
	add r11, r11, #256
	stmia r11, {r6, r7}
	add r11, r11, #256
	stmia r11, {r6, r7}
	add r11, r11, #256
	stmia r11, {r6, r7}
	sub r11, r11, #1792
	mov pc, lr

; .Lfill8_average_above(r11): fills the 8x8 block with the rounded average of the 8 pixels above.
; Not compiled: reached only through .Lfill8_average_cases, which .Lfill8_mode3 addresses with `sub r5, pc`;
; writes r6 without saving it.
.Lfill8_average_above:
	mov r6, #0
	sub r7, r11, #256
	ldmia r7, {r4, r5}
	add r6, r6, r4, lsr #24
	mov r4, r4, lsl #8
	add r6, r6, r4, lsr #24
	mov r4, r4, lsl #8
	add r6, r6, r4, lsr #24
	mov r4, r4, lsl #8
	add r6, r6, r4, lsr #24
	add r6, r6, r5, lsr #24
	mov r5, r5, lsl #8
	add r6, r6, r5, lsr #24
	mov r5, r5, lsl #8
	add r6, r6, r5, lsr #24
	mov r5, r5, lsl #8
	add r6, r6, r5, lsr #24
	add r6, r6, #4
	mov r6, r6, asr #3
	orr r6, r6, r6, lsl #8
	orr r6, r6, r6, lsl #16
	mov r7, r6
	stmia r11, {r6, r7}
	add r11, r11, #256
	stmia r11, {r6, r7}
	add r11, r11, #256
	stmia r11, {r6, r7}
	add r11, r11, #256
	stmia r11, {r6, r7}
	add r11, r11, #256
	stmia r11, {r6, r7}
	add r11, r11, #256
	stmia r11, {r6, r7}
	add r11, r11, #256
	stmia r11, {r6, r7}
	add r11, r11, #256
	stmia r11, {r6, r7}
	sub r11, r11, #1792
	mov pc, lr

; .Lfill8_average_none(r11): fills the 8x8 block with 128.
; Not compiled: reached only through .Lfill8_average_cases, which .Lfill8_mode3 addresses with `sub r5, pc`;
; writes r6 without saving it.
.Lfill8_average_none:
	mov r6, #128
	orr r6, r6, r6, lsl #8
	orr r6, r6, r6, lsl #16
	mov r7, r6
	stmia r11, {r6, r7}
	add r11, r11, #256
	stmia r11, {r6, r7}
	add r11, r11, #256
	stmia r11, {r6, r7}
	add r11, r11, #256
	stmia r11, {r6, r7}
	add r11, r11, #256
	stmia r11, {r6, r7}
	add r11, r11, #256
	stmia r11, {r6, r7}
	add r11, r11, #256
	stmia r11, {r6, r7}
	add r11, r11, #256
	stmia r11, {r6, r7}
	sub r11, r11, #1792
	mov pc, lr

; The average fill of an 8x8 block by which neighbours are inside the picture: none, the row above, the column to
; the left, both.
.Lfill8_average_cases:
	.word .Lfill8_average_none - .Lfill8_average_cases
	.word .Lfill8_average_above - .Lfill8_average_cases
	.word .Lfill8_average_left - .Lfill8_average_cases
	.word .Lfill8_average_both - .Lfill8_average_cases

; .Lfill8_mode3(r10, r11): mode 3 of an 8x8 block: fills the block with the average of its neighbours inside the
; picture: the row above unless the block is in the top row, the column to the left unless it is in the left column
; (by r11 - r10), 128 when there are none.
; Not compiled: takes its arguments in r10 and r11 and jumps through a table it addresses with `sub r5, pc`.
.Lfill8_mode3:
	sub r5, pc, #(. + 8) - .Lfill8_average_cases
	mov r8, #0
	sub r6, r11, r10
	movs r7, r6, lsl #24
	addne r8, r8, #8
	cmp r6, #256
	addge r8, r8, #4
	ldr r6, [r5, r8]
	add pc, r5, r6

; .Lfill8_mode4(r11): mode 4 of an 8x8 block: fills the block from the column to the left only, with
; the averages (a + b + 1) / 2 and (a + 2b + c + 2) / 4 of neighbouring pixels.
; Not compiled: takes the block in r11 and writes r4-r9 without saving them.
.Lfill8_mode4:
	stmfd sp!, {r3, r12, lr}
	ldrb r3, [r11, #-1]!
	ldrb r12, [r11, #256]!
	ldrb r9, [r11, #256]!
	ldrb r6, [r11, #256]!
	add r8, r3, r12
	add r3, r9, r3
	add r3, r3, r12, lsl #1
	add r3, r3, #2
	mov lr, r3, asr #2
	add r3, r12, r9
	add r12, r6, r12
	add r8, r8, #1
	mov r8, r8, asr #1
	add r12, r12, r9, lsl #1
	add r3, r3, #1
	mov r3, r3, asr #1
	add r12, r12, #2
	orr r8, r8, lr, lsl #8
	orr r8, r8, r3, lsl #16
	mov r12, r12, asr #2
	orr r8, r8, r12, lsl #24
	sub lr, r11, #768
	str r8, [lr, #1]
	add r8, r9, r6
	add r8, r8, #1
	mov lr, r8, asr #1
	ldrb r8, [r11, #256]!
	orr r3, r3, r12, lsl #8
	orr r3, r3, lr, lsl #16
	add r9, r8, r9
	add r9, r9, r6, lsl #1
	add r9, r9, #2
	mov r4, r9, asr #2
	add r9, r6, r8
	add r9, r9, #1
	mov r5, r9, asr #1
	ldrb r9, [r11, #256]!
	orr r3, r3, r4, lsl #24
	sub r7, r11, #1024
	str r3, [r7, #1]
	add r6, r9, r6
	add r6, r6, r8, lsl #1
	add r6, r6, #2
	orr r7, lr, r4, lsl #8
	mov r6, r6, asr #2
	orr r7, r7, r5, lsl #16
	add r3, r8, r9
	add r3, r3, #1
	orr r7, r7, r6, lsl #24
	sub r12, r11, #1280
	str r7, [r12, #5]
	mov r12, r3, asr #1
	ldrb r3, [r11, #256]!
	orr lr, r5, r6, lsl #8
	orr lr, lr, r12, lsl #16
	add r8, r3, r8
	add r8, r8, r9, lsl #1
	add r8, r8, #2
	mov r8, r8, asr #2
	add r4, r9, r3
	add r4, r4, #1
	orr lr, lr, r8, lsl #24
	sub r5, r11, #1024
	str r7, [r5, #1]
	str lr, [r5, #-251]
	mov r5, r4, asr #1
	ldrb r4, [r11, #256]
	orr r8, r12, r8, lsl #8
	orr r8, r8, r5, lsl #16
	add r9, r4, r9
	add r9, r9, r3, lsl #1
	add r12, r3, r4
	add r9, r9, #2
	mov r9, r9, asr #2
	orr r8, r8, r9, lsl #24
	add r3, r4, r3
	add r3, r3, r4, lsl #1
	add r12, r12, #1
	mov r12, r12, asr #1
	add r3, r3, #2
	orr r9, r5, r9, lsl #8
	orr r9, r9, r12, lsl #16
	mov r3, r3, asr #2
	orr r9, r9, r3, lsl #24
	sub r7, r11, #512
	str r8, [r7, #-507]
	str r9, [r7, #-251]
	str lr, [r7, #-255]
	str r8, [r7, #1]
	orr r8, r12, r3, lsl #8
	str r9, [r11, #-255]
	orr r9, r4, r4, lsl #8
	orr r8, r8, r4, lsl #16
	orr r8, r8, r4, lsl #24
	orr r9, r9, r4, lsl #16
	orr r9, r9, r4, lsl #24
	str r8, [r11, #-507]
	str r9, [r11, #-251]
	add r11, r11, #1
	stmia r11, {r8, r9}
	str r9, [r11, #256]
	str r9, [r11, #260]
	sub r11, r11, #1536
	ldmfd sp!, {r3, r12, pc}

; .Lfill8_mode5(r11): mode 5 of an 8x8 block: fills the block from the row above, the pixel above to the left and the
; column to the left, with the averages of mode 4.
; Not compiled: takes the block in r11 and writes r4-r9 without saving them.
.Lfill8_mode5:
	stmfd sp!, {r0, r1, r2, r3, r10, r12, lr}
	sub r0, r11, #256
	ldmia r0, {r3, r12}
	add r0, r0, #256
	ldrb r1, [r0, #-1]
	ldrb r2, [r0, #-257]
	add r4, r1, r2
	add r4, r4, #1
	mov lr, r4, asr #1
	and r7, r3, #255
	add r4, r7, r1
	add r4, r4, r2, lsl #1
	add r4, r4, #2
	mov r5, r4, asr #2
	mov r4, r3, lsl #16
	mov r4, r4, lsr #24
	add r6, r2, r4
	mov r8, r3, lsl #8
	add r6, r6, r7, lsl #1
	mov r9, r8, lsr #24
	add r7, r7, r9
	add r7, r7, r4, lsl #1
	add r6, r6, #2
	mov r3, r3, lsr #24
	add r4, r4, r3
	mov r6, r6, asr #2
	add r7, r7, #2
	orr r8, lr, r5, lsl #8
	orr r8, r8, r6, lsl #16
	mov r7, r7, asr #2
	add r4, r4, r9, lsl #1
	add r4, r4, #2
	orr r11, r8, r7, lsl #24
	mov r8, r4, asr #2
	and r4, r12, #255
	mov r10, r12, lsl #16
	mov r10, r10, lsr #24
	add r9, r9, r4
	add r9, r9, r3, lsl #1
	mov r12, r12, lsl #8
	add r12, r4, r12, lsr #24
	add r3, r3, r10
	add r3, r3, r4, lsl #1
	add r9, r9, #2
	mov r9, r9, asr #2
	add r3, r3, #2
	add r12, r12, r10, lsl #1
	add r12, r12, #2
	mov r3, r3, asr #2
	orr r4, r8, r9, lsl #8
	orr r3, r4, r3, lsl #16
	mov r12, r12, asr #2
	orr r12, r3, r12, lsl #24
	stmia r0, {r11, r12}
	ldrb r12, [r0, #255]
	add r2, r2, r12
	add r2, r2, r1, lsl #1
	add r3, r12, r1
	add r3, r3, #1
	add r2, r2, #2
	mov r2, r2, asr #2
	mov r3, r3, asr #1
	orr r4, r3, r2, lsl #8
	orr r4, r4, lr, lsl #16
	orr lr, r6, r7, lsl #8
	orr lr, lr, r8, lsl #16
	orr lr, lr, r9, lsl #24
	orr r4, r4, r5, lsl #24
	add r0, r0, #256
	stmia r0, {r4, lr}
	ldrb lr, [r0, #255]
	add r1, r1, lr
	add r1, r1, r12, lsl #1
	add r5, lr, r12
	add r5, r5, #1
	add r1, r1, #2
	mov r1, r1, asr #2
	mov r5, r5, asr #1
	orr r6, r5, r1, lsl #8
	orr r3, r6, r3, lsl #16
	orr r2, r3, r2, lsl #24
	add r6, r0, #256
	stmia r6, {r2, r11}
	ldrb r3, [r0, #511]
	add r12, r12, r3
	add r12, r12, lr, lsl #1
	add r6, r3, lr
	add r6, r6, #1
	add r12, r12, #2
	mov r12, r12, asr #2
	mov r6, r6, asr #1
	orr r7, r6, r12, lsl #8
	orr r5, r7, r5, lsl #16
	orr r1, r5, r1, lsl #24
	add r0, r0, #512
	stmia r0, {r1, r4}
	ldrb r4, [r0, #255]
	str r2, [r0, #260]
	add lr, lr, r4
	add lr, lr, r3, lsl #1
	add r5, r4, r3
	add r5, r5, #1
	add lr, lr, #2
	mov lr, lr, asr #2
	mov r5, r5, asr #1
	orr r7, r5, lr, lsl #8
	orr r6, r7, r6, lsl #16
	orr r12, r6, r12, lsl #24
	str r12, [r0, #256]!
	ldrb r2, [r0, #255]
	str r1, [r0, #260]
	add r3, r3, r2
	add r3, r3, r4, lsl #1
	add r6, r2, r4
	add r6, r6, #1
	add r3, r3, #2
	mov r3, r3, asr #2
	mov r6, r6, asr #1
	orr r7, r6, r3, lsl #8
	orr r5, r7, r5, lsl #16
	orr lr, r5, lr, lsl #24
	str lr, [r0, #256]!
	ldrb r1, [r0, #255]
	str r12, [r0, #260]
	add r4, r4, r1
	add r4, r4, r2, lsl #1
	add r5, r1, r2
	add r5, r5, #1
	add r4, r4, #2
	mov r4, r4, asr #2
	mov r5, r5, asr #1
	orr r7, r5, r4, lsl #8
	orr r6, r7, r6, lsl #16
	orr r3, r6, r3, lsl #24
	str r3, [r0, #256]
	ldrb r12, [r0, #511]
	add r3, r12, r1
	add r2, r2, r12
	add r1, r2, r1, lsl #1
	add r1, r1, #2
	add r3, r3, #1
	mov r3, r3, asr #1
	mov r1, r1, asr #2
	orr r1, r3, r1, lsl #8
	orr r1, r1, r5, lsl #16
	orr r1, r1, r4, lsl #24
	add r2, r0, #512
	stmia r2, {r1, lr}
	sub r11, r0, #1280
	ldmfd sp!, {r0, r1, r2, r3, r10, r12, pc}

; .Lfill8_mode6(r11): mode 6 of an 8x8 block: as mode 5 from the same pixels, in another pattern.
; Not compiled: takes the block in r11 and writes r4-r9 without saving them.
.Lfill8_mode6:
	stmfd sp!, {r0, r1, r2, r3, r10, r12, lr}
	sub r0, r11, #256
	ldmia r0, {r2, r7}
	ldrb r3, [r0, #-1]
	and r9, r2, #255
	sub sp, sp, #52
	add r1, r3, r9
	add r1, r1, #1
	str r3, [sp, #48]
	mov r3, r1, asr #1
	mov r1, r2, lsl #16
	mov r10, r1, lsr #24
	add r1, r9, r10
	add r1, r1, #1
	str r3, [sp, #44]
	mov r3, r1, asr #1
	mov r1, r2, lsl #8
	str r3, [sp, #40]
	mov r1, r1, lsr #24
	add r3, r10, r1
	add r3, r3, #1
	mov lr, r3, asr #1
	mov r2, r2, lsr #24
	add r3, r1, r2
	add r3, r3, #1
	mov r4, r3, asr #1
	ldr r3, [sp, #44]
	ldr r11, [sp, #40]
	orr r3, r3, r11, lsl #8
	orr r3, r3, lr, lsl #16
	orr r3, r3, r4, lsl #24
	str r3, [r0, #256]!
	and r3, r7, #255
	add r12, r2, r3
	add r12, r12, #1
	mov r5, r12, asr #1
	mov r12, r7, lsl #16
	mov r12, r12, lsr #24
	add r6, r3, r12
	add r6, r6, #1
	mov r8, r6, asr #1
	mov r6, r7, lsl #8
	mov r6, r6, lsr #24
	str r8, [sp, #36]
	add r8, r12, r6
	add r8, r8, #1
	mov r11, r8, asr #1
	add r8, sp, #28
	mov r7, r7, lsr #24
	stmia r8, {r7, r11}
	ldr r8, [sp, #36]
	add r7, r6, r7
	add r7, r7, #1
	orr r8, r5, r8, lsl #8
	orr r8, r8, r11, lsl #16
	mov r7, r7, asr #1
	orr r7, r8, r7, lsl #24
	str r7, [r0, #4]
	ldrb r7, [r0, #-1]
	ldr r8, [sp, #48]
	str r7, [sp, #24]
	add r7, r7, r9
	add r7, r7, r8, lsl #1
	add r8, r8, r10
	add r8, r8, r9, lsl #1
	add r9, r9, r1
	add r9, r9, r10, lsl #1
	add r10, r10, r2
	add r10, r10, r1, lsl #1
	add r1, r1, r3
	add r8, r8, #2
	add r7, r7, #2
	mov r7, r7, asr #2
	mov r8, r8, asr #2
	add r1, r1, r2, lsl #1
	add r9, r9, #2
	mov r9, r9, asr #2
	add r2, r2, r12
	orr r11, r7, r8, lsl #8
	add r10, r10, #2
	mov r10, r10, asr #2
	orr r11, r11, r9, lsl #16
	add r2, r2, r3, lsl #1
	add r2, r2, #2
	orr r11, r11, r10, lsl #24
	str r11, [r0, #256]!
	mov r2, r2, asr #2
	str r2, [sp, #20]
	add r2, r3, r6
	add r2, r2, r12, lsl #1
	add r2, r2, #2
	mov r2, r2, asr #2
	str r2, [sp, #16]
	ldr r2, [sp, #28]
	add r1, r1, #2
	add r2, r12, r2
	add r2, r2, r6, lsl #1
	add r2, r2, #2
	mov r3, r2, asr #2
	ldr r2, [sp, #20]
	mov r1, r1, asr #2
	orr r12, r1, r2, lsl #8
	ldr r2, [sp, #16]
	orr r6, r10, r1, lsl #8
	orr r2, r12, r2, lsl #16
	orr r2, r2, r3, lsl #24
	str r2, [r0, #4]
	ldrb r2, [r0, #-1]
	ldr r3, [sp, #48]
	str r2, [sp, #12]
	add r2, r2, r3
	ldr r3, [sp, #24]
	add r2, r2, r3, lsl #1
	add r2, r2, #2
	mov r2, r2, asr #2
	ldr r3, [sp, #44]
	str r2, [sp, #8]
	orr r2, r2, r3, lsl #8
	ldr r3, [sp, #40]
	orr r2, r2, r3, lsl #16
	orr r2, r2, lr, lsl #24
	str r2, [r0, #256]!
	ldr r3, [sp, #36]
	orr r2, r4, r5, lsl #8
	ldr r11, [sp, #32]
	orr r2, r2, r3, lsl #16
	orr r2, r2, r11, lsl #24
	str r2, [r0, #4]
	ldrb r3, [r0, #-1]
	ldr r2, [sp, #24]
	add r12, r3, r2
	ldr r2, [sp, #12]
	add r2, r12, r2, lsl #1
	add r2, r2, #2
	mov r12, r2, asr #2
	orr r2, r12, r7, lsl #8
	orr r2, r2, r8, lsl #16
	orr r2, r2, r9, lsl #24
	str r2, [r0, #256]!
	ldr r2, [sp, #20]
	orr r6, r6, r2, lsl #16
	ldr r2, [sp, #16]
	orr r2, r6, r2, lsl #24
	str r2, [r0, #4]
	ldrb r6, [r0, #-1]
	ldr r2, [sp, #12]
	ldr r11, [sp, #8]
	add r2, r6, r2
	add r2, r2, r3, lsl #1
	add r2, r2, #2
	mov r2, r2, asr #2
	str r2, [sp, #4]
	orr r2, r2, r11, lsl #8
	ldr r11, [sp, #44]
	orr r2, r2, r11, lsl #16
	ldr r11, [sp, #40]
	orr r2, r2, r11, lsl #24
	str r2, [r0, #256]!
	orr r2, lr, r4, lsl #8
	ldr r11, [sp, #36]
	orr r2, r2, r5, lsl #16
	orr r2, r2, r11, lsl #24
	str r2, [r0, #4]
	ldrb r11, [r0, #-1]
	add r2, r11, r3
	add r2, r2, r6, lsl #1
	add r2, r2, #2
	mov r2, r2, asr #2
	str r2, [sp]
	orr r2, r2, r12, lsl #8
	orr r2, r2, r7, lsl #16
	orr r2, r2, r8, lsl #24
	str r2, [r0, #256]!
	orr r2, r9, r10, lsl #8
	orr r3, r2, r1, lsl #16
	ldr r2, [sp, #20]
	orr r2, r3, r2, lsl #24
	str r2, [r0, #4]
	ldrb r2, [r0, #-1]
	add r3, r2, r6
	add r3, r3, r11, lsl #1
	add r3, r3, #2
	ldr r6, [sp, #4]
	mov r3, r3, asr #2
	orr r3, r3, r6, lsl #8
	ldr r6, [sp, #8]
	orr r3, r3, r6, lsl #16
	ldr r6, [sp, #44]
	orr r3, r3, r6, lsl #24
	str r3, [r0, #256]!
	ldr r3, [sp, #40]
	orr r3, r3, lr, lsl #8
	orr r3, r3, r4, lsl #16
	orr r3, r3, r5, lsl #24
	str r3, [r0, #4]
	ldrb r3, [r0, #-1]
	add r3, r3, r11
	add r2, r3, r2, lsl #1
	add r2, r2, #2
	mov r2, r2, asr #2
	ldr r3, [sp]
	orr r2, r2, r3, lsl #8
	orr r2, r2, r12, lsl #16
	orr r2, r2, r7, lsl #24
	add r0, r0, #256
	str r2, [r0]
	orr r2, r8, r9, lsl #8
	orr r2, r2, r10, lsl #16
	orr r1, r2, r1, lsl #24
	str r1, [r0, #4]
	add sp, sp, #52
	sub r11, r0, #1792
	ldmfd sp!, {r0, r1, r2, r3, r10, r12, pc}

; .Lfill8_mode7(r11): mode 7 of an 8x8 block: as mode 5 from the same pixels, in a third pattern.
; Not compiled: takes the block in r11 and writes r4-r9 without saving them.
.Lfill8_mode7:
	stmfd sp!, {r0, r1, r2, r3, r10, r12, lr}
	sub sp, sp, #4
	ldr r6, [r11, #-256]
	ldrb r5, [r11, #-1]
	ldrb r4, [r11, #-257]
	and r3, r6, #255
	mov r2, r6, lsl #16
	mov r12, r2, lsr #24
	add r2, r4, r12
	add r1, r5, r3
	add r2, r2, r3, lsl #1
	mov lr, r6, lsl #8
	mov lr, lr, lsr #24
	add r3, r3, lr
	add r3, r3, r12, lsl #1
	mov r6, r6, lsr #24
	add r1, r1, r4, lsl #1
	add r1, r1, #2
	add r12, r12, r6
	add r2, r2, #2
	mov r2, r2, asr #2
	add r12, r12, lr, lsl #1
	mov r1, r1, asr #2
	add r3, r3, #2
	mov r3, r3, asr #2
	orr r8, r1, r2, lsl #8
	add r12, r12, #2
	mov r12, r12, asr #2
	orr r8, r8, r3, lsl #16
	orr r8, r8, r12, lsl #24
	str r8, [sp]
	str r8, [r11]
	sub r7, r11, #256
	ldr r7, [r7, #4]
	orr r0, r3, r12, lsl #8
	and r8, r7, #255
	mov r9, r7, lsl #16
	mov r9, r9, lsr #24
	add lr, lr, r8
	add lr, lr, r6, lsl #1
	mov r10, r7, lsl #8
	mov r10, r10, lsr #24
	add r6, r6, r9
	add r6, r6, r8, lsl #1
	add r8, r8, r10
	add r7, r9, r7, lsr #24
	add lr, lr, #2
	mov lr, lr, asr #2
	add r7, r7, r10, lsl #1
	add r8, r8, r9, lsl #1
	add r6, r6, #2
	mov r6, r6, asr #2
	add r8, r8, #2
	mov r8, r8, asr #2
	orr r9, lr, r6, lsl #8
	add r7, r7, #2
	mov r7, r7, asr #2
	orr r9, r9, r8, lsl #16
	orr r7, r9, r7, lsl #24
	str r7, [r11, #4]
	ldrb r7, [r11, #255]
	orr r10, r12, lr, lsl #8
	orr r10, r10, r6, lsl #16
	add r4, r7, r4
	add r4, r4, r5, lsl #1
	add r4, r4, #2
	mov r4, r4, asr #2
	orr r9, r4, r1, lsl #8
	orr r9, r9, r2, lsl #16
	orr r8, r10, r8, lsl #24
	str r8, [r11, #260]
	orr r9, r9, r3, lsl #24
	str r9, [r11, #256]!
	ldrb r8, [r11, #255]
	orr r0, r0, lr, lsl #16
	orr r6, r0, r6, lsl #24
	add r5, r8, r5
	add r5, r5, r7, lsl #1
	add r5, r5, #2
	mov r5, r5, asr #2
	orr r10, r5, r4, lsl #8
	orr r10, r10, r1, lsl #16
	orr r10, r10, r2, lsl #24
	str r6, [r11, #260]
	str r10, [r11, #256]!
	ldrb r6, [r11, #255]
	orr r2, r2, r3, lsl #8
	orr r2, r2, r12, lsl #16
	add r7, r6, r7
	add r7, r7, r8, lsl #1
	add r7, r7, #2
	mov r7, r7, asr #2
	orr r0, r7, r5, lsl #8
	orr r0, r0, r4, lsl #16
	orr r1, r0, r1, lsl #24
	orr r2, r2, lr, lsl #24
	add r11, r11, #256
	stmia r11, {r1, r2}
	ldrb r2, [r11, #255]
	add r3, r2, r8
	add r3, r3, r6, lsl #1
	add r3, r3, #2
	mov r3, r3, asr #2
	orr r12, r3, r7, lsl #8
	orr r12, r12, r5, lsl #16
	orr r12, r12, r4, lsl #24
	str r12, [r11, #256]!
	ldr r8, [sp]
	str r8, [r11, #4]
	ldrb r12, [r11, #255]
	add lr, r12, r6
	add lr, lr, r2, lsl #1
	add lr, lr, #2
	mov lr, lr, asr #2
	orr r4, lr, r3, lsl #8
	orr r4, r4, r7, lsl #16
	orr r4, r4, r5, lsl #24
	add r11, r11, #256
	stmia r11, {r4, r9}
	ldrb r4, [r11, #255]
	add r11, r11, #256
	add r2, r4, r2
	add r2, r2, r12, lsl #1
	add r2, r2, #2
	mov r2, r2, asr #2
	orr r5, r2, lr, lsl #8
	orr r5, r5, r3, lsl #16
	orr r5, r5, r7, lsl #24
	stmia r11, {r5, r10}
	ldrb r5, [r11, #255]
	add r12, r5, r12
	add r12, r12, r4, lsl #1
	add r12, r12, #2
	mov r12, r12, asr #2
	orr r2, r12, r2, lsl #8
	orr r2, r2, lr, lsl #16
	orr r2, r2, r3, lsl #24
	str r2, [r11, #256]
	str r1, [r11, #260]
	sub r11, r11, #1536
	add sp, sp, #4
	ldmfd sp!, {r0, r1, r2, r3, r10, r12, pc}

; .Lfill8_mode8(r11): mode 8 of an 8x8 block: fills the block from the row above and the pixels after it, with the
; averages of mode 4.
; Not compiled: takes the block in r11 and writes r4-r9 without saving them.
.Lfill8_mode8:
	stmfd sp!, {r0, r1, r2, r3, r10, r12, lr}
	mov r0, r11
	ldr r2, [r0, #-256]
	sub sp, sp, #48
	mov r1, r2, lsl #16
	mov r11, r1, lsr #24
	and r10, r2, #255
	add r1, r10, r11
	add r1, r1, #1
	mov r12, r1, asr #1
	mov r1, r2, lsl #8
	mov r1, r1, lsr #24
	add lr, r11, r1
	add lr, lr, #1
	str r10, [sp, #44]
	mov r10, lr, asr #1
	mov r2, r2, lsr #24
	add lr, r1, r2
	add lr, lr, #1
	str r11, [sp, #40]
	mov r11, lr, asr #1
	sub r9, r0, #256
	str r11, [sp, #32]
	str r10, [sp, #36]
	ldr r4, [r9, #4]
	and r3, r4, #255
	add lr, r2, r3
	ldr r10, [sp, #36]
	add lr, lr, #1
	mov r5, lr, asr #1
	orr r12, r12, r10, lsl #8
	orr r12, r12, r11, lsl #16
	orr r12, r12, r5, lsl #24
	str r5, [sp, #28]
	str r12, [r0]
	mov r12, r4, lsl #16
	mov r12, r12, lsr #24
	add lr, r3, r12
	add lr, lr, #1
	mov r8, lr, asr #1
	mov lr, r4, lsl #8
	mov lr, lr, lsr #24
	add r5, r12, lr
	add r5, r5, #1
	mov r6, r5, asr #1
	mov r4, r4, lsr #24
	str r8, [sp, #24]
	ldr r8, [r9, #8]
	add r5, lr, r4
	add r5, r5, #1
	mov r7, r5, asr #1
	and r5, r8, #255
	ldr r10, [sp, #24]
	add r9, r4, r5
	add r9, r9, #1
	orr r10, r10, r6, lsl #8
	orr r10, r10, r7, lsl #16
	mov r9, r9, asr #1
	orr r10, r10, r9, lsl #24
	str r10, [r0, #4]
	ldr r10, [sp, #44]
	ldr r11, [sp, #40]
	add r10, r10, r1
	add r10, r10, r11, lsl #1
	add r10, r10, #2
	mov r10, r10, asr #2
	str r10, [sp, #20]
	add r10, r11, r2
	add r10, r10, r1, lsl #1
	add r1, r1, r3
	add r1, r1, r2, lsl #1
	add r1, r1, #2
	add r10, r10, #2
	mov r10, r10, asr #2
	mov r1, r1, asr #2
	add r11, sp, #12
	stmia r11, {r1, r10}
	add r1, r2, r12
	add r10, sp, #16
	ldmia r10, {r2, r10}
	add r1, r1, r3, lsl #1
	orr r2, r10, r2, lsl #8
	ldr r10, [sp, #12]
	add r1, r1, #2
	mov r1, r1, asr #2
	orr r2, r2, r10, lsl #16
	orr r2, r2, r1, lsl #24
	str r2, [r0, #256]!
	add r2, r3, lr
	add r3, r12, r4
	add r2, r2, r12, lsl #1
	add r3, r3, lr, lsl #1
	add r12, lr, r5
	add r12, r12, r4, lsl #1
	add r12, r12, #2
	mov lr, r12, asr #2
	mov r12, r8, lsl #16
	mov r12, r12, lsr #24
	add r4, r4, r12
	add r3, r3, #2
	add r2, r2, #2
	mov r2, r2, asr #2
	mov r3, r3, asr #2
	add r4, r4, r5, lsl #1
	add r4, r4, #2
	orr r10, r2, r3, lsl #8
	orr r10, r10, lr, lsl #16
	mov r4, r4, asr #2
	orr r10, r10, r4, lsl #24
	str r10, [r0, #4]
	ldr r10, [sp, #36]
	ldr r11, [sp, #32]
	orr r10, r10, r11, lsl #8
	ldr r11, [sp, #28]
	orr r10, r10, r11, lsl #16
	ldr r11, [sp, #24]
	orr r10, r10, r11, lsl #24
	str r10, [r0, #256]!
	add r10, r5, r12
	add r10, r10, #1
	mov r11, r10, asr #1
	orr r10, r6, r7, lsl #8
	orr r10, r10, r9, lsl #16
	orr r10, r10, r11, lsl #24
	str r11, [sp, #8]
	str r10, [r0, #4]
	ldr r10, [sp, #16]
	ldr r11, [sp, #12]
	orr r10, r10, r11, lsl #8
	orr r10, r10, r1, lsl #16
	orr r10, r10, r2, lsl #24
	str r10, [r0, #256]!
	mov r10, r8, lsl #8
	mov r10, r10, lsr #24
	add r5, r5, r10
	add r5, r5, r12, lsl #1
	add r5, r5, #2
	mov r11, r5, asr #2
	orr r5, r3, lr, lsl #8
	orr r5, r5, r4, lsl #16
	orr r5, r5, r11, lsl #24
	str r11, [sp, #4]
	str r5, [r0, #4]
	add r11, sp, #28
	ldmia r11, {r5, r11}
	orr r5, r11, r5, lsl #8
	ldr r11, [sp, #24]
	orr r5, r5, r11, lsl #16
	orr r5, r5, r6, lsl #24
	str r5, [r0, #256]!
	add r5, r12, r10
	add r5, r5, #1
	mov r11, r5, asr #1
	str r11, [sp]
	ldr r11, [sp, #8]
	orr r5, r7, r9, lsl #8
	orr r5, r5, r11, lsl #16
	ldr r11, [sp]
	orr r5, r5, r11, lsl #24
	str r5, [r0, #4]
	ldr r11, [sp, #12]
	orr r5, r11, r1, lsl #8
	orr r5, r5, r2, lsl #16
	orr r5, r5, r3, lsl #24
	str r5, [r0, #256]!
	mov r5, r8, lsr #24
	add r12, r12, r5
	ldr r11, [sp, #4]
	add r12, r12, r10, lsl #1
	orr r8, lr, r4, lsl #8
	orr r8, r8, r11, lsl #16
	add r12, r12, #2
	mov r12, r12, asr #2
	orr r8, r8, r12, lsl #24
	str r8, [r0, #4]
	add r11, sp, #24
	ldmia r11, {r8, r11}
	orr r1, r1, r2, lsl #8
	orr r8, r11, r8, lsl #8
	orr r6, r8, r6, lsl #16
	orr r6, r6, r7, lsl #24
	str r6, [r0, #256]!
	ldr r11, [sp, #8]
	add r6, r10, r5
	orr r7, r9, r11, lsl #8
	ldr r11, [sp]
	add r6, r6, #1
	orr r1, r1, r3, lsl #16
	orr r1, r1, lr, lsl #24
	mov r6, r6, asr #1
	orr r7, r7, r11, lsl #16
	orr r6, r7, r6, lsl #24
	str r1, [r0, #256]
	str r6, [r0, #4]
	sub r11, r0, #1792
	ldrb r1, [r11, #12]
	ldr r11, [sp, #4]
	add r1, r10, r1
	add r1, r1, r5, lsl #1
	add r1, r1, #2
	mov r1, r1, asr #2
	orr r2, r4, r11, lsl #8
	orr r2, r2, r12, lsl #16
	orr r1, r2, r1, lsl #24
	str r1, [r0, #260]
	add sp, sp, #48
	sub r11, r0, #1536
	ldmfd sp!, {r0, r1, r2, r3, r10, r12, pc}

; .Lfill4_mode0(r11): mode 0 of a 4x4 block: copies the row above into each row.
; Not compiled: takes the block in r11 and writes r4 without saving it.
.Lfill4_mode0:
	ldr r4, [r11, #-256]
	str r4, [r11], #256
	str r4, [r11], #256
	str r4, [r11], #256
	str r4, [r11], #256
	sub r11, r11, #1024
	mov pc, lr

; .Lfill4_mode1(r11): mode 1 of a 4x4 block: fills each row with the pixel to its left.
; Not compiled: takes the block in r11 and writes r6 without saving it.
.Lfill4_mode1:
	ldrb r6, [r11, #-1]
	orr r6, r6, r6, lsl #8
	orr r6, r6, r6, lsl #16
	str r6, [r11], #256
	ldrb r6, [r11, #-1]
	orr r6, r6, r6, lsl #8
	orr r6, r6, r6, lsl #16
	str r6, [r11], #256
	ldrb r6, [r11, #-1]
	orr r6, r6, r6, lsl #8
	orr r6, r6, r6, lsl #16
	str r6, [r11], #256
	ldrb r6, [r11, #-1]
	orr r6, r6, r6, lsl #8
	orr r6, r6, r6, lsl #16
	str r6, [r11], #256
	sub r11, r11, #1024
	mov pc, lr

; .Lfill4_mode2(r11): mode 2 of a 4x4 block: as .Lfill16_mode2 for a 4x4 block.
; Not compiled: takes the block in r11, keeps r0-r3 by pushing them and writes r4-r9 without saving them.
.Lfill4_mode2:
	stmfd sp!, {r10, lr}
	bl .Lread_signed
	stmfd sp!, {r0, r1, r2, r3}
	ldr r0, [r11, #-256]
	add lr, r11, #768
	ldrb r4, [lr, #-1]
	mov r10, r0, lsr #24
	add r5, r4, r10
	add r5, r5, #1
	mov r5, r5, asr #1
	add r5, r5, r6, lsl #1
	sub r6, r5, r4
	mov r4, r4, lsl #2
	sub sp, sp, #32
	mov lr, sp
	mov r2, #255
	add r4, r4, r6
	and r7, r2, r0
	sub r8, r4, r7, lsl #2
	mov r7, r7, lsl #4
	add r4, r4, r6
	and r9, r2, r0, lsr #8
	sub r12, r4, r9, lsl #2
	mov r9, r9, lsl #4
	stmia lr!, {r7, r8, r9, r12}
	add r4, r4, r6
	and r7, r2, r0, lsr #16
	sub r8, r4, r7, lsl #2
	mov r7, r7, lsl #4
	add r4, r4, r6
	and r9, r2, r0, lsr #24
	sub r12, r4, r9, lsl #2
	mov r9, r9, lsl #4
	stmia lr!, {r7, r8, r9, r12}
	sub r9, r5, r10
	mov r10, r10, lsl #2
	mov lr, #4
.Lfill4_mode2_row:
	add r10, r10, r9
	ldrb r8, [r11, #-1]
	sub r7, r10, r8, lsl #2
	mov r8, r8, lsl #4
	ldmia sp, {r0, r1, r2, r3, r4, r5, r6, r12}
	add r0, r0, r1
	add r2, r2, r3
	add r4, r4, r5
	add r6, r6, r12
	str r0, [sp]
	str r2, [sp, #8]
	str r4, [sp, #16]
	str r6, [sp, #24]
	add r8, r8, r7
	add r5, r0, r8
	add r5, r5, #16
	mov r5, r5, asr #5
	add r8, r8, r7
	add r12, r2, r8
	add r12, r12, #16
	mov r12, r12, asr #5
	orr r5, r5, r12, lsl #8
	add r8, r8, r7
	add r12, r4, r8
	add r12, r12, #16
	mov r12, r12, asr #5
	orr r5, r5, r12, lsl #16
	add r8, r8, r7
	add r12, r6, r8
	add r12, r12, #16
	mov r12, r12, asr #5
	orr r5, r5, r12, lsl #24
	str r5, [r11], #256
	subs lr, lr, #1
	bne .Lfill4_mode2_row
	add sp, sp, #32
	sub r11, r11, #1024
	ldmfd sp!, {r0, r1, r2, r3, r10, pc}

; .Lfill4_average_both(r11): fills the 4x4 block with the rounded average of the 4 pixels above and the 4 to the
; left.
; Not compiled: reached only through .Lfill4_average_cases, which .Lfill4_mode3 addresses with `sub r5, pc`;
; writes r6 without saving it.
.Lfill4_average_both:
	mov r6, #0
	ldr r4, [r11, #-256]
	add r6, r6, r4, lsr #24
	mov r4, r4, lsl #8
	add r6, r6, r4, lsr #24
	mov r4, r4, lsl #8
	add r6, r6, r4, lsr #24
	mov r4, r4, lsl #8
	add r6, r6, r4, lsr #24
	sub r11, r11, #1
	ldrb r4, [r11], #256
	add r6, r6, r4
	ldrb r4, [r11], #256
	add r6, r6, r4
	ldrb r4, [r11], #256
	add r6, r6, r4
	ldrb r4, [r11], #1
	add r6, r6, r4
	add r6, r6, #4
	mov r6, r6, asr #3
	orr r6, r6, r6, lsl #8
	orr r6, r6, r6, lsl #16
	str r6, [r11], #-256
	str r6, [r11], #-256
	str r6, [r11], #-256
	str r6, [r11]
	mov pc, lr

; .Lfill4_average_left(r11): fills the 4x4 block with the rounded average of the 4 pixels to the left.
; Not compiled: reached only through .Lfill4_average_cases, which .Lfill4_mode3 addresses with `sub r5, pc`;
; writes r6 without saving it.
.Lfill4_average_left:
	mov r6, #0
	sub r11, r11, #1
	ldrb r4, [r11], #256
	add r6, r6, r4
	ldrb r4, [r11], #256
	add r6, r6, r4
	ldrb r4, [r11], #256
	add r6, r6, r4
	ldrb r4, [r11], #1
	add r6, r6, r4
	add r6, r6, #2
	mov r6, r6, asr #2
	orr r6, r6, r6, lsl #8
	orr r6, r6, r6, lsl #16
	str r6, [r11], #-256
	str r6, [r11], #-256
	str r6, [r11], #-256
	str r6, [r11]
	mov pc, lr

; .Lfill4_average_above(r11): fills the 4x4 block with the rounded average of the 4 pixels above.
; Not compiled: reached only through .Lfill4_average_cases, which .Lfill4_mode3 addresses with `sub r5, pc`;
; writes r6 without saving it.
.Lfill4_average_above:
	mov r6, #0
	ldr r4, [r11, #-256]
	add r6, r6, r4, lsr #24
	mov r4, r4, lsl #8
	add r6, r6, r4, lsr #24
	mov r4, r4, lsl #8
	add r6, r6, r4, lsr #24
	mov r4, r4, lsl #8
	add r6, r6, r4, lsr #24
	add r6, r6, #2
	mov r6, r6, asr #2
	orr r6, r6, r6, lsl #8
	orr r6, r6, r6, lsl #16
	str r6, [r11], #256
	str r6, [r11], #256
	str r6, [r11], #256
	str r6, [r11], #256
	sub r11, r11, #1024
	mov pc, lr

; .Lfill4_average_none(r11): fills the 4x4 block with 128.
; Not compiled: reached only through .Lfill4_average_cases, which .Lfill4_mode3 addresses with `sub r5, pc`;
; writes r6 without saving it.
.Lfill4_average_none:
	mov r6, #128
	orr r6, r6, r6, lsl #8
	orr r6, r6, r6, lsl #16
	str r6, [r11], #256
	str r6, [r11], #256
	str r6, [r11], #256
	str r6, [r11], #256
	sub r11, r11, #1024
	mov pc, lr

; The average fill of a 4x4 block by which neighbours are inside the picture, as for 8x8.
.Lfill4_average_cases:
	.word .Lfill4_average_none - .Lfill4_average_cases
	.word .Lfill4_average_above - .Lfill4_average_cases
	.word .Lfill4_average_left - .Lfill4_average_cases
	.word .Lfill4_average_both - .Lfill4_average_cases

; .Lfill4_mode3(r10, r11): mode 3 of a 4x4 block: fills the block with the average of its neighbours inside the
; picture: the row above unless the block is in the top row, the column to the left unless it is in the left column
; (by r11 - r10), 128 when there are none.
; Not compiled: takes its arguments in r10 and r11 and jumps through a table it addresses with `sub r5, pc`.
.Lfill4_mode3:
	sub r5, pc, #(. + 8) - .Lfill4_average_cases
	mov r8, #0
	sub r6, r11, r10
	movs r7, r6, lsl #24
	addne r8, r8, #8
	cmp r6, #256
	addge r8, r8, #4
	ldr r6, [r5, r8]
	add pc, r5, r6

; .Lfill4_mode4(r11): mode 4 of a 4x4 block: fills the block from the column to the left only, with
; the averages (a + b + 1) / 2 and (a + 2b + c + 2) / 4 of neighbouring pixels.
; Not compiled: takes the block in r11 and writes r4-r8 without saving them.
.Lfill4_mode4:
	ldrb r5, [r11, #-1]
	ldrb r6, [r11, #255]
	add r4, r5, r6
	add r4, r4, #1
	mov r4, r4, asr #1
	ldrb r7, [r11, #511]!
	add r5, r5, r6, lsl #1
	add r5, r5, r7
	add r5, r5, #2
	mov r5, r5, asr #2
	orr r4, r4, r5, lsl #8
	add r5, r6, r7
	add r5, r5, #1
	mov r5, r5, asr #1
	orr r4, r4, r5, lsl #16
	ldrb r8, [r11, #256]!
	add r6, r6, r7, lsl #1
	add r6, r6, r8
	add r6, r6, #2
	mov r6, r6, asr #2
	orr r4, r4, r6, lsl #24
	orr r5, r5, r6, lsl #8
	add r6, r7, r8
	add r6, r6, #1
	mov r6, r6, asr #1
	orr r5, r5, r6, lsl #16
	add r7, r7, r8, lsl #1
	add r7, r7, r8
	add r7, r7, #2
	mov r7, r7, asr #2
	orr r5, r5, r7, lsl #24
	orr r6, r6, r7, lsl #8
	orr r8, r8, r8, lsl #8
	orr r6, r6, r8, lsl #16
	orr r8, r8, r8, lsl #16
	str r8, [r11, #1]!
	str r6, [r11, #-256]!
	str r5, [r11, #-256]!
	str r4, [r11, #-256]!
	mov pc, lr

; .Lfill4_mode5(r11): mode 5 of a 4x4 block: fills the block from the row above, the pixel above to the left and the
; column to the left, with the averages of mode 4.
; Not compiled: takes the block in r11 and writes r4-r9 without saving them.
.Lfill4_mode5:
	stmfd sp!, {r12, lr}
	ldrb r8, [r11, #-257]
	ldrb r7, [r11, #-1]
	ldr r9, [r11, #-256]
	add r12, r8, r7
	add r12, r12, #1
	mov lr, r12, asr #1
	and r12, r9, #255
	mov r5, r9, lsl #16
	mov r5, r5, lsr #24
	add r6, r8, r12, lsl #1
	add r4, r7, r8, lsl #1
	add r4, r4, r12
	add r12, r12, r5, lsl #1
	mov r9, r9, lsl #8
	add r9, r12, r9, lsr #24
	add r4, r4, #2
	add r6, r6, r5
	add r6, r6, #2
	mov r4, r4, asr #2
	orr r12, lr, r4, lsl #8
	mov r6, r6, asr #2
	add r9, r9, #2
	mov r9, r9, asr #2
	orr r12, r12, r6, lsl #16
	orr r9, r12, r9, lsl #24
	str r9, [r11]
	ldrb r9, [r11, #255]
	add r8, r8, r7, lsl #1
	add r8, r8, r9
	add r12, r7, r9
	add r12, r12, #1
	add r8, r8, #2
	mov r8, r8, asr #2
	mov r12, r12, asr #1
	orr r5, r12, r8, lsl #8
	orr lr, r5, lr, lsl #16
	orr lr, lr, r4, lsl #24
	str lr, [r11, #256]!
	ldrb lr, [r11, #255]
	add r7, r7, r9, lsl #1
	add r7, r7, lr
	add r4, r9, lr
	add r4, r4, #1
	add r7, r7, #2
	mov r7, r7, asr #2
	mov r4, r4, asr #1
	orr r5, r4, r7, lsl #8
	orr r12, r5, r12, lsl #16
	orr r8, r12, r8, lsl #24
	str r8, [r11, #256]!
	ldrb r8, [r11, #255]
	add r9, r9, lr, lsl #1
	add r12, lr, r8
	add r8, r9, r8
	add r8, r8, #2
	add r12, r12, #1
	mov r12, r12, asr #1
	mov r8, r8, asr #2
	orr r8, r12, r8, lsl #8
	orr r8, r8, r4, lsl #16
	orr r7, r8, r7, lsl #24
	str r7, [r11, #256]
	sub r11, r11, #512
	ldmfd sp!, {r12, pc}

; .Lfill4_mode6(r11): mode 6 of a 4x4 block: as mode 5 from the same pixels, in another pattern.
; Not compiled: takes the block in r11 and writes r4-r9 without saving them.
.Lfill4_mode6:
	stmfd sp!, {r1, r2, r3, r12, lr}
	ldr lr, [r11, #-256]
	ldrb r3, [r11, #-257]
	and r1, lr, #255
	mov r7, lr, lsr #24
	add r2, r3, r1
	add r2, r2, #1
	mov r4, r2, asr #1
	mov r2, lr, lsl #16
	mov r2, r2, lsr #24
	add r12, r1, r2
	add r12, r12, #1
	mov r5, r12, asr #1
	mov r12, lr, lsl #8
	mov r12, r12, lsr #24
	add r6, r2, r12
	add r6, r6, #1
	add lr, r12, r7
	add lr, lr, #1
	mov r6, r6, asr #1
	orr r8, r4, r5, lsl #8
	orr r8, r8, r6, lsl #16
	mov lr, lr, asr #1
	orr lr, r8, lr, lsl #24
	str lr, [r11]
	ldrb lr, [r11, #-1]
	add r9, r3, r1, lsl #1
	add r9, r9, r2
	add r8, lr, r3, lsl #1
	add r8, r8, r1
	add r1, r1, r2, lsl #1
	add r2, r2, r12, lsl #1
	add r1, r1, r12
	add r8, r8, #2
	add r9, r9, #2
	mov r9, r9, asr #2
	mov r8, r8, asr #2
	add r1, r1, #2
	add r2, r2, r7
	add r2, r2, #2
	mov r1, r1, asr #2
	orr r12, r8, r9, lsl #8
	orr r12, r12, r1, lsl #16
	mov r2, r2, asr #2
	orr r2, r12, r2, lsl #24
	str r2, [r11, #256]!
	ldrb r2, [r11, #-1]
	add r3, r3, lr, lsl #1
	add r3, r3, r2
	add r3, r3, #2
	mov r3, r3, asr #2
	orr r3, r3, r4, lsl #8
	orr r3, r3, r5, lsl #16
	orr r3, r3, r6, lsl #24
	str r3, [r11, #256]!
	ldrb r3, [r11, #-1]
	add r2, lr, r2, lsl #1
	add r2, r2, r3
	add r2, r2, #2
	mov r2, r2, asr #2
	orr r2, r2, r8, lsl #8
	orr r2, r2, r9, lsl #16
	orr r1, r2, r1, lsl #24
	str r1, [r11, #256]
	sub r11, r11, #512
	ldmfd sp!, {r1, r2, r3, r12, pc}

; .Lfill4_mode7(r11): mode 7 of a 4x4 block: as mode 5 from the same pixels, in a third pattern.
; Not compiled: takes the block in r11 and writes r4-r9 without saving them.
.Lfill4_mode7:
	stmfd sp!, {r12, lr}
	ldr r7, [r11, #-256]
	ldrb r12, [r11, #-257]
	and lr, r7, #255
	ldrb r9, [r11, #-1]
	mov r4, r7, lsl #16
	mov r4, r4, lsr #24
	add r5, r12, lr, lsl #1
	add r8, r9, r12, lsl #1
	add r8, r8, lr
	mov r6, r7, lsl #8
	mov r6, r6, lsr #24
	add lr, lr, r4, lsl #1
	add r5, r5, r4
	add r4, r4, r6, lsl #1
	add r7, r4, r7, lsr #24
	add r5, r5, #2
	add lr, lr, r6
	add r8, r8, #2
	mov r8, r8, asr #2
	add lr, lr, #2
	mov r5, r5, asr #2
	orr r4, r8, r5, lsl #8
	mov lr, lr, asr #2
	add r7, r7, #2
	mov r7, r7, asr #2
	orr r4, r4, lr, lsl #16
	orr r7, r4, r7, lsl #24
	str r7, [r11]
	ldrb r7, [r11, #255]
	add r4, r7, r9, lsl #1
	add r12, r4, r12
	add r12, r12, #2
	mov r12, r12, asr #2
	orr r4, r12, r8, lsl #8
	orr r4, r4, r5, lsl #16
	orr lr, r4, lr, lsl #24
	str lr, [r11, #256]!
	ldrb lr, [r11, #255]
	add r4, lr, r7, lsl #1
	add r9, r4, r9
	add r9, r9, #2
	mov r9, r9, asr #2
	orr r4, r9, r12, lsl #8
	orr r4, r4, r8, lsl #16
	orr r4, r4, r5, lsl #24
	str r4, [r11, #256]!
	ldrb r4, [r11, #255]
	add lr, r4, lr, lsl #1
	add r7, lr, r7
	add r7, r7, #2
	mov r7, r7, asr #2
	orr r7, r7, r9, lsl #8
	orr r7, r7, r12, lsl #16
	orr r7, r7, r8, lsl #24
	str r7, [r11, #256]
	sub r11, r11, #512
	ldmfd sp!, {r12, pc}

; .Lfill4_mode8(r11): mode 8 of a 4x4 block: fills the block from the row above and the pixels after it, with the
; averages of mode 4.
; Not compiled: takes the block in r11 and writes r4-r9 without saving them.
.Lfill4_mode8:
	stmfd sp!, {r2, r3, r10, lr}
	ldr r9, [r11, #-256]
	sub r2, r11, #256
	mov r3, r9, lsl #16
	mov r6, r3, lsr #24
	and r7, r9, #255
	add r3, r7, r6
	add r3, r3, #1
	mov r8, r3, asr #1
	mov r3, r9, lsl #8
	mov r12, r3, lsr #24
	add r3, r6, r12
	mov r9, r9, lsr #24
	add r3, r3, #1
	mov lr, r3, asr #1
	add r3, r12, r9
	add r3, r3, #1
	mov r4, r3, asr #1
	ldr r3, [r2, #4]
	add r7, r7, r6, lsl #1
	and r2, r3, #255
	add r5, r9, r2
	add r6, r6, r12, lsl #1
	add r7, r7, r12
	orr r8, r8, lr, lsl #8
	add r5, r5, #1
	mov r5, r5, asr #1
	orr r8, r8, r4, lsl #16
	orr r8, r8, r5, lsl #24
	add r12, r12, r9, lsl #1
	str r8, [r11]
	add r7, r7, #2
	mov r8, r7, asr #2
	add r12, r12, r2
	add r12, r12, #2
	add r6, r6, r9
	mov r7, r12, asr #2
	mov r12, r3, lsl #16
	mov r12, r12, lsr #24
	add r6, r6, #2
	add r9, r9, r2, lsl #1
	add r9, r9, r12
	mov r6, r6, asr #2
	orr r8, r8, r6, lsl #8
	add r9, r9, #2
	mov r9, r9, asr #2
	orr r8, r8, r7, lsl #16
	orr r8, r8, r9, lsl #24
	str r8, [r11, #256]!
	add r8, r2, r12
	add r2, r2, r12, lsl #1
	mov r3, r3, lsl #8
	add r2, r2, r3, lsr #24
	add r8, r8, #1
	orr lr, lr, r4, lsl #8
	orr lr, lr, r5, lsl #16
	mov r8, r8, asr #1
	add r2, r2, #2
	orr r3, r6, r7, lsl #8
	orr r9, r3, r9, lsl #16
	mov r2, r2, asr #2
	orr lr, lr, r8, lsl #24
	str lr, [r11, #256]!
	orr r9, r9, r2, lsl #24
	str r9, [r11, #256]
	sub r11, r11, #512
	ldmfd sp!, {r2, r3, r10, pc}

; The escape forms of .Lread_coefficients (below), after the code 0000011: a bit 0, then a code whose 5-bit value is
; raised by VideoCodeTable.mValue5Add (by the flag and the 6-bit value); bits 10, then a code whose 6-bit value is
; raised by mValue6Add (by the flag and the 5-bit value); bits 11, then the flag, a 6-bit count and a 12-bit signed
; value written out.
.Lread_coefficient_raise_size:
	movs r3, r3, lsl #8
	bcs .Lread_coefficient_raise_skip
	subs r2, r2, #8
	bllt .Lrefill
	mov r4, r3, lsr #20
	add r4, r11, r4, lsl #1
	ldrh r4, [r4]
	add r7, r11, #8192
	ldrb r7, [r7, r4, lsr #9]
	and r5, r4, #15
	mov r4, r4, lsr #4
	and r6, r4, #31
	add r6, r6, r7
	mov r4, r4, lsr #5
	movs r3, r3, lsl r5
	rsbcs r6, r6, #0
	subs r2, r2, r5
	bllt .Lrefill
	and r5, r4, #63
	mov r4, r4, lsr #6
	b .Lstore_coefficient
.Lread_coefficient_raise_skip:
	adds r3, r3, r3
	bcs .Lread_coefficient_literal
	subs r2, r2, #9
	bllt .Lrefill
	mov r4, r3, lsr #20
	add r4, r11, r4, lsl #1
	ldrh r4, [r4]
	and r5, r4, #15
	mov r4, r4, lsr #4
	and r6, r4, #31
	mov r4, r4, lsr #5
	and r8, r4, #63
	mov r4, r4, lsr #6
	add r7, r11, #8320
	add r7, r7, r6
	ldrb r7, [r7, r4, lsl #6]
	movs r3, r3, lsl r5
	rsbcs r6, r6, #0
	subs r2, r2, r5
	bllt .Lrefill
	add r5, r8, r7
	b .Lstore_coefficient
.Lread_coefficient_literal:
	subs r2, r2, #9
	bllt .Lrefill
	mov r4, r3, lsr #31
	mov r3, r3, lsl #1
	mov r5, r3, lsr #26
	mov r3, r3, lsl #6
	subs r2, r2, #7
	bllt .Lrefill
	mov r6, r3, asr #20
	mov r3, r3, lsl #12
	subs r2, r2, #12
	bllt .Lrefill
	b .Lstore_coefficient

; .Lread_coefficients(r12 the coefficient table of the block size): reads codes from the code table in use (state
; word 952) until one has its flag set. Each code gives in its 6-bit value how many coefficients to skip and in its
; 5-bit value the size of the next one (negative when the code's last bit is 1), which times its factor is stored at
; its position
; among the coefficients (state word 436). Returns r12 past the table word of the last coefficient.
; Not compiled: takes its argument in r12, keeps the stream in r1-r3, calls .Lrefill through bllt and writes r4-r8
; and r11 without saving them.
.Lread_coefficients:
	str lr, [sp, #-4]!
	ldr r11, [r0, #952]
.Lread_coefficient:
	mov r4, r3, lsr #25
	cmp r4, #3
	beq .Lread_coefficient_raise_size
	mov r4, r3, lsr #20
	add r4, r11, r4, lsl #1
	ldrh r4, [r4]
	and r5, r4, #15
	mov r4, r4, lsr #4
	and r6, r4, #31
	mov r4, r4, lsr #5
	movs r3, r3, lsl r5
	rsbcs r6, r6, #0
	subs r2, r2, r5
	bllt .Lrefill
	and r5, r4, #63
	mov r4, r4, lsr #6
.Lstore_coefficient:
	add r12, r12, r5, lsl #2
	ldr r8, [r12], #4
	and r5, r8, #255
	mov r7, r8, lsr #8
	smulbb r7, r6, r7
	add r8, r0, #436
	str r7, [r8, r5, lsl #2]
	tst r4, #1
	beq .Lread_coefficient
	ldr pc, [sp], #4

; .Ltransform8(r0, the block's address at sp + 20): adds the transform of the 64 coefficients to the 8x8 block: sums
; and differences along each row into the work area, then along each column, (x + 32) >> 6 added to each pixel
; through the clamp table (Ctx.mClampTable). Returns to the caller of .Ladd_coefficients8, popping the frame it pushed.
; Not compiled: pushes r0-r3, ends with an ldmfd of r0-r3, r10-r12 and pc that also pops its caller's frame, and
; writes r4-r9 without saving them.
.Ltransform8:
	stmfd sp!, {r0, r1, r2, r3}
	add lr, r0, #436
	add r11, lr, #256
	ldmia lr!, {r0, r1, r2, r3, r4, r5, r6, r7}
	add r0, r0, #32
	mov r12, #8
.Ltransform8_row:
	add r8, r0, r4
	sub r9, r0, r4
	add r0, r2, r6, asr #1
	rsb r4, r6, r2, asr #1
	add r2, r9, r4
	sub r4, r9, r4
	sub r6, r8, r0
	add r0, r8, r0
	add r8, r1, r7
	sub r8, r8, r3
	sub r8, r8, r3, asr #1
	sub r9, r7, r1
	add r9, r9, r5
	add r9, r9, r5, asr #1
	add r7, r7, r7, asr #1
	sub r7, r5, r7
	sub r7, r7, r3
	add r3, r3, r5
	add r3, r3, r1
	add r3, r3, r1, asr #1
	add r1, r7, r3, asr #2
	sub r7, r3, r7, asr #2
	add r3, r8, r9, asr #2
	rsb r5, r9, r8, asr #2
	add r0, r0, r7
	sub r7, r0, r7, lsl #1
	add r8, r2, r5
	sub r9, r2, r5
	add r2, r4, r3
	sub r5, r4, r3
	add r3, r6, r1
	sub r4, r6, r1
	mov r1, r8
	mov r6, r9
	str r7, [r11, #224]
	str r6, [r11, #192]
	str r5, [r11, #160]
	str r4, [r11, #128]
	str r3, [r11, #96]
	str r2, [r11, #64]
	str r1, [r11, #32]
	str r0, [r11], #4
	subs r12, r12, #1
	ldmneia lr!, {r0, r1, r2, r3, r4, r5, r6, r7}
	bne .Ltransform8_row
	sub r11, r11, #32
	ldr lr, [sp, #20]
	mov r12, #8
	ldr r8, [r11, #-624]
.Ltransform8_column:
	ldmia r11!, {r0, r1, r2, r3, r4, r5, r6, r7}
	add r9, r0, r4
	sub r10, r0, r4
	add r0, r2, r6, asr #1
	rsb r4, r6, r2, asr #1
	add r2, r10, r4
	sub r4, r10, r4
	sub r6, r9, r0
	add r0, r9, r0
	add r9, r1, r7
	sub r9, r9, r3
	sub r9, r9, r3, asr #1
	sub r10, r7, r1
	add r10, r10, r5
	add r10, r10, r5, asr #1
	add r7, r7, r7, asr #1
	sub r7, r5, r7
	sub r7, r7, r3
	add r3, r3, r5
	add r3, r3, r1
	add r3, r3, r1, asr #1
	add r1, r7, r3, asr #2
	sub r7, r3, r7, asr #2
	add r3, r9, r10, asr #2
	rsb r5, r10, r9, asr #2
	add r0, r0, r7
	sub r7, r0, r7, lsl #1
	add r9, r2, r5
	sub r10, r2, r5
	add r2, r4, r3
	sub r5, r4, r3
	add r3, r6, r1
	sub r4, r6, r1
	mov r1, r9
	mov r6, r10
	ldrb r9, [lr]
	ldrb r10, [lr, #1]
	add r9, r9, r0, asr #6
	ldrb r9, [r8, r9]
	ldrb r0, [lr, #2]
	add r10, r10, r1, asr #6
	ldrb r10, [r8, r10]
	strb r9, [lr]
	ldrb r1, [lr, #3]
	add r0, r0, r2, asr #6
	ldrb r0, [r8, r0]
	strb r10, [lr, #1]
	ldrb r2, [lr, #4]
	add r1, r1, r3, asr #6
	ldrb r1, [r8, r1]
	strb r0, [lr, #2]
	ldrb r3, [lr, #5]
	add r2, r2, r4, asr #6
	ldrb r2, [r8, r2]
	strb r1, [lr, #3]
	ldrb r4, [lr, #6]
	add r3, r3, r5, asr #6
	ldrb r3, [r8, r3]
	strb r2, [lr, #4]
	ldrb r5, [lr, #7]
	add r4, r4, r6, asr #6
	ldrb r4, [r8, r4]
	strb r3, [lr, #5]
	add r5, r5, r7, asr #6
	ldrb r5, [r8, r5]
	strb r4, [lr, #6]
	subs r12, r12, #1
	strb r5, [lr, #7]
	add lr, lr, #256
	bne .Ltransform8_column
	ldmfd sp!, {r0, r1, r2, r3, r10, r11, r12, pc}

; .Ltransform8_first10: as .Ltransform8 when only the first 10 coefficients can be other than 0 (all in the top left
; 4x4 corner): the row pass works on four rows of four.
; Not compiled: pushes r0-r3, ends with an ldmfd of r0-r3, r10-r12 and pc that also pops its caller's frame, and
; writes r4-r9 without saving them.
.Ltransform8_first10:
	stmfd sp!, {r0, r1, r2, r3}
	add lr, r0, #436
	add r11, lr, #256
	ldmia lr!, {r0, r1, r2, r3}
	add r0, r0, #32
	mov r12, #4
.Ltransform8_first10_row:
	add lr, lr, #16
	sub r4, r0, r2, asr #1
	sub r6, r0, r2
	add r9, r0, r2, asr #1
	add r0, r0, r2
	sub r8, r1, r3
	sub r8, r8, r3, asr #1
	add r7, r3, r1
	add r7, r7, r1, asr #1
	rsb r2, r3, #0
	add r5, r1, r8, asr #2
	rsb r3, r1, #0
	add r3, r8, r3, asr #2
	add r1, r2, r7, asr #2
	sub r7, r7, r2, asr #2
	add r0, r0, r7
	sub r7, r0, r7, lsl #1
	add r8, r9, r5
	sub r9, r9, r5
	add r2, r4, r3
	sub r5, r4, r3
	add r3, r6, r1
	sub r4, r6, r1
	mov r1, r8
	mov r6, r9
	str r7, [r11, #112]
	str r6, [r11, #96]
	str r5, [r11, #80]
	str r4, [r11, #64]
	str r3, [r11, #48]
	str r2, [r11, #32]
	str r1, [r11, #16]
	str r0, [r11], #4
	subs r12, r12, #1
	ldmneia lr!, {r0, r1, r2, r3}
	bne .Ltransform8_first10_row
	sub r11, r11, #16
	ldr lr, [sp, #20]
	mov r12, #8
	ldr r8, [r11, #-624]
.Ltransform8_first10_column:
	ldmia r11!, {r0, r1, r2, r3}
	sub r4, r0, r2, asr #1
	sub r6, r0, r2
	add r10, r0, r2, asr #1
	add r0, r0, r2
	sub r9, r1, r3
	sub r9, r9, r3, asr #1
	add r7, r3, r1
	add r7, r7, r1, asr #1
	rsb r2, r3, #0
	add r5, r1, r9, asr #2
	rsb r3, r1, #0
	add r3, r9, r3, asr #2
	add r1, r2, r7, asr #2
	sub r7, r7, r2, asr #2
	add r0, r0, r7
	sub r7, r0, r7, lsl #1
	add r9, r10, r5
	sub r10, r10, r5
	add r2, r4, r3
	sub r5, r4, r3
	add r3, r6, r1
	sub r4, r6, r1
	mov r1, r9
	mov r6, r10
	ldrb r9, [lr]
	ldrb r10, [lr, #1]
	add r9, r9, r0, asr #6
	ldrb r9, [r8, r9]
	ldrb r0, [lr, #2]
	add r10, r10, r1, asr #6
	ldrb r10, [r8, r10]
	strb r9, [lr]
	ldrb r1, [lr, #3]
	add r0, r0, r2, asr #6
	ldrb r0, [r8, r0]
	strb r10, [lr, #1]
	ldrb r2, [lr, #4]
	add r1, r1, r3, asr #6
	ldrb r1, [r8, r1]
	strb r0, [lr, #2]
	ldrb r3, [lr, #5]
	add r2, r2, r4, asr #6
	ldrb r2, [r8, r2]
	strb r1, [lr, #3]
	ldrb r4, [lr, #6]
	add r3, r3, r5, asr #6
	ldrb r3, [r8, r3]
	strb r2, [lr, #4]
	ldrb r5, [lr, #7]
	add r4, r4, r6, asr #6
	ldrb r4, [r8, r4]
	strb r3, [lr, #5]
	add r5, r5, r7, asr #6
	ldrb r5, [r8, r5]
	strb r4, [lr, #6]
	subs r12, r12, #1
	strb r5, [lr, #7]
	add lr, lr, #256
	bne .Ltransform8_first10_column
	ldmfd sp!, {r0, r1, r2, r3, r10, r11, r12, pc}

; .Ltransform8_first3: as .Ltransform8 when only the first 3 coefficients (positions 0, 1 and 8) can be other than 0.
; Not compiled: pushes r0-r3, ends with an ldmfd of r0-r3, r10-r12 and pc that also pops its caller's frame, and
; writes r4-r9 without saving them.
.Ltransform8_first3:
	stmfd sp!, {r0, r1, r2, r3}
	add lr, r0, #436
	ldmia lr, {r8, r9}
	ldr r10, [lr, #32]
	add r8, r8, #32
	add r7, r9, r9, asr #1
	mov r11, r7, asr #2
	rsb r3, r9, #0
	add r3, r9, r3, asr #2
	add r5, r9, r9, asr #2
	add r0, r8, r7
	sub r7, r8, r7
	add r1, r8, r5
	sub r6, r8, r5
	add r2, r8, r3
	sub r5, r8, r3
	add r3, r8, r11
	sub r4, r8, r11
	stmia lr, {r0, r1, r2, r3, r4, r5, r6, r7}
	add r7, r10, r10, asr #1
	mov r1, r7, asr #2
	rsb r3, r10, #0
	add r3, r10, r3, asr #2
	add r5, r10, r10, asr #2
	ldr r11, [sp, #20]
	mov r12, #8
	ldr r8, [lr, #-368]
.Ltransform8_first3_row:
	ldr r0, [lr], #4
	ldrb r9, [r11]
	ldrb r10, [r11, #1]
	add r2, r0, r7
	add r9, r9, r2, asr #6
	ldrb r9, [r8, r9]
	ldrb r4, [r11, #2]
	add r2, r0, r5
	add r10, r10, r2, asr #6
	ldrb r10, [r8, r10]
	strb r9, [r11]
	ldrb r6, [r11, #3]
	add r2, r0, r3
	add r4, r4, r2, asr #6
	ldrb r4, [r8, r4]
	strb r10, [r11, #1]
	ldrb r9, [r11, #4]
	add r2, r0, r1
	add r6, r6, r2, asr #6
	ldrb r6, [r8, r6]
	strb r4, [r11, #2]
	ldrb r10, [r11, #5]
	sub r2, r0, r1
	add r9, r9, r2, asr #6
	ldrb r9, [r8, r9]
	strb r6, [r11, #3]
	ldrb r4, [r11, #6]
	sub r2, r0, r3
	add r10, r10, r2, asr #6
	ldrb r10, [r8, r10]
	strb r9, [r11, #4]
	ldrb r6, [r11, #7]
	sub r2, r0, r5
	add r4, r4, r2, asr #6
	ldrb r4, [r8, r4]
	strb r10, [r11, #5]
	sub r2, r0, r7
	add r6, r6, r2, asr #6
	ldrb r6, [r8, r6]
	strb r4, [r11, #6]
	subs r12, r12, #1
	strb r6, [r11, #7]
	add r11, r11, #256
	bne .Ltransform8_first3_row
	ldmfd sp!, {r0, r1, r2, r3, r10, r11, r12, pc}

; .Ltransform8_first1: as .Ltransform8 when only the first coefficient can be other than 0: adds (c + 32) >> 6 to
; every pixel of the block.
; Not compiled: pushes r0-r3, ends with an ldmfd of r0-r3, r10-r12 and pc that also pops its caller's frame, and
; writes r4-r9 without saving them.
.Ltransform8_first1:
	stmfd sp!, {r0, r1, r2, r3}
	add lr, r0, #436
	ldr r9, [lr]
	add r9, r9, #32
	mov r9, r9, asr #6
	ldr lr, [sp, #20]
	mov r12, #8
	ldr r8, [r0, #68]
.Ltransform8_first1_row:
	ldrb r0, [lr]
	ldrb r1, [lr, #1]
	ldrb r2, [lr, #2]
	ldrb r3, [lr, #3]
	ldrb r4, [lr, #4]
	ldrb r5, [lr, #5]
	ldrb r6, [lr, #6]
	ldrb r7, [lr, #7]
	add r0, r0, r9
	add r1, r1, r9
	add r2, r2, r9
	add r3, r3, r9
	add r4, r4, r9
	add r5, r5, r9
	add r6, r6, r9
	add r7, r7, r9
	ldrb r0, [r8, r0]
	ldrb r1, [r8, r1]
	ldrb r2, [r8, r2]
	ldrb r3, [r8, r3]
	ldrb r4, [r8, r4]
	ldrb r5, [r8, r5]
	ldrb r6, [r8, r6]
	ldrb r7, [r8, r7]
	strb r7, [lr, #7]
	strb r6, [lr, #6]
	strb r5, [lr, #5]
	strb r4, [lr, #4]
	strb r3, [lr, #3]
	strb r2, [lr, #2]
	strb r1, [lr, #1]
	strb r0, [lr], #256
	subs r12, r12, #1
	bne .Ltransform8_first1_row
	ldmfd sp!, {r0, r1, r2, r3, r10, r11, r12, pc}

; .Ltransform4(r0, the block's address at sp + 20): as .Ltransform8 for the 16 coefficients of a 4x4 block. Returns
; to the caller of .Ladd_coefficients4, popping the frame it pushed.
; Not compiled: pushes r0-r3, ends with an ldmfd of r0-r3, r10-r12 and pc that also pops its caller's frame, and
; writes r4-r9 without saving them.
.Ltransform4:
	stmfd sp!, {r0, r1, r2, r3}
	add lr, r0, #436
	add r11, lr, #64
	ldmia lr!, {r0, r1, r2, r3}
	add r0, r0, #32
	mov r12, #4
.Ltransform4_row:
	add r0, r0, r2
	sub r2, r0, r2, lsl #1
	rsb r8, r3, r1, asr #1
	add r9, r1, r3, asr #1
	sub r3, r0, r9
	add r0, r0, r9
	add r1, r2, r8
	sub r2, r2, r8
	str r3, [r11, #48]
	str r2, [r11, #32]
	str r1, [r11, #16]
	str r0, [r11], #4
	subs r12, r12, #1
	ldmneia lr!, {r0, r1, r2, r3}
	bne .Ltransform4_row
	sub r11, r11, #16
	ldr lr, [sp, #20]
	mov r12, #4
	ldr r8, [r11, #-432]
.Ltransform4_column:
	ldmia r11!, {r0, r1, r2, r3}
	add r0, r0, r2
	sub r2, r0, r2, lsl #1
	rsb r9, r3, r1, asr #1
	add r10, r1, r3, asr #1
	sub r3, r0, r10
	add r0, r0, r10
	add r1, r2, r9
	sub r2, r2, r9
	ldrb r4, [lr]
	ldrb r5, [lr, #1]
	ldrb r6, [lr, #2]
	ldrb r7, [lr, #3]
	add r4, r4, r0, asr #6
	add r5, r5, r1, asr #6
	add r6, r6, r2, asr #6
	add r7, r7, r3, asr #6
	ldrb r4, [r8, r4]
	ldrb r5, [r8, r5]
	ldrb r6, [r8, r6]
	ldrb r7, [r8, r7]
	strb r7, [lr, #3]
	strb r6, [lr, #2]
	strb r5, [lr, #1]
	strb r4, [lr], #256
	subs r12, r12, #1
	bne .Ltransform4_column
	ldmfd sp!, {r0, r1, r2, r3, r10, r11, r12, pc}

; .Ltransform4_first1(r0, the block's address at sp + 4): as .Ltransform8_first1 for a 4x4 block.
; Not compiled: ends with an ldmfd of r10-r12 and pc that pops its caller's frame, and writes r4-r9 without saving
; them.
.Ltransform4_first1:
	add lr, r0, #436
	ldr r9, [lr]
	add r9, r9, #32
	mov r9, r9, asr #6
	ldr lr, [sp, #4]
	mov r12, #4
	ldr r8, [r0, #68]
.Ltransform4_first1_row:
	ldrb r4, [lr]
	ldrb r5, [lr, #1]
	ldrb r6, [lr, #2]
	ldrb r7, [lr, #3]
	add r4, r4, r9
	add r5, r5, r9
	add r6, r6, r9
	add r7, r7, r9
	ldrb r4, [r8, r4]
	ldrb r5, [r8, r5]
	ldrb r6, [r8, r6]
	ldrb r7, [r8, r7]
	strb r7, [lr, #3]
	strb r6, [lr, #2]
	strb r5, [lr, #1]
	strb r4, [lr], #256
	subs r12, r12, #1
	bne .Ltransform4_first1_row
	ldmfd sp!, {r10, r11, r12, pc}

; Factors of the coefficients of an 8x8 block in stream order, one row of 64 per scale modulo 6.
.Lfactors8:
	.byte 20, 19, 19, 25, 18, 25, 19, 24, 24, 19, 20, 18, 32, 18, 20, 19
	.byte 19, 24, 24, 19, 19, 25, 18, 25, 18, 25, 18, 25, 19, 24, 24, 19
	.byte 19, 24, 24, 19, 18, 32, 18, 20, 18, 32, 18, 24, 24, 19, 19, 24
	.byte 24, 18, 25, 18, 25, 18, 19, 24, 24, 19, 18, 32, 18, 24, 24, 18
	.byte 22, 21, 21, 28, 19, 28, 21, 26, 26, 21, 22, 19, 35, 19, 22, 21
	.byte 21, 26, 26, 21, 21, 28, 19, 28, 19, 28, 19, 28, 21, 26, 26, 21
	.byte 21, 26, 26, 21, 19, 35, 19, 22, 19, 35, 19, 26, 26, 21, 21, 26
	.byte 26, 19, 28, 19, 28, 19, 21, 26, 26, 21, 19, 35, 19, 26, 26, 19
	.byte 26, 24, 24, 33, 23, 33, 24, 31, 31, 24, 26, 23, 42, 23, 26, 24
	.byte 24, 31, 31, 24, 24, 33, 23, 33, 23, 33, 23, 33, 24, 31, 31, 24
	.byte 24, 31, 31, 24, 23, 42, 23, 26, 23, 42, 23, 31, 31, 24, 24, 31
	.byte 31, 23, 33, 23, 33, 23, 24, 31, 31, 24, 23, 42, 23, 31, 31, 23
	.byte 28, 26, 26, 35, 25, 35, 26, 33, 33, 26, 28, 25, 45, 25, 28, 26
	.byte 26, 33, 33, 26, 26, 35, 25, 35, 25, 35, 25, 35, 26, 33, 33, 26
	.byte 26, 33, 33, 26, 25, 45, 25, 28, 25, 45, 25, 33, 33, 26, 26, 33
	.byte 33, 25, 35, 25, 35, 25, 26, 33, 33, 26, 25, 45, 25, 33, 33, 25
	.byte 32, 30, 30, 40, 28, 40, 30, 38, 38, 30, 32, 28, 51, 28, 32, 30
	.byte 30, 38, 38, 30, 30, 40, 28, 40, 28, 40, 28, 40, 30, 38, 38, 30
	.byte 30, 38, 38, 30, 28, 51, 28, 32, 28, 51, 28, 38, 38, 30, 30, 38
	.byte 38, 28, 40, 28, 40, 28, 30, 38, 38, 30, 28, 51, 28, 38, 38, 28
	.byte 36, 34, 34, 46, 32, 46, 34, 43, 43, 34, 36, 32, 58, 32, 36, 34
	.byte 34, 43, 43, 34, 34, 46, 32, 46, 32, 46, 32, 46, 34, 43, 43, 34
	.byte 34, 43, 43, 34, 32, 58, 32, 36, 32, 58, 32, 43, 43, 34, 34, 43
	.byte 43, 32, 46, 32, 46, 32, 34, 43, 43, 34, 32, 58, 32, 43, 43, 32
; Position in an 8x8 block (row * 8 + column) of each coefficient in stream order.
.Lorder8:
	.byte 0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5
	.byte 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28
	.byte 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51
	.byte 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63
; Factors of the coefficients of a 4x4 block in stream order, one row of 16 per scale modulo 6.
.Lfactors4:
	.byte 10, 13, 13, 10, 16, 10, 13, 13, 13, 13, 16, 10, 16, 13, 13, 16
	.byte 11, 14, 14, 11, 18, 11, 14, 14, 14, 14, 18, 11, 18, 14, 14, 18
	.byte 13, 16, 16, 13, 20, 13, 16, 16, 16, 16, 20, 13, 20, 16, 16, 20
	.byte 14, 18, 18, 14, 23, 14, 18, 18, 18, 18, 23, 14, 23, 18, 18, 23
	.byte 16, 20, 20, 16, 25, 16, 20, 20, 20, 20, 25, 16, 25, 20, 20, 25
	.byte 18, 23, 23, 18, 29, 18, 23, 23, 23, 23, 29, 18, 29, 23, 23, 29
; Position in a 4x4 block (row * 4 + column) of each coefficient in stream order.
.Lorder4:
	.byte 0, 4, 1, 2, 5, 8, 12, 9, 6, 3, 7, 10, 13, 14, 11, 15
; Scale divided by 6, then scale modulo 6, for scales 0 to 53.
.Lscale_shifts:
	.byte 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 2
	.byte 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5
	.byte 6, 6, 6, 6, 6, 6, 7, 7, 7, 7, 7, 7, 8, 8, 8, 8, 8, 8
.Lscale_rows:
	.byte 0, 1, 2, 3, 4, 5, 0, 1, 2, 3, 4, 5, 0, 1, 2, 3, 4, 5
	.byte 0, 1, 2, 3, 4, 5, 0, 1, 2, 3, 4, 5, 0, 1, 2, 3, 4, 5
	.byte 0, 1, 2, 3, 4, 5, 0, 1, 2, 3, 4, 5, 0, 1, 2, 3, 4, 5

; .Lset_scale(r4 the coefficient scale, 0-53): stores it (Ctx.mCoefficientScale) and builds the coefficient tables of 4x4 and
; 8x8 blocks: for each coefficient in stream order its position, and its factor for the scale modulo 6 shifted left
; by 8 (6 for 8x8) plus the scale divided by 6. Then sets row 0 (columns 1-4) and column 0 (rows 1-4) of the mode
; grid to 9.
; Not compiled: takes its argument in r4 and writes r4-r11 without saving them.
.Lset_scale:
	str r4, [r0, #948]
	sub r5, pc, #(. + 8) - .Lscale_shifts
	ldrb r6, [r5, r4]
	add r6, r6, #8
	sub r5, pc, #(. + 8) - .Lscale_rows
	ldrb r5, [r5, r4]
	sub r4, pc, #(. + 8) - .Lfactors4
	add r4, r4, r5, lsl #4
	sub r7, pc, #(. + 8) - .Lorder4
	add r8, r0, #372
	mov r9, #16
.Lset_scale_table4:
	ldrb r10, [r4], #1
	ldrb r11, [r7], #1
	orr r11, r11, r10, lsl r6
	str r11, [r8], #4
	subs r9, r9, #1
	bne .Lset_scale_table4
	sub r6, r6, #2
	sub r4, pc, #(. + 8) - .Lfactors8
	add r4, r4, r5, lsl #6
	sub r7, pc, #(. + 8) - .Lorder8
	add r8, r0, #116
	mov r9, #64
.Lset_scale_table8:
	ldrb r10, [r4], #1
	ldrb r11, [r7], #1
	orr r11, r11, r10, lsl r6
	str r11, [r8], #4
	subs r9, r9, #1
	bne .Lset_scale_table8
	add r4, r0, #76
	mov r5, #9
	strb r5, [r4, #1]
	strb r5, [r4, #2]
	strb r5, [r4, #3]
	strb r5, [r4, #4]
	strb r5, [r4, #8]
	strb r5, [r4, #16]
	strb r5, [r4, #24]
	strb r5, [r4, #32]
	mov pc, lr

; .Lcopy16_align0(r0 source, r1 destination, r2 rows): copies r2 rows of 16 pixels from a source on a word boundary.
; Not compiled: reached only through .Lcopy16_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r4 and r7-r8 without saving them.
.Lcopy16_align0:
	ldmia r0, {r3, r4, r7, r8}
	add r0, r0, #256
	stmia r1, {r3, r4, r7, r8}
	add r1, r1, #256
	subs r2, r2, #1
	bne .Lcopy16_align0
	mov pc, lr

; .Lcopy16_align0_y(r0 source, r1 destination, r2 rows): averages each row with the one below, for r2 rows of 16
; pixels from a source on a word boundary.
; Not compiled: reached only through .Lcopy16_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r4 and r7-r10 without saving them.
.Lcopy16_align0_y:
	stmfd sp!, {r5, r6}
	ldr r12, .Lhalves16
	ldmia r0, {r3, r4, r5, r6}
	add r0, r0, #256
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	and r5, r12, r5, lsr #1
	and r6, r12, r6, lsr #1
.Lcopy16_align0_y_rows:
	ldmia r0, {r7, r8, r9, r10}
	add r0, r0, #256
	and r7, r12, r7, lsr #1
	and r8, r12, r8, lsr #1
	and r9, r12, r9, lsr #1
	and r10, r12, r10, lsr #1
	add r3, r3, r7
	add r4, r4, r8
	add r5, r5, r9
	add r6, r6, r10
	stmia r1, {r3, r4, r5, r6}
	add r1, r1, #256
	ldmia r0, {r3, r4, r5, r6}
	add r0, r0, #256
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	and r5, r12, r5, lsr #1
	and r6, r12, r6, lsr #1
	add r7, r7, r3
	add r8, r8, r4
	add r9, r9, r5
	add r10, r10, r6
	stmia r1, {r7, r8, r9, r10}
	add r1, r1, #256
	subs r2, r2, #2
	bne .Lcopy16_align0_y_rows
	ldmfd sp!, {r5, r6}
	mov pc, lr

; .Lcopy16_align0_x(r0 source, r1 destination, r2 rows): averages each pixel with the one to its right, for r2 rows
; of 16 pixels from a source on a word boundary.
; Not compiled: reached only through .Lcopy16_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r4 and r7-r9 without saving them.
.Lcopy16_align0_x:
	ldr r12, .Lhalves16
.Lcopy16_align0_x_row:
	ldmia r0, {r3, r4, r7, r8}
	ldrb r9, [r0, #16]
	add r0, r0, #256
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	and r7, r12, r7, lsr #1
	and r8, r12, r8, lsr #1
	and r9, r12, r9, lsr #1
	add r3, r3, r3, lsr #8
	add r3, r3, r4, lsl #24
	add r4, r4, r4, lsr #8
	add r4, r4, r7, lsl #24
	add r7, r7, r7, lsr #8
	add r7, r7, r8, lsl #24
	add r8, r8, r8, lsr #8
	add r8, r8, r9, lsl #24
	stmia r1, {r3, r4, r7, r8}
	add r1, r1, #256
	subs r2, r2, #1
	bne .Lcopy16_align0_x_row
	mov pc, lr

; .Lcopy16_align0_xy(r0 source, r1 destination, r2 rows): averages each pixel with the ones to its right, below and
; below to the right, for r2 rows of 16 pixels from a source on a word boundary.
; Not compiled: reached only through .Lcopy16_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r4 and r7-r10 without saving them.
.Lcopy16_align0_xy:
	stmfd sp!, {r5, r6, lr}
	ldr r12, .Lhalves16
	ldmia r0, {r3, r4, r5, r6}
	ldrb lr, [r0, #16]
	add r0, r0, #256
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	and r5, r12, r5, lsr #1
	and r6, r12, r6, lsr #1
	and lr, r12, lr, lsr #1
	add r3, r3, r3, lsr #8
	add r3, r3, r4, lsl #24
	add r4, r4, r4, lsr #8
	add r4, r4, r5, lsl #24
	add r5, r5, r5, lsr #8
	add r5, r5, r6, lsl #24
	add r6, r6, r6, lsr #8
	add r6, r6, lr, lsl #24
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	and r5, r12, r5, lsr #1
	and r6, r12, r6, lsr #1
.Lcopy16_align0_xy_rows:
	ldmia r0, {r7, r8, r9, r10}
	ldrb lr, [r0, #16]
	add r0, r0, #256
	and r7, r12, r7, lsr #1
	and r8, r12, r8, lsr #1
	and r9, r12, r9, lsr #1
	and r10, r12, r10, lsr #1
	and lr, r12, lr, lsr #1
	add r7, r7, r7, lsr #8
	add r7, r7, r8, lsl #24
	add r8, r8, r8, lsr #8
	add r8, r8, r9, lsl #24
	add r9, r9, r9, lsr #8
	add r9, r9, r10, lsl #24
	add r10, r10, r10, lsr #8
	add r10, r10, lr, lsl #24
	and r7, r12, r7, lsr #1
	and r8, r12, r8, lsr #1
	and r9, r12, r9, lsr #1
	and r10, r12, r10, lsr #1
	add r3, r3, r7
	add r4, r4, r8
	add r5, r5, r9
	add r6, r6, r10
	stmia r1, {r3, r4, r5, r6}
	add r1, r1, #256
	ldmia r0, {r3, r4, r5, r6}
	ldrb lr, [r0, #16]
	add r0, r0, #256
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	and r5, r12, r5, lsr #1
	and r6, r12, r6, lsr #1
	and lr, r12, lr, lsr #1
	add r3, r3, r3, lsr #8
	add r3, r3, r4, lsl #24
	add r4, r4, r4, lsr #8
	add r4, r4, r5, lsl #24
	add r5, r5, r5, lsr #8
	add r5, r5, r6, lsl #24
	add r6, r6, r6, lsr #8
	add r6, r6, lr, lsl #24
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	and r5, r12, r5, lsr #1
	and r6, r12, r6, lsr #1
	add r7, r7, r3
	add r8, r8, r4
	add r9, r9, r5
	add r10, r10, r6
	stmia r1, {r7, r8, r9, r10}
	add r1, r1, #256
	subs r2, r2, #2
	bne .Lcopy16_align0_xy_rows
	ldmfd sp!, {r5, r6, pc}

; .Lcopy16_align1(r0 source, r1 destination, r2 rows): copies r2 rows of 16 pixels from a source 1 byte past one.
; Not compiled: reached only through .Lcopy16_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r4 and r7-r9 without saving them.
.Lcopy16_align1:
	sub r0, r0, #1
.Lcopy16_align1_row:
	ldmia r0, {r3, r4, r7, r8}
	ldrb r9, [r0, #16]
	add r0, r0, #256
	mov r3, r3, lsr #8
	add r3, r3, r4, lsl #24
	mov r4, r4, lsr #8
	add r4, r4, r7, lsl #24
	mov r7, r7, lsr #8
	add r7, r7, r8, lsl #24
	mov r8, r8, lsr #8
	add r8, r8, r9, lsl #24
	stmia r1, {r3, r4, r7, r8}
	add r1, r1, #256
	subs r2, r2, #1
	bne .Lcopy16_align1_row
	mov pc, lr

; .Lcopy16_align1_y(r0 source, r1 destination, r2 rows): averages each row with the one below, for r2 rows of 16
; pixels from a source 1 byte past one.
; Not compiled: reached only through .Lcopy16_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r4 and r7-r10 without saving them.
.Lcopy16_align1_y:
	stmfd sp!, {r5, r6, lr}
	sub r0, r0, #1
	ldr r12, .Lhalves16
	ldmia r0, {r3, r4, r5, r6}
	ldrb lr, [r0, #16]
	add r0, r0, #256
	mov r3, r3, lsr #8
	add r3, r3, r4, lsl #24
	mov r4, r4, lsr #8
	add r4, r4, r5, lsl #24
	mov r5, r5, lsr #8
	add r5, r5, r6, lsl #24
	mov r6, r6, lsr #8
	add r6, r6, lr, lsl #24
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	and r5, r12, r5, lsr #1
	and r6, r12, r6, lsr #1
.Lcopy16_align1_y_rows:
	ldmia r0, {r7, r8, r9, r10}
	ldrb lr, [r0, #16]
	add r0, r0, #256
	mov r7, r7, lsr #8
	add r7, r7, r8, lsl #24
	mov r8, r8, lsr #8
	add r8, r8, r9, lsl #24
	mov r9, r9, lsr #8
	add r9, r9, r10, lsl #24
	mov r10, r10, lsr #8
	add r10, r10, lr, lsl #24
	and r7, r12, r7, lsr #1
	and r8, r12, r8, lsr #1
	and r9, r12, r9, lsr #1
	and r10, r12, r10, lsr #1
	add r3, r3, r7
	add r4, r4, r8
	add r5, r5, r9
	add r6, r6, r10
	stmia r1, {r3, r4, r5, r6}
	add r1, r1, #256
	ldmia r0, {r3, r4, r5, r6}
	ldrb lr, [r0, #16]
	add r0, r0, #256
	mov r3, r3, lsr #8
	add r3, r3, r4, lsl #24
	mov r4, r4, lsr #8
	add r4, r4, r5, lsl #24
	mov r5, r5, lsr #8
	add r5, r5, r6, lsl #24
	mov r6, r6, lsr #8
	add r6, r6, lr, lsl #24
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	and r5, r12, r5, lsr #1
	and r6, r12, r6, lsr #1
	add r7, r7, r3
	add r8, r8, r4
	add r9, r9, r5
	add r10, r10, r6
	stmia r1, {r7, r8, r9, r10}
	add r1, r1, #256
	subs r2, r2, #2
	bne .Lcopy16_align1_y_rows
	ldmfd sp!, {r5, r6, pc}

; .Lcopy16_align1_x(r0 source, r1 destination, r2 rows): averages each pixel with the one to its right, for r2 rows
; of 16 pixels from a source 1 byte past one.
; Not compiled: reached only through .Lcopy16_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r4 and r7-r10 without saving them.
.Lcopy16_align1_x:
	ldr r12, .Lhalves16
	sub r0, r0, #1
.Lcopy16_align1_x_row:
	ldmia r0, {r3, r4, r7, r8}
	ldrh r9, [r0, #16]
	add r0, r0, #256
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	and r7, r12, r7, lsr #1
	and r8, r12, r8, lsr #1
	and r9, r12, r9, lsr #1
	mov r10, r3, lsr #16
	add r10, r10, r4, lsl #16
	add r10, r10, r3, lsr #8
	add r3, r10, r4, lsl #24
	mov r10, r4, lsr #16
	add r10, r10, r7, lsl #16
	add r10, r10, r4, lsr #8
	add r4, r10, r7, lsl #24
	mov r10, r7, lsr #16
	add r10, r10, r8, lsl #16
	add r10, r10, r7, lsr #8
	add r7, r10, r8, lsl #24
	mov r10, r8, lsr #16
	add r10, r10, r9, lsl #16
	add r10, r10, r8, lsr #8
	add r8, r10, r9, lsl #24
	stmia r1, {r3, r4, r7, r8}
	add r1, r1, #256
	subs r2, r2, #1
	bne .Lcopy16_align1_x_row
	mov pc, lr

; .Lcopy16_align1_xy(r0 source, r1 destination, r2 rows): averages each pixel with the ones to its right, below and
; below to the right, for r2 rows of 16 pixels from a source 1 byte past one.
; Not compiled: reached only through .Lcopy16_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r4 and r7-r10 without saving them.
.Lcopy16_align1_xy:
	stmfd sp!, {r5, r6, r11, lr}
	ldr r12, .Lhalves16
	sub r0, r0, #1
	ldmia r0, {r3, r4, r5, r6}
	ldrh lr, [r0, #16]
	add r0, r0, #256
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	and r5, r12, r5, lsr #1
	and r6, r12, r6, lsr #1
	and lr, r12, lr, lsr #1
	mov r11, r3, lsr #16
	add r11, r11, r4, lsl #16
	add r11, r11, r3, lsr #8
	add r3, r11, r4, lsl #24
	mov r11, r4, lsr #16
	add r11, r11, r5, lsl #16
	add r11, r11, r4, lsr #8
	add r4, r11, r5, lsl #24
	mov r11, r5, lsr #16
	add r11, r11, r6, lsl #16
	add r11, r11, r5, lsr #8
	add r5, r11, r6, lsl #24
	mov r11, r6, lsr #16
	add r11, r11, lr, lsl #16
	add r11, r11, r6, lsr #8
	add r6, r11, lr, lsl #24
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	and r5, r12, r5, lsr #1
	and r6, r12, r6, lsr #1
.Lcopy16_align1_xy_rows:
	ldmia r0, {r7, r8, r9, r10}
	ldrh lr, [r0, #16]
	add r0, r0, #256
	and r7, r12, r7, lsr #1
	and r8, r12, r8, lsr #1
	and r9, r12, r9, lsr #1
	and r10, r12, r10, lsr #1
	and lr, r12, lr, lsr #1
	mov r11, r7, lsr #16
	add r11, r11, r8, lsl #16
	add r11, r11, r7, lsr #8
	add r7, r11, r8, lsl #24
	mov r11, r8, lsr #16
	add r11, r11, r9, lsl #16
	add r11, r11, r8, lsr #8
	add r8, r11, r9, lsl #24
	mov r11, r9, lsr #16
	add r11, r11, r10, lsl #16
	add r11, r11, r9, lsr #8
	add r9, r11, r10, lsl #24
	mov r11, r10, lsr #16
	add r11, r11, lr, lsl #16
	add r11, r11, r10, lsr #8
	add r10, r11, lr, lsl #24
	and r7, r12, r7, lsr #1
	and r8, r12, r8, lsr #1
	and r9, r12, r9, lsr #1
	and r10, r12, r10, lsr #1
	add r3, r3, r7
	add r4, r4, r8
	add r5, r5, r9
	add r6, r6, r10
	stmia r1, {r3, r4, r5, r6}
	add r1, r1, #256
	ldmia r0, {r3, r4, r5, r6}
	ldrh lr, [r0, #16]
	add r0, r0, #256
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	and r5, r12, r5, lsr #1
	and r6, r12, r6, lsr #1
	and lr, r12, lr, lsr #1
	mov r11, r3, lsr #16
	add r11, r11, r4, lsl #16
	add r11, r11, r3, lsr #8
	add r3, r11, r4, lsl #24
	mov r11, r4, lsr #16
	add r11, r11, r5, lsl #16
	add r11, r11, r4, lsr #8
	add r4, r11, r5, lsl #24
	mov r11, r5, lsr #16
	add r11, r11, r6, lsl #16
	add r11, r11, r5, lsr #8
	add r5, r11, r6, lsl #24
	mov r11, r6, lsr #16
	add r11, r11, lr, lsl #16
	add r11, r11, r6, lsr #8
	add r6, r11, lr, lsl #24
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	and r5, r12, r5, lsr #1
	and r6, r12, r6, lsr #1
	add r7, r7, r3
	add r8, r8, r4
	add r9, r9, r5
	add r10, r10, r6
	stmia r1, {r7, r8, r9, r10}
	add r1, r1, #256
	subs r2, r2, #2
	bne .Lcopy16_align1_xy_rows
	ldmfd sp!, {r5, r6, r11, pc}

; .Lcopy16_align2(r0 source, r1 destination, r2 rows): copies r2 rows of 16 pixels from a source 2 bytes past one.
; Not compiled: reached only through .Lcopy16_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r4 and r7-r9 without saving them.
.Lcopy16_align2:
	add r0, r0, #2
.Lcopy16_align2_row:
	ldrh r3, [r0, #-2]
	ldmia r0, {r4, r7, r8}
	ldrh r9, [r0, #12]
	add r0, r0, #256
	add r3, r3, r4, lsl #16
	mov r4, r4, lsr #16
	add r4, r4, r7, lsl #16
	mov r7, r7, lsr #16
	add r7, r7, r8, lsl #16
	mov r8, r8, lsr #16
	add r8, r8, r9, lsl #16
	stmia r1, {r3, r4, r7, r8}
	add r1, r1, #256
	subs r2, r2, #1
	bne .Lcopy16_align2_row
	mov pc, lr

; .Lcopy16_align2_y(r0 source, r1 destination, r2 rows): averages each row with the one below, for r2 rows of 16
; pixels from a source 2 bytes past one.
; Not compiled: reached only through .Lcopy16_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r4 and r7-r10 without saving them.
.Lcopy16_align2_y:
	stmfd sp!, {r5, r6, lr}
	ldr r12, .Lhalves16
	add r0, r0, #2
	ldrh r3, [r0, #-2]
	ldmia r0, {r4, r5, r6}
	ldrh lr, [r0, #12]
	add r0, r0, #256
	add r3, r3, r4, lsl #16
	mov r4, r4, lsr #16
	add r4, r4, r5, lsl #16
	mov r5, r5, lsr #16
	add r5, r5, r6, lsl #16
	mov r6, r6, lsr #16
	add r6, r6, lr, lsl #16
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	and r5, r12, r5, lsr #1
	and r6, r12, r6, lsr #1
.Lcopy16_align2_y_rows:
	ldrh r7, [r0, #-2]
	ldmia r0, {r8, r9, r10}
	ldrh lr, [r0, #12]
	add r0, r0, #256
	add r7, r7, r8, lsl #16
	mov r8, r8, lsr #16
	add r8, r8, r9, lsl #16
	mov r9, r9, lsr #16
	add r9, r9, r10, lsl #16
	mov r10, r10, lsr #16
	add r10, r10, lr, lsl #16
	and r7, r12, r7, lsr #1
	and r8, r12, r8, lsr #1
	and r9, r12, r9, lsr #1
	and r10, r12, r10, lsr #1
	add r3, r3, r7
	add r4, r4, r8
	add r5, r5, r9
	add r6, r6, r10
	stmia r1, {r3, r4, r5, r6}
	add r1, r1, #256
	ldrh r3, [r0, #-2]
	ldmia r0, {r4, r5, r6}
	ldrh lr, [r0, #12]
	add r0, r0, #256
	add r3, r3, r4, lsl #16
	mov r4, r4, lsr #16
	add r4, r4, r5, lsl #16
	mov r5, r5, lsr #16
	add r5, r5, r6, lsl #16
	mov r6, r6, lsr #16
	add r6, r6, lr, lsl #16
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	and r5, r12, r5, lsr #1
	and r6, r12, r6, lsr #1
	add r7, r7, r3
	add r8, r8, r4
	add r9, r9, r5
	add r10, r10, r6
	stmia r1, {r7, r8, r9, r10}
	add r1, r1, #256
	subs r2, r2, #2
	bne .Lcopy16_align2_y_rows
	ldmfd sp!, {r5, r6, pc}

; .Lcopy16_align2_x(r0 source, r1 destination, r2 rows): averages each pixel with the one to its right, for r2 rows
; of 16 pixels from a source 2 bytes past one.
; Not compiled: reached only through .Lcopy16_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r4 and r7-r10 without saving them.
.Lcopy16_align2_x:
	ldr r12, .Lhalves16
	add r0, r0, #2
.Lcopy16_align2_x_row:
	ldrh r3, [r0, #-2]
	ldmia r0, {r4, r7, r8, r9}
	add r0, r0, #256
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	and r7, r12, r7, lsr #1
	and r8, r12, r8, lsr #1
	and r9, r12, r9, lsr #1
	add r10, r3, r4, lsl #16
	add r10, r10, r3, lsr #8
	add r3, r10, r4, lsl #8
	mov r4, r4, lsr #16
	add r10, r4, r7, lsl #16
	add r10, r10, r4, lsr #8
	add r4, r10, r7, lsl #8
	mov r7, r7, lsr #16
	add r10, r7, r8, lsl #16
	add r10, r10, r7, lsr #8
	add r7, r10, r8, lsl #8
	mov r8, r8, lsr #16
	add r10, r8, r9, lsl #16
	add r10, r10, r8, lsr #8
	add r8, r10, r9, lsl #8
	stmia r1, {r3, r4, r7, r8}
	add r1, r1, #256
	subs r2, r2, #1
	bne .Lcopy16_align2_x_row
	mov pc, lr

; .Lcopy16_align2_xy(r0 source, r1 destination, r2 rows): averages each pixel with the ones to its right, below and
; below to the right, for r2 rows of 16 pixels from a source 2 bytes past one.
; Not compiled: reached only through .Lcopy16_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r4 and r7-r10 without saving them.
.Lcopy16_align2_xy:
	stmfd sp!, {r5, r6, r11, lr}
	ldr r12, .Lhalves16
	add r0, r0, #2
	ldrh r3, [r0, #-2]
	ldmia r0, {r4, r5, r6, lr}
	add r0, r0, #256
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	and r5, r12, r5, lsr #1
	and r6, r12, r6, lsr #1
	and lr, r12, lr, lsr #1
	add r11, r3, r4, lsl #16
	add r11, r11, r3, lsr #8
	add r3, r11, r4, lsl #8
	mov r4, r4, lsr #16
	add r11, r4, r5, lsl #16
	add r11, r11, r4, lsr #8
	add r4, r11, r5, lsl #8
	mov r5, r5, lsr #16
	add r11, r5, r6, lsl #16
	add r11, r11, r5, lsr #8
	add r5, r11, r6, lsl #8
	mov r6, r6, lsr #16
	add r11, r6, lr, lsl #16
	add r11, r11, r6, lsr #8
	add r6, r11, lr, lsl #8
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	and r5, r12, r5, lsr #1
	and r6, r12, r6, lsr #1
.Lcopy16_align2_xy_rows:
	ldrh r7, [r0, #-2]
	ldmia r0, {r8, r9, r10, lr}
	add r0, r0, #256
	and r7, r12, r7, lsr #1
	and r8, r12, r8, lsr #1
	and r9, r12, r9, lsr #1
	and r10, r12, r10, lsr #1
	and lr, r12, lr, lsr #1
	add r11, r7, r8, lsl #16
	add r11, r11, r7, lsr #8
	add r7, r11, r8, lsl #8
	mov r8, r8, lsr #16
	add r11, r8, r9, lsl #16
	add r11, r11, r8, lsr #8
	add r8, r11, r9, lsl #8
	mov r9, r9, lsr #16
	add r11, r9, r10, lsl #16
	add r11, r11, r9, lsr #8
	add r9, r11, r10, lsl #8
	mov r10, r10, lsr #16
	add r11, r10, lr, lsl #16
	add r11, r11, r10, lsr #8
	add r10, r11, lr, lsl #8
	and r7, r12, r7, lsr #1
	and r8, r12, r8, lsr #1
	and r9, r12, r9, lsr #1
	and r10, r12, r10, lsr #1
	add r3, r3, r7
	add r4, r4, r8
	add r5, r5, r9
	add r6, r6, r10
	stmia r1, {r3, r4, r5, r6}
	add r1, r1, #256
	ldrh r3, [r0, #-2]
	ldmia r0, {r4, r5, r6, lr}
	add r0, r0, #256
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	and r5, r12, r5, lsr #1
	and r6, r12, r6, lsr #1
	and lr, r12, lr, lsr #1
	add r11, r3, r4, lsl #16
	add r11, r11, r3, lsr #8
	add r3, r11, r4, lsl #8
	mov r4, r4, lsr #16
	add r11, r4, r5, lsl #16
	add r11, r11, r4, lsr #8
	add r4, r11, r5, lsl #8
	mov r5, r5, lsr #16
	add r11, r5, r6, lsl #16
	add r11, r11, r5, lsr #8
	add r5, r11, r6, lsl #8
	mov r6, r6, lsr #16
	add r11, r6, lr, lsl #16
	add r11, r11, r6, lsr #8
	add r6, r11, lr, lsl #8
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	and r5, r12, r5, lsr #1
	and r6, r12, r6, lsr #1
	add r7, r7, r3
	add r8, r8, r4
	add r9, r9, r5
	add r10, r10, r6
	stmia r1, {r7, r8, r9, r10}
	add r1, r1, #256
	subs r2, r2, #2
	bne .Lcopy16_align2_xy_rows
	ldmfd sp!, {r5, r6, r11, pc}

; .Lcopy16_align3(r0 source, r1 destination, r2 rows): copies r2 rows of 16 pixels from a source 3 bytes past one.
; Not compiled: reached only through .Lcopy16_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r4 and r7-r9 without saving them.
.Lcopy16_align3:
	add r0, r0, #1
.Lcopy16_align3_row:
	ldrb r3, [r0, #-1]
	ldmia r0, {r4, r7, r8, r9}
	add r0, r0, #256
	add r3, r3, r4, lsl #8
	mov r4, r4, lsr #24
	add r4, r4, r7, lsl #8
	mov r7, r7, lsr #24
	add r7, r7, r8, lsl #8
	mov r8, r8, lsr #24
	add r8, r8, r9, lsl #8
	stmia r1, {r3, r4, r7, r8}
	add r1, r1, #256
	subs r2, r2, #1
	bne .Lcopy16_align3_row
	mov pc, lr

; .Lcopy16_align3_y(r0 source, r1 destination, r2 rows): averages each row with the one below, for r2 rows of 16
; pixels from a source 3 bytes past one.
; Not compiled: reached only through .Lcopy16_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r4 and r7-r10 without saving them.
.Lcopy16_align3_y:
	stmfd sp!, {r5, r6, lr}
	ldr r12, .Lhalves16
	add r0, r0, #1
	ldrb r3, [r0, #-1]
	ldmia r0, {r4, r5, r6, lr}
	add r0, r0, #256
	add r3, r3, r4, lsl #8
	mov r4, r4, lsr #24
	add r4, r4, r5, lsl #8
	mov r5, r5, lsr #24
	add r5, r5, r6, lsl #8
	mov r6, r6, lsr #24
	add r6, r6, lr, lsl #8
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	and r5, r12, r5, lsr #1
	and r6, r12, r6, lsr #1
.Lcopy16_align3_y_rows:
	ldrb r7, [r0, #-1]
	ldmia r0, {r8, r9, r10, lr}
	add r0, r0, #256
	add r7, r7, r8, lsl #8
	mov r8, r8, lsr #24
	add r8, r8, r9, lsl #8
	mov r9, r9, lsr #24
	add r9, r9, r10, lsl #8
	mov r10, r10, lsr #24
	add r10, r10, lr, lsl #8
	and r7, r12, r7, lsr #1
	and r8, r12, r8, lsr #1
	and r9, r12, r9, lsr #1
	and r10, r12, r10, lsr #1
	add r3, r3, r7
	add r4, r4, r8
	add r5, r5, r9
	add r6, r6, r10
	stmia r1, {r3, r4, r5, r6}
	add r1, r1, #256
	ldrb r3, [r0, #-1]
	ldmia r0, {r4, r5, r6, lr}
	add r0, r0, #256
	add r3, r3, r4, lsl #8
	mov r4, r4, lsr #24
	add r4, r4, r5, lsl #8
	mov r5, r5, lsr #24
	add r5, r5, r6, lsl #8
	mov r6, r6, lsr #24
	add r6, r6, lr, lsl #8
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	and r5, r12, r5, lsr #1
	and r6, r12, r6, lsr #1
	add r7, r7, r3
	add r8, r8, r4
	add r9, r9, r5
	add r10, r10, r6
	stmia r1, {r7, r8, r9, r10}
	add r1, r1, #256
	subs r2, r2, #2
	bne .Lcopy16_align3_y_rows
	ldmfd sp!, {r5, r6, pc}

; .Lcopy16_align3_x(r0 source, r1 destination, r2 rows): averages each pixel with the one to its right, for r2 rows
; of 16 pixels from a source 3 bytes past one.
; Not compiled: reached only through .Lcopy16_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r4 and r7-r9 without saving them.
.Lcopy16_align3_x:
	ldr r12, .Lhalves16
	add r0, r0, #1
.Lcopy16_align3_x_row:
	ldrb r3, [r0, #-1]
	ldmia r0, {r4, r7, r8, r9}
	add r0, r0, #256
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	and r7, r12, r7, lsr #1
	and r8, r12, r8, lsr #1
	and r9, r12, r9, lsr #1
	add r3, r3, r4, lsl #8
	add r3, r3, r4
	add r4, r7, r4, lsr #24
	add r4, r4, r7, lsl #8
	add r7, r8, r7, lsr #24
	add r7, r7, r8, lsl #8
	add r8, r9, r8, lsr #24
	add r8, r8, r9, lsl #8
	stmia r1, {r3, r4, r7, r8}
	add r1, r1, #256
	subs r2, r2, #1
	bne .Lcopy16_align3_x_row
	mov pc, lr

; .Lcopy16_align3_xy(r0 source, r1 destination, r2 rows): averages each pixel with the ones to its right, below and
; below to the right, for r2 rows of 16 pixels from a source 3 bytes past one.
; Not compiled: reached only through .Lcopy16_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r4 and r7-r10 without saving them.
.Lcopy16_align3_xy:
	stmfd sp!, {r5, r6, lr}
	ldr r12, .Lhalves16
	add r0, r0, #1
	ldrb r3, [r0, #-1]
	ldmia r0, {r4, r5, r6, lr}
	add r0, r0, #256
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	and r5, r12, r5, lsr #1
	and r6, r12, r6, lsr #1
	and lr, r12, lr, lsr #1
	add r3, r3, r4, lsl #8
	add r3, r3, r4
	add r4, r5, r4, lsr #24
	add r4, r4, r5, lsl #8
	add r5, r6, r5, lsr #24
	add r5, r5, r6, lsl #8
	add r6, lr, r6, lsr #24
	add r6, r6, lr, lsl #8
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	and r5, r12, r5, lsr #1
	and r6, r12, r6, lsr #1
.Lcopy16_align3_xy_rows:
	ldrb r7, [r0, #-1]
	ldmia r0, {r8, r9, r10, lr}
	add r0, r0, #256
	and r7, r12, r7, lsr #1
	and r8, r12, r8, lsr #1
	and r9, r12, r9, lsr #1
	and r10, r12, r10, lsr #1
	and lr, r12, lr, lsr #1
	add r7, r7, r8, lsl #8
	add r7, r7, r8
	add r8, r9, r8, lsr #24
	add r8, r8, r9, lsl #8
	add r9, r10, r9, lsr #24
	add r9, r9, r10, lsl #8
	add r10, lr, r10, lsr #24
	add r10, r10, lr, lsl #8
	and r7, r12, r7, lsr #1
	and r8, r12, r8, lsr #1
	and r9, r12, r9, lsr #1
	and r10, r12, r10, lsr #1
	add r3, r3, r7
	add r4, r4, r8
	add r5, r5, r9
	add r6, r6, r10
	stmia r1, {r3, r4, r5, r6}
	add r1, r1, #256
	ldrb r3, [r0, #-1]
	ldmia r0, {r4, r5, r6, lr}
	add r0, r0, #256
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	and r5, r12, r5, lsr #1
	and r6, r12, r6, lsr #1
	and lr, r12, lr, lsr #1
	add r3, r3, r4, lsl #8
	add r3, r3, r4
	add r4, r5, r4, lsr #24
	add r4, r4, r5, lsl #8
	add r5, r6, r5, lsr #24
	add r5, r5, r6, lsl #8
	add r6, lr, r6, lsr #24
	add r6, r6, lr, lsl #8
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	and r5, r12, r5, lsr #1
	and r6, r12, r6, lsr #1
	add r7, r7, r3
	add r8, r8, r4
	add r9, r9, r5
	add r10, r10, r6
	stmia r1, {r7, r8, r9, r10}
	add r1, r1, #256
	subs r2, r2, #2
	bne .Lcopy16_align3_xy_rows
	ldmfd sp!, {r5, r6, pc}

; The mask that keeps each byte of a word shifted right by one inside its byte.
.Lhalves16:
	.word 0x7f7f7f7f

; .Lcopy8_align0(r0 source, r1 destination, r2 rows): copies r2 rows of 8 pixels from a source on a word boundary.
; Not compiled: reached only through .Lcopy8_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r4 without saving it.
.Lcopy8_align0:
	ldmia r0, {r3, r4}
	add r0, r0, #256
	stmia r1, {r3, r4}
	add r1, r1, #256
	subs r2, r2, #1
	bne .Lcopy8_align0
	mov pc, lr

; .Lcopy8_align0_y(r0 source, r1 destination, r2 rows): averages each row with the one below, for r2 rows of 8 pixels
; from a source on a word boundary.
; Not compiled: reached only through .Lcopy8_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r4 and r7-r8 without saving them.
.Lcopy8_align0_y:
	ldr r12, .Lhalves8
	ldmia r0, {r3, r4}
	add r0, r0, #256
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
.Lcopy8_align0_y_rows:
	ldmia r0, {r7, r8}
	add r0, r0, #256
	and r7, r12, r7, lsr #1
	and r8, r12, r8, lsr #1
	add r3, r3, r7
	add r4, r4, r8
	stmia r1, {r3, r4}
	add r1, r1, #256
	subs r2, r2, #1
	moveq pc, lr
	ldmia r0, {r3, r4}
	add r0, r0, #256
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	add r7, r7, r3
	add r8, r8, r4
	stmia r1, {r7, r8}
	add r1, r1, #256
	subs r2, r2, #1
	bne .Lcopy8_align0_y_rows
	mov pc, lr

; .Lcopy8_align0_x(r0 source, r1 destination, r2 rows): averages each pixel with the one to its right, for r2 rows of
; 8 pixels from a source on a word boundary.
; Not compiled: reached only through .Lcopy8_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r4 and r9 without saving them.
.Lcopy8_align0_x:
	ldr r12, .Lhalves8
.Lcopy8_align0_x_row:
	ldmia r0, {r3, r4}
	ldrb r9, [r0, #8]
	add r0, r0, #256
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	and r9, r12, r9, lsr #1
	add r3, r3, r3, lsr #8
	add r3, r3, r4, lsl #24
	add r4, r4, r4, lsr #8
	add r4, r4, r9, lsl #24
	stmia r1, {r3, r4}
	add r1, r1, #256
	subs r2, r2, #1
	bne .Lcopy8_align0_x_row
	mov pc, lr

; .Lcopy8_align0_xy(r0 source, r1 destination, r2 rows): averages each pixel with the ones to its right, below and
; below to the right, for r2 rows of 8 pixels from a source on a word boundary.
; Not compiled: reached only through .Lcopy8_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r4 and r7-r9 without saving them.
.Lcopy8_align0_xy:
	ldr r12, .Lhalves8
	ldmia r0, {r3, r4}
	ldrb r9, [r0, #8]
	add r0, r0, #256
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	and r9, r12, r9, lsr #1
	add r3, r3, r3, lsr #8
	add r3, r3, r4, lsl #24
	add r4, r4, r4, lsr #8
	add r4, r4, r9, lsl #24
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
.Lcopy8_align0_xy_rows:
	ldmia r0, {r7, r8}
	ldrb r9, [r0, #8]
	add r0, r0, #256
	and r7, r12, r7, lsr #1
	and r8, r12, r8, lsr #1
	and r9, r12, r9, lsr #1
	add r7, r7, r7, lsr #8
	add r7, r7, r8, lsl #24
	add r8, r8, r8, lsr #8
	add r8, r8, r9, lsl #24
	and r7, r12, r7, lsr #1
	and r8, r12, r8, lsr #1
	add r3, r3, r7
	add r4, r4, r8
	stmia r1, {r3, r4}
	add r1, r1, #256
	subs r2, r2, #1
	moveq pc, lr
	ldmia r0, {r3, r4}
	ldrb r9, [r0, #8]
	add r0, r0, #256
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	and r9, r12, r9, lsr #1
	add r3, r3, r3, lsr #8
	add r3, r3, r4, lsl #24
	add r4, r4, r4, lsr #8
	add r4, r4, r9, lsl #24
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	add r7, r7, r3
	add r8, r8, r4
	stmia r1, {r7, r8}
	add r1, r1, #256
	subs r2, r2, #1
	bne .Lcopy8_align0_xy_rows
	mov pc, lr

; .Lcopy8_align1(r0 source, r1 destination, r2 rows): copies r2 rows of 8 pixels from a source 1 byte past one.
; Not compiled: reached only through .Lcopy8_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r4 and r9 without saving them.
.Lcopy8_align1:
	sub r0, r0, #1
.Lcopy8_align1_row:
	ldmia r0, {r3, r4}
	ldrb r9, [r0, #8]
	add r0, r0, #256
	mov r3, r3, lsr #8
	add r3, r3, r4, lsl #24
	mov r4, r4, lsr #8
	add r4, r4, r9, lsl #24
	stmia r1, {r3, r4}
	add r1, r1, #256
	subs r2, r2, #1
	bne .Lcopy8_align1_row
	mov pc, lr

; .Lcopy8_align1_y(r0 source, r1 destination, r2 rows): averages each row with the one below, for r2 rows of 8 pixels
; from a source 1 byte past one.
; Not compiled: reached only through .Lcopy8_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r4 and r7-r9 without saving them.
.Lcopy8_align1_y:
	sub r0, r0, #1
	ldr r12, .Lhalves8
	ldmia r0, {r3, r4}
	ldrb r9, [r0, #8]
	add r0, r0, #256
	mov r3, r3, lsr #8
	add r3, r3, r4, lsl #24
	mov r4, r4, lsr #8
	add r4, r4, r9, lsl #24
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
.Lcopy8_align1_y_rows:
	ldmia r0, {r7, r8}
	ldrb r9, [r0, #8]
	add r0, r0, #256
	mov r7, r7, lsr #8
	add r7, r7, r8, lsl #24
	mov r8, r8, lsr #8
	add r8, r8, r9, lsl #24
	and r7, r12, r7, lsr #1
	and r8, r12, r8, lsr #1
	add r3, r3, r7
	add r4, r4, r8
	stmia r1, {r3, r4}
	add r1, r1, #256
	subs r2, r2, #1
	moveq pc, lr
	ldmia r0, {r3, r4}
	ldrb r9, [r0, #8]
	add r0, r0, #256
	mov r3, r3, lsr #8
	add r3, r3, r4, lsl #24
	mov r4, r4, lsr #8
	add r4, r4, r9, lsl #24
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	add r7, r7, r3
	add r8, r8, r4
	stmia r1, {r7, r8}
	add r1, r1, #256
	subs r2, r2, #1
	bne .Lcopy8_align1_y_rows
	mov pc, lr

; .Lcopy8_align1_x(r0 source, r1 destination, r2 rows): averages each pixel with the one to its right, for r2 rows of
; 8 pixels from a source 1 byte past one.
; Not compiled: reached only through .Lcopy8_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r4 and r9-r10 without saving them.
.Lcopy8_align1_x:
	ldr r12, .Lhalves8
	sub r0, r0, #1
.Lcopy8_align1_x_row:
	ldmia r0, {r3, r4}
	ldrh r9, [r0, #8]
	add r0, r0, #256
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	and r9, r12, r9, lsr #1
	mov r10, r3, lsr #16
	add r10, r10, r4, lsl #16
	add r10, r10, r3, lsr #8
	add r3, r10, r4, lsl #24
	mov r10, r4, lsr #16
	add r10, r10, r9, lsl #16
	add r10, r10, r4, lsr #8
	add r4, r10, r9, lsl #24
	stmia r1, {r3, r4}
	add r1, r1, #256
	subs r2, r2, #1
	bne .Lcopy8_align1_x_row
	mov pc, lr

; .Lcopy8_align1_xy(r0 source, r1 destination, r2 rows): averages each pixel with the ones to its right, below and
; below to the right, for r2 rows of 8 pixels from a source 1 byte past one.
; Not compiled: reached only through .Lcopy8_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r4 and r7-r10 without saving them.
.Lcopy8_align1_xy:
	ldr r12, .Lhalves8
	sub r0, r0, #1
	ldmia r0, {r3, r4}
	ldrh r9, [r0, #8]
	add r0, r0, #256
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	and r9, r12, r9, lsr #1
	mov r10, r3, lsr #16
	add r10, r10, r4, lsl #16
	add r10, r10, r3, lsr #8
	add r3, r10, r4, lsl #24
	mov r10, r4, lsr #16
	add r10, r10, r9, lsl #16
	add r10, r10, r4, lsr #8
	add r4, r10, r9, lsl #24
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
.Lcopy8_align1_xy_rows:
	ldmia r0, {r7, r8}
	ldrh r9, [r0, #8]
	add r0, r0, #256
	and r7, r12, r7, lsr #1
	and r8, r12, r8, lsr #1
	and r9, r12, r9, lsr #1
	mov r10, r7, lsr #16
	add r10, r10, r8, lsl #16
	add r10, r10, r7, lsr #8
	add r7, r10, r8, lsl #24
	mov r10, r8, lsr #16
	add r10, r10, r9, lsl #16
	add r10, r10, r8, lsr #8
	add r8, r10, r9, lsl #24
	and r7, r12, r7, lsr #1
	and r8, r12, r8, lsr #1
	add r3, r3, r7
	add r4, r4, r8
	stmia r1, {r3, r4}
	add r1, r1, #256
	subs r2, r2, #1
	moveq pc, lr
	ldmia r0, {r3, r4}
	ldrh r9, [r0, #8]
	add r0, r0, #256
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	and r9, r12, r9, lsr #1
	mov r10, r3, lsr #16
	add r10, r10, r4, lsl #16
	add r10, r10, r3, lsr #8
	add r3, r10, r4, lsl #24
	mov r10, r4, lsr #16
	add r10, r10, r9, lsl #16
	add r10, r10, r4, lsr #8
	add r4, r10, r9, lsl #24
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	add r7, r7, r3
	add r8, r8, r4
	stmia r1, {r7, r8}
	add r1, r1, #256
	subs r2, r2, #1
	bne .Lcopy8_align1_xy_rows
	mov pc, lr

; .Lcopy8_align2(r0 source, r1 destination, r2 rows): copies r2 rows of 8 pixels from a source 2 bytes past one.
; Not compiled: reached only through .Lcopy8_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r4 and r9 without saving them.
.Lcopy8_align2:
	ldrh r3, [r0], #2
	ldr r4, [r0], #4
	ldrh r9, [r0], #-6
	add r0, r0, #256
	add r3, r3, r4, lsl #16
	mov r4, r4, lsr #16
	add r4, r4, r9, lsl #16
	stmia r1, {r3, r4}
	add r1, r1, #256
	subs r2, r2, #1
	bne .Lcopy8_align2
	mov pc, lr

; .Lcopy8_align2_y(r0 source, r1 destination, r2 rows): averages each row with the one below, for r2 rows of 8 pixels
; from a source 2 bytes past one.
; Not compiled: reached only through .Lcopy8_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r4 and r7-r9 without saving them.
.Lcopy8_align2_y:
	ldr r12, .Lhalves8
	ldrh r3, [r0], #2
	ldr r4, [r0], #4
	ldrh r9, [r0], #-6
	add r0, r0, #256
	add r3, r3, r4, lsl #16
	mov r4, r4, lsr #16
	add r4, r4, r9, lsl #16
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
.Lcopy8_align2_y_rows:
	ldrh r7, [r0], #2
	ldr r8, [r0], #4
	ldrh r9, [r0], #-6
	add r0, r0, #256
	add r7, r7, r8, lsl #16
	mov r8, r8, lsr #16
	add r8, r8, r9, lsl #16
	and r7, r12, r7, lsr #1
	and r8, r12, r8, lsr #1
	add r3, r3, r7
	add r4, r4, r8
	stmia r1, {r3, r4}
	add r1, r1, #256
	subs r2, r2, #1
	moveq pc, lr
	ldrh r3, [r0], #2
	ldr r4, [r0], #4
	ldrh r9, [r0], #-6
	add r0, r0, #256
	add r3, r3, r4, lsl #16
	mov r4, r4, lsr #16
	add r4, r4, r9, lsl #16
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	add r7, r7, r3
	add r8, r8, r4
	stmia r1, {r7, r8}
	add r1, r1, #256
	subs r2, r2, #1
	bne .Lcopy8_align2_y_rows
	mov pc, lr

; .Lcopy8_align2_x(r0 source, r1 destination, r2 rows): averages each pixel with the one to its right, for r2 rows of
; 8 pixels from a source 2 bytes past one.
; Not compiled: reached only through .Lcopy8_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r4 and r9-r10 without saving them.
.Lcopy8_align2_x:
	ldr r12, .Lhalves8
	add r0, r0, #2
.Lcopy8_align2_x_row:
	ldrh r3, [r0, #-2]
	ldmia r0, {r4, r9}
	add r0, r0, #256
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	and r9, r12, r9, lsr #1
	add r10, r3, r4, lsl #16
	add r10, r10, r3, lsr #8
	add r3, r10, r4, lsl #8
	mov r4, r4, lsr #16
	add r10, r4, r9, lsl #16
	add r10, r10, r4, lsr #8
	add r4, r10, r9, lsl #8
	stmia r1, {r3, r4}
	add r1, r1, #256
	subs r2, r2, #1
	bne .Lcopy8_align2_x_row
	mov pc, lr

; .Lcopy8_align2_xy(r0 source, r1 destination, r2 rows): averages each pixel with the ones to its right, below and
; below to the right, for r2 rows of 8 pixels from a source 2 bytes past one.
; Not compiled: reached only through .Lcopy8_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r4 and r7-r10 without saving them.
.Lcopy8_align2_xy:
	ldr r12, .Lhalves8
	add r0, r0, #2
	ldrh r3, [r0, #-2]
	ldmia r0, {r4, r9}
	add r0, r0, #256
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	and r9, r12, r9, lsr #1
	add r10, r3, r4, lsl #16
	add r10, r10, r3, lsr #8
	add r3, r10, r4, lsl #8
	mov r4, r4, lsr #16
	add r10, r4, r9, lsl #16
	add r10, r10, r4, lsr #8
	add r4, r10, r9, lsl #8
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
.Lcopy8_align2_xy_rows:
	ldrh r7, [r0, #-2]
	ldmia r0, {r8, r9}
	add r0, r0, #256
	and r7, r12, r7, lsr #1
	and r8, r12, r8, lsr #1
	and r9, r12, r9, lsr #1
	add r10, r7, r8, lsl #16
	add r10, r10, r7, lsr #8
	add r7, r10, r8, lsl #8
	mov r8, r8, lsr #16
	add r10, r8, r9, lsl #16
	add r10, r10, r8, lsr #8
	add r8, r10, r9, lsl #8
	and r7, r12, r7, lsr #1
	and r8, r12, r8, lsr #1
	add r3, r3, r7
	add r4, r4, r8
	stmia r1, {r3, r4}
	add r1, r1, #256
	subs r2, r2, #1
	moveq pc, lr
	ldrh r3, [r0, #-2]
	ldmia r0, {r4, r9}
	add r0, r0, #256
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	and r9, r12, r9, lsr #1
	add r10, r3, r4, lsl #16
	add r10, r10, r3, lsr #8
	add r3, r10, r4, lsl #8
	mov r4, r4, lsr #16
	add r10, r4, r9, lsl #16
	add r10, r10, r4, lsr #8
	add r4, r10, r9, lsl #8
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	add r7, r7, r3
	add r8, r8, r4
	stmia r1, {r7, r8}
	add r1, r1, #256
	subs r2, r2, #1
	bne .Lcopy8_align2_xy_rows
	mov pc, lr

; .Lcopy8_align3(r0 source, r1 destination, r2 rows): copies r2 rows of 8 pixels from a source 3 bytes past one.
; Not compiled: reached only through .Lcopy8_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r4 and r9 without saving them.
.Lcopy8_align3:
	add r0, r0, #1
.Lcopy8_align3_row:
	ldrb r3, [r0, #-1]
	ldmia r0, {r4, r9}
	add r0, r0, #256
	add r3, r3, r4, lsl #8
	mov r4, r4, lsr #24
	add r4, r4, r9, lsl #8
	stmia r1, {r3, r4}
	add r1, r1, #256
	subs r2, r2, #1
	bne .Lcopy8_align3_row
	mov pc, lr

; .Lcopy8_align3_y(r0 source, r1 destination, r2 rows): averages each row with the one below, for r2 rows of 8 pixels
; from a source 3 bytes past one.
; Not compiled: reached only through .Lcopy8_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r4 and r7-r9 without saving them.
.Lcopy8_align3_y:
	ldr r12, .Lhalves8
	add r0, r0, #1
	ldrb r3, [r0, #-1]
	ldmia r0, {r4, r9}
	add r0, r0, #256
	add r3, r3, r4, lsl #8
	mov r4, r4, lsr #24
	add r4, r4, r9, lsl #8
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
.Lcopy8_align3_y_rows:
	ldrb r7, [r0, #-1]
	ldmia r0, {r8, r9}
	add r0, r0, #256
	add r7, r7, r8, lsl #8
	mov r8, r8, lsr #24
	add r8, r8, r9, lsl #8
	and r7, r12, r7, lsr #1
	and r8, r12, r8, lsr #1
	add r3, r3, r7
	add r4, r4, r8
	stmia r1, {r3, r4}
	add r1, r1, #256
	subs r2, r2, #1
	moveq pc, lr
	ldrb r3, [r0, #-1]
	ldmia r0, {r4, r9}
	add r0, r0, #256
	add r3, r3, r4, lsl #8
	mov r4, r4, lsr #24
	add r4, r4, r9, lsl #8
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	add r7, r7, r3
	add r8, r8, r4
	stmia r1, {r7, r8}
	add r1, r1, #256
	subs r2, r2, #1
	bne .Lcopy8_align3_y_rows
	mov pc, lr

; .Lcopy8_align3_x(r0 source, r1 destination, r2 rows): averages each pixel with the one to its right, for r2 rows of
; 8 pixels from a source 3 bytes past one.
; Not compiled: reached only through .Lcopy8_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r4 and r9 without saving them.
.Lcopy8_align3_x:
	ldr r12, .Lhalves8
	add r0, r0, #1
.Lcopy8_align3_x_row:
	ldrb r3, [r0, #-1]
	ldmia r0, {r4, r9}
	add r0, r0, #256
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	and r9, r12, r9, lsr #1
	add r3, r3, r4, lsl #8
	add r3, r3, r4
	add r4, r9, r4, lsr #24
	add r4, r4, r9, lsl #8
	stmia r1, {r3, r4}
	add r1, r1, #256
	subs r2, r2, #1
	bne .Lcopy8_align3_x_row
	mov pc, lr

; .Lcopy8_align3_xy(r0 source, r1 destination, r2 rows): averages each pixel with the ones to its right, below and
; below to the right, for r2 rows of 8 pixels from a source 3 bytes past one.
; Not compiled: reached only through .Lcopy8_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r4 and r7-r9 without saving them.
.Lcopy8_align3_xy:
	ldr r12, .Lhalves8
	add r0, r0, #1
	ldrb r3, [r0, #-1]
	ldmia r0, {r4, r9}
	add r0, r0, #256
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	and r9, r12, r9, lsr #1
	add r3, r3, r4, lsl #8
	add r3, r3, r4
	add r4, r9, r4, lsr #24
	add r4, r4, r9, lsl #8
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
.Lcopy8_align3_xy_rows:
	ldrb r7, [r0, #-1]
	ldmia r0, {r8, r9}
	add r0, r0, #256
	and r7, r12, r7, lsr #1
	and r8, r12, r8, lsr #1
	and r9, r12, r9, lsr #1
	add r7, r7, r8, lsl #8
	add r7, r7, r8
	add r8, r9, r8, lsr #24
	add r8, r8, r9, lsl #8
	and r7, r12, r7, lsr #1
	and r8, r12, r8, lsr #1
	add r3, r3, r7
	add r4, r4, r8
	stmia r1, {r3, r4}
	add r1, r1, #256
	subs r2, r2, #1
	moveq pc, lr
	ldrb r3, [r0, #-1]
	ldmia r0, {r4, r9}
	add r0, r0, #256
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	and r9, r12, r9, lsr #1
	add r3, r3, r4, lsl #8
	add r3, r3, r4
	add r4, r9, r4, lsr #24
	add r4, r4, r9, lsl #8
	and r3, r12, r3, lsr #1
	and r4, r12, r4, lsr #1
	add r7, r7, r3
	add r8, r8, r4
	stmia r1, {r7, r8}
	add r1, r1, #256
	subs r2, r2, #1
	bne .Lcopy8_align3_xy_rows
	mov pc, lr

; The mask of .Lhalves16, for the routines of 8 pixels.
.Lhalves8:
	.word 0x7f7f7f7f

; .Lcopy4_align0(r0 source, r1 destination, r2 rows): copies r2 rows of 4 pixels from a source on a word boundary.
; Not compiled: sits in .rodata and is reached only through .Lcopy4_cases, a table of offsets its callers address
; with `sub r3, pc`.
.Lcopy4_align0:
	ldr r3, [r0], #256
	str r3, [r1], #256
	subs r2, r2, #1
	bne .Lcopy4_align0
	mov pc, lr

; .Lcopy4_align0_y(r0 source, r1 destination, r2 rows): averages each row with the one below, for r2 rows of 4 pixels
; from a source on a word boundary.
; Not compiled: reached only through .Lcopy4_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r7 without saving it.
.Lcopy4_align0_y:
	ldr r12, .Lhalves4
	ldr r3, [r0], #256
	and r3, r12, r3, lsr #1
.Lcopy4_align0_y_rows:
	ldr r7, [r0], #256
	and r7, r12, r7, lsr #1
	add r3, r3, r7
	str r3, [r1], #256
	subs r2, r2, #1
	moveq pc, lr
	ldr r3, [r0], #256
	and r3, r12, r3, lsr #1
	add r7, r7, r3
	str r7, [r1], #256
	subs r2, r2, #1
	bne .Lcopy4_align0_y_rows
	mov pc, lr

; .Lcopy4_align0_x(r0 source, r1 destination, r2 rows): averages each pixel with the one to its right, for r2 rows of
; 4 pixels from a source on a word boundary.
; Not compiled: reached only through .Lcopy4_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r9 without saving it.
.Lcopy4_align0_x:
	ldr r12, .Lhalves4
.Lcopy4_align0_x_row:
	ldr r3, [r0]
	ldrb r9, [r0, #4]
	add r0, r0, #256
	and r3, r12, r3, lsr #1
	and r9, r12, r9, lsr #1
	add r3, r3, r3, lsr #8
	add r3, r3, r9, lsl #24
	str r3, [r1], #256
	subs r2, r2, #1
	bne .Lcopy4_align0_x_row
	mov pc, lr

; .Lcopy4_align0_xy(r0 source, r1 destination, r2 rows): averages each pixel with the ones to its right, below and
; below to the right, for r2 rows of 4 pixels from a source on a word boundary.
; Not compiled: reached only through .Lcopy4_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r7 and r9 without saving them.
.Lcopy4_align0_xy:
	ldr r12, .Lhalves4
	ldr r3, [r0]
	ldrb r9, [r0, #4]
	add r0, r0, #256
	and r3, r12, r3, lsr #1
	and r9, r12, r9, lsr #1
	add r3, r3, r3, lsr #8
	add r3, r3, r9, lsl #24
	and r3, r12, r3, lsr #1
.Lcopy4_align0_xy_rows:
	ldr r7, [r0]
	ldrb r9, [r0, #4]
	add r0, r0, #256
	and r7, r12, r7, lsr #1
	and r9, r12, r9, lsr #1
	add r7, r7, r7, lsr #8
	add r7, r7, r9, lsl #24
	and r7, r12, r7, lsr #1
	add r3, r3, r7
	str r3, [r1], #256
	subs r2, r2, #1
	moveq pc, lr
	ldr r3, [r0]
	ldrb r9, [r0, #4]
	add r0, r0, #256
	and r3, r12, r3, lsr #1
	and r9, r12, r9, lsr #1
	add r3, r3, r3, lsr #8
	add r3, r3, r9, lsl #24
	and r3, r12, r3, lsr #1
	add r7, r7, r3
	str r7, [r1], #256
	subs r2, r2, #1
	bne .Lcopy4_align0_xy_rows
	mov pc, lr

; .Lcopy4_align1(r0 source, r1 destination, r2 rows): copies r2 rows of 4 pixels from a source 1 byte past one.
; Not compiled: reached only through .Lcopy4_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r9 without saving it.
.Lcopy4_align1:
	sub r0, r0, #1
.Lcopy4_align1_row:
	ldr r3, [r0]
	ldrb r9, [r0, #4]
	add r0, r0, #256
	mov r3, r3, lsr #8
	add r3, r3, r9, lsl #24
	str r3, [r1], #256
	subs r2, r2, #1
	bne .Lcopy4_align1_row
	mov pc, lr

; .Lcopy4_align1_y(r0 source, r1 destination, r2 rows): averages each row with the one below, for r2 rows of 4 pixels
; from a source 1 byte past one.
; Not compiled: reached only through .Lcopy4_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r7 and r9 without saving them.
.Lcopy4_align1_y:
	sub r0, r0, #1
	ldr r12, .Lhalves4
	ldr r3, [r0]
	ldrb r9, [r0, #4]
	add r0, r0, #256
	mov r3, r3, lsr #8
	add r3, r3, r9, lsl #24
	and r3, r12, r3, lsr #1
.Lcopy4_align1_y_rows:
	ldr r7, [r0]
	ldrb r9, [r0, #4]
	add r0, r0, #256
	mov r7, r7, lsr #8
	add r7, r7, r9, lsl #24
	and r7, r12, r7, lsr #1
	add r3, r3, r7
	str r3, [r1], #256
	subs r2, r2, #1
	moveq pc, lr
	ldr r3, [r0]
	ldrb r9, [r0, #4]
	add r0, r0, #256
	mov r3, r3, lsr #8
	add r3, r3, r9, lsl #24
	and r3, r12, r3, lsr #1
	add r7, r7, r3
	str r7, [r1], #256
	subs r2, r2, #1
	bne .Lcopy4_align1_y_rows
	mov pc, lr

; .Lcopy4_align1_x(r0 source, r1 destination, r2 rows): averages each pixel with the one to its right, for r2 rows of
; 4 pixels from a source 1 byte past one.
; Not compiled: reached only through .Lcopy4_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r9-r10 without saving them.
.Lcopy4_align1_x:
	ldr r12, .Lhalves4
	sub r0, r0, #1
.Lcopy4_align1_x_row:
	ldr r3, [r0]
	ldrh r9, [r0, #4]
	add r0, r0, #256
	and r3, r12, r3, lsr #1
	and r9, r12, r9, lsr #1
	mov r10, r3, lsr #16
	add r10, r10, r9, lsl #16
	add r10, r10, r3, lsr #8
	add r3, r10, r9, lsl #24
	str r3, [r1], #256
	subs r2, r2, #1
	bne .Lcopy4_align1_x_row
	mov pc, lr

; .Lcopy4_align1_xy(r0 source, r1 destination, r2 rows): averages each pixel with the ones to its right, below and
; below to the right, for r2 rows of 4 pixels from a source 1 byte past one.
; Not compiled: reached only through .Lcopy4_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r7 and r9-r10 without saving them.
.Lcopy4_align1_xy:
	ldr r12, .Lhalves4
	sub r0, r0, #1
	ldr r3, [r0]
	ldrh r9, [r0, #4]
	add r0, r0, #256
	and r3, r12, r3, lsr #1
	and r9, r12, r9, lsr #1
	mov r10, r3, lsr #16
	add r10, r10, r9, lsl #16
	add r10, r10, r3, lsr #8
	add r3, r10, r9, lsl #24
	and r3, r12, r3, lsr #1
.Lcopy4_align1_xy_rows:
	ldr r7, [r0]
	ldrh r9, [r0, #4]
	add r0, r0, #256
	and r7, r12, r7, lsr #1
	and r9, r12, r9, lsr #1
	mov r10, r7, lsr #16
	add r10, r10, r9, lsl #16
	add r10, r10, r7, lsr #8
	add r7, r10, r9, lsl #24
	and r7, r12, r7, lsr #1
	add r3, r3, r7
	str r3, [r1], #256
	subs r2, r2, #1
	moveq pc, lr
	ldr r3, [r0]
	ldrh r9, [r0, #4]
	add r0, r0, #256
	and r3, r12, r3, lsr #1
	and r9, r12, r9, lsr #1
	mov r10, r3, lsr #16
	add r10, r10, r9, lsl #16
	add r10, r10, r3, lsr #8
	add r3, r10, r9, lsl #24
	and r3, r12, r3, lsr #1
	add r7, r7, r3
	str r7, [r1], #256
	subs r2, r2, #1
	bne .Lcopy4_align1_xy_rows
	mov pc, lr

; .Lcopy4_align2(r0 source, r1 destination, r2 rows): copies r2 rows of 4 pixels from a source 2 bytes past one.
; Not compiled: reached only through .Lcopy4_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r9 without saving it.
.Lcopy4_align2:
	ldrh r3, [r0], #2
	ldrh r9, [r0], #-2
	add r0, r0, #256
	add r3, r3, r9, lsl #16
	str r3, [r1], #256
	subs r2, r2, #1
	bne .Lcopy4_align2
	mov pc, lr

; .Lcopy4_align2_y(r0 source, r1 destination, r2 rows): averages each row with the one below, for r2 rows of 4 pixels
; from a source 2 bytes past one.
; Not compiled: reached only through .Lcopy4_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r7 and r9 without saving them.
.Lcopy4_align2_y:
	ldr r12, .Lhalves4
	ldrh r3, [r0], #2
	ldrh r9, [r0], #-2
	add r0, r0, #256
	add r3, r3, r9, lsl #16
	and r3, r12, r3, lsr #1
.Lcopy4_align2_y_rows:
	ldrh r7, [r0], #2
	ldrh r9, [r0], #-2
	add r0, r0, #256
	add r7, r7, r9, lsl #16
	and r7, r12, r7, lsr #1
	add r3, r3, r7
	str r3, [r1], #256
	subs r2, r2, #1
	moveq pc, lr
	ldrh r3, [r0], #2
	ldrh r9, [r0], #-2
	add r0, r0, #256
	add r3, r3, r9, lsl #16
	and r3, r12, r3, lsr #1
	add r7, r7, r3
	str r7, [r1], #256
	subs r2, r2, #1
	bne .Lcopy4_align2_y_rows
	mov pc, lr

; .Lcopy4_align2_x(r0 source, r1 destination, r2 rows): averages each pixel with the one to its right, for r2 rows of
; 4 pixels from a source 2 bytes past one.
; Not compiled: reached only through .Lcopy4_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r9-r10 without saving them.
.Lcopy4_align2_x:
	ldr r12, .Lhalves4
	add r0, r0, #2
.Lcopy4_align2_x_row:
	ldrh r3, [r0, #-2]
	ldr r9, [r0], #256
	and r3, r12, r3, lsr #1
	and r9, r12, r9, lsr #1
	add r10, r3, r9, lsl #16
	add r10, r10, r3, lsr #8
	add r3, r10, r9, lsl #8
	str r3, [r1], #256
	subs r2, r2, #1
	bne .Lcopy4_align2_x_row
	mov pc, lr

; .Lcopy4_align2_xy(r0 source, r1 destination, r2 rows): averages each pixel with the ones to its right, below and
; below to the right, for r2 rows of 4 pixels from a source 2 bytes past one.
; Not compiled: reached only through .Lcopy4_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r7 and r9-r10 without saving them.
.Lcopy4_align2_xy:
	ldr r12, .Lhalves4
	add r0, r0, #2
	ldrh r3, [r0, #-2]
	ldr r9, [r0], #256
	and r3, r12, r3, lsr #1
	and r9, r12, r9, lsr #1
	add r10, r3, r9, lsl #16
	add r10, r10, r3, lsr #8
	add r3, r10, r9, lsl #8
	and r3, r12, r3, lsr #1
.Lcopy4_align2_xy_rows:
	ldrh r7, [r0, #-2]
	ldr r9, [r0], #256
	and r7, r12, r7, lsr #1
	and r9, r12, r9, lsr #1
	add r10, r7, r9, lsl #16
	add r10, r10, r7, lsr #8
	add r7, r10, r9, lsl #8
	and r7, r12, r7, lsr #1
	add r3, r3, r7
	str r3, [r1], #256
	subs r2, r2, #1
	moveq pc, lr
	ldrh r3, [r0, #-2]
	ldr r9, [r0], #256
	and r3, r12, r3, lsr #1
	and r9, r12, r9, lsr #1
	add r10, r3, r9, lsl #16
	add r10, r10, r3, lsr #8
	add r3, r10, r9, lsl #8
	and r3, r12, r3, lsr #1
	add r7, r7, r3
	str r7, [r1], #256
	subs r2, r2, #1
	bne .Lcopy4_align2_xy_rows
	mov pc, lr

; .Lcopy4_align3(r0 source, r1 destination, r2 rows): copies r2 rows of 4 pixels from a source 3 bytes past one.
; Not compiled: reached only through .Lcopy4_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r9 without saving it.
.Lcopy4_align3:
	add r0, r0, #1
.Lcopy4_align3_row:
	ldrb r3, [r0, #-1]
	ldr r9, [r0], #256
	add r3, r3, r9, lsl #8
	str r3, [r1], #256
	subs r2, r2, #1
	bne .Lcopy4_align3_row
	mov pc, lr

; .Lcopy4_align3_y(r0 source, r1 destination, r2 rows): averages each row with the one below, for r2 rows of 4 pixels
; from a source 3 bytes past one.
; Not compiled: reached only through .Lcopy4_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r7 and r9 without saving them.
.Lcopy4_align3_y:
	ldr r12, .Lhalves4
	add r0, r0, #1
	ldrb r3, [r0, #-1]
	ldr r9, [r0], #256
	add r3, r3, r9, lsl #8
	and r3, r12, r3, lsr #1
.Lcopy4_align3_y_rows:
	ldrb r7, [r0, #-1]
	ldr r9, [r0], #256
	add r7, r7, r9, lsl #8
	and r7, r12, r7, lsr #1
	add r3, r3, r7
	str r3, [r1], #256
	subs r2, r2, #1
	moveq pc, lr
	ldrb r3, [r0, #-1]
	ldr r9, [r0], #256
	add r3, r3, r9, lsl #8
	and r3, r12, r3, lsr #1
	add r7, r7, r3
	str r7, [r1], #256
	subs r2, r2, #1
	bne .Lcopy4_align3_y_rows
	mov pc, lr

; .Lcopy4_align3_x(r0 source, r1 destination, r2 rows): averages each pixel with the one to its right, for r2 rows of
; 4 pixels from a source 3 bytes past one.
; Not compiled: reached only through .Lcopy4_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r9 without saving it.
.Lcopy4_align3_x:
	ldr r12, .Lhalves4
	add r0, r0, #1
.Lcopy4_align3_x_row:
	ldrb r3, [r0, #-1]
	ldr r9, [r0], #256
	and r3, r12, r3, lsr #1
	and r9, r12, r9, lsr #1
	add r3, r3, r9, lsl #8
	add r3, r3, r9
	str r3, [r1], #256
	subs r2, r2, #1
	bne .Lcopy4_align3_x_row
	mov pc, lr

; .Lcopy4_align3_xy(r0 source, r1 destination, r2 rows): averages each pixel with the ones to its right, below and
; below to the right, for r2 rows of 4 pixels from a source 3 bytes past one.
; Not compiled: reached only through .Lcopy4_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r7 and r9 without saving them.
.Lcopy4_align3_xy:
	ldr r12, .Lhalves4
	add r0, r0, #1
	ldrb r3, [r0, #-1]
	ldr r9, [r0], #256
	and r3, r12, r3, lsr #1
	and r9, r12, r9, lsr #1
	add r3, r3, r9, lsl #8
	add r3, r3, r9
	and r3, r12, r3, lsr #1
.Lcopy4_align3_xy_rows:
	ldrb r7, [r0, #-1]
	ldr r9, [r0], #256
	and r7, r12, r7, lsr #1
	and r9, r12, r9, lsr #1
	add r7, r7, r9, lsl #8
	add r7, r7, r9
	and r7, r12, r7, lsr #1
	add r3, r3, r7
	str r3, [r1], #256
	subs r2, r2, #1
	moveq pc, lr
	ldrb r3, [r0, #-1]
	ldr r9, [r0], #256
	and r3, r12, r3, lsr #1
	and r9, r12, r9, lsr #1
	add r3, r3, r9, lsl #8
	add r3, r3, r9
	and r3, r12, r3, lsr #1
	add r7, r7, r3
	str r7, [r1], #256
	subs r2, r2, #1
	bne .Lcopy4_align3_xy_rows
	mov pc, lr

; The mask of .Lhalves16, for the routines of 4 pixels.
.Lhalves4:
	.word 0x7f7f7f7f

; .Lcopy2_align0(r0 source, r1 destination, r2 rows): copies r2 rows of 2 pixels from a source on a halfword
; boundary.
; Not compiled: sits in .rodata and is reached only through .Lcopy2_cases, a table of offsets its callers address
; with `sub r3, pc`.
.Lcopy2_align0:
	ldrh r3, [r0]
	add r0, r0, #256
	strh r3, [r1]
	add r1, r1, #256
	subs r2, r2, #1
	bne .Lcopy2_align0
	mov pc, lr

; .Lcopy2_align0_y(r0 source, r1 destination, r2 rows): averages each row with the one below, for r2 rows of 2 pixels
; from a source on a halfword boundary.
; Not compiled: reached only through .Lcopy2_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r7 without saving it.
.Lcopy2_align0_y:
	ldr r12, .Lhalves2
	ldrh r3, [r0]
	add r0, r0, #256
	and r3, r12, r3, lsr #1
.Lcopy2_align0_y_rows:
	ldrh r7, [r0]
	add r0, r0, #256
	and r7, r12, r7, lsr #1
	add r3, r3, r7
	strh r3, [r1]
	add r1, r1, #256
	subs r2, r2, #1
	moveq pc, lr
	ldrh r3, [r0]
	add r0, r0, #256
	and r3, r12, r3, lsr #1
	add r7, r7, r3
	strh r7, [r1]
	add r1, r1, #256
	subs r2, r2, #1
	bne .Lcopy2_align0_y_rows
	mov pc, lr

; .Lcopy2_align0_x(r0 source, r1 destination, r2 rows): averages each pixel with the one to its right, for r2 rows of
; 2 pixels from a source on a halfword boundary.
; Not compiled: reached only through .Lcopy2_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r9 without saving it.
.Lcopy2_align0_x:
	ldr r12, .Lhalves2
.Lcopy2_align0_x_row:
	ldrh r3, [r0]
	ldrb r9, [r0, #2]
	add r0, r0, #256
	and r3, r12, r3, lsr #1
	and r9, r12, r9, lsr #1
	add r3, r3, r3, lsr #8
	add r3, r3, r9, lsl #8
	strh r3, [r1]
	add r1, r1, #256
	subs r2, r2, #1
	bne .Lcopy2_align0_x_row
	mov pc, lr

; .Lcopy2_align0_xy(r0 source, r1 destination, r2 rows): averages each pixel with the ones to its right, below and
; below to the right, for r2 rows of 2 pixels from a source on a halfword boundary.
; Not compiled: reached only through .Lcopy2_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r7 and r9 without saving them.
.Lcopy2_align0_xy:
	ldr r12, .Lhalves2
	ldrh r3, [r0]
	ldrb r9, [r0, #2]
	add r0, r0, #256
	and r3, r12, r3, lsr #1
	and r9, r12, r9, lsr #1
	add r3, r3, r3, lsr #8
	add r3, r3, r9, lsl #8
	and r3, r12, r3, lsr #1
.Lcopy2_align0_xy_rows:
	ldrh r7, [r0]
	ldrb r9, [r0, #2]
	add r0, r0, #256
	and r7, r12, r7, lsr #1
	and r9, r12, r9, lsr #1
	add r7, r7, r7, lsr #8
	add r7, r7, r9, lsl #8
	and r7, r12, r7, lsr #1
	add r3, r3, r7
	strh r3, [r1]
	add r1, r1, #256
	subs r2, r2, #1
	moveq pc, lr
	ldrh r3, [r0]
	ldrb r9, [r0, #2]
	add r0, r0, #256
	and r3, r12, r3, lsr #1
	and r9, r12, r9, lsr #1
	add r3, r3, r3, lsr #8
	add r3, r3, r9, lsl #8
	and r3, r12, r3, lsr #1
	add r7, r7, r3
	strh r7, [r1]
	add r1, r1, #256
	subs r2, r2, #1
	bne .Lcopy2_align0_xy_rows
	mov pc, lr

; .Lcopy2_align1(r0 source, r1 destination, r2 rows): copies r2 rows of 2 pixels from a source 1 byte past one.
; Not compiled: reached only through .Lcopy2_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r9 without saving it.
.Lcopy2_align1:
	add r0, r0, #1
.Lcopy2_align1_row:
	ldrb r3, [r0, #-1]
	ldrb r9, [r0], #256
	add r3, r3, r9, lsl #8
	strh r3, [r1]
	add r1, r1, #256
	subs r2, r2, #1
	bne .Lcopy2_align1_row
	mov pc, lr

; .Lcopy2_align1_y(r0 source, r1 destination, r2 rows): averages each row with the one below, for r2 rows of 2 pixels
; from a source 1 byte past one.
; Not compiled: reached only through .Lcopy2_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r7 and r9 without saving them.
.Lcopy2_align1_y:
	add r0, r0, #1
	ldr r12, .Lhalves2
	ldrb r3, [r0, #-1]
	ldrb r9, [r0], #256
	add r3, r3, r9, lsl #8
	and r3, r12, r3, lsr #1
.Lcopy2_align1_y_rows:
	ldrb r7, [r0, #-1]
	ldrb r9, [r0], #256
	add r7, r7, r9, lsl #8
	and r7, r12, r7, lsr #1
	add r3, r3, r7
	strh r3, [r1]
	add r1, r1, #256
	subs r2, r2, #1
	moveq pc, lr
	ldrb r3, [r0, #-1]
	ldrb r9, [r0], #256
	add r3, r3, r9, lsl #8
	and r3, r12, r3, lsr #1
	add r7, r7, r3
	strh r7, [r1]
	add r1, r1, #256
	subs r2, r2, #1
	bne .Lcopy2_align1_y_rows
	mov pc, lr

; .Lcopy2_align1_x(r0 source, r1 destination, r2 rows): averages each pixel with the one to its right, for r2 rows of
; 2 pixels from a source 1 byte past one.
; Not compiled: reached only through .Lcopy2_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r9-r10 without saving them.
.Lcopy2_align1_x:
	ldr r12, .Lhalves2
.Lcopy2_align1_x_row:
	ldrb r3, [r0]
	ldrh r9, [r0, #1]
	add r0, r0, #256
	and r3, r12, r3, lsr #1
	and r9, r12, r9, lsr #1
	mov r10, r9, lsl #24
	add r10, r3, r10, lsr #16
	add r3, r10, r9
	strh r3, [r1]
	add r1, r1, #256
	subs r2, r2, #1
	bne .Lcopy2_align1_x_row
	mov pc, lr

; .Lcopy2_align1_xy(r0 source, r1 destination, r2 rows): averages each pixel with the ones to its right, below and
; below to the right, for r2 rows of 2 pixels from a source 1 byte past one.
; Not compiled: reached only through .Lcopy2_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r7 and r9-r10 without saving them.
.Lcopy2_align1_xy:
	ldr r12, .Lhalves2
	ldrb r3, [r0]
	ldrh r9, [r0, #1]
	add r0, r0, #256
	and r3, r12, r3, lsr #1
	and r9, r12, r9, lsr #1
	mov r10, r9, lsl #24
	add r10, r3, r10, lsr #16
	add r3, r10, r9
	and r3, r12, r3, lsr #1
.Lcopy2_align1_xy_rows:
	ldrb r7, [r0]
	ldrh r9, [r0, #1]
	add r0, r0, #256
	and r7, r12, r7, lsr #1
	and r9, r12, r9, lsr #1
	mov r10, r9, lsl #24
	add r10, r7, r10, lsr #16
	add r7, r10, r9
	and r7, r12, r7, lsr #1
	add r3, r3, r7
	strh r3, [r1]
	add r1, r1, #256
	subs r2, r2, #1
	moveq pc, lr
	ldrb r3, [r0]
	ldrh r9, [r0, #1]
	add r0, r0, #256
	and r3, r12, r3, lsr #1
	and r9, r12, r9, lsr #1
	mov r10, r9, lsl #24
	add r10, r3, r10, lsr #16
	add r3, r10, r9
	and r3, r12, r3, lsr #1
	add r7, r7, r3
	strh r7, [r1]
	add r1, r1, #256
	subs r2, r2, #1
	bne .Lcopy2_align1_xy_rows
	mov pc, lr

; The mask of .Lhalves16, for the routines of 2 pixels.
.Lhalves2:
	.word 0x7f7f7f7f

; .Lcopy1(r0 source, r1 destination, r2 rows): copies r2 rows of 1 pixel.
; Not compiled: sits in .rodata and is reached only through .Lcopy1_cases, a table of offsets its callers address
; with `sub r3, pc`.
.Lcopy1:
	ldrb r3, [r0], #256
	strb r3, [r1], #256
	subs r2, r2, #1
	bne .Lcopy1
	mov pc, lr

; .Lcopy1_y(r0 source, r1 destination, r2 rows): averages each row with the one below, for r2 rows of 1 pixel.
; Not compiled: reached only through .Lcopy1_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r7 without saving it.
.Lcopy1_y:
	ldrb r3, [r0], #256
	mov r3, r3, lsr #1
.Lcopy1_y_rows:
	ldrb r7, [r0], #256
	mov r7, r7, lsr #1
	add r3, r3, r7
	strb r3, [r1], #256
	subs r2, r2, #1
	moveq pc, lr
	ldrb r3, [r0], #256
	mov r3, r3, lsr #1
	add r7, r7, r3
	strb r7, [r1], #256
	subs r2, r2, #1
	bne .Lcopy1_y_rows
	mov pc, lr

; .Lcopy1_x(r0 source, r1 destination, r2 rows): averages each pixel with the one to its right, for r2 rows of 1
; pixel.
; Not compiled: reached only through .Lcopy1_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r9 without saving it.
.Lcopy1_x:
	add r0, r0, #1
.Lcopy1_x_row:
	ldrb r3, [r0, #-1]
	ldrb r9, [r0], #256
	mov r3, r3, lsr #1
	add r3, r3, r9, lsr #1
	strb r3, [r1], #256
	subs r2, r2, #1
	bne .Lcopy1_x_row
	mov pc, lr

; .Lcopy1_xy(r0 source, r1 destination, r2 rows): averages each pixel with the ones to its right, below and below to
; the right, for r2 rows of 1 pixel.
; Not compiled: reached only through .Lcopy1_cases, a table of offsets its callers address with `sub r3, pc`, and
; writes r7 and r9 without saving them.
.Lcopy1_xy:
	ldrb r3, [r0], #1
	ldrb r9, [r0], #256
	mov r3, r3, lsr #1
	add r3, r3, r9, lsr #1
	mov r3, r3, lsr #1
.Lcopy1_xy_rows:
	ldrb r7, [r0, #-1]
	ldrb r9, [r0], #256
	mov r7, r7, lsr #1
	add r7, r7, r9, lsr #1
	mov r7, r7, lsr #1
	add r3, r3, r7
	strb r3, [r1], #256
	subs r2, r2, #1
	moveq pc, lr
	ldrb r3, [r0, #-1]
	ldrb r9, [r0], #256
	mov r3, r3, lsr #1
	add r3, r3, r9, lsr #1
	mov r3, r3, lsr #1
	add r7, r7, r3
	strb r7, [r1], #256
	subs r2, r2, #1
	bne .Lcopy1_xy_rows
	mov pc, lr
	.size MobiclipDecodePicture, .-MobiclipDecodePicture
