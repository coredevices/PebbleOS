/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/device.h>

/**
 * @defgroup drivers_syscon System controller
 * @ingroup drivers
 * @brief System controller class.
 *
 * A system controller is a struct pbl_syscon device: a block of registers that drivers of other
 * blocks reach by reference, to set the bits that concern them. Updates of a register are atomic
 * with respect to each other.
 *
 * @code{.c}
 * ret = pbl_syscon_update_bits(wdt->pmuc, PMUC_WER_OFFSET, PMUC_WER_WDT1, PMUC_WER_WDT1);
 * @endcode
 * @{
 */

struct pbl_syscon;

/**
 * @brief Read a register.
 *
 * @param syscon System controller.
 * @param offset Offset of the register.
 * @param[out] val Value.
 * @return 0, -ENODEV if the controller is not ready, or a negative errno.
 */
int pbl_syscon_read(const struct pbl_syscon *syscon, uint32_t offset, uint32_t *val);

/**
 * @brief Write a register.
 *
 * @param syscon System controller.
 * @param offset Offset of the register.
 * @param val Value.
 * @return 0, -ENODEV if the controller is not ready, or a negative errno.
 */
int pbl_syscon_write(const struct pbl_syscon *syscon, uint32_t offset, uint32_t val);

/**
 * @brief Update bits of a register, atomically.
 *
 * @param syscon System controller.
 * @param offset Offset of the register.
 * @param mask Bits to update.
 * @param val New value of the bits in @p mask.
 * @return 0, -ENODEV if the controller is not ready, or a negative errno.
 */
int pbl_syscon_update_bits(const struct pbl_syscon *syscon, uint32_t offset, uint32_t mask,
                           uint32_t val);

/** @} */
