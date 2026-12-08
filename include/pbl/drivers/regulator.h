/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/device.h>

/**
 * @defgroup drivers_regulator Regulator
 * @ingroup drivers
 * @brief Power rail class.
 *
 * A power rail is a struct pbl_regulator device. Consumers enable and disable it with a use
 * count; a rail marked always-on is switched on at init and stays on, and any other rail starts
 * off. Switching a rail on waits its enable time, so the rail is up when the call returns; the
 * time what it feeds needs after that is up to the consumer.
 *
 * @code{.c}
 * pbl_regulator_enable(dev->vdd);
 * // use the device
 * pbl_regulator_disable(dev->vdd);
 * @endcode
 *
 * A rail may be absent, @c nullptr, for a consumer whose supply is optional: it counts as an
 * always-on rail the board does not describe, so enabling and disabling it do nothing and return
 * 0. It cannot be power cycled.
 * @{
 */

struct pbl_regulator;

/**
 * @brief Take a reference on a rail, switching it on for the first user.
 *
 * Returns once the rail is up.
 *
 * @param reg Regulator.
 * @return 0 or a negative errno.
 */
int pbl_regulator_enable(const struct pbl_regulator *reg);

/**
 * @brief Drop a reference on a rail, switching it off after the last user.
 *
 * Must balance a successful pbl_regulator_enable().
 *
 * @param reg Regulator.
 * @return 0 or a negative errno.
 */
int pbl_regulator_disable(const struct pbl_regulator *reg);

/**
 * @brief Switch a rail off and back on, also if it is always-on.
 *
 * For a consumer to reset what the rail feeds. Nothing else on the rail may be in use.
 *
 * @param reg Regulator.
 * @param off_ms Time off, in milliseconds. Output capacitors keep the rail up for a while.
 * @return 0, -EBUSY if the rail has users, -ENOTSUP if it is absent, or a negative errno.
 */
int pbl_regulator_power_cycle(const struct pbl_regulator *reg, uint32_t off_ms);

/**
 * @brief Check whether a rail is on.
 *
 * @param reg Regulator.
 * @return True if the rail is absent, always-on or has users.
 */
bool pbl_regulator_is_enabled(const struct pbl_regulator *reg);

/** @} */
