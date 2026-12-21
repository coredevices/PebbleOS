/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/pinctrl/driver.h>
#include <pbl/drivers/pinctrl/sf32lb58_pins.h>

/**
 * @defgroup drivers_pinctrl_sf32lb58 SF32LB58 pin controllers
 * @ingroup drivers_pinctrl
 * @brief @ref drivers_pinctrl controllers of the SF32LB58: PINMUX1, of the HPSYS pads, and
 * PINMUX2, of the LPSYS ones.
 *
 * A pin is a pad function from @ref sf32lb58_pins.h, such as @c SF32LB58_PA31_USART1_TXD, or'ed
 * with its pad options. Every option is written when the pin is configured, so a pin without
 * any gets no pull, a disabled input buffer, a fast slew rate and the lowest drive:
 *
 * @code{.c}
 * PBL_PINCTRL_STATE_DEFINE(s_uart1_default, SF32LB58_HPSYS_PINCTRL,
 *                          SF32LB58_PA31_USART1_TXD | PBL_PINCTRL_SF32LB58_DRIVE_4MA,
 *                          SF32LB58_PA32_USART1_RXD | PBL_PINCTRL_SF32LB58_PULL_UP |
 *                              PBL_PINCTRL_SF32LB58_INPUT);
 * @endcode
 *
 * The LPSYS pads need LPSYS awake.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
#define PBL_PINCTRL_SF32LB58_FSEL_MSK    0x0000000FU
#define PBL_PINCTRL_SF32LB58_PE          (1U << 4)
#define PBL_PINCTRL_SF32LB58_PS          (1U << 5)
#define PBL_PINCTRL_SF32LB58_IE          (1U << 6)
#define PBL_PINCTRL_SF32LB58_IS          (1U << 7)
#define PBL_PINCTRL_SF32LB58_SR          (1U << 8)
#define PBL_PINCTRL_SF32LB58_DS_POS      9U
#define PBL_PINCTRL_SF32LB58_DS_IDX(idx) ((uint32_t)(idx) << PBL_PINCTRL_SF32LB58_DS_POS)
#define PBL_PINCTRL_SF32LB58_PORT_POS    16U
#define PBL_PINCTRL_SF32LB58_PORT_MSK    0x00070000U
#define PBL_PINCTRL_SF32LB58_PAD_POS     19U
#define PBL_PINCTRL_SF32LB58_PAD_MSK     0x03F80000U
/** @endcond */

/** SA port, HPSYS. */
#define PBL_PINCTRL_SF32LB58_PORT_SA 0U
/** SB port, HPSYS. */
#define PBL_PINCTRL_SF32LB58_PORT_SB 1U
/** PA port, HPSYS. */
#define PBL_PINCTRL_SF32LB58_PORT_PA 2U
/** SC port, LPSYS. */
#define PBL_PINCTRL_SF32LB58_PORT_SC 3U
/** PB port, LPSYS. */
#define PBL_PINCTRL_SF32LB58_PORT_PB 4U

/**
 * @brief Pad function, for @ref sf32lb58_pins.h.
 *
 * @param port Port.
 * @param pad Pad.
 * @param fsel Function select.
 */
#define PBL_PINCTRL_SF32LB58_PIN(port, pad, fsel)      \
  (((uint32_t)(pad) << PBL_PINCTRL_SF32LB58_PAD_POS) | \
   ((uint32_t)(port) << PBL_PINCTRL_SF32LB58_PORT_POS) | (uint32_t)(fsel))

/**
 * @name Pad options
 * @{
 */
/** Pull-up. */
#define PBL_PINCTRL_SF32LB58_PULL_UP (PBL_PINCTRL_SF32LB58_PE | PBL_PINCTRL_SF32LB58_PS)
/** Pull-down. */
#define PBL_PINCTRL_SF32LB58_PULL_DOWN PBL_PINCTRL_SF32LB58_PE
/** Input buffer enabled. */
#define PBL_PINCTRL_SF32LB58_INPUT PBL_PINCTRL_SF32LB58_IE
/** Schmitt trigger input. */
#define PBL_PINCTRL_SF32LB58_SCHMITT PBL_PINCTRL_SF32LB58_IS
/** Slow slew rate. */
#define PBL_PINCTRL_SF32LB58_SLEW_SLOW PBL_PINCTRL_SF32LB58_SR
/** 2 mA drive. */
#define PBL_PINCTRL_SF32LB58_DRIVE_2MA PBL_PINCTRL_SF32LB58_DS_IDX(0)
/** 4 mA drive. */
#define PBL_PINCTRL_SF32LB58_DRIVE_4MA PBL_PINCTRL_SF32LB58_DS_IDX(2)
/** 8 mA drive. */
#define PBL_PINCTRL_SF32LB58_DRIVE_8MA PBL_PINCTRL_SF32LB58_DS_IDX(1)
/** 12 mA drive. */
#define PBL_PINCTRL_SF32LB58_DRIVE_12MA PBL_PINCTRL_SF32LB58_DS_IDX(3)
/** @} */

