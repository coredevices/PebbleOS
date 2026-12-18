/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/display/driver.h>
#include <pbl/drivers/display/mipi_dbi/driver.h>
#include <pbl/drivers/display/panel/driver.h>
#include <pbl/drivers/memc/driver.h>

/**
 * @defgroup drivers_display_mipi_dbi_mmio Memory-mapped MIPI DBI
 * @ingroup drivers_display
 * @brief @ref drivers_display driver for a panel with frame memory on a memory bus, as MIPI DBI
 * type B.
 *
 * The panel is on a chip select of a memory controller, its parent, which generates the write and
 * read strobes of the bus, with an address line as the data/command select: the panel then has a
 * command register and a data register, at two addresses. The display is the @ref drivers_mipi_dbi
 * host of the panel, through which the panel driver sends its commands. The panel, a device of
 * the same node, comes up first.
 *
 * The bus has 16 data lines. The framebuffer format is @ref PBL_DISPLAY_FORMAT_RGB565, with rows
 * aligned to two bytes, written a pixel at a time into the window of the frame memory the panel
 * opens. An update is over when it returns. A display turned by 180 degrees is turned by the panel,
 * whose frame memory is cleared before its image goes on.
 * @{
 */

/** @brief Memory-mapped MIPI DBI display. */
struct pbl_display_mipi_dbi_mmio {
  /** Display. */
  struct pbl_display disp;
  /** Command register. */
  uintptr_t cmd;
  /** Data register. */
  uintptr_t data;
  /** Panel. */
  const struct pbl_panel *panel;
  /** Mounting rotation of the panel, in degrees. */
  uint16_t rotation;
};

/** @brief MIPI DBI host of a memory-mapped MIPI DBI display. */
struct pbl_display_mipi_dbi_mmio_dbi {
  /** Host, child of the display. */
  struct pbl_mipi_dbi dbi;
  /** Display. */
  const struct pbl_display_mipi_dbi_mmio *mmio;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_display_ops pbl_display_mipi_dbi_mmio_ops;
extern const struct pbl_mipi_dbi_ops pbl_display_mipi_dbi_mmio_dbi_ops;
/** @endcond */

/**
 * @brief Define a memory-mapped MIPI DBI display and its MIPI DBI host.
 *
 * @param sym Symbol of the panel: the display is @c sym_display and its host @c sym_dbi.
 * @param _name Name of the panel: the display and the host add @c _display and @c _dbi to it.
 * @param _memc Memory controller the panel is on.
 * @param _cmd Address of the command register.
 * @param _data Address of the data register.
 * @param _io_width Width of the registers, in bytes: 2.
 * @param _panel Panel.
 * @param _width Its visible columns.
 * @param _height Its visible lines.
 * @param _rotation Its rotation, 0 or 180 degrees.
 */
#define PBL_DISPLAY_MIPI_DBI_MMIO_DEFINE(sym, _name, _memc, _cmd, _data, _io_width, _panel, \
                                         _width, _height, _rotation)                        \
  static_assert((_io_width) == 2, "16 data lines");                                         \
  static_assert((_rotation) == 0 || (_rotation) == 180, "rotation of 0 or 180 degrees");    \
  extern const struct pbl_mipi_dbi sym##_dbi;                                               \
  PBL_DISPLAY_STATE_DEFINE(sym##_display);                                                  \
  PBL_DEVICE_INSTANCE(sym##_display, struct pbl_display_mipi_dbi_mmio, struct pbl_display,  \
                      disp) = {                                                             \
    .disp = PBL_DISPLAY_INIT(sym##_display, _name "_display", &(_memc)->dev,                \
                             &pbl_display_mipi_dbi_mmio_ops, _width, _height,               \
                             PBL_DISPLAY_FORMAT_RGB565, false),                             \
    .cmd = (_cmd),                                                                          \
    .data = (_data),                                                                        \
    .panel = (_panel),                                                                      \
    .rotation = (_rotation),                                                                \
  };                                                                                        \
  PBL_DEVICE_DEPENDS(sym##_display, &sym##_display_inst.disp.dev, &(_panel)->dev);          \
  PBL_DEVICE_STATE_DEFINE(sym##_dbi);                                                       \
  PBL_DEVICE_INSTANCE(sym##_dbi, struct pbl_display_mipi_dbi_mmio_dbi, struct pbl_mipi_dbi, \
                      dbi) = {                                                              \
    .dbi = PBL_MIPI_DBI_INIT(sym##_dbi, _name "_dbi", &sym##_display_inst.disp.dev,         \
                             &pbl_display_mipi_dbi_mmio_dbi_ops),                           \
    .mmio = &sym##_display_inst,                                                            \
  }

/** @} */
