/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/pinctrl/driver.h>
#include <pbl/drivers/reset.h>

/**
 * @defgroup drivers_pinctrl_rp2350 RP2350 pin controller
 * @ingroup drivers_pinctrl
 * @brief @ref drivers_pinctrl controller of the RP2350 Bank 0 pins.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
#define PBL_PINCTRL_RP2350_PIN_MSK         0x0000003fU
#define PBL_PINCTRL_RP2350_FUNC_MSK        0x00001f00U
#define PBL_PINCTRL_RP2350_PULL_MSK        0x00006000U
#define PBL_PINCTRL_RP2350_INPUT_ENABLE    (1U << 15)
#define PBL_PINCTRL_RP2350_OUTPUT_DISABLE  (1U << 16)
#define PBL_PINCTRL_RP2350_SCHMITT_DISABLE (1U << 17)
#define PBL_PINCTRL_RP2350_SLEW_FAST       (1U << 18)
#define PBL_PINCTRL_RP2350_DRIVE_MSK       0x00300000U
#define PBL_PINCTRL_RP2350_DRIVE_SET       (1U << 22)
/** @endcond */

/** @brief A pinmux cell from RP2350_PINMUX(). */
#define PBL_PINCTRL_RP2350_PINMUX(cell) ((uint32_t)(cell))

/**
 * @name Pin options
 * @{
 */
#define PBL_PINCTRL_RP2350_NO_PULL        0U
#define PBL_PINCTRL_RP2350_PULL_UP        (1U << 13)
#define PBL_PINCTRL_RP2350_PULL_DOWN      (2U << 13)
#define PBL_PINCTRL_RP2350_SCHMITT_ENABLE 0U
#define PBL_PINCTRL_RP2350_SLEW(n)    (((uint32_t)(n) != 0U) ? PBL_PINCTRL_RP2350_SLEW_FAST : 0U)
#define PBL_PINCTRL_RP2350_DRIVE_2MA  (PBL_PINCTRL_RP2350_DRIVE_SET | (0U << 20))
#define PBL_PINCTRL_RP2350_DRIVE_4MA  (PBL_PINCTRL_RP2350_DRIVE_SET | (1U << 20))
#define PBL_PINCTRL_RP2350_DRIVE_8MA  (PBL_PINCTRL_RP2350_DRIVE_SET | (2U << 20))
#define PBL_PINCTRL_RP2350_DRIVE_12MA (PBL_PINCTRL_RP2350_DRIVE_SET | (3U << 20))
/** @} */

/** @cond INTERNAL_HIDDEN */
struct pbl_pinctrl_rp2350_state {
  bool unreset;
};
/** @endcond */

/** @brief RP2350 pin controller. */
struct pbl_pinctrl_rp2350 {
  /** Pin controller. */
  struct pbl_pinctrl_controller ctrl;
  /** Runtime state. */
  struct pbl_pinctrl_rp2350_state *state;
  /** IO_BANK0 registers. */
  uintptr_t io_base;
  /** PADS_BANK0 registers. */
  uintptr_t pads_base;
  /** IO_BANK0 reset line. */
  struct pbl_reset rst_io;
  /** PADS_BANK0 reset line. */
  struct pbl_reset rst_pads;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_pinctrl_controller pbl_pinctrl_rp2350;
extern const struct pbl_pinctrl_rp2350 pbl_pinctrl_rp2350_inst;
extern const struct pbl_pinctrl_controller_ops pbl_pinctrl_rp2350_ops;

/**
 * @brief Configure a Bank 0 pin's function and pad options on the controller.
 *
 * @param pin_cfg Packed pin, function selector, and pad options.
 * @return 0 on success, -EINVAL if the pin is out of range.
 */
int pbl_pinctrl_rp2350_configure_pin(uint32_t pin_cfg);
/** @endcond */

/** @brief The Bank 0 pin controller. */
#define RP2350_PINCTRL (&pbl_pinctrl_rp2350)

/**
 * @brief Define the RP2350 pin controller.
 *
 * @param sym Symbol of the controller.
 * @param _name Name.
 * @param _io_base IO_BANK0 registers.
 * @param _pads_base PADS_BANK0 registers.
 * @param _rst_io IO_BANK0 reset line, from PBL_RESET().
 * @param _rst_pads PADS_BANK0 reset line, from PBL_RESET().
 * @param _num_pads Number of Bank 0 pads.
 */
#define PBL_PINCTRL_RP2350_DEFINE(sym, _name, _io_base, _pads_base, _rst_io, _rst_pads, _num_pads) \
  PBL_DEVICE_STATE_DEFINE(sym);                                                                    \
  static struct pbl_pinctrl_rp2350_state sym##_rp2350_state;                                       \
  PBL_DEVICE_INSTANCE(sym, struct pbl_pinctrl_rp2350, struct pbl_pinctrl_controller, ctrl) = {     \
    .ctrl = PBL_PINCTRL_CONTROLLER_INIT(sym, _name, nullptr, &pbl_pinctrl_rp2350_ops, (_num_pads), \
                                        nullptr),                                                  \
    .state = &sym##_rp2350_state,                                                                  \
    .io_base = (_io_base),                                                                         \
    .pads_base = (_pads_base),                                                                     \
    .rst_io = _rst_io,                                                                             \
    .rst_pads = _rst_pads,                                                                         \
  }

/** @} */
