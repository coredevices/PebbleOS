/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/init.h>
#include <pbl/kernel/time.h>

#include <hardware/rp2350_rosc.h>

void pbl_soc_early_init(void) {
  pbl_cycles_per_sec_set(RP2350_ROSC_RESET_HZ);
}
