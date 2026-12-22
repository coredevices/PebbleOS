/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

/**
 * @defgroup services_prf_update PRF update
 * @ingroup services
 * @brief Installation of a new recovery firmware (PRF).
 * @{
 */

#ifdef CONFIG_SERVICE_PRF_UPDATE_INSTALL
//! Validate the PRF before acknowledging a transfer. Size includes the on-flash header.
bool prf_update_validate(uint32_t staged_size);
#endif

/**
 * @brief Install a pending recovery firmware.
 *
 * If the new-PRF boot bit is set, clears it and copies the validated recovery image from the
 * firmware scratch region to the PRF slot. Does not copy when running the recovery firmware.
 */
void check_prf_update(void);

/** @} */
