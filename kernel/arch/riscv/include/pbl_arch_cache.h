/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <pbl/kernel/compiler.h>

// FENCE.I (Zifencei) makes earlier stores visible to the instruction fetch of this hart, caches
// included
static PBL_ALWAYS_INLINE void arch_icache_sync_range(uintptr_t addr, size_t size) {
  (void)addr;
  (void)size;
  __asm volatile("fence.i" ::: "memory");
}
