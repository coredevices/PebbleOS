/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/observers/observers.h>

/**
 * @defgroup services_log_dump_endpoint Log dump endpoint
 * @ingroup services
 * @brief Transfer of flash log generations to the phone.
 * @{
 */

/**
 * @brief Notified when a log dump starts and ends.
 *
 * The data is a @c bool, cast through @c uintptr_t, true while a dump runs.
 */
OBSERVERS_DECLARE(log_dump_observers);

/** @} */
