/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/device.h>

/**
 * @defgroup drivers_touch Touchscreen
 * @ingroup drivers
 * @brief Touchscreen class.
 *
 * A touchscreen is a struct pbl_touch device and an @ref input device: its driver reports
 * samples (@ref PBL_INPUT_BTN_TOUCH, @ref PBL_INPUT_ABS_X and @ref PBL_INPUT_ABS_Y) and the
 * gestures the controller recognizes through pbl_touch_report() and pbl_touch_report_gesture(),
 * and input listeners consume them.
 *
 * The board describes the touchscreen with the devicetree touchscreen properties
 * (struct pbl_touch_props): the class maps the controller coordinates to the display with them
 * before reporting.
 *
 * The touchscreen is powered while it has users, counted by pbl_touch_enable() and
 * pbl_touch_disable(). Every call into the driver runs with the device lock held, a recursive
 * mutex. Drivers report without it, so that listeners may enable or disable the touchscreen.
 *
 * @code{.c}
 * pbl_touch_enable(TOUCH);
 * // ...
 * pbl_touch_disable(TOUCH);
 * @endcode
 * @{
 */

struct pbl_touch;

/** @brief Touchscreen properties, the devicetree @c touchscreen-* properties. */
struct pbl_touch_props {
  /** Number of X coordinates the controller reports, @c touchscreen-size-x. */
  uint16_t size_x;
  /** Number of Y coordinates the controller reports, @c touchscreen-size-y. */
  uint16_t size_y;
  /** X axis is inverted, @c touchscreen-inverted-x. */
  bool inverted_x;
  /** Y axis is inverted, @c touchscreen-inverted-y. */
  bool inverted_y;
  /** X and Y axes are swapped, after inversion, @c touchscreen-swapped-x-y. */
  bool swapped_x_y;
};

/** @brief Last sample reported by a touchscreen. */
struct pbl_touch_sample {
  /** Touch contact. */
  bool down;
  /** X coordinate. */
  int16_t x;
  /** Y coordinate. */
  int16_t y;
};

/** @brief The board's touchscreen. */
extern const struct pbl_touch *const TOUCH;

/**
 * @brief Get the properties of a touchscreen.
 *
 * @param touch Touchscreen.
 * @return Its properties.
 */
const struct pbl_touch_props *pbl_touch_get_props(const struct pbl_touch *touch);

/**
 * @brief Take a reference on the touchscreen, powering it up on the first one.
 *
 * @param touch Touchscreen.
 * @return 0, -ENODEV if the touchscreen is not ready, or a negative errno, in which case no
 *         reference is taken.
 */
int pbl_touch_enable(const struct pbl_touch *touch);

/**
 * @brief Drop a reference taken with pbl_touch_enable(), powering the touchscreen down on the last
 * one.
 *
 * @param touch Touchscreen.
 * @return 0, -ENODEV if the touchscreen is not ready, -EALREADY if it has no users, or a negative
 *         errno, in which case the reference is dropped anyway.
 */
int pbl_touch_disable(const struct pbl_touch *touch);

/**
 * @brief Check whether the touchscreen has users.
 *
 * @param touch Touchscreen.
 * @return true while powered up.
 */
bool pbl_touch_is_enabled(const struct pbl_touch *touch);

/**
 * @brief Get the last sample reported.
 *
 * @param touch Touchscreen.
 * @param[out] sample Last sample, in display coordinates.
 */
void pbl_touch_get_last(const struct pbl_touch *touch, struct pbl_touch_sample *sample);

/** @} */
