/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pbl/device.h>

/**
 * @defgroup drivers_display Display
 * @ingroup drivers
 * @brief Display class.
 *
 * A display is a struct pbl_display device that scans a framebuffer out to a panel: a controller
 * driving its panel, or a panel with its own memory on a bus. The framebuffer is owned by the
 * caller and has the display's size and @ref pbl_display_format; an update sends a range of its
 * rows. As in Linux, a panel's mounting rotation is part of the display, and the image is turned
 * by a further 180 degrees on request, e.g. for left-hand wear.
 *
 * A board may also reserve memory for the display's framebuffer, as the devicetree memory-region
 * of the controller, for frames too large for the heap: pbl_display_get_framebuffer() gives it.
 * Memory in a @ref drivers_ram device, only powered while it has users, is kept powered by the
 * display.
 *
 * @code{.c}
 * static void prv_done(int status, void *arg) {
 *   // Runs from the display's interrupt
 * }
 *
 * struct pbl_display_buffer buf = {.data = fb, .pitch = FB_PITCH};
 *
 * ret = pbl_display_update(DISPLAY, &buf, y0, y1, prv_done, nullptr);
 * @endcode
 *
 * An update runs in the background and reports its outcome to a callback run from the display's
 * interrupt, or before pbl_display_update() returns for displays that update synchronously. The
 * display may modify the updated rows while it runs, but restores them before the callback.
 *
 * An update of a display whose driver can abort one ends with @c -ETIMEDOUT when it does not
 * complete within CONFIG_DISPLAY_UPDATE_TIMEOUT_MS, as when the panel stops answering. Calls are
 * made from task context and return 0 or a negative errno: @c -EBUSY while an update is in
 * progress, @c -EINVAL for an invalid row range and @c -ENODEV if the display is not ready.
 *
 * A display that stages its updates in a transfer buffer may take fewer rows per update than it
 * has, pbl_display_max_update_rows(), to keep that buffer small: callers send a larger range in
 * bands of that many rows, one update after the other. pbl_display_update_sync() does so itself.
 *
 * A caller without the memory for a whole frame draws an area at a time in a buffer that only
 * holds that area, and sends each with pbl_display_write(), on a display whose driver takes areas
 * by themselves, as pbl_display_takes_areas() tells.
 * @{
 */

/**
 * @brief Pixel formats of the framebuffer.
 *
 * Pixels smaller than a byte start from its least significant bits, the leftmost first, and rows
 * end at a byte. Channels are listed from the most significant bit, X bits being ignored.
 */
enum pbl_display_format {
  /** 1 bit per pixel, set for white. */
  PBL_DISPLAY_FORMAT_MONO,
  /** 2 bits of gray per pixel. */
  PBL_DISPLAY_FORMAT_L2,
  /** 4 bits of gray per pixel. */
  PBL_DISPLAY_FORMAT_L4,
  /** 8 bits of gray per pixel. */
  PBL_DISPLAY_FORMAT_L8,
  /** 4 bits per pixel, 1 per red, green and blue. */
  PBL_DISPLAY_FORMAT_XRGB1111,
  /** 8 bits per pixel, 2 per red, green and blue. */
  PBL_DISPLAY_FORMAT_XRGB2222,
  /** 8 bits per pixel, an index into the palette set with pbl_display_set_palette(). */
  PBL_DISPLAY_FORMAT_I8,
  /** 16 bits per pixel, little-endian, 5 bits of red, 6 of green and 5 of blue. */
  PBL_DISPLAY_FORMAT_RGB565,
  /** RGB565, big-endian. */
  PBL_DISPLAY_FORMAT_RGB565_BE,
  /** 24 bits per pixel, 8 per red, green and blue, blue in the first byte. */
  PBL_DISPLAY_FORMAT_RGB888,
  /** 32 bits per pixel, little-endian, 8 per red, green and blue. */
  PBL_DISPLAY_FORMAT_XRGB8888,
};

/** @brief Properties of a display. */
struct pbl_display_props {
  /** Width, in pixels. */
  uint16_t width;
  /** Height, in pixels. */
  uint16_t height;
  /** Framebuffer format. */
  enum pbl_display_format format;
  /** Panel mounted upside down. */
  bool rotated;
  /**
   * Pixels hidden at each end of the rows of the top half of a round panel, mirrored in the bottom
   * half, or NULL.
   */
  const uint8_t *round_mask;
  /** Most rows an update takes, or 0 for the whole panel. */
  uint16_t max_update_rows;
};

/** @brief Framebuffer handed to an update. */
struct pbl_display_buffer {
  /** First row. */
  uint8_t *data;
  /** Bytes from one row to the next. */
  uint32_t pitch;
};

/**
 * @brief Completion callback of pbl_display_update().
 *
 * @param status 0 or a negative errno.
 * @param arg Callback argument.
 */
typedef void (*pbl_display_callback_t)(int status, void *arg);

struct pbl_display;

/** @brief The display, defined by the board. */
extern const struct pbl_display *const DISPLAY;

/**
 * @brief Bring up a display, for a user that runs before the devices are initialized.
 *
 * @param disp Display.
 * @return 0, or @c -ENODEV if the display failed to come up.
 */
int pbl_display_init(const struct pbl_display *disp);

/**
 * @brief Get the properties of a display.
 *
 * @param disp Display.
 * @return Its properties.
 */
