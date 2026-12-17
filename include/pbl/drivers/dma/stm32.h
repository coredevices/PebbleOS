/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/dma/driver.h>
#include <pbl/kernel/irq.h>

/**
 * @defgroup drivers_dma_stm32 STM32 DMA
 * @ingroup drivers_dma
 * @brief @ref drivers_dma controller of eight streams, each serving one of eight request lines.
 *
 * Consumers name the stream, the request line of the stream they take, from the reference
 * manual, and the configuration: the priority, @c DMA_SCR_PL_MASK.
 *
 * @code{.c}
 * static const struct pbl_dma_chan s_tx = PBL_DMA_CHAN(&s_dma2, 5, 1, 0x30000);
 * @endcode
 *
 * Each stream has its own interrupt line: the controller connects them all, with priority
 * @c CONFIG_DMA_STM32_IRQ_PRIO, and enables a stream's while a transfer with a callback runs.
 * Cyclic transfers run a ring of two periods, ended by the half and full transfer interrupts.
 * Buffers must be in memory the controller reaches: DMA1 does not reach the CCM RAM, nor the
 * peripherals on AHB1 and AHB2.
 * @{
 */

/** @brief Streams of a controller. */
#define PBL_DMA_STM32_NUM_STREAMS 8U

/** @brief Controller. */
struct pbl_dma_stm32 {
  /** DMA controller. */
  struct pbl_dma_controller ctrl;
  /** Registers. */
  uintptr_t base;
  /** Clock. */
  struct pbl_clk clk;
  /** Interrupt line of each stream. */
  pbl_irq_t irqs[PBL_DMA_STM32_NUM_STREAMS];
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_dma_controller_ops pbl_dma_stm32_ops;
int pbl_dma_stm32_init(const struct pbl_device *dev);

/** @brief A stream of the controller, as its interrupt handler gets it. */
struct pbl_dma_stm32_stream_irq {
  /** Controller. */
  const struct pbl_dma_stm32 *dmac;
  /** Stream, from 0. */
  uint8_t stream;
};

void pbl_dma_stm32_irq_handler(const struct pbl_dma_stm32_stream_irq *irq);

#define PBL_DMA_STM32_STREAM_IRQ(sym, _s, _line)                                                   \
  static const struct pbl_dma_stm32_stream_irq sym##_irq##_s = {&sym##_inst, _s};                  \
  PBL_IRQ_CONNECT_NUM(_line, CONFIG_DMA_STM32_IRQ_PRIO, pbl_dma_stm32_irq_handler, &sym##_irq##_s, \
                      0)
/** @endcond */

/**
 * @brief Define the controller.
 *
 * @param sym Symbol of the controller.
 * @param _name Name.
 * @param _base Registers.
 * @param _clk Clock, from PBL_CLK().
 * @param _i0 Interrupt line of stream 0, followed by those of streams 1 to 7.
 */
#define PBL_DMA_STM32_DEFINE(sym, _name, _base, _clk, _i0, _i1, _i2, _i3, _i4, _i5, _i6, _i7)     \
  PBL_DMA_CONTROLLER_STATE_DEFINE(sym, PBL_DMA_STM32_NUM_STREAMS);                                \
  PBL_DEVICE_INSTANCE(sym, struct pbl_dma_stm32, struct pbl_dma_controller, ctrl) = {             \
    .ctrl = PBL_DMA_CONTROLLER_INIT(sym, _name, pbl_dma_stm32_init, nullptr, &pbl_dma_stm32_ops), \
    .base = (_base),                                                                              \
    .clk = _clk,                                                                                  \
    .irqs = {_i0, _i1, _i2, _i3, _i4, _i5, _i6, _i7},                                             \
  };                                                                                              \
  PBL_DMA_STM32_STREAM_IRQ(sym, 0, _i0);                                                          \
  PBL_DMA_STM32_STREAM_IRQ(sym, 1, _i1);                                                          \
  PBL_DMA_STM32_STREAM_IRQ(sym, 2, _i2);                                                          \
  PBL_DMA_STM32_STREAM_IRQ(sym, 3, _i3);                                                          \
  PBL_DMA_STM32_STREAM_IRQ(sym, 4, _i4);                                                          \
  PBL_DMA_STM32_STREAM_IRQ(sym, 5, _i5);                                                          \
  PBL_DMA_STM32_STREAM_IRQ(sym, 6, _i6);                                                          \
  PBL_DMA_STM32_STREAM_IRQ(sym, 7, _i7)

/** @} */
