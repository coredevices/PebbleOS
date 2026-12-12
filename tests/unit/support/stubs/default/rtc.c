/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>
#include <pbl/kernel/time.h>

// Kernel wall clock and uptime
///////////////////////////////////////////////////////////////////////////////

PBL_WEAK time_t pbl_realtime(void) {
  return 0;
}

PBL_WEAK uint64_t pbl_realtime_ms(void) {
  return 0;
}

PBL_WEAK void pbl_realtime_set(time_t t) {
}

PBL_WEAK uint64_t pbl_uptime_ticks(void) {
  return 0;
}

PBL_WEAK uint64_t pbl_uptime_ms(void) {
  return 0;
}

PBL_WEAK uint64_t pbl_uptime_us(void) {
  return 0;
}