const struct pbl_display_props *pbl_display_get_props(const struct pbl_display *disp);

/**
 * @brief Get the most rows an update of a display takes.
 *
 * @param disp Display.
 * @return Most rows from @p y0 to @p y1 that pbl_display_update() takes, at most the height.
 */
uint16_t pbl_display_max_update_rows(const struct pbl_display *disp);

/**
 * @brief Check whether a display takes areas by themselves, with pbl_display_write().
 *
 * @param disp Display.
 * @return True if its driver takes them.
 */
bool pbl_display_takes_areas(const struct pbl_display *disp);

/**
 * @brief Get the pixels hidden at each end of a row of a round panel.
 *
 * @param disp Display, with a @ref pbl_display_props.round_mask.
 * @param y Row.
 * @return Pixels hidden at each end of the row.
 */
uint16_t pbl_display_round_inset(const struct pbl_display *disp, uint16_t y);

/**
 * @brief Get the name of a pixel format.
 *
 * @param format Pixel format.
 * @return Its name, in lowercase, e.g. "rgb565".
 */
const char *pbl_display_format_name(enum pbl_display_format format);

/**
 * @brief Get the bytes of a row of pixels in a format.
 *
 * @param format Pixel format.
 * @param width Pixels in the row.
 * @return Bytes from one row to the next in a framebuffer of that format.
 */
uint32_t pbl_display_format_pitch(enum pbl_display_format format, uint16_t width);

/**
 * @brief Set the colors of the indexes of a @ref PBL_DISPLAY_FORMAT_I8 display.
 *
 * @param disp Display.
 * @param colors XRGB8888 colors of indexes 0 to @p count - 1.
 * @param count Colors, at most 256.
 * @return 0, @c -ENOTSUP if the display takes no palette, @c -EINVAL for too many colors, or
 * another negative errno.
 */
int pbl_display_set_palette(const struct pbl_display *disp, const uint32_t *colors, size_t count);

/**
 * @brief Turn the panel on.
 *
 * @param disp Display.
 * @return 0 or a negative errno.
 */
int pbl_display_enable(const struct pbl_display *disp);

/**
 * @brief Turn the panel off.
 *
 * @param disp Display.
 * @return 0 or a negative errno.
 */
int pbl_display_disable(const struct pbl_display *disp);

/**
 * @brief Turn the image by 180 degrees, on top of the mounting rotation, from the next update.
 *
 * The image the panel holds is undefined until all of it is sent again.
 *
 * @param disp Display.
 * @param rotated Turn the image.
 * @return 0 or a negative errno.
 */
int pbl_display_set_rotated(const struct pbl_display *disp, bool rotated);

/**
 * @brief Clear the image held by the panel, if the display supports it.
 *
 * @param disp Display.
 * @return 0, @c -ENOTSUP if the display cannot, or another negative errno.
 */
int pbl_display_clear(const struct pbl_display *disp);

/**
 * @brief Send rows of a framebuffer to the panel, returning once the update has started.
 *
 * @param disp Display.
 * @param buf Framebuffer, valid until @p cb is called.
 * @param y0 First row.
 * @param y1 Last row, at most pbl_display_max_update_rows() rows from @p y0.
 * @param cb Completion callback.
 * @param arg Callback argument.
 * @return 0 if @p cb will be called, or a negative errno.
 */
int pbl_display_update(const struct pbl_display *disp, const struct pbl_display_buffer *buf,
                       uint16_t y0, uint16_t y1, pbl_display_callback_t cb, void *arg);

/**
 * @brief Get the framebuffer the board reserves for a display.
 *
 * It has the display's size and format, and is cleared to 0 when the display comes up.
 *
 * @param disp Display.
 * @param[out] buf Framebuffer.
 * @return 0, @c -ENOENT if the board reserves none, or @c -ENODEV if the display is not ready.
 */
int pbl_display_get_framebuffer(const struct pbl_display *disp, struct pbl_display_buffer *buf);

/**
 * @brief Send rows of a framebuffer to the panel and wait for the update to end.
 *
 * Any number of rows, sent in bands of pbl_display_max_update_rows().
 *
 * @param disp Display.
 * @param buf Framebuffer.
 * @param y0 First row.
 * @param y1 Last row.
 * @return 0 or a negative errno.
 */
int pbl_display_update_sync(const struct pbl_display *disp, const struct pbl_display_buffer *buf,
                            uint16_t y0, uint16_t y1);

/**
 * @brief Send an area held in a buffer of its own to the panel and wait for it to be out.
 *
 * Pixels smaller than a byte: the area starts at a byte of the row, and ends at one or with the
 * row.
 *
 * @param disp Display.
 * @param buf Buffer of the area in the format of the display: it starts with the pixel at
 * @p x0, @p y0 and its pitch is at least the bytes of a row of the area.
 * @param x0 First column.
 * @param y0 First row.
 * @param x1 Last column.
 * @param y1 Last row.
 * @return 0, @c -ENOTSUP if the driver of the display does not take areas by themselves,
 * @c -EINVAL for an invalid area or pitch, or another negative errno.
 */
int pbl_display_write(const struct pbl_display *disp, const struct pbl_display_buffer *buf,
                      uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1);

/**
 * @brief Check whether an update is in progress.
 *
 * @param disp Display.
 * @return True from pbl_display_update() until the callback.
 */
bool pbl_display_update_in_progress(const struct pbl_display *disp);

/** @} */
