/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/pinctrl/driver.h>
#include <pbl/drivers/syscon.h>

/**
 * @defgroup drivers_pinctrl_da1453x DA1453X pin controller
 * @ingroup drivers_pinctrl
 * @brief @ref drivers_pinctrl controller of the Renesas DA1453X port P0.
 *
 * Any pin takes any function, but for the analog inputs. A pin is PBL_PINCTRL_DA1453X_PIN() of a
 * pin and a function, or'ed with its options. A pin without options is an input without pulls.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
#define PBL_PINCTRL_DA1453X_PIN_MSK  0x0000000fU
#define PBL_PINCTRL_DA1453X_PID_MSK  0x00001f00U
#define PBL_PINCTRL_DA1453X_PUPD_MSK 0x00030000U
#define PBL_PINCTRL_DA1453X_OUT_SET  (1U << 18)
#define PBL_PINCTRL_DA1453X_OUT_HIGH (1U << 19)
#define PBL_PINCTRL_DA1453X_NUM_PADS 12U
/** @endcond */

/**
 * @name Pins
 * @{
 */
#define DA1453X_P0_0  0U
#define DA1453X_P0_1  1U
#define DA1453X_P0_2  2U
#define DA1453X_P0_3  3U
#define DA1453X_P0_4  4U
#define DA1453X_P0_5  5U
#define DA1453X_P0_6  6U
#define DA1453X_P0_7  7U
#define DA1453X_P0_8  8U
#define DA1453X_P0_9  9U
#define DA1453X_P0_10 10U
#define DA1453X_P0_11 11U
/** @} */

/**
 * @name Functions
 * @{
 */
#define DA1453X_PID_GPIO           0U
#define DA1453X_PID_UART1_RX       1U
#define DA1453X_PID_UART1_TX       2U
#define DA1453X_PID_UART2_RX       3U
#define DA1453X_PID_UART2_TX       4U
#define DA1453X_PID_SYS_CLK        5U
#define DA1453X_PID_LP_CLK         6U
#define DA1453X_PID_SPI_DATA_READY 7U
#define DA1453X_PID_I2C_SCL        9U
#define DA1453X_PID_I2C_SDA        10U
#define DA1453X_PID_PWM5           11U
#define DA1453X_PID_PWM6           12U
#define DA1453X_PID_PWM7           13U
#define DA1453X_PID_ADC            15U
#define DA1453X_PID_PWM0           16U
#define DA1453X_PID_PWM1           17U
#define DA1453X_PID_BLE_DIAG       18U
#define DA1453X_PID_UART1_CTSN     19U
#define DA1453X_PID_UART1_RTSN     20U
#define DA1453X_PID_PWM2           23U
#define DA1453X_PID_PWM3           24U
#define DA1453X_PID_PWM4           25U
#define DA1453X_PID_SPI_DI         26U
#define DA1453X_PID_SPI_DO         27U
#define DA1453X_PID_SPI_CLK        28U
#define DA1453X_PID_SPI_CSN0       29U
#define DA1453X_PID_SPI_CSN1       30U
/** @} */

/**
 * @brief Pin function.
 *
 * @param pin Pin, DA1453X_P0_0 to DA1453X_P0_11.
 * @param pid Function, a DA1453X_PID_ value.
 */
#define PBL_PINCTRL_DA1453X_PIN(pin, pid) (((uint32_t)(pid) << 8) | (uint32_t)(pin))

/**
 * @name Pin options
 * @{
 */
#define PBL_PINCTRL_DA1453X_NO_PULL    0U
#define PBL_PINCTRL_DA1453X_PULL_UP    (1U << 16)
#define PBL_PINCTRL_DA1453X_PULL_DOWN  (2U << 16)
#define PBL_PINCTRL_DA1453X_PUSH_PULL  (3U << 16)
#define PBL_PINCTRL_DA1453X_INPUT      0U
#define PBL_PINCTRL_DA1453X_OUTPUT_LOW (PBL_PINCTRL_DA1453X_PUSH_PULL | PBL_PINCTRL_DA1453X_OUT_SET)
#define PBL_PINCTRL_DA1453X_OUTPUT_HIGH \
  (PBL_PINCTRL_DA1453X_OUTPUT_LOW | PBL_PINCTRL_DA1453X_OUT_HIGH)
/** @} */

/** @brief DA1453X pin controller. */
struct pbl_pinctrl_da1453x {
  /** Pin controller. */
  struct pbl_pinctrl_controller ctrl;
  /** Registers. */
  uintptr_t base;
  /** Always-on CRG, a system controller. */
  const struct pbl_syscon *crg_aon;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_pinctrl_controller pbl_pinctrl_da1453x;
extern const struct pbl_pinctrl_controller_ops pbl_pinctrl_da1453x_ops;
/** @endcond */

/** @brief The pin controller. */
#define DA1453X_PINCTRL (&pbl_pinctrl_da1453x)

/**
 * @brief Define the DA1453X pin controller.
 *
 * @param sym Symbol of the controller.
 * @param _name Name.
 * @param _base Registers.
 * @param _crg_aon Always-on CRG, a system controller.
 */
#define PBL_PINCTRL_DA1453X_DEFINE(sym, _name, _base, _crg_aon)                                 \
  PBL_DEVICE_STATE_DEFINE(sym);                                                                 \
  PBL_DEVICE_INSTANCE(sym, struct pbl_pinctrl_da1453x, struct pbl_pinctrl_controller, ctrl) = { \
    .ctrl = PBL_PINCTRL_CONTROLLER_INIT(sym, _name, nullptr, &pbl_pinctrl_da1453x_ops,          \
                                        PBL_PINCTRL_DA1453X_NUM_PADS, nullptr),                 \
    .base = (_base),                                                                            \
    .crg_aon = (_crg_aon),                                                                      \
  }

/** @} */
