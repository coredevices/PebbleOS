/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/nvmem.h>

/**
 * @defgroup drivers_nvmem_driver Non-volatile memory drivers
 * @ingroup drivers_nvmem
 * @brief Interface for non-volatile memory drivers.
 *
 * A driver embeds a struct pbl_nvmem in its instance, sets it up with PBL_DEVICE_STATE_DEFINE()
 * and PBL_NVMEM_INIT(), and implements the struct pbl_nvmem_ops the class calls.
 * @{
 */

/** @brief Provider operations. */
struct pbl_nvmem_ops {
  /**
   * Read from the memory.
   *
   * The class has checked the access against the size, word size and stride of the memory.
   *
   * @param nvmem Memory.
   * @param offset Offset in bytes.
   * @param[out] val Data.
   * @param bytes Number of bytes.
   * @return 0 on success or a negative errno.
   */
  int (*reg_read)(const struct pbl_nvmem *nvmem, unsigned int offset, void *val, size_t bytes);
  /**
   * Write to the memory, or NULL for a read-only one.
   *
   * The class has checked the access against the size, word size and stride of the memory.
   *
   * @param nvmem Memory.
   * @param offset Offset in bytes.
   * @param val Data.
   * @param bytes Number of bytes.
   * @return 0 on success or a negative errno.
   */
  int (*reg_write)(const struct pbl_nvmem *nvmem, unsigned int offset, const void *val,
                   size_t bytes);
};

/** @brief Non-volatile memory. */
struct pbl_nvmem {
  /** Device. */
  struct pbl_device dev;
  /** Operations. */
  const struct pbl_nvmem_ops *ops;
  /** Size in bytes. */
  size_t size;
  /** Minimum access size in bytes; accesses are a multiple of it. */
  uint8_t word_size;
  /** Minimum access alignment in bytes. */
  uint8_t stride;
};

/** @brief Class of the non-volatile memories. */
extern const struct pbl_device_class pbl_nvmem_class;

/**
 * @brief Initializer of a struct pbl_nvmem, for providers.
 *
 * @param sym Memory symbol, with its PBL_DEVICE_STATE_DEFINE().
 * @param _name Device name.
 * @param _init Device init function, or NULL.
 * @param _parent Parent device, or NULL.
 * @param _ops Operations.
 * @param _size Size in bytes.
 * @param _word_size Minimum access size in bytes.
 * @param _stride Minimum access alignment in bytes.
 */
#define PBL_NVMEM_INIT(sym, _name, _init, _parent, _ops, _size, _word_size, _stride) \
  {                                                                                  \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, _init, _parent, &pbl_nvmem_class),      \
    .ops = (_ops),                                                                   \
    .size = (_size),                                                                 \
    .word_size = (_word_size),                                                       \
    .stride = (_stride),                                                             \
  }

/** @} */
