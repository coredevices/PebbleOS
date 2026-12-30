/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>

#include <pbl/device.h>

/**
 * @defgroup drivers_input Input devices
 * @ingroup drivers
 * @brief Input device class.
 *
 * An input device is a struct pbl_input device whose driver reports events to the @ref input
 * subsystem: keys, encoders, pointing devices.
 *
 * A device may be inhibited: its driver stops reporting and powers it down, as far as the
 * hardware allows, until it is uninhibited. Only devices whose driver implements it can be
 * inhibited. Every call into the driver runs with the device lock held, a recursive mutex.
 *
 * @code{.c}
 * pbl_input_inhibit(POINTER);
 * // ...
 * pbl_input_uninhibit(POINTER);
 * @endcode
 * @{
 */

struct pbl_input;

/** @brief The board's pointing device. */
extern const struct pbl_input *const POINTER;

/**
 * @brief Inhibit an input device: stop its reports and power it down.
 *
 * Thread context only. A no-op if already inhibited.
 *
 * @param input Input device.
 * @return 0, -ENODEV if the device is not ready, -ENOTSUP if its driver cannot inhibit it, or a
 *         negative errno, in which case it is left uninhibited.
 */
int pbl_input_inhibit(const struct pbl_input *input);

/**
 * @brief Uninhibit an input device: power it up and resume its reports.
 *
 * Thread context only. A no-op if not inhibited.
 *
 * @param input Input device.
 * @return 0, -ENODEV if the device is not ready, -ENOTSUP if its driver cannot inhibit it, or a
 *         negative errno, in which case it is left inhibited.
 */
int pbl_input_uninhibit(const struct pbl_input *input);

/**
 * @brief Check whether an input device is inhibited.
 *
 * @param input Input device.
 * @return true while inhibited.
 */
bool pbl_input_is_inhibited(const struct pbl_input *input);

/** @} */
