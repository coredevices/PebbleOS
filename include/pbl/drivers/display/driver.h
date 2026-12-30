/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/display.h>
#include <pbl/drivers/ram.h>
#include <pbl/kernel/timer.h>

/**
 * @defgroup drivers_display_driver Display drivers
 * @ingroup drivers_display
 * @brief Interface for display drivers.
 *
 * A driver embeds a struct pbl_display in its instance, sets it up with
 * PBL_DISPLAY_STATE_DEFINE() and PBL_DISPLAY_INIT() or PBL_DISPLAY_INIT_FRAMEBUFFER(), implements
 * the struct pbl_display_ops the class calls and reports the end of an update with
 * pbl_display_complete().
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_display_state {
  volatile bool busy;
  bool rotated;
  pbl_display_callback_t cb;
  void *arg;
  // Ends an update the driver does not complete
  struct pbl_timer timeout;
  const struct pbl_display *disp;
};
/** @endcond */

/**
 * @brief Display driver operations.
 *
 * The class layer owns the update state and the rotation request; drivers move rows to the panel
 * and report the end of an update with pbl_display_complete().
 */
struct pbl_display_ops {
  /** Set the display up, with the panel on. Returns 0 or a negative errno. */
  int (*init)(const struct pbl_display *disp);
  /** Turn the panel on. Returns 0 or a negative errno. */
  int (*enable)(const struct pbl_display *disp);
  /** Turn the panel off. Returns 0 or a negative errno. */
  int (*disable)(const struct pbl_display *disp);
  /**
   * Turn the image by 180 degrees, mounting rotation included, from the next update. The image
   * the panel holds may be left as it is, turned or cleared. Returns 0 or a negative errno.
   */
  int (*set_rotated)(const struct pbl_display *disp, bool rotated);
  /**
   * Start sending rows @p y0 to @p y1 of @p buf, at most @ref pbl_display_props.max_update_rows
   * of them. Returns 0 if pbl_display_complete() will be called, or a negative errno.
   */
  int (*update)(const struct pbl_display *disp, const struct pbl_display_buffer *buf, uint16_t y0,
                uint16_t y1);
  /**
   * Send the area from @p x0, @p y0 to @p x1, @p y1, which @p buf starts with, and return once
   * it is out. Optional. Returns 0 or a negative errno.
   */
  int (*write)(const struct pbl_display *disp, const struct pbl_display_buffer *buf, uint16_t x0,
               uint16_t y0, uint16_t x1, uint16_t y1);
  /** Clear the image held by the panel. Optional. Returns 0 or a negative errno. */
  int (*clear)(const struct pbl_display *disp);
  /** Set the colors of the indexes, for @ref PBL_DISPLAY_FORMAT_I8. Optional. */
  int (*set_palette)(const struct pbl_display *disp, const uint32_t *colors, size_t count);
  /**
   * Optional. Stop the update in progress, which the class then completes with @c -ETIMEDOUT:
   * pbl_display_complete() is not called for it anymore. Called with interrupts locked.
   */
  void (*abort)(const struct pbl_display *disp);
};

