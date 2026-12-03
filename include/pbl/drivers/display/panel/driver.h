/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/display/panel.h>

/**
 * @defgroup drivers_panel_driver Panel drivers
 * @ingroup drivers_panel
 * @brief Interface for panel drivers.
 *
 * A driver embeds a struct pbl_panel in its instance, sets it up with PBL_PANEL_INIT(), and
 * implements the struct pbl_panel_ops the class calls.
 * @{
 */

/** @brief Panel driver operations. */
struct pbl_panel_ops {
  /** Power the panel up. Returns 0 or a negative errno. */
  int (*prepare)(const struct pbl_panel *panel);
  /** Turn the image on. Returns 0 or a negative errno. */
  int (*enable)(const struct pbl_panel *panel);
  /** Turn the image off. Returns 0 or a negative errno. */
  int (*disable)(const struct pbl_panel *panel);
  /** Power the panel down. Returns 0 or a negative errno. */
  int (*unprepare)(const struct pbl_panel *panel);
  /**
   * Take the frame rotated and reflected, a mask of @ref pbl_panel_rotation, from the next frame
   * and through power cycles. Optional. Returns 0, @c -ENOTSUP for one the panel cannot take, or
   * another negative errno.
   */
  int (*set_rotation)(const struct pbl_panel *panel, uint32_t rotation);
  /**
   * Write the next pixels from column @p x0 to @p x1 and row @p y0 to @p y1 of the frame, both
   * included. Optional. Returns 0 or a negative errno.
   */
  int (*set_window)(const struct pbl_panel *panel, uint16_t x0, uint16_t y0, uint16_t x1,
                    uint16_t y1);
};

/** @brief A panel. */
struct pbl_panel {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_panel_ops *ops;
  /** Properties. */
  struct pbl_panel_props props;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_panel_class;
/** @endcond */

/**
 * @brief Initializer for the struct pbl_panel of panel @p sym, for the @c PBL_*_DEFINE() macro of
 * a driver, with its device state defined by PBL_DEVICE_STATE_DEFINE().
 *
 * @param sym Symbol of the panel instance.
 * @param _name Name.
 * @param _init Driver device init.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 * @param _timing Timing.
 * @param _bus_format Bus format.
 * @param ... Other properties, designated initializers of struct pbl_panel_props.
 */
#define PBL_PANEL_INIT(sym, _name, _init, _parent, _ops, _timing, _bus_format, ...)            \
  {                                                                                            \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, _init, _parent, &pbl_panel_class), .ops = (_ops), \
    .props = {.timing = (_timing), .bus_format = (_bus_format), __VA_ARGS__}                   \
  }

/** @} */
