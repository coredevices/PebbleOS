/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/pinctrl/driver.h>
#include <pbl/util/size.h>

/**
 * @defgroup drivers_pinctrl_gd32_afio GD32 AFIO pin controller
 * @ingroup drivers_pinctrl
 * @brief @ref drivers_pinctrl controller of the GigaDevice GD32 SoCs whose alternate functions
 * the AFIO remaps.
 *
 * A pin is a pin function from the table of its SoC, such as @c GD32E507_PA9_USART0_TX from
 * @ref gd32e507_pins.h, or'ed with its options. Pins are numbered 16 per port, from port A: PB3 is
 * pad 19.
 *
 * A peripheral is remapped as a whole. Each of its pin functions holds the remaps that bring it to
 * the pin, and a state takes the first remap that all its pins of the peripheral share: it fails
 * if there is none.
 *
 * The external memory controller, once clocked, holds the pin of its NADV output over the other
 * functions of the pin: selecting one of those disconnects NADV from the pin, and selecting NADV
 * connects it again.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
#define PBL_PINCTRL_GD32_AFIO_PORT_MSK          0x00000007U
#define PBL_PINCTRL_GD32_AFIO_PIN_MSK           0x00000078U
#define PBL_PINCTRL_GD32_AFIO_MODE_MSK          0x00000180U
#define PBL_PINCTRL_GD32_AFIO_AFCFG_MSK         0x00000600U
#define PBL_PINCTRL_GD32_AFIO_REMAP_REG         (1U << 11)
#define PBL_PINCTRL_GD32_AFIO_REMAP_POS_MSK     0x0001f000U
#define PBL_PINCTRL_GD32_AFIO_REMAP_WIDE        (1U << 17)
#define PBL_PINCTRL_GD32_AFIO_REMAP_ALLOWED_MSK 0x003c0000U
#define PBL_PINCTRL_GD32_AFIO_PULL_MSK          0x00c00000U
#define PBL_PINCTRL_GD32_AFIO_OD                (1U << 24)
#define PBL_PINCTRL_GD32_AFIO_SPEED_MSK         0x0e000000U
#define PBL_PINCTRL_GD32_AFIO_OUT_SET           (1U << 28)
#define PBL_PINCTRL_GD32_AFIO_OUT_HIGH          (1U << 29)
#define PBL_PINCTRL_GD32_AFIO_IN                (1U << 30)
#define PBL_PINCTRL_GD32_AFIO_NADV_OFF          (1U << 31)

#define PBL_PINCTRL_GD32_AFIO_GPIO      0U
#define PBL_PINCTRL_GD32_AFIO_ANALOG    1U
#define PBL_PINCTRL_GD32_AFIO_INPUT     2U
#define PBL_PINCTRL_GD32_AFIO_ALTERNATE 3U
/** @endcond */

/**
 * @name Ports
 * @{
 */
#define PBL_PINCTRL_GD32_AFIO_PORT_A 0U
#define PBL_PINCTRL_GD32_AFIO_PORT_B 1U
#define PBL_PINCTRL_GD32_AFIO_PORT_C 2U
#define PBL_PINCTRL_GD32_AFIO_PORT_D 3U
#define PBL_PINCTRL_GD32_AFIO_PORT_E 4U
#define PBL_PINCTRL_GD32_AFIO_PORT_F 5U
#define PBL_PINCTRL_GD32_AFIO_PORT_G 6U
/** @} */

/** @brief Remap of a pin function that needs none. */
#define PBL_PINCTRL_GD32_AFIO_NO_REMAP 0U

/**
 * @brief Remap of a pin function, for the pin tables.
 *
 * @param reg Remap register: 0 for PCF0, 1 for PCF1.
 * @param pos First bit of the peripheral's field.
 * @param width Bits of the field, 1 or 2.
 * @param allowed Values of the field that bring the function to the pin, a bit each.
 */
#define PBL_PINCTRL_GD32_AFIO_REMAP(reg, pos, width, allowed) \
  (((uint32_t)(reg) << 11) | ((uint32_t)(pos) << 12) |        \
   ((width) == 2 ? PBL_PINCTRL_GD32_AFIO_REMAP_WIDE : 0U) | ((uint32_t)(allowed) << 18))

