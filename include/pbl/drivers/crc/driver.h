/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/crc.h>

/**
 * @defgroup drivers_crc_driver CRC unit drivers
 * @ingroup drivers_crc
 * @brief Interface for CRC unit drivers.
 *
 * A driver embeds a struct pbl_crc in its instance, sets it up with PBL_CRC_STATE_DEFINE() and
 * PBL_CRC_INIT(), and implements the struct pbl_crc_ops the class calls.
 * @{
 */

/** @brief CRC unit driver operations. */
struct pbl_crc_ops {
  /** Optional. Bring the hardware up. */
  int (*init)(const struct pbl_crc *crc);
  /** Optional. Process a prefix of the data as CRC-16/XMODEM, see pbl_crc_crc16_xmodem(). */
  size_t (*crc16_xmodem)(const struct pbl_crc *crc, uint16_t *value, const void *data, size_t len);
  /** Optional. Process a prefix of the data as CRC-32/ISO-HDLC, see pbl_crc_crc32(). */
  size_t (*crc32)(const struct pbl_crc *crc, uint32_t *value, const void *data, size_t len);
  /** Optional. Process a prefix of the data as the legacy checksum, see pbl_crc_crc32_legacy(). */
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

/** @} */
