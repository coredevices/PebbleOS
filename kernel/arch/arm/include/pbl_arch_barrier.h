/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

// A DSB completes accesses, draining the write buffer that a device access on another bus could
// otherwise pass; a DMB only orders them. M-profile cores take the full-system option alone.
#define arch_mb()      __asm volatile("dsb 0xf" ::: "memory")
#define arch_rmb()     __asm volatile("dsb 0xf" ::: "memory")
#define arch_wmb()     __asm volatile("dsb 0xf" ::: "memory")
#define arch_dma_rmb() __asm volatile("dmb 0xf" ::: "memory")
#define arch_dma_wmb() __asm volatile("dmb 0xf" ::: "memory")
