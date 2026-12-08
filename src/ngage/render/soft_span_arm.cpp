// soft_span_arm.cpp - ARM (ARMv4T, ARM state) span loops for SoftRaster.
//
// The world's opaque geometry is almost all depth-tested, depth-writing,
// textured spans (soft_raster.cpp asmZW), so those two loops are written by
// hand: one per texture width (log2 1..7) so the column shift is an
// immediate, which leaves enough registers for everything else (ldrh on
// ARMv4 cannot scale an index register, so the texel offset is built with
// shifted adds). Per drawn pixel: 13 instructions (14 with the colour key),
// 7 for a pixel that fails the depth test.
//
// Arguments: r0 = const rd::SpanArgs * (layout checked in soft_raster.cpp):
//   0 dst, 4 depthOffset, 8 count, 12 u, 16 v, 20 z, 24 du, 28 dv, 32 dz,
//   36 tex, 40 lw, 44 lh
// Registers in the loop:
//   r0 dst  r1 depth offset  r2 end  r3 u  r4 v  r5 z  r6 du  r7 dv  r8 dz
//   r9 tex  r10 32 - lh  r11/r12/lr scratch
// SoftRaster::SelfTest compares these with the C spans at start.
#if defined(__arm__) && !defined(NGAGE_SOFT_RASTER_NO_ASM)

__asm__(
"	.text\n"
"	.arm\n"
"	.align 2\n"

// ZW_LOOP lw, key: the loop for one texture width; returns to the caller.
"	.macro ZW_LOOP lw, key\n"
"1:\n"
"	ldrh  r11, [r0, r1]\n"              // stored depth
"	mov   r12, r5, lsr #8\n"            // this pixel's depth
"	cmp   r12, r11\n"
"	blo   2f\n"                         // depth test: >= passes
"	mov   r11, r4, lsr r10\n"           // row = v >> (32 - lh)
"	mov   lr, r3, lsr #(32 - \\lw)\n"   // column = u >> (32 - lw)
"	add   r11, lr, r11, lsl #\\lw\n"    // texel index
"	add   r11, r9, r11, lsl #1\n"
"	ldrh  r11, [r11]\n"
"	.if \\key\n"
"	cmp   r11, #0\n"
"	beq   2f\n"                         // texel 0: transparent, no writes
"	.endif\n"
"	strh  r12, [r0, r1]\n"
"	strh  r11, [r0]\n"
"2:\n"
"	add   r3, r3, r6\n"
"	add   r4, r4, r7\n"
"	add   r5, r5, r8\n"
"	add   r0, r0, #2\n"
"	cmp   r0, r2\n"
"	blo   1b\n"
"	ldmfd sp!, {r4-r11, lr}\n"
"	bx    lr\n"
"	.endm\n"

// SPAN_FN name, key: load the arguments, dispatch on lw.
"	.macro SPAN_FN name, key\n"
"	.global \\name\n"
"	.type \\name, %function\n"
"\\name:\n"
"	stmfd sp!, {r4-r11, lr}\n"
"	mov   r12, r0\n"
"	ldr   r0, [r12, #0]\n"
"	ldr   r1, [r12, #4]\n"
"	ldr   r2, [r12, #8]\n"
"	ldr   r3, [r12, #12]\n"
"	ldr   r4, [r12, #16]\n"
"	ldr   r5, [r12, #20]\n"
"	ldr   r6, [r12, #24]\n"
"	ldr   r7, [r12, #28]\n"
"	ldr   r8, [r12, #32]\n"
"	ldr   r9, [r12, #36]\n"
"	ldr   r11, [r12, #40]\n"
"	ldr   r10, [r12, #44]\n"
"	rsb   r10, r10, #32\n"
"	cmp   r2, #0\n"
"	ble   9f\n"
"	add   r2, r0, r2, lsl #1\n"         // end pointer
"	sub   r11, r11, #1\n"
"	cmp   r11, #6\n"
"	bhi   9f\n"                         // lw outside 1..7: nothing (the caller checks)
"	add   pc, pc, r11, lsl #2\n"
"	nop\n"
"	b     11f\n"
"	b     12f\n"
"	b     13f\n"
"	b     14f\n"
"	b     15f\n"
"	b     16f\n"
"	b     17f\n"
"9:\n"
"	ldmfd sp!, {r4-r11, lr}\n"
"	bx    lr\n"
"11:\n"
"	ZW_LOOP 1, \\key\n"
"12:\n"
"	ZW_LOOP 2, \\key\n"
"13:\n"
"	ZW_LOOP 3, \\key\n"
"14:\n"
"	ZW_LOOP 4, \\key\n"
"15:\n"
"	ZW_LOOP 5, \\key\n"
"16:\n"
"	ZW_LOOP 6, \\key\n"
"17:\n"
"	ZW_LOOP 7, \\key\n"
"	.size \\name, . - \\name\n"
"	.endm\n"

"	SPAN_FN ng_span_zw_tex, 0\n"
"	SPAN_FN ng_span_zw_tex_key, 1\n"
"	.purgem SPAN_FN\n"
"	.purgem ZW_LOOP\n"
);

#endif
