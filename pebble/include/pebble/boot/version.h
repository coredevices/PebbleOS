/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

/**
 * @defgroup boot_version Bootloader version
 * @brief Version of the bootloader that started the system.
 * @{
 */

/**
 * @brief Get the bootloader version.
 *
 * @param[out] version Version, 0 if the bootloader does not give one.
 * @return 0 on success or a negative errno.
 */
int boot_version_get(uint32_t *version);

/** @} */
