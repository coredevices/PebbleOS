/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

/**
 * @defgroup kernel_build_id Build ID
 * @ingroup kernel
 * @brief GNU build ID of the running image, inserted by the linker.
 * @{
 */

/**
 * @brief Get the build ID of the running image.
 *
 * @param[out] len Length of the build ID in bytes, @ref BUILD_ID_EXPECTED_LEN. May be NULL.
 * @return Build ID bytes.
 */
const uint8_t *pbl_build_id_get(size_t *len);

/** @} */
