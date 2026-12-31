/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

/*
 * Pure-code long-branch veneers in .alloy -> internal-flash __xip_* helpers.
 * Uses movw/movt/bx (zero PC-relative literal loads) so callers in .alloy can
 * reach internal flash with a single 4-byte `bl` without triggering GNU ld
 * `ldr.w pc, [pc]` veneers.
 */

	.syntax unified
	.thumb
	.section .text.xip_veneers,"ax",%progbits

	.macro XIP_VENEER name, target
	.global \name
	.type \name, %function
	.thumb_func
\name:
	movw	ip, #:lower16:\target
	movt	ip, #:upper16:\target
	bx	ip
	.size \name, . - \name
	.endm

	XIP_VENEER __xip_v_ldr,   __xip_ldr
	XIP_VENEER __xip_v_ldrb,  __xip_ldrb
	XIP_VENEER __xip_v_ldrsb, __xip_ldrsb
	XIP_VENEER __xip_v_ldrh,  __xip_ldrh
	XIP_VENEER __xip_v_ldrsh, __xip_ldrsh
	XIP_VENEER __xip_v_ldrd,  __xip_ldrd
	XIP_VENEER __xip_v_ldm,   __xip_ldm
