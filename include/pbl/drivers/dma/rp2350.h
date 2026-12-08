/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/drivers/dma/driver.h>
#include <pbl/drivers/reset.h>
#include <pbl/kernel/irq.h>

#include <dt-bindings/dma/raspberrypi,rp2350-dma.h>

/**
 * @defgroup drivers_dma_rp2350 RP2350 DMA
 * @ingroup drivers_dma
 * @brief @ref drivers_dma controller of the Raspberry Pi RP2350.
 *
 * Independent DMA channels routed through @c DMA_IRQ_0. The configuration of a channel is its
 * priority (@c RP2350_DMA_PRIO_NORMAL or @c RP2350_DMA_PRIO_HIGH) optionally ORed with
 * @c RP2350_DMA_BSWAP, and request lines are the @c RP2350_DMA_DREQ_* values from
 * dt-bindings/dma/raspberrypi,rp2350-dma.h. Cyclic transfers use hardware address wrapping and
 * require @c buf_len to be a power of two (2 to 32768 bytes) and naturally aligned.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_dma_rp2350_cyclic {
  uintptr_t buf;
  size_t buf_len;
  enum pbl_dma_dir dir;
  bool active;
};
/** @endcond */

/** @brief RP2350 DMA controller. */
struct pbl_dma_rp2350 {
  /** DMA controller. */
  struct pbl_dma_controller ctrl;
  /** Registers. */
  uintptr_t base;
  /** Interrupt line (DMA_IRQ_0). */
  pbl_irq_t irq;
  /** Reset line. */
  struct pbl_reset rst;
  /** Per-channel cyclic transfer state. */
  struct pbl_dma_rp2350_cyclic *cyclic;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_dma_controller_ops pbl_dma_rp2350_ops;
int pbl_dma_rp2350_init(const struct pbl_device *dev);
void pbl_dma_rp2350_irq_handler(const struct pbl_dma_rp2350 *dma);
/** @endcond */

/**
 * @brief Define an RP2350 DMA controller.
 *
 * @param sym Symbol of the controller.
 * @param _name Name.
 * @param _base Register base address.
 * @param _irq Interrupt line (DMA_IRQ_0).
 * @param _rst Reset line, from PBL_RESET().
 * @param _channels Number of DMA channels.
 */
#define PBL_DMA_RP2350_DEFINE(sym, _name, _base, _irq, _rst, _channels)                         \
  PBL_DMA_CONTROLLER_STATE_DEFINE(sym, _channels);                                              \
  static struct pbl_dma_rp2350_cyclic sym##_cyclic[_channels];                                  \
  PBL_DEVICE_INSTANCE(sym, struct pbl_dma_rp2350, struct pbl_dma_controller, ctrl){             \
    .ctrl =                                                                                     \
        PBL_DMA_CONTROLLER_INIT(sym, _name, pbl_dma_rp2350_init, nullptr, &pbl_dma_rp2350_ops), \
    .base = (_base),                                                                            \
    .irq = (_irq),                                                                              \
    .rst = _rst,                                                                                \
    .cyclic = sym##_cyclic,                                                                     \
  };                                                                                            \
  PBL_IRQ_CONNECT_NUM(_irq, CONFIG_DMA_RP2350_IRQ_PRIO, pbl_dma_rp2350_irq_handler, &sym##_inst, 0)

/** @} */
