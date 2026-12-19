/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/can/driver.h>
#include <pbl/drivers/clk.h>
#include <pbl/drivers/pinctrl.h>
#include <pbl/drivers/reset.h>
#include <pbl/kernel/irq.h>

/**
 * @defgroup drivers_can_stm32l5_fdcan STM32L5 FDCAN
 * @ingroup drivers_can
 * @brief @ref drivers_can driver for the FDCAN controller of the STM32L5.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
#define PBL_CAN_STM32L5_FDCAN__NUM_FILTERS 8U
#define PBL_CAN_STM32L5_FDCAN__NUM_TX      3U

struct pbl_can_stm32l5_fdcan_state {
  struct pbl_can_filter filters[PBL_CAN_STM32L5_FDCAN__NUM_FILTERS];
  uint32_t nbtp;
  uint32_t dbtp;
  uint32_t cccr;
  uint32_t test;
  uint8_t filters_enabled;
  bool manual_recovery;
  enum pbl_can_bus_state bus_state;
  // The frames in the transmit FIFO, by element
  uint8_t tx_busy;
  pbl_can_tx_callback_t tx_cb[PBL_CAN_STM32L5_FDCAN__NUM_TX];
  void *tx_arg[PBL_CAN_STM32L5_FDCAN__NUM_TX];
};

struct pbl_can_stm32l5_fdcan {
  struct pbl_can can;
  uintptr_t base;
  uintptr_t mram;
  pbl_irq_t irq;
  struct pbl_clk clk;
  struct pbl_reset rst;
  struct pbl_pinctrl pinctrl;
  struct pbl_can_stm32l5_fdcan_state *state;
};

extern const struct pbl_can_ops pbl_can_stm32l5_fdcan_ops;
extern const struct pbl_can_timing_limits pbl_can_stm32l5_fdcan_limits;
extern const struct pbl_can_timing_limits pbl_can_stm32l5_fdcan_data_limits;
void pbl_can_stm32l5_fdcan_isr(const struct pbl_can_stm32l5_fdcan *c);

#define PBL_CAN_STM32L5_FDCAN__MODES                                                              \
  (PBL_CAN_MODE_LOOPBACK | PBL_CAN_MODE_LISTEN_ONLY | PBL_CAN_MODE_FD | PBL_CAN_MODE_FD_NON_ISO | \
   PBL_CAN_MODE_ONE_SHOT | PBL_CAN_MODE_MANUAL_RECOVERY)
/** @endcond */

/**
 * @brief Define an FDCAN controller.
 *
 * @param sym Symbol of the controller.
 * @param _name Name.
 * @param _base Registers of the core.
 * @param _mram Message RAM.
 * @param _irq Interrupt line 0, a literal.
 * @param _clk Kernel clock, a struct pbl_clk.
 * @param _rst Reset, a struct pbl_reset.
 * @param _pinctrl Pins, a pin state, or nullptr.
 */
#define PBL_CAN_STM32L5_FDCAN_DEFINE(sym, _name, _base, _mram, _irq, _clk, _rst, _pinctrl) \
  PBL_CAN_STATE_DEFINE(sym, PBL_CAN_STM32L5_FDCAN__NUM_TX);                                \
  static struct pbl_can_stm32l5_fdcan_state sym##_fdcan_state;                             \
  PBL_DEVICE_INSTANCE(sym, struct pbl_can_stm32l5_fdcan, struct pbl_can, can) = {          \
    .can = PBL_CAN_INIT(sym, _name, nullptr, &pbl_can_stm32l5_fdcan_ops,                   \
                        &pbl_can_stm32l5_fdcan_limits, &pbl_can_stm32l5_fdcan_data_limits, \
                        PBL_CAN_STM32L5_FDCAN__MODES, PBL_CAN_STM32L5_FDCAN__NUM_FILTERS), \
    .base = (_base),                                                                       \
    .mram = (_mram),                                                                       \
    .irq = (_irq),                                                                         \
    .clk = _clk,                                                                           \
    .rst = _rst,                                                                           \
    .pinctrl = PBL_PINCTRL(_pinctrl, nullptr, 0),                                          \
    .state = &sym##_fdcan_state,                                                           \
  };                                                                                       \
  PBL_IRQ_CONNECT_NUM(_irq, CONFIG_CAN_STM32L5_FDCAN_IRQ_PRIO, pbl_can_stm32l5_fdcan_isr,  \
                      &sym##_inst, 0)

/** @} */
