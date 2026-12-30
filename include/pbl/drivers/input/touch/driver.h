/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/input/touch.h>
#include <pbl/kernel/mutex.h>

/**
 * @defgroup drivers_touch_driver Touchscreen drivers
 * @ingroup drivers_touch
 * @brief Interface for touchscreen drivers.
 *
 * A driver embeds a struct pbl_touch in its instance, sets it up with PBL_TOUCH_STATE_DEFINE()
 * and PBL_TOUCH_INIT(), implements the struct pbl_touch_ops the class calls, and reports with
 * pbl_touch_report() and pbl_touch_report_gesture().
 * @{
 */

/** @brief Touchscreen driver operations, called with the device lock held. */
struct pbl_touch_ops {
  /**
   * Bring the hardware up, leaving it powered down. Returns 0, -ENODEV if the part does not
   * answer, or a negative errno.
   */
  int (*init)(const struct pbl_touch *touch);
  /** Power the touchscreen up and start reporting. */
  int (*enable)(const struct pbl_touch *touch);
  /** Stop reporting and power the touchscreen down. */
  int (*disable)(const struct pbl_touch *touch);
};

/** @brief Touchscreen runtime state. */
struct pbl_touch_state {
  /** Device lock. */
  struct pbl_mutex lock;
  /** Users. */
  uint16_t users;
  /** Last sample reported. */
  struct pbl_touch_sample last;
};

/** @brief Touchscreen. */
struct pbl_touch {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_touch_ops *ops;
  /** Runtime state. */
  struct pbl_touch_state *state;
  /** Properties. */
  struct pbl_touch_props props;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_touch_class;
int pbl_touch_dev_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define the class state of a touchscreen.
 *
 * @param sym Symbol of the instance.
 */
#define PBL_TOUCH_STATE_DEFINE(sym) \
  PBL_DEVICE_STATE_DEFINE(sym);     \
  static struct pbl_touch_state sym##_touch_state = {.lock = PBL_MUTEX_INITIALIZER}

/**
 * @brief Initialize a struct pbl_touch.
 *
 * @param sym Symbol of the instance, as passed to PBL_TOUCH_STATE_DEFINE().
 * @param _name Device name.
 * @param _parent Parent device.
 * @param _ops Driver operations.
 * @param ... Properties, designated initializers of struct pbl_touch_props.
 */
#define PBL_TOUCH_INIT(sym, _name, _parent, _ops, ...)                                       \
  {                                                                                          \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, pbl_touch_dev_init, _parent, &pbl_touch_class), \
    .ops = (_ops),                                                                           \
    .state = &sym##_touch_state,                                                             \
    .props = {__VA_ARGS__},                                                                  \
  }

/**
 * @brief Take the device lock.
 *
 * Drivers take it around the hardware access of their interrupt bottom half.
 *
 * @param touch Touchscreen.
 */
void pbl_touch_lock(const struct pbl_touch *touch);

/**
 * @brief Release the device lock.
 *
 * @param touch Touchscreen.
 */
void pbl_touch_unlock(const struct pbl_touch *touch);

/**
 * @brief Report a sample.
 *
 * Called by the driver from thread context without the device lock held. Samples reported while
 * the touchscreen is disabled are dropped.
 *
 * @param touch Touchscreen.
 * @param down Whether there is a touch contact.
 * @param x X coordinate reported by the controller.
 * @param y Y coordinate reported by the controller.
 */
void pbl_touch_report(const struct pbl_touch *touch, bool down, uint16_t x, uint16_t y);

/**
 * @brief Report a gesture recognized by the controller.
 *
 * Called by the driver from thread context without the device lock held.
 *
 * @param touch Touchscreen.
 * @param code @ref PBL_INPUT_EV_GES code.
 * @param x X coordinate reported by the controller.
 * @param y Y coordinate reported by the controller.
 */
void pbl_touch_report_gesture(const struct pbl_touch *touch, uint16_t code, uint16_t x, uint16_t y);

/** @} */