/** @brief A display. */
struct pbl_display {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_display_ops *ops;
  /** Runtime state. */
  struct pbl_display_state *state;
  /** Properties. */
  struct pbl_display_props props;
  /** Memory the board reserves for the framebuffer, or NULL. */
  uint8_t *framebuffer;
  /** Its size, in bytes. */
  size_t framebuffer_size;
  /** RAM device the memory is in, or NULL when it is always powered. */
  const struct pbl_ram *framebuffer_ram;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_display_class;
/** @endcond */

/**
 * @brief Most rows per update of a display @p _height rows high that stages its updates, for its
 * @ref pbl_display_props.max_update_rows and the size of its transfer buffer.
 *
 * @c CONFIG_DISPLAY_MAX_UPDATE_ROWS, or the whole panel if it is 0 or larger.
 *
 * @param _height Height, in pixels.
 */
#if defined(CONFIG_DISPLAY_MAX_UPDATE_ROWS) && (CONFIG_DISPLAY_MAX_UPDATE_ROWS > 0)
#define PBL_DISPLAY_MAX_UPDATE_ROWS(_height) \
  (((_height) < CONFIG_DISPLAY_MAX_UPDATE_ROWS) ? (_height) : CONFIG_DISPLAY_MAX_UPDATE_ROWS)
#else
#define PBL_DISPLAY_MAX_UPDATE_ROWS(_height) (_height)
#endif

/**
 * @brief Define the class state of display @p sym, for the @c PBL_*_DEFINE() macro of a driver.
 *
 * @param sym Symbol of the display instance.
 */
#define PBL_DISPLAY_STATE_DEFINE(sym) \
  PBL_DEVICE_STATE_DEFINE(sym);       \
  static struct pbl_display_state sym##_display_state

/**
 * @brief Initializer for the struct pbl_display of display @p sym, with the memory the board
 * reserves for its framebuffer.
 *
 * @param sym Symbol of the display instance, with its state defined by
 *            PBL_DISPLAY_STATE_DEFINE().
 * @param _name Name.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 * @param _width Width, in pixels.
 * @param _height Height, in pixels.
 * @param _format Framebuffer format.
 * @param _rotated Panel mounted upside down.
 * @param _fb Memory reserved for the framebuffer, or 0.
 * @param _fb_size Its size, in bytes, at least a frame.
 * @param _fb_ram RAM device the memory is in, kept powered by the display, or NULL.
 * @param ... Other properties, designated initializers of struct pbl_display_props.
 */
#define PBL_DISPLAY_INIT_FRAMEBUFFER(sym, _name, _parent, _ops, _width, _height, _format,        \
                                     _rotated, _fb, _fb_size, _fb_ram, ...)                      \
  {                                                                                              \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, pbl_display_dev_init, _parent, &pbl_display_class), \
    .ops = (_ops),                                                                               \
    .state = &sym##_display_state,                                                               \
    .props =                                                                                     \
        {.width = (_width),                                                                      \
         .height = (_height),                                                                    \
         .format = (_format),                                                                    \
         .rotated = (_rotated),                                                                  \
         __VA_ARGS__},                                                                           \
    .framebuffer = (uint8_t *)(uintptr_t)(_fb),                                                  \
    .framebuffer_size = (_fb_size),                                                              \
    .framebuffer_ram = (_fb_ram),                                                                \
  }

/**
 * @brief Initializer for the struct pbl_display of display @p sym.
 *
 * @param sym Symbol of the display instance, with its state defined by
 *            PBL_DISPLAY_STATE_DEFINE().
 * @param _name Name.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 * @param _width Width, in pixels.
 * @param _height Height, in pixels.
 * @param _format Framebuffer format.
 * @param _rotated Panel mounted upside down.
 * @param ... Other properties, designated initializers of struct pbl_display_props.
 */
#define PBL_DISPLAY_INIT(sym, _name, _parent, _ops, _width, _height, _format, _rotated, ...)      \
  PBL_DISPLAY_INIT_FRAMEBUFFER(sym, _name, _parent, _ops, _width, _height, _format, _rotated, 0U, \
                               0U, nullptr, __VA_ARGS__)

/**
 * @brief Device init of every display: sets the class state up, then calls the driver's init.
 *
 * @param dev Display device.
 * @return 0 or a negative errno.
 */
int pbl_display_dev_init(const struct pbl_device *dev);

/**
 * @brief Report the end of the update in flight.
 *
 * Called by the display driver, typically from its interrupt handler.
 *
 * @param disp Display.
 * @param status 0 or a negative errno.
 */
void pbl_display_complete(const struct pbl_display *disp, int status);

/**
 * @brief Compute the round mask of the circle inscribed in a display, an ellipse for a display that
 * is not square.
 *
 * Pixels whose centers fall outside it are hidden.
 *
 * @param[out] mask Pixels hidden at each end of the rows of the top half, @p height / 2 of them.
 * @param width Width, in pixels, at most 511.
 * @param height Height, in pixels.
 */
void pbl_display_round_mask_circle(uint8_t *mask, uint16_t width, uint16_t height);

/** @} */
