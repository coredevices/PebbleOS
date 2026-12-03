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
 * Rows are copied to the peripheral's framebuffer and shown at once; updates complete before
 * pbl_display_update() returns. The image is not rotated. The peripheral emulates the display
 * configured here: at init it is given the size, the format and, for a round display, the mask of
 * the round panel, and fails to initialize if it does not take them.
 * @{
 */

/** @brief QEMU display. */
struct pbl_display_qemu {
  /** Display. */
  struct pbl_display disp;
  /** Register base address. */
  uintptr_t base;
  /** Framebuffer base address. */
  uintptr_t fb;
  /** Round mask computed at init, of @c CONFIG_DISPLAY_QEMU_HEIGHT / 2 rows, or NULL. */
  uint8_t *round_mask;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_display_ops pbl_display_qemu_ops;
/** @endcond */

/** @cond INTERNAL_HIDDEN */
#ifdef CONFIG_DISPLAY_QEMU_MONO
#define PBL_DISPLAY_QEMU_FORMAT PBL_DISPLAY_FORMAT_MONO
#else
#define PBL_DISPLAY_QEMU_FORMAT PBL_DISPLAY_FORMAT_XRGB2222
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
 * monochrome with @c CONFIG_DISPLAY_QEMU_MONO and round with @c CONFIG_DISPLAY_QEMU_ROUND, of the
 * mask @c CONFIG_DISPLAY_QEMU_ROUND_MASK picks.
 *
 * @param sym Symbol of the display.
 * @param _name Name.
 * @param _base Register base address.
 * @param _fb Framebuffer base address.
 */
#define PBL_DISPLAY_QEMU_DEFINE(sym, _name, _base, _fb)                                         \
  PBL_DISPLAY_STATE_DEFINE(sym);                                                                \
  PBL_DISPLAY_QEMU_ROUND_MASK_DEFINE(sym)                                                       \
  PBL_DEVICE_INSTANCE(sym, struct pbl_display_qemu, struct pbl_display, disp) {                 \
    .disp =                                                                                     \
        PBL_DISPLAY_INIT(sym, _name, nullptr, &pbl_display_qemu_ops, CONFIG_DISPLAY_QEMU_WIDTH, \
                         CONFIG_DISPLAY_QEMU_HEIGHT, PBL_DISPLAY_QEMU_FORMAT, false,            \
                         .round_mask = PBL_DISPLAY_QEMU_ROUND_MASK(sym)),                       \
    .base = (_base), .fb = (_fb), .round_mask = PBL_DISPLAY_QEMU_ROUND_MASK_COMPUTED(sym),      \
  }

/** @} */
