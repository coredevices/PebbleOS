/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/backlight.h>
#include <pbl/kernel/mutex.h>

/**
 * @defgroup drivers_backlight_driver Backlight drivers
 * @ingroup drivers_backlight
 * @brief Interface for backlight drivers.
 *
 * A driver embeds a struct pbl_backlight in its instance, sets it up with
 * PBL_BACKLIGHT_STATE_DEFINE() and PBL_BACKLIGHT_INIT(), and implements the
 * struct pbl_backlight_ops the class calls.
 * @{
 */

/** @brief Backlight driver operations, called with the device lock held. */
struct pbl_backlight_ops {
  /** Optional. Bring the hardware up. Returns 0, -ENODEV if the part does not answer, or a negative
   * errno. */
  int (*init)(const struct pbl_backlight *bl);
  /** Apply @p brightness; the state still holds the previous one. */
  int (*set_brightness)(const struct pbl_backlight *bl, uint8_t brightness);
  /**
   * Optional. Map a brightness to a hardware level identifier, for drivers with fewer levels
   * than brightness steps.
   */
  uint8_t (*get_level)(const struct pbl_backlight *bl, uint8_t brightness);
  /** Optional. Re-apply the state to the hardware. */
  int (*refresh)(const struct pbl_backlight *bl);
  /** Optional. Apply @p rgb_color; the state still holds the previous one. */
  int (*set_color)(const struct pbl_backlight *bl, uint32_t rgb_color);
};

/** @brief Backlight runtime state. */
struct pbl_backlight_state {
  /** Device lock. */
  struct pbl_mutex lock;
  /** Brightness, 0 (off) to @ref PBL_BACKLIGHT_BRIGHTNESS_MAX. */
  uint8_t brightness;
  /** Color as 0xRRGGBB, on backlights with color. */
  uint32_t color;
};

/** @brief Backlight. */
struct pbl_backlight {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_backlight_ops *ops;
  /** Runtime state. */
  struct pbl_backlight_state *state;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_backlight_class;
int pbl_backlight_dev_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define the class state of a backlight.
 *
 * @param sym Symbol of the instance.
 */
#define PBL_BACKLIGHT_STATE_DEFINE(sym)                       \
  PBL_DEVICE_STATE_DEFINE(sym);                               \
  static struct pbl_backlight_state sym##_backlight_state = { \
    .lock = PBL_MUTEX_INITIALIZER,                            \
    .color = BACKLIGHT_COLOR_WARM_WHITE,                      \
  }

/**
 * @brief Initialize a struct pbl_backlight.
 *
 * @param sym Symbol of the instance, as passed to PBL_BACKLIGHT_STATE_DEFINE().
 * @param _name Device name.
 * @param _parent Parent device.
 * @param _ops Driver operations.
 */
#define PBL_BACKLIGHT_INIT(sym, _name, _parent, _ops)                                             \
  {                                                                                               \
    .dev =                                                                                        \
        PBL_DEVICE_INIT_CLASS(sym, _name, pbl_backlight_dev_init, _parent, &pbl_backlight_class), \
    .ops = (_ops),                                                                                \
    .state = &sym##_backlight_state,                                                              \
  }

/** @} */
