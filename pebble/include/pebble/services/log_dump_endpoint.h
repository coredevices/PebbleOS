/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/wire/wire.h>

#include <pebble/core/pebble_tasks.h>

/**
 * @defgroup services_log_dump_endpoint Log dump endpoint
 * @ingroup services
 * @brief Transfer of flash log generations to the phone.
 * @{
 */

/**
 * @brief Published when a log dump starts and ends.
 *
 * The data is a @c bool, cast through @c uintptr_t, true while a dump runs.
 */
PBL_WIRE_CHANNEL_DECLARE(log_dump_chan);

/** @} */
