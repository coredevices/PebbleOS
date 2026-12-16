/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/util/size.h>

/**
 * @defgroup drivers_pinctrl Pin control
 * @ingroup drivers
 * @brief Pin controller class.
 *
 * A pin controller is a struct pbl_pinctrl_controller device that routes peripheral signals to
 * pins and sets their pad options. A pin is one 32-bit word in an encoding defined by the
 * controller header, and a state is a list of pins defined by the board. A consumer holds a
 * struct pbl_pinctrl with its default state, an optional sleep state, and its register base,
 * which controllers without a pin multiplexer use to fill the peripheral's own pin select
 * registers. It selects the default state before using the peripheral, and the sleep state, if
 * any, after powering it down:
 *
 * @code{.c}
 * PBL_PINCTRL_STATE_DEFINE(s_uart1_default, SF32LB52_PINCTRL,
 *                          SF32LB52_PA19_USART1_TXD | ...,
 *                          SF32LB52_PA18_USART1_RXD | ...);
 *
 * .pinctrl = PBL_PINCTRL(&s_uart1_default, nullptr, 0),
 *
 * pbl_pinctrl_select_state(&dev->pinctrl, PBL_PINCTRL_STATE_DEFAULT);
 * @endcode
 *
 * Selecting a state the board does not give does nothing, so a consumer whose pins are optional,
 * or that has no sleep state, selects its states the same way either way.
 *
 * Controllers need no initialization, so states can be selected before the devices are
 * initialized, e.g. for the debug console. A controller may have a state of its own, a hog, for
 * pins no device configures, e.g. to remove a pull that would fight what drives them: it is
 * selected when the controller is initialized.
 * @{
 */

struct pbl_pinctrl_controller;

/** @brief A pin state. */
struct pbl_pinctrl_state {
  /** Controller of the pins. */
  const struct pbl_pinctrl_controller *ctrl;
  /** Pins, in the controller's encoding. */
  const uint32_t *pins;
  /** Number of pins. */
  uint8_t num_pins;
};

/**
 * @brief Define a pin state.
 *
 * @param sym Symbol of the state.
 * @param _ctrl Pin controller.
 * @param ... Pins, in the controller's encoding.
 */
#define PBL_PINCTRL_STATE_DEFINE(sym, _ctrl, ...)     \
  static const uint32_t sym##_pins[] = {__VA_ARGS__}; \
  static const struct pbl_pinctrl_state sym = {       \
    .ctrl = (_ctrl),                                  \
    .pins = sym##_pins,                               \
    .num_pins = PBL_ARRAY_SIZE(sym##_pins),           \
  }

/** @brief State identifiers. */
enum pbl_pinctrl_state_id {
  /** Pins in use. */
  PBL_PINCTRL_STATE_DEFAULT,
  /** Pins of a peripheral that is idle, still powered. */
  PBL_PINCTRL_STATE_IDLE,
  /** Pins of a powered-down peripheral. */
  PBL_PINCTRL_STATE_SLEEP,
  /** @cond INTERNAL_HIDDEN */
  PBL_PINCTRL_STATE_COUNT,
  /** @endcond */
};

/** @brief Pin states of a peripheral, as used by a consumer. */
struct pbl_pinctrl {
  /** States by identifier, NULL if the board gives none. */
  const struct pbl_pinctrl_state *states[PBL_PINCTRL_STATE_COUNT];
  /** Register base of the peripheral. */
  uintptr_t reg;
};

/**
 * @brief Initializer for a struct pbl_pinctrl.
 *
 * @param _default Default state.
 * @param _sleep Sleep state, or NULL.
 * @param _reg Register base of the peripheral.
 */
#define PBL_PINCTRL(_default, _sleep, _reg)                                                     \
  {                                                                                             \
    .states = {[PBL_PINCTRL_STATE_DEFAULT] = (_default), [PBL_PINCTRL_STATE_SLEEP] = (_sleep)}, \
    .reg = (_reg),                                                                              \
  }

/**
 * @brief Check whether the board gives a state.
 *
 * @param pinctrl Pin states of the peripheral.
 * @param id State.
 * @return true if the state has pins to select.
 */
static inline bool pbl_pinctrl_has_state(const struct pbl_pinctrl *pinctrl,
                                         enum pbl_pinctrl_state_id id) {
  return id < PBL_PINCTRL_STATE_COUNT && pinctrl->states[id] != nullptr;
}

/**
 * @brief Configure the pins of a state.
 *
 * @param pinctrl Pin states of the peripheral.
 * @param id State.
 * @return 0, also if the board gives no such state, or a negative errno.
 */
int pbl_pinctrl_select_state(const struct pbl_pinctrl *pinctrl, enum pbl_pinctrl_state_id id);

/** @} */
