/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

/*
 * Internal-flash load trampolines for nRF52840 Erratum [216] (QSPI XIP race).
 *
 * Fast path: probes the 2-way 16-set x 64-byte SRAM cache (__xip_cache) inline
 * without pushing VFP registers, issuing dsb/isb, or making a C call.
 *
 * Slow path (cache miss, cross-line access, non-.alloy address, or ldm):
 * preserves caller registers (including VFP when CONTROL.FPCA=1), enforces
 * 8-byte AAPCS stack alignment, and delegates to the pbl_flash_read() C
 * helpers in xip_load.c so the CPU never issues a D-bus read against QSPI XIP
 * while running .alloy code.
 */

	.syntax unified
	.thumb
	.section .text.xip_load,"ax",%progbits

	.macro XIP_CALL_C cfunc
	mov	r4, sp
	bic	r3, r4, #7
	mov	sp, r3
#ifdef __VFP_FP__
	mrs	r5, control
	tst	r5, #4
	beq	1f
	vpush	{s0-s15}
	vmrs	r3, fpscr
	push	{r3, r5}
1:
#endif
	dsb	sy
	isb
	bl	\cfunc
	dsb	sy
#ifdef __VFP_FP__
	tst	r5, #4
	beq	2f
	pop	{r3, r5}
	vmsr	fpscr, r3
	vpop	{s0-s15}
2:
#endif
	mov	sp, r4
	.endm

	/*
	 * Probe __xip_cache (tags[16][2] at +0, lines[16][2][64] at +128).
	 * On entry: r0 = address (preserved on miss), r1/r2/r3/ip scratch.
	 * On hit: falls through with ip = &__xip_cache + set*128 + way*64 + off
	 *         so [ip, #128] points to __xip_cache.lines[set][way][off].
	 * On miss or cross-line: branches to \miss_lbl with r0 untouched.
	 */
	.macro XIP_CACHE_PROBE max_off, miss_lbl
	and	r2, r0, #63
	.if \max_off < 63
	cmp	r2, #\max_off
	bhi	\miss_lbl
	.endif
	bic	r1, r0, #63
	cbz	r1, \miss_lbl
	ubfx	r3, r0, #6, #4
	movw	ip, #:lower16:__xip_cache
	movt	ip, #:upper16:__xip_cache
	add	r2, r2, r3, lsl #7
	sub	r2, r2, r3, lsl #3
	add	ip, ip, r3, lsl #3
	ldr	r3, [ip, #0]
	cmp	r3, r1
	beq	9f
	ldr	r3, [ip, #4]
	cmp	r3, r1
	bne	\miss_lbl
	add	r2, r2, #64
9:
	add	ip, ip, r2
	.endm

	.macro XIP_SINGLE_HELPER name, cfunc, load_op, max_off
	.global \name
	.type \name, %function
	.thumb_func
\name:
	push	{r1, r2, r3}
	XIP_CACHE_PROBE \max_off, 8f
	\load_op r0, [ip, #128]
	pop	{r1, r2, r3}
	bx	lr
8:
	push	{r4, r5, lr}
	XIP_CALL_C \cfunc
	pop	{r4, r5, lr}
	pop	{r1, r2, r3}
	bx	lr
	.size \name, . - \name
	.endm

	XIP_SINGLE_HELPER __xip_ldr,   __xip_c_ldr,   ldr,   60
	XIP_SINGLE_HELPER __xip_ldrb,  __xip_c_ldrb,  ldrb,  63
	XIP_SINGLE_HELPER __xip_ldrsb, __xip_c_ldrsb, ldrsb, 63
	XIP_SINGLE_HELPER __xip_ldrh,  __xip_c_ldrh,  ldrh,  62
	XIP_SINGLE_HELPER __xip_ldrsh, __xip_c_ldrsh, ldrsh, 62

	.global __xip_ldrd
	.type __xip_ldrd, %function
	.thumb_func
__xip_ldrd:
	push	{r2, r3}
	XIP_CACHE_PROBE 56, 8f
	ldr	r0, [ip, #128]
	ldr	r1, [ip, #132]
	pop	{r2, r3}
	bx	lr
8:
	push	{r4, r5, lr}
	XIP_CALL_C __xip_c_ldrd
	pop	{r4, r5, lr}
	pop	{r2, r3}
	bx	lr
	.size __xip_ldrd, . - __xip_ldrd

	.global __xip_ldm
	.type __xip_ldm, %function
	.thumb_func
__xip_ldm:
	push	{r3, r4, r5, lr}
	XIP_CALL_C __xip_c_ldm
	pop	{r3, r4, r5, lr}
	bx	lr
	.size __xip_ldm, . - __xip_ldm
