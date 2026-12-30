/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/dma/driver.h>
#include <pbl/kernel/irq.h>
#include <pbl/util/misc.h>

/**
 * @defgroup drivers_dma_stm32_bdma STM32 BDMA
 * @ingroup drivers_dma
 * @brief @ref drivers_dma controller made of a DMAMUX request router and the channel DMA
 * controllers behind it: the BDMA of the STM32H7, behind DMAMUX2, or the DMA1 and DMA2 of the
 * STM32G4, behind DMAMUX1.
 *
 * Consumers name the request lines of the DMAMUX, from the reference manual, in the devicetree.
 * The first slave configuration of a request binds it to a free channel of the DMAMUX, which it
 * keeps: the channels of the DMAMUX are those of its controllers, in order, and the class keeps
 * state for them alone.
 * The configuration of a channel is the priority, bits 16 and 17 as for the DMA1 and DMA2 of the
 * STM32H7.
 *
 * Each channel has its own interrupt line: the controller connects them all, with priority
 * @c CONFIG_DMA_STM32_BDMA_IRQ_PRIO, and enables a channel's while a transfer with a callback
 * runs. Cyclic transfers run a ring of two periods, ended by the half and full transfer
 * interrupts. Buffers must be in memories the controllers reach: for the BDMA of the STM32H7,
 * those of the D3 domain, as the SRAM4.
 * @{
 */

/** @brief Channel state. */
struct pbl_dma_stm32_bdma_chan {
  /** Request bound to the channel, 0 when free. */
  uint8_t request;
  /** Priority, a value of the PL field. */
  uint8_t priority;
};

/** @brief A channel controller behind the DMAMUX. */
struct pbl_dma_stm32_bdma_dmac {
  /** Registers. */
  uintptr_t base;
  /** Clock. */
  struct pbl_clk clk;
  /** Interrupt line of each channel. */
  const pbl_irq_t *irqs;
  /** Number of channels. */
  uint8_t num_channels;
};

