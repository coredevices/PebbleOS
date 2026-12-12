/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/core/pebble_tasks.h>

PBL_WEAK bool syscall_made_from_userspace(void) {
  return true;
}

PBL_WEAK void syscall_init_context() {
}

PBL_WEAK void syscall_redirect_syscall_exit(PebbleTask task, void (*func)(void)) {
}

PBL_WEAK void syscall_reset(PebbleTask task) {
}
