/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/system/panic.h>

PBL_WEAK uint32_t launcher_panic_get_current_error(void) {
  return 0;
}
