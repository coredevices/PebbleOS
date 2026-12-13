/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>
#include <pbl/kernel/heap.h>

#include <applib/applib_malloc.auto.h>
#include <pebble/applib/applib_resource_private.h>
#include <pebble/graphics/draw/alloc.h>
#include <pebble/process_state/app_state/app_state.h>

void *graphics_malloc(size_t size) {
  return applib_malloc(size);
}

void *graphics_zalloc(size_t size) {
  return applib_zalloc(size);
}

void graphics_free(void *ptr) {
  applib_resource_munmap_or_free(ptr);
}

void graphics_alloc_failed(size_t size) {
  // Only a moddable app gets here: the allocator leaves its failed allocations to the caller
  pbl_heap_oom(app_state_get_heap(), size, (uintptr_t)PBL_RETURN_ADDRESS(0));
}
