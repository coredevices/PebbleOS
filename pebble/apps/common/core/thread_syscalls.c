/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/debug.h>
#include <pbl/kernel/syscall.h>
#include <pbl/kernel/thread.h>
#include <pbl/kernel/types.h>

PBL_SYSCALL(uint32_t, sys_stack_free_bytes) {
  return pbl_stack_free();
}

PBL_SYSCALL(void, sys_psleep, (VAL, int, millis)) {
  pbl_thread_sleep(PBL_MSEC(millis));
}
