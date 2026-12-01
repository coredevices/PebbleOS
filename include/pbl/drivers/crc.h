/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <pbl/device.h>

/**
 * @defgroup drivers_crc CRC
 * @ingroup drivers
 * @brief CRC unit class, used by @ref crc.
 *
 * A CRC unit is a struct pbl_crc device, whose drivers select @c CRC_HW_ACCEL.
 *
 * Each function processes a prefix of the data, a whole number of 32-bit words, and returns its
 * length in bytes. It returns 0 without touching the running value when the unit cannot take the
 * request, before it is ready or for any other reason; the CRC subsystem computes whatever is
 * left in software.
 * @{
 */

struct pbl_crc;

/** @brief CRC unit driver operations. */
struct pbl_crc_ops {
  /** Optional. Bring the hardware up. */
  int (*init)(const struct pbl_crc *crc);
  /** Process a prefix of the data as CRC-32/ISO-HDLC, see pbl_crc_crc32(). */
  size_t (*crc32)(const struct pbl_crc *crc, uint32_t *value, const void *data, size_t len);
  /** Process a prefix of the data as the legacy checksum, see pbl_crc_crc32_legacy(). */
  size_t (*crc32_legacy)(const struct pbl_crc *crc, uint32_t *reg, const void *data, size_t len);
};

/** @brief CRC unit. */
struct pbl_crc {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_crc_ops *ops;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_crc_class;
int pbl_crc_dev_init(const struct pbl_device *dev);
/** @endcond */

/** @brief The board's CRC unit. */
extern const struct pbl_crc *const CRC;

/**
 * @brief Define the class state of a CRC unit.
 *
 * @param sym Symbol of the instance.
 */
#define PBL_CRC_STATE_DEFINE(sym) PBL_DEVICE_STATE_DEFINE(sym)

/**
 * @brief Initialize a struct pbl_crc.
 *
 * @param sym Symbol of the instance, as passed to PBL_CRC_STATE_DEFINE().
 * @param _name Device name.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 */
#define PBL_CRC_INIT(sym, _name, _parent, _ops)                                          \
  {                                                                                      \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, pbl_crc_dev_init, _parent, &pbl_crc_class), \
    .ops = (_ops),                                                                       \
  }

/**
 * @brief Compute CRC-32/ISO-HDLC on the unit.
 *
 * @param crc CRC unit.
 * @param[in,out] value Running CRC-32/ISO-HDLC value, as passed to pbl_crc32().
 * @param data Data to process.
 * @param len Length of @p data in bytes.
 * @return Number of bytes processed, a multiple of 4.
 */
size_t pbl_crc_crc32(const struct pbl_crc *crc, uint32_t *value, const void *data, size_t len);

/**
 * @brief Compute the legacy checksum on the unit.
 *
 * @param crc CRC unit.
 * @param[in,out] reg Running legacy checksum register, see struct pbl_crc32_legacy.
 * @param data Data to process, as little-endian 32-bit words.
 * @param len Length of @p data in bytes.
 * @return Number of bytes processed, a multiple of 4.
 */
size_t pbl_crc_crc32_legacy(const struct pbl_crc *crc, uint32_t *reg, const void *data, size_t len);

/** @} */