/** @brief Controller. */
struct pbl_dma_stm32_bdma {
  /** DMA controller. */
  struct pbl_dma_controller ctrl;
  /** DMAMUX registers. */
  uintptr_t mux;
  /** DMAMUX clock, @ref PBL_CLK_NONE when it has none of its own. */
  struct pbl_clk mux_clk;
  /** Channel controllers, in the order of the channels of the DMAMUX. */
  const struct pbl_dma_stm32_bdma_dmac *dmacs;
  /** Number of channel controllers. */
  uint8_t num_dmacs;
  /** State of each channel of the DMAMUX. */
  struct pbl_dma_stm32_bdma_chan *chans;
  /** Number of channels of the DMAMUX. */
  uint8_t num_channels;
  /** Request lines of the DMAMUX, 0 being none. */
  uint8_t num_requests;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_dma_controller_ops pbl_dma_stm32_bdma_ops;
int pbl_dma_stm32_bdma_init(const struct pbl_device *dev);

/** @brief An interrupt line of the controller, as its handler gets it. */
struct pbl_dma_stm32_bdma_irq {
  /** Controller. */
  const struct pbl_dma_stm32_bdma *dma;
  /** Interrupt line. */
  pbl_irq_t irq;
};

void pbl_dma_stm32_bdma_irq_handler(const struct pbl_dma_stm32_bdma_irq *irq);

#define PBL_DMA_STM32_BDMA_STATE_(sym, _num_channels)  \
  PBL_DMA_CONTROLLER_STATE_DEFINE(sym, _num_channels); \
  static struct pbl_dma_stm32_bdma_chan sym##_chans[_num_channels]

#define PBL_DMA_STM32_BDMA_DMAC_(sym, _n, _base)  \
  .base = (_base), .irqs = sym##_dmac##_n##_irqs, \
  .num_channels = PBL_ARRAY_SIZE(sym##_dmac##_n##_irqs)

#define PBL_DMA_STM32_BDMA_INST_(sym, _name, _mux, _num_requests, ...)                     \
  PBL_DEVICE_INSTANCE(sym, struct pbl_dma_stm32_bdma, struct pbl_dma_controller, ctrl) = { \
    .ctrl = PBL_DMA_CONTROLLER_INIT(sym, _name, pbl_dma_stm32_bdma_init, nullptr,          \
                                    &pbl_dma_stm32_bdma_ops),                              \
    .mux = (_mux),                                                                         \
    .mux_clk = __VA_ARGS__,                                                                \
    .dmacs = sym##_dmacs,                                                                  \
    .num_dmacs = PBL_ARRAY_SIZE(sym##_dmacs),                                              \
    .chans = sym##_chans,                                                                  \
    .num_channels = PBL_ARRAY_SIZE(sym##_chans),                                           \
    .num_requests = (_num_requests),                                                       \
  }
/** @endcond */

/** @brief The interrupt line of each channel of a channel controller, from channel 0. */
#define PBL_DMA_STM32_BDMA_IRQS(...) {__VA_ARGS__}

/**
 * @brief Connect an interrupt line of the controller.
 *
 * @param sym Symbol of the controller.
 * @param _irq Interrupt line.
 */
#define PBL_DMA_STM32_BDMA_IRQ(sym, _irq)                                                   \
  extern const struct pbl_dma_stm32_bdma sym##_inst;                                        \
  static const struct pbl_dma_stm32_bdma_irq sym##_irq##_irq = {&sym##_inst, _irq};         \
  PBL_IRQ_CONNECT_NUM(_irq, CONFIG_DMA_STM32_BDMA_IRQ_PRIO, pbl_dma_stm32_bdma_irq_handler, \
                      &sym##_irq##_irq, 0);

/**
 * @brief Define the controller, with one channel controller behind the DMAMUX.
 *
 * @param sym Symbol of the controller.
 * @param _name Name.
 * @param _mux DMAMUX registers.
 * @param _mux_clk DMAMUX clock, from PBL_CLK(), or @ref PBL_CLK_NONE.
 * @param _num_requests Request lines of the DMAMUX, 0 being none.
 * @param _base Registers of the channel controller.
 * @param _clk Its clock, from PBL_CLK().
 * @param _connect PBL_DMA_STM32_BDMA_IRQ() of each of its interrupt lines.
 * @param _irqs PBL_DMA_STM32_BDMA_IRQS() of the interrupt line of each of its channels.
 */
#define PBL_DMA_STM32_BDMA_DEFINE(sym, _name, _mux, _mux_clk, _num_requests, _base, _clk, \
                                  _connect, _irqs)                                        \
  static const pbl_irq_t sym##_dmac0_irqs[] = _irqs;                                      \
  static const struct pbl_dma_stm32_bdma_dmac sym##_dmacs[] = {                           \
    {PBL_DMA_STM32_BDMA_DMAC_(sym, 0, _base), .clk = _clk},                               \
  };                                                                                      \
  PBL_DMA_STM32_BDMA_STATE_(sym, PBL_ARRAY_SIZE(sym##_dmac0_irqs));                       \
  _connect PBL_DMA_STM32_BDMA_INST_(sym, _name, _mux, _num_requests, _mux_clk)

/**
 * @brief Define the controller, with two channel controllers behind the DMAMUX.
 *
 * As PBL_DMA_STM32_BDMA_DEFINE(), with the registers, clock and PBL_DMA_STM32_BDMA_IRQ() of each
 * channel controller, in the order of the channels of the DMAMUX, then the
 * PBL_DMA_STM32_BDMA_IRQS() of each.
 */
#define PBL_DMA_STM32_BDMA_DEFINE2(sym, _name, _mux, _mux_clk, _num_requests, _base0, _clk0,      \
                                   _connect0, _base1, _clk1, _connect1, _irqs0, _irqs1)           \
  static const pbl_irq_t sym##_dmac0_irqs[] = _irqs0;                                             \
  static const pbl_irq_t sym##_dmac1_irqs[] = _irqs1;                                             \
  static const struct pbl_dma_stm32_bdma_dmac sym##_dmacs[] = {                                   \
    {PBL_DMA_STM32_BDMA_DMAC_(sym, 0, _base0), .clk = _clk0},                                     \
    {PBL_DMA_STM32_BDMA_DMAC_(sym, 1, _base1), .clk = _clk1},                                     \
  };                                                                                              \
  PBL_DMA_STM32_BDMA_STATE_(sym,                                                                  \
                            PBL_ARRAY_SIZE(sym##_dmac0_irqs) + PBL_ARRAY_SIZE(sym##_dmac1_irqs)); \
  _connect0 _connect1 PBL_DMA_STM32_BDMA_INST_(sym, _name, _mux, _num_requests, _mux_clk)

/** @} */
