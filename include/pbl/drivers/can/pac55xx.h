/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/can/driver.h>
#include <pbl/drivers/clk.h>
#include <pbl/drivers/pinctrl.h>
#include <pbl/kernel/irq.h>

/**
 * @defgroup drivers_can_pac55xx PAC55XX CAN
 * @ingroup drivers_can
 * @brief @ref drivers_can driver for the CAN controller of the Qorvo PAC55XX.
 *
 * Classic CAN, one frame in flight. The controller takes every frame from the bus and the driver
 * filters them: its acceptance filter is a single one, without the IDE bit.
 * @{
 */

/** @brief Acceptance filters. */
#define PBL_CAN_PAC55XX_NUM_FILTERS 8U

/** @cond INTERNAL_HIDDEN */
struct pbl_can_pac55xx_state {
  struct pbl_can_filter filters[PBL_CAN_PAC55XX_NUM_FILTERS];
  uint8_t filters_enabled;
  uint8_t btr0;
  uint8_t btr1;
  uint8_t mr;
  bool one_shot;
  bool manual_recovery;
  enum pbl_can_bus_state bus_state;
  pbl_can_tx_callback_t tx_cb;
  void *tx_arg;
  bool tx_busy;
  bool tx_failed;
  bool bei_masked;
};
/** @endcond */

/** @brief PAC55XX CAN controller. */
struct pbl_can_pac55xx {
  /** Controller. */
  struct pbl_can can;
  /** Registers. */
  uintptr_t base;
  /** Input clock, PCLK. */
  struct pbl_clk clk;
  /** Interrupt. */
  pbl_irq_t irq;
  /** CANRXD and CANTXD pins. */
  struct pbl_pinctrl pinctrl;
  /** Runtime state. */
  struct pbl_can_pac55xx_state *state;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_can_ops pbl_can_pac55xx_ops;
extern const struct pbl_can_timing_limits pbl_can_pac55xx_limits;
void pbl_can_pac55xx_irq_handler(const struct pbl_can_pac55xx *c);

#define PBL_CAN_PAC55XX_MODES \
  (PBL_CAN_MODE_LISTEN_ONLY | PBL_CAN_MODE_ONE_SHOT | PBL_CAN_MODE_MANUAL_RECOVERY)
/** @endcond */

/**
 * @brief Define a PAC55XX CAN controller.
 *
 * @param sym Symbol of the controller.
 * @param _name Name.
 * @param _base Registers.
 * @param _clk Input clock, PCLK, from PBL_CLK().
 * @param _irq Interrupt.
 * @param _pinctrl Pin state, from PBL_PINCTRL_STATE_DEFINE().
 */
#define PBL_CAN_PAC55XX_DEFINE(sym, _name, _base, _clk, _irq, _pinctrl)                            \
  PBL_CAN_STATE_DEFINE(sym, 1U);                                                                   \
  static struct pbl_can_pac55xx_state sym##_pac55xx_state;                                         \
  PBL_DEVICE_INSTANCE(sym, struct pbl_can_pac55xx, struct pbl_can, can){                           \
    .can = PBL_CAN_INIT(sym, _name, nullptr, &pbl_can_pac55xx_ops, &pbl_can_pac55xx_limits,        \
                        nullptr, PBL_CAN_PAC55XX_MODES, PBL_CAN_PAC55XX_NUM_FILTERS),              \
    .base = (_base),                                                                               \
    .clk = _clk,                                                                                   \
    .irq = (_irq),                                                                                 \
    .pinctrl = PBL_PINCTRL(_pinctrl, nullptr, 0),                                                  \
    .state = &sym##_pac55xx_state,                                                                 \
  };                                                                                               \
  PBL_IRQ_CONNECT_NUM(_irq, CONFIG_CAN_PAC55XX_IRQ_PRIO, pbl_can_pac55xx_irq_handler, &sym##_inst, \
                      0)

/** @} */
