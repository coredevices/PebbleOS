/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/graphics/ui/clock.h>
#include <pebble/services/clock.h>

// As the application's, through what tests override
PBL_WEAK void graphics_clock_copy_time_string(char *buffer, size_t size) {
  clock_copy_time_string_timestamp(buffer, size, 0);
}
