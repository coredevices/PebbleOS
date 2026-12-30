/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/display/driver.h>
#include <pbl/drivers/memc/driver.h>

/**
 * @defgroup drivers_display_ili9320 ILITEK ILI9320
 * @ingroup drivers_display
 * @brief @ref drivers_display driver for the panels on an ILITEK ILI9320, on a memory bus.
 *
 * The ILI9320 drives a TFT panel of 240 by 320 pixels from its own frame memory, written over
 * its 16-bit parallel interface: here a chip select of a memory controller, with an address line
 * as the register select, so the panel is an index register and a data register. Pixels are
 * written one at a time, in RGB565, and an update completes before it returns.
 *
 * The framebuffer is @ref PBL_DISPLAY_FORMAT_RGB565, or @ref PBL_DISPLAY_FORMAT_XRGB2222 with
 * @c CONFIG_DISPLAY_ILI9320_FORMAT_XRGB2222, half the size, which the driver widens as it writes.
 *
 * @code{.c}
 * PBL_DISPLAY_ILI9320_DEFINE(s_display, "display", &s_exmc.memc, 0x64000000, 0x65000000, 2, 0);
 * @endcode
 * @{
 */

/** @cond INTERNAL_HIDDEN */
#if defined(CONFIG_DISPLAY_ILI9320_FORMAT_XRGB2222)
#define PBL_DISPLAY_ILI9320_FORMAT PBL_DISPLAY_FORMAT_XRGB2222
#else
#define PBL_DISPLAY_ILI9320_FORMAT PBL_DISPLAY_FORMAT_RGB565
#endif

#define PBL_DISPLAY_ILI9320_WIDTH  240U
#define PBL_DISPLAY_ILI9320_HEIGHT 320U

extern const struct pbl_display_ops pbl_display_ili9320_ops;
/** @endcond */

/** @brief Panel on an ILI9320. */
struct pbl_display_ili9320 {
  /** Display. */
  struct pbl_display disp;
  /** Index register. */
  uintptr_t index;
  /** Data register. */
  uintptr_t data;
};

/**
 * @brief Define a panel on an ILI9320.
 *
 * @param sym Symbol of the display.
 * @param _name Name.
 * @param _memc Memory controller of its chip select.
 * @param _index Address of the index register.
 * @param _data Address of the data register.
 * @param _io_width Width of the registers, in bytes: 2.
 * @param _rotation Mounting rotation of the panel, in degrees: 0 or 180.
 */
#define PBL_DISPLAY_ILI9320_DEFINE(sym, _name, _memc, _index, _data, _io_width, _rotation) \
  static_assert((_io_width) == 2, "16 data lines");                                        \
  static_assert((_rotation) == 0 || (_rotation) == 180, "rotation of 0 or 180 degrees");   \
  PBL_DISPLAY_STATE_DEFINE(sym);                                                           \
  PBL_DEVICE_INSTANCE(sym, struct pbl_display_ili9320, struct pbl_display, disp) = {       \
    .disp = PBL_DISPLAY_INIT(sym, _name, &(_memc)->dev, &pbl_display_ili9320_ops,          \
                             PBL_DISPLAY_ILI9320_WIDTH, PBL_DISPLAY_ILI9320_HEIGHT,        \
                             PBL_DISPLAY_ILI9320_FORMAT, (_rotation) == 180),              \
    .index = (_index),                                                                     \
    .data = (_data),                                                                       \
  }

/** @} */
