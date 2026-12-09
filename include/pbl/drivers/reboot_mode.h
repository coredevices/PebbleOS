/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/device.h>

/**
 * @defgroup drivers_reboot_mode Reboot mode
 * @ingroup drivers
 * @brief Reboot mode class.
 *
 * A reboot mode is a struct pbl_reboot_mode device: a place that survives a restart, where the
 * command of the restart, as given to pbl_reboot_cmd(), is recorded as the magic number of the
 * mode of that name, for the next boot to read. A restart without a command records the
 * @c normal mode, if there is one.
 *
 * @code{.c}
 * const char *mode;
 * if ((pbl_reboot_mode_get(REBOOT_MODE, &mode) == 0) && (mode != NULL)) {
 *   // Restarted with pbl_reboot_cmd(mode)
 * }
 * @endcode
 * @{
 */

struct pbl_reboot_mode;

/** @brief The board's reboot mode. */
extern const struct pbl_reboot_mode *const REBOOT_MODE;

/**
 * @brief Get the mode of the last restart.
 *
 * The mode is read, then cleared, when the device comes up, so a later reset that records none
 * does not report it again.
 *
 * @param rm Reboot mode.
 * @param[out] mode Name of the mode, NULL if none was recorded or its magic names none.
 * @return 0, -ENODEV if the device is not ready.
 */
int pbl_reboot_mode_get(const struct pbl_reboot_mode *rm, const char **mode);

/** @} */
