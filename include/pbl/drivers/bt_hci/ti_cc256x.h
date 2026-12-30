/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/bt_hci/driver.h>
#include <pbl/drivers/clk.h>
#include <pbl/drivers/gpio.h>
#include <pbl/drivers/pinctrl.h>
#include <pbl/drivers/uart/driver.h>
#include <pbl/kernel/sem.h>
#include <pbl/kernel/work.h>

/**
 * @defgroup drivers_bt_hci_ti_cc256x TI CC256x
 * @ingroup drivers_bt_hci
 * @brief @ref drivers_bt_hci driver for the TI CC256x dual-mode controllers, on a UART.
 *
 * Opening the controller powers it up, loads the init script built into the driver if the chip
 * and firmware version it reports are those of the script, and moves the UART to its operating
 * speed. The script turns the controller's deep sleep on, which the driver takes part in with the
 * HCILL protocol: it lets the controller sleep when it asks to and wakes it before sending.
 *
 * @code{.c}
 * PBL_BT_HCI_TI_CC256X_DEFINE(s_bt, "bluetooth", &s_usart1, PBL_GPIO(&s_gpiob, 12, 0),
 *                             PBL_CLK(&s_rcc.ctrl, 26), 921600, s_bt_pins);
 * @endcode
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_bt_hci_ti_cc256x;

struct pbl_bt_hci_ti_cc256x_state {
  const struct pbl_bt_hci_ti_cc256x *cc;
  struct pbl_sem evt;
  struct pbl_sem woken;
  struct pbl_work ll_work;
  uint8_t evt_buf[16];
  uint8_t rx_evt[16];
  volatile uint16_t wait_op;
  uint8_t hdr[4];
  uint8_t type;
  uint8_t hdr_len;
  uint8_t pos;
  uint16_t left;
  volatile uint8_t ll_state;
  volatile bool ll_ack;
  volatile bool setup;
  volatile bool ll_woken;
  bool suspended;
  bool powered;
};
/** @endcond */

/** @brief TI CC256x. */
struct pbl_bt_hci_ti_cc256x {
  /** Controller. */
  struct pbl_bt_hci hci;
  /** Driver runtime state. */
  struct pbl_bt_hci_ti_cc256x_state *state;
  /** UART. */
  const struct pbl_uart *uart;
  /** nSHUTD input. */
  struct pbl_gpio enable;
  /** Slow clock, or @ref PBL_CLK_NONE. */
  struct pbl_clk clk;
  /** UART operating speed, in bits per second. */
  uint32_t max_speed;
  /** Pins, as the slow clock output. */
  struct pbl_pinctrl pinctrl;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_bt_hci_ops pbl_bt_hci_ti_cc256x_ops;
int pbl_bt_hci_ti_cc256x_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define a TI CC256x.
 *
 * @param sym Symbol of the controller.
 * @param _name Name.
 * @param _uart UART.
 * @param _enable nSHUTD input, from PBL_GPIO().
 * @param _clk Slow clock, from PBL_CLK(), or @ref PBL_CLK_NONE.
 * @param _max_speed UART operating speed, in bits per second.
 * @param _pinctrl Default pin control state, or NULL.
 */
#define PBL_BT_HCI_TI_CC256X_DEFINE(sym, _name, _uart, _enable, _clk, _max_speed, _pinctrl) \
  PBL_BT_HCI_STATE_DEFINE(sym);                                                             \
  static struct pbl_bt_hci_ti_cc256x_state sym##_cc256x_state = {                           \
    .evt = PBL_SEM_INITIALIZER(0, 1),                                                       \
    .woken = PBL_SEM_INITIALIZER(0, 1),                                                     \
  };                                                                                        \
  PBL_DEVICE_INSTANCE(sym, struct pbl_bt_hci_ti_cc256x, struct pbl_bt_hci, hci) = {         \
    .hci = PBL_BT_HCI_INIT(sym, _name, pbl_bt_hci_ti_cc256x_init, &(_uart)->dev,            \
                           &pbl_bt_hci_ti_cc256x_ops),                                      \
    .state = &sym##_cc256x_state,                                                           \
    .uart = (_uart),                                                                        \
    .enable = _enable,                                                                      \
    .clk = _clk,                                                                            \
    .max_speed = (_max_speed),                                                              \
    .pinctrl = PBL_PINCTRL(_pinctrl, nullptr, 0),                                           \
  }

/** @} */
