/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/gpio.h>
#include <pbl/drivers/input/touch/driver.h>
#include <pbl/drivers/intc.h>
#include <pbl/drivers/spi.h>
#include <pbl/kernel/work.h>

/**
 * @defgroup drivers_touch_ads7846 ADS7846
 * @ingroup drivers_touch
 * @brief @ref drivers_touch for the TI ADS7846 and the controllers of 4-wire resistive
 * touchscreens compatible with it, such as the TSC2046.
 *
 * The chip pulls its pen interrupt line low while the panel is touched, but for the time of a
 * conversion. The driver takes the falling edge as the start of a touch, then samples the
 * position every 10 ms for as long as the line stays low. A position is the average of four
 * conversions of each axis, taken between the readings the tree gives for the edges of the panel.
 * The drivers of the panel stay on for the conversions of a position, and the chip powers down
 * after the last one. A position is reported once the line is still low at the next one, so a pen
 * lifted while converting reports none.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_touch_ads7846;

struct pbl_touch_ads7846_state {
  const struct pbl_touch_ads7846 *ads;
  struct pbl_delayed_work work;
  bool enabled;
  bool pending;
  bool reported;
  uint16_t x;
  uint16_t y;
};
/** @endcond */

/** @brief ADS7846. */
struct pbl_touch_ads7846 {
  /** Touchscreen, child of the SPI bus. */
  struct pbl_touch touch;
  /** Driver state. */
  struct pbl_touch_ads7846_state *state;
  /** SPI device. */
  struct pbl_spi_dev spi;
  /** Pen interrupt, on its falling edge. */
  struct pbl_irq_spec irq;
  /** Pen interrupt line, active while the panel is touched. */
  struct pbl_gpio pendown;
  /** Readings at the first and last X coordinates. */
  uint16_t x_min, x_max;
  /** Readings at the first and last Y coordinates. */
  uint16_t y_min, y_max;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_touch_ops pbl_touch_ads7846_ops;
/** @endcond */

/**
 * @brief Define an ADS7846.
 *
 * @param sym Symbol of the touchscreen.
 * @param _bus SPI bus.
 * @param _cs Chip select index.
 * @param _max_hz Maximum clock frequency, in Hz.
 * @param _irq Pen interrupt, from PBL_IRQ_SPEC().
 * @param _pendown Pen interrupt line, from PBL_GPIO().
 * @param _size_x Number of X coordinates it reports.
 * @param _size_y Number of Y coordinates it reports.
 * @param _inverted_x X axis is inverted.
 * @param _inverted_y Y axis is inverted.
 * @param _swapped_x_y X and Y axes are swapped.
 * @param _x_min Reading at the first X coordinate.
 * @param _x_max Reading at the last X coordinate.
 * @param _y_min Reading at the first Y coordinate.
 * @param _y_max Reading at the last Y coordinate.
 */
#define PBL_TOUCH_ADS7846_DEFINE(sym, _bus, _cs, _max_hz, _irq, _pendown, _size_x, _size_y,        \
                                 _inverted_x, _inverted_y, _swapped_x_y, _x_min, _x_max, _y_min,   \
                                 _y_max)                                                           \
  static_assert((_x_min) < (_x_max) && (_y_min) < (_y_max), "the readings have to go up");         \
  PBL_TOUCH_STATE_DEFINE(sym);                                                                     \
  static struct pbl_touch_ads7846_state sym##_ads7846_state;                                       \
  PBL_DEVICE_INSTANCE(sym, struct pbl_touch_ads7846, struct pbl_touch, touch) = {                  \
    .touch = PBL_TOUCH_INIT(sym, "ads7846", &(_bus)->dev, &pbl_touch_ads7846_ops,                  \
                            .size_x = (_size_x), .size_y = (_size_y), .inverted_x = (_inverted_x), \
                            .inverted_y = (_inverted_y), .swapped_x_y = (_swapped_x_y)),           \
    .state = &sym##_ads7846_state,                                                                 \
    .spi = PBL_SPI_DEV(_bus, _cs, _max_hz, PBL_SPI_MODE_0),                                        \
    .irq = _irq,                                                                                   \
    .pendown = _pendown,                                                                           \
    .x_min = (_x_min),                                                                             \
    .x_max = (_x_max),                                                                             \
    .y_min = (_y_min),                                                                             \
    .y_max = (_y_max),                                                                             \
  }

/** @} */
