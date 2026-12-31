; Edge filter of a decoded video frame: smooths the pixels on both sides of each 8-pixel block edge of the luma
; plane and of the two chroma planes when the step across the edge is small, and writes the frame to a second
; buffer on the way. Planes are 256 bytes per row; the two chroma planes share rows, the second one 128 bytes
; in. MobiclipFilterFrameEdges is the C-callable entry; the four routines under it take the argument block it builds on
; its stack in r0.
; Each routine's "Not compiled" line says why the compiler cannot have produced it. It rests on these facts about
; compiled code (the compile test in docs/decompiling.md):
;   - the compiler puts each function in .text; all of this sits in .rodata, among its tables;
;   - a compiled ARM function keeps r4-r11: every callee-saved register it writes is in its stmfd/ldmfd list. r12
;     is never in that list, and r0-r3 only all four for a variable argument list (r1-r3 with lr, in the DSi
;     builds, for a function of six arguments);
;   - the compiler places constant tables in .rodata apart from the code and loads their address from a literal
;     pool; it never makes an address with `add rX, pc, #imm`, and it never emits a conditional call (`blne`).

	.section .rodata, text		; code and its tables, in .rodata

; MobiclipFilterFrameEdges(args): filters a frame. args is 9 words: 0 the luma source, 1 the chroma source, 2 the luma
; destination, 3 the chroma destination, 4 the width, 5 the height, 6 the filter strength (12 to 48), 7 the
; clamp table (64 zeros, 0..255, 64 times 255), 8 one to filter only the edges between columns. It looks up the
; two thresholds of the strength, then filters the luma plane at full size and each chroma plane at half the
; width and height: the edges between columns while copying to the destination, then, unless args[8] is 1, the
; edges between rows in the destination.
; Block on the stack for the routines it calls: 0 source, 4 destination, 8 width, 12 height, 16 the edge
; threshold in bits 0-7 and the side threshold in bits 8-15, 20 the clamp table's entry for 0 (64 bytes in).
; Not compiled: reads its two byte tables (after its code) through `add rX, pc, #imm`, and calls through blne.
	.global MobiclipFilterFrameEdges
	.type MobiclipFilterFrameEdges, @function
