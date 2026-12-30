/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/kernel/section.h>

/**
 * @defgroup console_imaging Flash imaging
 * @ingroup console
 * @brief Regions of flash the host can write over the console.
 *
 * The host queries a region by its ID to learn where to write it, and finalizes it once written.
 * The application defines the regions it lets the host write.
 *
 * @code{.c}
 * static int prv_query(uint32_t *address, uint32_t *size) {
 *   *address = PART_FOO_OFFSET;
 *   *size = PART_FOO_SIZE;
 *   return 0;
 * }
 *
 * PBL_CONSOLE_IMAGING_REGION_DEFINE(foo, 3, prv_query, nullptr);
 * @endcode
 * @{
 */

/** @brief Region of flash the host can write. */
struct pbl_console_imaging_region {
  /** ID the host refers to the region by. */
  uint8_t id;
  /**
   * Get the extents of the region, before the host writes it.
   *
   * @param[out] address Flash address of the region.
   * @param[out] size Size of the region in bytes.
   * @return 0 on success, negative errno otherwise.
   */
  int (*query)(uint32_t *address, uint32_t *size);
  /**
   * Make use of the region once the host has written it, or NULL.
   *
   * @return 0 on success, negative errno otherwise.
   */
  int (*finalize)(void);
};

/**
 * @brief Define a region of flash the host can write.
 *
 * @param _name Region name.
 * @param _id ID the host refers to the region by.
 * @param _query Function that gets the extents of the region.
 * @param _finalize Function run once the region is written, or NULL.
 */
#define PBL_CONSOLE_IMAGING_REGION_DEFINE(_name, _id, _query, _finalize)             \
  static const struct pbl_console_imaging_region _pbl_console_imaging_region_##_name \
  PBL_ITERABLE_SECTION(const struct pbl_console_imaging_region, con_img_regs,        \
                       #_name) = {.id = (_id), .query = (_query), .finalize = (_finalize)}

/** @} */
