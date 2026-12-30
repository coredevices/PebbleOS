/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/pinctrl/driver.h>
#include <pbl/drivers/pinctrl/pac55723_pins.h>

/**
 * @defgroup drivers_pinctrl_pac55xx PAC55XX pin controller
 * @ingroup drivers_pinctrl
 * @brief @ref drivers_pinctrl controller of the Qorvo PAC55XX GPIO ports.
 *
 * A pin is a pin function from @ref pac55723_pins.h, such as @c PAC55723_PE2_USCMOSI, or'ed with
 * its options. Pins are numbered 8 per port, from port A: PE3 is pad 35. A pin without a mode is
 * an input.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
#define PBL_PINCTRL_PAC55XX_FUNC_MSK  0x00000007U
#define PBL_PINCTRL_PAC55XX_ANALOG    (1U << 3)
#define PBL_PINCTRL_PAC55XX_PIN_MSK   0x00000070U
#define PBL_PINCTRL_PAC55XX_PORT_MSK  0x00000700U
#define PBL_PINCTRL_PAC55XX_PULL_MSK  0x00003000U
#define PBL_PINCTRL_PAC55XX_MODE_MSK  0x0000c000U
#define PBL_PINCTRL_PAC55XX_SCHMITT   (1U << 16)
#define PBL_PINCTRL_PAC55XX_DRIVE_SET (1U << 17)
#define PBL_PINCTRL_PAC55XX_DRIVE_MSK 0x001c0000U
#define PBL_PINCTRL_PAC55XX_OUT_SET   (1U << 21)
#define PBL_PINCTRL_PAC55XX_OUT_HIGH  (1U << 22)
#define PBL_PINCTRL_PAC55XX_NUM_PADS  56U
/** @endcond */

/**
 * @name Ports
 * @{
 */
#define PBL_PINCTRL_PAC55XX_PORT_A 0U
#define PBL_PINCTRL_PAC55XX_PORT_B 1U
#define PBL_PINCTRL_PAC55XX_PORT_C 2U
#define PBL_PINCTRL_PAC55XX_PORT_D 3U
#define PBL_PINCTRL_PAC55XX_PORT_E 4U
#define PBL_PINCTRL_PAC55XX_PORT_F 5U
#define PBL_PINCTRL_PAC55XX_PORT_G 6U
/** @} */

/**
 * @brief Pin function, for @ref pac55723_pins.h.
 *
 * @param port Port.
 * @param pin Pin of the port.
 * @param func Selection of the peripheral multiplexer, 0 for the GPIO.
 */
#define PBL_PINCTRL_PAC55XX_PIN(port, pin, func) \
  (((uint32_t)(port) << 8) | ((uint32_t)(pin) << 4) | (uint32_t)(func))

/**
 * @name Pin options
 * @{
 */
#define PBL_PINCTRL_PAC55XX_NO_PULL        0U
#define PBL_PINCTRL_PAC55XX_PULL_UP        (1U << 12)
#define PBL_PINCTRL_PAC55XX_PULL_DOWN      (2U << 12)
#define PBL_PINCTRL_PAC55XX_PUSH_PULL      (1U << 14)
#define PBL_PINCTRL_PAC55XX_OPEN_DRAIN     (2U << 14)
#define PBL_PINCTRL_PAC55XX_INPUT          (3U << 14)
#define PBL_PINCTRL_PAC55XX_SCHMITT_ENABLE PBL_PINCTRL_PAC55XX_SCHMITT
#define PBL_PINCTRL_PAC55XX_OUTPUT_LOW     PBL_PINCTRL_PAC55XX_OUT_SET
#define PBL_PINCTRL_PAC55XX_OUTPUT_HIGH (PBL_PINCTRL_PAC55XX_OUT_SET | PBL_PINCTRL_PAC55XX_OUT_HIGH)
#define PBL_PINCTRL_PAC55XX_DRIVE(code) (PBL_PINCTRL_PAC55XX_DRIVE_SET | ((uint32_t)(code) << 18))
#define PBL_PINCTRL_PAC55XX_DRIVE_6MA   PBL_PINCTRL_PAC55XX_DRIVE(0U)
#define PBL_PINCTRL_PAC55XX_DRIVE_8MA   PBL_PINCTRL_PAC55XX_DRIVE(1U)
#define PBL_PINCTRL_PAC55XX_DRIVE_11MA  PBL_PINCTRL_PAC55XX_DRIVE(2U)
#define PBL_PINCTRL_PAC55XX_DRIVE_14MA  PBL_PINCTRL_PAC55XX_DRIVE(3U)
#define PBL_PINCTRL_PAC55XX_DRIVE_17MA  PBL_PINCTRL_PAC55XX_DRIVE(4U)
#define PBL_PINCTRL_PAC55XX_DRIVE_20MA  PBL_PINCTRL_PAC55XX_DRIVE(5U)
#define PBL_PINCTRL_PAC55XX_DRIVE_22MA  PBL_PINCTRL_PAC55XX_DRIVE(6U)
#define PBL_PINCTRL_PAC55XX_DRIVE_25MA  PBL_PINCTRL_PAC55XX_DRIVE(7U)
/** @} */

/** @brief PAC55XX pin controller. */
struct pbl_pinctrl_pac55xx {
  /** Pin controller. */
  struct pbl_pinctrl_controller ctrl;
  /** Registers of the GPIO ports. */
  uintptr_t base;
  /** SCC registers. */
  uintptr_t scc;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_pinctrl_controller pbl_pinctrl_pac55xx;
extern const struct pbl_pinctrl_controller_ops pbl_pinctrl_pac55xx_ops;
/** @endcond */

/** @brief The pin controller. */
#define PAC55XX_PINCTRL (&pbl_pinctrl_pac55xx)

/**
 * @brief Define the PAC55XX pin controller.
 *
 * @param sym Symbol of the controller.
 * @param _name Name.
 * @param _base Registers of the GPIO ports.
 * @param _scc SCC registers.
 */
#define PBL_PINCTRL_PAC55XX_DEFINE(sym, _name, _base, _scc)                                     \
  PBL_DEVICE_STATE_DEFINE(sym);                                                                 \
  PBL_DEVICE_INSTANCE(sym, struct pbl_pinctrl_pac55xx, struct pbl_pinctrl_controller, ctrl) = { \
    .ctrl = PBL_PINCTRL_CONTROLLER_INIT(sym, _name, nullptr, &pbl_pinctrl_pac55xx_ops,          \
                                        PBL_PINCTRL_PAC55XX_NUM_PADS, nullptr),                 \
    .base = (_base),                                                                            \
    .scc = (_scc),                                                                              \
  }

/** @} */