MobiclipFilterFrameEdges:
	stmfd sp!, {r4, r5, r6, r7, r8, r9, lr}
	sub sp, sp, #24
	mov r4, r0
	ldr r5, [r4, #24]			; strength
.Ledge_threshold_base:
	add r6, pc, #.Ledge_thresholds - 12 - (.Ledge_threshold_base + 8)
	ldrb r6, [r6, r5]
.Lside_threshold_base:
	add r7, pc, #.Lside_thresholds - 12 - (.Lside_threshold_base + 8)
	ldrb r7, [r7, r5]
	orr r6, r6, r7, lsl #8
	str r6, [sp, #16]
	ldr r5, [r4]
	ldr r6, [r4, #8]
	ldr r7, [r4, #16]
	ldr r8, [r4, #20]
	ldr r9, [r4, #28]
	str r5, [sp]				; luma
	str r6, [sp, #4]
	str r7, [sp, #8]
	str r8, [sp, #12]
	add r9, r9, #64
	str r9, [sp, #20]
	mov r0, sp
	bl MobiclipFilterLumaColumnEdges
	ldr r0, [r4, #32]
	cmp r0, #1
	movne r0, sp
	blne MobiclipFilterLumaRowEdges
	ldr r5, [r4, #4]
	ldr r6, [r4, #12]
	ldr r7, [r4, #16]
	ldr r8, [r4, #20]
	str r5, [sp]				; first chroma plane, half size
	str r6, [sp, #4]
	mov r7, r7, asr #1
	mov r8, r8, asr #1
	str r7, [sp, #8]
	str r8, [sp, #12]
	mov r0, sp
	bl MobiclipFilterChromaColumnEdges
	ldr r0, [r4, #32]
	cmp r0, #1
	movne r0, sp
	blne MobiclipFilterChromaRowEdges
	ldr r5, [r4, #4]
	ldr r6, [r4, #12]
	add r5, r5, #128			; second chroma plane
	add r6, r6, #128
	str r5, [sp]
	str r6, [sp, #4]
	mov r0, sp
	bl MobiclipFilterChromaColumnEdges
	ldr r0, [r4, #32]
	cmp r0, #1
	movne r0, sp
	blne MobiclipFilterChromaRowEdges
	add sp, sp, #24
	ldmfd sp!, {r4, r5, r6, r7, r8, r9, pc}
	.size MobiclipFilterFrameEdges, .-MobiclipFilterFrameEdges

; Largest step across a block edge that is still filtered, by strength 12 to 48 (0: no filtering).
.Ledge_thresholds:
	.byte 0, 0, 0, 0, 3, 4, 5, 5, 6, 7, 8, 10, 11, 13, 15, 17, 19, 22, 25, 29
	.byte 33, 38, 44, 50, 57, 66, 75, 86, 98, 112, 128, 147, 168, 192, 219, 251, 255

; Largest step between two pixels on one side of an edge that is still filtered, by strength 12 to 48.
.Lside_thresholds:
	.byte 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8
	.byte 9, 9, 10, 11, 11, 12, 12, 13, 13, 14, 14, 15, 15, 16, 16, 17, 17, 18
	.byte 0, 0

; MobiclipFilterLumaColumnEdges(block in r0): copies the luma plane from block.source to block.destination, filtering the edges
; between columns 7 and 8 of each block. On each side of an edge are an edge pixel (next to it), an inner pixel
; and an outer pixel. The filter acts when the two edge pixels differ by less than the edge threshold and each
; edge pixel differs from its inner pixel by less than the side threshold: the edge pixels become their mean
; plus and minus ((inner before - inner after + 4) >> 3) (through the clamp table), and an inner pixel becomes
; the mean of its outer pixel and that mean when the outer pixel differs from the edge pixel by less than the
; side threshold. Keeps r4-r12.
; Not compiled: saves r12 with the callee-saved registers, and pushes and pops single words inside its loop.
	.global MobiclipFilterLumaColumnEdges
	.type MobiclipFilterLumaColumnEdges, @function
MobiclipFilterLumaColumnEdges:
	stmfd sp!, {r4, r5, r6, r7, r8, r9, r10, r11, r12, lr}
	ldr lr, [r0, #16]			; thresholds
	ldr r12, [r0, #20]			; clamp table
	ldr r1, [r0, #4]			; destination
	ldr r11, [r0]				; source
	ldr r3, [r0, #12]			; rows
	ldr r2, [r11], #4
	ldr r10, [r0, #8]			; width
	str r3, [sp, #-4]!
	str r2, [r1], #4			; columns 0-3 as they are
	sub r10, r10, #8
.Lluma_columns_next:
	str r10, [sp, #-4]!
	ldrb r2, [r11], #1
	ldrb r3, [r11], #1			; outer before
	ldrb r4, [r11], #1			; inner before
	ldrb r5, [r11], #1			; edge before
	ldrb r6, [r11], #1			; edge after
	ldrb r7, [r11], #1			; inner after
	ldrb r8, [r11], #1			; outer after
	and r9, lr, #255
	subs r10, r5, r6
	rsblt r10, r10, #0
	cmp r10, r9
	bge .Lluma_columns_store
	subs r10, r4, r5
	rsblt r10, r10, #0
	cmp r10, lr, lsr #8
	bge .Lluma_columns_store
	subs r10, r7, r6
	rsblt r10, r10, #0
	cmp r10, lr, lsr #8
	bge .Lluma_columns_store
	add r10, r5, r6
	add r10, r10, #1
	subs r9, r3, r5
	sub r5, r4, r7
	add r5, r5, #4
	mov r5, r5, asr #3
	rsblt r9, r9, #0
	cmp r9, lr, lsr #8
	addlt r4, r3, r10, asr #1
	addlt r4, r4, #1
	movlt r4, r4, asr #1
	subs r9, r8, r6
	rsblt r9, r9, #0
	cmp r9, lr, lsr #8
	addlt r7, r8, r10, asr #1
	addlt r7, r7, #1
	movlt r7, r7, asr #1
	rsb r6, r5, r10, asr #1
	ldrb r6, [r12, r6]
	add r5, r5, r10, asr #1
	ldrb r5, [r12, r5]
.Lluma_columns_store:
	ldrb r9, [r11], #1
	orr r2, r2, r3, lsl #8
	orr r2, r2, r4, lsl #16
	orr r2, r2, r5, lsl #24
	orr r6, r6, r7, lsl #8
	orr r6, r6, r8, lsl #16
	orr r6, r6, r9, lsl #24
	stmia r1!, {r2, r6}
	ldr r10, [sp], #4
	subs r10, r10, #8
	bne .Lluma_columns_next
	ldr r3, [sp], #4
	ldr r2, [r11], #4
	ldr r10, [r0, #8]
	add r11, r11, #256
	str r2, [r1], #260			; last four columns, then the next row
	sub r11, r11, r10
	sub r1, r1, r10
	subs r3, r3, #1
	ldrne r2, [r11], #4
	strne r3, [sp, #-4]!
	subne r10, r10, #8
	strne r2, [r1], #4
	bne .Lluma_columns_next
	ldmfd sp!, {r4, r5, r6, r7, r8, r9, r10, r11, r12, pc}
	.size MobiclipFilterLumaColumnEdges, .-MobiclipFilterLumaColumnEdges

; MobiclipFilterLumaRowEdges(block in r0): filters the edges between rows 7 and 8 of each block of the luma plane in
; block.destination, in place, with the rule of MobiclipFilterLumaColumnEdges applied down each column. Keeps r4-r12.
; Not compiled: saves r12 with the callee-saved registers.
	.global MobiclipFilterLumaRowEdges
	.type MobiclipFilterLumaRowEdges, @function
MobiclipFilterLumaRowEdges:
	stmfd sp!, {r4, r5, r6, r7, r8, r9, r10, r11, r12, lr}
	ldr r1, [r0, #8]			; width
	ldr r2, [r0, #12]			; height
	ldr r3, [r0, #16]			; thresholds
	ldr r4, [r0, #20]			; clamp table
	ldr r0, [r0, #4]			; destination
	mov r5, r1
	add r0, r0, #2048			; row 8
	subs r2, r2, #8
.Lluma_rows_next:
	ldrb r7, [r0, #-256]			; edge before
	ldrb r8, [r0]				; edge after
	ldrb r6, [r0, #-512]			; inner before
	ldrb r9, [r0, #256]			; inner after
	and lr, r3, #255
	subs r10, r7, r8
	rsblt r10, r10, #0
	cmp r10, lr
	bge .Lluma_rows_skip
	subs r10, r6, r7
	rsblt r10, r10, #0
	cmp r10, r3, lsr #8
	bge .Lluma_rows_skip
	subs r10, r8, r9
	rsblt r10, r10, #0
	cmp r10, r3, lsr #8
	bge .Lluma_rows_skip
	ldrb r12, [r0, #-768]			; outer before
	ldrb lr, [r0, #512]			; outer after
	sub r6, r6, r9
	add r9, r7, r8
	add r6, r6, #4
	add r9, r9, #1
	mov r9, r9, asr #1
	adds r10, r9, r6, asr #3
	subs r11, r9, r6, asr #3
	ldrb r10, [r4, r10]
	ldrb r11, [r4, r11]
	add r9, r9, #1
	subs r7, r12, r7
	rsblt r7, r7, #0
	cmp r7, r3, lsr #8
	addlt r12, r12, r9
	movlt r12, r12, asr #1
	strltb r12, [r0, #-512]
	subs r8, lr, r8
	rsblt r8, r8, #0
	cmp r8, r3, lsr #8
	addlt lr, lr, r9
	movlt lr, lr, asr #1
	strltb lr, [r0, #256]
	strb r10, [r0, #-256]
	strb r11, [r0]
.Lluma_rows_skip:
	add r0, r0, #1
	subs r5, r5, #1
	bne .Lluma_rows_next
	add r0, r0, #2048			; next block row
	sub r0, r0, r1
	mov r5, r1
	subs r2, r2, #8
	bne .Lluma_rows_next
	ldmfd sp!, {r4, r5, r6, r7, r8, r9, r10, r11, r12, pc}
	.size MobiclipFilterLumaRowEdges, .-MobiclipFilterLumaRowEdges

; MobiclipFilterChromaColumnEdges(block in r0): copies a chroma plane from block.source to block.destination, filtering the edges
; between columns 7 and 8 of each block as MobiclipFilterLumaColumnEdges does, but changing only the two edge
; pixels. Keeps r4-r12.
; Not compiled: saves r12 with the callee-saved registers, and pushes and pops single words inside its loop.
	.global MobiclipFilterChromaColumnEdges
	.type MobiclipFilterChromaColumnEdges, @function
MobiclipFilterChromaColumnEdges:
	stmfd sp!, {r4, r5, r6, r7, r8, r9, r10, r11, r12, lr}
	ldr lr, [r0, #16]			; thresholds
	ldr r12, [r0, #20]			; clamp table
	ldr r1, [r0, #4]			; destination
	ldr r11, [r0]				; source
	ldr r3, [r0, #12]			; rows
	ldr r2, [r11], #4
	ldr r10, [r0, #8]			; width
	str r3, [sp, #-4]!
	str r2, [r1], #4			; columns 0-3 as they are
	sub r10, r10, #8
.Lchroma_columns_next:
	str r10, [sp, #-4]!
	ldrb r2, [r11], #1
	ldrb r3, [r11], #1
	ldrb r4, [r11], #1			; inner before
	ldrb r5, [r11], #1			; edge before
	ldrb r6, [r11], #1			; edge after
	ldrb r7, [r11], #1			; inner after
	ldrb r8, [r11], #1
	and r9, lr, #255
	subs r10, r5, r6
	rsblt r10, r10, #0
	cmp r10, r9
	bge .Lchroma_columns_store
	subs r10, r4, r5
	rsblt r10, r10, #0
	cmp r10, lr, lsr #8
	bge .Lchroma_columns_store
	subs r10, r7, r6
	rsblt r10, r10, #0
	cmp r10, lr, lsr #8
	bge .Lchroma_columns_store
	add r10, r5, r6
	add r10, r10, #1
	sub r9, r4, r7
	add r9, r9, #4
	mov r9, r9, asr #3
	add r5, r9, r10, asr #1
	ldrb r5, [r12, r5]
	rsb r6, r9, r10, asr #1
	ldrb r6, [r12, r6]
.Lchroma_columns_store:
	ldrb r9, [r11], #1
	orr r2, r2, r3, lsl #8
	orr r2, r2, r4, lsl #16
	orr r2, r2, r5, lsl #24
	orr r6, r6, r7, lsl #8
	orr r6, r6, r8, lsl #16
	orr r6, r6, r9, lsl #24
	stmia r1!, {r2, r6}
	ldr r10, [sp], #4
	subs r10, r10, #8
	bne .Lchroma_columns_next
	ldr r3, [sp], #4
	ldr r2, [r11], #4
	ldr r10, [r0, #8]
	add r11, r11, #256
	str r2, [r1], #260			; last four columns, then the next row
	sub r11, r11, r10
	sub r1, r1, r10
	subs r3, r3, #1
	ldrne r2, [r11], #4
	strne r3, [sp, #-4]!
	subne r10, r10, #8
	strne r2, [r1], #4
	bne .Lchroma_columns_next
	ldmfd sp!, {r4, r5, r6, r7, r8, r9, r10, r11, r12, pc}
	.size MobiclipFilterChromaColumnEdges, .-MobiclipFilterChromaColumnEdges

; MobiclipFilterChromaRowEdges(block in r0): filters the edges between rows 7 and 8 of each block of a chroma plane in
; block.destination, in place, changing only the two edge pixels. Keeps r4-r12.
; Not compiled: saves r12 with the callee-saved registers though it never writes it.
	.global MobiclipFilterChromaRowEdges
	.type MobiclipFilterChromaRowEdges, @function
MobiclipFilterChromaRowEdges:
	stmfd sp!, {r4, r5, r6, r7, r8, r9, r10, r11, r12, lr}
	ldr r1, [r0, #8]			; width
	ldr r2, [r0, #12]			; height
	ldr r3, [r0, #16]			; thresholds
	ldr r4, [r0, #20]			; clamp table
	ldr r0, [r0, #4]			; destination
	mov r5, r1
	add r0, r0, #2048			; row 8
	subs r2, r2, #8
.Lchroma_rows_next:
	ldrb r7, [r0, #-256]			; edge before
	ldrb r8, [r0]				; edge after
	ldrb r6, [r0, #-512]			; inner before
	ldrb r9, [r0, #256]			; inner after
	and lr, r3, #255
	subs r10, r7, r8
	rsblt r10, r10, #0
	cmp r10, lr
	bge .Lchroma_rows_skip
	subs r10, r6, r7
	rsblt r10, r10, #0
	cmp r10, r3, lsr #8
	bge .Lchroma_rows_skip
	subs r10, r8, r9
	rsblt r10, r10, #0
	cmp r10, r3, lsr #8
	bge .Lchroma_rows_skip
	sub r6, r6, r9
	add r9, r7, r8
	add r6, r6, #4
	add r9, r9, #1
	mov r9, r9, asr #1
	adds r10, r9, r6, asr #3
	ldrb r10, [r4, r10]
	subs r11, r9, r6, asr #3
	ldrb r11, [r4, r11]
	subs r5, r5, #1
	strb r10, [r0, #-256]
	strb r11, [r0], #1
	bne .Lchroma_rows_next
	add r0, r0, #2048			; next block row
	sub r0, r0, r1
	mov r5, r1
	subs r2, r2, #8
	bne .Lchroma_rows_next
	ldmfd sp!, {r4, r5, r6, r7, r8, r9, r10, r11, r12, pc}
.Lchroma_rows_skip:
	add r0, r0, #1
	subs r5, r5, #1
	bne .Lchroma_rows_next
	add r0, r0, #2048
	sub r0, r0, r1
	mov r5, r1
	subs r2, r2, #8
	bne .Lchroma_rows_next
	ldmfd sp!, {r4, r5, r6, r7, r8, r9, r10, r11, r12, pc}
	.size MobiclipFilterChromaRowEdges, .-MobiclipFilterChromaRowEdges
