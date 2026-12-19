/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/display/mipi_dbi.h>
#include <pbl/drivers/display/panel/driver.h>
#include <pbl/drivers/gpio.h>
#include <pbl/drivers/regulator.h>

/**
 * @defgroup drivers_panel_st7789 ST7789
 * @ingroup drivers_panel
 * @brief @ref drivers_panel driver for TFT panels on the Sitronix ST7789 driver IC, on MIPI DBI
 * type B with 16 data lines.
 *
 * The panel takes RGB565 pixels into its frame memory, of 240 columns by 320 lines, through its
 * @ref drivers_mipi_dbi host. The glass may show part of it: the porches of its timing are the
 * columns and lines of the memory before and after the visible ones. The panel takes its frame
 * turned by 180 degrees, or mirrored.
 *
 * It is powered from its supply, with the reset line held while it is down.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_panel_st7789_state {
  bool awake;
  uint8_t address_mode;
};

extern const struct pbl_panel_ops pbl_panel_st7789_ops;
int pbl_panel_st7789_init(const struct pbl_device *dev);
/** @endcond */

/** @brief ST7789 panel. */
struct pbl_panel_st7789 {
  /** Panel. */
  struct pbl_panel panel;
  /** Driver runtime state. */
  struct pbl_panel_st7789_state *state;
  /** MIPI DBI host. */
  const struct pbl_mipi_dbi *dbi;
  /** Reset line, active while the IC is held in reset. */
  struct pbl_gpio reset;
  /** Supply. */
  const struct pbl_regulator *supply;
};

/**
 * @brief Define an ST7789 panel.
 *
 * @param sym Symbol of the panel.
 * @param _name Name.
 * @param _dbi MIPI DBI host.
 * @param _reset Reset line, from PBL_GPIO().
 * @param _supply Supply.
 * @param _width Visible columns.
 * @param _height Visible lines.
 * @param _hbp Columns of the frame memory before the visible ones.
 * @param _hfp Columns of the frame memory after the visible ones.
 * @param _vbp Lines of the frame memory before the visible ones.
 * @param _vfp Lines of the frame memory after the visible ones.
 */
#define PBL_PANEL_ST7789_DEFINE(sym, _name, _dbi, _reset, _supply, _width, _height, _hbp, _hfp, \
                                _vbp, _vfp)                                                     \
  PBL_DEVICE_STATE_DEFINE(sym);                                                                 \
  static struct pbl_panel_st7789_state sym##_st7789_state;                                      \
  static const struct pbl_panel_timing sym##_timing = {                                         \
    .hactive = (_width),                                                                        \
    .hback_porch = (_hbp),                                                                      \
    .hfront_porch = (_hfp),                                                                     \
    .vactive = (_height),                                                                       \
    .vback_porch = (_vbp),                                                                      \
    .vfront_porch = (_vfp),                                                                     \
  };                                                                                            \
  PBL_DEVICE_INSTANCE(sym, struct pbl_panel_st7789, struct pbl_panel, panel) = {                \
    .panel = PBL_PANEL_INIT(sym, _name, pbl_panel_st7789_init, nullptr, &pbl_panel_st7789_ops,  \
                            &sym##_timing, PBL_PANEL_BUS_FORMAT_MIPI_DBI_B16_RGB565),           \
    .state = &sym##_st7789_state,                                                               \
    .dbi = (_dbi),                                                                              \
    .reset = _reset,                                                                            \
    .supply = (_supply),                                                                        \
  }

/** @} */
