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
 * Each function processes a prefix of the data and returns its length in bytes: any length for
 * CRC-16 and CRC-32, which a unit may take whole, and whole 32-bit words for the legacy checksum,
 * which is defined on words. It returns 0 without touching the running value when the unit cannot
 * take the request, before it is ready, for an algorithm it lacks or for any other reason; the CRC
 * subsystem computes whatever is left in software.
 * @{
 */

struct pbl_crc;

/** @brief The board's CRC unit. */
extern const struct pbl_crc *const CRC;

/**
 * @brief Compute CRC-16/XMODEM on the unit.
 *
 * @param crc CRC unit.
 * @param[in,out] value Running CRC-16/XMODEM value, as passed to pbl_crc16_xmodem().
 * @param data Data to process.
 * @param len Length of @p data in bytes.
 * @return Number of bytes processed.
 */
size_t pbl_crc_crc16_xmodem(const struct pbl_crc *crc, uint16_t *value, const void *data,
                            size_t len);

/**
 * @brief Compute CRC-32/ISO-HDLC on the unit.
 *
 * @param crc CRC unit.
 * @param[in,out] value Running CRC-32/ISO-HDLC value, as passed to pbl_crc32().
 * @param data Data to process.
 * @param len Length of @p data in bytes.
 * @return Number of bytes processed.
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
