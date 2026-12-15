/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/cache.h>
#include <pbl/kernel/syscall.h>

#include <pebble/applib/cpu_cache.h>

PBL_SYSCALL(void, memory_cache_flush, (VAL, void *, start), (VAL, size_t, size)) {
  if (from_user) {
    pbl_syscall_verify_user(start, size);
  }

  pbl_icache_sync_range(start, size);
}
