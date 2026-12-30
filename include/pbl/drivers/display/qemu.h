/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/display/driver.h>
#include <pbl/drivers/display/panel/ls013b7dd02.h>

/**
 * @defgroup drivers_display_qemu QEMU display
 * @ingroup drivers_display
 * @brief @ref drivers_display driver for the QEMU framebuffer display peripheral.
 *
 * Rows are copied to the peripheral's framebuffer, which is also the one the board reserves for the
 * display, and shown at once; updates complete before pbl_display_update() returns. The image is
 * not rotated. The peripheral emulates the display configured here: at init it is given the size,
 * the format and, for a round display, the mask of the round panel, and fails to initialize if it
 * does not take them.
 * @{
 */

/** @brief QEMU display. */
struct pbl_display_qemu {
  /** Display. */
  struct pbl_display disp;
  /** Register base address. */
  uintptr_t base;
  /** Round mask computed at init, of @c CONFIG_DISPLAY_QEMU_HEIGHT / 2 rows, or NULL. */
  uint8_t *round_mask;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_display_ops pbl_display_qemu_ops;
/** @endcond */

/** @cond INTERNAL_HIDDEN */
#if defined(CONFIG_DISPLAY_QEMU_FORMAT_MONO)
#define PBL_DISPLAY_QEMU_FORMAT PBL_DISPLAY_FORMAT_MONO
#elif defined(CONFIG_DISPLAY_QEMU_FORMAT_L2)
#define PBL_DISPLAY_QEMU_FORMAT PBL_DISPLAY_FORMAT_L2
#elif defined(CONFIG_DISPLAY_QEMU_FORMAT_L4)
#define PBL_DISPLAY_QEMU_FORMAT PBL_DISPLAY_FORMAT_L4
#elif defined(CONFIG_DISPLAY_QEMU_FORMAT_L8)
#define PBL_DISPLAY_QEMU_FORMAT PBL_DISPLAY_FORMAT_L8
#elif defined(CONFIG_DISPLAY_QEMU_FORMAT_XRGB1111)
#define PBL_DISPLAY_QEMU_FORMAT PBL_DISPLAY_FORMAT_XRGB1111
#elif defined(CONFIG_DISPLAY_QEMU_FORMAT_XRGB2222)
#define PBL_DISPLAY_QEMU_FORMAT PBL_DISPLAY_FORMAT_XRGB2222
#elif defined(CONFIG_DISPLAY_QEMU_FORMAT_I8)
#define PBL_DISPLAY_QEMU_FORMAT PBL_DISPLAY_FORMAT_I8
#elif defined(CONFIG_DISPLAY_QEMU_FORMAT_RGB565)
#define PBL_DISPLAY_QEMU_FORMAT PBL_DISPLAY_FORMAT_RGB565
#elif defined(CONFIG_DISPLAY_QEMU_FORMAT_RGB565_BE)
#define PBL_DISPLAY_QEMU_FORMAT PBL_DISPLAY_FORMAT_RGB565_BE
#elif defined(CONFIG_DISPLAY_QEMU_FORMAT_RGB888)
#define PBL_DISPLAY_QEMU_FORMAT PBL_DISPLAY_FORMAT_RGB888
#elif defined(CONFIG_DISPLAY_QEMU_FORMAT_XRGB8888)
#define PBL_DISPLAY_QEMU_FORMAT PBL_DISPLAY_FORMAT_XRGB8888
#endif

#if defined(CONFIG_DISPLAY_QEMU_ROUND_MASK_CIRCLE)
#define PBL_DISPLAY_QEMU_ROUND_MASK_DEFINE(sym) \
  static uint8_t sym##_round_mask[CONFIG_DISPLAY_QEMU_HEIGHT / 2];
#define PBL_DISPLAY_QEMU_ROUND_MASK(sym)          sym##_round_mask
#define PBL_DISPLAY_QEMU_ROUND_MASK_COMPUTED(sym) sym##_round_mask
#elif defined(CONFIG_DISPLAY_QEMU_ROUND_MASK_LS013B7DD02)
#define PBL_DISPLAY_QEMU_ROUND_MASK_DEFINE(sym)
#define PBL_DISPLAY_QEMU_ROUND_MASK(sym)          pbl_panel_ls013b7dd02_round_mask
#define PBL_DISPLAY_QEMU_ROUND_MASK_COMPUTED(sym) nullptr
#else
#define PBL_DISPLAY_QEMU_ROUND_MASK_DEFINE(sym)
#define PBL_DISPLAY_QEMU_ROUND_MASK(sym)          nullptr
#define PBL_DISPLAY_QEMU_ROUND_MASK_COMPUTED(sym) nullptr
#endif
/** @endcond */

/**
 * @brief Define a QEMU display, of @c CONFIG_DISPLAY_QEMU_WIDTH by @c CONFIG_DISPLAY_QEMU_HEIGHT,
 * in the format @c CONFIG_DISPLAY_QEMU_FORMAT picks and round with @c CONFIG_DISPLAY_QEMU_ROUND, of
 * the mask @c CONFIG_DISPLAY_QEMU_ROUND_MASK picks. The framebuffer region is the one the board
 * reserves for the display.
 *
 * @param sym Symbol of the display.
 * @param _name Name.
 * @param _base Register base address.
 * @param _fb Framebuffer base address.
 * @param _fb_size Framebuffer region size.
 */
#define PBL_DISPLAY_QEMU_DEFINE(sym, _name, _base, _fb, _fb_size)                                \
  PBL_DISPLAY_STATE_DEFINE(sym);                                                                 \
  PBL_DISPLAY_QEMU_ROUND_MASK_DEFINE(sym)                                                        \
  PBL_DEVICE_INSTANCE(sym, struct pbl_display_qemu, struct pbl_display, disp) = {                \
    .disp = PBL_DISPLAY_INIT_FRAMEBUFFER(sym, _name, nullptr, &pbl_display_qemu_ops,             \
                                         CONFIG_DISPLAY_QEMU_WIDTH, CONFIG_DISPLAY_QEMU_HEIGHT,  \
                                         PBL_DISPLAY_QEMU_FORMAT, false, _fb, _fb_size, nullptr, \
                                         .round_mask = PBL_DISPLAY_QEMU_ROUND_MASK(sym)),        \
    .base = (_base),                                                                             \
    .round_mask = PBL_DISPLAY_QEMU_ROUND_MASK_COMPUTED(sym),                                     \
  }

/** @} */