/** @cond INTERNAL_HIDDEN */
struct pbl_pinctrl_sf32lb58_port {
  uint8_t port;
  uint8_t num_pads;
  uint16_t offset;
};
/** @endcond */

/** @brief SF32LB58 pin controller. */
struct pbl_pinctrl_sf32lb58 {
  /** Pin controller. */
  struct pbl_pinctrl_controller ctrl;
  /** Pad registers. */
  uintptr_t base;
  /** Ports, in pad order. */
  const struct pbl_pinctrl_sf32lb58_port *ports;
  /** Number of ports. */
  uint8_t num_ports;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_pinctrl_controller pbl_pinctrl_sf32lb58_hpsys;
extern const struct pbl_pinctrl_controller pbl_pinctrl_sf32lb58_lpsys;

/* Set the @p mask bits of the pad of @p pin to its value, for the GPIO driver */
int pbl_pinctrl_sf32lb58_modify(uint32_t pin, uint32_t mask);
/** @endcond */

/** HPSYS pin controller, PINMUX1. */
#define SF32LB58_HPSYS_PINCTRL (&pbl_pinctrl_sf32lb58_hpsys)
/** LPSYS pin controller, PINMUX2. */
#define SF32LB58_LPSYS_PINCTRL (&pbl_pinctrl_sf32lb58_lpsys)

/** @cond INTERNAL_HIDDEN */
#define PBL_PINCTRL_SF32LB58__HPSYS_NUM_PORTS 3U
#define PBL_PINCTRL_SF32LB58__HPSYS_NUM_PADS  (20U + 20U + 94U)
#define PBL_PINCTRL_SF32LB58__LPSYS_NUM_PORTS 2U
#define PBL_PINCTRL_SF32LB58__LPSYS_NUM_PADS  (6U + 60U)

extern const struct pbl_pinctrl_controller_ops pbl_pinctrl_sf32lb58_ops;
extern const struct pbl_pinctrl_sf32lb58_port
    pbl_pinctrl_sf32lb58_hpsys_ports[PBL_PINCTRL_SF32LB58__HPSYS_NUM_PORTS];
extern const struct pbl_pinctrl_sf32lb58_port
    pbl_pinctrl_sf32lb58_lpsys_ports[PBL_PINCTRL_SF32LB58__LPSYS_NUM_PORTS];

#define PBL_PINCTRL_SF32LB58__DEFINE(sym, _name, _base, _hog, _ports, _num_ports, _num_pads)       \
  PBL_DEVICE_STATE_DEFINE(sym);                                                                    \
  PBL_DEVICE_INSTANCE(sym, struct pbl_pinctrl_sf32lb58, struct pbl_pinctrl_controller, ctrl) = {   \
    .ctrl = PBL_PINCTRL_CONTROLLER_INIT(sym, _name, nullptr, &pbl_pinctrl_sf32lb58_ops, _num_pads, \
                                        _hog),                                                     \
    .base = (_base),                                                                               \
    .ports = _ports,                                                                               \
    .num_ports = _num_ports,                                                                       \
  }
/** @endcond */

/**
 * @brief Define the SF32LB58 HPSYS pin controller.
 *
 * @param sym Symbol of the controller.
 * @param _name Name.
 * @param _base PINMUX1 registers.
 * @param _hog State of the controller's own, selected at init, or NULL.
 */
#define PBL_PINCTRL_SF32LB58_HPSYS_DEFINE(sym, _name, _base, _hog)                        \
  PBL_PINCTRL_SF32LB58__DEFINE(sym, _name, _base, _hog, pbl_pinctrl_sf32lb58_hpsys_ports, \
                               PBL_PINCTRL_SF32LB58__HPSYS_NUM_PORTS,                     \
                               PBL_PINCTRL_SF32LB58__HPSYS_NUM_PADS)

/**
 * @brief Define the SF32LB58 LPSYS pin controller.
 *
 * @param sym Symbol of the controller.
 * @param _name Name.
 * @param _base PINMUX2 registers.
 * @param _hog State of the controller's own, selected at init, or NULL.
 */
#define PBL_PINCTRL_SF32LB58_LPSYS_DEFINE(sym, _name, _base, _hog)                        \
  PBL_PINCTRL_SF32LB58__DEFINE(sym, _name, _base, _hog, pbl_pinctrl_sf32lb58_lpsys_ports, \
                               PBL_PINCTRL_SF32LB58__LPSYS_NUM_PORTS,                     \
                               PBL_PINCTRL_SF32LB58__LPSYS_NUM_PADS)

/** @} */
