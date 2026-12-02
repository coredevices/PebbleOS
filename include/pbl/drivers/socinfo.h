/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>

#include <pbl/device.h>
#include <pbl/drivers/nvmem/driver.h>

/**
 * @defgroup drivers_socinfo SoC information
 * @ingroup drivers
 * @brief SoC information class.
 *
 * Facts about the SoC, such as its unique ID, read from the block holding them.
 *
 * @code{.c}
 * uint8_t uid[16];
 * size_t len = pbl_socinfo_get_unique_id_size(SOCINFO);
 *
 * if ((len <= sizeof(uid)) && (pbl_socinfo_get_unique_id(SOCINFO, uid, sizeof(uid)) == 0)) {
 *   ...
 * }
 * @endcode
 * @{
 */

/** @brief SoC information. */
struct pbl_socinfo {
  /** Device. */
  struct pbl_device dev;
  /** Cell of the unique ID. */
  struct pbl_nvmem_cell uid;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_socinfo_class;
/** @endcond */

/** @brief The SoC. */
extern const struct pbl_socinfo *const SOCINFO;

/**
 * @brief Define the SoC information.
 *
 * @param sym Symbol of the device.
 * @param _name Name.
 * @param _nvmem Memory holding the information, its parent.
 * @param _uid Cell of the unique ID, from PBL_NVMEM_CELL().
 */
#define PBL_SOCINFO_DEFINE(sym, _name, _nvmem, _uid)                                       \
  PBL_DEVICE_STATE_DEFINE(sym);                                                            \
  const struct pbl_socinfo sym = {                                                         \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, nullptr, &(_nvmem)->dev, &pbl_socinfo_class), \
    .uid = _uid,                                                                           \
  };                                                                                       \
  PBL_DEVICE_REGISTER(sym, &sym.dev)

/**
 * @brief Get the size of the unique ID.
 *
 * @param si SoC information.
 * @return Size of the unique ID, in bytes.
 */
size_t pbl_socinfo_get_unique_id_size(const struct pbl_socinfo *si);

/**
 * @brief Read the unique ID.
 *
 * @param si SoC information.
 * @param[out] buf Unique ID.
 * @param len Size of @p buf in bytes, at least pbl_socinfo_get_unique_id_size().
 * @return 0, -ENODEV if the device or its memory is not ready, -EINVAL if @p buf is too small, or a
 *         negative errno from the memory.
 */
int pbl_socinfo_get_unique_id(const struct pbl_socinfo *si, void *buf, size_t len);

/** @} */
