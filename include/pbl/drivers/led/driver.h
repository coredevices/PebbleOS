/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/led.h>
#include <pbl/kernel/mutex.h>

/**
 * @defgroup drivers_led_driver LED drivers
 * @ingroup drivers_led
 * @brief Interface for LED drivers.
 *
 * A driver embeds a struct pbl_led in its instance, sets it up with PBL_LED_STATE_DEFINE() and
 * PBL_LED_INIT(), and implements the struct pbl_led_ops the class calls.
 * @{
 */

/** @brief LED driver operations, called with the device lock held. */
struct pbl_led_ops {
  /** Apply a brightness, 0 being off, and a color as 0xRRGGBB. */
  int (*set)(const struct pbl_led *led, uint8_t brightness, uint32_t rgb_color);
  /** Optional. Configure the controller again, then apply the brightness and color. */
  int (*refresh)(const struct pbl_led *led, uint8_t brightness, uint32_t rgb_color);
};

/** @brief LED class state. */
struct pbl_led_state {
  /** Device lock. */
  struct pbl_mutex lock;
};

/** @brief LED. */
struct pbl_led {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_led_ops *ops;
  /** Class state. */
  struct pbl_led_state *state;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_led_class;
/** @endcond */

/**
 * @brief Define the state of an LED, its device's and its class's.
 *
 * @param sym Symbol of the instance.
 */
#define PBL_LED_STATE_DEFINE(sym)                       \
  PBL_DEVICE_STATE_DEFINE(sym);                         \
  static struct pbl_led_state sym##_led_class_state = { \
    .lock = PBL_MUTEX_INITIALIZER,                      \
  }

/**
 * @brief Initialize a struct pbl_led.
 *
 * @param sym Symbol of the instance, with its state defined by PBL_LED_STATE_DEFINE().
 * @param _name Name.
 * @param _init Device init function, or NULL.
 * @param _parent Parent device, e.g. the bus of the controller, or NULL.
 * @param _ops Driver operations.
 */
#define PBL_LED_INIT(sym, _name, _init, _parent, _ops)                        \
  {                                                                           \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, _init, _parent, &pbl_led_class), \
    .ops = (_ops),                                                            \
    .state = &sym##_led_class_state,                                          \
  }

/** @} */
