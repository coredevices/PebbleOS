/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <pbl/device.h>

/**
 * @defgroup drivers_nvmem Non-volatile memory
 * @ingroup drivers
 * @brief Non-volatile memory class.
 *
 * Small memories holding data the rest of the system consumes, such as eFuses, or keeps across
 * resets, such as backup registers. A provider exposes the memory as a flat byte address space.
 * A consumer holds a struct pbl_nvmem_cell, what a devicetree @c nvmem-cells entry describes: a
 * named data item at a fixed location in the memory.
 *
 * @code{.c}
 * static const struct pbl_nvmem_cell s_mac = PBL_NVMEM_CELL(&s_efuse, 0x20U, 8U);
 *
 * uint8_t mac[8];
 * ret = pbl_nvmem_cell_read(&s_mac, mac, sizeof(mac));
 * @endcode
 * @{
 */

struct pbl_nvmem;

/** @brief The memory that survives a reset, as backup registers or retained RAM. */
extern const struct pbl_nvmem *const RETAINED;

/** @brief A data item in a memory, as used by a consumer. */
struct pbl_nvmem_cell {
  /** Memory. */
  const struct pbl_nvmem *nvmem;
  /** Offset in bytes. */
  unsigned int offset;
  /** Size in bytes. */
  size_t bytes;
};

/**
 * @brief Initializer of a struct pbl_nvmem_cell.
 *
 * @param _nvmem Memory.
 * @param _offset Offset in bytes.
 * @param _bytes Size in bytes.
 */
#define PBL_NVMEM_CELL(_nvmem, _offset, _bytes) \
  {                                             \
    .nvmem = (_nvmem),                          \
    .offset = (_offset),                        \
    .bytes = (_bytes),                          \
  }

/**
 * @brief Check whether a cell reference has a cell.
 *
 * @param cell Cell.
 * @return false for a cell without a memory.
 */
static inline bool pbl_nvmem_cell_is_connected(const struct pbl_nvmem_cell *cell) {
  return cell->nvmem != nullptr;
}

/**
 * @brief Bring up the memory of a cell, for a user that runs before the devices are initialized.
 *
 * @param cell Cell.
 * @return 0, or @c -ENODEV if the memory failed to come up.
 */
int pbl_nvmem_cell_init(const struct pbl_nvmem_cell *cell);

/**
 * @brief Read a cell.
 *
 * @param cell Cell.
 * @param[out] buf Data.
 * @param len Size of @p buf in bytes, at least the size of the cell.
 * @return 0 on success, -ENODEV if the memory is not ready, -EINVAL if @p buf is too small or the
 *         cell does not fit the memory's geometry, or a negative errno from the provider.
 */
int pbl_nvmem_cell_read(const struct pbl_nvmem_cell *cell, void *buf, size_t len);

/**
 * @brief Write a cell.
 *
 * @param cell Cell.
 * @param buf Data.
 * @param len Size of @p buf in bytes, the size of the cell.
 * @return 0 on success, -ENODEV if the memory is not ready, -EPERM if it is read-only, -EINVAL if
 *         @p len is not the size of the cell or the cell does not fit the memory's geometry, or a
 *         negative errno from the provider.
 */
int pbl_nvmem_cell_write(const struct pbl_nvmem_cell *cell, const void *buf, size_t len);

/**
 * @brief Get the size of a cell.
 *
 * @param cell Cell.
 * @return Size of the cell, in bytes.
 */
size_t pbl_nvmem_cell_get_size(const struct pbl_nvmem_cell *cell);

/**
 * @brief Read raw bytes from a memory.
 *
 * @param nvmem Memory.
 * @param offset Offset in bytes, a multiple of the stride.
 * @param bytes Number of bytes, a multiple of the word size.
 * @param[out] buf Data.
 * @return 0 on success, -ENODEV if the memory is not ready, -EINVAL if the access does not fit the
 *         memory's geometry, or a negative errno from the provider.
 */
int pbl_nvmem_device_read(const struct pbl_nvmem *nvmem, unsigned int offset, size_t bytes,
                          void *buf);

/**
 * @brief Write raw bytes to a memory.
 *
 * @param nvmem Memory.
 * @param offset Offset in bytes, a multiple of the stride.
 * @param bytes Number of bytes, a multiple of the word size.
 * @param buf Data.
 * @return 0 on success, -ENODEV if the memory is not ready, -EPERM if it is read-only, -EINVAL if
 *         the access does not fit the memory's geometry, or a negative errno from the provider.
 */
int pbl_nvmem_device_write(const struct pbl_nvmem *nvmem, unsigned int offset, size_t bytes,
                           const void *buf);

/** @} */
