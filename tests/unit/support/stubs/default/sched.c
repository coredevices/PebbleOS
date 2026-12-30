/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>
#include <pbl/kernel/sched.h>

PBL_WEAK bool pbl_kernel_is_running(void) {
  return true;
}

PBL_WEAK bool pbl_sched_is_locked(void) {
  return false;
}
