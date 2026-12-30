/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/can/driver.h>
#include <pbl/drivers/clk.h>
#include <pbl/drivers/pinctrl.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/work.h>

/**
 * @defgroup drivers_can_stm32_bxcan STM32 bxCAN
 * @ingroup drivers_can
 * @brief @ref drivers_can driver for the bxCAN controller of the STM32, and for the controllers
 * that take its registers.
 *
 * Classic CAN, three frames in flight, sent in the order they were queued. The acceptance filters
 * are those of the hardware, a bank each.
 * @{
 */

/** @brief Acceptance filters: the banks a controller has to itself. */
#define PBL_CAN_STM32_BXCAN_NUM_FILTERS 14U

/** @brief Transmit mailboxes. */
#define PBL_CAN_STM32_BXCAN_NUM_MAILBOXES 3U

/** @cond INTERNAL_HIDDEN */
struct pbl_can_stm32_bxcan_mailbox {
  pbl_can_tx_callback_t cb;
  void *arg;
  bool busy;
  bool aborted;
};

struct pbl_can_stm32_bxcan;

struct pbl_can_stm32_bxcan_state {
  const struct pbl_can_stm32_bxcan *dev;
  struct pbl_delayed_work poll;
  bool recovering;
  struct pbl_can_filter filters[PBL_CAN_STM32_BXCAN_NUM_FILTERS];
  uint32_t filters_enabled;
  uint32_t btr;
  uint32_t mcr;
  enum pbl_can_bus_state bus_state;
  struct pbl_can_stm32_bxcan_mailbox tx[PBL_CAN_STM32_BXCAN_NUM_MAILBOXES];
};
/** @endcond */

/** @brief bxCAN controller. */
struct pbl_can_stm32_bxcan {
  /** Controller. */
  struct pbl_can can;
  /** Registers. */
  uintptr_t base;
  /** Bus clock, which time quanta are counted in. */
  struct pbl_clk clk;
  /** Transmit interrupt. */
  pbl_irq_t irq_tx;
  /** FIFO 0 receive interrupt. */
  pbl_irq_t irq_rx0;
  /** Status change and error interrupt. */
  pbl_irq_t irq_sce;
  /** RX and TX pins. */
  struct pbl_pinctrl pinctrl;
  /** Runtime state. */
  struct pbl_can_stm32_bxcan_state *state;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_can_ops pbl_can_stm32_bxcan_ops;
extern const struct pbl_can_timing_limits pbl_can_stm32_bxcan_limits;

void pbl_can_stm32_bxcan_tx_irq_handler(const struct pbl_can_stm32_bxcan *c);
void pbl_can_stm32_bxcan_rx0_irq_handler(const struct pbl_can_stm32_bxcan *c);
void pbl_can_stm32_bxcan_sce_irq_handler(const struct pbl_can_stm32_bxcan *c);

#define PBL_CAN_STM32_BXCAN_MODES                                             \
  (PBL_CAN_MODE_LOOPBACK | PBL_CAN_MODE_LISTEN_ONLY | PBL_CAN_MODE_ONE_SHOT | \
   PBL_CAN_MODE_MANUAL_RECOVERY)
/** @endcond */

/**
 * @brief Define a bxCAN controller.
 *
 * @param sym Device symbol.
 * @param _name Device name.
 * @param _base Registers.
 * @param _clk Bus clock.
 * @param _irq_tx Transmit interrupt.
 * @param _irq_rx0 FIFO 0 receive interrupt.
 * @param _irq_sce Status change and error interrupt.
 * @param _pinctrl Pin states: the RX and TX pins as the default one.
 */
#define PBL_CAN_STM32_BXCAN_DEFINE(sym, _name, _base, _clk, _irq_tx, _irq_rx0, _irq_sce, _pinctrl) \
  PBL_CAN_STATE_DEFINE(sym, PBL_CAN_STM32_BXCAN_NUM_MAILBOXES);                                    \
  static struct pbl_can_stm32_bxcan_state sym##_bxcan_state;                                       \
  PBL_DEVICE_INSTANCE(sym, struct pbl_can_stm32_bxcan, struct pbl_can, can) = {                    \
    .can =                                                                                         \
        PBL_CAN_INIT(sym, _name, nullptr, &pbl_can_stm32_bxcan_ops, &pbl_can_stm32_bxcan_limits,   \
                     nullptr, PBL_CAN_STM32_BXCAN_MODES, PBL_CAN_STM32_BXCAN_NUM_FILTERS),         \
    .base = (_base),                                                                               \
    .clk = _clk,                                                                                   \
    .irq_tx = (_irq_tx),                                                                           \
    .irq_rx0 = (_irq_rx0),                                                                         \
    .irq_sce = (_irq_sce),                                                                         \
    .pinctrl = PBL_PINCTRL(_pinctrl, nullptr, 0),                                                  \
    .state = &sym##_bxcan_state,                                                                   \
  };                                                                                               \
  PBL_IRQ_CONNECT_NUM(_irq_tx, CONFIG_CAN_STM32_BXCAN_IRQ_PRIO,                                    \
                      pbl_can_stm32_bxcan_tx_irq_handler, &sym##_inst, 0);                         \
  PBL_IRQ_CONNECT_NUM(_irq_rx0, CONFIG_CAN_STM32_BXCAN_IRQ_PRIO,                                   \
                      pbl_can_stm32_bxcan_rx0_irq_handler, &sym##_inst, 0);                        \
  PBL_IRQ_CONNECT_NUM(_irq_sce, CONFIG_CAN_STM32_BXCAN_IRQ_PRIO,                                   \
                      pbl_can_stm32_bxcan_sce_irq_handler, &sym##_inst, 0)

/** @} */
