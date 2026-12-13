/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>

#include <pbl/kernel/compiler.h>

uint64_t sys_get_ticks(void);

PBL_WEAK uint64_t graphics_get_ticks(void) {
  return sys_get_ticks();
}
