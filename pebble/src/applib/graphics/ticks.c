/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble/graphics/app.h>
#include <pebble/syscall/syscall.h>

uint64_t graphics_get_ticks(void) {
  return sys_get_ticks();
}