/**
 * @brief Pin function, for the pin tables.
 *
 * @param port Port.
 * @param pin Pin of the port.
 * @param mode Mode: GPIO, analog, input of a peripheral or alternate function.
 * @param afcfg Selection of the pin's own alternate function field, 0 for the remapped ones.
 * @param remap Remap, from PBL_PINCTRL_GD32_AFIO_REMAP(), or PBL_PINCTRL_GD32_AFIO_NO_REMAP.
 */
#define PBL_PINCTRL_GD32_AFIO_PIN(port, pin, mode, afcfg, remap)         \
  ((uint32_t)(port) | ((uint32_t)(pin) << 3) | ((uint32_t)(mode) << 7) | \
   ((uint32_t)(afcfg) << 9) | (remap))

/**
 * @name Pin options
 * @{
 */
#define PBL_PINCTRL_GD32_AFIO_NO_PULL    0U
#define PBL_PINCTRL_GD32_AFIO_PULL_UP    (1U << 22)
#define PBL_PINCTRL_GD32_AFIO_PULL_DOWN  (2U << 22)
#define PBL_PINCTRL_GD32_AFIO_PUSH_PULL  0U
#define PBL_PINCTRL_GD32_AFIO_OPEN_DRAIN PBL_PINCTRL_GD32_AFIO_OD
/** Take an alternate function that goes both ways as an input. */
#define PBL_PINCTRL_GD32_AFIO_INPUT_ENABLE PBL_PINCTRL_GD32_AFIO_IN
#define PBL_PINCTRL_GD32_AFIO_OUTPUT_LOW   PBL_PINCTRL_GD32_AFIO_OUT_SET
#define PBL_PINCTRL_GD32_AFIO_OUTPUT_HIGH \
  (PBL_PINCTRL_GD32_AFIO_OUT_SET | PBL_PINCTRL_GD32_AFIO_OUT_HIGH)
/** Fastest edges of an output: 0 for 2 MHz, 1 for 10 MHz, 2 for 50 MHz, the default, 3 for more. */
#define PBL_PINCTRL_GD32_AFIO_SPEED(n) (((uint32_t)(n) + 1U) << 25)
/** @} */

/** @brief GD32 AFIO pin controller. */
struct pbl_pinctrl_gd32_afio {
  /** Pin controller. */
  struct pbl_pinctrl_controller ctrl;
  /** Registers of port A, the others following at 1 KiB steps. */
  uintptr_t base;
  /** AFIO registers. */
  uintptr_t afio;
  /** AFIO clock. */
  struct pbl_clk afio_clk;
  /** Clocks of the ports. */
  const struct pbl_clk *clks;
  /** Number of ports, from A. */
  uint8_t num_ports;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_pinctrl_controller pbl_pinctrl_gd32_afio;
extern const struct pbl_pinctrl_controller_ops pbl_pinctrl_gd32_afio_ops;
/** @endcond */

/** @brief The pin controller. */
#define GD32_AFIO_PINCTRL (&pbl_pinctrl_gd32_afio)

/**
 * @brief Define the GD32 AFIO pin controller.
 *
 * @param sym Symbol of the controller.
 * @param _name Name.
 * @param _base Registers of port A.
 * @param _afio AFIO registers.
 * @param _afio_clk AFIO clock, from PBL_CLK().
 * @param ... Clocks of the ports, from A, PBL_CLK_NONE for a port left out.
 */
#define PBL_PINCTRL_GD32_AFIO_DEFINE(sym, _name, _base, _afio, _afio_clk, ...)                    \
  static const struct pbl_clk sym##_clks[] = {__VA_ARGS__};                                       \
  PBL_DEVICE_STATE_DEFINE(sym);                                                                   \
  PBL_DEVICE_INSTANCE(sym, struct pbl_pinctrl_gd32_afio, struct pbl_pinctrl_controller, ctrl) = { \
    .ctrl = PBL_PINCTRL_CONTROLLER_INIT(sym, _name, nullptr, &pbl_pinctrl_gd32_afio_ops,          \
                                        PBL_ARRAY_SIZE(sym##_clks) * 16U, nullptr),               \
    .base = (_base),                                                                              \
    .afio = (_afio),                                                                              \
    .afio_clk = _afio_clk,                                                                        \
    .clks = sym##_clks,                                                                           \
    .num_ports = PBL_ARRAY_SIZE(sym##_clks),                                                      \
  }

/** @} */
