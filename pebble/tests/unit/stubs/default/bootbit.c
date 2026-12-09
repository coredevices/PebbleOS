/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/boot/bootbit.h>
#include <pebble/boot/version.h>

PBL_WEAK int bootbit_set(enum bootbit bit) {
  return 0;
}

PBL_WEAK int bootbit_clear(enum bootbit bit) {
  return 0;
}

PBL_WEAK bool bootbit_test(enum bootbit bit) {
  return false;
}

PBL_WEAK int boot_version_get(uint32_t *version) {
  *version = 0U;
  return 0;
}
