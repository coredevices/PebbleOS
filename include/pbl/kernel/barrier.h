/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/kernel/compiler.h>

#include <pbl_arch_barrier.h>

/**
 * @defgroup kernel_barrier Memory barriers
 * @ingroup kernel
 * @brief Ordering of memory and device accesses as other bus masters see them.
 *
 * Two kinds. pbl_mb(), pbl_rmb() and pbl_wmb() order memory against device accesses, which the
 * MMIO accessors do not: between filling memory a DMA engine reads and the register write that
 * starts it, and between reading the register that says it is done and reading what it wrote.
 * They wait for the accesses before them to complete, so a device write cannot pass memory writes
 * still in a write buffer. pbl_dma_rmb() and pbl_dma_wmb() are lighter and order accesses to
 * memory shared with a DMA engine among themselves: the fields of a descriptor before its
 * ownership bit, its ownership bit before its fields.
 *
 * @code{.c}
 * desc->addr = buf;
 * pbl_dma_wmb();
 * desc->ctrl = DESC_OWN;
 * pbl_wmb();
 * pbl_writel(TAIL, cfg->base + DMA_TAIL);
 *
 * if ((desc->ctrl & DESC_OWN) == 0U) {
 *   pbl_dma_rmb();
 *   len = desc->len;
 * }
 * @endcode
 *
 * Each barrier also stops the compiler from moving memory accesses across it.
 * @{
 */

/** @brief Complete earlier memory and device accesses before later ones. */
static PBL_ALWAYS_INLINE void pbl_mb(void) {
  arch_mb();
}

/** @brief Complete earlier memory and device reads before later accesses. */
static PBL_ALWAYS_INLINE void pbl_rmb(void) {
  arch_rmb();
}

/** @brief Complete earlier memory and device writes before later accesses. */
static PBL_ALWAYS_INLINE void pbl_wmb(void) {
  arch_wmb();
}

/** @brief Order earlier reads of memory shared with a DMA engine before later ones. */
static PBL_ALWAYS_INLINE void pbl_dma_rmb(void) {
  arch_dma_rmb();
}

/** @brief Order earlier writes to memory shared with a DMA engine before later ones. */
static PBL_ALWAYS_INLINE void pbl_dma_wmb(void) {
  arch_dma_wmb();
}

/** @} */
